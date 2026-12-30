/*
 * Author : Gérald FENOY
 *
 *  Copyright 2008-2024 GeoLabs SARL. All rights reserved.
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
 
extern "C" int yylex ();
extern "C" int crlex ();

#if defined(META_DB) || defined(USE_AMQP)
#include "ogrsf_frmts.h"
#if GDAL_VERSION_MAJOR >= 2
#include <gdal_priv.h>
#endif
#endif

#ifdef USE_OTB
#include "service_internal_otb.h"
#endif

#ifdef USE_R
#include "service_internal_r.h"
#endif

#ifdef USE_HPC
#include "service_internal_hpc.h"
#endif

#ifdef USE_PYTHON
#include "service_internal_python.h"
#endif

#include <libxml/tree.h>
#include <libxml/xmlmemory.h>
#include <libxml/parser.h>
#include <libxml/xpath.h>
#include <libxml/xpathInternals.h>

#include "ulinet.h"

#include <libintl.h>
#include <locale.h>
#include <string.h>

#include "service_internal.h"
#include "server_internal.h"
#include "response_print.h"
#include "request_parser.h"
#include "service.h"


#if defined(WIN32) || defined(USE_JSON)
#include "caching.h"
#endif
#include "sqlapi.h"

#ifdef META_DB
#include "meta_sql.h"
#endif

#ifdef USE_SAGA
#include "service_internal_saga.h"
#endif

#ifdef USE_JAVA
#include "service_internal_java.h"
#endif

#ifdef USE_PHP
#include "service_internal_php.h"
#endif

#ifdef USE_JS
#include "service_internal_js.h"
#endif

#ifdef USE_NODEJS
#include "service_internal_nodejs.h"
#endif

#ifdef USE_RUBY
#include "service_internal_ruby.h"
#endif

#ifdef USE_PERL
#include "service_internal_perl.h"
#endif

#ifdef USE_MONO
#include "service_internal_mono.h"
#endif

#if defined(USE_CALLBACK) || defined(USE_JSON)
#include "service_callback.h"
#endif

#ifdef USE_JSON
#include "service_json.h"
#include "json_tokener.h"
#include "json_object.h"
#include "json.h"
#endif

#ifdef USE_AMQP
#include "service_internal_amqp.h"
#include <sys/wait.h>
#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#endif

#include <dirent.h>
#include <signal.h>
#ifndef WIN32
#include <execinfo.h>
#endif
#include <unistd.h>
#ifndef WIN32
#include <dlfcn.h>
#include <libgen.h>
#else
#include <windows.h>
#include <direct.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#define pid_t int;
#endif
#include <fcntl.h>
#include <time.h>
#include <stdarg.h>

#include <libxml/tree.h>
#include <libxml/parser.h>
#include <libxml/xpath.h>
#include <libxml/xpathInternals.h>

#include <libxslt/xslt.h>
#include <libxslt/xsltInternals.h>
#include <libxslt/transform.h>
#include <libxslt/xsltutils.h>

#include "cgic.h"

#ifndef WIN32
extern char **environ;
#endif

#ifdef WIN32
extern "C"
{
  __declspec (dllexport) char *strcasestr (char const *pccA, char const *pccB)
#ifndef USE_MS
  {
    char *pcX = zStrdup (pccA);
    char *pcY = zStrdup (pccB);

    pcX = _strlwr (pcX);
    pcY = _strlwr (pcY);
    char *pcPos = strstr (pcX, pcY);
    char *pcRet = pcPos == NULL ? NULL : (char *) (pccA + (pos - pcX));
    free (pcX);
    free (pcY);
    return pcRet;
  };
#else
   ;
#endif
}
#endif

/**
 * Translation function for ZOO-Kernel
 */
#define _(String) dgettext ("zoo-kernel",String)
/**
 * Translation function for ZOO-Service
 */
#define __(String) dgettext ("zoo-service",String)

#ifdef WIN32
#ifndef PROGRAMNAME
#define PROGRAMNAME "zoo_loader.cgi"
#endif
#endif


/**
 * Close any sql backend connexion and call end_sql.
 *
 * @param pmsConf the maps pointer to the main configuration file
 * @see close_sql,end_sql
 */
void cleanUpSql(maps* pmsConf){
#if defined(META_DB) || defined(RELY_ON_DB)
  map* pmDsNb=getMapFromMaps(pmsConf,"lenv","ds_nb");
  if(pmDsNb!=NULL && atoi(pmDsNb->value)>1)
    close_sql(pmsConf,1);
  close_sql(pmsConf,0);
  end_sql();
#endif
}

/**
 * Replace a char by another one in a string
 *
 * @param pcOrigin the string to update
 * @param cToReplace the char to replace
 * @param cToReplaceBy the char that will be used
 */
void
translateChar (char *pcOrigin, char cToReplace, char cToReplaceBy)
{
  int i = 0, len = strlen (pcOrigin);
  for (i = 0; i < len; i++)
    {
      if (pcOrigin[i] == cToReplace)
        pcOrigin[i] = cToReplaceBy;
    }
}


/**
 * Create PID (SID) file referencing the OS process identifier (service id)
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param pcPath the path to store the sid file
 * @param pcUsid the usid value
 * @param pcExtension the file extension (sid or pid)
 * @param pcValue the value to be stored
 */
int createXidFile(maps* pmsConf,char* pcPath,char* pcUsid,const char* pcExtension,char* pcValue){
  char* pcaPath =
    (char *)
    malloc ((strlen (pcPath) + strlen (pcUsid) +
             strlen (pcExtension) + 3) * sizeof (char));
  char* pcaName = (char*) malloc(10*sizeof(char));
  sprintf (pcaPath, "%s/%s.%s", pcPath, pcUsid,pcExtension);
  sprintf (pcaName, "file.%s", pcExtension);
  setMapInMaps (pmsConf, "lenv", pcaName, pcaPath);
  FILE* pfFile = fopen (pcaPath, "w+");
  free(pcaPath);
  free(pcaName);
  if(pfFile!=NULL){
    fprintf(pfFile,"%s",pcValue);
    fflush(pfFile);
    fclose(pfFile);
  }else
    return 1;
  return 0;
}

/**
 * Create the PID and SID files referencing the OS process identifier and the
 * service id, respectively.
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param pcPath the path to store the files
 */
int createSPidFile(maps* pmsConf,char* pcPath){
  char acPid[32];
  map *pmUsid=getMapFromMaps(pmsConf,"lenv","usid");
  map *pmOsid=getMapFromMaps(pmsConf,"lenv","osid");
  snprintf(acPid,sizeof(acPid),"%d",zGetpid());
  if(createXidFile(pmsConf,pcPath,pmUsid->value,"sid",pmOsid->value)!=0)
    return 1;
  if(createXidFile(pmsConf,pcPath,pmUsid->value,"pid",acPid)!=0)
    return 1;
  return 0;
}

/**
 * Create a _lenv.cfg file containing the lenv map
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param pcPath the path to store the sid file
 * @param pcUsid the usid value
 * @param pcValue the value to be stored
 */
int createLenvFile(maps* pmsConf,char* pcPath,char* pcUsid){
  char *pcaPath =
    (char *) malloc ((strlen (pcPath) + strlen (pcUsid) + 12) * sizeof (char));
  sprintf (pcaPath, "%s/%s_lenv.cfg", pcPath, pcUsid);
  size_t iTmpPathLength=strlen(pcaPath)+32;
  char *pcaTmpPath=(char *) malloc (iTmpPathLength * sizeof (char));
  snprintf (pcaTmpPath, iTmpPathLength, "%s.%d.tmp", pcaPath, (int)zGetpid());
  maps* pmsLenv=getMaps(pmsConf,"lenv");
  dumpMapsToFile(pmsLenv,pcaTmpPath,1);
#ifdef WIN32
  zUnlink(pcaPath);
#endif
  if(rename(pcaTmpPath,pcaPath)!=0)
    zUnlink(pcaTmpPath);
  free(pcaTmpPath);
  free(pcaPath);
  return 0;
}

/**
 * Dump back the final file fbkp1 to fbkp
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param pcFileName the string corresponding to the name of the file
 * @param pcFileName1 the string corresponding to the name of the file
 */
int dumpBackFinalFile(maps* pmsConf,char* pcFileName,char* pcFileName1)
{
  FILE *pfFileIn = fopen (pcFileName1, "rb");
  if(pfFileIn==NULL)
    return -1;
#ifndef RELY_ON_DB
  semid sCurrentId = getShmLockId (pmsConf, 1);
  if (sCurrentId < 0){
    fclose(pfFileIn);
    return -1;
  }
  lockShm (sCurrentId);
#endif
  FILE *pfFileOut = fopen (pcFileName, "wb+");
  if(pfFileOut==NULL){
    fclose(pfFileIn);
    return -1;
  }
  fseek (pfFileIn, 0, SEEK_END);
  long lLength = ftell (pfFileIn);
  fseek (pfFileIn, 0, SEEK_SET);
  char *pcaTmp = (char *) malloc ((lLength + 1) * sizeof (char));
  fread (pcaTmp, lLength, 1, pfFileIn);
  fwrite (pcaTmp, 1, lLength, pfFileOut);
  fclose (pfFileIn);
  fclose (pfFileOut);
  free(pcaTmp);
  return 1;
}

/***
 * Checks if the env variable SERVICES_NAMESPACE is set;
 * if it is, the zooServicesNamespace map will be added to the conf map
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 */
int addServicesNamespaceToMap(maps** pmsConf){
  int iResult=0;
  int iCounter = 1;
  char **ppcOrig = environ;
  char *pcS=*ppcOrig;
  char* pcNamespaceName=NULL;

  if(ppcOrig!=NULL)
    for (; pcS; iCounter++ ) {
      // retrieving service workspace
      if(strstr(pcS,"=")!=NULL && strlen(strstr(pcS,"="))>1){
        if (strstr(pcS,"SERVICES_NAMESPACE")!=NULL){
          char* pcBasePosition=strchr(pcS,'=');
          if (strlen(pcBasePosition)>1) {
            pcNamespaceName = ++pcBasePosition;
#ifdef DEBUG
            fprintf(stderr,"zooServicesNamespace: %s\n",pcNamespaceName);
#endif

            // checking if namespace folder exists
            char *pcaNamespaceFolder = (char *) malloc(1024*sizeof(char));
            //memset(pcaNamespaceFolder, '\0', 1024);
            map *servicesNamespaceParentFolder = getMapFromMaps(*pmsConf, "servicesNamespace", "path");
            if(servicesNamespaceParentFolder!=NULL){
              sprintf(pcaNamespaceFolder, "%s/%s", servicesNamespaceParentFolder->value, pcNamespaceName);
              DIR *pdDir = opendir(pcaNamespaceFolder);
              if (pdDir) {
                // creating a zooServicesNamespace map
                // the map will contain the namespace name
                if(getMaps(*pmsConf,"zooServicesNamespace")==NULL){
                  maps *pmsTmp = createMaps("zooServicesNamespace");
                  pmsTmp->content = createMap ("namespace", pcNamespaceName);
                  addMapsToMaps(pmsConf, pmsTmp);
                  freeMaps(&pmsTmp);
                  free(pmsTmp);
                  pmsTmp=NULL;
                }else{
                  //setMapInMaps(*pmsConf,"lenv","namespace",pcNamespaceName);
                  setMapInMaps(*pmsConf,"zooServicesNamespace","namespace",pcNamespaceName);
                }
                //setMapInMaps(pmsConf,"zooServicesNamespace","path",pcaNamespaceFolder);
                closedir(pdDir);
              } else {
                map* pmaError=createMap("code","BadRequest");
                addToMap(pmaError,"message",_("The resource is not available"));
                printExceptionReportResponseJ(pmsConf,pmaError);
                iResult = 1;
                freeMap(&pmaError);
                free(pmaError);
              }
              free(pcaNamespaceFolder);
            }
          }
        }
      }
      pcS = *(ppcOrig+iCounter);
    }
  return iResult;
}

/***
 * Updates the rootUrl property in the map m by concatenating the rootHost, the
 * namespace and the rootPath.
 *
 * @param m the conf maps containing the main.cfg and oas.cfg settings
 */
void setRootUrlMap(maps* pmConf){
    char *pcaRootUrl= NULL;
    map *zooServicesNamespaceMap = getMapFromMaps (pmConf,
                                                   "zooServicesNamespace",
                                                   "namespace");
    map* pmRootHost=getMapFromMaps(pmConf,"openapi","rootHost");
    map* pmRootPath=getMapFromMaps(pmConf,"openapi","rootPath");
    map* pmGlobalNamespace=getMapFromMaps(pmConf,"openapi","globalNamespace");
    if(pmGlobalNamespace==NULL){
      setMapInMaps(pmConf,"openapi","globalNamespace","anonymous");
      pmGlobalNamespace=getMapFromMaps(pmConf,"openapi","globalNamespace");
    }
#ifdef DEBUG
    fprintf (stderr, "zooServicesNamespaceMap: %s\n",
             zooServicesNamespaceMap->value);
    fprintf (stderr, "rootHost: %s\n", pmRootHost->value);
    fprintf (stderr, "rootPath: %s\n", pmRootPath->value);
#endif
    if (zooServicesNamespaceMap!=NULL && zooServicesNamespaceMap->value &&
        strcmp(zooServicesNamespaceMap->value,pmGlobalNamespace->value) != 0 ){
      if(pmRootHost!=NULL && pmRootPath!=NULL){
        pcaRootUrl=(char*)
          malloc((strlen(pmRootHost->value)+
                  strlen(pmRootPath->value)+
                  strlen(zooServicesNamespaceMap->value)+13)*sizeof(char));
        sprintf(pcaRootUrl,"%s/%s/%s",
                pmRootHost->value,
                zooServicesNamespaceMap->value,
                pmRootPath->value);
      }else
        if(pmRootPath!=NULL){
          pcaRootUrl=(char*)
            malloc(((strlen(pmRootPath->value)+
                     strlen(zooServicesNamespaceMap->value)+13)*sizeof(char)));
          sprintf(pcaRootUrl,"%s/%s",
                  zooServicesNamespaceMap->value, pmRootPath->value);
        }
    } else {
      if(pmRootHost!=NULL && pmRootPath!=NULL){
        pcaRootUrl=(char*)
          malloc((strlen(pmRootHost->value)+
                  strlen(pmRootPath->value)+13)*sizeof(char));
        sprintf(pcaRootUrl,"%s/%s",pmRootHost->value, pmRootPath->value);
      }else
        if(pmRootPath!=NULL){
          pcaRootUrl=(char*)
            malloc(((strlen(pmRootPath->value)+13)*sizeof(char)));
          sprintf(pcaRootUrl, "/%s",pmRootPath->value);
      }
    }
    if(pcaRootUrl!=NULL){
#ifdef DEBUG
      fprintf (stderr, "rootUrl: %s\n", pcaRootUrl);
#endif
      setMapInMaps(pmConf,"openapi","rootUrl",pcaRootUrl);
      free(pcaRootUrl);
    }
}

/**
 * Recursivelly parse zcfg starting from the ZOO-Kernel cwd.
 * Call the func function given in arguments after parsing the ZCFG file.
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param prRegistry the registry containing profiles hierarchy
 * @param pvDoc the root XML Node to add the sub-elements
 * @param pvNode the root XML Node to add the sub-elements
 * @param conf_dir the location of the main.cfg file (basically cwd)
 * @param prefix the current prefix if any, or NULL
 * @param saved_stdout the saved stdout identifier
 * @param level the current level (number of sub-directories to reach the
 * current path)
 * @param func a pointer to a function having 5 parameters
 *  (registry*, maps*, xmlDocPtr, xmlNodePtr, and service*).
 * @see inheritance, readServiceFile
 */
int
_recursReaddirF ( maps** ppmsConf, registry *prRegistry, void* pvDoc, void* pvNode, char *conf_dir,
                 char *prefix, int saved_stdout, int level,
                 void (func) (registry *, maps *, void*, void*, service *) )
{
  maps *m = *ppmsConf;
  struct dirent *dp;
  int scount = 0;
  xmlDocPtr doc=(xmlDocPtr) pvDoc;
  xmlNodePtr n=(xmlNodePtr) pvNode;
  map* pmContinue=getMapFromMaps(m,"lenv","can_continue");

  if (conf_dir == NULL)
    return 1;
  DIR *dirp = opendir (conf_dir);
  if (dirp == NULL)
    {
      if (level > 0)
        return 1;
      else
        return -1;
    }
  char tmp1[25];
  sprintf (tmp1, "sprefix_%d", level);
  char levels[17];
  sprintf (levels, "%d", level);
  setMapInMaps (m, "lenv", "level", levels);
  while ((dp = readdir (dirp)) != NULL)
    if ((dp->d_type == DT_DIR || dp->d_type == DT_LNK) && dp->d_name[0] != '.'
        && strstr (dp->d_name, ".") == NULL)
      {

        char *tmp =
          (char *) malloc ((strlen (conf_dir) + strlen (dp->d_name) + 2) *
                           sizeof (char));
        sprintf (tmp, "%s/%s", conf_dir, dp->d_name);

        if (prefix != NULL)
          {
            prefix = NULL;
          }
        prefix = (char *) malloc ((strlen (dp->d_name) + 2) * sizeof (char));
        sprintf (prefix, "%s.", dp->d_name);

        //map* tmpMap=getMapFromMaps(m,"lenv",tmp1);

        int res;
        if (prefix != NULL)
          {
            setMapInMaps (m, "lenv", tmp1, prefix);
            char levels1[17];
            sprintf (levels1, "%d", level + 1);
            setMapInMaps (m, "lenv", "level", levels1);
            res =
              _recursReaddirF (ppmsConf, prRegistry, doc, n, tmp, prefix, saved_stdout, level + 1,
                              func);
            sprintf (levels1, "%d", level);
            setMapInMaps (m, "lenv", "level", levels1);
            free (prefix);
            prefix = NULL;
          }
        else
          res = -1;
        free (tmp);
        if (res < 0)
          {
            closedir(dirp);
            return res;
          }
      }
    else
      {
        char* extn = strstr(dp->d_name, ".zcfg");
        if(dp->d_name[0] != '.' && extn != NULL && strlen(extn) == 5 && strlen(dp->d_name)>5)
          {
            int t;
            char tmps1[1024];
            memset (tmps1, 0, 1024);
            snprintf (tmps1, 1024, "%s/%s", conf_dir, dp->d_name);

            char *tmpsn = (char*)malloc((strlen(dp->d_name)-4)*sizeof(char));//zStrdup (dp->d_name);
            memset (tmpsn, 0, strlen(dp->d_name)-4);
            snprintf(tmpsn,strlen(dp->d_name)-4,"%s",dp->d_name);
            
            map* import = getMapFromMaps (m, IMPORTSERVICE, tmpsn);
            if (import == NULL || import->value == NULL || zoo_path_compare(tmps1, import->value) != 0 ) { // service is not in [include] block
              if(compareCnt(m,"serviceCntSkip","eupper") && compareCnt(m,"serviceCntLimit","lower")){
                service *s1 = createService();
                if (s1 == NULL)
                  {
                    zDup2 (saved_stdout, fileno (stdout));
                    errorException (ppmsConf, _("Unable to allocate memory"),
                                    "InternalError", NULL);
                    free(tmpsn);
                    closedir(dirp);
                    return -1;
                  }
#ifdef DEBUG
                fprintf (stderr, "#################\n%s\n#################\n",
                         tmps1);
#endif
                t = readServiceFile (m, tmps1, &s1, tmpsn);
                if ( t < 0 )
                  {
                    fflush(stderr);
                    fflush(stdout);
                    zDup2 (saved_stdout, fileno (stdout));
                    zClose(saved_stdout);
                    if(pmContinue!=NULL && strncasecmp(pmContinue->value,"false",4)==0){
                      map *tmp00 = getMapFromMaps (m, "lenv", "message");
                      char tmp01[1024];
                      if (tmp00 != NULL)
                        sprintf (tmp01, _("Unable to parse the ZCFG file: %s (%s)"),
                                 dp->d_name, tmp00->value);
                      else
                        sprintf (tmp01, _("Unable to parse the ZCFG file: %s."),
                                 dp->d_name);
                      errorException (ppmsConf, tmp01, "InternalError", NULL);
                    }
                    freeService (&s1);
                    free (s1);
                    free (tmpsn);
                    closedir(dirp);
                    return -1;
                  }
#ifdef DEBUG
                dumpService (s1);
                fflush (stdout);
                fflush (stderr);
#endif
                if(s1!=NULL)
                  inheritance(prRegistry,&s1);
                func (prRegistry, m, doc, n, s1);
                freeService (&s1);
                free (s1);
              }
              scount++;
#ifdef DRU_ENABLED
              bool bIsDeployUndeployService=serviceIsDRU(m,tmpsn);
              if(!bIsDeployUndeployService){
#endif
                if(!serviceIsFilter(m,tmpsn)){
                  updateCnt(m,"serviceCnt","incr");
                  updateCnt(m,"serviceCounter","incr");
                }
#ifdef DRU_ENABLED
              }
              free (tmpsn);
              tmpsn=NULL;
#endif
              if(compareCnt(m,"serviceCntLimit","equal")){
                // In case we are willing to count the number of services, we
                // can still continue and not return any value bellow
                if(getMapFromMaps(m,"lenv","serviceCntNext")==NULL)
                  setMapInMaps(m,"lenv","serviceCntNext","true");
                //(void) closedir (dirp);
                //return 1;
              }
            }
            if(tmpsn!=NULL)
              free(tmpsn);
          }
      }
  (void) closedir (dirp);
  return 1;
}

/**
 * Recursivelly parse zcfg from search path (services namespace and cwd).
 *
 * If the main cofiguration maps (pmsConf) get, in the openapi section, a
 * search_path key taking the value true, then the ZOO-Kernel default
 * search_path used for searching zcfg files (cwd) is used in addition to the
 * authenticated user namespace.
 *
 * @param ppmsConf the conf maps containing the main.cfg settings
 * @param prRegistry the registry containing profiles hierarchy
 * @param n the root XML Node to add the sub-elements
 * @param conf_dir the location of the main.cfg file (basically cwd)
 * @param prefix the current prefix if any, or NULL
 * @param saved_stdout the saved stdout identifier
 * @param level the current level (number of sub-directories to reach the
 * current path)
 * @param func a pointer to a function having 4 parameters
 *  (registry*, maps*, xmlNodePtr and service*).
 * @see recursReaddirF
 */
int
recursReaddirF ( maps** ppmsConf, registry *prRegistry, void* pvDoc, void* pvNode, char *conf_dir_,
                 char *prefix, int saved_stdout, int level,
                 void (func) (registry *, maps *, void*, void*, service *) )
{
  maps* pmsConf=*ppmsConf;
  map* pmHasSearchPath=getMapFromMaps(pmsConf,"main","search_path");
  // if services namespace is present in the map, conf_dir will
  // point to the namespace services path else it will point to
  // the default service path
  char conf_dir[1024];
  int res=0;
  getServicesNamespacePath(pmsConf,conf_dir_,conf_dir,1024);
  if(pmHasSearchPath!=NULL && strncasecmp(pmHasSearchPath->value,"true",4)==0){
    setMapInMaps(pmsConf,"lenv","can_continue","true");
    int res=_recursReaddirF(ppmsConf, prRegistry, pvDoc, pvNode, conf_dir_,prefix, saved_stdout,
                            level,func);
    if(strncmp(conf_dir,conf_dir_,strlen(conf_dir))!=0){

      setMapInMaps(pmsConf,"lenv","can_continue","false");
      res=_recursReaddirF(ppmsConf, prRegistry, pvDoc, pvNode, conf_dir,prefix, saved_stdout,
                          level,func);
    }
  }else{
    setMapInMaps(pmsConf,"lenv","can_continue","false");
    res=_recursReaddirF(ppmsConf, prRegistry, pvDoc, pvNode, conf_dir,prefix, saved_stdout,
                        level,func);
  }
  return res;
}


/**
 * When th zcfg file is not found, print error message and cleanup memory
 * Note this function does free the *ppmsConf memory.
 *
 * @param zooRegistry the populated registry
 * @param ppmsConf the maps pointer address to the content of main.cfg file
 * @param zcfg the zcfg file name
 * @param code the string determining the nature of the error
 * @param locator the string determining which parameter the error refer to
 * @param orig the service name
 * @param corig the current service name (in case multiple services was parsed)
 * @param funcError the function used to print the error back
 */
void exitAndCleanUp(registry* zooRegistry, maps** ppmsConf,
                    const char* zcfg,const char* code,const char* locator,
                    char* orig,char* corig,
                    void (funcError) (maps**, map*)){
  maps* m=*ppmsConf;
  map *tmp00 = getMapFromMaps (m, "lenv", "message");
  char tmp01[1024];
  if (tmp00 != NULL)
    sprintf (tmp01,
             _("Unable to parse the ZCFG file: %s (%s)"),
             zcfg, tmp00->value);
  else
    sprintf (tmp01,
             _("Unable to parse the ZCFG file: %s."),
             zcfg);
  
  map* errormap = createMap("text", tmp01);
  map* tmpMap=getMapFromMaps(m,"main","executionType");
  char* errorCode=(char*)code;
  if(tmpMap!=NULL && strncasecmp(tmpMap->value,"json",4)==0)
    errorCode=(char*)"NoSuchProcess";
  addToMap(errormap,"code", errorCode);
  addToMap(errormap,"locator", locator);
  funcError(&m,errormap);
  if(zooRegistry!=NULL){
    freeRegistry(&zooRegistry);
    free(zooRegistry);
  }
  xmlCleanupParser ();
  zooXmlCleanupNs ();
  freeMap(&errormap);
  free(errormap);
  freeMaps(&m);
  free(m);
  *ppmsConf=NULL;
}


/**
 * Parse the ZOO-Service ZCFG to fill the service datastructure
 *
 * @param zooRegistry the populated registry
 * @param pmsConf the maps pointer to the content of main.cfg file
 * @param spService the pointer to the service pointer to be filled
 * @param request_inputs the map pointer for http request inputs
 * @param pcDir the path where the ZCFG files are stored
 * @param cIdentifier the service identifier
 * @param funcError the error function to be used in case of error
 */
int _fetchService(registry* zooRegistry,maps** pmsConf,service** spService, map* request_inputs,char* pcDir,char* cIdentifier,void (funcError) (maps**, map*)){
  maps* m=*pmsConf;
  char* tmps1=(char*)malloc(1024*sizeof(char));
  map *r_inputs=NULL;
  service* s1=*spService;
  map* pmExecutionType=getMapFromMaps(m,"main","executionType");
  map* pmContinue=getMapFromMaps(m,"lenv","can_continue");
#ifdef META_DB
  int metadb_id=_init_sql(m,"metadb");
  if(getMapFromMaps(m,"lenv","dbIssue")!=NULL || metadb_id<=0){
    ZOO_ERROR("CONNECTING METADB");
  }
  if(metadb_id>0){
    *spService=extractServiceFromDb(m,cIdentifier,0);
    close_sql(m,metadb_id-1);
    ZOO_TRACE("Disconnect from MetaDB");
    s1=*spService;
  }
#endif
  map* import = getMapFromMaps (m, IMPORTSERVICE, cIdentifier);
  if (import != NULL && import->value != NULL) { 
    strncpy(tmps1, import->value, 1024);
    setMapInMaps (m, "lenv", "Identifier", cIdentifier);
    setMapInMaps (m, "lenv", "oIdentifier", cIdentifier);
  }
  else {
    snprintf (tmps1, 1024, "%s/%s.zcfg", pcDir, cIdentifier);
#ifdef DEBUG
    fprintf (stderr, "Trying to load %s\n", tmps1);
#endif
    if (strstr (cIdentifier, ".") != NULL && s1 == NULL)
      {
        setMapInMaps (m, "lenv", "oIdentifier", cIdentifier);
        char *identifier = zStrdup (cIdentifier);
        parseIdentifier (m, pcDir, identifier, tmps1);
        map *tmpMap = getMapFromMaps (m, "lenv", "metapath");
        if (tmpMap != NULL)
          addToMap (request_inputs, "metapath", tmpMap->value);
        free (identifier);
      }
    else
      {
        setMapInMaps (m, "lenv", "oIdentifier", cIdentifier);
        setMapInMaps (m, "lenv", "Identifier", cIdentifier);
      }
  }

  r_inputs = getMapFromMaps (m, "lenv", "Identifier");

#ifdef META_DB
  if(s1!=NULL){
    inheritance(zooRegistry,spService);
#ifdef USE_HPC_NESTEDOUTPUTS
    addNestedOutputs(spService);
#endif
  }else /* Not found in MetaDB */{
#endif
    *spService = createService();
    if (*spService == NULL)
      {
        freeMaps (&m);
        free (m);
        map* error=createMap("code","InternalError");
        if(pmExecutionType!=NULL && strncasecmp(pmExecutionType->value,"xml",3)==0){
            addToMap(error,"locator", "NULL");
            addToMap(error,"text",_("Unable to allocate memory"));
        }
        else{
          addToMap(error,"message",_("Unable to allocate memory"));
        }

        setMapInMaps(m,"lenv","status_code","404 Not Found");
        funcError(&m,error);
        freeMap(&error);
        free(error);
        free(tmps1);
        return 1;
      }

    int saved_stdout = zDup (fileno (stdout));
    zDup2 (fileno (stderr), fileno (stdout));
    int t = readServiceFile (m, tmps1, spService, cIdentifier);
    if(t>=0){
      inheritance(zooRegistry,spService);
#ifdef USE_HPC_NESTEDOUTPUTS
      addNestedOutputs(spService);
#endif
    }
    fflush(stderr);
    fflush (stdout);
    zDup2 (saved_stdout, fileno (stdout));
    zClose (saved_stdout);
    if ( t < 0 )
      {
        r_inputs = getMapFromMaps (m, "lenv", "oIdentifier");
        if( r_inputs!=NULL &&
            (pmContinue!=NULL && strncasecmp(pmContinue->value,"false",5)==0) ){
          char *tmpMsg = (char *) malloc (2048 + strlen (r_inputs->value));
          sprintf (tmpMsg,
                   _("The value for <identifier> seems to be wrong (%s). Please specify one of the processes in the list returned by a GetCapabilities request."),
                   r_inputs->value);
          map* error=createMap("code","NoSuchProcess");
          if(pmExecutionType!=NULL && strncasecmp(pmExecutionType->value,"xml",3)==0){
            addToMap(error,"locator", "identifier");
            addToMap(error,"text",tmpMsg);
            addToMap(error,"code","InvalidParameterValue");
          }
          else{
            addToMap(error,"message",tmpMsg);
          }
          //setMapInMaps(conf,"lenv","status_code","404 Bad Request");
#ifdef LOG_CONSOLE_ENABLED
          logConsoleMessage(tmpMsg);
#endif
          funcError(&m,error);

          //errorException (&m, tmpMsg, "InvalidParameterValue", "identifier");
          free(tmpMsg);
          freeService(spService);
          free(*spService);
          *spService = NULL;
          freeMap(&error);
          free(error);
          free(tmps1);
          //freeMaps (&m);
          //free (m);
          return 1;
        }
        freeService(spService);
        free(*spService);
        *spService = NULL;
        free(tmps1);
        return 1;
      }
#ifdef META_DB
  }
#endif
  free(tmps1);
  return 0;
}

/**
 * Put back the lenv.message value saved before a lookup that is allowed to
 * fail (or remove the key when it did not exist).
 *
 * @param pmsConf the maps pointer to the content of main.cfg file
 * @param pcaSaved the saved value (freed here) or NULL if there was none
 */
static void restoreLenvMessage(maps* pmsConf,char* pcaSaved){
  if(pcaSaved!=NULL){
    setMapInMaps(pmsConf,"lenv","message",pcaSaved);
    free(pcaSaved);
    return;
  }
  maps* pmsLenv=getMaps(pmsConf,"lenv");
  if(pmsLenv==NULL)
    return;
  map** ppmCursor=&pmsLenv->content;
  while(*ppmCursor!=NULL){
    if(strcasecmp((*ppmCursor)->name,"message")==0){
      map* pmRemoved=*ppmCursor;
      *ppmCursor=pmRemoved->next;
      pmRemoved->next=NULL;
      freeMap(&pmRemoved);
      free(pmRemoved);
      return;
    }
    ppmCursor=&(*ppmCursor)->next;
  }
}

/**
 * Parse the ZOO-Service ZCFG to fill the service datastructure
 *
 * @param zooRegistry the populated registry
 * @param pmsConf the maps pointer to the content of main.cfg file
 * @param spService the pointer to the service pointer to be filled
 * @param request_inputs the map pointer for http request inputs
 * @param pcDir the path where the ZCFG files are stored
 * @param cIdentifier the service identifier
 * @param funcError the error function to be used in case of error
 */
