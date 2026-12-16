/*
 * Author : Gérald FENOY
 *
 * Copyright (c) 2015 GeoLabs SARL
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

#include "request_parser.h"
#include "service_internal.h"
#include "server_internal.h"
#include "service_callback.h"
#include "response_print.h"
#include "caching.h"
#include "cgic.h"
#include <errno.h>
#include <dirent.h>
#include <string.h>

/**
 * Compare a concrete path with a path template, segment by segment.
 * A template segment written as {name} matches any non-empty segment,
 * any other segment must be identical.
 *
 * @param pccTemplate the path template (ie. "processes/{processID}/execution")
 * @param pccPath the actual path (ie. "processes/toto/execution")
 * @return 1 if the path matches the template, 0 otherwise
 */
static int matchPathTemplate(const char* pccTemplate,const char* pccPath){
  while(1){
    size_t iTemplateLen=strcspn(pccTemplate,"/");
    size_t iPathLen=strcspn(pccPath,"/");
    if(iTemplateLen>2 && pccTemplate[0]=='{' && pccTemplate[iTemplateLen-1]=='}'){
      if(iPathLen==0)
        return 0;
    }
    else if(iTemplateLen!=iPathLen || strncmp(pccTemplate,pccPath,iTemplateLen)!=0)
      return 0;
    if(pccTemplate[iTemplateLen]==0 || pccPath[iPathLen]==0)
      return (pccTemplate[iTemplateLen]==0 && pccPath[iPathLen]==0);
    pccTemplate+=iTemplateLen+1;
    pccPath+=iPathLen+1;
  }
}

/**
 * Get the OpenAPI path template matching the given path.
 *
 * @param pmsConf the configuration maps containing the OpenAPI paths
 * @param pccPath the actual path to match
 * @return the matching path template, or NULL if no match is found
 */
const char* getOpenApiPathTemplate(maps* pmsConf,const char* pccPath){
  map* pmPaths=getMapFromMaps(pmsConf,"openapi","paths");
  if(pmPaths==NULL || pccPath==NULL)
    return NULL;
  if(pccPath[0]=='/')
    pccPath++;
  if(pccPath[0]==0)
    pccPath="root";
  const char* pccTemplate=NULL;
  int iExact=0;
  char* pcaPaths=zStrdup(pmPaths->value);
  char* pcSavePtr;
  char* pcToken=strtok_r(pcaPaths,",",&pcSavePtr);
  while(pcToken!=NULL && pccTemplate==NULL){
    if(pcToken[0]=='/')
      pcToken++;
    if(strchr(pcToken,'{')!=NULL){
      if(matchPathTemplate(pcToken,pccPath)){
        maps* pmsSection=getMaps(pmsConf,pcToken);
        if(pmsSection!=NULL)
          pccTemplate=pmsSection->name;
      }
    }
    else if(strcmp(pcToken,pccPath)==0)
      iExact=1;
    pcToken=strtok_r(NULL,",",&pcSavePtr);
  }
  free(pcaPaths);
  if(pccTemplate==NULL && iExact==1){
    maps* pmsSection=getMaps(pmsConf,pccPath);
    if(pmsSection!=NULL)
      pccTemplate=pmsSection->name;
  }
  return pccTemplate;
}

/**
 * Apply XPath Expression on XML document.
 *
 * @param doc the XML Document
 * @param pccSearch the XPath expression
 * @return xmlXPathObjectPtr containing the resulting nodes set
 */
xmlXPathObjectPtr
extractFromDoc (xmlDocPtr doc, const char* pccSearch)
{
  xmlXPathContextPtr xpathCtx;
  xmlXPathObjectPtr xpathObj;
  xpathCtx = xmlXPathNewContext (doc);
  xpathObj = xmlXPathEvalExpression (BAD_CAST pccSearch, xpathCtx);
  xmlXPathFreeContext (xpathCtx);
  return xpathObj;
}

/**
 * Create (or append to) an array valued maps value = "["",""]"
 *
 * @param ppmsConf the conf maps containing the main.cfg settings
 * @param pmsOutput the map to update
 * @param pmsInput the map to append
 * @param peElem the elements containing default definitions
 * @return 0 on success, -1 on failure
 */
int appendMapsToMaps (maps** ppmsConf, maps* pmsOutput, maps* pmsInput, elements* peElem){
  maps *pmsTmp = getMaps (pmsOutput, pmsInput->name);
  map *pmTmp = getMapType (pmsTmp->content);
  elements *peCurrentElem = getElements (peElem, pmsInput->name);
  elements *peCursor = peElem;
  while(peCursor!=NULL && peCurrentElem==NULL){
    if(peCursor->child!=NULL)
      peCurrentElem = getElements (peCursor->child, pmsInput->name);
    peCursor=peCursor->next;
  }
  int hasEl = 1;
  if (peCurrentElem == NULL)
    hasEl = -1;

  if (pmTmp == NULL){
    if (hasEl > 0)
      pmTmp = getMapType (peCurrentElem->defaults->content);
    }
  
  map *pmTest = NULL;
  if (hasEl > 0){
    pmTest = getMap (peCurrentElem->content, "maxOccurs");
  }
  else {
    pmTest = createMap ("maxOccurs", "unbounded");
  }
    
  if (pmTest != NULL){
    if (strncasecmp (pmTest->value, "unbounded", 9) != 0
        && atoi (pmTest->value) > 1){
      addMapsArrayToMaps (&pmsOutput, pmsInput, pmTmp->name);
      map* pmLength=getMapFromMaps(pmsOutput,pmsInput->name,"length");
      if (pmLength!=NULL && atoi(pmLength->value)>atoi(pmTest->value)){
        char emsg[1024];
        snprintf (emsg,1024,
              _("The maximum allowed occurrences for <%s> (%i) was exceeded."),
              pmsInput->name, atoi (pmTest->value));
        errorException (ppmsConf, emsg, "InternalError", NULL);
        return -1;
      }
    }
    else{
      if (strncasecmp (pmTest->value, "unbounded", 9) == 0){
        if (hasEl < 0){
          freeMap (&pmTest);
          free (pmTest);
        }
        if (addMapsArrayToMaps (&pmsOutput, pmsInput, pmTmp->name) < 0){
          char emsg[1024];
          map *tmpMap = getMap (pmsInput->content, "length");
          snprintf (emsg, 1024,
               _("ZOO-Kernel was unable to load your data for %s position %s."),
               pmsInput->name, tmpMap->value);
          errorException (ppmsConf, emsg, "InternalError", NULL);
          return -1;
        }
      }
      else {
        char emsg[1024];
        snprintf (emsg,1024,
              _("The maximum allowed occurrences for <%s> is one."),
              pmsInput->name);
        errorException (ppmsConf, emsg, "InternalError", NULL);
        return -1;
      }
    }
  }
  return 0;
}

/**
 * Make sure that each value encoded in base64 in a maps is decoded.
 *
 * @param ppmsInput the maps containing the values
 * @see readBase64
 */
void ensureDecodedBase64(maps **ppmsInput){
  maps* pmsCursor=*ppmsInput;
  while(pmsCursor!=NULL){
    map *pmTmp=getMap(pmsCursor->content,"encoding");
    if(pmTmp!=NULL && strncasecmp(pmTmp->value,"base64",6)==0){
      pmTmp=getMap(pmsCursor->content,"value");
      readBase64(&pmTmp);
      addToMap(pmsCursor->content,"base64_value",pmTmp->value);
      int iSize=0;
      char *pcaTmp=zStrdup(pmTmp->value);
      free(pmTmp->value);
      pmTmp->value=base64d(pcaTmp,strlen(pcaTmp),&iSize);
      free(pcaTmp);
      char acSizes[1024];
      sprintf(acSizes,"%d",iSize);
      addToMap(pmsCursor->content,"size",acSizes);
    }
    map* length=getMap(pmsCursor->content,"length");
    if(length!=NULL){
      int len=atoi(length->value);
      for(int iCnt=1;iCnt<len;iCnt++){
        pmTmp=getMapArray(pmsCursor->content,"encoding",iCnt);
        if(pmTmp!=NULL && strncasecmp(pmTmp->value,"base64",6)==0){
          char acKey[26];
          sprintf(acKey,"base64_value_%d",iCnt);
          pmTmp=getMapArray(pmsCursor->content,"value",iCnt);
          readBase64(&pmTmp);
          addToMap(pmsCursor->content,acKey,pmTmp->value);
          int iSize=0;
          char *pcaTmp=zStrdup(pmTmp->value);
          free(pmTmp->value);
          pmTmp->value=base64d(pcaTmp,strlen(pcaTmp),&iSize);
          free(pcaTmp);
          char acSizes[1024];
          sprintf(acSizes,"%d",iSize);
          sprintf(acKey,"size_%d",iCnt);
          addToMap(pmsCursor->content,acKey,acSizes);
        }
      }
    }
    if(pmsCursor->child!=NULL)
      ensureDecodedBase64(&pmsCursor->child);
    pmsCursor=pmsCursor->next;
  }
}

/**
 * Count the tokens that strtok() will return when splitting a string on a
 * single separator character. The result is an upper bound (empty tokens
 * are skipped by strtok()), suitable to size the array storing the tokens.
 *
 * @param pccValue the string to split (not modified)
 * @param cSeparator the separator character
 * @return the maximum number of tokens
 */
static int countKvpTokens(const char* pccValue,char cSeparator){
  int iCount = 1;
  for (const char* pccCursor = pccValue; *pccCursor != 0; pccCursor++)
    if (*pccCursor == cSeparator)
      iCount++;
  return iCount;
}

/**
 * Free the remaining tokens of an array filled by kvpParseInputs or
 * kvpParseOutputs, then the array itself.
 *
 * @param papcTokens the array of allocated tokens
 * @param iFrom the index of the first token not yet freed
 * @param iTo the number of tokens stored in the array
 */
static void freeKvpTokens(char** papcTokens,int iFrom,int iTo){
  for (int iCnt = iFrom; iCnt < iTo; iCnt++)
    free (papcTokens[iCnt]);
  free (papcTokens);
}

/**
 * Parse inputs provided as KVP and store them in a maps.
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param s the service
 * @param request_inputs the map storing KVP raw value 
 * @param request_output the maps to store the KVP pairs 
 * @param hInternet the HINTERNET queue to add potential requests
 * @return 0 on success, -1 on failure
 */
int kvpParseInputs(maps** pmsConf,service* s,map *request_inputs,maps** request_output,HINTERNET* hInternet){
  // Parsing inputs provided as KVP
  map* memory=getMapFromMaps(*pmsConf,"main","memory");
  maps *tmpmaps = *request_output;
  map* r_inputs = getMap (request_inputs, "DataInputs");
  char* cursor_input;
  if (r_inputs != NULL){
    //snprintf (cursor_input, 40960, "%s", r_inputs->value);
    if(strstr(r_inputs->value,"=")==NULL)
      cursor_input = url_decode (r_inputs->value);
    else
      cursor_input = zStrdup (r_inputs->value);
    int j = 0;

    // Put each DataInputs into the inputs_as_text array
    int iInputsMax = countKvpTokens (cursor_input, ';');
    char *pToken;
    pToken = strtok (cursor_input, ";");
    char **inputs_as_text = (char **) malloc (iInputsMax * sizeof (char *));
    if (inputs_as_text == NULL){
      free(cursor_input);
      return errorException (pmsConf, _("Unable to allocate memory"),
            "InternalError", NULL);
    }
    int i = 0;
    while (pToken != NULL && i < iInputsMax){
      inputs_as_text[i] =
        (char *) malloc ((strlen (pToken) + 1) * sizeof (char));
      if (inputs_as_text[i] == NULL)
        {
          free(cursor_input);
          return errorException (pmsConf, _("Unable to allocate memory"),
              "InternalError", NULL);
        }
      snprintf (inputs_as_text[i], strlen (pToken) + 1, "%s", pToken);
      pToken = strtok (NULL, ";");
      i++;
    }

    for (j = 0; j < i; j++){
      char *tmp = zStrdup (inputs_as_text[j]);
      free (inputs_as_text[j]);
      char *tmpc;
      tmpc = strtok (tmp, "@");
      while (tmpc != NULL){
        ssize_t sLength = strlen (tmpc);
        char *tmpv = strstr (tmpc, "=");
        char tmpn[256];
        size_t iNameLength = (tmpv != NULL) ?
        (size_t) sLength - strlen (tmpv) : (size_t) sLength;
        if (iNameLength >= sizeof (tmpn)){
          freeKvpTokens (inputs_as_text, j + 1, i);
          free(cursor_input);
          free(tmp);
          return errorException (pmsConf,
              _("The input identifier provided in DataInputs is too long."),
              "InvalidParameterValue", "DataInputs");
        }
        memcpy (tmpn, tmpc, iNameLength);
        tmpn[iNameLength] = 0;
        if (tmpmaps == NULL){
          tmpmaps = createMaps(tmpn);
          if (tmpmaps == NULL){
            free(cursor_input);
            return errorException (pmsConf,
                _("Unable to allocate memory"),
                "InternalError", NULL);
          }
          if (tmpv != NULL){
            char *tmpvf = url_decode (tmpv + 1);
            tmpmaps->content = createMap ("value", tmpvf);
            free (tmpvf);
          }
          else
            tmpmaps->content = createMap ("value", "Reference");
          tmpmaps->next = NULL;
        }
        tmpc = strtok (NULL, "@");
        while (tmpc != NULL){
          ssize_t sLength1 = strlen (tmpc);
          char *tmpv1 = strstr (tmpc, "=");
          char tmpn1[1024];
          memset (tmpn1, 0, 1024);
          if (tmpv1 != NULL){
            size_t iAttrLength = (size_t) sLength1 - strlen (tmpv1);
            if (iAttrLength >= sizeof (tmpn1)){
              freeKvpTokens (inputs_as_text, j + 1, i);
              free(cursor_input);
              free(tmp);
              freeMaps(&tmpmaps);
              free(tmpmaps);
              return errorException (pmsConf,
                  _("An attribute name provided in DataInputs is too long."),
                  "InvalidParameterValue", "DataInputs");
            }
            memcpy (tmpn1, tmpc, iAttrLength);
            tmpn1[iAttrLength] = 0;
            if(strstr(tmpn1,"cache_file")==NULL)
              addToMap (tmpmaps->content, tmpn1, tmpv1 + 1);
          }
          else{
            if (tmpv == NULL){
              freeKvpTokens (inputs_as_text, j + 1, i);
              free(cursor_input);
              free(tmp);
              freeMaps(&tmpmaps);
              free(tmpmaps);
              return errorException (pmsConf,
                  _("Unable to parse the DataInputs parameter."),
                  "InvalidParameterValue", "DataInputs");
            }
            map *lmap = getLastMap (tmpmaps->content);
            char *tmpValue =
              (char *) malloc ((strlen (tmpv) + strlen (tmpc) + 1) *
                  sizeof (char));
            sprintf (tmpValue, "%s@%s", tmpv + 1, tmpc);
            free (lmap->value);
            lmap->value = zStrdup (tmpValue);
            free (tmpValue);
            tmpc = strtok (NULL, "@");
            continue;
          }
          if (strcmp (tmpn1, "xlink:href") != 0 &&
              strstr(tmpn1,"cache_file")==NULL)
            addToMap (tmpmaps->content, tmpn1, tmpv1 + 1);
          else if (tmpv1 != NULL){
            char *tmpx2 = url_decode (tmpv1 + 1);
            bool bIsAllowedPath = isAllowedPath(*pmsConf,tmpx2);
            if ((strncasecmp (tmpx2, "http://", 7) != 0 &&
                strncasecmp (tmpx2, "ftp://", 6) != 0 &&
                strncasecmp (tmpx2, "https://", 8) != 0 &&
                strncasecmp (tmpx2, "file://", 7) != 0)
                ||
                (strncasecmp (tmpx2, "file://", 7) == 0 && !bIsAllowedPath)){
              char emsg[1024];
              if(strncasecmp (tmpx2, "file://", 7) == 0 && !bIsAllowedPath){
                snprintf (emsg,1024,
                  _("Access to the provided file URL is not allowed %s"),
                  tmpv1 + 1);
              }else{
                snprintf (emsg,1024,
                  _("Unable to find a valid protocol to download the remote file %s"),
                  tmpv1 + 1);
              }
              freeKvpTokens(inputs_as_text, j + 1, i);
              free(cursor_input);
              free(tmp);
              free(tmpx2);
              freeMaps(&tmpmaps);
              free(tmpmaps);
              return errorException (pmsConf, emsg, "InternalError", NULL);
            }
            if(strstr(tmpn1,"cache_file")==NULL)
              addToMap (tmpmaps->content, tmpn1, tmpx2);
            if (loadRemoteFile(&*pmsConf,
                  &tmpmaps->content, hInternet, tmpx2) < 0){
              free(cursor_input);
              return errorException (pmsConf, "Unable to fetch any resource", "InternalError", NULL);
            }
            free (tmpx2);
            addIntToMap (tmpmaps->content, "Order", hInternet->nb);
            addToMap (tmpmaps->content, "Reference", tmpv1 + 1);
          }
          tmpc = strtok (NULL, "@");
        }
        if(memory!=NULL && strncasecmp(memory->value,"load",4)!=0)
          if(getMap(tmpmaps->content,"to_load")==NULL){
            addToMap(tmpmaps->content,"to_load","false");
          }
        if (*request_output == NULL)
          *request_output = dupMaps (&tmpmaps);
        else{
          maps *testPresence =
            getMaps (*request_output, tmpmaps->name);
          if (testPresence != NULL)
            {
              elements *elem =
                getElements (s->inputs, tmpmaps->name);
              if (elem != NULL) {
                if (appendMapsToMaps
                    (pmsConf, *request_output, tmpmaps,
                    elem) < 0){
                  free(cursor_input);
                  return errorException (pmsConf, _("Unable to append maps"),\
                     "InternalError", NULL);
                }
              }
            }
          else
            addMapsToMaps (request_output, tmpmaps);
        }
        freeMaps (&tmpmaps);
        free (tmpmaps);
        tmpmaps = NULL;
        free (tmp);
      }
    }
    freeKvpTokens (inputs_as_text, j + 1, i);
    free(cursor_input);
  }
  return 1;
}

