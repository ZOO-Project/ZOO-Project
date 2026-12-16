/**
 * Author : David Saggiorato
 * 
 *  Copyright 2015 GeoLabs SARL. All rights reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#define MALLOC_CHECK_ 0
#define MALLOC_CHECK 0

/**
 * Specific includes
 */
#include "fcgio.h"
#include "fcgi_config.h" 
#include "fcgi_stdio.h"
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#include "service_internal.h"
#include "response_print.h"

extern "C" {
#include "cgic.h"
#include <libxml/tree.h>
#include <libxml/xmlmemory.h>
#include <libxml/parser.h>
#include <libxml/xpath.h>
#include <libxml/xpathInternals.h>
}


#include "service_internal.h"
#include "server_internal.h"
#include "request_parser.h"


#ifdef USE_JSON
#include "service_json.h"
#include "json_tokener.h"
#endif

#include "service_internal_amqp.h"


int runAsyncRequest(maps**,map**,map**,json_object *);
extern "C" {
  void removeWorker(maps*,const char*);
  void end_sql();
  char* getDbCurrentTime(maps*);
  int isWorkerRecordCurrent(maps*,const char*,const char*,int,const char*);
}

/**
 * Start time of this ZOO-FPM, from the database server clock (see
 * getDbCurrentTime). Worker records created before this time belong to
 * another ZOO-FPM which had the same host address.
 */
static char* pcaStartTime=NULL;

/**
 * Handle a message received on the control queue of this ZOO-FPM.
 *
 * Only runDismiss messages are expected. They are sent by a ZOO-Kernel to
 * the ZOO-FPM whose host address is stored in the worker record of the job
 * to dismiss (dismiss_worker_host and dismiss_worker_pid in the lenv
 * section). If this record was created by this ZOO-FPM, the process group of
 * the worker (the worker, the process running the service and its children)
 * is killed. Then the runDismiss service is run while the job files are
 * still available, and the job files and its database records are removed.
 *
 * @param pmsConf the maps containing the setting of the main.cfg file
 * @param pcMsg the message received
 */