int fetchService(registry* zooRegistry,maps** pmsConf,service** spService, map* request_inputs,char* pcDir,char* cIdentifier,void (funcError) (maps**, map*)){
  maps* m=*pmsConf;
  map* pmHasSearchPath=getMapFromMaps(m,"main","search_path");
  // if services namespace is present in the map, conf_dir will
  // point to the namespace services path else it will point to
  // the default service path
  char conf_dir[1024];
  int res=0;
  getServicesNamespacePath(m,pcDir,conf_dir,1024);
  if(pmHasSearchPath!=NULL && strncasecmp(pmHasSearchPath->value,"true",4)==0){
    if(strncmp(conf_dir,pcDir,strlen(pcDir))==0)
      setMapInMaps(m,"lenv","can_continue","false");
    else
      setMapInMaps(m,"lenv","can_continue","true");
    // The lookup in the namespace folder may fail (e.g. securityOut or
    // Notify only exist in pcDir): readServiceFile then sets lenv.message
    // to "file not found", which would replace the message of the error
    // being reported (a failed DeployProcess, for instance). Keep it.
    map* pmMessage=getMapFromMaps(m,"lenv","message");
    char* pcaSavedMessage=(pmMessage!=NULL && pmMessage->value!=NULL)?zStrdup(pmMessage->value):NULL;
    res=_fetchService(zooRegistry, &m, spService, request_inputs, conf_dir,
                      cIdentifier, funcError);
    if(res!=0 && strncmp(conf_dir,pcDir,strlen(pcDir))!=0){
      setMapInMaps(m,"lenv","can_continue","false");
      res=_fetchService(zooRegistry, &m, spService, request_inputs, pcDir,
                        cIdentifier, funcError);
      if(res==0){
        restoreLenvMessage(m,pcaSavedMessage);
        pcaSavedMessage=NULL;
      }
    }
    if(pcaSavedMessage!=NULL)
      free(pcaSavedMessage);
  }else{
    setMapInMaps(m,"lenv","can_continue","false");
    res=_fetchService(zooRegistry, &m, spService, request_inputs, conf_dir,
                      cIdentifier, funcError);
  }
  return res;
}

/**
 * Search services from various possible sources 
 *
 * @param zopRegistry the populated registry
 * @param ppmsConf the maps pointer to the content of main.cfg file
 * @param r_inputs the service(s) name(s)
 * @param func the function used to print the result back
 * @param doc the xml document or NULL (for json)
 * @param n the xmlNode of JSON object pointer to the current element
 * @param conf_dir the directory where the main.cfg has been found
 * @param request_inputs the map pointer to the request KVP if any
 * @param funcError the function used to print the error back
 * @return 0 in case of success, 1 otherwise
 * @see exitAndCleanUp
 */
int _fetchServicesForDescription(registry* zooRegistry, maps** ppmsConf, char* r_inputs,
                                void (func) (registry *, maps *, void*, void*, service *),
                                void* doc, void* n, char *conf_dir, map* request_inputs,
                                void (funcError) (maps**, map*) ){
  char *orig = zStrdup (r_inputs);
  maps* m=*ppmsConf;
  service* s1=NULL;
  int saved_stdout = zDup (fileno (stdout));
  int t;
  int scount = 0;
  struct dirent *dp;
  map* pmContinue=getMapFromMaps(m,"lenv","can_continue");
  zDup2 (fileno (stderr), fileno (stdout));
  if (strcasecmp ("all", orig) == 0)
    {
      maps* imports = getMaps(m, IMPORTSERVICE); 
      if (imports != NULL) {       
        map* zcfg = imports->content;
            
        while (zcfg != NULL) {
          if (zcfg->value != NULL) {
            service* svc = createService();
            if (svc == NULL || readServiceFile(m, zcfg->value, &svc, zcfg->name) < 0) {
              // pass over silently
              if (svc != NULL) {
                freeService(&svc);
                free(svc);
              }
              zcfg = zcfg->next;
              continue;
            }
            inheritance(zooRegistry, &svc);
#ifdef USE_HPC_NESTEDOUTPUTS
            addNestedOutputs(&svc);
#endif

            func(zooRegistry, m, doc, n, svc);
            freeService(&svc);
            free(svc);
          }
          zcfg = zcfg->next;
        }
      }
      int iRes = _recursReaddirF (ppmsConf, zooRegistry, doc, n, conf_dir, NULL, saved_stdout, 0,
                          func);
      if (iRes < 0){
        fflush(stdout);
        fflush(stderr);
        zDup2 (saved_stdout, fileno (stdout));
        zClose(saved_stdout);
        free (orig);
        return 1;
      }
#ifdef META_DB
      fetchServicesFromDb(zooRegistry,m,doc,n,func,0);
#endif
    }
  else
    {
      DIR *dirp = opendir (conf_dir);
      char *saveptr;
      char *tmps = strtok_r (orig, ",", &saveptr);

      char buff[256];
      char buff1[1024];
      while (tmps != NULL)
        {
          int hasVal = -1;
          char *corig = zStrdup (tmps);
          map* import = getMapFromMaps (m, IMPORTSERVICE, corig);
          if (import != NULL && import->value != NULL)
            {
#ifdef META_DB
              int metadb_id=_init_sql(m,"metadb");
              service* s2=NULL;
              if(metadb_id>0){
                s2=extractServiceFromDb(m,import->name,0);
                close_sql(m,metadb_id-1);
              }
              if(s2==NULL){
#endif
                s1 = createService();
                t = readServiceFile (m, import->value, &s1, import->name);

                if (t < 0) // failure reading zcfg
                  {
                    fflush(stdout);
                    fflush(stderr);
                    zDup2 (saved_stdout, fileno (stdout));
                    zClose(saved_stdout);
#ifdef META_DB
                    close_sql(m,metadb_id-1);
#endif
                    if(pmContinue!=NULL && strncasecmp(pmContinue->value,"false",5)==0)
                      exitAndCleanUp(zooRegistry, ppmsConf,
                                     tmps,"InvalidParameterValue","identifier",
                                     orig,corig,
                                     funcError);
                    if(s1!=NULL){
                      freeService(&s1);
                      free(s1);
                      s1 = NULL;
                    }
                    if(dirp!=NULL)
                      closedir (dirp);
                    free (orig);
                    free (corig);
                    return 1;
                  }
#ifdef DEBUG
                dumpService (s1);
#endif
                inheritance(zooRegistry,&s1);
#ifdef USE_HPC_NESTEDOUTPUTS
                addNestedOutputs(&s1);
#endif
                func (zooRegistry, m, doc, n, s1);
                freeService (&s1);
                free (s1);
                s1 = NULL;
                scount++;
                hasVal = 1;
#ifdef META_DB
              }
#endif
            }
          else if (strstr (corig, ".") != NULL)
            {
#ifdef META_DB
              int metadb_id=_init_sql(m,"metadb");
              if(getMapFromMaps(m,"lenv","dbIssue")!=NULL || metadb_id<=0){
                ZOO_ERROR("CONNECTING METADB");
              }
              service* s2=NULL;
              if(metadb_id>0){
                s2=extractServiceFromDb(m,corig,0);
                close_sql(m,metadb_id-1);
              }
              if(s2!=NULL){
                inheritance(zooRegistry,&s2);
#ifdef USE_HPC_NESTEDOUTPUTS
                addNestedOutputs(&s2);
#endif
                func (zooRegistry,m, doc, n, s2);
                freeService (&s2);
                free (s2);
                s2 = NULL;
                hasVal = 1;
              }else{
#endif
              parseIdentifier (m, conf_dir, corig, buff1);
              map *tmpMap = getMapFromMaps (m, "lenv", "metapath");
              if (tmpMap != NULL)
                addToMap (request_inputs, "metapath", tmpMap->value);
              map *tmpMapI = getMapFromMaps (m, "lenv", "Identifier");
              s1 = createService();
              if (tmpMapI == NULL){
                setMapInMaps (m, "lenv", "message", _("Invalid identifier"));
                t=-1;
              }else
                t = readServiceFile (m, buff1, &s1, tmpMapI->value);
              if (t < 0)
                {
                  fflush (stdout);
                  fflush (stderr);
                  zDup2 (saved_stdout, fileno (stdout));
                  zClose(saved_stdout);
                  if(pmContinue!=NULL && strncasecmp(pmContinue->value,"false",5)==0)
                    exitAndCleanUp(zooRegistry, ppmsConf,
                                   tmps,"InvalidParameterValue","identifier",
                                   orig,corig,
                                   funcError);
                  if(s1!=NULL){
                    freeService(&s1);
                    free(s1);
                    s1 = NULL;
                  }
                  if(dirp!=NULL)
                    closedir (dirp);
                  free (orig);
                  free (corig);
                  return 1;
                }
#ifdef DEBUG
              dumpService (s1);
#endif
              inheritance(zooRegistry,&s1);
#ifdef USE_HPC_NESTEDOUTPUTS
              addNestedOutputs(&s1);
#endif
              func (zooRegistry, m, doc, n, s1);
              freeService (&s1);
              free (s1);
              s1 = NULL;
              scount++;
              hasVal = 1;
              setMapInMaps (m, "lenv", "level", "0");
#ifdef META_DB
              }
#endif
            }
          else
            {
#ifdef META_DB
              int metadb_id=_init_sql(m,"metadb");
              //FAILED CONNECTING DB
              if(getMapFromMaps(m,"lenv","dbIssue")!=NULL || metadb_id<=0){
                ZOO_ERROR("CONNECTING METADB");
              }
              service* s2=NULL;
              if(metadb_id>0){
                s2=extractServiceFromDb(m,corig,0);
                close_sql(m,metadb_id-1);
              }
              if(s2!=NULL){
                inheritance(zooRegistry,&s2);
#ifdef USE_HPC_NESTEDOUTPUTS
                addNestedOutputs(&s2);
#endif
                func (zooRegistry,m, doc, n, s2);
                freeService (&s2);
                free (s2);
                s2 = NULL;
                hasVal = 1;
              }else /*TOTO*/{
#endif
                memset (buff, 0, 256);
                snprintf (buff, 256, "%s.zcfg", corig);
                memset (buff1, 0, 1024);
#ifdef DEBUG
                printf ("\n#######%s\n########\n", buff);
#endif
                while ((dp = readdir (dirp)) != NULL)
                  {
                    if (strcasecmp (dp->d_name, buff) == 0)
                      {
                        memset (buff1, 0, 1024);
                        snprintf (buff1, 1024, "%s/%s", conf_dir,
                                  dp->d_name);
                        s1 = createService();
                        if (s1 == NULL)
                          {
                            fflush (stdout);
                            fflush (stderr);
                            zDup2 (saved_stdout, fileno (stdout));
                            zClose(saved_stdout);
                            map* errormap = createMap("text", _("Unable to allocate memory"));
                            addToMap(errormap,"code", "InternalError");
                            addToMap(errormap,"locator", "NULL");
                            funcError(&m,errormap);
                            if(dirp!=NULL)
                              closedir (dirp);
                            freeMap(&errormap);
                            free(errormap);
                            free (orig);
                            free (corig);
                            return -1;
                          }
#ifdef DEBUG_SERVICE_CONF
                        fprintf
                          (stderr,"#################\n(%s) %s\n#################\n",
                           r_inputs->value, buff1);
#endif
                        char *tmp0 = zStrdup (dp->d_name);
                        tmp0[strlen (tmp0) - 5] = 0;
                        t = readServiceFile (m, buff1, &s1, tmp0);
                        free (tmp0);
                        if (t < 0)
                          {
                            fflush (stdout);
                            fflush (stderr);
                            zDup2 (saved_stdout, fileno (stdout));
                            zClose(saved_stdout);
                            if(pmContinue!=NULL && strncasecmp(pmContinue->value,"false",5)==0)
                              exitAndCleanUp(zooRegistry, ppmsConf,
                                             buff,"InternalError","NULL",
                                             orig,corig,
                                             funcError);
                            if(s1!=NULL){
                              freeService(&s1);
                              free(s1);
                              s1 = NULL;
                            }
                            if(dirp!=NULL)
                              closedir (dirp);
                            free (orig);
                            free (corig);
                            return 1;
                          }
#ifdef DEBUG
                        dumpService (s1);
#endif
                        inheritance(zooRegistry,&s1);
#ifdef USE_HPC_NESTEDOUTPUTS
                        addNestedOutputs(&s1);
#endif
                        func (zooRegistry,m, doc, n, s1);
                        freeService (&s1);
                        free (s1);
                        s1 = NULL;
                        scount++;
                        hasVal = 1;
                      }
                  }
#ifdef META_DB
              }
#endif
            }
          if (hasVal < 0)
            {
              fflush (stdout);
              fflush (stderr);
              zDup2 (saved_stdout, fileno (stdout));
              zClose(saved_stdout);
              if(pmContinue!=NULL && strncasecmp(pmContinue->value,"false",5)==0)
                  exitAndCleanUp(zooRegistry, ppmsConf,
                                 buff,"InvalidParameterValue","Identifier",
                                 orig,corig,
                                 funcError);
              fflush(stderr);
              fflush(stdout);
              if(dirp!=NULL)
                closedir (dirp);
              free (orig);
              free (corig);
              return 1;
            }
          rewinddir (dirp);
          tmps = strtok_r (NULL, ",", &saveptr);
          if (corig != NULL)
            free (corig);
        }
      if(dirp!=NULL)
        closedir (dirp);
    }
  fflush (stdout);
  fflush (stderr);
  zDup2 (saved_stdout, fileno (stdout));
  zClose(saved_stdout);
  free (orig);
  return 0;
}

/**
 * Search services from various possible sources 
 *
 * @param zopRegistry the populated registry
 * @param m the maps pointer to the content of main.cfg file
 * @param r_inputs the service(s) name(s)
 * @param func the function used to print the result back
 * @param doc the xml document or NULL (for json)
 * @param n the xmlNode of JSON object pointer to the current element
 * @param conf_dir the directory where the main.cfg has been found
 * @param request_inputs the map pointer to the request KVP if any
 * @param funcError the function used to print the error back
 * @return 0 in case of success, 1 otherwise
 */
int fetchServicesForDescription(registry* zooRegistry, maps** pmsConf, char* r_inputs,
                                void (func) (registry *, maps *, void*, void*, service *),
                                void* doc, void* n, char *pcDir, map* request_inputs,
                                void (funcError) (maps**, map*) ){
  maps* m=*pmsConf;
  map* pmHasSearchPath=getMapFromMaps(m,"main","search_path");
  // if services namespace is present in the map, conf_dir will
  // point to the namespace services path else it will point to
  // the default service path
  char* pcaConfDir=(char*) malloc(1024*sizeof(char));
  int res=0;
  getServicesNamespacePath(m,pcDir,pcaConfDir,1024);
  if(pmHasSearchPath!=NULL && strncasecmp(pmHasSearchPath->value,"true",4)==0){
    if(strncmp(pcaConfDir,pcDir,strlen(pcDir))!=0)
      setMapInMaps(m,"lenv","can_continue","true");
    else
      setMapInMaps(m,"lenv","can_continue","false");
    res=_fetchServicesForDescription(zooRegistry, &m, r_inputs, func, doc,
                                         n, pcaConfDir, request_inputs, funcError);
    if(res!=0 && m!=NULL && strncmp(pcaConfDir,pcDir,strlen(pcDir))!=0){
      setMapInMaps(m,"lenv","can_continue","false");
      res=_fetchServicesForDescription(zooRegistry, &m, r_inputs, func, doc,
                                       n, pcDir, request_inputs, funcError);
    }
  }else{
    setMapInMaps(m,"lenv","can_continue","false");
    res=_fetchServicesForDescription(zooRegistry, &m, r_inputs, func, doc,
                                     n, pcaConfDir, request_inputs, funcError);
  }
  free(pcaConfDir);
  *pmsConf = m;
  return res;
}

#ifdef USE_JSON
/**
 * Run every HTTP request to download inputs passed as reference
 *
 * @param conf the maps pointing to the main.cfg file content
 * @param inputs the maps pointing to the inputs provided in the request
 */