/**
 * Parse outputs provided as KVP and store them in a maps.
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param request_inputs the map storing KVP raw value 
 * @param request_output the maps to store the KVP pairs 
 * @return 0 on success, -1 on failure
 */
int kvpParseOutputs(maps** pmsConf,map *request_inputs,maps** request_output){
  /**
   * Parsing outputs provided as KVP
   */
  map *r_inputs = NULL;
  r_inputs = getMap (request_inputs, "ResponseDocument");
  if (r_inputs == NULL)
    r_inputs = getMap (request_inputs, "RawDataOutput");
  if (r_inputs != NULL){
    char *cursor_output = zStrdup (r_inputs->value);
    int j = 0;
    /**
      * Put each Output into the outputs_as_text array
      */
    char *pToken;
    maps *tmp_output = NULL;
    int iOutputsMax = countKvpTokens (cursor_output, ';');
    pToken = strtok (cursor_output, ";");
    char **outputs_as_text = (char **) malloc (iOutputsMax * sizeof (char *));
    if (outputs_as_text == NULL){
      free(cursor_output);
      return errorException (pmsConf, _("Unable to allocate memory"),
          "InternalError", NULL);
    }
    int i = 0;
    while (pToken != NULL && i < iOutputsMax){
      // knut : rewrite above fragment to enable parsing of mimetype;subtype strings in key-value pairs:
      char* _token = zStrdup(pToken); 
      pToken = strtok (NULL, ";");
      if (pToken != NULL && strncmp(pToken, "subtype=", 8) == 0){
        size_t _length = strlen(pToken) + strlen(_token) + 2; 
        outputs_as_text[i] = (char *) malloc(_length * sizeof (char));
        snprintf(outputs_as_text[i], _length, "%s;%s", _token, pToken);
        pToken = strtok (NULL, ";");
      }
      else{
        outputs_as_text[i] = (char *) malloc((strlen(_token) + 1) * sizeof (char));
        snprintf (outputs_as_text[i], strlen(_token) + 1, "%s", _token);
      }
      free(_token);
      i++;
    }
    for (j = 0; j < i; j++){
      char *tmp = zStrdup (outputs_as_text[j]);
      free (outputs_as_text[j]);
      char *tmpc;
      tmpc = strtok (tmp, "@");
      int k = 0;
      while (tmpc != NULL){
        if (k == 0) {
          if (tmp_output == NULL) {
            tmp_output = createMaps(tmpc);
            if (tmp_output == NULL) {
              free(cursor_output);
              return errorException (pmsConf,
                  _("Unable to allocate memory"),
                  "InternalError", NULL);
            }
          }
        }
        else{
          char *tmpv = strstr (tmpc, "=");
          if (tmpv != NULL){
            char tmpn[256];
            size_t iAttrLength = strlen (tmpc) - strlen (tmpv);
            if (iAttrLength >= sizeof (tmpn)){
              freeKvpTokens (outputs_as_text, j + 1, i);
              free(cursor_output);
              free(tmp);
              freeMaps(&tmp_output);
              free(tmp_output);
              return errorException (pmsConf,
                  _("An attribute name provided for an output is too long."),
                  "InvalidParameterValue", r_inputs->name);
            }
            memcpy (tmpn, tmpc, iAttrLength);
            tmpn[iAttrLength] = 0;
            if (tmp_output->content == NULL)
              tmp_output->content = createMap (tmpn, tmpv + 1);
            else
              addToMap (tmp_output->content, tmpn, tmpv + 1);
          }
        }
        k++;
        tmpc = strtok (NULL, "@");
      }
      if (*request_output == NULL)
        *request_output = dupMaps (&tmp_output);
      else
        addMapsToMaps (request_output, tmp_output);
      freeMaps (&tmp_output);
      free (tmp_output);
      tmp_output = NULL;
      free (tmp);
    }
    free (outputs_as_text);
    free(cursor_output);
  }
  return 1;
}

/**
 * Create a "missingIdentifier" maps in case it is NULL.
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param mymaps the maps to update
 * @return 0 on success, 4 on failure
 */
int defineMissingIdentifier(maps** pmsConf,maps** mymaps){
  if (*mymaps == NULL){
    *mymaps = createMaps("missingIndetifier");
    if (*mymaps == NULL){
      return errorException (pmsConf,
                 _("Unable to allocate memory"),
                 "InternalError", NULL);
    }
  }
  return 0;
}

/**
 * Parse inputs from XML nodes and store them in a maps.
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param s the service
 * @param request_output the maps to store the KVP pairs 
 * @param doc the xmlDocPtr containing the original request
 * @param nodes the input nodes array
 * @param hInternet the HINTERNET queue to add potential requests
 * @return 0 on success, -1 on failure
 */