static void handleControlMessage(maps* pmsConf,char* pcMsg){
  json_object* pjoMsg=json_tokener_parse(pcMsg);
  if(pjoMsg==NULL){
    ZOO_ERROR("Unable to parse the message received on the control queue");
    return;
  }
  json_object* pjoTmp=NULL;
  map* pmaRequest=NULL;
  map* pmaLenv=NULL;
  if(json_object_object_get_ex(pjoMsg,"request_inputs",&pjoTmp))
    pmaRequest=jsonToMap(pjoTmp);
  if(json_object_object_get_ex(pjoMsg,"main_lenv",&pjoTmp))
    pmaLenv=jsonToMap(pjoTmp);
  map* pmIdentifier=getMap(pmaRequest,"Identifier");
  map* pmJobId=getMap(pmaLenv,"dismiss_job_id");
  if(pmIdentifier==NULL || strcmp(pmIdentifier->value,"runDismiss")!=0 ||
     pmJobId==NULL || isValidUuid(pmJobId->value)==0){
    ZOO_WARNING("Unexpected message received on the control queue, ignored");
  }
  else{
    char* pcaJobId=zStrdup(pmJobId->value);
    map* pmUsid=getMap(pmaLenv,"usid");
    char* pcaUsid=(pmUsid!=NULL)?zStrdup(pmUsid->value):NULL;
    maps* pmsaConf=dupMaps(&pmsConf);
    setMapInMaps(pmsaConf,"main","executionType","json");
    map* pmCwd=getMap(pmaLenv,"fpm_cwd");
    if(getMap(pmaLenv,"fpm_user")!=NULL && pmCwd!=NULL){
      char *pcaTmpPath=(char*) malloc((strlen(pmCwd->value)+6)*sizeof(char));
      sprintf(pcaTmpPath,"%s/temp",pmCwd->value);
      setMapInMaps(pmsaConf,"main","tmpPath",pcaTmpPath);
      free(pcaTmpPath);
    }
    ZOO_DEBUG("Dismiss job %s",pcaJobId);
    map* pmWorkerHost=getMap(pmaLenv,"dismiss_worker_host");
    map* pmWorkerPid=getMap(pmaLenv,"dismiss_worker_pid");
    char acAddress[64];
    if(pmWorkerHost!=NULL && pmWorkerPid!=NULL &&
       getHostAddress(acAddress,sizeof(acAddress))==0 &&
       strcmp(acAddress,pmWorkerHost->value)==0){
      int iWorkerPid=atoi(pmWorkerPid->value);
      if(pcaStartTime==NULL)
        ZOO_WARNING("Start time of this ZOO-FPM unknown, job %s not killed",pcaJobId);
      else if(iWorkerPid>1 &&
              isWorkerRecordCurrent(pmsaConf,pcaJobId,acAddress,iWorkerPid,pcaStartTime)==1){
        if(kill(-iWorkerPid,SIGKILL)!=0){
          ZOO_WARNING("Unable to kill the process group %d: %s",iWorkerPid,strerror(errno));
          char* pcaPidContent=readJobPidFile(pmsaConf,pcaJobId);
          killLocalJob(pcaJobId,pcaPidContent);
          if(pcaPidContent!=NULL)
            free(pcaPidContent);
        }
      }
      else
        ZOO_WARNING("The worker record of job %s was not created by this ZOO-FPM, not killed",pcaJobId);
    }
    maps* pmsaRunConf=dupMaps(&pmsConf);
    pid_t iSelf=getpid();
    runAsyncRequest(&pmsaRunConf,&pmaLenv,&pmaRequest,pjoMsg);
    if(getpid()!=iSelf){
      exit(0);
    }
    freeMaps(&pmsaRunConf);
    free(pmsaRunConf);
    if(removeJobArtifacts(pmsaConf,pcaJobId)!=0){
      map* pmMessage=getMapFromMaps(pmsaConf,"lenv","message");
      ZOO_ERROR("Unable to remove job %s: %s",pcaJobId,
                pmMessage!=NULL?pmMessage->value:"unknown error");
    }
    removeWorker(pmsaConf,pcaJobId);
    if(pcaUsid!=NULL){
      removeWorker(pmsaConf,pcaUsid);
      free(pcaUsid);
    }
    end_sql();
    ZOO_DEBUG("Job %s dismissed",pcaJobId);
    free(pcaJobId);
    freeMaps(&pmsaConf);
    free(pmsaConf);
  }
  if(pmaLenv!=NULL){
    freeMap(&pmaLenv);
    free(pmaLenv);
  }
  if(pmaRequest!=NULL){
    freeMap(&pmaRequest);
    free(pmaRequest);
  }
  json_object_put(pjoMsg);
}

/**
 * Main loop of the control process of this ZOO-FPM.
 *
 * The control process consumes the control queue of this ZOO-FPM, which is
 * named after its host address, as stored in the workers table (see
 * getHostAddress, bind_control_queue and getControlQueueName),
 * and forks a process to handle each message, so that
 * dismiss requests are handled even when every async worker is busy.
 *
 * @param pmsConf the maps containing the setting of the main.cfg file
 */
static void runControlLoop(maps* pmsConf){
  char acAddress[64];
  if(getHostAddress(acAddress,sizeof(acAddress))!=0){
    ZOO_WARNING("No host address available, the control queue is disabled");
    while(1)
      pause();
  }
  signal(SIGCHLD,SIG_IGN);
  while(1){
    if(bind_amqp()!=0 || bind_control_queue(acAddress)!=0 ||
       init_consumer()!=0){
      close_amqp();
      sleep(5);
      continue;
    }
    ZOO_SUCCESS("Control process listening for requests targeting %s",acAddress);
    while(1){
      char* pcaMsg=NULL;
      uint64_t iTag=consumer_amqp(&pcaMsg);
      if(iTag==0)
        break;
      if(consumer_ack_amqp(iTag)<0){
        free(pcaMsg);
        break;
      }
      pid_t iPid=fork();
      if(iPid==0){
        signal(SIGCHLD,SIG_DFL);
        release_amqp_after_fork();
        handleControlMessage(pmsConf,pcaMsg);
        free(pcaMsg);
        exit(0);
      }
      if(iPid<0)
        ZOO_ERROR("Unable to fork the control message handler: %s",strerror(errno));
      free(pcaMsg);
    }
    close_amqp();
    sleep(1);
  }
}