int loadHttpRequests(maps* conf,maps* inputs){
  // Resolve reference
  // TODO: add error gesture
  // TODO: add nested processes support
  int eres;
  maps* tmpMaps=getMaps(conf,"http_requests");
  if(tmpMaps!=NULL){
    map* lenMap=getMap(tmpMaps->content,"length");
    int len=0;
    int iArrayIndex=0;
    char *pcaPreviousInputName=NULL;
    if(lenMap!=NULL){
      len=atoi(lenMap->value);
    }
    HINTERNET hInternet;
    HINTERNET res;
    if(len>0)
      hInternet = InternetOpen (
#ifndef WIN32
                                (LPCTSTR)
#endif
                                "ZOO-Project WPS Client\0",
                                INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    for(int j=0;j<len;j++){
      map* tmpUrl=getMapArray(tmpMaps->content,"url",j);
      map* tmpInput=getMapArray(tmpMaps->content,"input",j);
      if(tmpInput!=NULL && tmpUrl!=NULL){
        maps* currentMaps=getMaps(inputs,tmpInput->value);
        if(pcaPreviousInputName==NULL)
          pcaPreviousInputName=zStrdup(tmpInput->value);
        else if(strcmp(pcaPreviousInputName,tmpInput->value)!=0){
          free(pcaPreviousInputName);
          pcaPreviousInputName=zStrdup(tmpInput->value);
          iArrayIndex=0;
        }
        if(loadRemoteFile(&conf,&currentMaps->content,&hInternet,tmpUrl->value)<0){
          free(pcaPreviousInputName);
          InternetCloseHandle(&hInternet);
          return -1;
        }
        if(getMap(currentMaps->content,"length")!=NULL){
          if(iArrayIndex==0){
            addIntToMap(currentMaps->content,"Order",hInternet.nb);
            addToMap(currentMaps->content,"Reference",tmpUrl->value);
          }else{
            addIntToMapArray(currentMaps->content,"Order",iArrayIndex,hInternet.nb);
            setMapArray(currentMaps->content,"Reference",iArrayIndex,tmpUrl->value);
          }
          iArrayIndex++;
        }else{
          addIntToMap(currentMaps->content,"Order",hInternet.nb);
          addToMap(currentMaps->content,"Reference",tmpUrl->value);
        }
      }
    }
    if(len>0){
      map* error=NULL;
      runHttpRequests(&conf,&inputs,&hInternet,&error);
      InternetCloseHandle(&hInternet);
    }
    if(pcaPreviousInputName!=NULL)
      free(pcaPreviousInputName);
  }
  return 0;
}
#endif

/**
 * Initialize environment sections, load env, and populate lenv and renv.
 *
 * @param conf the maps pointing to the main.cfg file content
 * @param request_inputs the map pointing to the request KVP 
 * @param cPath a string pointing to the cwd
 * @param request a string pointing to the request key (xrequest or jrequest)
 */
void initAllEnvironment(maps* conf,map* request_inputs,
                        const char* cPath,const char* request){
  // Define each env variable in runing environment
  maps *curs = getMaps (conf, "env");
  if (curs != NULL) {
    map *mapcs = curs->content;
    while (mapcs != NULLMAP)
      {
#ifndef WIN32
        setenv (mapcs->name, mapcs->value, 1);
        ZOO_TRACE("setenv (%s=%s)", mapcs->name, mapcs->value);
#else
        if (mapcs->value[strlen (mapcs->value) - 2] == '\r')
          {
            mapcs->value[strlen (mapcs->value) - 1] = 0;
          }
#ifdef DEBUG
        if (SetEnvironmentVariable (mapcs->name, mapcs->value) == 0)
          {
            fflush (stderr);
          }
        else
          {
            fflush (stderr);
          }
#else
        SetEnvironmentVariable (mapcs->name, mapcs->value);
#endif
        char *toto =
          (char *)
          malloc ((strlen (mapcs->name) + strlen (mapcs->value) +
                   2) * sizeof (char));
        sprintf (toto, "%s=%s", mapcs->name, mapcs->value);
        _putenv (toto);
#ifdef DEBUG
        fflush (stderr);
#endif
#endif

#ifdef DEBUG
        fprintf (stderr, "[ZOO: setenv (%s=%s)]\n", mapcs->name,
                 mapcs->value);
        fflush (stderr);
#endif
        mapcs = mapcs->next;
      }
  }

  int eres = SERVICE_STARTED;
  int cpid = zGetpid ();

  // Create a map containing a copy of the request map
  maps *_tmpMaps = createMaps("request");
  addMapToMap(&_tmpMaps->content,request_inputs);
  addMapsToMaps (&conf, _tmpMaps);
  freeMaps (&_tmpMaps);
  free (_tmpMaps);
  /**
   * Initialize the specific [lenv] section which contains runtime variables:
   * 
   *  - usid : it is an universally unique identifier  
   *  - osid : it is an idenfitication number 
   *  - sid : it is the process idenfitication number (OS)
   *  - uusid : it is an universally unique identifier 
   *  - status : value between 0 and 100 to express the  completude of 
   * the operations of the running service 
   *  - message : is a string where you can store error messages, in case 
   * service is failing, or o provide details on the ongoing operation.
   *  - cwd : the current working directory or servicePath if defined
   *  - soap : is a boolean value, true if the request was contained in a SOAP 
   * Envelop 
   *  - sessid : string storing the session identifier (only when cookie is 
   * used)
   *  - cgiSid : only defined on Window platforms (for being able to identify 
   * the created process)
   *
   */
  _tmpMaps = createMaps("lenv");
  char tmpBuff[100];
  struct ztimeval tp;
  if (zGettimeofday (&tp, NULL) == 0)
    sprintf (tmpBuff, "%i", (cpid + ((int) tp.tv_sec + (int) tp.tv_usec)));
  else
    sprintf (tmpBuff, "%i", (cpid + (int) time (NULL)));
  _tmpMaps->content = createMap ("osid", tmpBuff);
  sprintf (tmpBuff, "%i", cpid);
  addToMap (_tmpMaps->content, "sid", tmpBuff);
  char* tmpUuid=get_uuid();
  addToMap (_tmpMaps->content, "uusid", tmpUuid);
  addToMap (_tmpMaps->content, "usid", tmpUuid);
  free(tmpUuid);
  addToMap (_tmpMaps->content, "status", "0");
  map* cwdMap0=getMapFromMaps(conf,"main","servicePath");
  if(cwdMap0!=NULL){
    addToMap (_tmpMaps->content, "cwd", cwdMap0->value);
    addToMap (_tmpMaps->content, "rcwd", cPath);
  }
  else
    addToMap (_tmpMaps->content, "cwd", cPath);
  addToMap (_tmpMaps->content, "message", _("No message provided"));
  map *ltmp = getMap (request_inputs, "soap");
  if (ltmp != NULL)
    addToMap (_tmpMaps->content, "soap", ltmp->value);
  else
    addToMap (_tmpMaps->content, "soap", "false");

  // Parse the session file and add it to the main maps
  if (cgiCookie != NULL && strlen (cgiCookie) > 0)
    {
      map *pmTesting = getMapFromMaps (conf, "main", "cookiePrefix");
      parseCookie(&conf,cgiCookie);
      map *pmSessId=getMapFromMaps(conf,"cookies",
                                 (pmTesting==NULL?"ID":pmTesting->value));
      map *pmTmpPath = getMapFromMaps (conf, "main", "sessPath");
      if (pmTmpPath == NULL)
        pmTmpPath = getMapFromMaps (conf, "main", "tmpPath");
      if (pmSessId!=NULL && !isValidSessionId(pmSessId->value)){
        ZOO_WARNING(_("Ignoring invalid session identifier provided in cookie"));
        pmSessId=NULL;
      }
      if (pmSessId!=NULL && pmTmpPath!=NULL)
        {
          addToMap (_tmpMaps->content, "sessid", pmSessId->value);
          char session_file_path[1024];
          int iLen = snprintf (session_file_path, sizeof (session_file_path),
                               "%s/sess_%s.cfg", pmTmpPath->value,
                               pmSessId->value);
          if (iLen > 0 && (size_t) iLen < sizeof (session_file_path))
            {
              zStatStruct f_status;
              int istat = zStat(session_file_path, &f_status);
              if (istat == 0 && f_status.st_size > 0)
                {
                  maps *pmTmpSess = (maps *) malloc (MAPS_SIZE);
                  pmTmpSess->content = NULL;
                  pmTmpSess->child = NULL;
                  pmTmpSess->next = NULL;
                  int saved_stdout = zDup (fileno (stdout));
                  zDup2 (fileno (stderr), fileno (stdout));
                  conf_read (session_file_path, pmTmpSess);
                  addMapsToMaps (&conf, pmTmpSess);
                  freeMaps (&pmTmpSess);
                  fflush(stdout);
                  zDup2 (saved_stdout, fileno (stdout));
                  zClose(saved_stdout);
                  free (pmTmpSess);
                }
            }
          else
            ZOO_WARNING(_("Session file path too long, ignoring session"));
        }
    }
  addMapsToMaps (&conf, _tmpMaps);
  freeMaps (&_tmpMaps);
  free (_tmpMaps);

  maps* bmap=NULL;
#ifdef DEBUG
  dumpMap (request_inputs);
#endif
  int ei = 1;
  
  _tmpMaps = createMaps("renv");

#ifdef WIN32
  LPVOID orig = GetEnvironmentStrings();
  LPTSTR s = (LPTSTR) orig;
  
  while (*s != NULL) {
    char* env = strdup(s);
    char* delim = strchr(env,'=');
    if (delim != NULL) {
      char* val = delim+1;
      *delim = '\0';
      if(_tmpMaps->content == NULL) {
        _tmpMaps->content = createMap(env,val);
      }
      else {
        addToMap(_tmpMaps->content,env,val);
      }
    }
    s += strlen(s)+1;
  } 
  FreeEnvironmentStrings((LPCH)orig);
#else
  char **orig = environ;
  char *s=*orig;
  
  if(orig!=NULL)
    for (; s; ei++ ) {
      if(strstr(s,"=")!=NULL && strlen(strstr(s,"="))>1){
        int len=strlen(s);
        char* tmpName=zStrdup(s);
        char* tmpValue=strstr(s,"=")+1;
        char* tmpName1=(char*)malloc((1+(len-(strlen(tmpValue)+1)))*sizeof(char));
        snprintf(tmpName1,(len-strlen(tmpValue)),"%s",tmpName);
        if(_tmpMaps->content == NULL)
          _tmpMaps->content = createMap (tmpName1,tmpValue);
        else
          addToMap (_tmpMaps->content,tmpName1,tmpValue);
        free(tmpName1);
        free(tmpName);
      }
      s = *(orig+ei);
    }
#endif
  
  if(_tmpMaps->content!=NULL && getMap(_tmpMaps->content,"HTTP_COOKIE")!=NULL){
    addToMap(_tmpMaps->content,"HTTP_COOKIE1",&cgiCookie[0]);
  }
  if(strlen(cgiAuthType)>0){
    addToMap(_tmpMaps->content,"HTTP_AUTHORIZATION",cgiAuthType);
  }
  // Set the log level if defined in the ZOO_DEBUG_LEVEL environment variable
  if(_tmpMaps->content!=NULL && getMap(_tmpMaps->content,"ZOO_DEBUG_LEVEL")!=NULL){
    map* pmTmp=getMap(_tmpMaps->content,"ZOO_DEBUG_LEVEL");
    setMinZooLogLevel(pmTmp->value);
  }
  addMapsToMaps (&conf, _tmpMaps);
  freeMaps (&_tmpMaps);
  free (_tmpMaps);
  map* postRequest=getMap(request_inputs,request);
  if(postRequest!=NULL)
    setMapInMaps (conf, "renv", request, postRequest->value);
#ifdef WIN32
  char *cgiSidL = NULL;
  if (getenv ("CGISID") != NULL)
    addToMap (request_inputs, "cgiSid", getenv ("CGISID"));

  char* usidp;
  if ( (usidp = getenv("USID")) != NULL ) {
    setMapInMaps (conf, "lenv", "usid", usidp);
  }

  map *test1 = getMap (request_inputs, "cgiSid");
  if (test1 != NULL){
    cgiSid = zStrdup(test1->value);
    addToMap (request_inputs, "storeExecuteResponse", "true");
    addToMap (request_inputs, "status", "true");
    setMapInMaps (conf, "lenv", "osid", test1->value);
    //status = getMap (request_inputs, "status");
  }
  test1 = getMap (request_inputs, "usid");
  if (test1 != NULL){
    setMapInMaps (conf, "lenv", "usid", test1->value);
    setMapInMaps (conf, "lenv", "uusid", test1->value);
  }
#endif

}

/**
 * Signal handling function which simply call exit(0).
 *
 * @param sig the signal number
 */
void
donothing (int sig)
{
  ZOO_TRACE("Signal %d after the ZOO-Kernel returned result!", sig);
  exit (0);
}

/**
 * Signal handling function which create an ExceptionReport node containing the
 * information message corresponding to the signal number.
 *
 * @param sig the signal number
 */
void
sig_handler (int sig)
{
  
  char tmp[100];
  const char *ssig;
  switch (sig)
    {
    case SIGSEGV:
      ssig = "SIGSEGV";
      break;
    case SIGTERM:
      ssig = "SIGTERM";
      break;
    case SIGINT:
      ssig = "SIGINT";
      break;
    case SIGILL:
      ssig = "SIGILL";
      break;
    case SIGFPE:
      ssig = "SIGFPE";
      break;
    case SIGABRT:
      ssig = "SIGABRT";
      break;
    default:
      ssig = "UNKNOWN";
      break;
    }
  sprintf (tmp,
           _
           ("ZOO Kernel failed to process your request, receiving signal %d = %s "),
           sig, ssig);
  errorException (NULL, tmp, "InternalError", NULL);
#ifdef DEBUG
  fprintf (stderr, "Not this time!\n");
#endif
  exit (128+sig);
}

#ifdef USE_JSON
  /**
   * Signal handling function which create an ExceptionReport node containing the
   * information message corresponding to the signal number.
   *
   * @param sig the signal number
   */
void json_sig_handler (int sig){
  char tmp[100];
  const char *ssig;
  switch (sig)
    {
    case SIGSEGV:
      ssig = "SIGSEGV";
      break;
    case SIGTERM:
      ssig = "SIGTERM";
      break;
    case SIGINT:
      ssig = "SIGINT";
      break;
    case SIGILL:
      ssig = "SIGILL";
      break;
    case SIGFPE:
      ssig = "SIGFPE";
      break;
    case SIGABRT:
      ssig = "SIGABRT";
      break;
    default:
      ssig = "UNKNOWN";
      break;
    }
  sprintf (tmp,
           _
           ("ZOO Kernel failed to process your request, receiving signal %d = %s "),
           sig, ssig);
  map* tmpMap=createMap("decode","suze");
  maps* tmpMaps=createMaps("lenv");
  setMapInMaps(tmpMaps,"lenv","message",tmp);
  setMapInMaps(tmpMaps,"lenv","status","failed");
  printExceptionReportResponseJ(&tmpMaps,tmpMap);
  //errorException (NULL, tmp, "InternalError", NULL);
#ifdef DEBUG
  fprintf (stderr, "Not this time!\n");
#endif
  exit (128+sig);
}
  
#endif

/**
 * Register signals
 *
 * @param a function for handling signals
 * @see donothing
 */
void register_signals(void (func)(int)){
#ifndef USE_GDB
#ifndef WIN32
  signal (SIGCHLD, SIG_IGN);
#endif
  signal (SIGSEGV, func);
  signal (SIGTERM, func);
  signal (SIGINT, func);
  signal (SIGILL, func);
  signal (SIGFPE, func);
  signal (SIGABRT, func);
#endif
}

/**
 * Load a service provider and run the service function.
 *
 * @param myMap the conf maps containing the main.cfg settings
 * @param s1 the service structure
 * @param request_inputs map storing all the request parameters
 * @param inputs the inputs maps
 * @param ioutputs the outputs maps
 * @param eres the result returned by the service execution
 */
void
loadServiceAndRun (maps ** myMap, service * s1, map * request_inputs,
                   maps ** inputs, maps ** ioutputs, int *eres)
{
  char ntmp[1024];
  maps *m = *myMap;
  maps *request_output_real_format = *ioutputs;
  maps *request_input_real_format = *inputs;
  /**
   * Extract serviceType to know what kind of service should be loaded
   */
  char *serviceNamespacePath=NULL;
  if(request_output_real_format!=NULL){
    //memset(serviceNamespacePath,'\0',1024);
    map* zooServicesNamespaceMap= getMapFromMaps(m, "zooServicesNamespace", "namespace");
    map* zooServicesNamespacePathMap=getMapFromMaps(m,"servicesNamespace","path");

    if( zooServicesNamespaceMap && strlen(zooServicesNamespaceMap->value)>0 && zooServicesNamespacePathMap && strlen(zooServicesNamespacePathMap->value)>0){
      serviceNamespacePath=(char*)malloc(1024*sizeof(char));
      sprintf(serviceNamespacePath,"%s/%s",zooServicesNamespacePathMap->value,zooServicesNamespaceMap->value);
      setMapInMaps(m, "lenv","cwd", serviceNamespacePath);
    }
  }
  map *r_inputs = NULL;
  // Verify if the servicePath is defined in the main section of the 
  // main.cfg file
  map* cwdMap=getMapFromMaps(m,"main","servicePath");
  if(cwdMap!=NULL){
    sprintf(ntmp,"%s",cwdMap->value);
  }else{
    if(zGetCwd(ntmp,1024)==NULL){
      ZOO_DEBUG(_("Unable to get the current working directory"));
      if(serviceNamespacePath!=NULL)
        free(serviceNamespacePath);
      return;
    }
  }
  r_inputs = getMap (s1->content, "serviceType");
#ifdef DEBUG
  fprintf (stderr, "LOAD A %s SERVICE PROVIDER \n", r_inputs->value);
  fflush (stderr);
#endif

  map* libp = getMapFromMaps(m, "main", "libPath");

  if (r_inputs!=NULL && strlen (r_inputs->value) == 1
      && strncasecmp (r_inputs->value, "C", 1) == 0)
  {
    char *tmps1=(char*)malloc(1027*sizeof(char));
      if (libp != NULL && libp->value != NULL) {
          r_inputs = getMap (s1->content, "ServiceProvider");
          sprintf (tmps1, "%s/%s", libp->value, r_inputs->value);
#ifdef DEBUG
          fprintf (stderr, "libpath1 + service provider : %s/%s", libp->value, r_inputs->value);
#endif
      }
      else {
          r_inputs = getMap (request_inputs, "metapath");
          if (r_inputs != NULL)
              sprintf (tmps1, "%s/%s", ntmp, r_inputs->value);
          else
              sprintf (tmps1, "%s/", ntmp);

          char *altPath = zStrdup ( (serviceNamespacePath!=NULL)?serviceNamespacePath:tmps1);

          r_inputs = getMap (s1->content, "ServiceProvider");
          sprintf (tmps1, "%s/%s", altPath, r_inputs->value);
          free (altPath);
      }
#ifdef DEBUG
      fprintf (stderr, "Trying to load %s\n", tmps1);
#endif
#ifdef WIN32
      HINSTANCE so =
        LoadLibraryEx (tmps1, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
#else
      void *so = dlopen (tmps1, RTLD_LAZY);
#endif
#ifdef WIN32
      char* errstr = getLastErrorMessage();
#else
      char *errstr;
      errstr = dlerror ();
#endif
#ifdef DEBUG
          fprintf (stderr, "%s loaded (%s) \n", tmps1, errstr);
#endif
          free(tmps1);
      if (so != NULL)
        {
#ifdef DEBUG
          fprintf (stderr, "Library loaded %s \n", errstr);
          fprintf (stderr, "Service Shared Object = %s\n", r_inputs->value);
#endif
          r_inputs = getMap (s1->content, "serviceType");
#ifdef DEBUG
          dumpMap (r_inputs);
          fprintf (stderr, "%s\n", r_inputs->value);
          fflush (stderr);
#endif
          if (strncasecmp (r_inputs->value, "C-FORTRAN", 9) == 0)
            {
              r_inputs = getMap (request_inputs, "Identifier");
              char fname[1024];
              sprintf (fname, "%s_", r_inputs->value);
#ifdef DEBUG
              fprintf (stderr, "Try to load function %s\n", fname);
#endif
#ifdef WIN32
              typedef int (CALLBACK * execute_t) (char ***, char ***,
                                                  char ***);
              execute_t execute = (execute_t) GetProcAddress (so, fname);
#else
              typedef int (*execute_t) (char ***, char ***, char ***);
              execute_t execute = (execute_t) dlsym (so, fname);
#endif
#ifdef DEBUG
#ifdef WIN32
              errstr = getLastErrorMessage();
#else
              errstr = dlerror ();
#endif
              fprintf (stderr, "Function loaded %s\n", errstr);
#endif
              char main_conf[10][30][1024];
              char inputs[10][30][1024];
              char outputs[10][30][1024];
              for (int i = 0; i < 10; i++)
                {
                  for (int j = 0; j < 30; j++)
                    {
                      memset (main_conf[i][j], 0, 1024);
                      memset (inputs[i][j], 0, 1024);
                      memset (outputs[i][j], 0, 1024);
                    }
                }
              mapsToCharXXX (m, (char ***) main_conf);
              mapsToCharXXX (request_input_real_format, (char ***) inputs);
              mapsToCharXXX (request_output_real_format, (char ***) outputs);
              *eres =
                execute ((char ***) &main_conf[0], (char ***) &inputs[0],
                         (char ***) &outputs[0]);

#ifdef DEBUG
              fprintf (stderr, "Function run successfully \n");
#endif
              charxxxToMaps ((char ***) &outputs[0],
                             &request_output_real_format);
            }
          else
            {
#ifdef DEBUG
#ifdef WIN32
              errstr = getLastErrorMessage();
              fprintf (stderr, "Function %s failed to load because of %s\n",
                        r_inputs->value, errstr);
#endif
#endif
              r_inputs = getMapFromMaps (m, "lenv", "Identifier");
#ifdef DEBUG
              fprintf (stderr, "Try to load function %s\n", r_inputs->value);
#endif
              typedef int (*execute_t) (maps **, maps **, maps **);
#ifdef WIN32
              execute_t execute =
                (execute_t) GetProcAddress (so, r_inputs->value);
#else
              execute_t execute = (execute_t) dlsym (so, r_inputs->value);
#endif

              if (execute == NULL)
                {
#ifdef WIN32
                  errstr = getLastErrorMessage();
#else
                  errstr = dlerror ();
#endif
                  char *tmpMsg =
                    (char *) malloc (2048 + strlen (r_inputs->value));
                  sprintf (tmpMsg,
                           _
                           ("Error occurred while running the %s function: %s"),
                           r_inputs->value, errstr);
                  errorException (&m, tmpMsg, "InternalError", NULL);
                  free (tmpMsg);
#ifdef DEBUG
                  fprintf (stderr, "Function %s error %s\n", r_inputs->value,
                           errstr);
#endif
                  *eres = -1;
                  if(serviceNamespacePath!=NULL)
                    free(serviceNamespacePath);
                  return;
                }

#ifdef DEBUG
#ifdef WIN32
              errstr = getLastErrorMessage();
#else
              errstr = dlerror ();
#endif
              fprintf (stderr, "Function loaded %s\n", errstr);
#endif
              *eres =
                execute (&m, &request_input_real_format,
                         &request_output_real_format);
#ifdef DEBUG
              fprintf (stderr, "Function loaded and returned %d\n", eres);
              fflush (stderr);
#endif
            }
#ifdef WIN32
          *ioutputs = dupMaps (&request_output_real_format);
          FreeLibrary (so);
#else
          dlclose (so);
#endif
        }
      else
        {
      /**
       * Unable to load the specified shared library
       */
          char tmps[1024];
#ifdef WIN32
          errstr = getLastErrorMessage();
#else
          errstr = dlerror ();
#endif
          sprintf (tmps, _("Unable to load C Library %s"), errstr);
          errorException(&m,tmps,"InternalError",NULL);
          *eres = -1;
        }
    }
  else

#ifdef USE_HPC
  if (strncasecmp (r_inputs->value, "HPC", 3) == 0)
    {
      *eres =
        zoo_hpc_support (&m, request_inputs, s1,
                            &request_input_real_format,
                            &request_output_real_format);
    }
  else
#endif

#ifdef USE_SAGA
  if (strncasecmp (r_inputs->value, "SAGA", 4) == 0)
    {
      *eres =
        zoo_saga_support (&m, request_inputs, s1,
                            &request_input_real_format,
                            &request_output_real_format);
    }
  else
#endif

#ifdef USE_OTB
  if (strncasecmp (r_inputs->value, "OTB", 3) == 0)
    {
      *eres =
        zoo_otb_support (&m, request_inputs, s1,
                            &request_input_real_format,
                            &request_output_real_format);
    }
  else
#endif
#ifdef USE_PYTHON
  if (strncasecmp (r_inputs->value, "PYTHON", 6) == 0)
    {
      *eres =
        zoo_python_support (&m, request_inputs, s1,
                            &request_input_real_format,
                            &request_output_real_format);
    }
  else
#endif

#ifdef USE_R
  if (strncasecmp (r_inputs->value, "R", 6) == 0)
    {
      *eres =
        zoo_r_support (&m, request_inputs, s1,
                            &request_input_real_format,
                            &request_output_real_format);
    }
  else
#endif

#ifdef USE_JAVA
  if (strncasecmp (r_inputs->value, "JAVA", 4) == 0)
    {
      *eres =
        zoo_java_support (&m, request_inputs, s1, &request_input_real_format,
                          &request_output_real_format);
    }
  else
#endif

#ifdef USE_PHP
  if (strncasecmp (r_inputs->value, "PHP", 3) == 0)
    {
      *eres =
        zoo_php_support (&m, request_inputs, s1, &request_input_real_format,
                         &request_output_real_format);
    }
  else
#endif


#ifdef USE_PERL
  if (strncasecmp (r_inputs->value, "PERL", 4) == 0)
    {
      *eres =
        zoo_perl_support (&m, request_inputs, s1, &request_input_real_format,
                          &request_output_real_format);
    }
  else
#endif

#ifdef USE_JS
  if (strncasecmp (r_inputs->value, "JS", 2) == 0)
    {
      *eres =
        zoo_js_support (&m, request_inputs, s1, &request_input_real_format,
                        &request_output_real_format);
    }
  else
#endif

#ifdef USE_NODEJS
  if (strncasecmp (r_inputs->value, "NODEJS", 6) == 0)
    {
      *eres =
        zoo_nodejs_support (&m, request_inputs, s1, &request_input_real_format,
                        &request_output_real_format);
    }
  else
#endif

#ifdef USE_RUBY
  if (strncasecmp (r_inputs->value, "Ruby", 4) == 0)
    {
      *eres =
        zoo_ruby_support (&m, request_inputs, s1, &request_input_real_format,
                          &request_output_real_format);
    }
  else
#endif

#ifdef USE_MONO
  if (strncasecmp (r_inputs->value, "Mono", 4) == 0)
    {
      *eres =
        zoo_mono_support (&m, request_inputs, s1, &request_input_real_format,
                          &request_output_real_format);
    }
  else
#endif

    {
      char tmpv[1024];
      sprintf (tmpv,
               _
               ("Programming Language (%s) set in ZCFG file is not currently supported by ZOO Kernel.\n"),
               r_inputs->value);
      errorException (&m, tmpv, "InternalError", NULL);
      *eres = -1;
    }
  *myMap = m;
  if(request_output_real_format!=NULL)
    *ioutputs = request_output_real_format;
  if(serviceNamespacePath!=NULL)
    free(serviceNamespacePath);
}


/**
 * Set the security flag for the current request.
 * Set [lenv] secured_url to true in case the access should be secured,
 * false in other cases.
 *
 * @param pmsConf the maps pointing to the main.cfg file content
 * @param pcCgiQueryString the string containing the request
 */
void setSecurityFlags(maps* pmsConf,char* pcCgiQueryString){
  maps* pmsCurrentPath=getMaps(pmsConf,(strlen(pcCgiQueryString)>1?(pcCgiQueryString+1):"root"));
  int isSet=-1;
  if(pmsCurrentPath==NULL && strstr(pcCgiQueryString,"package")!=NULL)
    pmsCurrentPath=getMaps(pmsConf,"processes/{processId}/package");
  else if(pmsCurrentPath==NULL && strstr(pcCgiQueryString,"execution")!=NULL)
    pmsCurrentPath=getMaps(pmsConf,"processes/{processId}/execution");
  else if(pmsCurrentPath==NULL && strstr(pcCgiQueryString,"processes/")!=NULL)
    pmsCurrentPath=getMaps(pmsConf,"processes/{processId}");
  else if(pmsCurrentPath==NULL && strstr(pcCgiQueryString,"results/")!=NULL && strlen(pcCgiQueryString)>52)
    pmsCurrentPath=getMaps(pmsConf,"jobs/{jobId}/results/{outputId}");
  else if(pmsCurrentPath==NULL && strstr(pcCgiQueryString,"results")!=NULL)
    pmsCurrentPath=getMaps(pmsConf,"jobs/{jobId}/results");
  else if(pmsCurrentPath==NULL && strstr(pcCgiQueryString,"jobs/")!=NULL)
    pmsCurrentPath=getMaps(pmsConf,"jobs/{jobId}");
  if(pmsCurrentPath!=NULL){
    map* pmLength=getMap(pmsCurrentPath->content,"length");
    int iLength=1;
    int iCnt=0;
    if(pmLength!=NULL)
      iLength=atoi(pmLength->value);
    for(;iCnt<iLength;iCnt++){
      map* pmCurrentElement=getMapArray(pmsCurrentPath->content,"method",iCnt);
      if(pmCurrentElement!=NULL && strcasecmp(pmCurrentElement->value,cgiRequestMethod)==0){
        map* pmSecured=getMapArray(pmsCurrentPath->content,"secured",iCnt);
        if(pmSecured!=NULL)
          setMapInMaps(pmsConf,"lenv","secured_url","true");
        else
          setMapInMaps(pmsConf,"lenv","secured_url","false");
        return;
      }
    }
  }
  if(isSet==-1)
    setMapInMaps(pmsConf,"lenv","secured_url","false");
}

#define localPrintExceptionJ localPrintException

/**
 * Verify that a WPS request does not target a service listed in the
 * [hidden_wps_services] section of the main.cfg file.
 *
 * A hidden service can only be executed through WPS when the request comes
 * from an internal redirect of the web server (e.g. the htaccess RewriteRule
 * used to display the HTML pages): the ZOO_WPS_INTERNAL environment variable
 * (REDIRECT_ZOO_WPS_INTERNAL after a mod_rewrite internal redirect) must then
 * contain the service identifier. A client cannot set environment variables
 * (HTTP headers are prefixed with HTTP_).
 *
 * @param ppmsConf the maps pointing to the main.cfg file content
 * @param pccIdentifiers the comma-separated list of service identifiers
 * @param bAllowInternal accept internal redirects (Execute requests)
 * @return 0 if the request can continue, 1 if an exception was printed
 */
static int checkHiddenWpsServices(maps** ppmsConf,const char* pccIdentifiers,bool bAllowInternal){
  if(pccIdentifiers==NULL || getMaps(*ppmsConf,"hidden_wps_services")==NULL)
    return 0;
  char* pcaIdentifiers=zStrdup(pccIdentifiers);
  char* pcSavePtr=NULL;
  char* pcToken=strtok_r(pcaIdentifiers,",",&pcSavePtr);
  while(pcToken!=NULL){
    if(isHiddenWpsService(*ppmsConf,pcToken)==1){
      bool bInternal=false;
      if(bAllowInternal){
        const char* aacVariables[]={"REDIRECT_ZOO_WPS_INTERNAL","ZOO_WPS_INTERNAL",NULL};
        for(int i=0;aacVariables[i]!=NULL;i++){
          char* pcValue=getenv(aacVariables[i]);
          if(pcValue!=NULL && strcasecmp(pcValue,pcToken)==0)
            bInternal=true;
        }
      }
      if(!bInternal){
        ZOO_WARNING("WPS request for the hidden service %s rejected",pcToken);
        char *pcaMessage=(char*)malloc((2048+strlen(pcToken))*sizeof(char));
        sprintf(pcaMessage,
                _("The value for <identifier> seems to be wrong (%s). Please specify one of the processes in the list returned by a GetCapabilities request."),
                pcToken);
        errorException(ppmsConf,pcaMessage,"InvalidParameterValue","identifier");
        free(pcaMessage);
        free(pcaIdentifiers);
        return 1;
      }
    }
    pcToken=strtok_r(NULL,",",&pcSavePtr);
  }
  free(pcaIdentifiers);
  return 0;
}

/**
 * Invoke the execution of the security module in case security is activated
 *
 * @param ppmsConf the maps pointing to the main.cfg file content
 * @param pccType the string defining the process to execute ('in' or 'out')
 * @return 0 in case of success, 1 in case or error
 */
int ensureFiltered(maps** ppmsConf,const char* pccType){
  int eres=0;
  service* psaService=NULL;
  maps* pmsOsecurity=getMaps(*ppmsConf,"osecurity");
  map* pmPath=NULL;
  map* pmName=NULL;
  map* pmRun=NULL;
  int iLen=1;
  char* pcaName=(char*)malloc((strlen(pccType)+8)*sizeof(char));
  sprintf(pcaName,"filter_%s",pccType);
  maps* pmsSection=getMaps(*ppmsConf,pcaName);
  if(pmsSection==NULL){
    free(pcaName);
    return 0;
  }
  map* pmLength=getMap(pmsSection->content,"length");
  if(pmLength!=NULL)
    iLen=atoi(pmLength->value);
  if(strcasecmp(pccType,"out")==0){
    fflush(stdout);
    fflush(stderr);
  }
  for(int iCnt=0;iCnt<iLen;iCnt++){
    if(pmsSection!=NULL &&
       ((pmRun=getMapFromMaps(*ppmsConf,"lenv",pcaName))==NULL) &&
       ((pmPath=getMapArray(pmsSection->content,"path",iCnt))!=NULL) &&
       ((pmName=getMapArray(pmsSection->content,"service",iCnt))!=NULL)){
      if(fetchService(NULL,ppmsConf,&psaService,NULL,pmPath->value,pmName->value,printExceptionReportResponseJ)!=0){
        ZOO_ERROR("ERROR fetching the service");
        free(pcaName);
        return 1;
      }
      maps* pmsInputs=NULL;
      maps* pmsOutputs=NULL;
      loadServiceAndRun (ppmsConf, psaService, NULL,
                         &pmsInputs,
                         &pmsOutputs, &eres);
      freeService(&psaService);
      free(psaService);
      psaService=NULL;
      if(pmsInputs!=NULL){
        freeMaps(&pmsInputs);
        free(pmsInputs);
        pmsInputs=NULL;
      }
      if(pmsOutputs!=NULL){
        freeMaps(&pmsOutputs);
        free(pmsOutputs);
        pmsOutputs=NULL;
      }
      // Make sure to refresh pmsSection from the pmsConf updated from
      // the previous loadServiceAndRun invocation
      pmsSection=getMaps(*ppmsConf,pcaName);
      if(eres!=SERVICE_SUCCEEDED){
        setMapInMaps(*ppmsConf,"lenv",pcaName,"true");
        free(pcaName);
        return 1;
      }
    }
  }
  setMapInMaps(*ppmsConf,"lenv",pcaName,"true");
  free(pcaName);
  return 0;
}



#ifdef WIN32
/**
 * createProcess function: create a new process after setting some env variables
 */
void
createProcess (maps * m, map * request_inputs, service * s1, char *opts,
               int cpid, maps * inputs, maps * outputs)
{
  STARTUPINFO si;
  PROCESS_INFORMATION pi;
  ZeroMemory (&si, sizeof (si));
  si.cb = sizeof (si);
  ZeroMemory (&pi, sizeof (pi));
  char *tmp = (char *) malloc ((1024 + cgiContentLength) * sizeof (char));
  char *tmpq = (char *) malloc ((1024 + cgiContentLength) * sizeof (char));
  map *req = getMap (request_inputs, "request");
  map *id = getMap (request_inputs, "identifier");
  map *di = getMap (request_inputs, "DataInputs");

  // The required size for the dataInputsKVP and dataOutputsKVP buffers
  // may exceed cgiContentLength, hence a 2 kb extension. However, a 
  // better solution would be to have getMapsAsKVP() determine the required
  // buffer size before allocating memory.
  char *dataInputsKVP = getMapsAsKVP (inputs, cgiContentLength + 2048, 0);
  char *dataOutputsKVP = getMapsAsKVP (outputs, cgiContentLength + 2048, 1);
#ifdef DEBUG
  fprintf (stderr, "DATAINPUTSKVP %s\n", dataInputsKVP);
  fprintf (stderr, "DATAOUTPUTSKVP %s\n", dataOutputsKVP);
#endif
  map *sid = getMapFromMaps (m, "lenv", "osid");
  map *usid = getMapFromMaps (m, "lenv", "usid");
  map *r_inputs = getMapFromMaps (m, "main", "tmpPath");
  map *r_inputs1 = getMap (request_inputs, "metapath");
  
  int hasIn = -1;
  if (r_inputs1 == NULL)
    {
      r_inputs1 = createMap ("metapath", "");
      hasIn = 1;
    }
  map *r_inputs2 = getMap (request_inputs, "ResponseDocument");
  if (r_inputs2 == NULL)
    r_inputs2 = getMap (request_inputs, "RawDataOutput");
  map *tmpPath = getMapFromMaps (m, "lenv", "cwd");

  map *tmpReq = getMap (request_inputs, "xrequest");

  if(r_inputs2 != NULL && tmpReq != NULL) {
    const char key[] = "rfile=";
    char* kvp = (char*) malloc((FILENAME_MAX + strlen(key))*sizeof(char));
    char* filepath = kvp + strlen(key);
    strncpy(kvp, key, strlen(key));
    addToCache(m, tmpReq->value, tmpReq->value, "text/xml", strlen(tmpReq->value),
               filepath, FILENAME_MAX);
    if (filepath == NULL) {
      errorException( &m, _("Unable to cache HTTP POST Execute request."), "InternalError", NULL);
      return;
    }
    sprintf(tmp,"\"metapath=%s&%s&cgiSid=%s&usid=%s\"",
            r_inputs1->value,kvp,sid->value,usid->value);
    sprintf(tmpq,"metapath=%s&%s",
            r_inputs1->value,kvp);
    free(kvp);
  }
  else if (r_inputs2 != NULL)
    {
      sprintf (tmp,
               "\"metapath=%s&request=%s&service=WPS&version=1.0.0&Identifier=%s&DataInputs=%s&%s=%s&cgiSid=%s&usid=%s\"",
               r_inputs1->value, req->value, id->value, dataInputsKVP,
               r_inputs2->name, dataOutputsKVP, sid->value, usid->value);
      sprintf (tmpq,
               "metapath=%s&request=%s&service=WPS&version=1.0.0&Identifier=%s&DataInputs=%s&%s=%s",
               r_inputs1->value, req->value, id->value, dataInputsKVP,
               r_inputs2->name, dataOutputsKVP);
    }
  else
    {
      sprintf (tmp,
               "\"metapath=%s&request=%s&service=WPS&version=1.0.0&Identifier=%s&DataInputs=%s&cgiSid=%s&usid=%s\"",
               r_inputs1->value, req->value, id->value, dataInputsKVP,
               sid->value, usid->value);
      sprintf (tmpq,
               "metapath=%s&request=%s&service=WPS&version=1.0.0&Identifier=%s&DataInputs=%s",
               r_inputs1->value, req->value, id->value, dataInputsKVP,
               sid->value);
    }

  if (hasIn > 0)
    {
      freeMap (&r_inputs1);
      free (r_inputs1);
    }
  char *tmp1 = zStrdup (tmp);
  sprintf (tmp, "\"%s\" %s \"%s\"", PROGRAMNAME, tmp1, sid->value);
  free (dataInputsKVP);
  free (dataOutputsKVP);
#ifdef DEBUG
  fprintf (stderr, "REQUEST IS : %s \n", tmp);
#endif

  usid = getMapFromMaps (m, "lenv", "usid");
  if (usid != NULL && usid->value != NULL) {
    SetEnvironmentVariable("USID", TEXT (usid->value));
  }
  SetEnvironmentVariable ("CGISID", TEXT (sid->value));
  SetEnvironmentVariable ("QUERY_STRING", TEXT (tmpq));
  // knut: Prevent REQUEST_METHOD=POST in background process call to cgic:main
  // (process hangs when reading cgiIn):
  SetEnvironmentVariable("REQUEST_METHOD", "GET");
  SetEnvironmentVariable("CONTENT_TYPE", "text/plain");
  
  char clen[1000];
  sprintf (clen, "%d", strlen (tmpq));
  SetEnvironmentVariable ("CONTENT_LENGTH", TEXT (clen));

  // ref. https://msdn.microsoft.com/en-us/library/windows/desktop/ms684863%28v=vs.85%29.aspx
  if (!CreateProcess (NULL,             // No module name (use command line)
                      TEXT (tmp),       // Command line
                      NULL,             // Process handle not inheritable
                      NULL,             // Thread handle not inheritable
                      FALSE,            // Set handle inheritance to FALSE
                      CREATE_NO_WINDOW, // Apache won't wait until the end
                      NULL,             // Use parent's environment block
                      NULL,             // Use parent's starting directory
                      &si,              // Pointer to STARTUPINFO struct
                      &pi)              // Pointer to PROCESS_INFORMATION struct
    )
    {
#ifdef DEBUG
      fprintf (stderr, "CreateProcess failed (%d).\n", GetLastError ());
#endif
      if (tmp != NULL) {
        free(tmp);
      }
      if (tmpq != NULL) {
        free(tmpq);
      }
      return;
    }
  else
    {
#ifdef DEBUG
      fprintf (stderr, "CreateProcess successful (%d).\n\n\n\n",
               GetLastError ());
#endif
    }
  CloseHandle (pi.hProcess);
  CloseHandle (pi.hThread);

  if (tmp != NULL) {
    free(tmp);
  }
  if (tmpq != NULL) {
    free(tmpq);
  }
#ifdef DEBUG
  fprintf (stderr, "CreateProcess finished !\n");
#endif
}
#endif

/**
 * Parse the OpenAPI specification (oas.cfg) configuration file.
 *
 * @param pmsConfig the maps structure to hold the configuration
 * @param pccPath the base path for the configuration file
 * @param request_inputs the request parameters map
 * @return the parsed maps structure (freed by the caller), or NULL on failure
 */
maps* parseOpenApiConfig(maps* pmsConfig, const char* pccPath, map* request_inputs) {
  map* pmMetapath = getMapOrFill (&request_inputs, "metapath", "");
  char acConfFile[1024];
  maps* pmsaResult = (maps *) malloc (MAPS_SIZE);
  pmsaResult->content = NULL;
  pmsaResult->child = NULL;
  pmsaResult->next = NULL;
  snprintf (acConfFile, 1024, "%s/%s/oas.cfg", pccPath, pmMetapath->value);
  if (conf_read (acConfFile, pmsaResult) == 2) {
    free (pmsaResult);
    return NULL;
  }
  return pmsaResult;
}

/**
 * Process the request.
 *
 * @param inputs the request parameters map
 * @return 0 on sucess, other value on failure
 * @see conf_read,recursReaddirF
 */
int runRequest(map** inputs) {

  // Register basic handler for signals
  register_signals(sig_handler);
  
  map *r_inputs = NULL;
  map *request_inputs = *inputs;
#ifdef IGNORE_METAPATH
  addToMap(request_inputs, "metapath", "");
#endif

  maps *pmsaConfig = NULL;
  char *REQUEST = NULL;

  // Parsing service specfic configuration file
  pmsaConfig = (maps *) malloc (MAPS_SIZE);
  if (pmsaConfig == NULL) {
    return errorException (NULL, _("Unable to allocate memory"),
                            "InternalError", NULL);
  }
  pmsaConfig->content = NULL;
  pmsaConfig->child = NULL;
  pmsaConfig->next = NULL;
  char ntmp[1024];
#ifndef ETC_DIR
  if(zGetCwd(ntmp,1024)==NULL){
    ZOO_DEBUG(_("Unable to get the current working directory"));
    freeMaps(&pmsaConfig);
    free(pmsaConfig);
    return 1;
  }
#else
  sprintf(ntmp,"%s",ETC_DIR);
#endif
  r_inputs = getMapOrFill (&request_inputs, "metapath", "");

  char conf_file[10240];
  snprintf (conf_file, 10240, "%s/%s/main.cfg", ntmp, r_inputs->value);
  if (conf_read (conf_file, pmsaConfig) == 2) {
    errorException (NULL, _("Unable to load the main.cfg file."),
                    "InternalError", NULL);
    free (pmsaConfig);
    return 1;
  }
#ifdef DEBUG
  ZOO_DEBUG("***** BEGIN MAPS");
  dumpMaps (pmsaConfig);
  ZOO_DEBUG("***** END MAPS");
#endif


  maps* zooServicesNamespaceMap=getMaps(pmsaConfig,"zooServicesNamespace");

  //
  // Bind the following gettext domains: 
  //  * zoo-kernel: for the ZOO-Kernel messages
  //  * zoo-services: for the ZOO-Services messages
  //
  map *getPath = getMapFromMaps (pmsaConfig, "main", "gettextPath");
  if (getPath != NULL) {
    bindtextdomain ("zoo-kernel", getPath->value);
    bindtextdomain ("zoo-services", getPath->value);
  }
  else {
    bindtextdomain ("zoo-kernel", LOCALEDIR);
    bindtextdomain ("zoo-services", LOCALEDIR);
  }

  //
  // Manage our own error log file (usefull to separate standard apache debug
  // messages from the ZOO-Kernel ones but also for IIS users to avoid wrong 
  // headers messages returned by the CGI due to wrong redirection of stderr)
  //
  // This default configuration can be changed during the compilation of ZOO-kernel
  // by passing --with-log-console=yes to force logs of service executions on stderr
  //
  FILE *fstde = NULL;
  map *fstdem = getMapFromMaps (pmsaConfig, "main", "logPath");
  if (fstdem != NULL)
    fstde = freopen (fstdem->value, "a+", stderr);

  //
  // Language gesture
  //
  r_inputs = getMap (request_inputs, "language");
  if (r_inputs == NULL)
    r_inputs = getMap (request_inputs, "AcceptLanguages");
  if (r_inputs == NULL){
    // HTTP_ACCEPT_LANGUAGE
    char* pcAcceptLanguages=getenv("HTTP_ACCEPT_LANGUAGE");
    if(pcAcceptLanguages!=NULL){
      char* saveptr;
      char *tmps = strtok_r (pcAcceptLanguages, ",", &saveptr);
      while(tmps!=NULL){
        if(strstr(tmps,";")==NULL && isValidLang (pmsaConfig, tmps) >=0 ){
          setMapInMaps(pmsaConfig, "main", "language",tmps);
          break;
        }
        else{
          char* saveptr1;
          char *tmps1 = strtok_r (tmps, ";", &saveptr1);
          int hasValue=-1;
          while(tmps1!=NULL && isValidLang (pmsaConfig, tmps)  >=0 ){
            setMapInMaps(pmsaConfig, "main", "language",tmps1);
            hasValue=1;
            break;
            tmps1 = strtok_r (NULL, ";", &saveptr1);
          }
          if(hasValue>0)
            break;
        }
        tmps = strtok_r (NULL, ",", &saveptr);
      }
    }
  }
  if (r_inputs == NULL)
    r_inputs = getMapFromMaps (pmsaConfig, "main", "language");
  if (r_inputs != NULL)
    {
      if (isValidLang (pmsaConfig, r_inputs->value) < 0)
        {
          char tmp[1024];
          sprintf (tmp,
                   _
                   ("The value %s is not supported for the <language> parameter"),
                   r_inputs->value);
          errorException (&pmsaConfig, tmp, "InvalidParameterValue", "language");
          freeMaps (&pmsaConfig);
          free (pmsaConfig);
          free (REQUEST);
          return 1;

        }
      char *tmp = zStrdup (r_inputs->value);
      setMapInMaps (pmsaConfig, "main", "language", tmp);
#ifdef DEB
      char tmp2[12];
      sprintf (tmp2, "%s.utf-8", tmp);
      translateChar (tmp2, '-', '_');
      setlocale (LC_ALL, tmp2);
#else
      translateChar (tmp, '-', '_');
      setlocale (LC_ALL, tmp);
#endif
#ifndef WIN32
      setenv ("LC_ALL", tmp, 1);
#else
      char tmp1[13];
      sprintf (tmp1, "LC_ALL=%s", tmp);
      _putenv (tmp1);
#endif
      free (tmp);
    }
  else
    {
      setlocale (LC_ALL, "en_US");
#ifndef WIN32
      setenv ("LC_ALL", "en_US", 1);
#else
      char tmp1[13];
      sprintf (tmp1, "LC_ALL=en_US");
      _putenv (tmp1);
#endif
      setMapInMaps (pmsaConfig, "main", "language", "en-US");
    }
  setlocale (LC_NUMERIC, "C");
#ifndef WIN32
  setenv ("LC_NUMERIC", "C", 1);
#else
  char tmp1[17];
  sprintf (tmp1, "LC_NUMERIC=C");
  _putenv (tmp1);
#endif
  bind_textdomain_codeset ("zoo-kernel", "UTF-8");
  textdomain ("zoo-kernel");
  bind_textdomain_codeset ("zoo-services", "UTF-8");
  textdomain ("zoo-services");

  // SOAP gesture
  map *lsoap = getMap (request_inputs, "soap");
  if (lsoap != NULL && strcasecmp (lsoap->value, "true") == 0)
    setMapInMaps (pmsaConfig, "main", "isSoap", "true");
  else
    setMapInMaps (pmsaConfig, "main", "isSoap", "false");

  //
  // Set the serverAddress in the main section or in the lenv section depending 
  // on the proxied parameter.
  // It proxied is defined, the serverAddress is set in the lenv section.
  //
  if(strlen(cgiServerName)>0) {
    char tmpUrl[1024];
    if ( getenv("HTTPS") != NULL && strncmp(getenv("HTTPS"), "on", 2) == 0 ) {
      // Knut: check if non-empty instead of "on"?
      if ( strncmp(cgiServerPort, "443", 3) == 0 ) {
        sprintf(tmpUrl, "https://%s%s", cgiServerName, cgiScriptName);
      }
      else {
        sprintf(tmpUrl, "https://%s:%s%s", cgiServerName, cgiServerPort, cgiScriptName);
      }
    }
    else {
      if ( strncmp(cgiServerPort, "80", 2) == 0 ) {
        sprintf(tmpUrl, "http://%s%s", cgiServerName, cgiScriptName);
      }
      else {
        sprintf(tmpUrl, "http://%s:%s%s", cgiServerName, cgiServerPort, cgiScriptName);
      }
    }
#ifdef DEBUG
    ZOO_DEBUG(tmpUrl);
#endif
    if(getMapFromMaps(pmsaConfig,"main","proxied")==NULL)
      setMapInMaps(pmsaConfig,"main","serverAddress",tmpUrl);
    else
      setMapInMaps(pmsaConfig,"lenv","serverAddress",tmpUrl);
  }

  //
  // CORS Support
  //
  if(strncasecmp(cgiRequestMethod,"OPTIONS",7)==0){
    map* cors=getMapFromMaps(pmsaConfig,"main","cors");
    if(cors!=NULL && strncasecmp(cors->value,"true",4)==0){
      char *encoding=getEncoding(pmsaConfig);

      maps* pmsaOasConfig = parseOpenApiConfig(pmsaConfig, ntmp, request_inputs);
      if(cgiQueryString != NULL && pmsaOasConfig!=NULL){
        char* pcPath=cgiQueryString;
        if(strlen(cgiQueryString)==1)
          pcPath = (char*) "root";
        else
          pcPath = cgiQueryString + 1;
        char* pcaAllowHeader = NULL;
        char* pcaAcceptPost = NULL;
        const char* pccAcceptHeader=NULL;
        const char* pccTemplate=getOpenApiPathTemplate(pmsaOasConfig,pcPath);
        maps* pmsTmp=(pccTemplate!=NULL)?getMaps(pmsaOasConfig,pccTemplate):NULL;
        //maps* pmsTmp=getMaps(pmsaOasConfig,pcPath);
        if(pmsTmp!=NULL){
          map* pmLength=getMap(pmsTmp->content,"length");
          int iLen=1;
          if(pmLength!=NULL){
            iLen = atoi(pmLength->value);
          }
          for(int i=0;i<iLen;i++){
            map* pmItem=getMapArray(pmsTmp->content, "method", i);
            if(pmItem!=NULL){
              char* pcaMethod=zStrdup(pmItem->value);
              for(char* pcCursor=pcaMethod;*pcCursor!=0;pcCursor++)
                *pcCursor=toupper((unsigned char)*pcCursor);

              pccAcceptHeader=NULL;
              if(strcmp(pcaMethod,"POST")==0)
                pccAcceptHeader="Accept-Post";
              else if(strcmp(pcaMethod,"PUT")==0)
                pccAcceptHeader="Accept-Put";
              else if(strcmp(pcaMethod,"PATCH")==0)
                pccAcceptHeader="Accept-Patch";

              ZOO_DEBUG("Accept header: %s", pccAcceptHeader != NULL ? pccAcceptHeader : "(none)");

              if(pccAcceptHeader!=NULL){
                map* pmRequestBodyLength=getMapArray(pmsTmp->content,"requestBody_length",i);
                int iRequestBodyLength = 1;
                if(pmRequestBodyLength!=NULL)
                  iRequestBodyLength = atoi(pmRequestBodyLength->value);

                char* pcaRequestBodyItem = (char*) malloc(112 * sizeof(char));
                if(i>0)
                  sprintf(pcaRequestBodyItem, "requestBody_%d", i);
                else
                  sprintf(pcaRequestBodyItem, "requestBody");
                for(int j=0;j<iRequestBodyLength;j++){
                  map* pmRequestBodyItem=getMapArray(pmsTmp->content,pcaRequestBodyItem,j);
                  if(pmRequestBodyItem!=NULL){
                    maps* pmsRequestBodyItem = getMaps(pmsaOasConfig, pmRequestBodyItem->value);
                    if(pmsRequestBodyItem!=NULL){
                      map* pmType = getMap(pmsRequestBodyItem->content, "type");
                      if(pmType!=NULL){
                        ZOO_DEBUG("Request body type: %s", pmType->value);
                        if(pcaAcceptPost==NULL)
                          pcaAcceptPost = zStrdup(pmType->value);
                        else{
                          char* pcaTmp=zStrdup(pcaAcceptPost);
                          pcaAcceptPost = (char*) realloc(pcaAcceptPost, strlen(pcaTmp) + strlen(pmType->value) + 3);
                          sprintf(pcaAcceptPost, "%s, %s", pcaTmp, pmType->value);
                          free(pcaTmp);
                        }
                      }
                    }
                  }
                }
                if(pcaAcceptPost!=NULL){
                  setMapInMaps(pmsaConfig,"headers",pccAcceptHeader, pcaAcceptPost);
                  free(pcaAcceptPost);
                }
                free(pcaRequestBodyItem);
              }

              if(pcaAllowHeader==NULL)
                pcaAllowHeader = pcaMethod;
              else{
                char* pcaTmp=zStrdup(pcaAllowHeader);
                pcaAllowHeader = (char*) realloc(pcaAllowHeader, strlen(pcaTmp) + strlen(pcaMethod) + 3);
                sprintf(pcaAllowHeader, "%s, %s", pcaTmp, pcaMethod);
                free(pcaTmp);
                free(pcaMethod);
              }
            }
          }
        }
        if(pcaAllowHeader!=NULL){
          setMapInMaps(pmsaConfig,"headers","Allow",pcaAllowHeader);
          free(pcaAllowHeader);
        }
      }
      if(pmsaOasConfig!=NULL){
        freeMaps(&pmsaOasConfig);
        free(pmsaOasConfig);
      }
      printHeaders(&pmsaConfig);
      printf("Content-Type: text/plain; charset=%s\r\nStatus: 200 OK\r\n\r\n",encoding);
      printf(_("CORS is enabled.\r\n"));
      freeMaps (&pmsaConfig);
      free (pmsaConfig);
      fflush (stdout);
      return 3;
    }
  }

  //
  // Populate the Registry
  //
  char conf_dir_[1027];
  char conf_dir[1027];
  int t;
  char tmps1[1024];
  r_inputs = NULL;
  r_inputs = getMap (request_inputs, "metapath");
  map* cwdMap0=getMapFromMaps(pmsaConfig,"main","servicePath");
  if (r_inputs != NULL)
    if(cwdMap0!=NULL)
      snprintf (conf_dir_, 1027, "%s/%s", cwdMap0->value, r_inputs->value);
    else
      snprintf (conf_dir_, 1027, "%s/%s", ntmp, r_inputs->value);
  else
    if(cwdMap0!=NULL)
      snprintf (conf_dir_, 1027, "%s", cwdMap0->value);
    else
      snprintf (conf_dir_, 1027, "%s", ntmp);

  // Get the services namespace path
  getServicesNamespacePath(pmsaConfig,conf_dir_,conf_dir,1024);
#ifdef DEBUG
  //ZOO_DEBUG("conf_dir: %s", conf_dir_);
  fprintf (stderr, "conf_dir: %s\n", conf_dir_);
  fprintf (stderr, "new conf_dir: %s\n", conf_dir);
#endif
  map* reg = getMapFromMaps (pmsaConfig, "main", "registry");
  registry* zooRegistry=NULL;
  if(reg!=NULL){
#ifndef WIN32
    int saved_stdout = zDup (fileno (stdout));
    zDup2 (fileno (stderr), fileno (stdout));
#endif
    if(createRegistry (pmsaConfig,&zooRegistry,reg->value)<0){
      map *message=getMapFromMaps(pmsaConfig,"lenv","message");
      map *type=getMapFromMaps(pmsaConfig,"lenv","type");
#ifndef WIN32
      zDup2 (saved_stdout, fileno (stdout));
#endif
      errorException (&pmsaConfig, message->value,
                      type->value, NULL);
      return 0;
    }
#ifndef WIN32
    zDup2 (saved_stdout, fileno (stdout));
    zClose(saved_stdout);
#endif
  }

  int eres = SERVICE_STARTED;
  int cpid = zGetpid ();
  maps* bmap=NULL;
  char *fbkp, *fbkpid, *fbkpres, *fbkp1, *flog;
  FILE *f0, *f1;
  HINTERNET hInternet;
  memset(&hInternet,0,sizeof(HINTERNET));
  service *s1=NULL;
  maps *request_output_real_format = NULL;
  maps *request_input_real_format = NULL;

  if((strlen(cgiQueryString)>0 && cgiQueryString[0]=='/') /*&& strstr(cgiAccept,"json")!=NULL*/){
    //
    // OGC API - Processes starts here
    //
#ifndef USE_JSON
    errorException (&pmsaConfig, _("OGC API - Processes is not supported by this ZOO-Kernel, please contact the service provider."), "InternalError", NULL);
    return 1;
#else

#ifndef USE_GDB
#ifndef WIN32
    signal (SIGCHLD, SIG_IGN);
#endif
    signal (SIGSEGV, json_sig_handler);
    signal (SIGTERM, json_sig_handler);
    signal (SIGINT, json_sig_handler);
    signal (SIGILL, json_sig_handler);
    signal (SIGFPE, json_sig_handler);
    signal (SIGABRT, json_sig_handler);
#endif
    setMapInMaps(pmsaConfig,"main","executionType","json");
    // Create pcaCgiQueryString as a copy of the cgiQueryString if no parameter
    // was used.
    char *pcaCgiQueryString=NULL;
    if(strstr(cgiQueryString,"&")!=NULL){
      char tmp='&';
      char *token,*saveptr;
      int iCnt=0;
      token=strtok_r(cgiQueryString,"&",&saveptr);
      while(token!=NULL){
        if(iCnt>0){
          char *token1,*saveptr1;
          char *name=NULL;
          char *value=NULL;
          token1=strtok_r(token,"=",&saveptr1);
          while(token1!=NULL){
              if(name==NULL)
                name=zStrdup(token1);
              else
                value=url_decode(token1);
              token1=strtok_r(NULL,"=",&saveptr1);
          }
          addToMapA(request_inputs,name, value != NULL ? value : "");
          free(name);
          if(value!=NULL)
            free(value);
          name=NULL;
          value=NULL;
        }else{
          pcaCgiQueryString=zStrdup(token);
        }
        iCnt++;
        token=strtok_r(NULL,"&",&saveptr);
      }
    }
    if(pcaCgiQueryString==NULL)
      pcaCgiQueryString=zStrdup(cgiQueryString);

    // Parse the oas.cfg file
    maps* pmsaOasConfig = parseOpenApiConfig(pmsaConfig, ntmp, request_inputs);
    if (pmsaOasConfig == NULL) {
      errorException (NULL, _("Unable to load the oas.cfg file."),
                      "InternalError", NULL);
      return 1;
    }
    addMapsToMaps(&pmsaConfig,pmsaOasConfig);
    freeMaps(&pmsaOasConfig);
    free(pmsaOasConfig);
    initAllEnvironment(pmsaConfig,request_inputs,ntmp,"jrequest");
    setSecurityFlags(pmsaConfig,pcaCgiQueryString);
    // In case security is activated, then execute the security module
    if(ensureFiltered(&pmsaConfig,"in")!=0){
      maps* pmsTmp=getMaps(pmsaConfig,"lenv");
      map *pmError=NULL;
      if(pmsTmp!=NULL){
        addMapToMap(&pmError,pmsTmp->content);
      }
      if(pmError!=NULL)
        localPrintExceptionJ(&pmsaConfig,pmError);
      else
        localPrintExceptionJ(&pmsaConfig,pmsTmp->content);
      // Cleanup memory
      freeMaps(&pmsaConfig);
      free(pmsaConfig);
      free (REQUEST);
      map* pmTest=getMap(request_inputs,"shouldFree");
      if(pmTest!=NULL){
        freeMap (inputs);
        free (*inputs);
        *inputs=NULL;
        freeMap(&r_inputs);
        free (r_inputs);
        r_inputs=NULL;
      }
      free(pcaCgiQueryString);
      return 1;
    }

    char* pcaCgiContentType=zStrdup(cgiContentType);
    map* pmSupportMultipart=getMapFromMaps(pmsaConfig,"openapi","support_multipart");
    if(pmSupportMultipart!=NULL && strcmp(pmSupportMultipart->value,"true")==0){
      map* pmContentType=getMapFromMaps(pmsaConfig,"renv","CONTENT_TYPE");
      if (pmContentType != NULL &&
        strncasecmp(pmContentType->value, "multipart/related", 17) == 0) {
        char *pcBoundary = extractMimeParam(pmContentType->value, "boundary");
        char *pcStartId  = extractMimeParam(pmContentType->value, "start"); // RFC 2387
        map* pmRequest=getMapFromMaps(pmsaConfig,"renv","jrequest");
        if(handleCwlMultipartDeploy(pmsaConfig, pmRequest->value, strlen(pmRequest->value), pcBoundary, pcStartId)!=0){
          freeMaps(&pmsaConfig);
          free(pmsaConfig);
          free(pcaCgiQueryString);
          free(pcaCgiContentType);
          free(pcBoundary);
          free(pcStartId);
          return 1;
        }
        free(pcBoundary);
        free(pcStartId);
        free(pcaCgiContentType);
        pcaCgiContentType = zStrdup("application/cwl");
        // Need to invoke the CWL processing logic to pack the CWL content
        ensureFiltered(&pmsaConfig,"internal");
        setMapInMaps(pmsaConfig,"renv","CONTENT_TYPE","application/cwl");
        setMapInMaps(pmsaConfig,"request","Content-Type","application/cwl");
        pmRequest=getMapFromMaps(pmsaConfig,"renv","jrequest");
        if(pmRequest!=NULL){
          map* pmTmp=getMap(request_inputs,"jrequest");
          if(pmTmp!=NULL){
            free(pmTmp->value);
            pmTmp->value=zStrdup(pmRequest->value);
          }else
            addToMap(request_inputs,"jrequest",pmRequest->value);
        }
      }
    }

    // Ensure that the content type used is supported.
    bool bIsSupported=true;
    for(int iCnt=0;OAPIPSupportedContentTypes[iCnt]!=NULL;iCnt++){
      if(strcmp(pcaCgiContentType,OAPIPSupportedContentTypes[iCnt])==0){
        bIsSupported=true;
        break;
      }
      else
        bIsSupported=false;
    }
    if(!bIsSupported && strlen(pcaCgiContentType)>0){
      setMapInMaps(pmsaConfig,"headers","Status","415 Unsupported Media Type");
      errorException (&pmsaConfig, _("The Content-Type specified in the request is not supported by this ZOO-Kernel, please contact the service provider."), "UnsupportedMediaType", "Content-Type");
      free(pcaCgiContentType);
      free(pcaCgiQueryString);
      freeMaps(&pmsaConfig);
      free(pmsaConfig);
      return 1;
    }
    free(pcaCgiContentType);

    //
    // Verify if a filter_in was setting conf["lenv"]["response"] or
    // conf["lenv"]["response_generated_file"]. If yes, return its value
    // directly.
    //
    map* pmsResponse=getMapFromMaps(pmsaConfig,"lenv","response");
    map* pmsResponseFile=getMapFromMaps(pmsaConfig,"lenv","response_generated_file");
    if(pmsResponse!=NULL || pmsResponseFile!=NULL){
      printHeaders(&pmsaConfig);
      if(pmsResponseFile!=NULL){
        FILE* pfResponse=fopen(pmsResponseFile->value,"r");
        zStatStruct f_status;
        int s=zStat(pmsResponseFile->value, &f_status);
        if(pfResponse!=NULL && s==0 && f_status.st_size>0){
          char* pcaFcontent=(char*)malloc(sizeof(char)*(f_status.st_size+1));
          fread(pcaFcontent,f_status.st_size,sizeof(char),pfResponse);
          fclose(pfResponse);
          pfResponse=NULL;
          fwrite(pcaFcontent,sizeof(char),f_status.st_size,stdout);
          fflush(stdout);
          unlink(pmsResponseFile->value);
          free(pcaFcontent);
        }
        if(pfResponse!=NULL)
          fclose(pfResponse);
      }else{
        pmsResponseFile=getMapFromMaps(pmsaConfig,"lenv","response_generated_size");
        if(pmsResponseFile!=NULL){
          fwrite(pmsResponse->value,sizeof(char),atoi(pmsResponseFile->value),stdout);
          fflush(stdout);
        }else
          printf("%s",pmsResponse->value);
      }
      free(pcaCgiQueryString);
      freeMaps(&pmsaConfig);
      free(pmsaConfig);
      return 0;
    }

    setMapInMaps(pmsaConfig,"lenv","request_method",cgiRequestMethod);
    if(strncasecmp(cgiRequestMethod,"HEAD",4)==0){
      // HEAD request, return only the headers
      setMapInMaps(pmsaConfig,"lenv","request_method","GET");
      setMapInMaps(pmsaConfig,"lenv","no-content","true");
      setMapInMaps(pmsaConfig,"lenv","real_request_method","HEAD");
    }
#ifdef DRU_ENABLED
    //
    // Routes to OGC API - Processes - Part 2: Deploy, Replace, Undeploy (DRU)
    // retrieves the deploy service provider from main.cfg
    //
    map* deployServiceProvider=getMapFromMaps(pmsaConfig,"servicesNamespace","deploy_service_provider");
    map* undeployServiceProvider=getMapFromMaps(pmsaConfig,"servicesNamespace","undeploy_service_provider");
    if(((strncasecmp(cgiRequestMethod,"DELETE",6)==0 ||
        strncasecmp(cgiRequestMethod,"PUT",3)==0))
        && strstr(cgiQueryString,"/processes/")!=NULL
        && strlen(strstr(cgiQueryString,"/processes/"))>11
        && isValidProcessId(strstr(cgiQueryString,"/processes/")+11)==0){
      setMapInMaps(pmsaConfig,"lenv","status_code","404");
      map* pmaError=createMap("code","NoSuchProcess");
      addToMap(pmaError,"message",_("The specified process does not exist."));
      localPrintExceptionJ(&pmsaConfig,pmaError);
      freeMaps(&pmsaConfig);
      free(pmsaConfig);
      free (REQUEST);
      freeMap(&pmaError);
      free(pmaError);
      if(getMap(request_inputs,"shouldFree")!=NULL){
        freeMap(&request_inputs);
        free(request_inputs);
        request_inputs=NULL;
      }
      freeMap (inputs);
      free (*inputs);
      *inputs=NULL;
      free(pcaCgiQueryString);
      return 1;
    }
    //Change REQUEST_TYPE in case of Deploy/Undeploy of a Process
    if(strncasecmp(cgiRequestMethod,"DELETE",6)==0
       && strstr(cgiQueryString,"/processes/")!=NULL){
      if(undeployServiceProvider==NULL){
            setMapInMaps(pmsaConfig,"lenv","status_code","405");
            map* error=createMap("code","InvalidMethod");
            addToMap(error,"message",_("The request method used to access the current path is not supported (no service available to undeploy)."));
            localPrintExceptionJ(&pmsaConfig,error);
            // Cleanup memory
            freeMaps(&pmsaConfig);
            free(pmsaConfig);
            free (REQUEST);
            freeMap(&error);
            free(error);
            freeMap (inputs);
            free (*inputs);
            *inputs=NULL;
            free(pcaCgiQueryString);
            return 1;
      }
      free(pcaCgiQueryString);
      pcaCgiQueryString=(char*)malloc((strlen(undeployServiceProvider->value)+22)*sizeof(char));
      sprintf(pcaCgiQueryString,"/processes/%s/execution",undeployServiceProvider->value);
#ifndef USE_AMQP
      setMapInMaps(pmsaConfig,"lenv","noRunSql","false");
#endif
      setMapInMaps(pmsaConfig,"lenv","request_method","POST");
      if(strlen(strstr(cgiQueryString,"/processes/"))>11){
        char* pcaProcessId=zStrdup(strstr(cgiQueryString,"/processes/")+11);
        char newPath[1024];
        getServicesNamespacePath(pmsaConfig,ntmp,newPath,1024);
        setMapInMaps(pmsaConfig,"lenv","deployedServiceId",pcaProcessId);
        char* pcaFileName=(char*)malloc((strlen(newPath)+strlen(pcaProcessId)+7)*sizeof(char));
        sprintf(pcaFileName,"%s/%s.json",newPath,pcaProcessId);
        FILE* pfRequest=fopen(pcaFileName,"rb");
        if(pfRequest==NULL) {
          setMapInMaps(pmsaConfig,"request","Content-Type","application/cwl");
          sprintf(pcaFileName,"%s/%s.cwl",newPath,pcaProcessId);
          pfRequest=fopen(pcaFileName,"rb");
        }else
          setMapInMaps(pmsaConfig,"request","Content-Type","application/ogcapppkg+json");
        if(pfRequest!=NULL){
          zStatStruct f_status;
          int s=zStat(pcaFileName, &f_status);
          if(f_status.st_size>0){
            char* pcaTmp=(char*)malloc((f_status.st_size+1)*sizeof(char));
            fread(pcaTmp,1,f_status.st_size,pfRequest);
            pcaTmp[f_status.st_size]=0;
            addToMap(request_inputs,"jrequest",pcaTmp);
            setMapInMaps(pmsaConfig,"renv","jrequest",pcaTmp);
            free(pcaTmp);
            if(strstr(pcaFileName,"cwl")!=NULL){
              json_object* pjRes=convertCwlToOGCAppPkg(pmsaConfig,request_inputs);
              if(pjRes!=NULL){
                const char* jsonStr=json_object_to_json_string_ext(pjRes,JSON_C_TO_STRING_NOSLASHESCAPE);
                setMapInMaps(pmsaConfig,"renv","jrequest",jsonStr);
                json_object_put(pjRes);
              }
            }
          }
          fclose(pfRequest);
        }else{
          json_object *res3=json_object_new_object();
          json_object *res4=json_object_new_array();
          int t=fetchServicesForDescription(NULL, &pmsaConfig, pcaProcessId,
                                            printGetCapabilitiesForProcessJ,
                                            (void*) res4, (void*) res3, ntmp,
                                            request_inputs,
                                            localPrintExceptionJ);
          if(json_object_array_length(res4)==0){
            json_object_put(res4);
            json_object_put(res3);
            free (REQUEST);
            freeMap (inputs);
            free (*inputs);
            *inputs=NULL;
            free(pcaCgiQueryString);
            free(pcaProcessId);
            free(pcaFileName);
            return 1;
          }else{
            ZOO_ERROR("Process to undeploy found, but no package file found for this process, undeploy is not allowed.");
            setMapInMaps(pmsaConfig,"headers","Status","403 Forbidden");
            map* pmaError=createMap("code","ImmutableProcess");
            addToMap(pmaError,"message",_("The process cannot be modified."));
            setMapInMaps(pmsaConfig,"headers","Content-Type","application/json;charset=UTF-8");
            localPrintExceptionJ(&pmsaConfig,pmaError);
            // Cleanup memory
            freeMap(&pmaError);
            free(pmaError);
            json_object_put(res4);
            json_object_put(res3);
            freeMaps(&pmsaConfig);
            free(pmsaConfig);
            free (REQUEST);
            freeMap (inputs);
            free (*inputs);
            *inputs=NULL;
            free(pcaCgiQueryString);
            free(pcaProcessId);
            free(pcaFileName);
            return 1;
          }
        }
        free(pcaProcessId);
        free(pcaFileName);
      }
    } else
      if(((strcmp(cgiQueryString,"/processes")==0 ||
           strcmp(cgiQueryString,"/processes/")==0) &&
          strcasecmp(cgiRequestMethod,"post")==0) ||
         (strcasecmp(cgiRequestMethod,"put")==0 &&
          strstr(cgiQueryString,"/processes/")!=NULL &&
          strlen(strstr(cgiQueryString,"/processes/"))>11) ){
        if(deployServiceProvider==NULL){
          setMapInMaps(pmsaConfig,"lenv","status_code","405");
          map* error=createMap("code","InvalidMethod");
          addToMap(error,"message",_("The request method used to access the current path is not supported."));
          localPrintExceptionJ(&pmsaConfig,error);
          // Cleanup memory
          freeMaps(&pmsaConfig);
          free(pmsaConfig);
          free (REQUEST);
          freeMap(&error);
          free(error);
          freeMap (inputs);
          free (*inputs);
          *inputs=NULL;
          free(pcaCgiQueryString);
          return 1;
        }
        // TODO: validate that the service is not yet deployed
        free(pcaCgiQueryString);
        pcaCgiQueryString=(char*)malloc((strlen(deployServiceProvider->value)+22)*sizeof(char));
        sprintf(pcaCgiQueryString,"/processes/%s/execution",deployServiceProvider->value);
#ifndef USE_AMQP
        setMapInMaps(pmsaConfig,"lenv","noRunSql","false");
#endif
        map* pmWValue=getMapFromMaps(pmsaConfig,"request","w");
        if(pmWValue!=NULL)
          setMapInMaps(pmsaConfig,"lenv","workflow_id",pmWValue->value);
        if(strncasecmp(cgiRequestMethod,"PUT",3)==0){
          setMapInMaps(pmsaConfig,"lenv","request_method","POST");
          setMapInMaps(pmsaConfig,"lenv","orequest_method","PUT");
          setMapInMaps(pmsaConfig,"lenv","toDeploy",strstr(cgiQueryString,"/processes/")+11);
          setMapInMaps(pmsaConfig,"lenv","workflow_id",strstr(cgiQueryString,"/processes/")+11);
          map* pmToDeploy=getMapFromMaps(pmsaConfig,"lenv","toDeploy");
          if(pmToDeploy!=NULL){
            setMapInMaps(pmsaConfig,"lenv","requestType","GetCapabilities");
            setMapInMaps(pmsaConfig,"lenv","Identifier",pmToDeploy->value);
            setMapInMaps(pmsaConfig,"lenv","oIdentifier",pmToDeploy->value);
            json_object *res3=json_object_new_object();
            json_object *res4=json_object_new_array();
            int t=fetchServicesForDescription(NULL, &pmsaConfig, pmToDeploy->value,
                                              printGetCapabilitiesForProcessJ,
                                              (void*) res4, (void*) res3, ntmp,
                                              request_inputs,
                                              localPrintExceptionJ);
            if(json_object_array_length(res4)==0){
              ZOO_ERROR("Unable to access the process to be updated, it may not exist. %d",t);
              json_object_put(res4);
              json_object_put(res3);
              free (REQUEST);
              freeMap (inputs);
              free (*inputs);
              *inputs=NULL;
              free(pcaCgiQueryString);
              return 1;
            }
            json_object *res5=json_object_array_get_idx(res4,0);
            if(res5==NULL){
              map* pmError=createMap("code","NoSuchProcess");
              addToMap(pmError,"message",_("The process failed to be updated."));
              localPrintExceptionJ(&pmsaConfig,pmError);
              // Cleanup memory
              json_object_put(res4);
              json_object_put(res3);
              /*freeMaps(&pmsaConfig);
              free(pmsaConfig);*/
              free (REQUEST);
              freeMap (inputs);
              free (*inputs);
              *inputs=NULL;
              free(pcaCgiQueryString);
              return 1;
            }
            json_object_put(res4);
            json_object_put(res3);
          }
        }
      }
    if(strstr(pcaCgiQueryString,"/processes/")!=NULL &&
        strstr(pcaCgiQueryString,"/package")!=NULL &&
        strncasecmp(cgiRequestMethod,"GET",3)==0 ) {
      // /processes/{processId}/package
      char* pcaProcessId=(char*) malloc((1+strlen(pcaCgiQueryString)-19)*sizeof(char));
      snprintf(pcaProcessId,strlen(pcaCgiQueryString)-18,"%s",strstr(pcaCgiQueryString,"/processes/")+11);
      if(fetchService(zooRegistry,&pmsaConfig,&s1,request_inputs,conf_dir_,pcaProcessId,localPrintExceptionJ)!=0){
        // Cleanup memory
        register_signals(donothing);
        if(zooRegistry!=NULL){
          freeRegistry(&zooRegistry);
          free(zooRegistry);
        }
        freeMaps(&pmsaConfig);
        free(pmsaConfig);
        free(REQUEST);
        freeMap(inputs);
        free(*inputs);
        *inputs=NULL;
        free(pcaCgiQueryString);
        free(pcaProcessId);
        xmlCleanupParser();
        zooXmlCleanupNs();
        return -1;
      }
      map* pmMutable=getMap(s1->content,"mutable");
      if(pmMutable!=NULL && strncmp(pmMutable->value,"1",1)==0){
        maps* pmsTmp=getMaps(pmsaConfig,"renv");
        dumpMap(pmsTmp->content);
        map* pmAccept=getMapFromMaps(pmsaConfig,"renv","HTTP_ACCEPT");
        if(pmAccept!=NULL){
          handlePackage(&pmsaConfig,pmAccept->value,pcaProcessId,ntmp);
        }else
          handlePackage(&pmsaConfig,cgiAccept,pcaProcessId,ntmp);
      }else{
        // Print exception mentioning that there is no such package for the given processId
        map* error=createMap("code","ImmutableProcess");
        addToMap(error,"message",_("Unable to find any package associated with this processId which is not mutable."));
        setMapInMaps(pmsaConfig,"headers","Content-Type","application/json;charset=UTF-8");
        setMapInMaps(pmsaConfig,"headers","Status","404 Not found");
        localPrintExceptionJ(&pmsaConfig,error);
      }
      free(pcaProcessId);
      if(getMapFromMaps(pmsaConfig,"lenv","goto_json_print_out")==NULL){
        // Cleanup memory
        register_signals(donothing);
        freeMaps(&pmsaConfig);
        free(pmsaConfig);
        free(REQUEST);
        freeMap(inputs);
        free(*inputs);
        *inputs=NULL;
        free(pcaCgiQueryString);
        xmlCleanupParser();
        zooXmlCleanupNs();
        return -1;
      }
    }
#endif // DRU_ENABLED
    map* pmCgiRequestMethod=getMapFromMaps(pmsaConfig,"lenv","request_method");

    setRootUrlMap(pmsaConfig);
    // Redirect using HTTP Status 301 (cf. rfc2616) in case full_html_support is
    // set to true
    map* pmTmp0=getMapFromMaps(pmsaConfig,"openapi","full_html_support");
    if(strstr(pcaCgiQueryString,".html")==NULL && strstr(cgiAccept,"text/html")!=NULL && pmTmp0!=NULL && strncasecmp(pmTmp0->value,"true",4)==0){
      map* pmTmpUrl=getMapFromMaps(pmsaConfig,"openapi","rootUrl");
      char* pacTmpUrl=NULL;
      if(strcmp(pcaCgiQueryString,"/")!=0){
        pacTmpUrl=(char*)malloc((strlen(pcaCgiQueryString)+strlen(pmTmpUrl->value)+6)*sizeof(char));
        sprintf(pacTmpUrl,"%s%s.html",pmTmpUrl->value,pcaCgiQueryString);
      }
      else{
        pacTmpUrl=(char*)malloc((strlen(pmTmpUrl->value)+12)*sizeof(char));
        sprintf(pacTmpUrl,"%s/index.html",pmTmpUrl->value);
      }
      setMapInMaps(pmsaConfig,"headers","Location",pacTmpUrl);
      setMapInMaps(pmsaConfig,"headers","Status","301 Moved permanently");
      printHeaders(&pmsaConfig);
      fflush(stdout);
      free(pacTmpUrl);
      free(pcaCgiQueryString);
      freeMaps(&pmsaConfig);
      free(pmsaConfig);
      return 1;
    }

    json_object *res=json_object_new_object();
    map* pmGotoJsonPrintOut=getMapFromMaps(pmsaConfig,"lenv","goto_json_print_out");
    if(pmGotoJsonPrintOut!=NULL){
      setMapInMaps(pmsaConfig,"headers","Content-Type","application/cwl+json;charset=UTF-8");
      goto jsonPrintOut;
    }
	  // Fix response Content-Type
    setMapInMaps(pmsaConfig,"headers","Content-Type","application/json;charset=UTF-8");

    if((strstr(pcaCgiQueryString,"/processes")!=NULL && strncasecmp(pcaCgiQueryString,"/processes",10)!=0) ||
       (strstr(pcaCgiQueryString,"/jobs")!=NULL && strncasecmp(pcaCgiQueryString,"/jobs",5)!=0) ){
        map* error=createMap("code","BadRequest");
        addToMap(error,"message",_("The resource is not available"));
        localPrintExceptionJ(&pmsaConfig,error);
        freeMaps (&pmsaConfig);
        free (pmsaConfig);
        free (REQUEST);
        json_object_put(res);
        freeMap (inputs);
        free (*inputs);
        *inputs=NULL;
        freeMap (&error);
        free (error);
        free(pcaCgiQueryString);
        xmlCleanupParser ();
        zooXmlCleanupNs ();
        return 1;
    }
    if((strncasecmp(pmCgiRequestMethod->value,"post",4)==0 &&
        (strstr(pcaCgiQueryString,"/processes/")==NULL ||
         strlen(pcaCgiQueryString)<=11))
       ||
       (strncasecmp(pmCgiRequestMethod->value,"DELETE",6)==0 &&
        (strstr(pcaCgiQueryString,"/jobs/")==NULL || strlen(pcaCgiQueryString)<=6)) ){
      setMapInMaps(pmsaConfig,"lenv","status_code","405");
      map* pmaError=createMap("code","InvalidMethod");
      addToMap(pmaError,"message",_("The request method used to access the current path is not supported."));
      localPrintExceptionJ(&pmsaConfig,pmaError);
      json_object_put(res);
      // Cleanup memory
      freeMaps(&pmsaConfig);
      free(pmsaConfig);
      free (REQUEST);
      freeMap(&pmaError);
      free(pmaError);
      freeMap (inputs);
      free (*inputs);
      *inputs=NULL;
      free(pcaCgiQueryString);
      return 1;
    }
    else if(cgiContentLength==1){
      // - Root url
      if(strncasecmp(pmCgiRequestMethod->value,"GET",3)!=0){
        setMapInMaps(pmsaConfig,"lenv","status_code","405");
        map* pmaError=createMap("code","InvalidMethod");
        const char* pccErr=_("This API does not support the method.");
        addToMap(pmaError,"message",pccErr);
        localPrintExceptionJ(&pmsaConfig,pmaError);
        // Cleanup memory
        freeMaps(&pmsaConfig);
        free(pmsaConfig);
        free (REQUEST);
        freeMap(&pmaError);
        free(pmaError);
        freeMap (inputs);
        free (*inputs);
        *inputs=NULL;
        free(pcaCgiQueryString);
        return 1;
      }
      produceRoot(pmsaConfig,res);
    }else if(strcmp(pcaCgiQueryString,"/conformance")==0){
      // - /conformance url
      produceConformances(pmsaConfig,res);
    }else if(strncasecmp(pcaCgiQueryString,"/api",4)==0){
      if(strstr(pcaCgiQueryString,".html")==NULL)
        produceApi(pmsaConfig,res);
      else{
        char* pcaTmp=(char*)malloc(9*sizeof(char));
        sprintf(pcaTmp,"%s",pcaCgiQueryString+1);
        map* pmTmp=getMapFromMaps(pmsaConfig,pcaTmp,"href");
        free(pcaTmp);
        if(pmTmp!=NULL)
          setMapInMaps(pmsaConfig,"headers","Location",pmTmp->value);
      }
    }
    // GET method to route /processes or /processes/
    // Returns list of processes
    else if(strncasecmp(pmCgiRequestMethod->value,"get",3)==0 && (strcmp(pcaCgiQueryString,"/processes")==0 || strcmp(pcaCgiQueryString,"/processes/")==0)){
      /* - /processes */
      setMapInMaps(pmsaConfig,"lenv","requestType","desc");
      setMapInMaps(pmsaConfig,"lenv","serviceCnt","0");
      setMapInMaps(pmsaConfig,"lenv","serviceCounter","0");
      prepareLinksHeader(pmsaConfig,"/processes");
      map* pmTmp=getMap(request_inputs,"limit");
      if(pmTmp!=NULL)
        setMapInMaps(pmsaConfig,"lenv","serviceCntLimit",pmTmp->value);
      else{
        pmTmp=getMapFromMaps(pmsaConfig,"limitParam","schema_default");
        if(pmTmp!=NULL)
          setMapInMaps(pmsaConfig,"lenv","serviceCntLimit",pmTmp->value);
      }
      pmTmp=getMap(request_inputs,"skip");
      if(pmTmp!=NULL)
        setMapInMaps(pmsaConfig,"lenv","serviceCntSkip",pmTmp->value);
      json_object *res3=json_object_new_array();
      int saved_stdout = zDup (fileno (stdout));
      zDup2 (fileno (stderr), fileno (stdout));
      if (int res0 =
          recursReaddirF (&pmsaConfig, NULL, res3, NULL, ntmp, NULL, saved_stdout, 0,
                          printGetCapabilitiesForProcessJ) < 0) {
      }else{
        fflush(stderr);
        fflush(stdout);
        zDup2 (saved_stdout, fileno (stdout));
      }
      zClose(saved_stdout);
#ifdef META_DB
      int nbServices=fetchServicesFromDb(zooRegistry,pmsaConfig,res3,NULL,printGetCapabilitiesForProcessJ,1);
      // Keep track of the total number of processes
      map* pmCnt=getMapFromMaps(pmsaConfig,"lenv","serviceCnt");
      char acCnt[10];
      if(pmCnt!=NULL)
        sprintf(acCnt,"%d",nbServices+atoi(pmCnt->value));
      else
        sprintf(acCnt,"%d",nbServices);
      setMapInMaps(pmsaConfig,"lenv","serviceCnt",acCnt);
      // We can now close the SQL backend connexion
      close_sql(pmsaConfig,0);
#endif
      json_object_object_add(res,"processes",res3);
      setMapInMaps(pmsaConfig,"lenv","path","processes");
      createNextLinks(pmsaConfig,res);
    }
    else if(strstr(pcaCgiQueryString,"/processes")==NULL && (strstr(pcaCgiQueryString,"/jobs")!=NULL || strstr(pcaCgiQueryString,"/jobs/")!=NULL)){
      /* - /jobs url */
      if(strncasecmp(pmCgiRequestMethod->value,"DELETE",6)==0) {
        char* pcTmp=strstr(pcaCgiQueryString,"/jobs/");
        if(strlen(pcTmp)>6){
          // DELETE /jobs/{jobId}
          char* jobId=zStrdup(pcTmp+6);
          if(isValidUuid(jobId)==0){
            map* error=createMap("code","NoSuchJob");
            addToMap(error,"message",_("The JobID from the request is not valid."));
            localPrintExceptionJ(&pmsaConfig,error);
            free(jobId);
            freeMap(&error);
            free (error);
            json_object_put(res);
            free(pcaCgiQueryString);
            map* pmTest=getMap(request_inputs,"shouldFree");
            if(pmTest!=NULL){
              freeMap (inputs);
              free (*inputs);
              *inputs=NULL;
              freeMap(&r_inputs);
              free (r_inputs);
              r_inputs=NULL;
            }
#ifdef RELY_ON_DB
            cleanUpSql(pmsaConfig);
#endif
            freeMaps(&pmsaConfig);
            free(pmsaConfig);
            return 1;
          }
          setMapInMaps(pmsaConfig,"lenv","gs_usid",jobId);
          char* pcaStatusFilePath=json_getStatusFilePath(pmsaConfig);
          setMapInMaps(pmsaConfig,"lenv","file.statusFile",pcaStatusFilePath);
          free(pcaStatusFilePath);
          runDismiss(pmsaConfig,jobId);
          map* pmError=getMapFromMaps(pmsaConfig,"lenv","error");
          if(pmError!=NULL && strncasecmp(pmError->value,"true",4)==0){
            maps* pmsLenv=getMaps(pmsaConfig,"lenv");
            map* pmaLenv=NULL;
            map* pmPointer=pmsLenv->content;
            while(pmPointer!=NULL){
              if(pmaLenv==NULL)
                pmaLenv=createMap(pmPointer->name,pmPointer->value);
              else
                addToMap(pmaLenv,pmPointer->name,pmPointer->value);
              pmPointer=pmPointer->next;
            }
            localPrintExceptionJ(&pmsaConfig,pmaLenv);
            freeMap(&pmaLenv);
            free(pmaLenv);
            register_signals(donothing);
            freeService (&s1);
            free(s1);
            freeMaps (&pmsaConfig);
            free (pmsaConfig);
            free (REQUEST);
            json_object_put(res);
            freeMap (inputs);
            free (*inputs);
            *inputs=NULL;
            free(jobId);
            free(pcaCgiQueryString);
            xmlCleanupParser ();
            zooXmlCleanupNs ();
            return 1;
          }
          else{
            setMapInMaps(pmsaConfig,"lenv","gs_location","false");
            if(res!=NULL)
              json_object_put(res);
            res=createStatus(pmsaConfig,SERVICE_DISMISSED);
            map* pmResult=getMapFromMaps(pmsaConfig,"running_job","json");
            if(pmResult!=NULL){
              json_object *pjoResult=parseJson(pmsaConfig,pmResult->value);
              if(pjoResult!=NULL){
                json_object_object_foreach(pjoResult, key, val) {
                  json_object_object_add(res,key,json_object_get(val));
                }
                json_object_put(pjoResult);
              }
            }
          }
          free(jobId);
        }
      }
      else if(strcasecmp(pmCgiRequestMethod->value,"get")==0){
        /* - /jobs List (GET) */
        if(strncasecmp(pmCgiRequestMethod->value,"get",3)==0 && strlen(pcaCgiQueryString)<=6){
          prepareLinksHeader(pmsaConfig,"/jobs");
          if(res!=NULL)
            json_object_put(res);
#ifdef RELY_ON_DB
          init_sql(pmsaConfig);
#endif
          res=printFilteredJobList(&pmsaConfig,request_inputs);
#ifdef RELY_ON_DB
          close_sql(pmsaConfig,0);
#endif
        }
        else{
          char* tmpUrl=strstr(pcaCgiQueryString,"/jobs/");
          if(tmpUrl!=NULL && strlen(tmpUrl)>6){
            char* jobId=zStrdup(tmpUrl+6);
#ifdef RELY_ON_DB
            init_sql(pmsaConfig);
#endif
            if(strlen(jobId)==36){
              if(res!=NULL)
                json_object_put(res);
              if(isValidUuid(jobId)==0){
                map* error=createMap("code","NoSuchJob");
                addToMap(error,"message",_("The JobID from the request is not valid."));
                localPrintExceptionJ(&pmsaConfig,error);
                free(jobId);
                freeMap(&error);
                free (error);
                free(pcaCgiQueryString);
                map* pmTest=getMap(request_inputs,"shouldFree");
                if(pmTest!=NULL){
                  freeMap (inputs);
                  free (*inputs);
                  *inputs=NULL;
                  freeMap(&r_inputs);
                  free (r_inputs);
                  r_inputs=NULL;
                }
#ifdef RELY_ON_DB
                cleanUpSql(pmsaConfig);
#endif
                freeMaps(&pmsaConfig);
                free(pmsaConfig);
                return 1;
              }
              ensureFiltered(&pmsaConfig,"out");
              prepareLinksHeader(pmsaConfig,"/jobs/{jobID}");
              res=printJobStatus(&pmsaConfig,jobId);
              if(res==NULL)
                fflush(stdout);
            }else{
              // In case the service has run, then forward request to target result file
              char* pcaEndUrl=zStrdup(jobId);
              if(strlen(jobId)>36)
                jobId[36]=0;
              if(isValidUuid(jobId)==0){
                map* pmaError=createMap("code","NoSuchJob");
                addToMap(pmaError,"message",_("The JobID from the request is not valid."));
                localPrintExceptionJ(&pmsaConfig,pmaError);
                free(jobId);
                freeMap(&pmaError);
                free(pmaError);
                json_object_put(res);
                free(pcaCgiQueryString);
                free(pcaEndUrl);
                map* pmTest=getMap(request_inputs,"shouldFree");
                if(pmTest!=NULL){
                  freeMap (inputs);
                  free (*inputs);
                  *inputs=NULL;
                  freeMap(&r_inputs);
                  free (r_inputs);
                  r_inputs=NULL;
                }
#ifdef RELY_ON_DB
                cleanUpSql(pmsaConfig);
#endif
                freeMaps(&pmsaConfig);
                free(pmsaConfig);
                return 1;
              }
              if(strncasecmp(pcaEndUrl+36,"/results",8)!=0){
                map* pmaError=createMap("code","BadRequest");
                addToMap(pmaError,"message",_("The resource is not available"));
                localPrintExceptionJ(&pmsaConfig,pmaError);
                free(jobId);
                freeMap(&pmaError);
                free (pmaError);
                json_object_put(res);
                free(pcaCgiQueryString);
                free(pcaEndUrl);
                map* pmTest=getMap(request_inputs,"shouldFree");
                if(pmTest!=NULL){
                  freeMap (inputs);
                  free (*inputs);
                  *inputs=NULL;
                  freeMap(&r_inputs);
                  free (r_inputs);
                  r_inputs=NULL;
                }
#ifdef RELY_ON_DB
                cleanUpSql(pmsaConfig);
#endif
                freeMaps(&pmsaConfig);
                free(pmsaConfig);
                return 1;
              }
              char *sid=getStatusId(pmsaConfig,jobId);
              if(sid==NULL){
                map* error=createMap("code","NoSuchJob");
                addToMap(error,"message",_("The JobID from the request does not match any of the Jobs running on this server"));
                localPrintExceptionJ(&pmsaConfig,error);
                free(jobId);
                freeMap(&error);
                free(error);
                json_object_put(res);
                free(pcaCgiQueryString);
                free(pcaEndUrl);
                map* pmTest=getMap(request_inputs,"shouldFree");
                if(pmTest!=NULL){
                  freeMap (inputs);
                  free (*inputs);
                  *inputs=NULL;
                  freeMap(&r_inputs);
                  free (r_inputs);
                  r_inputs=NULL;
                }
#ifdef RELY_ON_DB
                cleanUpSql(pmsaConfig);
#endif
                freeMaps(&pmsaConfig);
                free(pmsaConfig);
                return 1;
              }else{
                free(sid);
                sid=NULL;
                if(isRunning(pmsaConfig,jobId)>0){
                  map* pmaError=createMap("code","ResultNotReady");
                  addToMap(pmaError,"message",_("The job is still running."));
                  localPrintExceptionJ(&pmsaConfig,pmaError);
                  free(jobId);
                  freeMap(&pmaError);
                  free(pmaError);
                  json_object_put(res);
                  free(pcaCgiQueryString);
                  free(pcaEndUrl);
                  map* pmTest=getMap(request_inputs,"shouldFree");
                  if(pmTest!=NULL){
                    freeMap (inputs);
                    free (*inputs);
                    *inputs=NULL;
                    freeMap(&r_inputs);
                    free (r_inputs);
                    r_inputs=NULL;
                  }
#ifdef RELY_ON_DB
                  close_sql(pmsaConfig,0);
                  cleanUpSql(pmsaConfig);
#endif
                  freeMaps(&pmsaConfig);
                  free(pmsaConfig);
                  return 1;
                }else{
                  char *pcaUrl0=getRealResultPath(pmsaConfig,jobId);
                  zStatStruct f_status;
                  char* pcaOutputId=NULL;
                  int s=zStat(pcaUrl0, &f_status);
                  if(strstr(pcaEndUrl+36,"results/")!=NULL && strlen(pcaEndUrl)>45)
                    // Parse the output identifier stored in the {outputID} path parameter
                    pcaOutputId=zStrdup(pcaEndUrl+45);
                  free(pcaEndUrl);
                  pcaEndUrl=NULL;
                  {
                    if(pcaOutputId!=NULL){
                      // Load result file to get the specific output
                      if(s==0 && f_status.st_size>0){
                        json_object* pjoResult=json_readFile(pmsaConfig,pcaUrl0);
                        // We should parse the process metadata to get the output type
                        // Depending on the type, we will return different content
                        map* pmProcessId=getMapFromMaps(pmsaConfig,"lenv","processId");
                        service* psService=NULL;
                        if(pmProcessId!=NULL){
                          // Load service metadata to identify output type
                          fetchService(zooRegistry,&pmsaConfig,&psService,NULL,conf_dir_,pmProcessId->value,localPrintExceptionJ);
                        }
                        if(pjoResult!=NULL){
                          json_object* pjoSingleOutput=NULL;
                          if(json_object_object_get_ex(pjoResult,pcaOutputId,&pjoSingleOutput)){
                            if(json_object_is_type(pjoSingleOutput, json_type_object)){
                              json_object* pjoSingleOutputValue=NULL;
                              char* pcaMimeType=NULL;
                              json_object* pjoSingleOutputFormat=NULL;
                              if(json_object_object_get_ex(pjoSingleOutput,"format",&pjoSingleOutputFormat)){
                                json_object* pjoSingleOutputMimeType=NULL;
                                if(json_object_object_get_ex(pjoSingleOutputFormat,"mediaType",&pjoSingleOutputMimeType)){
                                  pcaMimeType=zStrdup(json_object_get_string(pjoSingleOutputMimeType));
                                }
                              }
                              if(json_object_object_get_ex(pjoSingleOutput,"href",&pjoSingleOutputValue)){
                                map* pmCgiRealRequestMethod=getMapFromMaps(pmsaConfig,"lenv","real_request_method");
                                if((strcasecmp(pmCgiRequestMethod->value,"get")==0 && pmCgiRealRequestMethod==NULL)||
                                   (pmCgiRealRequestMethod!=NULL && strcasecmp(pmCgiRealRequestMethod->value,"get"))==0){
                                  // Reference output, redirect to its URL using 301 Status code
                                  const char* pcaHref=json_object_get_string(pjoSingleOutputValue);
                                  setMapInMaps(pmsaConfig,"headers","Location",pcaHref);
                                  setMapInMaps(pmsaConfig,"headers","Status","301 Moved permanently");
                                  printHeaders(&pmsaConfig);
                                  fflush(stdout);
                                  free(pcaOutputId);
                                  free(pcaUrl0);
                                  if(pcaMimeType!=NULL)
                                    free(pcaMimeType);
                                  if(psService!=NULL){
                                    freeService(&psService);
                                    free(psService);
                                  }
                                  json_object_put(pjoResult);
                                  json_object_put(res);
                                  free(jobId);
                                  free(pcaCgiQueryString);
#ifdef RELY_ON_DB
                                  close_sql(pmsaConfig,0);
                                  cleanUpSql(pmsaConfig);
#endif
                                  freeMaps(&pmsaConfig);
                                  free(pmsaConfig);
                                  return 0;
                                }else{
                                  // Read the file content of the reference URL
                                  const char* pcaHref=json_object_get_string(pjoSingleOutputValue);
                                  map* pmTmpUrl=getMapFromMaps(pmsaConfig,"main","tmpUrl");
                                  if(strstr(pcaHref,pmTmpUrl->value)!=NULL && strlen(pcaHref)>strlen(pmTmpUrl->value)){
                                    // Local file, read and return its content
                                    char* pcaFilename=zStrdup(pcaHref+strlen(pmTmpUrl->value));
                                    map* pmTmpPath=getMapFromMaps(pmsaConfig,"main","tmpPath");
                                    char* pcaFilepath=(char*)malloc((strlen(pmTmpPath->value)+strlen(pcaFilename)+2)*sizeof(char));
                                    sprintf(pcaFilepath,"%s/%s",pmTmpPath->value,pcaFilename);
                                    zStatStruct f_status2;
                                    int s2=zStat(pcaFilepath, &f_status2);
                                    if(s2==0 && f_status2.st_size>0){
                                      FILE* pfTmp=fopen(pcaFilepath,"rb");
                                      if(pfTmp!=NULL){
                                        char* pcaFileContent=(char*)malloc((f_status2.st_size+1)*sizeof(char));
                                        fread(pcaFileContent,1,f_status2.st_size,pfTmp);
                                        pcaFileContent[f_status2.st_size]=0;
                                        fclose(pfTmp);
                                        // Return file content
                                        if(pcaMimeType!=NULL){
                                          setMapInMaps(pmsaConfig,"headers","Content-Type",pcaMimeType);
                                          free(pcaMimeType);
                                        }
                                        else
                                          setMapInMaps(pmsaConfig,"headers","Content-Type","application/octet-stream");
                                        setMapInMaps(pmsaConfig,"lenv","json_response_object",pcaFileContent);
                                        free(pcaFileContent);
                                        free(pcaFilepath);
                                        free(pcaFilename);
#ifdef RELY_ON_DB
                                        close_sql(pmsaConfig,0);
#endif
                                        json_object_put(pjoResult);
                                        if(psService!=NULL){
                                          freeService(&psService);
                                          free(psService);
                                        }
                                        free(pcaOutputId);
                                        free(pcaUrl0);
                                        free(jobId);
                                        goto jsonPrintOut;
                                      }else{
                                        // Unable to read file
                                        map* error=createMap("code","FileReadError");
                                        char* errorMsg=(char*)malloc((strlen(_("Unable to read the file \"%s\"."))+strlen(pcaFilepath)+1)*sizeof(char));
                                        sprintf(errorMsg,_("Unable to read the file \"%s\"."),pcaFilepath);
                                        addToMap(error,"message",errorMsg);
                                        localPrintExceptionJ(&pmsaConfig,error);
                                        free(errorMsg);
                                        freeMap(&error);
                                        free(error);
                                        free(pcaFilepath);
                                        free(pcaFilename);
                                        json_object_put(pjoResult);
                                        if(psService!=NULL){
                                          freeService(&psService);
                                          free(psService);
                                        }
                                        free(pcaOutputId);
                                        free(pcaUrl0);
                                        free(jobId);
                                        free(sid);
                                        json_object_put(res);
                                        free(pcaCgiQueryString);
                                        map* pmTest=getMap(request_inputs,"shouldFree");
                                        if(pmTest!=NULL){
                                          freeMap (inputs);
                                          free (*inputs);
                                          *inputs=NULL;
                                          freeMap(&r_inputs);
                                          free (r_inputs);
                                          r_inputs=NULL;
                                        }
#ifdef RELY_ON_DB
                                        close_sql(pmsaConfig,0);
#endif
                                        return 1;
                                      }
                                    }
                                  }else{
                                    // Download from external URL, if any
                                    HINTERNET bInternet, res1, res;
                                    maps *tmpConf=createMaps("main");
                                    tmpConf->content=createMap("memory","load");
                                    bInternet = InternetOpen (
  #ifndef WIN32
                                                  (LPCTSTR)
  #endif
                                                  "ZooWPSClient\0",
                                                  INTERNET_OPEN_TYPE_PRECONFIG,
                                                  NULL, NULL, 0);
  #ifndef WIN32
                                    if (!CHECK_INET_HANDLE (bInternet))
                                      fprintf (stderr,
                                          "WARNING : bInternet handle failed to initialize");
  #endif
                                    bInternet.waitingRequests[0] =
                                      zStrdup ((char *) pcaHref);
                                    res1 =
                                      InternetOpenUrl (&bInternet,
                                              bInternet.waitingRequests
                                              [0], NULL, 0,
                                              INTERNET_FLAG_NO_CACHE_WRITE,
                                              0,
                                              tmpConf);
                                    processDownloads (&bInternet);
                                    freeMaps(&tmpConf);
                                    free(tmpConf);
                                    char *pcaTmp =
                                      (char *)
                                      malloc ((bInternet.ihandle[0].nDataLen +
                                          1) * sizeof (char));
                                    if (pcaTmp == NULL) {
                                      return errorException (&pmsaConfig,
                                                  _("Unable to allocate memory"),
                                                  "InternalError",
                                                  NULL);
                                    }
                                    size_t bRead;
                                    InternetReadFile (bInternet.ihandle[0],
                                              (LPVOID) pcaTmp,
                                              bInternet.
                                              ihandle[0].nDataLen,
                                              &bRead);
                                    pcaTmp[bInternet.ihandle[0].nDataLen] = 0;
                                    InternetCloseHandle(&bInternet);
                                    if(pcaMimeType!=NULL){
                                      setMapInMaps(pmsaConfig,"headers","Content-Type",pcaMimeType);
                                      free(pcaMimeType);
                                    }
                                    else
                                      setMapInMaps(pmsaConfig,"headers","Content-Type","application/octet-stream");
                                    setMapInMaps(pmsaConfig,"lenv","json_response_object",pcaTmp);
                                    free(pcaTmp);
#ifdef RELY_ON_DB
                                    close_sql(pmsaConfig,0);
#endif
                                    json_object_put(pjoResult);
                                    if(psService!=NULL){
                                      freeService(&psService);
                                      free(psService);
                                    }
                                    free(pcaOutputId);
                                    free(jobId);
                                    free(pcaUrl0);
                                    goto jsonPrintOut;
                                  }
                                }
                              } else if(json_object_object_get_ex(pjoSingleOutput,"value",&pjoSingleOutputValue)){
                                if(psService!=NULL && psService->outputs!=NULL){
                                  // Find the output element matching pcaOutputId
                                  elements* pElem=getElements(psService->outputs,pcaOutputId);
                                  if(pElem!=NULL){
                                    // Found matching output, check its format
                                    if(strcmp(pElem->format,"ComplexData")==0){
                                      iotype* pIotype=pElem->defaults;
                                      if(pIotype==NULL)
                                        pIotype=pElem->supported;
                                      if(pIotype!=NULL){
                                        map* pmMimeType=getMap(pIotype->content,"mimeType");
                                        if((pmMimeType!=NULL && strstr(pmMimeType->value,"json")!=NULL) && (pcaMimeType==NULL) ){
                                          const char* jsonStr=json_object_to_json_string_ext(pjoSingleOutputValue,JSON_C_TO_STRING_NOSLASHESCAPE);
                                          setMapInMaps(pmsaConfig,"lenv","json_response_object",jsonStr);
                                        }else{
                                          // Return the value as string
                                          const char* jsonStr=json_object_get_string(pjoSingleOutputValue);
                                          setMapInMaps(pmsaConfig,"lenv","json_response_object",jsonStr);
                                          if(pcaMimeType!=NULL){
                                            setMapInMaps(pmsaConfig,"headers","Content-Type",pcaMimeType);
                                            free(pcaMimeType);
                                          }
                                          else
                                            setMapInMaps(pmsaConfig,"headers","Content-Type",pmMimeType->value);
                                        }
                                      }
                                    }
                                  }
                                  freeService(&psService);
                                  free(psService);
                                  psService=NULL;
                                }
                              } else {
                                // Default: return JSON representation of the output value
                                const char* jsonStr=json_object_to_json_string_ext(pjoSingleOutput,JSON_C_TO_STRING_NOSLASHESCAPE);
                                setMapInMaps(pmsaConfig,"lenv","json_response_object",jsonStr);
                              }
#ifdef RELY_ON_DB
                              close_sql(pmsaConfig,0);
#endif
                              json_object_put(pjoResult);
                              if(psService!=NULL){
                                freeService(&psService);
                                free(psService);
                              }
                              free(pcaOutputId);
                              free(pcaUrl0);
                              free(jobId);
                              goto jsonPrintOut;
                            } else if(pjoResult!=NULL){
                              // Result is not an object
                              dumpElements(psService->outputs);
                              elements* peElements=getElements(psService->outputs,pcaOutputId);
                              if(peElements!=NULL && strcmp(peElements->format,"LiteralData")==0){
                                setMapInMaps(pmsaConfig,"headers","Content-Type","text/plain;charset=UTF-8");
                                if(json_object_is_type(pjoSingleOutput, json_type_string)){
                                  setMapInMaps(pmsaConfig,"lenv","json_response_object",json_object_get_string(pjoSingleOutput));
                                }else{
                                  const char* jsonStr=json_object_to_json_string_ext(pjoSingleOutput,JSON_C_TO_STRING_NOSLASHESCAPE);
                                  setMapInMaps(pmsaConfig,"lenv","json_response_object",jsonStr);
                                }
#ifdef RELY_ON_DB
                                close_sql(pmsaConfig,0);
#endif
                                json_object_put(pjoResult);
                                if(psService!=NULL){
                                  freeService(&psService);
                                  free(psService);
                                }
                                free(pcaOutputId);
                                free(pcaUrl0);
                                free(jobId);
                                goto jsonPrintOut;
                              }else{
                                // Output type not supported
                                map* error=createMap("code","UnsupportedOutputType");
                                char* errorMsg=(char*)malloc((strlen(_("The output identifier \"%s\" has an unsupported type for this job."))+strlen(pcaOutputId)+1)*sizeof(char));
                                sprintf(errorMsg,_("The output identifier \"%s\" has an unsupported type for this job."),pcaOutputId);
                                addToMap(error,"message",errorMsg);
                                localPrintExceptionJ(&pmsaConfig,error);
                                free(errorMsg);
                                freeMap(&error);
                                free(error);
                                json_object_put(pjoResult);
                                if(psService!=NULL){
                                  freeService(&psService);
                                  free(psService);
                                }
                                free(pcaOutputId);
                                free(pcaUrl0);
                                free(jobId);
                                free(sid);
                                json_object_put(res);
                                free(pcaCgiQueryString);
                                map* pmTest=getMap(request_inputs,"shouldFree");
                                if(pmTest!=NULL){
                                  freeMap (inputs);
                                  free (*inputs);
                                  *inputs=NULL;
                                  freeMap(&r_inputs);
                                  free (r_inputs);
                                  r_inputs=NULL;
                                }
#ifdef RELY_ON_DB
                                close_sql(pmsaConfig,0);
                                cleanUpSql(pmsaConfig);
#endif
                                return 1;
                              }

                            }
                            json_object_put(pjoResult);
                          }else {
                            // Output not found
                            map* error=createMap("code","NoSuchOutput");
                            char* errorMsg=(char*)malloc((strlen(_("The output identifier \"%s\" does not exist for this job."))+strlen(pcaOutputId)+1)*sizeof(char));
                            sprintf(errorMsg,_("The output identifier \"%s\" does not exist for this job."),pcaOutputId);
                            addToMap(error,"message",errorMsg);
                            localPrintExceptionJ(&pmsaConfig,error);
                            free(errorMsg);
                            freeMap(&error);
                            free(error);
                            json_object_put(pjoResult);
                            if(psService!=NULL){
                              freeService(&psService);
                              free(psService);
                            }
                            free(pcaOutputId);
                            free(pcaUrl0);
                            free(jobId);
                            free(sid);
                            json_object_put(res);
                            free(pcaCgiQueryString);
                            map* pmTest=getMap(request_inputs,"shouldFree");
                            if(pmTest!=NULL){
                              freeMap (inputs);
                              free (*inputs);
                              *inputs=NULL;
                              freeMap(&r_inputs);
                              free (r_inputs);
                              r_inputs=NULL;
                            }
#ifdef RELY_ON_DB
                            close_sql(pmsaConfig,0);
                            cleanUpSql(pmsaConfig);
#endif
                            freeMaps(&pmsaConfig);
                            free(pmsaConfig);
                            return 1;
                          }
                        }
                        if(psService!=NULL){
                          freeService(&psService);
                          free(psService);
                        }
                      }
                      free(pcaOutputId);
                    }
                  }
                  free(pcaUrl0);
                  pcaUrl0=getResultPath(pmsaConfig,jobId);
                  s=zStat(pcaUrl0, &f_status);
                  prepareLinksHeader(pmsaConfig,"/jobs/{jobID}/results");
                  if(s==0 && f_status.st_size>0){
                    if(f_status.st_size>15){
                      json_object* pjoTmp=json_readFile(pmsaConfig,pcaUrl0);
                      json_object* pjoCode=NULL;
                      json_object* pjoMessage=NULL;
                      if(pjoTmp!=NULL &&
                          !jsonIsFalse(json_object_object_get_ex(pjoTmp,"code",&pjoCode)) &&
                          !jsonIsFalse(json_object_object_get_ex(pjoTmp,"description",&pjoMessage)) ){
                        map* error=createMap("code",json_object_get_string(pjoCode));
                        addToMap(error,"message",json_object_get_string(pjoMessage));
                        localPrintExceptionJ(&pmsaConfig,error);
                        free(jobId);
                        free(pcaUrl0);
                        freeMap(&error);
                        free(error);
#ifdef RELY_ON_DB
                        close_sql(pmsaConfig,0);
                        cleanUpSql(pmsaConfig);
#endif
                        freeMaps(&pmsaConfig);
                        free(pmsaConfig);
                        json_object_put(res);
                        json_object_put(pjoTmp);
                        free(pcaCgiQueryString);
                        return 1;
                      }else{
                        map* tmpPath = getMapFromMaps (pmsaConfig, "main", "tmpUrl");
                        pcaUrl0=(char*) realloc(pcaUrl0,(strlen(tmpPath->value)+
                                                    //strlen(cIdentifier->value)+
                                                    strlen(jobId)+8)*sizeof(char));
                        sprintf(pcaUrl0,"%s/%s.json",tmpPath->value,jobId);
                        setMapInMaps(pmsaConfig,"headers","Location",pcaUrl0);
                        ensureFiltered(&pmsaConfig,"out");
                      }
                      if(pjoTmp!=NULL)
                        json_object_put(pjoTmp);
                      free(pcaUrl0);
                    }else{
                      // Service Failed
                      map* statusInfo=createMap("JobID",jobId);
                      readFinalRes(pmsaConfig,jobId,statusInfo);
                      {
                        map* pmStatus=getMap(statusInfo,"status");
                        if(pmStatus!=NULL)
                          setMapInMaps(pmsaConfig,"lenv","status",pmStatus->value);
                      }
                      char* tmpStr=_getStatus(pmsaConfig,jobId);
                      if(tmpStr!=NULL && strncmp(tmpStr,"-1",2)!=0){
                        char *tmpStr1=zStrdup(tmpStr);
                        char *tmpStr0=zStrdup(strstr(tmpStr,"|")+1);
                        free(tmpStr);
                        tmpStr1[strlen(tmpStr1)-strlen(tmpStr0)-1]='\0';
                        addToMap(statusInfo,"PercentCompleted",tmpStr1);
                        addToMap(statusInfo,"Message",tmpStr0);
                        setMapInMaps(pmsaConfig,"lenv","PercentCompleted",tmpStr1);
                        setMapInMaps(pmsaConfig,"lenv","Message",tmpStr0);
                        free(tmpStr0);
                        free(tmpStr1);
                      }else if(tmpStr!=NULL)
                        free(tmpStr);
                      freeMap(&statusInfo);
                      free(statusInfo);
                      free(pcaUrl0);
                      map* error=createMap("code","NoApplicableCode");
                      addToMap(error,"message",_("The service failed to execute."));
                      localPrintExceptionJ(&pmsaConfig,error);
                      free(jobId);
                      freeMap(&error);
                      free(error);
#ifdef RELY_ON_DB
                      close_sql(pmsaConfig,0);
                      cleanUpSql(pmsaConfig);
#endif
                      freeMaps(&pmsaConfig);
                      free(pmsaConfig);
                      json_object_put(res);
                      free(pcaCgiQueryString);
                      return 1;
                    }

                  }else{
                    free(pcaUrl0);
                    ensureFiltered(&pmsaConfig,"out");
                    runGetStatus(&pmsaConfig,jobId,(char*)"GetResult");
                    free(jobId);
                    free(sid);
                    json_object_put(res);
                    free(pcaCgiQueryString);
                    map* pmTest=getMap(request_inputs,"shouldFree");
                    if(pmTest!=NULL){
                      freeMap (inputs);
                      free (*inputs);
                      *inputs=NULL;
                      freeMap(&r_inputs);
                      free (r_inputs);
                      r_inputs=NULL;
                    }
#ifdef RELY_ON_DB
                    close_sql(pmsaConfig,0);
                    cleanUpSql(pmsaConfig);
#endif
                    freeMaps(&pmsaConfig);
                    free(pmsaConfig);
                    return 1;
                  }
                }
              }
            }
            free(jobId);
#ifdef RELY_ON_DB
            close_sql(pmsaConfig,0);
#endif
          }
        }

      }
    }
    else{
      service* s1=NULL;
      int t=0;
      if(strstr(pcaCgiQueryString,"/processes")==NULL && strstr(pcaCgiQueryString,"/processes/")==NULL){
        map* error=createMap("code","BadRequest");
        addToMap(error,"message",_("The resource is not available"));
        //setMapInMaps(conf,"lenv","status_code","404 Bad Request");
        localPrintExceptionJ(&pmsaConfig,error);
        freeMaps (&pmsaConfig);
        free (pmsaConfig);
        free (REQUEST);
        json_object_put(res);
        freeMap (inputs);
        free (*inputs);
        *inputs=NULL;
        freeMap (&error);
        free (error);
        free(pcaCgiQueryString);
        xmlCleanupParser ();
        zooXmlCleanupNs ();
        return 1;
      }
      else if(strcasecmp(pmCgiRequestMethod->value,"post")==0 ){
        /* - /processes/{processId}/execution Execution (POST) */
        eres = SERVICE_STARTED;
        map* req=getMapFromMaps(pmsaConfig,"renv","jrequest");
        bool bBypassed=false;
        if(req==NULL){
          map* error=createMap("code","BadRequest");
          addToMap(error,"message",_("The request body is empty"));
          setMapInMaps(pmsaConfig,"lenv","status_code","400 Bad Request");
          localPrintExceptionJ(&pmsaConfig,error);
          freeMaps (&pmsaConfig);
          free (pmsaConfig);
          free (REQUEST);
          json_object_put(res);
          freeMap (inputs);
          free (*inputs);
          *inputs=NULL;
          freeMap (&error);
          free (error);
          free(pcaCgiQueryString);
          xmlCleanupParser ();
          zooXmlCleanupNs ();
          return 1;
        }
        if(strstr(cgiContentType,"multipart/related")==NULL)
          setMapInMaps(pmsaConfig,"request","Content-Type",cgiContentType);
#ifdef DRU_ENABLED
        json_object *jobj = convertCwlToOGCAppPkg(pmsaConfig,request_inputs);
#else
        json_object *jobj = NULL;
#endif
        if(jobj==NULL){
          const char *mystring = NULL;
          int slen = 0;
          enum json_tokener_error jerr;
          struct json_tokener* tok=json_tokener_new();
          do {
            mystring = req->value;
            slen = strlen(mystring);
            jobj = json_tokener_parse_ex(tok, mystring, slen);
          } while ((jerr = json_tokener_get_error(tok)) == json_tokener_continue);
          if (jerr != json_tokener_success) {
            map* pmaError=createMap("code","InvalidParameterValue");
            const char* pcTmpErr=json_tokener_error_desc(jerr);
            const char* pccErr=_("ZOO-Kernel cannot parse your POST data: %s");
            char* pcaMessage=(char*)malloc((strlen(pcTmpErr)+strlen(pccErr)+1)*sizeof(char));
            sprintf(pcaMessage,pccErr,pcTmpErr);
            addToMap(pmaError,"message",pcaMessage);
            localPrintExceptionJ(&pmsaConfig,pmaError);
            ZOO_ERROR("ZOO-Kernel cannot parse your POST data: %s\n", json_tokener_error_desc(jerr));
            json_tokener_free(tok);
            free(pcaMessage);
            freeMap(&pmaError);
            free(pmaError);
            json_object_put(res);
            free(pcaCgiQueryString);
            freeMaps(&pmsaConfig);
            free(pmsaConfig);
            return 1;
          }
          if (tok->char_offset < slen){
            map* pmaError=createMap("code","InvalidParameterValue");
            const char* pcTmpErr="None";
            const char* pccErr=_("ZOO-Kernel cannot parse your POST data: %s");
            char* pcaMessage=(char*)malloc((strlen(pcTmpErr)+strlen(pccErr)+1)*sizeof(char));
            sprintf(pcaMessage,pccErr,pcTmpErr);
            addToMap(pmaError,"message",pcaMessage);
            localPrintExceptionJ(&pmsaConfig,pmaError);
            ZOO_ERROR("ZOO-Kernel cannot parse your POST data: %s\n", json_tokener_error_desc(jerr));
            json_tokener_free(tok);
            free(pcaMessage);
            freeMap(&pmaError);
            free(pmaError);
            json_object_put(jobj);
            json_object_put(res);
            free(pcaCgiQueryString);
            freeMaps(&pmsaConfig);
            free(pmsaConfig);
            return 1;
          }
          json_tokener_free(tok);
        }
#ifdef DRU_ENABLED
        convertOGCAppPkgToExecute(pmsaConfig,request_inputs,&jobj);
#endif
        char* cIdentifier=NULL;
        map* preference=getMapFromMaps(pmsaConfig,"renv","HTTP_PREFER");
        map* mode=getMap(request_inputs,"mode");
        json_object* json_io=NULL;
        if(!jsonIsFalse(json_object_object_get_ex(jobj,"id",&json_io))){
          cIdentifier=zStrdup(json_object_get_string(json_io));
        }
        else if(strstr(pcaCgiQueryString,"/processes/")!=NULL && strlen(pcaCgiQueryString)>11){
          cIdentifier=zStrdup(strstr(pcaCgiQueryString,"/processes/")+11);
          if(strstr(cIdentifier,"execution")!=NULL)
            cIdentifier[strlen(cIdentifier)-10]=0;
        }
#ifdef DRU_ENABLED
        else if( deployServiceProvider!=NULL ) {
          cIdentifier = deployServiceProvider->value;
        }
        map* pmIsDeployed=getMapFromMaps(pmsaConfig,"lenv","isDeployed");
        bool isAlreadyDeployed=false;
        if(pmIsDeployed!=NULL && strncasecmp(pmIsDeployed->value,"true",4)==0){
          eres=SERVICE_DEPLOYED;
          ZOO_DEBUG("Service is already deployed, skipping deployment step %d.", eres);
          isAlreadyDeployed=true;
          bBypassed=true;
          if(cIdentifier!=NULL &&
              (deployServiceProvider==NULL || cIdentifier!=deployServiceProvider->value))
            free(cIdentifier);
          json_object_put(jobj);
          goto printDescription;
        }
#endif
        if(cIdentifier!=NULL)
          addToMap(request_inputs,"Identifier",cIdentifier);
        if(fetchService(zooRegistry,&pmsaConfig,&s1,request_inputs,conf_dir_,cIdentifier,localPrintExceptionJ)!=0){
          // Cleanup memory
          register_signals(donothing);
          ZOO_ERROR("fetch service failed!");
          if(zooRegistry!=NULL){
            freeRegistry(&zooRegistry);
            free(zooRegistry);
          }
#ifdef DRU_ENABLED
          if(deployServiceProvider==NULL || cIdentifier!=deployServiceProvider->value)
#endif
            free(cIdentifier);
          json_object_put(jobj);
          freeMaps(&pmsaConfig);
          free(pmsaConfig);
          free(REQUEST);
          json_object_put(res);
          freeMap(inputs);
          free(*inputs);
          *inputs=NULL;
          free(pcaCgiQueryString);
          xmlCleanupParser();
          zooXmlCleanupNs();
          return -1;
        }
#ifdef DRU_ENABLED
        if(deployServiceProvider==NULL || cIdentifier!=deployServiceProvider->value)
#endif
          free(cIdentifier);
        if((preference!=NULL && strstr(preference->value,"respond-async")!=NULL) ||
            (mode!=NULL && strncasecmp(mode->value,"async",5)==0))
          setMapInMaps(pmsaConfig,"lenv","execute_mode","async");
        parseJRequest(pmsaConfig,s1,jobj,request_inputs,&request_input_real_format,&request_output_real_format);
        json_object_put(jobj);
#ifdef DRU_ENABLED
        if(s1!= NULL && s1->content!=NULL){
          map* pmOpenEOGraph=getMap(s1->content,"serviceSubType");
          if(pmOpenEOGraph!=NULL){
            // Only support OpenEO UDP
            map* pmPwd=getMapFromMaps(pmsaConfig,"auth_env","cwd");
            fflush(stderr);
            if(pmPwd!=NULL){
              // Add a graph extra input and update the serviceProvider
              char *pcaReference=(char*)malloc((strlen(pmPwd->value)+strlen(s1->name)+13)*sizeof(char));
              sprintf(pcaReference,"%s/%s_graph.json",pmPwd->value,s1->name);
              maps *pmaOpenEo=createMaps("OpenEOGraph");
              pmaOpenEo->content=createMap("cache_file",pcaReference);
              free(pcaReference);
              addToMap(pmaOpenEo->content,"mimeType","application/openeo");
              addMapsToMaps(&request_input_real_format,pmaOpenEo);
              freeMaps(&pmaOpenEo);
              free(pmaOpenEo);
              // Update the service serviceProvider here
              map* pmServiceProvider=getMap(s1->content,"serviceProvider");
              free(pmServiceProvider->value);
              pmServiceProvider->value=zStrdup("OpenEO");
              free(s1->name);
              s1->name=zStrdup("run");
            }
          }
        }
#endif
        if((preference!=NULL && strstr(preference->value,"respond-async")!=NULL) ||
           (mode!=NULL && strncasecmp(mode->value,"async",5)==0)) {
          if(mode==NULL){
            setMapInMaps(pmsaConfig,"request","mode","async");
            addToMap(request_inputs,"mode","async");
            mode=getMap(request_inputs,"mode");
          }
#ifdef DEBUG
          fprintf (stderr, "\nPID : %d\n", cpid);
#endif
          //setMapInMaps(pmsaConfig,"lenv","no-headers","true");
#ifdef USE_AMQP
          publish_amqp_msg(pmsaConfig,&eres,request_inputs,request_input_real_format,request_output_real_format);
          if(eres!=SERVICE_ACCEPTED){
            map* pmaError=createMap("code","InternalError");
            addToMap(pmaError,"message",_("The service failed to send message through AMQP."));
            localPrintExceptionJ(&pmsaConfig,pmaError);
            freeMap(&pmaError);
            free(pmaError);
            return 1;
          }
#ifdef RELY_ON_DB
          init_sql(pmsaConfig);
          recordServiceStatus(pmsaConfig);
          recordRequest(pmsaConfig,request_inputs);
#endif
#ifdef USE_CALLBACK
          invokeCallback(&pmsaConfig,NULL,NULL,0,0);
#endif

          eres = SERVICE_ACCEPTED;
          createStatusFile(pmsaConfig,eres);
          if(preference!=NULL)
            setMapInMaps(pmsaConfig,"headers","Preference-Applied",preference->value);
          setMapInMaps(pmsaConfig,"headers","Status","201 Created");
          map* pmTmp=getMapFromMaps(pmsaConfig,"lenv","usid");
          if(pmTmp!=NULL){
            if(res!=NULL)
              json_object_put(res);
            res=printJobStatus(&pmsaConfig,pmTmp->value);
          }
#else

#ifndef WIN32
          int pid = fork ();
#else
          if (cgiSid == NULL)
            {
              createProcess (pmsaConfig, request_inputs, s1, NULL, cpid,
                             request_input_real_format,
                             request_output_real_format);
              pid = cpid;
            }
          else
            {
              pid = 0;
              cpid = atoi (cgiSid);
              updateStatus(pmsaConfig,0,_("Initializing"));
            }
#endif
          if (pid > 0)
            {

              //
              // dady :
              // set status to SERVICE_ACCEPTED
              //
#ifdef DEBUG
              fprintf (stderr, "father pid continue (origin %d) %d ...\n", cpid,
                       zGetpid ());
#endif
              eres = SERVICE_ACCEPTED;
              createStatusFile(pmsaConfig,eres);
              map* pmUsid = getMapFromMaps (pmsaConfig, "lenv", "usid");
              map* pmOsid = getMapFromMaps (pmsaConfig, "lenv", "osid");
              map* pmTmpPath = getMapFromMaps (pmsaConfig, "main", "tmpPath");

              createSPidFile(pmsaConfig,pmTmpPath->value);
              createLenvFile(pmsaConfig,pmTmpPath->value,pmUsid->value);

              if(preference!=NULL)
                setMapInMaps(pmsaConfig,"headers","Preference-Applied",preference->value);
              //invokeBasicCallback(pmsaConfig,SERVICE_ACCEPTED);
              setMapInMaps(pmsaConfig,"headers","Status","201 Created");
              map* pmTmp=getMapFromMaps(pmsaConfig,"lenv","usid");
              if(pmTmp!=NULL){
                if(res!=NULL)
                  json_object_put(res);
                res=printJobStatus(&pmsaConfig,pmTmp->value);
              }
            }
          else if (pid == 0)
            {
              eres = SERVICE_STARTED;
              //
              // son : have to close the stdout, stdin and stderr to let the parent
              // process answer to http client.
              //
              map* oid = getMapFromMaps (pmsaConfig, "lenv", "oIdentifier");
              map* usid = getMapFromMaps (pmsaConfig, "lenv", "uusid");
              map* tmpm = getMapFromMaps (pmsaConfig, "lenv", "osid");
              int cpid = atoi (tmpm->value);
              pid=cpid;
              r_inputs = getMapFromMaps (pmsaConfig, "main", "tmpPath");
              setMapInMaps (pmsaConfig, "lenv", "async","true");
              map* r_inputs1 = createMap("ServiceName", s1->name);
              // Create the filename for the result file (.res)
              fbkpres =
                (char *)
                malloc ((strlen (r_inputs->value) +
                         strlen (usid->value) + 7) * sizeof (char));
              sprintf (fbkpres, "%s/%s.res", r_inputs->value, usid->value);
              bmap = createMaps("status");
              bmap->content=createMap("usid",usid->value);
              addToMap(bmap->content,"sid",tmpm->value);
              addIntToMap(bmap->content,"pid",zGetpid());

              createSPidFile(pmsaConfig,r_inputs->value);

              fbkp =
                (char *)
                malloc ((strlen (r_inputs->value) +
                         strlen (usid->value) + 7) * sizeof (char));
              sprintf (fbkp, "%s/%s.json", r_inputs->value,
                       usid->value);
              setMapInMaps (pmsaConfig, "lenv", "file.responseInit", fbkp);
#ifdef DEBUG
              fprintf (stderr, "RUN IN BACKGROUND MODE \n");
              fprintf (stderr, "son pid continue (origin %d) %d ...\n", cpid,
                       zGetpid ());
              fprintf (stderr, "\nFILE TO STORE DATA %s\n", r_inputs->value);
#endif

#ifndef LOG_CONSOLE_ENABLED
              flog =
                (char *)
                malloc ((strlen (r_inputs->value) + strlen (oid->value) +
                         strlen (usid->value) + 13) * sizeof (char));
              sprintf (flog, "%s/%s_%s_error.log", r_inputs->value,
                       oid->value, usid->value);
              setMapInMaps (pmsaConfig, "lenv", "file.log", flog);
              freopen (flog, "w+", stderr);
              fflush (stderr);
#endif
              f0 = freopen (fbkp, "w+", stdout);
              rewind (stdout);
#ifndef WIN32
              fclose (stdin);
#endif
#ifdef RELY_ON_DB
              init_sql(pmsaConfig);
              recordServiceStatus(pmsaConfig);
#endif
#ifdef USE_CALLBACK
              invokeCallback(&pmsaConfig,NULL,NULL,0,0);
#endif
              invokeBasicCallback(pmsaConfig,SERVICE_STARTED);
              createStatusFile(pmsaConfig,SERVICE_STARTED);
              fbkp1 =
                (char *)
                malloc ((strlen (r_inputs->value) + strlen (oid->value) +
                         strlen (usid->value) + 15) * sizeof (char));
              sprintf (fbkp1, "%s/%s_final_%s.json", r_inputs->value,
                       oid->value, usid->value);
              setMapInMaps (pmsaConfig, "lenv", "file.responseFinal", fbkp1);

              f1 = freopen (fbkp1, "w+", stdout);

              map* serviceTypeMap=getMap(s1->content,"serviceType");
              if(serviceTypeMap!=NULL)
                setMapInMaps (pmsaConfig, "lenv", "serviceType", serviceTypeMap->value);

              createLenvFile(pmsaConfig,r_inputs->value,usid->value);

              map* testMap=getMapFromMaps(pmsaConfig,"main","memory");
              int iLoadHttpRequests=loadHttpRequests(pmsaConfig,request_input_real_format);
              if(iLoadHttpRequests<0)
                errorException(&pmsaConfig,_("Unable to add a request in the queue."),"InternalError",NULL);
              if(iLoadHttpRequests<0 ||
                 validateRequest(&pmsaConfig,s1,request_inputs, &request_input_real_format,&request_output_real_format,NULL)<0){
                        freeMaps(&pmsaConfig);
                        free(pmsaConfig);
                        freeMaps (&request_input_real_format);
                        free (request_input_real_format);
                        freeMaps (&request_output_real_format);
                        free (request_output_real_format);
                        json_object_put(res);
                        free(pcaCgiQueryString);
                        freeService (&s1);
                        free(s1);
                        return -1;
                  }
              loadServiceAndRun (&pmsaConfig, s1, request_inputs,
                                 &request_input_real_format,
                                 &request_output_real_format, &eres);
              setMapInMaps(pmsaConfig,"lenv","force","true");
              createStatusFile(pmsaConfig,eres);
              setMapInMaps(pmsaConfig,"lenv","force","false");
              setMapInMaps(pmsaConfig,"lenv","no-headers","true");
              fflush(stdout);
              rewind(stdout);
              if(res!=NULL)
                json_object_put(res);
              res=printJResult(&pmsaConfig,s1,request_output_real_format,eres);
              const char* jsonStr0=json_object_to_json_string_ext(res,JSON_C_TO_STRING_NOSLASHESCAPE);
              if(getMapFromMaps(pmsaConfig,"lenv","jsonStr")==NULL)
                setMapInMaps(pmsaConfig,"lenv","jsonStr",jsonStr0);
              invokeBasicCallback(pmsaConfig,eres);
#ifdef DRU_ENABLED
              // Fetch infromations from main.cfg again after execution
              deployServiceProvider=getMapFromMaps(pmsaConfig,"servicesNamespace","deploy_service_provider");
              undeployServiceProvider=getMapFromMaps(pmsaConfig,"servicesNamespace","undeploy_service_provider");
#endif
            }
#endif
        }else{
          // request is synchronous
          map* pmMutable=getMap(s1->content,"mutable");
          // Does not allow synchronous mode for mutable processes
          if(pmMutable!=NULL && 
            (strncasecmp(pmMutable->value,"true",4)==0 ||
            strncmp(pmMutable->value,"1",1)==0)){
            map* pmError=createMap("code","None");
            addToMap(pmError,"message",_("The synchronous mode is not allowed for mutable services."));
            localPrintExceptionJ(&pmsaConfig,pmError);
            freeMap(&pmError);
            free(pmError);
            freeMaps(&pmsaConfig);
            free(pmsaConfig);
            freeMaps (&request_input_real_format);
            free (request_input_real_format);
            freeMaps (&request_output_real_format);
            free (request_output_real_format);
            json_object_put(res);
            free(pcaCgiQueryString);
            freeService (&s1);
            free(s1);
            return 1;
          }
          int iLoadHttpRequests=loadHttpRequests(pmsaConfig,request_input_real_format);
          if(iLoadHttpRequests<0)
            errorException(&pmsaConfig,_("Unable to add a request in the queue."),"InternalError",NULL);
          if(iLoadHttpRequests<0 ||
             validateRequest(&pmsaConfig,s1,request_inputs, &request_input_real_format,&request_output_real_format,NULL)<0){
            freeMaps(&pmsaConfig);
            free(pmsaConfig);
            freeMaps (&request_input_real_format);
            free (request_input_real_format);
            freeMaps (&request_output_real_format);
            free (request_output_real_format);
            json_object_put(res);
            free(pcaCgiQueryString);
            freeService (&s1);
            free(s1);
            return -1;
          }
          loadServiceAndRun (&pmsaConfig,s1,request_inputs,
                             &request_input_real_format,
                             &request_output_real_format,&eres);
          if(res!=NULL){
            json_object_put(res);
            res=NULL;
          }

#ifdef DRU_ENABLED
          // Fetch infromations from main.cfg again after execution
          deployServiceProvider=getMapFromMaps(pmsaConfig,"servicesNamespace","deploy_service_provider");
          undeployServiceProvider=getMapFromMaps(pmsaConfig,"servicesNamespace","undeploy_service_provider");
          bool bIsDeploy=(deployServiceProvider!=NULL &&
                          strcmp(deployServiceProvider->value,s1->name)==0);
          bool bIsUndeploy=(undeployServiceProvider!=NULL &&
                            strcmp(undeployServiceProvider->value,s1->name)==0);
          if(eres!=SERVICE_DEPLOYED && eres!=SERVICE_UNDEPLOYED &&
             ( bIsDeploy || bIsUndeploy) ){
            // Use the correct type DuplicatedProcess
            // http://www.opengis.net/def/exceptions/ogcapi-processes-2/1.0/duplicated-process
            // And set response status to 409 Conflict
            map* pmError=NULL;
            if(bIsDeploy){
              if(getMapFromMaps(pmsaConfig,"headers","Status")==NULL){
                setMapInMaps(pmsaConfig,"headers","Status","409 Conflict");
                pmError=createMap("code","DuplicatedProcess");
                addToMap(pmError,"message",_("A service with the same identifier is already deployed"));
              }
            }else{
              pmError=createMap("code","InternalError");
              addToMap(pmError,"message",_("An error occured when trying to undeploy your service."));
            }
            localPrintExceptionJ(&pmsaConfig,pmError);
            setMapInMaps(pmsaConfig,"lenv","no-headers","true");
            setMapInMaps(pmsaConfig,"lenv","hasPrinted","true");
            // Cleanup memory
            freeMap(&pmError);
            free(pmError);
            freeMaps(&pmsaConfig);
            free(pmsaConfig);
            freeMaps (&request_input_real_format);
            free (request_input_real_format);
            freeMaps (&request_output_real_format);
            free (request_output_real_format);
            json_object_put(res);
            free(pcaCgiQueryString);
            freeService (&s1);
            free(s1);
            return 1;
          }else
            if(!bIsDeploy && !bIsUndeploy)
#endif
              res=printJResult(&pmsaConfig,s1,request_output_real_format,eres);
          if(getMapFromMaps(pmsaConfig,"openapi","ensure_storing_result_every_execute")!=NULL)
            setMapInMaps(pmsaConfig,"lenv","output_response","true");
        }
        freeService (&s1);
        free(s1);
#ifdef DRU_ENABLED
        if(deployServiceProvider!=NULL && undeployServiceProvider!=NULL){
        printDescription:
          if(bBypassed){
            // Fetch informations from main.cfg again after execution
            deployServiceProvider=getMapFromMaps(pmsaConfig,"servicesNamespace","deploy_service_provider");
            undeployServiceProvider=getMapFromMaps(pmsaConfig,"servicesNamespace","undeploy_service_provider");
          }
          map* pmTmp=getMap(request_inputs,"Identifier");
          if(pmTmp==NULL)
            pmTmp=getMapFromMaps(pmsaConfig,"lenv","Identifier");
          if((eres==SERVICE_DEPLOYED || eres==SERVICE_UNDEPLOYED) && pmTmp!=NULL &&
             (strcmp(pmTmp->value,deployServiceProvider->value)==0 || strcmp(pmTmp->value,undeployServiceProvider->value)==0) ) {
            map* pmDeployed=getMapFromMaps(pmsaConfig,"lenv","deployedServiceId");
            map* pmToDeploy=getMapFromMaps(pmsaConfig,"lenv","toDeploy");
            map* pmRootUrl=getMapFromMaps(pmsaConfig,"openapi","rootUrl");
            if(pmDeployed!=NULL && isValidProcessId(pmDeployed->value)==0){
              ZOO_ERROR("Invalid deployed process identifier, no file written");
              map* pmaError=createMap("code","InvalidParameterValue");
              addToMap(pmaError,"message",_("The deployed process identifier is not valid."));
              localPrintExceptionJ(&pmsaConfig,pmaError);
              freeMap(&pmaError);
              free(pmaError);
              pmDeployed=NULL;
              pmToDeploy=NULL;
            }
            if(pmToDeploy!=NULL && pmDeployed!=NULL &&
               strcmp(pmToDeploy->value,pmDeployed->value)!=0){
              char newPath[1024];
              getServicesNamespacePath(pmsaConfig,ntmp,newPath,1024);
              char* pcaFileName=(char*)malloc((strlen(newPath)+strlen(pmDeployed->value)+7)*sizeof(char));
              sprintf(pcaFileName,"%s/%s.zcfg",newPath,pmDeployed->value);
              unlink(pcaFileName);
              free(pcaFileName);
              pcaFileName=(char*)malloc((strlen(newPath)+strlen(pmDeployed->value)+7)*sizeof(char));
              sprintf(pcaFileName,"%s/%s.json",newPath,pmDeployed->value);
              unlink(pcaFileName);
              free(pcaFileName);
              map* pmError=createMap("code","NoSuchProcess");
              addToMap(pmError,"message",_("The process failed to be updated."));
              localPrintExceptionJ(&pmsaConfig,pmError);
              pmDeployed=NULL;
            }
            if(pmDeployed!=NULL){
              char newPath[1024];
              getServicesNamespacePath(pmsaConfig,ntmp,newPath,1024);
              char* pcaFileName=(char*)malloc((strlen(newPath)+strlen(pmDeployed->value)+7)*sizeof(char));
              map* pmContentType=getMapFromMaps(pmsaConfig,"request","Content-Type");
              if(pmContentType!=NULL && strstr(pmContentType->value,"json")!=NULL)
                sprintf(pcaFileName,"%s/%s.json",newPath,pmDeployed->value);
              else
                sprintf(pcaFileName,"%s/%s.cwl",newPath,pmDeployed->value);
              if(strcmp(pmTmp->value,deployServiceProvider->value)==0){
#ifdef USE_AMQP
                map* pmIsDeployed=getMapFromMaps(pmsaConfig,"lenv","isDeployed");
                if(pmIsDeployed==NULL || strncasecmp(pmIsDeployed->value,"true",4)!=0){
                  setMapInMaps(pmsaConfig,"lenv","noRunSql","true");
                  maps* pmsOutputsBis=NULL;
                  maps* pmsItem=request_output_real_format;
                  while(pmsItem!=NULL){
                    maps* pmsCurrent=createMaps(pmsItem->name);
                    map* pmContent=pmsItem->content;
                    while(pmContent!=NULL){
                      if(strcasecmp(pmContent->name,"value")!=0 &&
                         strcasecmp(pmContent->name,"size")!=0 )
                        if(pmsCurrent->content==NULL)
                          pmsCurrent->content=createMap(pmContent->name,pmContent->value);
                        else
                          addToMap(pmsCurrent->content,pmContent->name,pmContent->value);
                      pmContent=pmContent->next;
                    }
                    addMapsToMaps(&pmsOutputsBis,pmsCurrent);
                    freeMaps(&pmsCurrent);
                    free(pmsCurrent);
                    pmsItem=pmsItem->next;
                  }
                  publish_amqp_msg(pmsaConfig,&eres,request_inputs,request_input_real_format,pmsOutputsBis);
                  freeMaps(&pmsOutputsBis);
                  free(pmsOutputsBis);
                }
#endif
                setMapInMaps(pmsaConfig,"lenv","no-headers","true");
                FILE*  pfRequest=fopen(pcaFileName,"wb+");
                if(pfRequest!=NULL){
                  map* pmJRequest=getMap(request_inputs,"jrequest");
                  if(pmJRequest!=NULL)
                    fwrite(pmJRequest->value,1,strlen(pmJRequest->value),pfRequest);
                  fclose(pfRequest);
                }
                setMapInMaps(pmsaConfig,"lenv","requestType","GetCapabilities");
                setMapInMaps(pmsaConfig,"lenv","Identifier",pmDeployed->value);
                setMapInMaps(pmsaConfig,"lenv","oIdentifier",pmDeployed->value);
                json_object *res3=json_object_new_object();
                json_object *res4=json_object_new_array();
                setMapInMaps(pmsaConfig,"lenv","processValidators","true");
                int t=fetchServicesForDescription(NULL, &pmsaConfig, pmDeployed->value,
                                                  printGetCapabilitiesForProcessJ,
                                                  (void*) res4, (void*) res3, ntmp,
                                                  request_inputs,
                                                  localPrintExceptionJ);
                if(json_object_array_length(res4)==0){
                  json_object_put(res4);
                  json_object_put(res3);
                  free (REQUEST);
                  freeMap (inputs);
                  free (*inputs);
                  *inputs=NULL;
                  free(pcaCgiQueryString);
                  return 1;
                }
                json_object *res5=json_object_array_get_idx(res4,0);
                const char* jsonStr=json_object_to_json_string_ext(res5,JSON_C_TO_STRING_NOSLASHESCAPE);
                setMapInMaps(pmsaConfig,"lenv","no-headers","false");
                // In case security is activated, then execute the security module
                ensureFiltered(&pmsaConfig,"out");
                map* pmORequestMethod=getMapFromMaps(pmsaConfig,"lenv","orequest_method");
                if(pmORequestMethod!=NULL && strncasecmp(pmORequestMethod->value,"put",3)==0)
                  setMapInMaps(pmsaConfig,"headers","Status","204 No Content");
                // Refresh pmRootUrl and pmDeployed from the m maps pmDeployed
                // by the ensureFiltered invocation
                maps* pmsTmp1=getMaps(pmsaConfig,"openapi");
                pmRootUrl=getMap(pmsTmp1->content,"rootUrl");
                pmsTmp1=getMaps(pmsaConfig,"lenv");
                pmDeployed=getMap(pmsTmp1->content,"deployedServiceId");
                // Go back to normal handling
                char* pcaLocation=(char*)malloc((strlen(pmRootUrl->value)+strlen(pmDeployed->value)+12)*sizeof(char));
                sprintf(pcaLocation,"%s/processes/%s",pmRootUrl->value,pmDeployed->value);
                setMapInMaps(pmsaConfig,"headers","Location",pcaLocation);
                free(pcaLocation);
                if(pmORequestMethod!=NULL && strncasecmp(pmORequestMethod->value,"put",3)==0){
                  setMapInMaps(pmsaConfig,"headers","Status","204 No Content");
                }
                else{
                  setMapInMaps(pmsaConfig,"headers","Status","201 Created");
                }
                printHeaders(&pmsaConfig);
                if(pmORequestMethod!=NULL && strncasecmp(pmORequestMethod->value,"put",3)==0){
                }
                else{
                  printf("%s",jsonStr);
                  printf("\n");
                  fflush(stdout);
                }
                fflush(stdout);
                json_object_put(res3);
                json_object_put(res4);
                //json_object_put(res5);
                setMapInMaps(pmsaConfig,"lenv","no-headers","true");
                setMapInMaps(pmsaConfig,"lenv","hasPrinted","true");
                //if(res!=NULL)
                //  json_object_put(res);
                res=NULL;
              }else
                if(pmTmp!=NULL && strcmp(pmTmp->value,undeployServiceProvider->value)==0){
                  unlink(pcaFileName);
                  setMapInMaps(pmsaConfig,"headers","Status","204 No Content");
                  ensureFiltered(&pmsaConfig,"out");
                  printHeaders(&pmsaConfig);
                  setMapInMaps(pmsaConfig,"lenv","hasPrinted","true");
                  res=NULL;
                  ZOO_DEBUG("Service %s undeployed successfully.", pmTmp->value);
                }
              free(pcaFileName);
            }else{
              ensureFiltered(&pmsaConfig,"out");
              handleDRUError(&pmsaConfig);
              fflush(stdout);
            }
          }else{
            if(pmTmp!=NULL && (strcmp(pmTmp->value,deployServiceProvider->value)==0 || strcmp(pmTmp->value,undeployServiceProvider->value)==0) ){
              handleDRUError(&pmsaConfig);
              res=NULL;
            }
          }
        }
#endif
      }//else error
      else
        if(strstr(pcaCgiQueryString,"/jobs")==NULL &&
           strstr(pcaCgiQueryString,"/processes/")!=NULL &&
           (strstr(pcaCgiQueryString,"/processes/")+11)!=NULL &&
           strlen(strstr(pcaCgiQueryString,"/processes/")+11)>0){
          /* - /processes/{processId}/ */
          //ZOO_DEBUG(pcaCgiQueryString);
          json_object *res3=json_object_new_object();
          char *orig = NULL;
          orig = zStrdup (strstr(pcaCgiQueryString,"/processes/")+11);
          if(orig[strlen(orig)-1]=='/')
            orig[strlen(orig)-1]=0;
          setMapInMaps(pmsaConfig,"lenv","requestType","GetCapabilities");

          prepareLinksHeader(pmsaConfig,"/processes/{processID}");

          int t=fetchServicesForDescription(NULL, &pmsaConfig, orig,
                                            printGetCapabilitiesForProcessJ,
                                            NULL, (void*) res3, conf_dir_,
                                            request_inputs,
                                            localPrintExceptionJ);
          if(t==1){
            json_object_put(res);
            json_object_put(res3);
            free(orig);
            free(pcaCgiQueryString);
            map* pmTest=getMap(request_inputs,"shouldFree");
            if(pmTest!=NULL && strcmp(pmTest->value,"true")==0){
              freeMap(&request_inputs);
              free(request_inputs);
              request_inputs=NULL;
            }
            return 1;
          }
          json_object_put(res);
          res=json_object_get(res3);
          free(orig);
          json_object_put(res3);
        }else{
          char* cIdentifier=NULL;
          if(strstr(pcaCgiQueryString,"/processes/")!=NULL){

            int len0=strlen(strstr(pcaCgiQueryString,"/processes/")+11);
            int len1=strlen(pcaCgiQueryString)-strlen(strstr(pcaCgiQueryString,"/job"));
            cIdentifier=(char*)malloc((len1-10)*sizeof(char));
            int cnt=0;
            for(int j=11;j<len1;j++){
              cIdentifier[cnt]=pcaCgiQueryString[j];
              cIdentifier[cnt+1]=0;
              cnt++;
            }
            if(fetchService(zooRegistry,&pmsaConfig,&s1,
                         request_inputs,conf_dir_,cIdentifier,localPrintExceptionJ)!=0){
            }
            else if(s1!=NULL){
              freeService(&s1);
              free(s1);
              s1=NULL;
            }
            free(cIdentifier);
          }else{
            map* pmError=createMap("code","InternalError");
            addToMap(pmError,"message",_("Something went wrong, no more information available."));
            localPrintExceptionJ(&pmsaConfig,pmError);
            freeMap(&pmError);
            free(pmError);
            freeMaps(&pmsaConfig);
            free(pmsaConfig);
            freeMaps (&request_input_real_format);
            free (request_input_real_format);
            freeMaps (&request_output_real_format);
            free (request_output_real_format);
            json_object_put(res);
            free(pcaCgiQueryString);
            return 1;
          }
        }

    }
    if(res!=NULL){
        const char* pccResult=json_object_to_json_string_ext(res,JSON_C_TO_STRING_NOSLASHESCAPE);
        setMapInMaps(pmsaConfig,"lenv","json_response_object",pccResult);
    }
  jsonPrintOut:
    //dumpMaps(pmsaConfig);
    ensureFiltered(&pmsaConfig,"out");
    map* pmHasPrinted=getMapFromMaps(pmsaConfig,"lenv","hasPrinted");
    if(res!=NULL && (pmHasPrinted==NULL || strncasecmp(pmHasPrinted->value,"false",5)==0)){
      if((pmHasPrinted=getMapFromMaps(pmsaConfig,"lenv","no-headers"))==NULL ||  strncasecmp(pmHasPrinted->value,"false",5)==0) {
        printHeaders(&pmsaConfig);
        if(getMapFromMaps(pmsaConfig,"headers","Status")==NULL)
          if (eres == 7){
              printf("Status: 204 NoContent \r\n\r\n");
          } else {
              printf("Status: 200 OK \r\n\r\n");
          }
      }
      map* pmResponseObject=getMapFromMaps(pmsaConfig,"lenv","json_response_object");
      if(pmResponseObject!=NULL){
        if(getMapFromMaps(pmsaConfig,"lenv","output_response")!=NULL) {
          map* pmTmpPath=getMapFromMaps(pmsaConfig,"main","tmpPath");
          map* pmUuid=getMapFromMaps(pmsaConfig,"lenv","usid");
          if(pmTmpPath!=NULL && pmUuid!=NULL){

            // Create the filename for the result file (.res)
            map* pmSid=getMapFromMaps(pmsaConfig,"lenv","sid");
            fbkpres =
              (char *)
              malloc ((strlen (pmTmpPath->value) +
                       strlen (pmUuid->value) + 7) * sizeof (char));
            sprintf (fbkpres, "%s/%s.res", pmTmpPath->value, pmUuid->value);
            bmap = createMaps("status");
            bmap->content=createMap("usid",pmUuid->value);
            addToMap(bmap->content,"sid",pmSid->value);
            addIntToMap(bmap->content,"pid",zGetpid());
            switch(eres){
            default:
            case SERVICE_FAILED:
              setMapInMaps(bmap,"status","status",wpsStatus[1]);
              setMapInMaps(pmsaConfig,"lenv","fstate",wpsStatus[1]);
              break;
            case SERVICE_SUCCEEDED:
              setMapInMaps(bmap,"status","status",wpsStatus[0]);
              setMapInMaps(pmsaConfig,"lenv","fstate",wpsStatus[0]);
              break;
            }
            dumpMapsToFile(bmap,fbkpres,1);
            free(fbkpres);

            // Only required to produce the .sid file (pid is only required for
            // runing services)
            createXidFile(pmsaConfig,pmTmpPath->value,pmUuid->value,"sid",pmSid->value);
            createLenvFile(pmsaConfig,pmTmpPath->value,pmUuid->value);

            char* pcaPath =
              (char *) malloc ((strlen (pmTmpPath->value) +
                                strlen (pmUuid->value) + 7) * sizeof (char));
            sprintf (pcaPath, "%s/%s.json", pmTmpPath->value, pmUuid->value);
            FILE* pfResponse=fopen(pcaPath,"w");
            if(pfResponse!=NULL){
              fwrite ((void*)pmResponseObject->value, 1, strlen(pmResponseObject->value), pfResponse);
              fclose(pfResponse);
            }
            pmTmpPath=getMapFromMaps(pmsaConfig,"main","tmpUrl");
            free(pcaPath);
            pcaPath =
              (char *)
              malloc ((strlen (pmTmpPath->value) +
                       strlen (pmUuid->value) + 14) * sizeof (char));
            sprintf (pcaPath, "%s/%s_status.json",
                     pmTmpPath->value,pmUuid->value);
            char* pcaLink =
              (char *) malloc ((strlen (pcaPath) + 16) * sizeof (char));
            sprintf(pcaLink,"%s; rel=monitor",pcaPath);
            setMapInMaps(pmsaConfig,"headers","Link",pcaLink);
            setMapInMaps(pmsaConfig,"headers","Status","200 OK");
            free(pcaPath);
            free(pcaLink);
          }
        }
        if(getMapFromMaps(pmsaConfig,"lenv","no-content")==NULL){
          printf("%s",pmResponseObject->value);
          printf("\n");
        }
        fflush(stdout);
        if(getMapFromMaps(pmsaConfig,"lenv","output_response")!=NULL){
          createStatusFile(pmsaConfig,eres);
        }
      }
    }
    if(res!=NULL)
      json_object_put(res);
    free(pcaCgiQueryString);
    map* pmTest=getMap(request_inputs,"shouldFree");
    if(pmTest!=NULL){
      freeMap (inputs);
      free (*inputs);
      *inputs=NULL;
      freeMap(&r_inputs);
      free (r_inputs);
      r_inputs=NULL;
    }
#endif
  }else{
    //
    // WPS 1.0.0 and 2.0.0 starts here
    //
    setMapInMaps(pmsaConfig,"main","executionType","xml");
    //Check for minimum inputs
    map* version=getMap(request_inputs,"version");
    if(version==NULL)
      version=getMapFromMaps(pmsaConfig,"main","version");
    setMapInMaps(pmsaConfig,"main","rversion",version->value);
    int vid=getVersionId(version->value);
    if(vid<0){
      if((version=getMap(request_inputs,"version"))!=NULL){
        char* pcaMessage=(char*) malloc((strlen(version->value)+41)*sizeof(char));
        sprintf(pcaMessage,"The value for version was not recogized %s",version->value);
        map* pmError=createMap("text",pcaMessage);
        addToMap(pmError,"locator","version");
        addToMap(pmError,"code","VersionNegotiationFailed");
        printExceptionReportResponse(&pmsaConfig,pmError);
        freeMap(&pmError);
        free(pmError);
        free(pcaMessage);
        return 0;
      }
      vid=0;
    }
    map* err=NULL;
    const char **vvr=(const char**)requests[vid];
    checkValidValue(request_inputs,&err,"request",vvr,1);
    const char *vvs[]={
      "WPS",
      NULL
    };
    if(err!=NULL){
      checkValidValue(request_inputs,&err,"service",(const char**)vvs,1);
      printExceptionReportResponse (&pmsaConfig, err);
      freeMap(&err);
      free(err);
      if (count (request_inputs) == 1)
        {
          freeMap (&request_inputs);
          free (request_inputs);
        }
      freeMaps (&pmsaConfig);
      free (pmsaConfig);
      return 1;
    }
    checkValidValue(request_inputs,&err,"service",(const char**)vvs,1);

    const char *vvv[]={
      "1.0.0",
      "2.0.0",
      NULL
    };
    r_inputs = getMap (request_inputs, "Request");
    if(r_inputs!=NULL)
      REQUEST = zStrdup (r_inputs->value);
    int reqId=-1;
    if (strncasecmp (REQUEST, "GetCapabilities", 15) != 0){
      checkValidValue(request_inputs,&err,"version",(const char**)vvv,1);
      int j=0;
      for(j=0;j<nbSupportedRequests;j++){
        if(requests[vid][j]!=NULL && requests[vid][j+1]!=NULL){
          if(j<nbReqIdentifier && strncasecmp(REQUEST,requests[vid][j+1],strlen(requests[vid][j+1]))==0){
            checkValidValue(request_inputs,&err,"identifier",NULL,1);
            reqId=j+1;
            break;
          }
          else
            if(j>=nbReqIdentifier && j<nbReqIdentifier+nbReqJob &&
               strncasecmp(REQUEST,requests[vid][j+1],strlen(requests[vid][j+1]))==0){
              checkValidValue(request_inputs,&err,"jobid",NULL,1);
              reqId=j+1;
              break;
            }
        }else
          break;
      }
    }else{
      checkValidValue(request_inputs,&err,"AcceptVersions",(const char**)vvv,-1);
      map* version1=getMap(request_inputs,"AcceptVersions");
      if(version1!=NULL){
        if(strstr(version1->value,schemas[1][0])!=NULL){
          addToMap(request_inputs,"version",schemas[1][0]);
          setMapInMaps(pmsaConfig,"main","rversion",schemas[1][0]);
        }
        else{
          addToMap(request_inputs,"version",version1->value);
          setMapInMaps(pmsaConfig,"main","rversion",version1->value);
        }
        version=getMap(request_inputs,"version");
      }
    }
    if(err!=NULL){
      printExceptionReportResponse (&pmsaConfig, err);
      freeMap(&err);
      free(err);
      if (count (request_inputs) == 1)
        {
          freeMap (&request_inputs);
          free (request_inputs);
        }
      free(REQUEST);
      freeMaps (&pmsaConfig);
      free (pmsaConfig);
      return 1;
    }

    r_inputs = getMap (request_inputs, "serviceprovider");
    if (r_inputs == NULL)
      {
        addToMap (request_inputs, "serviceprovider", "");
      }

    map *tmpm = getMapFromMaps (pmsaConfig, "main", "serverAddress");
    if (tmpm != NULL)
      SERVICE_URL = zStrdup (tmpm->value);
    else
      SERVICE_URL = zStrdup (DEFAULT_SERVICE_URL);


    int scount = 0;
#ifdef DEBUG
    dumpMap (r_inputs);
#endif

    if (strncasecmp (REQUEST, "GetCapabilities", 15) == 0)
      {
#ifdef DEBUG
        dumpMap (r_inputs);
#endif
        xmlDocPtr doc = xmlNewDoc (BAD_CAST "1.0");
        xmlNodePtr n=printGetCapabilitiesHeader(doc,pmsaConfig,(version!=NULL?version->value:"1.0.0"));
        /**
         * Here we need to close stdout to ensure that unsupported chars
         * has been found in the zcfg and then printed on stdout
         */
        int saved_stdout = zDup (fileno (stdout));
        zDup2 (fileno (stderr), fileno (stdout));

        maps* imports = getMaps(pmsaConfig, IMPORTSERVICE);
        if (imports != NULL) {
          map* zcfg = imports->content;
        
          while (zcfg != NULL) {
            if (zcfg->value != NULL) {
              service* svc = (service*) malloc(SERVICE_SIZE);
              if (svc == NULL || readServiceFile(pmsaConfig, zcfg->value, &svc, zcfg->name) < 0) {
                // pass over silently
                zcfg = zcfg->next;
                continue;
              }
              inheritance(zooRegistry, &svc);
              printGetCapabilitiesForProcess(zooRegistry, pmsaConfig, doc, n, svc);
              freeService(&svc);
              free(svc);
            }
            zcfg = zcfg->next;
          }
        }

        if (int res =
            recursReaddirF (&pmsaConfig, zooRegistry, doc, n, conf_dir, NULL, saved_stdout, 0,
                            printGetCapabilitiesForProcess) < 0)
          {
            freeMaps (&pmsaConfig);
            free (pmsaConfig);
            if(zooRegistry!=NULL){
              freeRegistry(&zooRegistry);
              free(zooRegistry);
            }
            free (REQUEST);
            free (SERVICE_URL);
            fflush (stdout);
            return res;
          }
        fflush (stdout);
        zDup2 (saved_stdout, fileno (stdout));
#ifdef META_DB
        fetchServicesFromDb(zooRegistry,pmsaConfig,doc,n,printGetCapabilitiesForProcess,1);
        close_sql(pmsaConfig,0);
#endif      
        printDocument (&pmsaConfig, doc, zGetpid ());
        freeMaps (&pmsaConfig);
        free (pmsaConfig);
        if(zooRegistry!=NULL){
          freeRegistry(&zooRegistry);
          free(zooRegistry);
        }
        free (REQUEST);
        free (SERVICE_URL);
        fflush (stdout);
        return 0;
      }
    else
      {
        r_inputs = getMap (request_inputs, "JobId");
        if(reqId>nbReqIdentifier){
          if (strncasecmp (REQUEST, "GetStatus", 9) == 0 ||
              strncasecmp (REQUEST, "GetResult", 9) == 0){
            runGetStatus(&pmsaConfig,r_inputs->value,REQUEST);
            cleanUpSql(pmsaConfig);
            freeMaps (&pmsaConfig);
            free(pmsaConfig);
            if(zooRegistry!=NULL){
              freeRegistry(&zooRegistry);
              free(zooRegistry);
            }
            free (REQUEST);
            free (SERVICE_URL);
            return 0;
          }
          else
            if (strncasecmp (REQUEST, "Dismiss", strlen(REQUEST)) == 0){
              runDismiss(pmsaConfig,r_inputs->value);
              freeMaps (&pmsaConfig);
              free (pmsaConfig);
              if(zooRegistry!=NULL){
                freeRegistry(&zooRegistry);
                free(zooRegistry);
              }
              free (REQUEST);
              free (SERVICE_URL);
              return 0;
            }
          return 0;
        }
        if(reqId<=nbReqIdentifier){
          r_inputs = getMap (request_inputs, "Identifier");

          struct dirent *dp;
          DIR *dirp = opendir (conf_dir);
          if (dirp == NULL)
            {
              errorException (&pmsaConfig, _("The specified path does not exist."),
                              "InternalError", NULL);
              freeMaps (&pmsaConfig);
              free (pmsaConfig);
              if(zooRegistry!=NULL){
                freeRegistry(&zooRegistry);
                free(zooRegistry);
              }
              free (REQUEST);
              free (SERVICE_URL);
              return 0;
            }
          if (strncasecmp (REQUEST, "DescribeProcess", 15) == 0)
            {
              /**
               * Loop over Identifier list
               */
              xmlDocPtr doc = xmlNewDoc (BAD_CAST "1.0");
              r_inputs = NULL;
              r_inputs = getMap (request_inputs, "version");
              xmlNodePtr n = printWPSHeader(doc,pmsaConfig,"DescribeProcess",
                                            root_nodes[vid][1],(version!=NULL?version->value:"1.0.0"),1);

              r_inputs = getMap (request_inputs, "Identifier");

              if(checkHiddenWpsServices(&pmsaConfig,r_inputs->value,false)!=0){
                xmlFreeDoc (doc);
                closedir (dirp);
                freeMaps (&pmsaConfig);
                free (pmsaConfig);
                if(zooRegistry!=NULL){
                  freeRegistry(&zooRegistry);
                  free(zooRegistry);
                }
                free (REQUEST);
                free (SERVICE_URL);
                return 1;
              }

              int t=fetchServicesForDescription(zooRegistry, &pmsaConfig, r_inputs->value,
                                          printDescribeProcessForProcess,
                                          (void*) doc, (void*) n, conf_dir,
                                          request_inputs,printExceptionReportResponse);
              if(t!=0){
                xmlFreeDoc (doc);
                closedir (dirp);
                free (REQUEST);
                freeMaps(&pmsaConfig);
                free(pmsaConfig);
                return 1;
              }
              printDocument (&pmsaConfig, doc, zGetpid ());
              freeMaps (&pmsaConfig);
              free (pmsaConfig);
              if(zooRegistry!=NULL){
                freeRegistry(&zooRegistry);
                free(zooRegistry);
              }
              free (REQUEST);
              free (SERVICE_URL);
              fflush (stdout);
              closedir (dirp);
#ifdef META_DB
              close_sql(pmsaConfig,0);
              //end_sql();
#endif
              return 0;
            }
          else if (strncasecmp (REQUEST, "Execute", strlen (REQUEST)) != 0)
            {
              map* version=getMapFromMaps(pmsaConfig,"main","rversion");
              int vid=getVersionId(version->value);
              int len = 0;
              int j = 0;
              for(j=0;j<nbSupportedRequests;j++){
                if(requests[vid][j]!=NULL)
                  len+=strlen(requests[vid][j])+2;
                else{
                  len+=4;
                  break;
                }
              }
              char *tmpStr=(char*)malloc(len*sizeof(char));
              int it=0;
              for(j=0;j<nbSupportedRequests;j++){
                if(requests[vid][j]!=NULL){
                  if(it==0){
                    sprintf(tmpStr,"%s",requests[vid][j]);
                    it++;
                  }else{
                    char *tmpS=zStrdup(tmpStr);
                    if(j+1<nbSupportedRequests && requests[vid][j+1]==NULL){
                      sprintf(tmpStr,"%s and %s",tmpS,requests[vid][j]);
                    }else{
                      sprintf(tmpStr,"%s, %s",tmpS,requests[vid][j]);
                    }
                    free(tmpS);
                  }
                }
                else{
                  len+=4;
                  break;
                }
              }
              char* message=(char*)malloc((61+len)*sizeof(char));
              sprintf(message,"The <request> value was not recognized. Allowed values are %s.",tmpStr);
              errorException (&pmsaConfig,_(message),"InvalidParameterValue", "request");
              ZOO_ERROR("No request found %s", REQUEST);
              closedir (dirp);
              freeMaps (&pmsaConfig);
              free (pmsaConfig);
              if(zooRegistry!=NULL){
                freeRegistry(&zooRegistry);
                free(zooRegistry);
              }
              free (REQUEST);
              free (SERVICE_URL);
              fflush (stdout);
              return 0;
            }
          closedir (dirp);
        }
      }

    map *postRequest = NULL;
    postRequest = getMap (request_inputs, "xrequest");

    if(vid==1 && postRequest==NULL){
      errorException (&pmsaConfig,_("Unable to run Execute request using the GET HTTP method"),"InvalidParameterValue", "request");
      freeMaps (&pmsaConfig);
      free (pmsaConfig);
      if(zooRegistry!=NULL){
        freeRegistry(&zooRegistry);
        free(zooRegistry);
      }
      free (REQUEST);
      free (SERVICE_URL);
      fflush (stdout);
      return 0;
    }
    s1 = NULL;

    r_inputs = getMap (request_inputs, "Identifier");
    if(checkHiddenWpsServices(&pmsaConfig,r_inputs->value,true)!=0){
      freeMaps(&pmsaConfig);
      free(pmsaConfig);
      if(zooRegistry!=NULL){
        freeRegistry(&zooRegistry);
        free(zooRegistry);
      }
      free (REQUEST);
      free (SERVICE_URL);
      return 1;
    }

    if(fetchService(zooRegistry,&pmsaConfig,&s1,request_inputs,conf_dir_,r_inputs->value,printExceptionReportResponse)!=0){
      // Service not found clear memory
      freeMaps(&pmsaConfig);
      free(pmsaConfig);
      if(zooRegistry!=NULL){
        freeRegistry(&zooRegistry);
        free(zooRegistry);
      }
      free (REQUEST);
      free (SERVICE_URL);
      return -1;
    }
  
#ifdef DEBUG
    dumpService (s1);
#endif
    int j;


    /**
     * Create the input and output maps data structure
     */
    int i = 0;
    HINTERNET res;
    hInternet = InternetOpen (
#ifndef WIN32
                              (LPCTSTR)
#endif
                              "ZooWPSClient\0",
                              INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);

#ifndef WIN32
    if (!CHECK_INET_HANDLE (hInternet))
      ZOO_WARNING("hInternet handle failed to initialize");
#endif
    maps *tmpmaps = request_input_real_format;

    if(parseRequest(&pmsaConfig,&request_inputs,s1,&request_input_real_format,&request_output_real_format,&hInternet)<0){
      freeMaps (&pmsaConfig);
      free (pmsaConfig);
      free (REQUEST);
      free (SERVICE_URL);
      InternetCloseHandle (&hInternet);
      freeService (&s1);
      free (s1);
#ifdef META_DB
      close_sql(pmsaConfig,0);
      end_sql();
#endif
      return 0;
    }
    //InternetCloseHandle (&hInternet);

    initAllEnvironment(pmsaConfig,request_inputs,ntmp,"xrequest");


#ifdef DEBUG
    dumpMap (request_inputs);
#endif

    map *status = getMap (request_inputs, "status");
    if(vid==0){
      // Need to check if we need to fork to load a status enabled 
      r_inputs = NULL;
      map *store = getMap (request_inputs, "storeExecuteResponse");
      /**
       * 05-007r7 WPS 1.0.0 page 57 :
       * 'If status="true" and storeExecuteResponse is "false" then the service 
       * shall raise an exception.'
       */
      if (status != NULL && strcmp (status->value, "true") == 0 &&
          store != NULL && strcmp (store->value, "false") == 0)
        {
          errorException (&pmsaConfig,
                          _
                          ("The status parameter cannot be set to true if storeExecuteResponse is set to false. Please modify your request parameters."),
                          "InvalidParameterValue", "storeExecuteResponse");
          freeService (&s1);
          free (s1);
#ifdef META_DB
          close_sql(pmsaConfig,0);
          end_sql();
#endif
          freeMaps (&pmsaConfig);
          free (pmsaConfig);

          freeMaps (&request_input_real_format);
          free (request_input_real_format);

          freeMaps (&request_output_real_format);
          free (request_output_real_format);

          free (REQUEST);
          free (SERVICE_URL);
          return 1;
        }
      r_inputs = getMap (request_inputs, "storeExecuteResponse");
    }else{
      // Define status depending on the WPS 2.0.0 mode attribute
      status = getMap (request_inputs, "mode");
      map* mode=getMap(s1->content,"mode");
      if(strcasecmp(status->value,"async")==0){
        if(mode!=NULL && strcasecmp(mode->value,"async")==0)
          addToMap(request_inputs,"status","true");
        else{
          if(mode!=NULL){
            // see ref. http://docs.opengeospatial.org/is/14-065/14-065.html#61
            errorException (&pmsaConfig,_("The process does not permit the desired execution mode."),"NoSuchMode", mode->value);
            fflush (stdout);
#ifdef META_DB
            close_sql(pmsaConfig,0);
            end_sql();
#endif
            freeMaps (&pmsaConfig);
            free (pmsaConfig);
            if(zooRegistry!=NULL){
              freeRegistry(&zooRegistry);
              free(zooRegistry);
            }
            freeMaps (&request_input_real_format);
            free (request_input_real_format);
            freeMaps (&request_output_real_format);
            free (request_output_real_format);
            free (REQUEST);
            free (SERVICE_URL);
            return 0;
          }else
            addToMap(request_inputs,"status","true");
        }
      }
      else{
        if(strcasecmp(status->value,"auto")==0){
          if(mode!=NULL){
            if(strcasecmp(mode->value,"async")==0)
              addToMap(request_inputs,"status","false");
            else
              addToMap(request_inputs,"status","true");
          }
          else
            addToMap(request_inputs,"status","false");
        }else
          addToMap(request_inputs,"status","false");
      }
      status = getMap (request_inputs, "status");
    }

    if (status != NULL)
      if (strcasecmp (status->value, "false") == 0)
        status = NULLMAP;
    if (status == NULLMAP)
      {
        if(validateRequest(&pmsaConfig,s1,request_inputs, &request_input_real_format,&request_output_real_format,&hInternet)<0){
          freeService (&s1);
          free (s1);
          freeMaps (&pmsaConfig);
          free (pmsaConfig);
          free (REQUEST);
          free (SERVICE_URL);
          freeMaps (&request_input_real_format);
          free (request_input_real_format);
          freeMaps (&request_output_real_format);
          free (request_output_real_format);
          freeMaps (&tmpmaps);
          free (tmpmaps); 
#ifdef META_DB
          close_sql(pmsaConfig,0);
          end_sql();
#endif
          return -1;
        }
        map* testMap=getMapFromMaps(pmsaConfig,"main","memory");
        if(testMap==NULL || strcasecmp(testMap->value,"load")!=0)
          dumpMapsValuesToFiles(&pmsaConfig,&request_input_real_format);
        loadServiceAndRun (&pmsaConfig, s1, request_inputs, &request_input_real_format,
                           &request_output_real_format, &eres);

#ifdef META_DB
        close_sql(pmsaConfig,0);
#endif      
      }
    else
      {
        int pid;
#ifdef DEBUG
        fprintf (stderr, "\nPID : %d\n", cpid);
#endif

#ifdef USE_AMQP

        publish_amqp_msg(pmsaConfig,&eres,request_inputs,request_input_real_format,request_output_real_format);

#ifdef RELY_ON_DB
        init_sql(pmsaConfig);
        recordServiceStatus(pmsaConfig);
#endif
        eres = SERVICE_ACCEPTED;

        map* usid = getMapFromMaps (pmsaConfig, "lenv", "uusid");
        int saved_stdout = zDup (fileno (stdout));
        map* r_inputs1 = createMap("ServiceName", s1->name);
        r_inputs = getMapFromMaps (pmsaConfig, "main", "tmpPath");
        fbkp =
          (char *)
          malloc ((strlen (r_inputs->value) + strlen (r_inputs1->value) +
                   strlen (usid->value) + 7) * sizeof (char));
        sprintf (fbkp, "%s/%s_%s.xml", r_inputs->value, r_inputs1->value,
                 usid->value);

        f0 = freopen (fbkp, "w+", stdout);
#ifdef USE_CALLBACK
        invokeCallback(&pmsaConfig,NULL,NULL,0,0);
#endif
        if(vid==0){
          //
          // set status to SERVICE_STARTED and flush stdout to ensure full
          // content was outputed (the file used to store the ResponseDocument).
          // Then, rewind stdout to restart writing from the begining of the file.
          // This way, the data will be updated at the end of the process run.
          //
          printProcessResponse (&pmsaConfig, request_inputs, -1, s1, r_inputs1->value,
                                SERVICE_STARTED, request_input_real_format,
                                request_output_real_format);
          fflush (stdout);
          recordResponse(pmsaConfig,fbkp);
        }
        zDup2 (saved_stdout, fileno (stdout));

#else

#ifndef WIN32
        pid = fork ();
#else
        if (cgiSid == NULL)
          {
            createProcess (pmsaConfig, request_inputs, s1, NULL, cpid,
                           request_input_real_format,
                           request_output_real_format);
            pid = cpid;
          }
        else
          {
            pid = 0;
            cpid = atoi (cgiSid);
            updateStatus(pmsaConfig,0,_("Initializing"));
          }
#endif
        if (pid > 0)
          {
            //
            // dady :
            // set status to SERVICE_ACCEPTED
            //
#ifdef DEBUG
            fprintf (stderr, "father pid continue (origin %d) %d ...\n", cpid,
                     zGetpid ());
#endif
            eres = SERVICE_ACCEPTED;
          }
        else if (pid == 0)
          {
            eres = SERVICE_ACCEPTED;
            //
            // son : have to close the stdout, stdin and stderr to let the parent
            // process answer to http client.
            //
            map* usid = getMapFromMaps (pmsaConfig, "lenv", "uusid");
            map* tmpm = getMapFromMaps (pmsaConfig, "lenv", "osid");
            int cpid = atoi (tmpm->value);
            pid=cpid;
            r_inputs = getMapFromMaps (pmsaConfig, "main", "tmpPath");
            setMapInMaps (pmsaConfig, "lenv", "async","true");
            map* r_inputs1 = createMap("ServiceName", s1->name);

            // Create the filename for the result file (.res)
            fbkpres =
              (char *)
              malloc ((strlen (r_inputs->value) +
                       strlen (usid->value) + 7) * sizeof (char));
            sprintf (fbkpres, "%s/%s.res", r_inputs->value, usid->value);
            bmap = createMaps("status");
            bmap->content=createMap("usid",usid->value);
            addToMap(bmap->content,"sid",tmpm->value);
            addIntToMap(bmap->content,"pid",zGetpid());

            createSPidFile(pmsaConfig,r_inputs->value);

            fbkp =
              (char *)
              malloc ((strlen (r_inputs->value) + strlen (r_inputs1->value) +
                       strlen (usid->value) + 8) * sizeof (char));
            sprintf (fbkp, "%s/%s_%s.xml", r_inputs->value, r_inputs1->value,
                     usid->value);
            setMapInMaps (pmsaConfig, "lenv", "file.responseInit", fbkp);

#ifdef DEBUG
            fprintf (stderr, "RUN IN BACKGROUND MODE \n");
            fprintf (stderr, "son pid continue (origin %d) %d ...\n", cpid,
                     zGetpid ());
            fprintf (stderr, "\nFILE TO STORE DATA %s\n", r_inputs->value);
#endif
#ifndef LOG_CONSOLE_ENABLED
            flog =
              (char *)
              malloc ((strlen (r_inputs->value) + strlen (r_inputs1->value) +
                       strlen (usid->value) + 13) * sizeof (char));
            sprintf (flog, "%s/%s_%s_error.log", r_inputs->value,
                     r_inputs1->value, usid->value);
            setMapInMaps (pmsaConfig, "lenv", "file.log", flog);
            freopen (flog, "w+", stderr);
            fflush (stderr);
#endif
            f0 = freopen (fbkp, "w+", stdout);
            rewind (stdout);

#ifndef WIN32
            fclose (stdin);
#endif
#ifdef RELY_ON_DB
            init_sql(pmsaConfig);
            recordServiceStatus(pmsaConfig);
#endif
#ifdef USE_CALLBACK
            invokeCallback(&pmsaConfig,NULL,NULL,0,0);
#endif
            if(vid==0){
              //
              // set status to SERVICE_STARTED and flush stdout to ensure full
              // content was outputed (the file used to store the ResponseDocument).
              // Then, rewind stdout to restart writing from the begining of the file.
              // This way, the data will be updated at the end of the process run.
              //
              printProcessResponse (&pmsaConfig, request_inputs, cpid, s1, r_inputs1->value,
                                    SERVICE_STARTED, request_input_real_format,
                                    request_output_real_format);
              fflush (stdout);
#ifdef RELY_ON_DB
              recordResponse(pmsaConfig,fbkp);
#endif
            }

            fflush (stderr);

            fbkp1 =
              (char *)
              malloc ((strlen (r_inputs->value) + strlen (r_inputs1->value) +
                       strlen (usid->value) + 13) * sizeof (char));
            sprintf (fbkp1, "%s/%s_final_%s.xml", r_inputs->value,
                     r_inputs1->value, usid->value);
            setMapInMaps (pmsaConfig, "lenv", "file.responseFinal", fbkp1);

            f1 = freopen (fbkp1, "w+", stdout);

            map* serviceTypeMap=getMap(s1->content,"serviceType");
            if(serviceTypeMap!=NULL)
              setMapInMaps (pmsaConfig, "lenv", "serviceType", serviceTypeMap->value);

            createLenvFile(pmsaConfig,r_inputs->value,usid->value);
#ifdef USE_CALLBACK
            invokeCallback(&pmsaConfig,request_input_real_format,NULL,1,0);
#endif
            if(validateRequest(&pmsaConfig,s1,request_inputs, &request_input_real_format,&request_output_real_format,&hInternet)<0){
              freeService (&s1);
              free (s1);
              fflush (stdout);
              fflush (stderr);
              fclose (f0);
              fclose (f1);
              if(dumpBackFinalFile(pmsaConfig,fbkp,fbkp1)<0)
                return -1;
#ifndef RELY_ON_DB
              dumpMapsToFile(bmap,fbkpres,1);
              removeShmLock (pmsaConfig, 1);
#else
              recordResponse(pmsaConfig,fbkp1);
#ifdef USE_CALLBACK
              invokeCallback(&pmsaConfig,NULL,NULL,7,0);
#endif
#endif
              map *pmPid=getMapFromMaps(pmsaConfig,"lenv","file.pid");
              if(pmPid!=NULL)
                zUnlink (pmPid->value);
              unhandleStatus (pmsaConfig);
#ifdef RELY_ON_DB
#ifdef META_DB
              cleanupCallbackThreads();
              close_sql(pmsaConfig,1);
#endif
              close_sql(pmsaConfig,0);
#endif
              freeMaps (&pmsaConfig);
              free (pmsaConfig);
              free (REQUEST);
              free (SERVICE_URL);
              freeMaps (&request_input_real_format);
              free (request_input_real_format);
              freeMaps (&request_output_real_format);
              free (request_output_real_format);
              freeMaps (&tmpmaps);
              free (tmpmaps);
              return -1;
            }
            if(getMapFromMaps(pmsaConfig,"lenv","mapError")!=NULL){
              setMapInMaps(pmsaConfig,"lenv","message",_("Issue with geographic data"));
#ifdef USE_CALLBACK
              invokeCallback(&pmsaConfig,NULL,NULL,7,0);
#endif
              eres=-1;//SERVICE_FAILED;
            }else{
              map* testMap=getMapFromMaps(pmsaConfig,"main","memory");
              if(testMap==NULL || strcasecmp(testMap->value,"load")!=0)
                dumpMapsValuesToFiles(&pmsaConfig,&request_input_real_format);
              loadServiceAndRun (&pmsaConfig, s1, request_inputs,
                                 &request_input_real_format,
                                 &request_output_real_format, &eres);
            }
          }
        else
          {
            /**
             * error server don't accept the process need to output a valid
             * error response here !!!
             */
            eres = -1;
            errorException (&pmsaConfig, _("Unable to run the child process properly"),
                            "InternalError", NULL);
          }
#endif
      }

#ifdef DEBUG
    fprintf (stderr, "RUN IN BACKGROUND MODE %s %d \n",__FILE__,__LINE__);
    dumpMaps (request_output_real_format);
    fprintf (stderr, "RUN IN BACKGROUND MODE %s %d \n",__FILE__,__LINE__);
#endif
    fflush(stdout);
    rewind(stdout);

    if (eres != -1){
      outputResponse (s1, request_input_real_format,
                      request_output_real_format, request_inputs,
                      cpid, &pmsaConfig, eres);
    }
    fflush (stdout);
  }
  /**
   * Ensure that if error occurs when freeing memory, no signal will return
   * an ExceptionReport document as the result was already returned to the 
   * client.
   */
  register_signals(donothing);

  if (((int) zGetpid ()) != cpid || cgiSid != NULL)
    {
#ifdef USE_CALLBACK
      if (eres == SERVICE_SUCCEEDED)
        invokeCallback(&pmsaConfig,NULL,request_output_real_format,5,1);
#endif
      fflush(stderr);
      fflush(stdout);

      fclose (stdout);

      fclose (f0);

      fclose (f1);

      if(dumpBackFinalFile(pmsaConfig,fbkp,fbkp1)<0)
        return -1;
      map *pmPid=getMapFromMaps(pmsaConfig,"lenv","file.pid");
      if(pmPid!=NULL)
        zUnlink (pmPid->value);
      switch(eres){
      default:
      case SERVICE_FAILED:
        setMapInMaps(bmap,"status","status",wpsStatus[1]);
        setMapInMaps(pmsaConfig,"lenv","fstate",wpsStatus[1]);
        break;
      case SERVICE_SUCCEEDED:
        setMapInMaps(bmap,"status","status",wpsStatus[0]);
        setMapInMaps(pmsaConfig,"lenv","fstate",wpsStatus[0]);
        break;
      }
#ifndef RELY_ON_DB
      dumpMapsToFile(bmap,fbkpres,1);
      removeShmLock (pmsaConfig, 1);
#else
      recordResponse(pmsaConfig,fbkp1);
#ifdef USE_CALLBACK
      if (eres == SERVICE_SUCCEEDED)
        invokeCallback(&pmsaConfig,NULL,request_output_real_format,6,0);
#endif
#endif
      freeMaps(&bmap);
      free(bmap);
      zUnlink (fbkp1);
      unhandleStatus (pmsaConfig);
#if defined(USE_JSON) || defined(USE_CALLBACK)
      cleanupCallbackThreads();
#endif

      cleanUpSql(pmsaConfig);
      free(fbkpres);
      free (fbkp1);
      if(cgiSid!=NULL)
        free(cgiSid);
      map* tMap=getMapFromMaps(pmsaConfig,"main","executionType");
      if(tMap!=NULL && strncasecmp(tMap->value,"xml",3)==0)
        InternetCloseHandle (&hInternet);
#ifdef DEBUG
      fprintf (stderr, "RUN IN BACKGROUND MODE %s %d \n",__FILE__,__LINE__);
#endif
#ifndef LOG_CONSOLE_ENABLED
      fflush(stderr);
      fclose (stderr);
      zUnlink (flog);
      free (flog);
#endif
    }
  else{
    //InternetCloseHandle (&hInternet);
    map* pmExecutionType=getMapFromMaps(pmsaConfig,"main","executionType");
    if(pmExecutionType!=NULL && strncasecmp(pmExecutionType->value,"xml",3)==0)
      InternetCloseHandle (&hInternet);
    cleanUpSql(pmsaConfig);
  }
  if(zooRegistry!=NULL){
    freeRegistry(&zooRegistry);
    free(zooRegistry);
  }
  if(s1!=NULL){
    freeService (&s1);
    free (s1);
  }
  freeMaps (&pmsaConfig);
  free (pmsaConfig);
  freeMaps (&request_input_real_format);
  free (request_input_real_format);

  freeMaps (&request_output_real_format);
  free (request_output_real_format);

  free (REQUEST);
  free (SERVICE_URL);

#ifdef DEBUG
  fprintf (stderr, "Processed response \n");
  fflush (stdout);
  fflush (stderr);
#endif

  if (((int) zGetpid ()) != cpid || cgiSid != NULL)
    {
      exit (0);
    }

  return 0;
}


#ifdef USE_AMQP
/**
 * Free a maps pointer and set it to NULL (no-op if it is already NULL).
 *
 * @param ppmsMaps the maps pointer to free
 */
static void freeAsyncMaps(maps** ppmsMaps){
  if(ppmsMaps!=NULL && *ppmsMaps!=NULL){
    freeMaps(ppmsMaps);
    free(*ppmsMaps);
    *ppmsMaps=NULL;
  }
}

/**
 * Free the memory allocated by the process running an asynchronous job
 * (see runAsyncRequest). Every pointer is set to NULL once freed, so that
 * the function can be called from any exit point of the process.
 *
 * @param ppmsLconf the copy of the main configuration maps
 * @param ppmsInputs the inputs maps (request_input_real_format)
 * @param ppmsOutputs the outputs maps (request_output_real_format)
 * @param ppmsStatus the status maps (bmap)
 * @param ppmServiceName the map containing the service name (r_inputs1)
 * @param ppcaResFile the path of the .res file (fbkpres)
 * @param ppcaInitFile the path of the initial response file (fbkp)
 * @param ppcaLogFile the path of the error log file (flog)
 * @param ppcaFinalFile the path of the final response file (fbkp1)
 */
static void freeAsyncJob(maps** ppmsLconf,maps** ppmsInputs,
                         maps** ppmsOutputs,maps** ppmsStatus,
                         map** ppmServiceName,char** ppcaResFile,
                         char** ppcaInitFile,char** ppcaLogFile,
                         char** ppcaFinalFile){
  freeAsyncMaps(ppmsInputs);
  freeAsyncMaps(ppmsOutputs);
  freeAsyncMaps(ppmsStatus);
  freeAsyncMaps(ppmsLconf);
  if(ppmServiceName!=NULL && *ppmServiceName!=NULL){
    freeMap(ppmServiceName);
    free(*ppmServiceName);
    *ppmServiceName=NULL;
  }
  char** pppcaFiles[4]={ppcaResFile,ppcaInitFile,ppcaLogFile,ppcaFinalFile};
  for(int iCnt=0;iCnt<4;iCnt++)
    if(pppcaFiles[iCnt]!=NULL && *pppcaFiles[iCnt]!=NULL){
      free(*pppcaFiles[iCnt]);
      *pppcaFiles[iCnt]=NULL;
    }
}

/**
 * Process the request asyncrhonously.
 *
 * @param conf the main configuration maps 
 * @param lenv the lenv map 
 * @param inputs the request parameters map 
 * @return 0 on sucess, other value on failure
 */
int
runAsyncRequest (maps** ppmsConf, map ** ppmLenv, map ** irequest_inputs,json_object *msg_obj)
{
  register_signals(sig_handler);
  maps* conf=*ppmsConf;
  map* request_inputs=*irequest_inputs;
  map* dsNb=getMapFromMaps(conf,"lenv","ds_nb");
  int iSqlCon=init_sql(conf);
  map *uusid=getMap(*ppmLenv,"usid");
  map *schema=getMapFromMaps(conf,"database","schema");
  map* pmAsyncWorkers=getMapFromMaps(conf,"server","async_worker");

  char acIP[64];
  if(getHostAddress(acIP,sizeof(acIP))!=0){
    ZOO_ERROR("Unable to get the address of the current host, use 127.0.0.1");
    snprintf(acIP,sizeof(acIP),"127.0.0.1");
  }
  char *pcIP = acIP;
  ZOO_DEBUG("IP address %s", pcIP);
  if(uusid==NULL || isValidUuid(uusid->value)!=1){
    ZOO_ERROR(_("Invalid Job Identifier"));
    return -1;
  }
  char* pcaSqlQuery2=(char*)malloc(((2*strlen(schema->value))+
                                  strlen(pcIP)+strlen(pmAsyncWorkers->value)+
                                  strlen(SQL_REGISTER_SERVER)+1)*sizeof(char));
  sprintf(pcaSqlQuery2,SQL_REGISTER_SERVER,schema->value,schema->value,pcIP,pmAsyncWorkers->value);
  execSql(conf,iSqlCon-1,pcaSqlQuery2);
  free(pcaSqlQuery2);
  cleanUpResultSet(conf,iSqlCon-1);
  char* pcaSqlQuery0=(char*)malloc(((2*strlen(schema->value))+
                                strlen(pcIP)+strlen(uusid->value)+
                                strlen(SQL_AVAILABLE_SLOT)+129)*sizeof(char));
  sprintf(pcaSqlQuery0,SQL_AVAILABLE_SLOT,schema->value,schema->value,uusid->value,pcIP,getpid());
  ZOO_TRACE("SQL query: %s", pcaSqlQuery0);
  OGRLayer *res=fetchSql(conf,iSqlCon-1,pcaSqlQuery0);
  free(pcaSqlQuery0);
  if(res!=NULL){
    OGRFeature  *poFeature = NULL;
    const char *tmp1;
    poFeature = res->GetNextFeature();
    if( poFeature != NULL ){
      while( poFeature != NULL ){
        int iAvailable=atoi(poFeature->GetFieldAsString( 0 ));
        OGRFeature::DestroyFeature( poFeature );
        poFeature = NULL;
        if(iAvailable==0){
          ZOO_DEBUG(_("No need to run the async request, it has been taken"
                      "into account by another worker!"));
          cleanFetchSql(conf,iSqlCon-1,res);
        }else{
          cleanFetchSql(conf,iSqlCon-1,res);
          close_sql(conf,0);
#ifndef WIN32
          signal(SIGCHLD,SIG_DFL);
#endif
          int forkId=fork();
          if(forkId==0){
            char ntmp[1024];
#ifndef ETC_DIR
            if(zGetCwd(ntmp,1024)==NULL){
              ZOO_ERROR(_("Unable to get the current working directory"));
              return -1;
            }
#else
            sprintf(ntmp,"%s",ETC_DIR);
#endif
            map* r_inputs = getMapOrFill (&request_inputs, "metapath", "");
            setMapInMaps(conf,"lenv","usid",uusid->value);
            setMapInMaps(conf,"lenv","uusid",uusid->value);

            maps* lconf=dupMaps(ppmsConf);
            // Reset metapath
            addToMap(request_inputs,"metapath","");
            setMapInMaps(lconf,"lenv","metapath","");
            setMapInMaps(lconf,"lenv","no-headers","true");
            maps* pmsTmp=getMaps(lconf,"lenv");

            // Define auth_env section in case we find fpm_user in the lenv
            // map coming from the message received
            map* pmUserEnv=getMap(*ppmLenv,"fpm_user");
            if(pmUserEnv!=NULL){
              setMapInMaps(lconf,"env","SERVICES_NAMESPACE",pmUserEnv->value);
              setMapInMaps(lconf,"zooServicesNamespace","namespace",pmUserEnv->value);
              maps* pmsaUserEnv=createMaps("auth_env");
              pmsaUserEnv->content=createMap("user",pmUserEnv->value);
              pmUserEnv=getMap(*ppmLenv,"fpm_cwd");
              if(pmUserEnv!=NULL){
                addToMap(pmsaUserEnv->content,"cwd",pmUserEnv->value);
                char *pcaTmpPath=(char*) malloc((strlen(pmUserEnv->value)+6)*sizeof(char));
                sprintf(pcaTmpPath,"%s/temp",pmUserEnv->value);
                setMapInMaps(lconf,"main","tmpPath",pcaTmpPath);
                free(pcaTmpPath);
              }
              addMapsToMaps(&lconf,pmsaUserEnv);
              freeMaps(&pmsaUserEnv);
              free(pmsaUserEnv);
            }
            // Determine the executionType for this run
            if(getMap(request_inputs,"jrequest")!=NULL){
              setMapInMaps(lconf,"main","executionType","json");
              initAllEnvironment(lconf,request_inputs,ntmp,"jrequest");
              register_signals(json_sig_handler);
            }
            else{
              setMapInMaps(lconf,"main","executionType","xml");
              initAllEnvironment(lconf,request_inputs,ntmp,"xrequest");
            }
            // Update every lenv map and add them to the main conf maps lenv section
            map* pmTmp0=*ppmLenv;
            while(pmTmp0!=NULL){
              setMapInMaps(lconf,"lenv",pmTmp0->name,pmTmp0->value);
              pmTmp0=pmTmp0->next;
            }
            map* pmSubscribers;
            json_object *req_subscribers;
            if(json_object_object_get_ex(msg_obj,"main_subscriber",&req_subscribers)!=FALSE){
              pmSubscribers=jsonToMap(req_subscribers);
              if(pmSubscribers!=NULL){
                maps* pmsaTmp=createMaps("subscriber");
                pmsaTmp->content=pmSubscribers;
                addMapsToMaps(&lconf,pmsaTmp);
                freeMaps(&pmsaTmp);
                free(pmsaTmp);
              }
            }
            map* pmMain;
            json_object *req_main;
            if(json_object_object_get_ex(msg_obj,"main_main",&req_main)!=FALSE){
              pmMain=jsonToMap(req_main);
              if(pmMain!=NULL){
                map* pmTmp=getMap(pmMain,"tmpUrl");
                if(pmTmp!=NULL){
                  setMapInMaps(lconf,"main","tmpUrl",pmTmp->value);
                }
                freeMap(&pmMain);
                free(pmMain);
              }
            }
            map* pmListSections=getMapFromMaps(lconf,"servicesNamespace","sections_list");
            if(pmListSections!=NULL) {
              char* pcaListSections=zStrdup(pmListSections->value);
              char *pcPtr;
              char *pcCurrent = strtok_r (pcaListSections, ",", &pcPtr);
              while(pcCurrent!=NULL){
                json_object* pjoValues;
                char* pcaKey=(char*)malloc(strlen(pcCurrent)+6);
                sprintf(pcaKey,"main_%s",pcCurrent);
                if(json_object_object_get_ex(msg_obj,pcaKey,&pjoValues)!=FALSE){
                  map* pmaTmp=jsonToMap(pjoValues);
                  if(pmaTmp!=NULL){
                    maps* pmsaTmp=createMaps(pcCurrent);
                    pmsaTmp->content=pmaTmp;
                    addMapsToMaps(&lconf,pmsaTmp);
                    freeMaps(&pmsaTmp);
                    free(pmsaTmp);
                  }
                }
                free(pcaKey);
                pcCurrent = strtok_r (NULL, ",", &pcPtr);
              }
              free(pcaListSections);
            }

            pmsTmp=getMaps(lconf,"lenv");
#ifdef USE_CALLBACK
            invokeCallback(&lconf,NULL,NULL,0,0);
#endif
            invokeBasicCallback(lconf,SERVICE_STARTED);

            char conf_dir[1027];
            int t;
            char tmps1[1024];
            r_inputs = NULL;
            // Verify if metapath is defined in the request
            r_inputs = getMap (request_inputs, "metapath");
            // Verify if servicePath is defined in the main section
            map* cwdMap0=getMapFromMaps(lconf,"main","servicePath");
            if (r_inputs != NULL)
              if(cwdMap0!=NULL)
                snprintf (conf_dir, 1027, "%s/%s", cwdMap0->value, r_inputs->value);
              else
                snprintf (conf_dir, 1027, "%s/%s", ntmp, r_inputs->value);
            else
              if(cwdMap0!=NULL)
                snprintf (conf_dir, 1027, "%s", cwdMap0->value);
              else
                snprintf (conf_dir, 1027, "%s", ntmp);
            map* reg = getMapFromMaps (lconf, "main", "registry");
            // Populate the Registry
            registry* zooRegistry=NULL;
            if(reg!=NULL){
#ifndef WIN32
              int saved_stdout = zDup (fileno (stdout));
              zDup2 (fileno (stderr), fileno (stdout));
#endif
              if(createRegistry (lconf,&zooRegistry,reg->value)<0){
                map *message=getMapFromMaps(lconf,"lenv","message");
                map *type=getMapFromMaps(lconf,"lenv","type");
#ifndef WIN32
                zDup2 (saved_stdout, fileno (stdout));
#endif
                int iErrorResult=errorException (&lconf, message->value,
                                                 type->value, NULL);
                if(zooRegistry!=NULL){
                  freeRegistry(&zooRegistry);
                  free(zooRegistry);
                }
                freeAsyncMaps(&lconf);
                return iErrorResult;
              }
#ifndef WIN32
              zDup2 (saved_stdout, fileno (stdout));
              zClose(saved_stdout);
#endif
            }
            r_inputs = getMap (request_inputs, "Identifier");
            // TODO: Remove the following as we are already defining the
            // Identifier from the client ZOO-Kernel sending the message
            if(r_inputs==NULL){
              // JSON
              map* pmTmp=request_inputs;
              while(pmTmp!=NULL){
                if(strstr(pmTmp->name,"processes")!=NULL){
                  char* pczTmp=strstr(pmTmp->name,"processes")+2;
                  pczTmp[strlen(pczTmp)-11]=0;
                  addToMap(request_inputs,"Identifier",pczTmp);
                  r_inputs = getMap (request_inputs, "Identifier");
                  break;
                }
                pmTmp=pmTmp->next;
              }
            }
            service *s1=NULL;
            // Reset metapath
            addToMap(request_inputs,"metapath","");
            setMapInMaps(lconf,"lenv","metapath","");
            ZOO_DEBUG("Fetch service metadata");
            int iFetchResult=fetchService(zooRegistry,&lconf,&s1,request_inputs,conf_dir,r_inputs->value,printExceptionReportResponse);
            if(zooRegistry!=NULL){
              freeRegistry(&zooRegistry);
              free(zooRegistry);
              zooRegistry=NULL;
            }
            if(iFetchResult!=0){
              // Cleanup memory
              invokeBasicCallback(lconf,SERVICE_FAILED);
              freeMaps(&lconf);
              free(lconf);
              return -1;
            }
            setMapInMaps(conf,"lenv","ds_nb","0");

            /**
             * Create the input and output maps data structure
             */
            int i = 0;
            HINTERNET hInternet;
            HINTERNET res;
            hInternet = InternetOpen (
#ifndef WIN32
                                      (LPCTSTR)
#endif
                                      "ZooWPSClient\0",
                                      INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
#ifndef WIN32
            if (!CHECK_INET_HANDLE (hInternet))
              ZOO_WARNING("hInternet handle failed to initialize");
#endif
            json_object *reqi_format_jobj;
            maps *request_input_real_format = NULL;
            json_object *reqo_format_jobj;
            maps *request_output_real_format = NULL;
            maps *tmpmaps = request_input_real_format;
            int eres;
            map* pmExecutionType=getMapFromMaps(lconf,"main","executionType");

            if(json_object_object_get_ex(msg_obj,"request_input_real_format",&reqi_format_jobj)!=FALSE)
              request_input_real_format=jsonToMaps(reqi_format_jobj);

            if(json_object_object_get_ex(msg_obj,"request_output_real_format",&reqo_format_jobj)!=FALSE)
              request_output_real_format=jsonToMaps(reqo_format_jobj);

            map* version=getMap(request_inputs,"version");
            if(version==NULL)
              version=getMapFromMaps(lconf,"main","version");
            if(version!=NULL)
              setMapInMaps(lconf,"main","rversion",version->value);

            int vid=0;
            if(version!=NULL)
              vid=getVersionId(version->value);
            if(vid<0)
              vid=0;

            char *fbkp=NULL, *fbkpres=NULL, *fbkp1=NULL, *flog=NULL;
            FILE *f0, *f1;
            int pid;

            dsNb=getMapFromMaps(conf,"lenv", "ds_nb");
            setMapInMaps(lconf, "lenv", "ds_nb",dsNb->value);
            map* usid = getMapFromMaps (lconf, "lenv", "uusid");
            map* tmpm = getMap(*ppmLenv, "osid");
            setMapInMaps(lconf, "lenv", "osid",tmpm->value);
            tmpm = getMapFromMaps (lconf, "lenv", "osid");

            int cpid = atoi (tmpm->value);
            pid=cpid;
            r_inputs = getMapFromMaps (lconf, "main", "tmpPath");
            setMapInMaps (lconf, "lenv", "async","true");
            map* r_inputs1 = createMap("ServiceName", s1->name);

            // Create the filename for the result file (.res)
            fbkpres =
              (char *)
              malloc ((strlen (r_inputs->value) +
                       strlen (usid->value) + 7) * sizeof (char));
            sprintf (fbkpres, "%s/%s.res", r_inputs->value, usid->value);
            maps* bmap = createMaps("status");
            bmap->content=createMap("usid",usid->value);
            addToMap(bmap->content,"sid",tmpm->value);
            addIntToMap(bmap->content,"pid",zGetpid());

            createSPidFile(lconf,r_inputs->value);

            int iNbChars=7;
            if(pmExecutionType!=NULL && strncasecmp(pmExecutionType->value,"xml",3)==0)
              iNbChars=8;
            fbkp =
              (char *)
              malloc ((strlen (r_inputs->value) + strlen (r_inputs1->value) +
                       strlen (usid->value) + strlen (pmExecutionType->value) + 4) * sizeof (char));
            sprintf (fbkp, "%s/%s_%s.%s", r_inputs->value, r_inputs1->value,
                     usid->value, pmExecutionType->value);
            if(getMapFromMaps(lconf,"lenv","file.responseInit"))
              setMapInMaps (lconf, "lenv", "file.responseInit", fbkp);

#ifdef DEBUG
            fprintf (stderr, "RUN IN BACKGROUND MODE \n");
            fprintf (stderr, "son pid continue (origin %d) %d ...\n", cpid,
                     zGetpid ());
            fprintf (stderr, "\nFILE TO STORE DATA %s\n", r_inputs->value);
#endif

#ifndef LOG_CONSOLE_ENABLED
            flog =
              (char *)
              malloc ((strlen (r_inputs->value) + strlen (r_inputs1->value) +
                       strlen (usid->value) + 13) * sizeof (char));
            sprintf (flog, "%s/%s_%s_error.log", r_inputs->value,
                     r_inputs1->value, usid->value);
            setMapInMaps (lconf, "lenv", "file.log", flog);
            freopen (flog, "w+", stderr);
            fflush (stderr);
#endif

            f0 = freopen (fbkp, "w+", stdout);
            fflush(stdout);
            rewind (stdout);

#ifndef WIN32
            fclose (stdin);
#endif
#ifdef USE_CALLBACK
            invokeCallback(&lconf,NULL,NULL,0,0);
#endif
            if(vid==0 && (pmExecutionType!=NULL && strncasecmp(pmExecutionType->value,"xml",3)==0)){
              //
              // set status to SERVICE_STARTED and flush stdout to ensure full
              // content was outputed (the file used to store the ResponseDocument).
              // Then, rewind stdout to restart writing from the begining of the file.
              // This way, the data will be updated at the end of the process run.
              //
              printProcessResponse (&lconf, request_inputs, cpid, s1, r_inputs1->value,
                                    SERVICE_STARTED, request_input_real_format,
                                    request_output_real_format);
              fflush (stdout);
#ifdef RELY_ON_DB
              recordResponse(lconf,fbkp);
#endif
            }

            fflush (stderr);

            // Set Headers from lenv coming form the message
            // TODO: append current headers by fetching the renv from the
            // message?
            map* pmCursor=*ppmLenv;
            while(pmCursor!=NULL){
              if(strncasecmp(pmCursor->name,"rb_headers_",11)==0){
                setMapInMaps(lconf,"lenv",pmCursor->name,pmCursor->value);
              }
              pmCursor=pmCursor->next;
            }
            // Add the request section in the main conf maps
            pmCursor=*irequest_inputs;
            while(pmCursor!=NULL){
              setMapInMaps(lconf,"request",pmCursor->name,pmCursor->value);
              pmCursor=pmCursor->next;
            }

            map* pmExtraSupportedCodes=getMapFromMaps(lconf,"main","extra_supported_codes");
            if(pmExtraSupportedCodes!=NULL){
              char* pcaTmp=(char*)malloc((strlen(pmExtraSupportedCodes->value)+5)*sizeof(char));
              sprintf(pcaTmp,"%s,201",pmExtraSupportedCodes->value);
              setMapInMaps(lconf,"main","extra_supported_codes",pcaTmp);
              free(pcaTmp);
            }
            else
              setMapInMaps(lconf,"main","extra_supported_codes","201");
            int iHttpRequests = parseInputHttpRequests(lconf,request_input_real_format,&hInternet);

            fbkp1 =
              (char *)
              malloc ((strlen (r_inputs->value) + strlen (r_inputs1->value) +
                       strlen (usid->value) + strlen(pmExecutionType->value) + 10) * sizeof (char));
            sprintf (fbkp1, "%s/%s_final_%s.%s", r_inputs->value,
                     r_inputs1->value, usid->value, pmExecutionType->value);
            setMapInMaps (lconf, "lenv", "file.responseFinal", fbkp1);

            f1 = freopen (fbkp1, "w+", stdout);

            map* serviceTypeMap=getMap(s1->content,"serviceType");
            if(serviceTypeMap!=NULL)
              setMapInMaps (lconf, "lenv", "serviceType", serviceTypeMap->value);
            createLenvFile(lconf,r_inputs->value,usid->value);

#ifdef USE_CALLBACK
            invokeCallback(&lconf,request_input_real_format,NULL,1,0);
#endif
            if(iHttpRequests<0)
              errorException(&lconf,_("Unable to add a request in the queue."),"InternalError",NULL);
            if(iHttpRequests<0 ||
               validateRequest(&lconf,s1,request_inputs, &request_input_real_format,&request_output_real_format,&hInternet)<0){
              freeService (&s1);
              free (s1);
              fflush (stdout);
              fflush (stderr);
              fclose (f0);
              fclose (f1);
              if(dumpBackFinalFile(lconf,fbkp,fbkp1)<0){
                freeAsyncJob(&lconf,&request_input_real_format,
                             &request_output_real_format,&bmap,&r_inputs1,
                             &fbkpres,&fbkp,&flog,&fbkp1);
                return -1;
              }
#ifndef RELY_ON_DB
              dumpMapsToFile(bmap,fbkpres,1);
              removeShmLock (lconf, 1);
#else
              recordResponse(lconf,fbkp1);
#ifdef USE_CALLBACK
              invokeCallback(&lconf,NULL,NULL,7,0);
#endif
#endif
              invokeBasicCallback(lconf,SERVICE_FAILED);
              map *pmPid=getMapFromMaps(lconf,"lenv","file.pid");
               if(pmPid!=NULL)
                zUnlink (pmPid->value);
              unhandleStatus (conf);
#ifdef RELY_ON_DB
#ifdef META_DB
              cleanupCallbackThreads();
              close_sql(lconf,1);
#endif
              close_sql(lconf,0);
#endif
              freeAsyncJob(&lconf,&request_input_real_format,
                           &request_output_real_format,&bmap,&r_inputs1,
                           &fbkpres,&fbkp,&flog,&fbkp1);
              freeMaps (&tmpmaps);
              free (tmpmaps);
              return -1;
            }
            if(getMapFromMaps(lconf,"lenv","mapError")!=NULL){
              setMapInMaps(lconf,"lenv","message",_("Issue with geographic data"));
#ifdef USE_CALLBACK
              invokeCallback(&lconf,NULL,NULL,7,0);
#endif
              eres=-1;//SERVICE_FAILED;
            }else{
              map* testMap=getMapFromMaps(lconf,"main","memory");
              if(testMap==NULL || strcasecmp(testMap->value,"load")!=0){
                dumpMapsValuesToFiles(&lconf,&request_input_real_format);
              }
              // TODO: set size to 0 for every outputs
              //setMapInMaps(request_output_real_format,"Result","size","0");
              loadServiceAndRun (&lconf, s1, request_inputs,
                                 &request_input_real_format,
                                 &request_output_real_format, &eres);
            }
            pmExecutionType=getMapFromMaps(lconf,"main","executionType");
            if (eres != -1){
              if(pmExecutionType!=NULL && strncasecmp(pmExecutionType->value,"xml",3)==0)
                outputResponse (s1, request_input_real_format,
                                request_output_real_format, request_inputs,
                                cpid, &lconf, eres);
              else{
                setMapInMaps(lconf,"lenv","force","true");
                createStatusFile(lconf,eres);
                setMapInMaps(lconf,"lenv","force","false");
                setMapInMaps(lconf,"lenv","no-headers","true");
                fflush(stdout);
                rewind(stdout);
                json_object* res=printJResult(&lconf,s1,request_output_real_format,eres);
                const char* jsonStr0=json_object_to_json_string_ext(res,JSON_C_TO_STRING_NOSLASHESCAPE);
                if(getMapFromMaps(lconf,"lenv","jsonStr")==NULL)
                  setMapInMaps(lconf,"lenv","jsonStr",jsonStr0);
                invokeBasicCallback(lconf,eres);
                map* pmHasPrinted=getMapFromMaps(lconf,"lenv","hasPrinted");
                if(res!=NULL && (pmHasPrinted==NULL || strncasecmp(pmHasPrinted->value,"false",5)==0)){
                  if(getMapFromMaps(lconf,"lenv","no-headers")==NULL){
                    printHeaders(&lconf);
                    printf("Status: 200 OK \r\n\r\n");
                  }
                  const char* jsonStr=json_object_to_json_string_ext(res,JSON_C_TO_STRING_NOSLASHESCAPE);
                  printf("%s",jsonStr);
                  printf("\n");
                  fflush(stdout);
                }
                if(res!=NULL)
                  json_object_put(res);
              }
            }else{
              invokeBasicCallback(lconf,SERVICE_FAILED);
            }
            fflush (stdout);

            fflush(stderr);

            fclose (stdout);

            fclose (f0);
            fclose (f1);

            if(dumpBackFinalFile(lconf,fbkp,fbkp1)<0){
              freeAsyncJob(&lconf,&request_input_real_format,
                           &request_output_real_format,&bmap,&r_inputs1,
                           &fbkpres,&fbkp,&flog,&fbkp1);
              return -1;
            }
            map *pmPid=getMapFromMaps(lconf,"lenv","file.pid");
            if(pmPid!=NULL)
              zUnlink (pmPid->value);
            switch(eres){
            default:
            case SERVICE_FAILED:
              setMapInMaps(bmap,"status","status",wpsStatus[1]);
              setMapInMaps(lconf,"lenv","fstate",wpsStatus[1]);
              break;
            case SERVICE_SUCCEEDED:
              setMapInMaps(bmap,"status","status",wpsStatus[0]);
              setMapInMaps(lconf,"lenv","fstate",wpsStatus[0]);
              break;
            }
#ifndef RELY_ON_DB
            dumpMapsToFile(bmap,fbkpres,1);
            removeShmLock (lconf, 1);
#else
            map* pmIdentifier = getMap (request_inputs, "Identifier");
            // Record the response only if the service is not DRU
#ifdef DRU_ENABLED
            if(!serviceIsDRU(conf,pmIdentifier->value))
#endif
              recordResponse(lconf,fbkp1);
#ifdef USE_CALLBACK
            if (eres == SERVICE_SUCCEEDED)
              invokeCallback(&lconf,NULL,request_output_real_format,6,0);
#endif
#endif
            // Detect if there is a service_logs section
            maps* pmsLogs=getMaps(lconf,"service_logs");
            if(pmsLogs!=NULL){
              map* pmTmpPath=getMapFromMaps(lconf,"main","tmpPath");
              map* pmUsid=getMapFromMaps(conf,"lenv","usid");
              char *pcaPath =
                (char *) malloc ((strlen (pmTmpPath->value) + strlen (pmUsid->value) + 12) * sizeof (char));
              sprintf (pcaPath, "%s/%s_logs.cfg", pmTmpPath->value, pmUsid->value);
              dumpMapsToFile(pmsLogs,pcaPath,1);
              free(pcaPath);
            }
            freeAsyncMaps(&bmap);
            zUnlink (fbkp1);
            unhandleStatus (lconf);
            //zSleep(100000);
            iSqlCon=init_sql(conf);
            char* sqlQuery2=(char*)malloc(((strlen(schema->value))+
                                           strlen(uusid->value)+38+1)*sizeof(char));
            sprintf(sqlQuery2,"DELETE FROM %s.workers WHERE uuid=$q$%s$q$",schema->value,uusid->value);
            OGRLayer *res2=fetchSql(lconf,iSqlCon-1,sqlQuery2);
            cleanFetchSql(lconf,iSqlCon-1,res2);
            free(sqlQuery2);
            ZOO_DEBUG("This worker can now exit!");
            freeAsyncJob(&lconf,&request_input_real_format,
                         &request_output_real_format,&bmap,&r_inputs1,
                         &fbkpres,&fbkp,&flog,&fbkp1);
          }else{
            if(forkId<0){
              ZOO_DEBUG(_("Unable to create a new process, please try later!"));
            }else{
              int iChildStatus=0;
              while(waitpid(forkId,&iChildStatus,0)<0 && errno==EINTR);
              releaseJobWorker(conf,uusid->value,
                WIFSIGNALED(iChildStatus) ||
                (WIFEXITED(iChildStatus) && WEXITSTATUS(iChildStatus)!=0));
            }
              //wait(0);
          }
        }
        poFeature = NULL;
      }
    }
  }else{
    ZOO_WARNING(_("Concurrent access on the workers table imply that there is no need to take this request into account!"));
  }
  fflush(stderr);
#ifdef META_DB
  close_sql(conf,1);
#endif
  close_sql(conf,0);
  setMapInMaps(conf,"lenv","ds_nb","-1");
  end_sql();
  return 0;
}
#endif