int xmlParseInputs(maps** pmsConf,service* s,maps** request_output,xmlDocPtr doc,xmlNodeSet* nodes,HINTERNET* hInternet){
  int k = 0;
  int l = 0;
  map* version=getMapFromMaps(*pmsConf,"main","rversion");
  map* memory=getMapFromMaps(*pmsConf,"main","memory");
  int vid=getVersionId(version->value);
  for (k=0; k < nodes->nodeNr; k++){
    maps *tmpmaps = NULL;
    xmlNodePtr cur = nodes->nodeTab[k];

    if (nodes->nodeTab[k]->type == XML_ELEMENT_NODE){
      // A specific Input node.
      if(vid==1){
        xmlChar *val = xmlGetProp (cur, BAD_CAST "id");
        tmpmaps = createMaps((char *) val);
        xmlFree(val);
      }

      xmlNodePtr cur2 = cur->children;
      while (cur2 != NULL)
        {
          while (cur2 != NULL && cur2->type != XML_ELEMENT_NODE)
            cur2 = cur2->next;
          if (cur2 == NULL)
            break;
          // Indentifier
          if (xmlStrncasecmp(cur2->name,
              BAD_CAST "Identifier",
              xmlStrlen (cur2->name)) == 0){
            xmlChar *val =
              xmlNodeListGetString (doc, cur2->xmlChildrenNode, 1);
          if (tmpmaps == NULL && val!=NULL){
            tmpmaps = createMaps((char*)val);
            if (tmpmaps == NULL){
              return errorException (pmsConf,
                        _
                        ("Unable to allocate memory"),
                        "InternalError", NULL);
            }
          }
          if(val!=NULL)
            xmlFree(val);
        }
        // Title, Asbtract
        if (xmlStrncasecmp
        (cur2->name, BAD_CAST "Title",
          xmlStrlen (cur2->name)) == 0
        || xmlStrncasecmp (cur2->name, BAD_CAST "Abstract",
                    xmlStrlen (cur2->name)) == 0){
          xmlChar *val =
            xmlNodeListGetString (doc, cur2->xmlChildrenNode, 1);
          defineMissingIdentifier(pmsConf,&tmpmaps);
          if(val!=NULL){
            if (tmpmaps->content != NULL)
              addToMap (tmpmaps->content,
                (char *) cur2->name, (char *) val);
            else
              tmpmaps->content =
            createMap ((char *) cur2->name, (char *) val);
            xmlFree (val);
          }
        }
        // InputDataFormChoice (Reference or Data ?) / 2.0.0 DataInputType / Input 
        if (xmlStrcasecmp (cur2->name, BAD_CAST "Input") == 0){
          defineMissingIdentifier(pmsConf,&tmpmaps);
          const char* pccXPathFormat="/*/*[local-name()='Input' and @id='%s']/*[local-name()='Input']";
          size_t iXPathLength=strlen(pccXPathFormat)+strlen(tmpmaps->name)+1;
          char *xpathExpr=(char*)malloc(iXPathLength);
          if(xpathExpr==NULL){
            freeMaps(&tmpmaps);
            free(tmpmaps);
            return errorException (pmsConf,
                      _("Unable to allocate memory"),
                      "InternalError", NULL);
          }
          snprintf(xpathExpr,iXPathLength,pccXPathFormat,tmpmaps->name);
          xmlXPathObjectPtr tmpsptr = extractFromDoc (doc, xpathExpr);
          free(xpathExpr);
          xmlNodeSet *tmps = tmpsptr->nodesetval;
          if(tmps!=NULL){
            maps* request_output1=NULL;
            if(xmlParseInputs(pmsConf,s,&request_output1,doc,tmps,hInternet)<0){
              xmlXPathFreeObject(tmpsptr);
              freeMaps(&tmpmaps);
              free(tmpmaps);
              return -1;
            }
            if(tmpmaps->child==NULL)
              tmpmaps->child=dupMaps(&request_output1);
            else
              addMapsToMaps(&tmpmaps->child,request_output1);
            freeMaps(&request_output1);
            free(request_output1);
          }
          xmlXPathFreeObject(tmpsptr);
          while(cur2->next!=NULL)
            cur2=cur2->next;
        }
        else if (xmlStrcasecmp (cur2->name, BAD_CAST "Reference") == 0) {
          defineMissingIdentifier(pmsConf,&tmpmaps);
          // Get every attribute from a Reference node
          // mimeType, encoding, schema, href, method
          // Header and Body gesture should be added here
          const char *refs[5] =
            {
              "mimeType",
              "encoding",
              "schema",
              "method",
              "href"
            };
          for (l = 0; l < 5; l++){
            xmlChar *val = xmlGetProp (cur2, BAD_CAST refs[l]);
            if (val != NULL && xmlStrlen (val) > 0){
              if (tmpmaps->content != NULL)
                addToMap (tmpmaps->content, refs[l],
                      (char *) val);
              else
                tmpmaps->content =
                  createMap (refs[l], (char *) val);
              map *ltmp = getMap (tmpmaps->content, "method");
              if (l == 4 ) {
                if ((ltmp==NULL || strncmp (ltmp->value, "POST",4) != 0)) {
                  if (loadRemoteFile
                      (pmsConf, &tmpmaps->content, hInternet,
                       (char *) val) != 0) {
                    return errorException (pmsConf,
                                _("Unable to add a request in the queue."),
                                "InternalError",
                                NULL);
                  }
                  addIntToMap (tmpmaps->content, "Order", hInternet->nb);
                }
                addToMap (tmpmaps->content, "Reference", (char*) val);
              }
              xmlFree (val);
            }
          }
          // Parse Header and Body from Reference
          xmlNodePtr cur3 = cur2->children;
#ifdef USE_AMQP
          int iHeaders=0;
#endif
          while (cur3 != NULL){
              while (cur3 != NULL
                 && cur3->type != XML_ELEMENT_NODE)
                cur3 = cur3->next;
              if (cur3 == NULL)
                break;
              if (xmlStrcasecmp (cur3->name, BAD_CAST "Header") == 0) {
                const char *ha[2];
                ha[0] = "key";
                ha[1] = "value";
                int hai;
                char *has=NULL;
                char *key;
                for (hai = 0; hai < 2; hai++) {
                  xmlChar *val =
                    xmlGetProp (cur3, BAD_CAST ha[hai]);
  #ifdef POST_DEBUG
                  fprintf (stderr, "%s = %s\n", ha[hai],
                        (char *) val);
  #endif
                  if (hai == 0){
                    key = zStrdup ((char *) val);
                  }
                  else {
                    has =
                      (char *)
                      malloc ((4 + xmlStrlen (val) +
                          strlen (key)) *
                          sizeof (char));
                    if (has == NULL) {
                      return errorException (pmsConf,
                                  _
                                  ("Unable to allocate memory"),
                                  "InternalError",
                                  NULL);
                    }
                    snprintf (has,
                          (3 + xmlStrlen (val) +
                          strlen (key)), "%s: %s", key,
                          (char *) val);
  #ifdef USE_AMQP
                    if(getMaps(*pmsConf,"rabbitmq")){
                      char* pcaName=NULL;
                      pcaName=(char*) malloc((26)*sizeof(char));
                      sprintf(pcaName,"rb_headers_%d",hInternet->nb);
                      if(getMapFromMaps(*pmsConf,"lenv",pcaName)==NULL){
                        setMapInMaps(*pmsConf,"lenv",pcaName,has);
                      }
                      else{
                        maps* pmCurrent=getMaps(*pmsConf,"lenv");
                        setMapArray(pmCurrent->content,pcaName,iHeaders,has);
                      }
                    }
                    iHeaders++;
  #endif
                    free (key);
                  }
                  xmlFree (val);
                }
                if (has != NULL){
                  if (QUEUE_FULL(hInternet)){
                    free (has);
                    return errorException (pmsConf,
                                          _("Unable to add a request in the queue."),
                                          "InternalError",
                                          NULL);
                  }
                  hInternet->ihandle[hInternet->nb].header = NULL;
                  hInternet->ihandle[hInternet->nb].header =
                    curl_slist_append (hInternet->ihandle
                          [hInternet->nb].header,
                          has);
                  free (has);
                }
              }
              else {
#ifdef POST_DEBUG
                fprintf (stderr,
                    "Try to fetch the body part of the request ...\n");
#endif
              if (xmlStrcasecmp (cur3->name, BAD_CAST "Body") == 0) {
#ifdef POST_DEBUG
                fprintf (stderr, "Body part found (%s) !!!\n",
                      (char *) cur3->content);
#endif
                char *tmp = NULL;
                xmlNodePtr cur4 = cur3->children;
                while (cur4 != NULL){
                  while (cur4 && cur4 != NULL && cur4->type && cur4->type != XML_ELEMENT_NODE){
                    if(cur4->next)
                      cur4 = cur4->next;
                    else
                      cur4 = NULL;
                  }
                  if(cur4 != NULL) {
                    xmlDocPtr bdoc =
                      xmlNewDoc (BAD_CAST "1.0");
                    if(doc->dict!=NULL){
                      bdoc->dict=doc->dict;
                      xmlDictReference(bdoc->dict);
                    }
                    bdoc->encoding =
                      xmlCharStrdup ("UTF-8");
                    xmlDocSetRootElement (bdoc, cur4);
                    xmlChar *btmps;
                    int bsize;
                    // TODO : check for encoding defined in the input
                    xmlDocDumpFormatMemoryEnc(bdoc, &btmps, &bsize, "UTF-8", 0);
                    if (btmps != NULL){
                      tmp = (char *) malloc ((bsize + 1) * sizeof (char));
                      sprintf (tmp, "%s", (char*) btmps);
                      //xmlFreeDoc (bdoc);

                      map *btmp =
                        getMap (tmpmaps->content, "Reference");
                      addToMap (tmpmaps->content, "Body", tmp);
                      if (btmp != NULL){
                        if (addRequestToQueue(pmsConf,hInternet,(char *) btmp->value,false) < 0){
                          xmlFree (btmps);
                          free (tmp);
                          return errorException (pmsConf,
                                                _("Unable to add a request in the queue."),
                                                "InternalError",
                                                NULL);
                        }
                        InternetOpenUrl (hInternet,
                                btmp->value,
                                tmp,
                                xmlStrlen(btmps),
                                INTERNET_FLAG_NO_CACHE_WRITE,
                                0,
                                *pmsConf);
                        addIntToMap (tmpmaps->content, "Order", hInternet->nb);
                      }
                      xmlFree (btmps);
                      free (tmp);
                      xmlFreeDoc (bdoc);
                      break;
                    }
                  }
                  cur4 = cur4->next;
                }
              }
              else
                if (xmlStrcasecmp
                (cur3->name,
                 BAD_CAST "BodyReference") == 0){
                xmlChar *val =
                  xmlGetProp (cur3, BAD_CAST "href");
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
                  zStrdup ((char *) val);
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
                char *tmp =
                  (char *)
                  malloc ((bInternet.ihandle[0].nDataLen +
                       1) * sizeof (char));
                if (tmp == NULL) {
                  return errorException (pmsConf,
                              _
                              ("Unable to allocate memory"),
                              "InternalError",
                              NULL);
                }
                size_t bRead;
                InternetReadFile (bInternet.ihandle[0],
                          (LPVOID) tmp,
                          bInternet.
                          ihandle[0].nDataLen,
                          &bRead);
                tmp[bInternet.ihandle[0].nDataLen] = 0;
                InternetCloseHandle(&bInternet);
                addToMap (tmpmaps->content, "Body", tmp);
                map *btmp =
                  getMap (tmpmaps->content, "href");
                if (btmp != NULL){
                  if (addRequestToQueue(pmsConf,hInternet,(char *) btmp->value,false) < 0){
                    free (tmp);
                    xmlFree (val);
                    return errorException (pmsConf,
                                          _("Unable to add a request in the queue."),
                                          "InternalError",
                                          NULL);
                  }

                  res =
                    InternetOpenUrl (hInternet,
                              btmp->value,
                              tmp,
                              strlen(tmp),
                              INTERNET_FLAG_NO_CACHE_WRITE,
                              0,
                              *pmsConf);
                  addIntToMap (tmpmaps->content, "Order", hInternet->nb);
                }
                free (tmp);
                xmlFree (val);
              }
            }
            cur3 = cur3->next;
          }
        }
        else if (xmlStrcasecmp (cur2->name, BAD_CAST "Data") == 0) {
          defineMissingIdentifier(pmsConf,&tmpmaps);
          xmlNodePtr cur4 = cur2->children;
          if(vid==1){
            // Get every dataEncodingAttributes from a Data node:
            // mimeType, encoding, schema
            const char *coms[3] =
              { "mimeType", "encoding", "schema" };
            for (l = 0; l < 3; l++){
              xmlChar *val =
              //xmlGetProp (cur4, BAD_CAST coms[l]);
              xmlGetProp (cur2, BAD_CAST coms[l]);   // knut : get attributes from the Data xml element, not it's children (the content)
            if (val != NULL && strlen ((char *) val) > 0){
              if (tmpmaps->content != NULL)
                addToMap (tmpmaps->content,coms[l],(char *) val);
              else
                tmpmaps->content =
                  createMap (coms[l],(char *) val);
            }
            xmlFree (val);
            }
            while (cur4 != NULL){
              while(cur4 != NULL && 
                cur4->type != XML_CDATA_SECTION_NODE &&
                cur4->type != XML_TEXT_NODE &&
                cur4->type != XML_ELEMENT_NODE)
            cur4=cur4->next;
              if(cur4!=NULL){
                if (cur4->type == XML_ELEMENT_NODE) {
                  xmlChar *mv;
                  int buffersize;
                  xmlDocPtr doc1 = xmlNewDoc (BAD_CAST "1.0");
                  xmlDocSetRootElement (doc1, cur4);
                  xmlDocDumpFormatMemoryEnc (doc1, &mv,
                                &buffersize,
                                "utf-8", 0);
                  if (tmpmaps->content != NULL)
                    addToMap (tmpmaps->content, "value",
                      (char *) mv);
                  else
                    tmpmaps->content =
                  createMap ("value", (char *) mv);
                  free(mv);
                }
                else{
                  if (tmpmaps->content != NULL)
                    addToMap (tmpmaps->content, "value",
                          (char *) cur4->content);
                  else
                    tmpmaps->content =
                      createMap ("value", (char *) cur4->content);
                }
                cur4=cur4->next;
              }
            }
          }

          while (cur4 != NULL) {
              while (cur4 != NULL
                 && cur4->type != XML_ELEMENT_NODE)
            cur4 = cur4->next;
              if (cur4 == NULL)
            break;
              if (xmlStrcasecmp
              (cur4->name, BAD_CAST "LiteralData") == 0){
              // Get every attribute from a LiteralData node
              // dataType , uom
              char *list[2];
              list[0] = zStrdup ("dataType");
              list[1] = zStrdup ("uom");
              for (l = 0; l < 2; l++){
                xmlChar *val =
                  xmlGetProp (cur4, BAD_CAST list[l]);
                if (val != NULL
                    && strlen ((char *) val) > 0){
                  if (tmpmaps->content != NULL)
                    addToMap (tmpmaps->content, list[l],
                          (char *) val);
                  else
                    tmpmaps->content =
                      createMap (list[l], (char *) val);
                  xmlFree (val);
                }
                else{
                  if(l==0){
                    if (tmpmaps->content != NULL)
                      addToMap (tmpmaps->content, list[l],
                            "string");
                    else
                      tmpmaps->content =
                        createMap (list[l],"string");
                  }
                }
                free (list[l]);
              }
            }
            else
              if (xmlStrcasecmp
                (cur4->name, BAD_CAST "ComplexData") == 0) {
                // Get every attribute from a Reference node
                // mimeType, encoding, schema
                const char *coms[3] =
                  { "mimeType", "encoding", "schema" };
                for (l = 0; l < 3; l++) {
                  xmlChar *val =
                    xmlGetProp (cur4, BAD_CAST coms[l]);
                  if (val != NULL
                      && strlen ((char *) val) > 0){
                    if (tmpmaps->content != NULL)
                      addToMap (tmpmaps->content, coms[l],
                        (char *) val);
                    else
                      tmpmaps->content =
                    createMap (coms[l], (char *) val);
                    xmlFree (val);
                  }
                }
              }

              map *test = getMap (tmpmaps->content, "encoding");
              if (test == NULL) {
                if (tmpmaps->content != NULL)
                  addToMap (tmpmaps->content, "encoding",
                        "utf-8");
                else
                  tmpmaps->content =
                    createMap ("encoding", "utf-8");
                test = getMap (tmpmaps->content, "encoding");
              }

              if (getMap(tmpmaps->content,"dataType")==NULL && test!=NULL && strcasecmp (test->value, "base64") != 0) {
              xmlChar *mv = NULL;
              /*if(cur4!=NULL && cur4->xmlChildrenNode!=NULL)
                xmlChar *mv = xmlNodeListGetString (doc,
                                cur4->xmlChildrenNode,
                                1);*/
              map *ltmp =
                getMap (tmpmaps->content, "mimeType");
              if (/*mv == NULL
                  ||*/
                  (xmlStrcasecmp
                   (cur4->name, BAD_CAST "ComplexData") == 0
                   && (ltmp == NULL
                   || strncasecmp (ltmp->value,
                           "text/xml", 8) == 0))) {
                  xmlDocPtr doc1 = xmlNewDoc (BAD_CAST "1.0");
                  if(doc->dict!=NULL){
                    doc1->dict=doc->dict;
                    xmlDictReference(doc1->dict);
                  }
                  int buffersize;
                  xmlNodePtr cur5 = cur4->children;
                  while (cur5 != NULL
                     && cur5->type != XML_ELEMENT_NODE
                     && cur5->type != XML_CDATA_SECTION_NODE)
                cur5 = cur5->next;
                  if (cur5 != NULL
                  && cur5->type != XML_CDATA_SECTION_NODE) {
                    xmlDocSetRootElement (doc1, cur5);
                    xmlDocDumpFormatMemoryEnc (doc1, &mv,
                                  &buffersize,
                                  "utf-8", 0);
                  }
                  else {
                    if (cur5 != NULL
                        && cur5->type == XML_CDATA_SECTION_NODE){
                      xmlDocPtr doc2 = xmlReadMemory((const char*)cur5->content,xmlStrlen(cur5->content),
                                    "input_content.xml", NULL, XML_PARSE_RECOVER);
                      xmlDocDumpFormatMemoryEnc (doc2, &mv,
                                    &buffersize,
                                    "utf-8", 0);
                      xmlFreeDoc (doc2);
                    }
                  }
                  xmlFreeDoc (doc1);
                  addIntToMap (tmpmaps->content, "size", buffersize);
                }else{
                if(xmlStrcasecmp
                   (cur4->name, BAD_CAST "BoundingBoxData") == 0){
                  xmlDocPtr doc1 = xmlNewDoc(BAD_CAST "1.0");
                  int buffersize;
                  xmlDocSetRootElement(doc1,cur4);
                  xmlDocDumpFormatMemoryEnc(doc1,&mv,
                            &buffersize,
                            "utf-8",0);
                  addIntToMap (tmpmaps->content, "size",
                       buffersize);
                  xmlParseBoundingBox(pmsConf,&tmpmaps->content,doc1);
                }else{
                  xmlNodePtr cur5 = cur4->children;
                  while (cur5 != NULL
                     && cur5->type != XML_ELEMENT_NODE
                     && cur5->type != XML_TEXT_NODE
                     && cur5->type != XML_CDATA_SECTION_NODE)
                cur5 = cur5->next;
                  if (cur5 != NULL
                  && cur5->type != XML_CDATA_SECTION_NODE
                  && cur5->type != XML_TEXT_NODE) {
                    xmlDocPtr doc1 = xmlNewDoc (BAD_CAST "1.0");
                    if(doc->dict!=NULL){
                      doc1->dict=doc->dict;
                      xmlDictReference(doc1->dict);
                    }
                    int buffersize;
                    xmlDocSetRootElement (doc1, cur5);
                    xmlDocDumpFormatMemoryEnc (doc1, &mv,
                                  &buffersize,
                                  "utf-8", 0);
                    addIntToMap (tmpmaps->content, "size",
                            buffersize);
                    xmlFreeDoc (doc1);
                  }
                  else if (cur5 != NULL){
                    map* handleText=getMapFromMaps(*pmsConf,"main","handleText");
                    if(handleText!=NULL && strcasecmp(handleText->value,"true")==0 && ltmp!= NULL && strstr(ltmp->value,"text/")!=NULL){
                      xmlChar *tmp = xmlNodeListGetRawString (doc,
                                          cur4->xmlChildrenNode,
                                          0);
                      addToMap (tmpmaps->content, "value",
                            (char *) tmp);
                      xmlFree (tmp);
                    }else{
                      while(cur5!=NULL && cur5->type != XML_CDATA_SECTION_NODE)
                        cur5=cur5->next;
                      xmlFree(mv);
                      if(cur5!=NULL && cur5->content!=NULL){
                        mv=xmlStrdup(cur5->content);
                      }
                    }
                  }
                }
              }
              if (mv != NULL){
                addToMap (tmpmaps->content, "value",
                  (char*) mv);
                xmlFree (mv);
              }
            }
            else {
              xmlNodePtr cur5 = cur4->children;
              while (cur5 != NULL
                 && cur5->type != XML_CDATA_SECTION_NODE)
                cur5 = cur5->next;
              if (cur5 != NULL
                  && cur5->type == XML_CDATA_SECTION_NODE) {
                addToMap (tmpmaps->content,
                  "value",
                  (char *) cur5->content);
              }
              else{
                if(cur4->xmlChildrenNode!=NULL){
                  xmlChar *tmp = xmlNodeListGetRawString (doc,
                                      cur4->xmlChildrenNode,
                                      0);
                  addToMap (tmpmaps->content, "value",
                    (char *) tmp);
                  xmlFree (tmp);
                }
              }
            }

            cur4 = cur4->next;
          }
        }
        cur2 = cur2->next;
        while (cur2 != NULL && cur2->type != XML_ELEMENT_NODE){
        cur2 = cur2->next;
        }
      }
      if(memory!=NULL && strncasecmp(memory->value,"load",4)!=0)
        if(getMap(tmpmaps->content,"to_load")==NULL){
          addToMap(tmpmaps->content,"to_load","false");
        }
      {
        map* test=getMap(tmpmaps->content,"value");
        if(test==NULL && tmpmaps->child==NULL)
          addToMap(tmpmaps->content,"value","");
        maps *testPresence = getMaps (*request_output, tmpmaps->name);
        maps *cursor=*request_output;
        while(testPresence == NULL && cursor!=NULL){
          if(cursor->child!=NULL){
            testPresence = getMaps (cursor->child, tmpmaps->name);
          }
          cursor=cursor->next;
        }
        if (testPresence != NULL) {
        elements *elem = getElements (s->inputs, tmpmaps->name);
        elements *cursor=s->inputs;
        while(elem == NULL && cursor!=NULL){
          if(cursor->child!=NULL){
            elem = getElements (cursor->child, tmpmaps->name);
          }
          cursor=cursor->next;
        }
        if (elem != NULL) {
            if (appendMapsToMaps
            (pmsConf, testPresence, tmpmaps, elem) < 0)
              {
            return errorException (pmsConf,
                           _("Unable to append maps to maps."),
                           "InternalError",
                           NULL);
              }
          }
        }
        else{
          addMapsToMaps (request_output, tmpmaps);
        }
      }
      freeMaps (&tmpmaps);
      free (tmpmaps);
      tmpmaps = NULL;
    }
  }
  return 1;
}