/**
 * Fork the control process of this ZOO-FPM.
 *
 * @param pmsConf the maps containing the setting of the main.cfg file
 * @return the PID of the control process, -1 in case of failure
 */
static pid_t forkControlProcess(maps* pmsConf){
  pid_t iPid=fork();
  if(iPid==0){
    runControlLoop(pmsConf);
    exit(0);
  }
  if(iPid<0)
    ZOO_ERROR("Unable to fork the control process: %s",strerror(errno));
  return iPid;
}

void setMinZooLogLevel(char*);

using namespace std;

int cgiInit(){
  fprintf(stderr,"ZOO-Kernel initialization %s %d ... \n",__FILE__,__LINE__);
  fflush(stderr);
  return 0;
}

/**
 * Main entry point for cgic.
 * @return 0 on sucess.
 */
int cgiMain(){

  int iDebugFlag = 0;
  int iBackgroundFlag = 0;
  char *pcFileValue = cgiQueryString;
  int iIndex;
  int iC;
  opterr = 0;
  
  maps *pmsaConf=NULL;
  pmsaConf = (maps *) malloc (MAPS_SIZE);
  pmsaConf->content = NULL;
  pmsaConf->child = NULL;
  pmsaConf->next = NULL;
  int iRet = conf_read (pcFileValue, pmsaConf);
  if ( iRet == 2){
    ZOO_ERROR(_("Unable to load the %s file.\n"),pcFileValue);
    return 1;
  }

  char ntmp[1024];
#ifndef ETC_DIR
  if(zGetCwd(ntmp,1024)==NULL){
    ZOO_ERROR("Unable to get the current working directory\n");
    return 1;
  }

#else
  sprintf(ntmp,"%s",ETC_DIR);
#endif
  char acConfFile1[10240];
  snprintf (acConfFile1, 10240, "%s/oas.cfg", ntmp);
  maps *pmsaOapi = (maps *) malloc (MAPS_SIZE);
  pmsaOapi->content = NULL;
  pmsaOapi->child = NULL;
  pmsaOapi->next = NULL;
  iRet = conf_read (acConfFile1, pmsaOapi);
  if ( iRet == 2){
    ZOO_ERROR(_("Unable to load the %s file.\n"),acConfFile1);
    return 1;
  }
  addMapsToMaps(&pmsaConf,pmsaOapi);
  freeMaps(&pmsaOapi);
  free(pmsaOapi);
  //dumpMaps(conf);
  
  int iAsyncWorker;
  map *pmAsyncWorker = getMapFromMaps (pmsaConf, "server", "async_worker");  
  if (pmAsyncWorker == NULL){
    ZOO_ERROR("Configuration error: async_worker not found");
    return 2;
  }
  else {
    iAsyncWorker = atoi(pmAsyncWorker->value);
    //freeMap(&pmAsyncWorker);
    if (iAsyncWorker == 0){
      ZOO_ERROR("Configuration error: async_worker");
      return 2;
    }
  }

  char* pcDebugLevel = getenv("ZOO_DEBUG_LEVEL");
  if(pcDebugLevel!=NULL){
    setMinZooLogLevel(pcDebugLevel);
  }
  init_amqp(pmsaConf);
 
  int iForkStatus = fork();
  if (iForkStatus == 0){
    //child
    int iMasterAsync = getpid();
    int i;
    int count_request = 0;
    for(int iTry=0;iTry<30 && pcaStartTime==NULL;iTry++){
      pcaStartTime=getDbCurrentTime(pmsaConf);
      if(pcaStartTime==NULL)
        zSleep(1000);
    }
    if(pcaStartTime==NULL)
      ZOO_ERROR("Unable to get the start time from the database");
    end_sql();
    pid_t iControlPid = forkControlProcess(pmsaConf);

    for (i = 0; i< iAsyncWorker; i++){
      iForkStatus = fork();
      if (iForkStatus == 0){
        ZOO_SUCCESS("Child async worker started");
        break;
      }
      if(iForkStatus<0){
        ZOO_ERROR("Unable to fork async worker %d: %s",i,strerror(errno));
        zSleep(1);
        i--;
      }
    }
    
    json_object *msg_obj;
    json_object *maps_obj;
    maps * map_c;
    json_object *req_format_jobj;
    maps * request_input_real_format;
    json_object *lenv_jobj;
    json_object *req_jobj;
    map * request_inputs;
    json_object *outputs_jobj;
    maps * request_output_real_format;

    char *msg;
    int c;
    int eres;
    char * service_identifier;

    while(1){
      /* Asynchronous mode */
      if( iMasterAsync != getpid()){
      reinit:
        setpgid(0,0);
        /* Handle every request from the queue */
        bind_amqp();
        bind_queue();
        while(1){
          init_consumer();
          c = consumer_amqp(&msg);
          if (c == 0)
            break;
          int consumed = consumer_ack_amqp(c);
          if(consumed<0){
            ZOO_ERROR("Unable to acknowledge the message!");
            return -1;
          }
          close_amqp();
          msg_obj = json_tokener_parse(msg);

          ZOO_TRACE("JSON message parsed %s",msg);

          map* pmReq=NULL;
          if(json_object_object_get_ex(msg_obj,"request_inputs",&req_jobj)){
            pmReq=jsonToMap(req_jobj);
          }
          map* pmLenv=NULL;
          if(json_object_object_get_ex(msg_obj,"main_lenv",&lenv_jobj)){
            pmLenv=jsonToMap(lenv_jobj);
          }

          free(msg);

          int iAsyncResult=runAsyncRequest(&pmsaConf,&pmLenv,&pmReq,msg_obj);
          json_object_put(msg_obj);

          if(pmLenv!=NULL){
            freeMap(&pmLenv);
            free(pmLenv);
          }
          if(pmReq!=NULL){
            freeMap(&pmReq);
            free(pmReq);
          }
          freeMaps(&pmsaConf);
          free(pmsaConf);
          //close_amqp();
          // json_object_put(req_jobj);
          // json_object_put(lenv_jobj);
          fclose(stderr);
          exit(iAsyncResult<0?1:0);
        }
        close_amqp();
      }
      else {
        ZOO_TRACE("Master async wait for async worker");
        int iStatus;
        pid_t iDead = wait(&iStatus);
        if(iDead<0){
          if(errno==EINTR)
            continue;
          if(errno!=ECHILD){
            ZOO_ERROR("Unexpected error while waiting for child process: %s", strerror(errno));
            zSleep(1);
            continue;
          }
        }
        else if(WIFSIGNALED(iStatus))
          ZOO_ERROR("Async worker %d killed by signal %d",(int)iDead,WTERMSIG(iStatus));
        if(iDead==iControlPid){
          ZOO_WARNING("Control process %d stopped, restart it",(int)iDead);
          zSleep(1000);
          iControlPid=forkControlProcess(pmsaConf);
          continue;
        }
        iForkStatus=fork();
        if(iForkStatus==0){
          ZOO_TRACE("Master async fork new async worker, reinit");
          goto reinit;
        }
        if(iForkStatus<0){
          ZOO_ERROR("Failed to fork new async worker: %s", strerror(errno));
          zSleep(1);
        }
        continue;
      }
      zSleep(1);
    }
  }
  else
    wait(0);
  return 0;
}
 
