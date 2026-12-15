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

          runAsyncRequest(&pmsaConf,&pmLenv,&pmReq,msg_obj);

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
          close_amqp();
          // json_object_put(req_jobj);
          // json_object_put(lenv_jobj);
          fclose(stderr);
          exit(0);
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
 