/**
 * Parse a BoundingBoxData node
 *
 * http://schemas.opengis.net/ows/1.1.0/owsCommon.xsd: BoundingBoxType
 * 
 * A map to store boundingbox information will contain:
 *  - LowerCorner : double double (minimum within this bounding box)
 *  - UpperCorner : double double (maximum within this bounding box)
 *  - crs : URI (Reference to definition of the CRS)
 *  - dimensions : int 
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param request_inputs the map storing KVP raw value 
 * @param doc the xmlDocPtr containing the BoudingoxData node
 * @return a map containing all the bounding box keys
 */
int xmlParseBoundingBox(maps** pmsConf,map** current_input,xmlDocPtr doc){
  xmlNode *root_element = xmlDocGetRootElement(doc);
  for(xmlAttrPtr attr = root_element->properties; NULL != attr; attr = attr->next){
    xmlChar *val = xmlGetProp (root_element, BAD_CAST attr->name);
    addToMap(*current_input,(char*)attr->name,(char*)val);
    xmlFree(val);
    xmlNodePtr cur = root_element->children;
    while(cur!=NULL && cur->type != XML_ELEMENT_NODE)
      cur=cur->next;
    while(cur!=NULL && cur->type==XML_ELEMENT_NODE){
      xmlChar *val =
    xmlNodeListGetString (doc, cur->xmlChildrenNode, 1);
      addToMap(*current_input,(char*)cur->name,(char*)val);
      cur=cur->next;
      xmlFree(val);
      while(cur!=NULL && cur->type != XML_ELEMENT_NODE)
    cur=cur->next;
    }
  }
  return 0;
}

/**
 * Parse outputs from XML nodes and store them in a maps (WPS version 2.0.0).
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param request_inputs the map storing KVP raw value 
 * @param request_output the maps to store the KVP pairs 
 * @param doc the xmlDocPtr containing the original request
 * @param cur the xmlNodePtr corresponding to the ResponseDocument or RawDataOutput XML node
 * @param raw true if the node is RawDataOutput, false in case of ResponseDocument
 * @return 0 on success, -1 on failure
 */
int xmlParseOutputs2(maps** pmsConf,map** request_inputs,maps** request_output,xmlDocPtr doc,xmlNodeSet* nodes){
  int k = 0;
  int l = 0;
  for (k=0; k < nodes->nodeNr; k++){
    maps *tmpmaps = NULL;
    xmlNodePtr cur = nodes->nodeTab[k];
    if (cur->type == XML_ELEMENT_NODE){
      maps *tmpmaps = NULL;
      xmlChar *val = xmlGetProp (cur, BAD_CAST "id");
      if(val!=NULL)
    tmpmaps = createMaps((char *)val);
      else
    tmpmaps = createMaps("unknownIdentifier");
      const char ress[4][13] =
    { "mimeType", "encoding", "schema", "transmission" };
      xmlFree (val);
      for (l = 0; l < 4; l++){
    val = xmlGetProp (cur, BAD_CAST ress[l]);
    if (val != NULL && strlen ((char *) val) > 0)
      {
        if (tmpmaps->content != NULL)
          addToMap (tmpmaps->content, ress[l],
            (char *) val);
        else
          tmpmaps->content =
        createMap (ress[l], (char *) val);
        if(l==3 && strncasecmp((char*)val,"reference",xmlStrlen(val))==0)
          addToMap (tmpmaps->content,"asReference","true");
      }
    xmlFree (val);
      }
      if(cur->children!=NULL){
    xmlNodePtr ccur = cur->children;
    while (ccur != NULL){
      if(ccur->type == XML_ELEMENT_NODE){
        char *xpathExpr=(char*)malloc(66+strlen(tmpmaps->name));
        sprintf(xpathExpr,"/*/*[local-name()='Output' and @id='%s']/*[local-name()='Output']",tmpmaps->name);    
        xmlXPathObjectPtr tmpsptr = extractFromDoc (doc, xpathExpr);
        xmlNodeSet* cnodes = tmpsptr->nodesetval;
        xmlParseOutputs2(pmsConf,request_inputs,&tmpmaps->child,doc,cnodes);
        xmlXPathFreeObject (tmpsptr);
        free(xpathExpr);
        break;
      }
      ccur = ccur->next;
    }
      }
      if (*request_output == NULL){
    *request_output = dupMaps(&tmpmaps);
      }
      else{
    addMapsToMaps(request_output,tmpmaps);
      }
      freeMaps(&tmpmaps);
      free(tmpmaps);
    }
  }
  return 0;
}

/**
 * Parse outputs from XML nodes and store them in a maps.
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param request_inputs the map storing KVP raw value 
 * @param request_output the maps to store the KVP pairs 
 * @param doc the xmlDocPtr containing the original request
 * @param cur the xmlNodePtr corresponding to the ResponseDocument or RawDataOutput XML node
 * @param raw true if the node is RawDataOutput, false in case of ResponseDocument
 * @return 0 on success, -1 on failure
 */
int xmlParseOutputs(maps** pmsConf,map** request_inputs,maps** request_output,xmlDocPtr doc,xmlNodePtr cur,bool raw){
  int l=0;
  if( raw == true)
    {
      addToMap (*request_inputs, "RawDataOutput", "");
      if (cur->type == XML_ELEMENT_NODE)
    {

      maps *tmpmaps = createMaps("unknownIdentifier");
      if (tmpmaps == NULL)
        {
          return errorException (pmsConf, _("Unable to allocate memory"),
                     "InternalError", NULL);
        }

      // Get every attribute from a RawDataOutput node
      // mimeType, encoding, schema, uom
      const char *outs[4] =
        { "mimeType", "encoding", "schema", "uom" };
      for (l = 0; l < 4; l++){
        xmlChar *val = xmlGetProp (cur, BAD_CAST outs[l]);
        if (val != NULL){
          if (strlen ((char *) val) > 0){
              if (tmpmaps->content != NULL)
                addToMap (tmpmaps->content, outs[l],
                      (char *) val);
              else
                tmpmaps->content =
                  createMap (outs[l], (char *) val);
          }
          xmlFree (val);
        }
      }
      xmlNodePtr cur2 = cur->children;
      while (cur2 != NULL && cur2->type != XML_ELEMENT_NODE)
        cur2 = cur2->next;
      while (cur2 != NULL){
        if (xmlStrncasecmp
        (cur2->name, BAD_CAST "Identifier",
          xmlStrlen (cur2->name)) == 0) {
          xmlChar *val =
            xmlNodeListGetString (NULL, cur2->xmlChildrenNode, 1);
          free (tmpmaps->name);
          tmpmaps->name = zStrdup ((char *) val);
          xmlFree (val);
        }
        cur2 = cur2->next;
        while (cur2 != NULL && cur2->type != XML_ELEMENT_NODE)
          cur2 = cur2->next;
      }
      if (*request_output == NULL)
        *request_output = dupMaps (&tmpmaps);
      else
        addMapsToMaps (request_output, tmpmaps);
      if (tmpmaps != NULL){
        freeMaps (&tmpmaps);
        free (tmpmaps);
        tmpmaps = NULL;
      }
    }
  }
  else{
    addToMap (*request_inputs, "ResponseDocument", "");

    if (cur->type == XML_ELEMENT_NODE) {
    // Get every attribute: storeExecuteResponse, lineage, status
    const char *ress[3] =
      { "storeExecuteResponse", "lineage", "status" };
    xmlChar *val;
    for (l = 0; l < 3; l++){
      val = xmlGetProp (cur, BAD_CAST ress[l]);
      if (val != NULL && strlen ((char *) val) > 0)
        {
      addToMap (*request_inputs, ress[l], (char *) val);
        }
      xmlFree (val);
    }

    xmlNodePtr cur1 = cur->children;
    // iterate over Output nodes
    while (cur1 != NULL) {
        if (cur1->type != XML_ELEMENT_NODE || 
        xmlStrncasecmp(cur1->name, BAD_CAST "Output", 
                   xmlStrlen (cur1->name)) != 0) {
          cur1 = cur1->next;
          continue;
        }

        maps *tmpmaps = createMaps("unknownIdentifier"); // one per Output node
        if (tmpmaps == NULL) {
          return errorException (pmsConf,
                     _
                     ("Unable to allocate memory"),
                     "InternalError", NULL);
        }

        xmlNodePtr elems = cur1->children;

        while (elems != NULL) {

          // Identifier
          if (xmlStrncasecmp
          (elems->name, BAD_CAST "Identifier",
            xmlStrlen (elems->name)) == 0) {
            xmlChar *val =
              xmlNodeListGetString (doc, elems->xmlChildrenNode, 1);

            free(tmpmaps->name);
            tmpmaps->name = zStrdup ((char *) val);
            if (tmpmaps->content == NULL) {
              tmpmaps->content = createMap("Identifier", (char *) val);
            }
            else {
              addToMap(tmpmaps->content, "Identifier", (char *) val);
            }

            map* tt = getMap (*request_inputs, "ResponseDocument");
            if (strlen(tt->value) == 0) {
              addToMap (*request_inputs, "ResponseDocument",
                    (char *) val);
            }
            else {
              char* tmp = (char*) malloc((strlen(tt->value) + 1 
                          + strlen((char*) val) + 1) * sizeof(char));
              sprintf (tmp, "%s;%s", tt->value, (char *) val);
              free(tt->value);
              tt->value = tmp;
            }
            xmlFree (val);
          }

          // Title, Abstract
          else if (xmlStrncasecmp(elems->name, BAD_CAST "Title",
                      xmlStrlen (elems->name)) == 0
                || xmlStrncasecmp(elems->name, BAD_CAST "Abstract",
                      xmlStrlen (elems->name)) == 0) {
            xmlChar *val =
              xmlNodeListGetString (doc, elems->xmlChildrenNode, 1);

            if (tmpmaps->content == NULL) {
              tmpmaps->content = createMap((char*) elems->name, zStrdup ((char *) val));
            }
            else {
              addToMap(tmpmaps->content, (char*) elems->name, zStrdup ((char *) val));
            }
            xmlFree (val);
          }
          elems = elems->next;
        }

        // Get every attribute from an Output node:
        // mimeType, encoding, schema, uom, asReference
        const char *outs[5] =
          { "mimeType", "encoding", "schema", "uom", "asReference" };

        for (l = 0; l < 5; l++) {
          xmlChar *val = xmlGetProp (cur1, BAD_CAST outs[l]);
          if (val != NULL && xmlStrlen(val) > 0) {
            if (tmpmaps->content != NULL) {
              addToMap (tmpmaps->content, outs[l], (char *) val);
            }
            else {
              tmpmaps->content = createMap (outs[l], (char *) val);
            }
          }
          xmlFree (val);
        }

        if (*request_output == NULL) {
          *request_output = tmpmaps;
        }
        else if (getMaps(*request_output, tmpmaps->name) != NULL) {
          return errorException (pmsConf,
                     _
                     ("Duplicate <Output> elements in WPS Execute request"),
                     "InternalError", NULL);
        }
        else {
          maps* mptr = *request_output;
          while (mptr->next != NULL) {
            mptr = mptr->next;
          }
          mptr->next = tmpmaps;
        }
        cur1 = cur1->next;
      }
    }
  }
  return 1;
}

/**
 * Parse XML request and store information in maps.
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param post the string containing the XML request
 * @param request_inputs the map storing KVP raw value 
 * @param s the service
 * @param inputs the maps to store the KVP pairs 
 * @param outputs the maps to store the KVP pairs 
 * @param hInternet the HINTERNET queue to add potential requests
 * @return 0 on success, -1 on failure
 */
int xmlParseRequest(maps** pmsConf,const char* post,map** request_inputs,service* s,maps** inputs,maps** outputs,HINTERNET* hInternet){

  map* version=getMapFromMaps(*pmsConf,"main","rversion");
  int vid=getVersionId(version->value);

  xmlInitParser ();
  xmlDocPtr doc = xmlReadMemory (post, cgiContentLength, "input_request.xml", NULL, XML_PARSE_RECOVER);

  /**
   * Extract Input nodes from the XML Request.
   */
  xmlXPathObjectPtr tmpsptr =
    extractFromDoc (doc, (vid==0?"/*/*/*[local-name()='Input']":"/*/*[local-name()='Input']"));
  xmlNodeSet *tmps = tmpsptr->nodesetval;
  if(tmps==NULL || xmlParseInputs(pmsConf,s,inputs,doc,tmps,hInternet)<0){
    xmlXPathFreeObject (tmpsptr);
    xmlFreeDoc (doc);
    xmlCleanupParser ();
    return -1;
  }
  xmlXPathFreeObject (tmpsptr);

  if(vid==1){
    tmpsptr =
      extractFromDoc (doc, "/*[local-name()='Execute']");
    bool asRaw = false;
    tmps = tmpsptr->nodesetval;
    if(tmps->nodeNr > 0){
      int k = 0;
      for (k=0; k < tmps->nodeNr; k++){
        maps *tmpmaps = NULL;
        xmlNodePtr cur = tmps->nodeTab[k];
        if (cur->type == XML_ELEMENT_NODE){
          xmlChar *val = xmlGetProp (cur, BAD_CAST "mode");
          if(val!=NULL)
            addToMap(*request_inputs,"mode",(char*)val);
          else
            addToMap(*request_inputs,"mode","auto");
          xmlFree(val);
          val = xmlGetProp (cur, BAD_CAST "response");
          if(val!=NULL){
            addToMap(*request_inputs,"response",(char*)val);
            if(strncasecmp((char*)val,"raw",xmlStrlen(val))==0)
              addToMap(*request_inputs,"RawDataOutput","");
            else
              addToMap(*request_inputs,"ResponseDocument","");
          }
          else{
            addToMap(*request_inputs,"response","document");
            addToMap(*request_inputs,"ResponseDocument","");
          }
          xmlFree(val);
        }
      }
    }
    xmlXPathFreeObject (tmpsptr);
    tmpsptr =
      extractFromDoc (doc, "/*/*[local-name()='Output']");
    tmps = tmpsptr->nodesetval;
    if(tmps->nodeNr > 0){
      if(xmlParseOutputs2(pmsConf,request_inputs,outputs,doc,tmps)<0){
        xmlXPathFreeObject (tmpsptr);
        xmlFreeDoc (doc);
        xmlCleanupParser ();
        return -1;
      }
    }
  }
  else{
    // Extract ResponseDocument / RawDataOutput from the XML Request 
    tmpsptr =
      extractFromDoc (doc, "/*/*/*[local-name()='ResponseDocument']");
    bool asRaw = false;
    tmps = tmpsptr->nodesetval;
    if (tmps->nodeNr == 0){
      xmlXPathFreeObject (tmpsptr);
      tmpsptr =
        extractFromDoc (doc, "/*/*/*[local-name()='RawDataOutput']");
      tmps = tmpsptr->nodesetval;
      asRaw = true;
    }
    if(tmps->nodeNr != 0){
      if(xmlParseOutputs(pmsConf,request_inputs,outputs,doc,tmps->nodeTab[0],asRaw)<0){
        xmlXPathFreeObject (tmpsptr);
        xmlFreeDoc (doc);
        xmlCleanupParser ();
        return -1;
      }
    }
  }
  xmlXPathFreeObject (tmpsptr);
  xmlFreeDoc (doc);
  xmlCleanupParser ();
  return 1;
}

/**
 * Parse request and store information in maps.
 *
 * @param pmsConf the conf maps containing the main.cfg settings
 * @param post the string containing the XML request
 * @param request_inputs the map storing KVP raw value 
 * @param s the service
 * @param inputs the maps to store the KVP pairs 
 * @param outputs the maps to store the KVP pairs 
 * @param hInternet the HINTERNET queue to add potential requests
 * @return 0 on success, -1 on failure
 * @see kvpParseOutputs,kvpParseInputs,xmlParseRequest
 */
int parseRequest(maps** pmsConf,map** request_inputs,service* s,maps** inputs,maps** outputs,HINTERNET* hInternet){
  map *postRequest = NULL;
  postRequest = getMap (*request_inputs, "xrequest");
  if (postRequest == NULLMAP) {
    if(kvpParseOutputs(pmsConf,*request_inputs,outputs)<0){
      return -1;
    }
    if(kvpParseInputs(pmsConf,s,*request_inputs,inputs,hInternet)<0){
      return -1;
    }
  }
  else {
    //Parse XML request
    if(xmlParseRequest(pmsConf,postRequest->value,request_inputs,s,inputs,outputs,hInternet)<0){
      return -1;
    }
  }
  return 1;
}

/**
 * Ensure that each requested arguments are present in the request
 * DataInputs and ResponseDocument / RawDataOutput. Potentially run
 * http requests from the queue in parallel.
 * For optional inputs add default values defined in the ZCFG file.
 * 
 * @param pmsConf
 * @param s 
 * @param original_request
 * @param request_inputs
 * @param request_outputs
 * @param hInternet 
 * 
 * @see runHttpRequests
 */
int validateRequest(maps** pmsConf,service* s,map* original_request, maps** request_inputs,maps** request_outputs,HINTERNET* hInternet){
  if(hInternet!=NULL){
    map* errI0=NULL;
    updateStatus(*pmsConf,1,"Downloading inputs / nested processes invocation");
    runHttpRequests (pmsConf, request_inputs, hInternet,&errI0);
    if(errI0!=NULL){
      printExceptionReportResponse (pmsConf, errI0);
      InternetCloseHandle (hInternet);
      return -1;
    }
    updateStatus(*pmsConf,2,"Inputs downloaded, proceed with job status handling");
    // For execute requests that should run asynchronously, we should
    // wait for the processing to end before continuing
    maps* pmsInputs=*request_inputs;
    while(pmsInputs!=NULL){
      map* pmLength=getMap(pmsInputs->content,"length");
      int iLength=1;
      int iJobHanderCnt=0;
      if(pmLength!=NULL)
        iLength=atoi(pmLength->value);
      for(int iCnt=0;iCnt<iLength;iCnt++){
        map* pmJobStatus=NULL;
        if((pmJobStatus=getMapArray(pmsInputs->content,"require_job_handler",iCnt))!=NULL){
          handleJobStatus(*pmsConf,pmsInputs,iCnt);
          iJobHanderCnt++;
        }
      }
      pmsInputs=pmsInputs->next;
    }
    cleanupJobStatusThreads(request_inputs);
    InternetCloseHandle (hInternet);
    updateStatus(*pmsConf,3,"Inputs downloaded, nested processes execution finalized");
  }

  map* errI=NULL;
  char *dfv = addDefaultValues (request_inputs, s->inputs, *pmsConf, 0,&errI);
  maps *ptr = *request_inputs;
  while (ptr != NULL)
    {
      map *tmp0 = getMap (ptr->content, "size");
      map *tmp1 = getMap (ptr->content, "maximumMegabytes");
      if (tmp1 != NULL && tmp0 != NULL)
        {
          float i = atof (tmp0->value) / 1048576.0;
          if (i >= atoi (tmp1->value))
            {
              char tmps[1024];
              map *tmpe = createMap ("code", "FileSizeExceeded");
              snprintf (tmps, 1024,
                        _
                        ("The <%s> parameter has a size limit (%s MB) defined in the ZOO ServicesProvider configuration file, but the reference you provided exceeds this limit (%f MB)."),
                        ptr->name, tmp1->value, i);
              addToMap (tmpe, "locator", ptr->name);
              addToMap (tmpe, "text", tmps);
              printExceptionReportResponse (pmsConf, tmpe);
              freeMap (&tmpe);
              free (tmpe);
              return -1;
            }
        }
      ptr = ptr->next;
    }

  map* errO=NULL;
  char *dfv1 =
    addDefaultValues (request_outputs, s->outputs, *pmsConf, 1,&errO);

  if (strcmp (dfv1, "") != 0 || strcmp (dfv, "") != 0)
    {
      char tmps[1024];
      map *tmpe = NULL;
      if (strcmp (dfv, "") != 0)
        {
          tmpe = createMap ("code", "MissingParameterValue");
          int nb=0;
          int length=1;
          map* len=getMap(errI,"length");
          if(len!=NULL)
            length=atoi(len->value);
          for(nb=0;nb<length;nb++){
            map* errp=getMapArray(errI,"value",nb);
            snprintf (tmps, 1024,
              _
              ("The <%s> argument was not specified in DataInputs but is required according to the ZOO ServicesProvider configuration file."),
              errp->value);
            setMapArray (tmpe, "locator", nb , errp->value);
            setMapArray (tmpe, "text", nb , tmps);
            setMapArray (tmpe, "code", nb , "MissingParameterValue");
          }
        }
        if (strcmp (dfv1, "") != 0){
          int ilength=0;
          if(tmpe==NULL)
            tmpe = createMap ("code", "InvalidParameterValue");
          else{
            map* len=getMap(tmpe,"length");
            if(len!=NULL)
              ilength=atoi(len->value);
          }
          int nb=0;
          int length=1;
          map* len=getMap(errO,"length");
          if(len!=NULL)
            length=atoi(len->value);
          for(nb=0;nb<length;nb++){
            map* errp=getMapArray(errO,"value",nb);
            snprintf (tmps, 1024,
              _
              ("The <%s> argument specified as %s identifier was not recognized (not defined in the ZOO Configuration File)."),
              errp->value,
              ((getMap(original_request,"RawDataOutput")!=NULL)?"RawDataOutput":"ResponseDocument"));
            setMapArray (tmpe, "locator", nb+ilength , errp->value);
            setMapArray (tmpe, "text", nb+ilength , tmps);
            setMapArray (tmpe, "code", nb+ilength , "InvalidParameterValue");
          }
        }
      printExceptionReportResponse (pmsConf, tmpe);
      if(errI!=NULL){
        freeMap(&errI);
        free(errI);
      }
      if(errO!=NULL){
        freeMap(&errO);
        free(errO);
      }
      freeMap (&tmpe);
      free (tmpe);
      return -1;
    }
  maps *tmpReqI = *request_inputs;
  while (tmpReqI != NULL)
    {
      char name[1024];
      if (getMap (tmpReqI->content, "isFile") != NULL)
        {
          if (cgiFormFileName (tmpReqI->name, name, sizeof (name)) ==
              cgiFormSuccess)
            {
              int BufferLen = 1024;
              cgiFilePtr file;
              int targetFile;
              char *storageNameOnServer;
              char *fileNameOnServer;
              char contentType[1024];
              char buffer[1024];
              char *tmpStr = NULL;
              int size;
              int got, t;
              map *path = getMapFromMaps (*pmsConf, "main", "tmpPath");
              cgiFormFileSize (tmpReqI->name, &size);
              cgiFormFileContentType (tmpReqI->name, contentType,
                                      sizeof (contentType));
              if (cgiFormFileOpen (tmpReqI->name, &file) == cgiFormSuccess)
                {
                  t = -1;
                  while (1)
                    {
                      tmpStr = strstr (name + t + 1, "\\");
                      if (NULL == tmpStr)
                        tmpStr = strstr (name + t + 1, "/");
                      if (NULL != tmpStr)
                        t = (int) (tmpStr - name);
                      else
                        break;
                    }
                  fileNameOnServer=zStrdup(name + t + 1);

                  storageNameOnServer=(char*)malloc((strlen(path->value) + strlen(fileNameOnServer) + 2)*sizeof(char));
                  sprintf (storageNameOnServer, "%s/%s", path->value,
                           fileNameOnServer);
#ifdef DEBUG
                  fprintf (stderr, "Name on server %s\n",
                           storageNameOnServer);
                  fprintf (stderr, "fileNameOnServer: %s\n",
                           fileNameOnServer);
#endif
                  targetFile =
                    zOpen (storageNameOnServer, O_RDWR | O_CREAT | O_TRUNC,
                          S_IRWXU | S_IRGRP | S_IROTH);
                  if (targetFile < 0)
                    {
#ifdef DEBUG
                      fprintf (stderr, "could not create the new file,%s\n",
                               fileNameOnServer);
#endif
                    }
                  else
                    {
                      while (cgiFormFileRead (file, buffer, BufferLen, &got)
                             == cgiFormSuccess)
                        {
                          if (got > 0)
                            if(write (targetFile, buffer, got)<0){
                                break;
                            }
                        }
                    }
                  addToMap (tmpReqI->content, "lref", storageNameOnServer);
                  cgiFormFileClose (file);
                  zClose (targetFile);
                  free(fileNameOnServer);
                  free(storageNameOnServer);
#ifdef DEBUG
                  fprintf (stderr, "File \"%s\" has been uploaded",
                           fileNameOnServer);
#endif
                }
            }
        }
      tmpReqI = tmpReqI->next;
    }
  ensureDecodedBase64 (request_inputs);
  return 1;
}


/**
 * Verify if a parameter value is valid.
 * 
 * @param request the request map
 * @param res the error map potentially generated
 * @param toCheck the parameter to use
 * @param avalues the acceptable values (or null if testing only for presence)
 * @param mandatory verify the presence of the parameter if mandatory > 0 
 */
void checkValidValue(map* request,map** res,const char* toCheck,const char** avalues,int mandatory){
  map* lres=*res;
  map* r_inputs = getMap (request,toCheck);
  if (r_inputs == NULL){
    if(mandatory>0){
      const char *replace=_("Mandatory parameter <%s> was not specified");
      char *message=(char*)malloc((strlen(replace)+strlen(toCheck)+1)*sizeof(char));
      sprintf(message,replace,toCheck);
      if(lres==NULL){
    lres=createMap("code","MissingParameterValue");
    addToMap(lres,"text",message);
    addToMap(lres,"locator",toCheck);
      }else{
    int length=1;
    map* len=getMap(lres,"length");
    if(len!=NULL){
      length=atoi(len->value);
    }
    setMapArray(lres,"text",length,message);
    setMapArray(lres,"locator",length,toCheck);
    setMapArray(lres,"code",length,"MissingParameterValue");
      }
      free(message);
    }
  }else{
    if(avalues==NULL)
      return;
    int nb=0;
    int hasValidValue=-1;
    if(strncasecmp(toCheck,"Accept",6)==0){
      char *tmp=zStrdup(r_inputs->value);
      char *pToken,*saveptr;
      pToken=strtok_r(tmp,",",&saveptr);
      while(pToken!=NULL){
    while(avalues[nb]!=NULL){
      if(strcasecmp(avalues[nb],pToken)==0){
        hasValidValue=1;
        break;
      }
      nb++;
    }
    pToken=strtok_r(NULL,",",&saveptr);
      }
      free(tmp);
    }else{
      while(avalues[nb]!=NULL){
    if(strcasecmp(avalues[nb],r_inputs->value)==0){
      hasValidValue=1;
      break;
    }
    nb++;
      }
    }
    if(hasValidValue<0){
      const char *replace=_("The value <%s> was not recognized, %s %s the only acceptable value.");
      nb=0;
      char *vvalues=NULL;
      const char* num=_("is");
      while(avalues[nb]!=NULL){
    char *tvalues;
    if(vvalues==NULL){
      vvalues=(char*)malloc((strlen(avalues[nb])+3)*sizeof(char));
      sprintf(vvalues,"%s",avalues[nb]);
    }
    else{
      tvalues=zStrdup(vvalues);
      vvalues=(char*)realloc(vvalues,(strlen(tvalues)+strlen(avalues[nb])+3)*sizeof(char));
      sprintf(vvalues,"%s, %s",tvalues,avalues[nb]);
      free(tvalues);
      num=_("are");
    }
    nb++;
      }
      char *message=(char*)malloc((strlen(replace)+strlen(num)+strlen(vvalues)+strlen(toCheck)+1)*sizeof(char));
      sprintf(message,replace,toCheck,vvalues,num);
      const char *code="VersionNegotiationFailed";
      code="InvalidParameterValue";
      const char *locator=toCheck;
      if( strncasecmp(toCheck,"version",7)==0 ||
      strncasecmp(toCheck,"AcceptVersions",14)==0 )
        code="VersionNegotiationFailed";
      if( strncasecmp(toCheck,"request",7)==0){
        code="OperationNotSupported";
        locator=r_inputs->value;
      }
      if(lres==NULL){
        lres=createMap("code",code);
        addToMap(lres,"text",message);
        addToMap(lres,"locator",locator);
      }else{
        int length=1;
        map* len=getMap(lres,"length");
        if(len!=NULL){
          length=atoi(len->value);
        }
        setMapArray(lres,"text",length,message);
        setMapArray(lres,"locator",length,locator);
        setMapArray(lres,"code",length,code);
      }
      free(message);
      free(vvalues);
    }
  }
  if(lres!=NULL){
    *res=lres;
  }
}

/**
 * Parse cookie contained in request headers.
 *
 * @param conf the conf maps containinfg the main.cfg
 * @param cookie the 
 */
void parseCookie(maps** conf,const char* cookie){
  char* tcook=zStrdup(cookie);
  char *token, *saveptr;
  token = strtok_r (tcook, "; ", &saveptr);
  maps* res=createMaps("cookies");
  while (token != NULL){
    char *token1, *saveptr1, *name;
    int i=0;
    token1 = strtok_r (token, "=", &saveptr1);
    while (token1 != NULL){
      if(i==0){
    name=zStrdup(token1);
    i++;
      }
      else{
    if(res->content==NULL)
      res->content=createMap(name,token1);
    else
      addToMap(res->content,name,token1);
    free(name);
    name=NULL;
    i=0;
      }
      token1 = strtok_r (NULL, "=", &saveptr1);
    }
    if(name!=NULL)
      free(name);
    token = strtok_r (NULL, "; ", &saveptr);
  }
  addMapsToMaps(conf,res);
  freeMaps(&res);
  free(res);
  free(tcook);
}

/**
 * Parse all the http requests possibily attached to inputs and, add them to the
 * request queue.
 *
 * Add Reference and Order fields to the input's metadata map.
 *
 * @param conf maps containing the main configuration file
 * @param inputs maps containing all the inputs
 * @param hInternet an HTINTERNET connection
 * @return 0 in case of success
 * @see readCurrentInput
 */
int parseInputHttpRequests(maps* conf,maps* inputs, HINTERNET* hInternet){
  maps* curs=inputs;
  int iCnt=0;
  while(curs!=NULL){
    int iLen=1;
    map* len=getMap(curs->content,"length");
    char* pcaHeaders=(char *)malloc(22*sizeof(char));
    sprintf(pcaHeaders,"rb_headers_%d",iCnt);
    map* pmTmp=getMapFromMaps(conf,"lenv",pcaHeaders);
    int iHeaderCnt=0;
    if(pmTmp!=NULL && (iCnt>=MAX_REQ-1 || QUEUE_FULL(hInternet))){
      free(pcaHeaders);
      return -1;
    }
    while(pmTmp!=NULL){
      char* pcaTmpValue=zStrdup(pmTmp->value);
      hInternet->ihandle[iCnt].header =
        curl_slist_append (hInternet->ihandle[iCnt].header,pcaTmpValue);
      free(pcaTmpValue);
      free(pcaHeaders);
      pcaHeaders=(char *)malloc(33*sizeof(char));
      iHeaderCnt++;
      sprintf(pcaHeaders,"rb_headers_%d_%d",iCnt,iHeaderCnt);
      pmTmp=getMapFromMaps(conf,"lenv",pcaHeaders);
    }
    free(pcaHeaders);
    if(len!=NULL)
      iLen=atoi(len->value);
    for(int i=0;i<iLen;i++){
      map* pmHref=getMapArray(curs->content,"href",i);
      if(pmHref==NULL)
        pmHref=getMapArray(curs->content,"xlink:href",i);
      if(pmHref!=NULL){
        if(iCnt>=MAX_REQ-1 || QUEUE_FULL(hInternet))
          return -1;
        map* body=getMapArray(curs->content,"Body",i);
        if(body!=NULL){
          const char* apccTmp[2]={
            "Headers",
            "Headers_extra"
          };
          for(int iCntL=0;iCntL<2;iCntL++){
            map* pmHeaders=getMapArray(curs->content,apccTmp[iCntL],i);
            if(pmHeaders!=NULL){
              // TODO: handle multiple headers with | as separator
              hInternet->ihandle[iCnt].header =
                curl_slist_append (hInternet->ihandle[iCnt].header,pmHeaders->value);
            }
          }
          if(addRequestToQueue(&conf,hInternet,(char *) pmHref->value,false)<0)
            return -1;
          InternetOpenUrl (hInternet,
                            pmHref->value,
                            body->value,
                            strlen(body->value),
                            INTERNET_FLAG_NO_CACHE_WRITE,
                            0,
                            conf);
        }else{
          if(addRequestToQueue(&conf,hInternet,(char *) pmHref->value,true)<0)
            return -1;
        }
        char* pcaTmp=(char *)malloc(12*sizeof(char));
        sprintf(pcaTmp,"%d",iCnt+1);
        if(i>0){
          setMapArray(curs->content,"Order",i,pcaTmp);
          setMapArray(curs->content,"Reference",i,pmHref->value);
        }else{
          addToMap(curs->content,"Order",pcaTmp);
          addToMap(curs->content,"Reference",pmHref->value);
        }
        free(pcaTmp);
        iCnt++;
      }
    }
    curs=curs->next;
  }

  return 0;
}

/**
 * Returns the parent directory of the given path, allocated with malloc.
 * The caller is responsible for freeing the returned string.
 *
 * @param pccPath Full path to the file for which the parent directory is to be determined.
 * @return Malloc'ed parent directory, or NULL if the allocation fails.
 */
char *getDirName(const char *pccPath) {
  if(!pccPath || pccPath[0] == '\0')
    return zStrdup(".");
  const char *pccLastSlash = strrchr(pccPath, '/');
  if(!pccLastSlash)
    return zStrdup(".");
  if(pccLastSlash == pccPath)
    return zStrdup("/");
  return strndup(pccPath, pccLastSlash - pccPath);
}

/**
 * Searches for a sequence of bytes (needle) within a larger block of data.
 *
 * @param pccData Pointer to the start of the data block.
 * @param stDataLen Length of the data block.
 * @param pccNeedle Pointer to the sequence of bytes to search for.
 * @param stNeedleLen Length of the sequence of bytes to search for.
 * @return Pointer to the first occurrence of the sequence within the data block, or NULL if not found.
 */
static const char *findBytes(const char *pccData, size_t stDataLen,
                             const char *pccNeedle, size_t stNeedleLen) {
  if(stNeedleLen == 0)
    return pccData;
  if(stNeedleLen > stDataLen)
    return NULL;
  for(size_t stCounter = 0; stCounter <= stDataLen - stNeedleLen; stCounter++) {
    if (memcmp(pccData + stCounter, pccNeedle, stNeedleLen) == 0)
      return pccData + stCounter;
  }
  return NULL;
}

/**
 * Finds the end of the headers in a CWL multipart message.
 *
 * @param pccStart Pointer to the start of the buffer containing headers.
 * @param pccEnd Pointer to the end of the buffer.
 * @param pstSepLen Pointer to a size_t variable where the length of the separator will be stored.
 * @return Pointer to the end of the headers, or NULL if not found.
 */
static const char *findHeaderEnd(const char *pccStart, const char *pccEnd, size_t *pstSepLen) {
  size_t stLen = (size_t)(pccEnd - pccStart);
  if(pccEnd <= pccStart) return NULL;
  const char *pccCrlf = findBytes(pccStart, stLen, "\r\n\r\n", 4);
  const char *pccLf = findBytes(pccStart, stLen, "\n\n", 2);
  if(pccCrlf && (!pccLf || pccCrlf <= pccLf)) {
    *pstSepLen = 4;
    return pccCrlf;
  }
  if(pccLf) {
    *pstSepLen = 2;
    return pccLf;
  }
  return NULL;
}

/**
 * Finds the next boundary delimiter LINE in a multipart body.
 *
 * A delimiter is only accepted if it starts at the beginning of the body or
 * right after a '\n', and is followed by either "--" (closing delimiter) or
 * optional blanks and a line break. An occurrence of "--boundary" inside the
 * content of a part (or a longer boundary sharing the same prefix) is ignored.
 *
 * @param pccBody Start of the whole body (used to detect "beginning of body").
 * @param pccFrom Where to start searching.
 * @param pccEnd End of the body.
 * @param pccDelim The delimiter string ("--" + boundary).
 * @param stDelimLen Length of the delimiter string.
 * @param piIsFinal Set to 1 if the delimiter is the closing one ("--boundary--").
 * @param ppcAfterLine Set to the first byte after the delimiter line.
 * @return Pointer to the start of the delimiter line, or NULL if not found.
 */
static const char *findBoundaryLine(const char *pccBody, const char *pccFrom,
                                    const char *pccEnd, const char *pccDelim,
                                    size_t stDelimLen, int *piIsFinal,
                                    const char **ppcAfterLine) {
  const char *pccSearch = pccFrom;
  while (pccSearch < pccEnd) {
    const char *pccHit = findBytes(pccSearch, (size_t)(pccEnd - pccSearch),
                                   pccDelim, stDelimLen);
    if(!pccHit)
      return NULL;
    if(pccHit == pccBody || pccHit[-1] == '\n') {
      const char *pccQ = pccHit + stDelimLen;
      int iFinal = 0;
      if(pccEnd - pccQ >= 2 && pccQ[0] == '-' && pccQ[1] == '-') {
        iFinal = 1;
        pccQ += 2;
      }
      while (pccQ < pccEnd && (*pccQ == ' ' || *pccQ == '\t'))
        pccQ++;

      if(pccQ == pccEnd && iFinal) {
        *piIsFinal = 1;
        *ppcAfterLine = pccQ;
        return pccHit;
      }
      if(pccEnd - pccQ >= 2 && pccQ[0] == '\r' && pccQ[1] == '\n') {
        *piIsFinal = iFinal;
        *ppcAfterLine = pccQ + 2;
        return pccHit;
      }
      if(pccQ < pccEnd && pccQ[0] == '\n') {
        *piIsFinal = iFinal;
        *ppcAfterLine = pccQ + 1;
        return pccHit;
      }
    }
    pccSearch = pccHit + 1; // false positive: keep searching after this hit
  }
  return NULL;
}

/**
 * Splits a header line into its field and value components.
 * On CWL_OK, both outputs are either malloc'ed (to be freed by the caller) or
 * both NULL when the line is a folded continuation line, which is ignored.
 *
 * @param pccLine Pointer to the start of the header line.
 * @param stLen Length of the header line.
 * @param ppcField Receives the field name.
 * @param ppcValue Receives the field value.
 * @return CWL_OK, CWL_ERR_INVALID (no colon on a non-continuation line) or CWL_ERR_NOMEM.
 */
static cwlStatus splitHeaderLine(const char *pccLine, size_t stLen, char **ppcField, char **ppcValue) {
  *ppcField = NULL;
  *ppcValue = NULL;

  const char *pccColon = (const char*) memchr(pccLine, ':', stLen);
  if(!pccColon) {
    // Header folding is not supported: a continuation line is ignored,
    // anything else without a colon is malformed.
    return (pccLine[0] == ' ' || pccLine[0] == '\t') ? CWL_OK : CWL_ERR_INVALID;
  }

  size_t stFieldLen = pccColon - pccLine;
  *ppcField = strndup(pccLine, stFieldLen);
  if(!*ppcField)
    return CWL_ERR_NOMEM;

  const char *pccValue = pccColon + 1;
  size_t stVLen = stLen - stFieldLen - 1;
  while (stVLen > 0 && (*pccValue == ' ' || *pccValue == '\t')) {
    pccValue++;
    stVLen--;
  }
  while (stVLen > 0 && (pccValue[stVLen-1] == '\r'))
    stVLen--;

  *ppcValue = strndup(pccValue, stVLen);
  if(!*ppcValue) {
    free(*ppcField);
    *ppcField = NULL;
    return CWL_ERR_NOMEM;
  }
  return CWL_OK;
}

/**
 * Strips angle brackets from a string if they exist.
 *
 * @param pccInput The input string.
 * @return A newly allocated string without angle brackets, or NULL if the
 *         input is NULL or the allocation fails.
 */
static char *stripAngleBrackets(const char *pccInput) {
  if(!pccInput) return NULL;
  size_t stLen = strlen(pccInput);
  if(stLen >= 2 && pccInput[0] == '<' && pccInput[stLen-1] == '>')
    return strndup(pccInput + 1, stLen - 2);
  return zStrdup(pccInput);
}

/**
 * Frees the strings owned by the parts. 'data' is NOT freed: it points into
 * the body buffer provided by the caller.
 *
 * @param pcpParts Array of parts.
 * @param iNbParts Number of valid entries in the array.
 */
static void freeCwlParts(cwlPart *pcpParts, int iNbParts) {
  for(int iCnt = 0; iCnt < iNbParts; iCnt++) {
    free(pcpParts[iCnt].contentId);
    free(pcpParts[iCnt].contentLocation);
    free(pcpParts[iCnt].contentType);
    pcpParts[iCnt].contentId = NULL;
    pcpParts[iCnt].contentLocation = NULL;
    pcpParts[iCnt].contentType = NULL;
  }
}

/**
 * Parses the headers of a multipart part and fills the corresponding fields in
 * the cwlPart structure. A repeated Content-ID, Content-Location or
 * Content-Type header is rejected (ambiguous), and an allocation failure is
 * reported instead of silently dropping the header.
 *
 * @param pccHeaderBlock Pointer to the start of the header block.
 * @param stLen Length of the header block.
 * @param pcpPart Pointer to the cwlPart structure to be filled with the parsed headers.
 * @return CWL_OK, CWL_ERR_INVALID or CWL_ERR_NOMEM. On error, the strings
 *         already stored in pcpPart stay owned by it (freed by freeCwlParts).
 */
static cwlStatus parsePartHeaders(const char *pccHeaderBlock, size_t stLen, cwlPart *pcpPart) {
  const char *pccLineStart = pccHeaderBlock;
  const char *pccEnd = pccHeaderBlock + stLen;

  while (pccLineStart < pccEnd) {
    const char *pccLineEnd = (const char*) memchr(pccLineStart, '\n', pccEnd - pccLineStart);
    if(!pccLineEnd)
      pccLineEnd = pccEnd;

    size_t stLineLen = pccLineEnd - pccLineStart;
    if(stLineLen > 0 && pccLineStart[stLineLen-1] == '\r')
      stLineLen--; // CRLF

    if(stLineLen > 0) {
      char *pcField = NULL, *pcValue = NULL;
      cwlStatus eSt = splitHeaderLine(pccLineStart, stLineLen, &pcField, &pcValue);
      if(eSt != CWL_OK)
        return eSt;

      if(pcField && pcValue) {
        char **ppcTarget = NULL;
        if(strcasecmp(pcField, "Content-ID") == 0) {
          char *pcClean = stripAngleBrackets(pcValue);
          if(!pcClean) {
            free(pcField);
            free(pcValue);
            return CWL_ERR_NOMEM;
          }
          free(pcValue);
          pcValue = pcClean;
          ppcTarget = &pcpPart->contentId;
        } else if(strcasecmp(pcField, "Content-Location") == 0) {
          ppcTarget = &pcpPart->contentLocation;
        } else if(strcasecmp(pcField, "Content-Type") == 0) {
          ppcTarget = &pcpPart->contentType;
        }

        if(ppcTarget) {
          if(*ppcTarget) {           // repeated header
            free(pcField);
            free(pcValue);
            return CWL_ERR_INVALID;
          }
          *ppcTarget = pcValue;       // ownership transferred
          pcValue = NULL;
        }
      }
      free(pcField);
      free(pcValue);
    }

    pccLineStart = pccLineEnd + 1;
  }
  return CWL_OK;
}

/**
 * Splits a multipart/related body into its constituent parts.
 *
 * Delimiters are only recognized as full lines; the closing delimiter
 * ("--boundary--") is required; more than iMaxParts parts is an error (no
 * silent truncation). On failure, everything allocated here is released.
 *
 * @param pccBody Pointer to the start of the body.
 * @param stBodyLen Length of the body.
 * @param pccBoundary Boundary string used to separate parts.
 * @param pcpParts Array of cwlPart structures to be filled.
 * @param iMaxParts Maximum number of parts that can be stored in the parts array.
 * @param piNbParts Pointer to an integer where the number of parts found will be stored (0 on failure).
 * @return CWL_OK, CWL_ERR_INVALID or CWL_ERR_NOMEM.
 */
cwlStatus splitMultipartRelated(const char *pccBody, size_t stBodyLen, const char *pccBoundary,
                                cwlPart pcpParts[], int iMaxParts, int *piNbParts) {
  char acDelim[CWL_MAX_BOUNDARY_LEN + 8];   // "--" + boundary + NUL
  const char *pccEnd = pccBody + stBodyLen;
  const char *pccCursor = NULL, *pccNext = NULL, *pccAfter = NULL;
  const char *pccHeaderEnd = NULL, *pccDataStart = NULL, *pccDataEnd = NULL;
  size_t stSepLen = 0, stBoundaryLen = 0;
  int iIsFinal = 0, iCount = 0, iClosed = 0, iDelimLen = 0;
  cwlStatus eRes = CWL_ERR_INVALID, eSt = CWL_OK;

  *piNbParts = 0;

  stBoundaryLen = strlen(pccBoundary);
  if(stBoundaryLen == 0 || stBoundaryLen > CWL_MAX_BOUNDARY_LEN)
    return CWL_ERR_INVALID;
  iDelimLen = snprintf(acDelim, sizeof(acDelim), "--%s", pccBoundary);

  // First delimiter, an empty multipart is invalid
  if(!findBoundaryLine(pccBody, pccBody, pccEnd, acDelim, iDelimLen, &iIsFinal, &pccCursor)
      || iIsFinal)
    return CWL_ERR_INVALID;

  while (!iClosed) {
    // Check if we have exceeded the maximum allowed parts
    if(iCount >= iMaxParts) {
      eRes = CWL_ERR_INVALID;
      goto fail;
    }

    pccNext = findBoundaryLine(pccBody, pccCursor, pccEnd, acDelim, iDelimLen,
                               &iIsFinal, &pccAfter);
    // Multipart not properly closed
    if(!pccNext) {
      eRes = CWL_ERR_INVALID;
      goto fail;
    }

    pccHeaderEnd = findHeaderEnd(pccCursor, pccNext, &stSepLen);
    if(!pccHeaderEnd || (size_t)(pccHeaderEnd - pccCursor) > CWL_MAX_HEADER_BLOCK) {
      eRes = CWL_ERR_INVALID;
      goto fail;
    }

    memset(&pcpParts[iCount], 0, sizeof(cwlPart));
    eSt = parsePartHeaders(pccCursor, pccHeaderEnd - pccCursor, &pcpParts[iCount]);
    iCount++;
    if(eSt != CWL_OK) {
      eRes = eSt;
      goto fail;
    }

    pccDataStart = pccHeaderEnd + stSepLen;
    pccDataEnd = pccNext;
    // The line break preceding the delimiter belongs to the delimiter
    if(pccDataEnd > pccDataStart && pccDataEnd[-1] == '\n') pccDataEnd--;
    if(pccDataEnd > pccDataStart && pccDataEnd[-1] == '\r') pccDataEnd--;

    pcpParts[iCount-1].data = pccDataStart;
    pcpParts[iCount-1].len = pccDataEnd - pccDataStart;

    iClosed = iIsFinal;
    pccCursor = pccAfter;
  }

  *piNbParts = iCount;
  return CWL_OK;

fail:
  freeCwlParts(pcpParts, iCount);
  *piNbParts = 0;
  return eRes;
}

/**
 * Sanitize a relative file path.
 *
 * @param pccRawName The raw relative file path to sanitize.
 * @param ppcOut Receives a newly allocated "clean" relative path on CWL_OK, NULL otherwise.
 * @return CWL_OK, CWL_ERR_INVALID (dangerous or invalid path) or CWL_ERR_NOMEM.
 */
cwlStatus sanitizeRelativePath(const char *pccRawName, char **ppcOut) {
  *ppcOut = NULL;
  if(!pccRawName || pccRawName[0] == '\0')
    return CWL_ERR_INVALID;

  size_t stLen = strlen(pccRawName);

  if(pccRawName[0] == '/' || pccRawName[0] == '\\')
    return CWL_ERR_INVALID;
  if(stLen >= 2 && pccRawName[1] == ':')
    return CWL_ERR_INVALID;

  if(findBytes(pccRawName, stLen, "://", 3) || strncasecmp(pccRawName, "cid:", 4) == 0)
    return CWL_ERR_INVALID;

  char *pcWork = zStrdup(pccRawName);
  if(!pcWork)
    return CWL_ERR_NOMEM;
  for(char *pcP = pcWork; *pcP; pcP++) if(*pcP == '\\') *pcP = '/';

  // The result can never be longer than the input
  char *pcResult = (char*) malloc(strlen(pcWork) + 1);
  if(!pcResult) {
    free(pcWork);
    return CWL_ERR_NOMEM;
  }
  pcResult[0] = '\0';

  size_t stPos = 0;
  char *pcSaveptr = NULL;
  char *pcSegment = strtok_r(pcWork, "/", &pcSaveptr);

  while (pcSegment) {
    if(strcmp(pcSegment, "..") == 0) {
      free(pcWork);
      free(pcResult);
      return CWL_ERR_INVALID;
    }
    if(strcmp(pcSegment, ".") == 0 || pcSegment[0] == '\0') {
      pcSegment = strtok_r(NULL, "/", &pcSaveptr);
      continue;
    }
    for (char *pcC = pcSegment; *pcC; pcC++) {
      if((unsigned char)*pcC < 0x20 || (unsigned char)*pcC == 0x7f) {
        free(pcWork);
        free(pcResult);
        return CWL_ERR_INVALID;
      }
    }
    if(stPos > 0)
      pcResult[stPos++] = '/';
    size_t stSegLen = strlen(pcSegment);
    memcpy(pcResult + stPos, pcSegment, stSegLen);
    stPos += stSegLen;
    pcResult[stPos] = '\0';
    pcSegment = strtok_r(NULL, "/", &pcSaveptr);
  }
  free(pcWork);

  if(stPos == 0) {
    free(pcResult);
    return CWL_ERR_INVALID;
  }

  if(stPos < 5 ||
      (strcasecmp(pcResult + stPos - 4, ".cwl") != 0 &&
       strcasecmp(pcResult + stPos - 5, ".yaml") != 0 &&
       strcasecmp(pcResult + stPos - 4, ".yml") != 0)) {
    free(pcResult);
    return CWL_ERR_INVALID;
  }

  *ppcOut = pcResult;
  return CWL_OK;
}

/**
 * Verify that the parent directory of fullPath resolves under workDir.
 * The final file component is NOT checked here: it is created with
 * O_CREAT | O_EXCL | O_NOFOLLOW by the caller, which refuses an existing
 * file or a symlink.
 *
 * @param pccWorkDir The base directory to check against.
 * @param pccFullPath The full path to check.
 * @return 1 if the parent of fullPath is under workDir, 0 otherwise.
 */
int pathStaysUnderWorkDir(const char *pccWorkDir, const char *pccFullPath) {
  char acResolvedWork[PATH_MAX];
  if(!realpath(pccWorkDir, acResolvedWork))
    return 0;

  char *pcParentDir = getDirName(pccFullPath);
  if(!pcParentDir) return 0;
  char acResolvedParent[PATH_MAX];
  int iOk = realpath(pcParentDir, acResolvedParent) != NULL;
  free(pcParentDir);
  if(!iOk)
    return 0;

  size_t wlen = strlen(acResolvedWork);
  return strncmp(acResolvedWork, acResolvedParent, wlen) == 0 &&
         (acResolvedParent[wlen] == '/' || acResolvedParent[wlen] == '\0');
}

/**
 * Creates one directory; an already existing path is accepted ONLY if it is
 * a real directory (not a file, not a symlink).
 */
static int mkdirOne(const char *pccPath) {
  if(zMkdir(pccPath) == 0)
    return 0;
  if(errno != EEXIST)
    return -1;
  struct stat st;
  return (lstat(pccPath, &st) == 0 && S_ISDIR(st.st_mode)) ? 0 : -1;
}

/**
 * Recursively create the specified directory and all its missing parent directories.
 * Equivalent to "mkdir -p".
 *
 * @param pccPath The path of the directory to create.
 * @return 0 on success (or if the directory already exists), -1 on failure.
 */
int mkdirRecursive(const char *pccPath) {
  if(!pccPath || pccPath[0] == '\0')
    return -1;

  char *pcCopy = zStrdup(pccPath);
  if(!pcCopy)
    return -1;
  size_t stLen = strlen(pcCopy);
  // remove a trailing '/' to avoid an empty segment
  if(stLen > 1 && pcCopy[stLen - 1] == '/')
    pcCopy[stLen - 1] = '\0';

  for (char *pcP = pcCopy + 1; *pcP; pcP++) {
    if(*pcP == '/') {
      *pcP = '\0';
      if(mkdirOne(pcCopy) != 0) {
        free(pcCopy);
        return -1;
      }
      *pcP = '/';
    }
  }

  int iRc = mkdirOne(pcCopy);
  free(pcCopy);
  return iRc;
}

/**
 * Recursively create the parent directory of the specified file path (without creating the file itself).
 *
 * @param pccFilePath The path of the file whose parent directory is to be created.
 * @return 0 on success (or if the parent directory already exists), -1 on failure.
 */
int mkdirRecursiveForFile(const char *pccFilePath) {
  if(!pccFilePath)
    return -1;

  char *pcDir = getDirName(pccFilePath);
  if(!pcDir)
    return -1;
  int iRc = mkdirRecursive(pcDir);
  free(pcDir);
  return iRc;
}

/**
 * Recursively remove the specified file or directory.
 * If the path is a directory, all its contents are removed as well.
 *
 * @param pccPath The path to remove.
 * @return 0 on success, -1 on failure.
 */
static int removeRecursive(const char *pccPath) {
  struct stat st;
  if(lstat(pccPath, &st) != 0) {
    return (errno == ENOENT) ? 0 : -1;
  }

  if(S_ISLNK(st.st_mode)) {
    // Never follow a symlink: we remove the link itself,
    // never its target (security -> avoid leaving the workDir)
    return zUnlink(pccPath);
  }

  if(S_ISDIR(st.st_mode)) {
    DIR *pdDir = opendir(pccPath);
    if(!pdDir)
      return -1;

    struct dirent *psdEntry;
    int iRc = 0;
    while ((psdEntry = readdir(pdDir)) != NULL) {
      if(strcmp(psdEntry->d_name, ".") == 0 || strcmp(psdEntry->d_name, "..") == 0)
        continue;

      char acChildPath[PATH_MAX];
      int iN = snprintf(acChildPath, sizeof(acChildPath), "%s/%s", pccPath, psdEntry->d_name);
      if(iN < 0 || iN >= (int)sizeof(acChildPath)) { iRc = -1; continue; }

      if(removeRecursive(acChildPath) != 0) {
        ZOO_WARNING("cleanupWorkDir: failed to remove %s: %s",
                    acChildPath, strerror(errno));
        iRc = -1; // keep cleaning the rest anyway
      }
    }
    closedir(pdDir);

    if(rmdir(pccPath) != 0) iRc = -1;
    return iRc;
  }

  return zUnlink(pccPath);
}

/**
 * Clean up the specified work directory by recursively removing all its contents.
 *
 * @param pccWorkDir The path to the work directory to clean up.
 * @return 0 on success, -1 on failure.
 */
int cleanupWorkDir(const char *pccWorkDir) {
  if(!pccWorkDir || pccWorkDir[0] == '\0')
    return -1;
  return removeRecursive(pccWorkDir) == 0 ? 0 : -1;
}

/**
 * Create the work directory of a multipart deployment with mkdtemp(): the
 * directory is guaranteed to be new and owned by this request (mode 0700), so
 * it is always safe to remove it on error.
 *
 * @param pmsConf The configuration maps ("main"/"tmpPath", default "/tmp").
 * @return A malloc'ed path of the created directory, or NULL on error.
 */
char *createExclusiveWorkDir(maps *pmsConf) {
  map *pmTmpPath = getMapFromMaps(pmsConf, "main", "tmpPath");
  const char *pccBase = (pmTmpPath != NULL) ? pmTmpPath->value : "/tmp";

  if(mkdirRecursive(pccBase) != 0)
    return NULL;

  size_t stNeeded = strlen(pccBase) + strlen("/cwl_deploy_XXXXXX") + 1;
  char *pcTemplate = (char*) malloc(stNeeded);
  if(!pcTemplate)
    return NULL;
  snprintf(pcTemplate, stNeeded, "%s/cwl_deploy_XXXXXX", pccBase);

  if(mkdtemp(pcTemplate) == NULL) {
    free(pcTemplate);
    return NULL;
  }
  return pcTemplate;
}

/**
 * Extract the value of a parameter from a header such as
 * 'multipart/related; boundary="a;b"; start="<main@cwl>"'.
 *
 * Handles unquoted values, quoted values containing ';' and backslash-escaped
 * characters inside quoted values. The parameter name is matched exactly
 * (case-insensitively). Angle brackets are NOT removed here.
 *
 * @param pccContentType The content type header string.
 * @param pccParamName The name of the parameter to extract.
 * @return A malloc'ed string with the unquoted value, or NULL if the parameter
 *         is absent, empty, malformed or if the allocation fails.
 */
char *extractMimeParam(const char *pccContentType, const char *pccParamName) {
  if(!pccContentType || !pccParamName)
    return NULL;

  size_t stNameLen = strlen(pccParamName);
  const char *pccCur = strchr(pccContentType, ';');

  while (pccCur && *pccCur == ';') {
    pccCur++;
    while (*pccCur == ' ' || *pccCur == '\t')
      pccCur++;

    const char *pccNameStart = pccCur;
    while (*pccCur && *pccCur != '=' && *pccCur != ';')
      pccCur++;
    if(*pccCur != '=')
      continue;                        // parameter without value (pccCur is on ';' or at the end)

    const char *pccNameEnd = pccCur;
    while (pccNameEnd > pccNameStart && (pccNameEnd[-1] == ' ' || pccNameEnd[-1] == '\t'))
      pccNameEnd--;
    int iMatch = ((size_t)(pccNameEnd - pccNameStart) == stNameLen &&
                  strncasecmp(pccNameStart, pccParamName, stNameLen) == 0);

    pccCur++;                          // skip '='
    while (*pccCur == ' ' || *pccCur == '\t')
      pccCur++;

    if(*pccCur == '"') {
      pccCur++;
      char *pcBuf = NULL;
      size_t stPos = 0;
      if(iMatch) {
        pcBuf = (char*) malloc(strlen(pccCur) + 1);
        if(!pcBuf)
          return NULL;
      }
      while (*pccCur && *pccCur != '"') {
        if(*pccCur == '\\' && pccCur[1] != '\0')
          pccCur++;                    // quoted-pair: keep the escaped character
        if(pcBuf)
          pcBuf[stPos++] = *pccCur;
        pccCur++;
      }
      if(*pccCur != '"') {            // unterminated quoted string
        free(pcBuf);
        return NULL;
      }
      pccCur++;
      if(iMatch) {
        if(stPos == 0) {
          free(pcBuf);
          return NULL;
        }
        pcBuf[stPos] = '\0';
        return pcBuf;
      }
    } else {
      const char *pccValStart = pccCur;
      while (*pccCur && *pccCur != ';' && *pccCur != ' ' && *pccCur != '\t' &&
             *pccCur != '\r' && *pccCur != '\n')
        pccCur++;
      if(iMatch) {
        if(pccCur == pccValStart)
          return NULL;
        return strndup(pccValStart, pccCur - pccValStart);
      }
    }
    while (*pccCur && *pccCur != ';')  // skip to the next parameter
      pccCur++;
  }
  return NULL;
}

/**
 * Raise an OGC "InvalidParameterValue" exception and return -1.
 *
 * @param pmsConf The configuration maps.
 * @param pccMessage The error message.
 * @return Always returns -1.
 */
int handleInvalidParameterValue(maps *pmsConf, const char *pccMessage) {
  errorException(&pmsConf, pccMessage, "InvalidParameterValue", NULL);
  return -1;
}

/**
 * Raise an OGC "NoApplicableCode" exception (server-side failure: disk full,
 * out of memory, ...) and return -1.
 *
 * @param pmsConf The configuration maps.
 * @param pccMessage The error message.
 * @return Always returns -1.
 */
int handleInternalError(maps *pmsConf, const char *pccMessage) {
  errorException(&pmsConf, pccMessage, "NoApplicableCode", NULL);
  return -1;
}

/**
 * Write the whole buffer to a file descriptor, handling partial writes and EINTR.
 * Uses write(2) directly, so FCGI's stdio wrappers are not involved.
 *
 * @return 0 on success, -1 on error.
 */
static int writeAll(int iFd, const char *pccData, size_t stLen) {
  while (stLen > 0) {
    ssize_t sstN = write(iFd, pccData, stLen);
    if(sstN < 0) {
      if(errno == EINTR)
        continue;
      return -1;
    }
    if(sstN == 0)
      return -1;
    pccData += sstN;
    stLen -= (size_t) sstN;
  }
  return 0;
}

/* Records the error kind/message and jumps to the single exit point. */
#define CWL_FAIL(kind, msg) do { iErrKind = (kind); pccErrMsg = (msg); goto cleanup; } while (0)

/**
 * Handle the deployment of a CWL multipart request.
 *
 * Writes every part under an exclusively created work directory and publishes
 * the "cwl-parts" map and "main"/"workDir" in the configuration only once
 * everything has been written successfully. Every error path goes through a
 * single cleanup block.
 *
 * Root document contract (RFC 2387):
 *  - if start= is given, it is compared, after removing the optional angle
 *    brackets, with the Content-ID of each part (exact match, no "cid:"
 *    handling): start="<main@cwl>" selects the part whose header is
 *    "Content-ID: <main@cwl>". It must match exactly one part, otherwise the
 *    request is rejected;
 *  - if start= is absent, the root is the FIRST part.
 *
 * Published in "cwl-parts": name (raw start value, "" if absent), path[i] and
 * file[i] for each part, main (relative name of the root) and mainPath
 * (absolute path of the root). Two parts resolving to the same path, or
 * sharing the same Content-ID, are rejected.
 *
 * @param pmsConf The configuration maps.
 * @param pccBody The body of the multipart request.
 * @param stBodyLen The length of the body.
 * @param pccBoundary The boundary string for the multipart request.
 * @param pccStartId The start parameter value (may be NULL).
 * @return 0 on success, -1 on failure (an OGC exception has been raised).
 */
int handleCwlMultipartDeploy(maps *pmsConf, const char *pccBody, size_t stBodyLen,
                             const char *pccBoundary, const char *pccStartId) {
  cwlPart acpParts[CWL_MAX_PARTS];
  char *apcNames[CWL_MAX_PARTS];     // sanitized relative names, one per part
  int iNbParts = 0, iRet = -1, iErrKind = 0, iFd = -1, iMainIdx = -1;
  int i, j, iN, iErr, iIsRoot;
  cwlStatus eSt;
  const char *pccErrMsg = NULL;
  char *pcWorkDir = NULL, *pcCleanStartId = NULL;
  maps *pmsCwlParts = NULL;
  char acFullPath[PATH_MAX];
  char acMainPath[PATH_MAX];

  memset(apcNames, 0, sizeof(apcNames));
  if(!pccBody || !pccBoundary || pccBoundary[0] == '\0')
    CWL_FAIL(1, "Missing multipart body or boundary");
  if(stBodyLen > CWL_MAX_BODY_SIZE)
    CWL_FAIL(1, "Multipart body too large");

  eSt = splitMultipartRelated(pccBody, stBodyLen, pccBoundary, acpParts,
                              CWL_MAX_PARTS, &iNbParts);
  if(eSt == CWL_ERR_NOMEM)
    CWL_FAIL(2, "Out of memory");
  if(eSt != CWL_OK)
    CWL_FAIL(1, "Malformed multipart/related body");

  pcWorkDir = createExclusiveWorkDir(pmsConf);
  if(!pcWorkDir)
    CWL_FAIL(2, "Unable to create the work directory");
  if(pccStartId) {
    pcCleanStartId = stripAngleBrackets(pccStartId);
    if(!pcCleanStartId)
      CWL_FAIL(2, "Out of memory");
  }

  pmsCwlParts = createMaps("cwl-parts");
  if(!pmsCwlParts)
    CWL_FAIL(2, "Out of memory");
  pmsCwlParts->content = createMap("name", pccStartId ? pccStartId : "");
  if(!pmsCwlParts->content)
    CWL_FAIL(2, "Out of memory");

  for(i = 0; i < iNbParts; i++) {
    const char *pccRawName = acpParts[i].contentLocation ? acpParts[i].contentLocation
                                                         : acpParts[i].contentId;
    eSt = sanitizeRelativePath(pccRawName, &apcNames[i]);
    if(eSt == CWL_ERR_NOMEM)
      CWL_FAIL(2, "Out of memory");
    if(eSt != CWL_OK)
      CWL_FAIL(1, "Unsafe or missing part name/location");

    // Reject duplicates: same normalized path or same Content-ID
    for (j = 0; j < i; j++) {
      if(strcmp(apcNames[j], apcNames[i]) == 0)
        CWL_FAIL(1, "Two parts resolve to the same path");
      if(acpParts[i].contentId && acpParts[j].contentId &&
          strcmp(acpParts[i].contentId, acpParts[j].contentId) == 0)
        CWL_FAIL(1, "Duplicate Content-ID");
    }

    iN = snprintf(acFullPath, sizeof(acFullPath), "%s/%s", pcWorkDir, apcNames[i]);
    if(iN < 0 || (size_t)iN >= sizeof(acFullPath))
      CWL_FAIL(1, "Part path too long");

    if(mkdirRecursiveForFile(acFullPath) != 0)
      CWL_FAIL(2, "Unable to create the directory for a part");

    if(!pathStaysUnderWorkDir(pcWorkDir, acFullPath))
      CWL_FAIL(1, "Path traversal detected");

    // Exclusive creation: refuses an existing file and any symlink on the last component
    iFd = zOpen(acFullPath, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0640);
    if(iFd < 0) {
      iErr = errno;
      if(iErr == EEXIST)
        CWL_FAIL(1, "A part path already exists or conflicts with another part");
      CWL_FAIL(2, "Unable to create a part file");
    }

    if(writeAll(iFd, acpParts[i].data, acpParts[i].len) != 0)
      CWL_FAIL(2, "Write error while saving a part (disk full?)");

    iN = zClose(iFd);
    iFd = -1;
    if(iN != 0)
      CWL_FAIL(2, "Error while closing a part file");

    iIsRoot = pcCleanStartId
                ? (acpParts[i].contentId && strcmp(acpParts[i].contentId, pcCleanStartId) == 0)
                : (i == 0);
    if(iIsRoot)
      iMainIdx = i;

    ZOO_DEBUG("Processed part: %s (safe name: %s)", acFullPath, apcNames[i]);
    setMapArray(pmsCwlParts->content, "path", i, acFullPath);
    setMapArray(pmsCwlParts->content, "file", i, apcNames[i]);
  }

  if(iMainIdx < 0)
    CWL_FAIL(1, "start= does not match the Content-ID of any part");

  iN = snprintf(acMainPath, sizeof(acMainPath), "%s/%s", pcWorkDir, apcNames[iMainIdx]);
  if(iN < 0 || (size_t)iN >= sizeof(acMainPath))
    CWL_FAIL(1, "Main document path too long");
  addToMap(pmsCwlParts->content, "main", apcNames[iMainIdx]);
  addToMap(pmsCwlParts->content, "mainPath", acMainPath);

  addMapsToMaps(&pmsConf, pmsCwlParts);
  setMapInMaps(pmsConf, "main", "workDir", pcWorkDir);
  iRet = 0;

cleanup:
  if(iFd >= 0)
    close(iFd);
  for (j = 0; j < CWL_MAX_PARTS; j++)
    free(apcNames[j]);
  if(pmsCwlParts) {
    freeMaps(&pmsCwlParts);
    free(pmsCwlParts);
  }
  free(pcCleanStartId);
  freeCwlParts(acpParts, iNbParts);
  if(iRet != 0) {
    // pcWorkDir is only set once mkdtemp() succeeded: the directory is ours
    if(pcWorkDir && cleanupWorkDir(pcWorkDir) != 0)
      ZOO_WARNING("Unable to fully remove the work directory %s", pcWorkDir);
    if(iErrKind == 1)
      handleInvalidParameterValue(pmsConf, pccErrMsg);
    else if(iErrKind == 2)
      handleInternalError(pmsConf, pccErrMsg);
  }
  free(pcWorkDir);
  return iRet;
}
#undef CWL_FAIL