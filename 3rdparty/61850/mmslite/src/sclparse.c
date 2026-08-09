/************************************************************************/
/* SISCO SOFTWARE MODULE HEADER *****************************************/
/************************************************************************/
/*   (c) Copyright Systems Integration Specialists Company, Inc.,       */
/*	2004-2005, All Rights Reserved					*/
/*                                                                      */
/* MODULE NAME : sclparse.c                                             */
/* PRODUCT(S)  :                                                        */
/*                                                                      */
/* MODULE DESCRIPTION : This routine parses XML files conforming to the */
/*                      SCL object model.			        */
/*                                                                      */
/* GLOBAL FUNCTIONS DEFINED IN THIS MODULE :                            */
/*                                                                      */
/* MODIFICATION LOG :                                                   */
/*  Date     Who   Rev          Comments                                */
/* --------  ---  ------   -------------------------------------------  */
/* 07/25/05  JRB    11     Make nameStructure optional, default=IEDName.*/
/* 06/24/05  JRB    10     Call sx_parseExx_mt (faster).		*/
/*			   Chg "ord" from unsigned to signed value.	*/
/* 05/17/05  DWL    09     Use sx_push instead of SX_PUSH, and force	*/
/*			   user code to call sx_pop.  Eliminated some	*/
/*			   unnecessary debug logging.			*/
/* 05/17/05  JRB    08     Avoid allocating struct in scl_parse.	*/
/* 02/15/05  JRB    07     Save iedName in scl_info.			*/
/*			   Parse Header & save in scl_info.		*/
/*			   Fix some log messages.			*/
/* 12/07/04  JRB    06     Del unneeded memsets after callocs.		*/
/* 08/23/04  JRB    05     Ret err if iedName or accessPoint.. not found*/
/* 08/06/04  JRB    04     Del "sclparse.h", use "scl.h".		*/
/* 07/23/04  JRB    03     Del unused static functions.			*/
/* 07/15/04  DWL    02     Added LogControl & GSEControl elements	*/
/*			   Handle LN and LN0 differently.		*/
/* 06/10/04  DWL    01     Created					*/
/************************************************************************/

#include "glbtypes.h"
#include "sysincs.h"
#include "mem_chk.h"
#include "sx_defs.h"
#include "sx_log.h"
#include "str_util.h"
#include "slog.h"
#include "scl.h"	/* SCL file processing structs & functions	*/
#include "mvl_uca.h"

/************************************************************************/
/* For debug version, use a static pointer to avoid duplication of      */
/* __FILE__ strings.                                                    */

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = __FILE__;
#endif

#define SCL_ATTR_OPTIONAL 	0	/* attribute is optional	*/
#define SCL_ATTR_REQUIRED 	1	/* attribute is required	*/

/************************************************************************/
/* Using one common control block for LOG and REPORT control blocks	*/
typedef struct control_block
  {
  /* Common to all control blocks */
  ST_CHAR name[MAX_IDENT_LEN];
  ST_CHAR desc[MAX_IDENT_LEN];
  ST_UINT intgPd;
  ST_CHAR datSet[MAX_IDENT_LEN];
  ST_UCHAR TrgOps[1];
    
  /* Report control block only */
  ST_BOOLEAN buffered;
  ST_UINT bufTime;
  ST_CHAR rptID[MAX_IDENT_LEN];
  ST_UCHAR OptFlds[2];
  ST_UINT confRev;

  /* Log control block only */
  ST_CHAR logName[MAX_IDENT_LEN];
  ST_BOOLEAN logEna;
  ST_BOOLEAN reasonCode;
  } CONTROL_BLOCK;

typedef struct dai_control
  {
  ST_CHAR flatName[MAX_FLAT_LEN + 2];/* Created by concatenating values */
				     /* from DOI, SDI, and DAI elements */
				     /* 2 extra chars to check for	*/
				     /* string accuracy.		*/
  ST_CHAR daiVal[MAX_IDENT_LEN];     /* Needed for DAI creation	 	*/
  ST_CHAR sAddr[MAX_IDENT_LEN];      /* Needed for DAI creation	 	*/
  ST_CHAR valKind[MAX_IDENT_LEN];    /* Needed for DAI creation	 	*/
  } DAI_CONTROL;

typedef struct scl_dec_ctrl
  {
  ST_CHAR *iedName;
  ST_CHAR *accessPointName;
  ST_BOOLEAN accessPointFound;	/* SD_TRUE if IED and AccessPoint found	*/
  ST_BOOLEAN iedNameMatched;	
  ST_BOOLEAN accessPointMatched;
  SCL_INFO *sclInfo;
  CONTROL_BLOCK *cb;	/* Used in scl_rcb_add, scl_lcb_add 		*/
  DAI_CONTROL *dc;	/* Used in scl_dai_add				*/
  ST_INT sint;		/* To save "signed" int value for later use.	*/
  ST_UINT num;		/* To save "unsigned" int value for later use.	*/
  } SCL_DEC_CTRL;

/************************************************************************/
static ST_VOID _SCL_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _Header_SFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _IED_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _AccessPoint_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _Server_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _LDevice_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _LN_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DataSet_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _FCDA_SFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _ReportControl_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _LogControl_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _GSEControl_SFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _TrgOps_SFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _OptFlds_SFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DOI_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _SDI_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DAI_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DAI_Val_EFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DataTypeTemplates_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _LNodeType_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DO_SFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DOType_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DA_SFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _SDO_SFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DAType_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _DA_Val_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _BDA_SFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _BDA_Val_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _EnumType_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_VOID _EnumVal_SEFun (SX_DEC_CTRL *sxDecCtrl);
static ST_RET _scl_unknown_el_start (SX_DEC_CTRL *sxDecCtrl, ST_CHAR *tag);
static ST_RET _scl_unknown_el_end (SX_DEC_CTRL *sxDecCtrl, ST_CHAR *tag);

/************************************************************************/
/************************************************************************/
/* Only the elements we need to extract are listed here.		*/
/* The rest are handled by "unknown" element handler.			*/
SX_ELEMENT sclStartElements[] = 
{
  {"SCL", 		SX_ELF_CSTARTEND,		_SCL_SEFun, NULL, 0}
};

SX_ELEMENT SCLElements[] = 
{
  {"Header",           	SX_ELF_CSTART|SX_ELF_OPT, 	_Header_SFun, NULL, 0},
  {"IED",            	SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_IED_SEFun, NULL, 0},
  {"DataTypeTemplates", SX_ELF_CSTARTEND|SX_ELF_OPT, 	_DataTypeTemplates_SEFun, NULL, 0}
};

SX_ELEMENT IEDElements[] = 
{
  {"AccessPoint",      	SX_ELF_CSTARTEND|SX_ELF_RPT, 	_AccessPoint_SEFun, NULL, 0}
};

SX_ELEMENT AccessPointElements[] = 
{
  {"Server",      	SX_ELF_CSTARTEND, 		_Server_SEFun, NULL, 0}
};

SX_ELEMENT ServerElements[] = 
{
  {"LDevice",      	SX_ELF_CSTARTEND|SX_ELF_RPT,	_LDevice_SEFun, NULL, 0}
};

SX_ELEMENT LDeviceElements[] = 
{
  {"LN0",      		SX_ELF_CSTARTEND,		_LN_SEFun, NULL, 0},
  {"LN",      		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_LN_SEFun, NULL, 0}
};

SX_ELEMENT LN0Elements[] = 
{
  {"DataSet",  		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_DataSet_SEFun, NULL, 0},
  {"ReportControl",	SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_ReportControl_SEFun, NULL, 0},
  {"DOI",		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_DOI_SEFun, NULL, 0}, 
  {"LogControl",	SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_LogControl_SEFun, NULL, 0},
  {"GSEControl",	SX_ELF_CSTART|SX_ELF_OPTRPT,	_GSEControl_SFun, NULL, 0}
};

SX_ELEMENT LNElements[] = 
{
  {"DataSet",  		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_DataSet_SEFun, NULL, 0},
  {"ReportControl",	SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_ReportControl_SEFun, NULL, 0},
  {"DOI",		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_DOI_SEFun, NULL, 0}, 
  {"LogControl",	SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_LogControl_SEFun, NULL, 0}
};

SX_ELEMENT DataSetElements[] = 
{
  {"FCDA",  		SX_ELF_CSTART|SX_ELF_RPT,	_FCDA_SFun, NULL, 0}
};

SX_ELEMENT ReportControlElements[] = 
{
  {"TrgOps",  		SX_ELF_CSTART|SX_ELF_OPT,	_TrgOps_SFun, NULL, 0},
  {"OptFields",		SX_ELF_CSTART,			_OptFlds_SFun, NULL, 0}
};

SX_ELEMENT LogControlElements[] = 
{
  {"TrgOps",  		SX_ELF_CSTART|SX_ELF_OPT,	_TrgOps_SFun, NULL, 0}
};

SX_ELEMENT DOIElements[] = 
{
  {"SDI",  		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_SDI_SEFun, NULL, 0},
  {"DAI",  		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_DAI_SEFun, NULL, 0}
};

/* SDI can be nested under itself indefinitely */
SX_ELEMENT SDIElements[] = 
{
  {"SDI",  		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_SDI_SEFun, NULL, 0},
  {"DAI",  		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_DAI_SEFun, NULL, 0}
};

SX_ELEMENT DAIElements[] = 
{
  {"Val",  		SX_ELF_CEND|SX_ELF_OPT,		_DAI_Val_EFun, NULL, 0}
};

SX_ELEMENT DataTypeTemplatesElements[] = 
{
  {"LNodeType",  	SX_ELF_CSTARTEND|SX_ELF_RPT,	_LNodeType_SEFun, NULL, 0},
  {"DOType",  		SX_ELF_CSTARTEND|SX_ELF_RPT,	_DOType_SEFun, NULL, 0},
  {"DAType",  		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_DAType_SEFun, NULL, 0},
  {"EnumType", 		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_EnumType_SEFun, NULL, 0}
};

SX_ELEMENT LNodeTypeElements[] = 
{
  {"DO",  		SX_ELF_CSTART|SX_ELF_RPT,	_DO_SFun, NULL, 0}
};

SX_ELEMENT DOTypeElements[] = 
{
  {"DA",  		SX_ELF_CSTART|SX_ELF_OPTRPT,	_DA_SFun, NULL, 0},
  {"SDO",  		SX_ELF_CSTART|SX_ELF_OPTRPT,	_SDO_SFun, NULL, 0}
};

SX_ELEMENT DAElements[] = 
{
  {"Val",  		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_DA_Val_SEFun, NULL, 0}
};

SX_ELEMENT DATypeElements[] = 
{
  {"BDA",  		SX_ELF_CSTART|SX_ELF_RPT,	_BDA_SFun, NULL, 0}
};

SX_ELEMENT BDAElements[] = 
{
  {"Val",  		SX_ELF_CSTARTEND|SX_ELF_OPTRPT,	_BDA_Val_SEFun, NULL, 0}
};

SX_ELEMENT EnumTypeElements[] = 
{
  {"EnumVal",  		SX_ELF_CSTARTEND|SX_ELF_RPT,	_EnumVal_SEFun, NULL, 0}
};

/************************************************************************/
/************************************************************************/
/*			log_notfound_attr				*/
/************************************************************************/

static ST_VOID log_notfound_attr (ST_CHAR *attrName)
  {
  SXLOG_ERR1 ("SCL PARSE: Required attribute '%s' not found.", 
  			attrName);
  }

/************************************************************************/
/*			log_attr_str					*/
/************************************************************************/

static ST_VOID log_attr_str (ST_CHAR *name, ST_CHAR *value)
  {
  SXLOG_DEC2 ("SCL PARSE: Found attribute '%s', value is '%s'", name, value);
  }

/************************************************************************/
/*			log_attr_int					*/
/************************************************************************/

static ST_VOID log_attr_int (ST_CHAR *name, ST_INT value)
  {
  SXLOG_DEC2 ("SCL PARSE: Found attribute '%s', value is '%d'", name, value);
  }

/************************************************************************/
/*			log_attr_uint					*/
/************************************************************************/

static ST_VOID log_attr_uint (ST_CHAR *name, ST_UINT value)
  {
  SXLOG_DEC2 ("SCL PARSE: Found attribute '%s', value is '%u'", name, value);
  }

/************************************************************************/
/*			log_returned_failure				*/
/************************************************************************/

static ST_VOID log_returned_failure (ST_CHAR *funcName, ST_LONG ret)
  {
  SXLOG_ERR2 ("SCL PARSE: %s returned failure, err=%ld", funcName, ret);
  }

/************************************************************************/
/*			scl_stop_parsing				*/
/************************************************************************/

static ST_VOID scl_stop_parsing (SX_DEC_CTRL *sxDecCtrl, ST_CHAR *offender,
				 ST_RET errCode)
  {
  sxDecCtrl->errCode = errCode;
  sxDecCtrl->termFlag = SD_TRUE;
  if (errCode == SX_REQUIRED_TAG_NOT_FOUND)
    {
    log_notfound_attr (offender);
    }
  else /* SX_USER_ERROR */
    {
    log_returned_failure (offender, errCode);
    }
  }

/************************************************************************/
/*			scl_get_attr					*/
/************************************************************************/

static ST_RET scl_get_attr (SX_DEC_CTRL *sxDecCtrl, ST_CHAR *name,
			        ST_CHAR *value, ST_BOOLEAN required)
  {
ST_RET ret;

  ret = sx_get_attr (sxDecCtrl, value, name);
  if (ret != SD_SUCCESS)
    {
    if (required)
      scl_stop_parsing (sxDecCtrl, name, SX_REQUIRED_TAG_NOT_FOUND);
    }
  else
    log_attr_str (name, value);

  return (ret);
  }

/************************************************************************/
/*			scl_get_int_attr				*/
/************************************************************************/

static ST_RET scl_get_int_attr (SX_DEC_CTRL *sxDecCtrl, ST_CHAR *name,
			        ST_INT *value, ST_BOOLEAN required)
  {
ST_RET ret;

  ret = sx_get_int_attr (sxDecCtrl, name, value);
  if (ret != SD_SUCCESS)
    {
    if (required)
      scl_stop_parsing (sxDecCtrl, name, SX_REQUIRED_TAG_NOT_FOUND);
    }
  else
    log_attr_int (name, *value);

  return (ret);
  }

/************************************************************************/
/*			scl_get_uint_attr				*/
/************************************************************************/

static ST_RET scl_get_uint_attr (SX_DEC_CTRL *sxDecCtrl, ST_CHAR *name,
			        ST_UINT *value, ST_BOOLEAN required)
  {
ST_RET ret;

  ret = sx_get_uint_attr (sxDecCtrl, name, value);
  if (ret != SD_SUCCESS)
    {
    if (required)
      scl_stop_parsing (sxDecCtrl, name, SX_REQUIRED_TAG_NOT_FOUND);
    }
  else
    log_attr_uint (name, *value);

  return (ret);
  }

/************************************************************************/
/*			scl_parse					*/
/************************************************************************/

ST_RET scl_parse (ST_CHAR *xmlFileName, ST_CHAR *iedName, 
		  ST_CHAR *accessPointName, SCL_INFO *sclInfo)
  {
ST_RET ret;
SCL_DEC_CTRL sclDecCtrl = {0};	/* start with clean struct.	*/

  memset (sclInfo, 0, sizeof (SCL_INFO));    /* CRITICAL: start with clean struct*/

  /* Save iedName in sclInfo for later use.	*/
  strncpy_safe (sclInfo->iedName, iedName, MAX_IDENT_LEN);

  sclDecCtrl.iedName = iedName;
  sclDecCtrl.accessPointName = accessPointName;
  sclDecCtrl.accessPointFound = SD_FALSE;
  sclDecCtrl.sclInfo = sclInfo;

  ret = sx_parseExx_mt (xmlFileName, 
          sizeof (sclStartElements)/sizeof(SX_ELEMENT), sclStartElements,
          &sclDecCtrl, _scl_unknown_el_start, _scl_unknown_el_end);

  /* NOTE: sx_parseEx_mt doesn't log error if file open fails, so log here*/
  if (ret == SX_FILE_NOT_FOUND)
    SXLOG_ERR1 ("XML File (%s) Open Error",xmlFileName);

  /* If parsing successful, check if requested AccessPoint was found.	*/
  if (ret == SD_SUCCESS  &&  sclDecCtrl.accessPointFound == SD_FALSE)
    {
    SXLOG_ERR3 ("IED='%s' or AccessPoint='%s' not found in input file (%s)",
                iedName, accessPointName, xmlFileName);
    ret = SX_REQUIRED_TAG_NOT_FOUND;	/* new error code could be clearer*/
    }

  return (ret);
  }

/************************************************************************/
/************************************************************************/
/*			SCL_SEFun					*/
/************************************************************************/

static ST_VOID _SCL_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
  if (sxDecCtrl->reason == SX_ELEMENT_START)
    sx_push (sxDecCtrl, sizeof(SCLElements)/sizeof(SX_ELEMENT), SCLElements, SD_FALSE);
    
  else
    {
    while (sxDecCtrl->itemStackLevel > 0)
      sx_pop (sxDecCtrl);
    }
  }

/************************************************************************/
/*			_Header_SFun					*/
/************************************************************************/

static ST_VOID _Header_SFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR id [MAX_IDENT_LEN+1];
ST_CHAR nameStructure [MAX_IDENT_LEN+1];
ST_RET ret;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  /* Get required attributes	*/
  ret = scl_get_attr (sxDecCtrl, "id", id, SCL_ATTR_REQUIRED);

  /* Handle optional "nameStructure".	*/
  if (scl_get_attr (sxDecCtrl, "nameStructure", nameStructure, SCL_ATTR_OPTIONAL) != SD_SUCCESS)
    strcpy (nameStructure, "IEDName");	/* not configured (use default)*/

  /* Ignore optional attributes for now.	*/

  /* NOTE: if scl_get_attr failed, errors already logged.	*/

  if (ret == SD_SUCCESS)
    {
    ret = scl_header_save (sclDecCtrl->sclInfo, id, nameStructure);
    if (ret)
      scl_stop_parsing (sxDecCtrl, "scl_header_save", SX_USER_ERROR);
    }
  }

/************************************************************************/
/*			IED_SEFun					*/
/************************************************************************/

static ST_VOID _IED_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR str[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "name", str, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    if (strcmp(str, sclDecCtrl->iedName) == 0)
      {
      SXLOG_CDEC1 ("SCL PARSE: IED 'name' match found: %s", str);
      sclDecCtrl->iedNameMatched = SD_TRUE;
      sx_push (sxDecCtrl, sizeof(IEDElements)/sizeof(SX_ELEMENT), IEDElements, SD_FALSE);
      }
    else
      {
      SXLOG_CDEC1 ("SCL PARSE: IED 'name' found (%s), not a match", str);
      }
    /* end required attributes */
    }
  else
    {
    if (sclDecCtrl->iedNameMatched == SD_TRUE)
      {
      sclDecCtrl->iedNameMatched = SD_FALSE;
      sx_pop (sxDecCtrl);
      }
    }
  }

/************************************************************************/
/*			_AccessPoint_SEFun				*/
/************************************************************************/

static ST_VOID _AccessPoint_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR str[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "name", str, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    if (strcmp(str, sclDecCtrl->accessPointName) == 0)
      {
      SXLOG_CDEC1 ("SCL PARSE: AccessPoint 'name' match found: %s", str);
      sclDecCtrl->accessPointFound = SD_TRUE;	/*NOTE: only get here if IED also found*/
      sclDecCtrl->accessPointMatched = SD_TRUE;
      sx_push (sxDecCtrl, sizeof(AccessPointElements)/sizeof(SX_ELEMENT), AccessPointElements, SD_FALSE);
      }
    else
      {
      SXLOG_CDEC1 ("SCL PARSE: AccessPoint 'name' found (%s), not a match", str);
      }
    /* end required attributes */
    }
  else
    {
    if (sclDecCtrl->accessPointMatched == SD_TRUE)
      {
      sclDecCtrl->accessPointMatched = SD_FALSE;
      sx_pop (sxDecCtrl);
      }
    }
  }

/************************************************************************/
/*			_Server_SEFun					*/
/************************************************************************/

static ST_VOID _Server_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sx_push (sxDecCtrl, sizeof(ServerElements)/sizeof(SX_ELEMENT), ServerElements, SD_FALSE);
    }
  else
    sx_pop (sxDecCtrl);
  }

/************************************************************************/
/*			_LDevice_SEFun					*/
/************************************************************************/

static ST_VOID _LDevice_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR desc[MAX_IDENT_LEN] = {0};
ST_CHAR inst[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

    /* start optional attributes */
    scl_get_attr (sxDecCtrl, "desc", desc, required);
    /* end optional attributes */

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "inst", inst, required);
    /* end required attributes */

    ret = scl_ld_create(sclDecCtrl->sclInfo, desc, inst);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_ld_create", SX_USER_ERROR);
    else
      sx_push (sxDecCtrl, sizeof(LDeviceElements)/sizeof(SX_ELEMENT), LDeviceElements, SD_FALSE);
    }
  else
    sx_pop (sxDecCtrl);
  }

/************************************************************************/
/*			_LN_SEFun					*/
/************************************************************************/

static ST_VOID _LN_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR desc[MAX_IDENT_LEN] = {0};
ST_CHAR prefix[MAX_IDENT_LEN] = {0};
ST_CHAR lnType[MAX_IDENT_LEN];
ST_CHAR lnClass[MAX_IDENT_LEN];
ST_CHAR inst[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

    /* start optional attributes */
    ret = scl_get_attr (sxDecCtrl, "desc", desc, required);
    ret = scl_get_attr (sxDecCtrl, "prefix", prefix, required);
    /* end optional attributes */

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "lnType", lnType, required);
    ret |= scl_get_attr (sxDecCtrl, "inst", inst, required);
    ret |= scl_get_attr (sxDecCtrl, "lnClass", lnClass, required);

    if (ret != SD_SUCCESS)
      return;

    if (stricmp(sxDecCtrl->sxDecElInfo.tag, "LN0") == 0 && 
	stricmp(lnClass, "LLN0") != 0)
      {
      sxDecCtrl->errCode = SX_USER_ERROR;
      sxDecCtrl->termFlag = SD_TRUE;
      SXLOG_ERR0 ("SCL PARSE: Attribute 'lnClass' of element 'LN0' has a value other then 'LLN0' (schema violation).");
      return;
      }
    /* end required attributes */

    ret = scl_ln_add(sclDecCtrl->sclInfo, desc, lnType, lnClass, inst, prefix);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_ln_add", SX_USER_ERROR);
    else
      {
      if (stricmp(sxDecCtrl->sxDecElInfo.tag, "LN0") == 0)
        sx_push (sxDecCtrl, sizeof(LN0Elements)/sizeof(SX_ELEMENT), LN0Elements, SD_FALSE);
      else
	sx_push (sxDecCtrl, sizeof(LNElements)/sizeof(SX_ELEMENT), LNElements, SD_FALSE);
      }
    }
  else
    sx_pop (sxDecCtrl);
  }

/************************************************************************/
/*			_DataSet_SEFun					*/
/************************************************************************/

static ST_VOID _DataSet_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR desc[MAX_IDENT_LEN] = {0};
ST_CHAR name[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

    /* start optional attributes */
    ret = scl_get_attr (sxDecCtrl, "desc", desc, required);
    /* end optional attributes */

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "name", name, required);
    if (ret != SD_SUCCESS)
      return;
    /* end required attributes */

    ret = scl_dataset_add(sclDecCtrl->sclInfo, name, desc);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_dataset_add", SX_USER_ERROR);
    else
      sx_push (sxDecCtrl, sizeof(DataSetElements)/sizeof(SX_ELEMENT), DataSetElements, SD_FALSE);
    }
  else
    sx_pop (sxDecCtrl);
  }

/************************************************************************/
/*			_FCDA_SFun					*/
/************************************************************************/

static ST_VOID _FCDA_SFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR ldInst[MAX_IDENT_LEN] = {0};
ST_CHAR prefix[MAX_IDENT_LEN] = {0};
ST_CHAR lnInst[MAX_IDENT_LEN] = {0};
ST_CHAR lnClass[MAX_IDENT_LEN] = {0};
ST_CHAR doName[MAX_IDENT_LEN] = {0};
ST_CHAR daName[MAX_IDENT_LEN] = {0};
ST_CHAR fc[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  /* start optional attributes */
  ret = scl_get_attr (sxDecCtrl, "ldInst", ldInst, required);
  ret = scl_get_attr (sxDecCtrl, "prefix", prefix, required);
  ret = scl_get_attr (sxDecCtrl, "lnInst", lnInst, required);
  ret = scl_get_attr (sxDecCtrl, "lnClass", lnClass, required);
  ret = scl_get_attr (sxDecCtrl, "doName", doName, required);
  ret = scl_get_attr (sxDecCtrl, "daName", daName, required);
  /* end optional attributes */

  /* start required attributes */
  required = SD_TRUE;
  ret = scl_get_attr (sxDecCtrl, "fc", fc, required);
  if (ret != SD_SUCCESS)
    return;
  /* end required attributes */

  ret = scl_fcda_add(sclDecCtrl->sclInfo, ldInst, prefix, 
  		     lnInst, lnClass, doName, daName, fc);
  if (ret != SD_SUCCESS)
    scl_stop_parsing (sxDecCtrl, "scl_fcda_add", SX_USER_ERROR);
  }

/************************************************************************/
/*			_ReportControl_SEFun				*/
/************************************************************************/

static ST_VOID _ReportControl_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR str[MAX_IDENT_LEN];
ST_RET ret;
CONTROL_BLOCK *cb;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl->cb = (CONTROL_BLOCK *) chk_calloc (1, sizeof(CONTROL_BLOCK));
    cb = sclDecCtrl->cb;
    
    /* start optional attributes */
    ret = scl_get_attr (sxDecCtrl, "desc", cb->desc, required);
    ret = scl_get_uint_attr (sxDecCtrl, "intgPd", &cb->intgPd, required);
    ret = scl_get_uint_attr (sxDecCtrl, "bufTime", &cb->bufTime, required);
    ret = scl_get_attr (sxDecCtrl, "buffered", str, required);

    cb->buffered = SD_FALSE;  /* default */
    if (ret == SD_SUCCESS)
      {
      if (stricmp(str, "true") == 0)
        cb->buffered = SD_TRUE;
      }
    /* end optional attributes */
    
    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "name", cb->name, required);
    ret |= scl_get_attr (sxDecCtrl, "datSet", cb->datSet, required);
    ret |= scl_get_attr (sxDecCtrl, "rptID", cb->rptID, required);
    ret |= scl_get_uint_attr (sxDecCtrl, "confRev", &cb->confRev, required);
    if (ret != SD_SUCCESS)
      return;
    /* end required attributes */

    sx_push (sxDecCtrl, sizeof(ReportControlElements)/sizeof(SX_ELEMENT), ReportControlElements, SD_FALSE);
    }
  else /* reason = SX_ELEMENT_END */
    {
    cb = sclDecCtrl->cb;
    if (cb->OptFlds == NULL)
      {
      scl_stop_parsing (sxDecCtrl, "OptFields", SX_REQUIRED_TAG_NOT_FOUND);
      return;
      }

    ret = scl_rcb_add(sclDecCtrl->sclInfo, cb->name, cb->desc, cb->datSet,
                      cb->intgPd, cb->rptID, cb->confRev, cb->buffered,
                      cb->bufTime, cb->TrgOps, cb->OptFlds);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_rcb_add", SX_USER_ERROR);

    chk_free(sclDecCtrl->cb);
    sx_pop (sxDecCtrl);
    }
  }

/************************************************************************/
/*			_LogControl_SEFun				*/
/************************************************************************/

static ST_VOID _LogControl_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR str[MAX_IDENT_LEN];
ST_RET ret;
CONTROL_BLOCK *cb;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl->cb = (CONTROL_BLOCK *) chk_calloc (1, sizeof(CONTROL_BLOCK));
    cb = sclDecCtrl->cb;
    
    /* start optional attributes */
    ret = scl_get_attr (sxDecCtrl, "desc", cb->desc, required);
    ret = scl_get_uint_attr (sxDecCtrl, "intgPd", &cb->intgPd, required);
    ret = scl_get_attr (sxDecCtrl, "logEna", str, required);
    cb->logEna = SD_FALSE;  /* default */
    if (ret == SD_SUCCESS)
      {
      if (stricmp(str, "true") == 0)
        cb->logEna = SD_TRUE;
      }

    ret = scl_get_attr (sxDecCtrl, "reasonCode", str, required);
    cb->reasonCode = SD_FALSE;  /* default */
    if (ret == SD_SUCCESS)
      {
      if (stricmp(str, "true") == 0)
        cb->reasonCode = SD_TRUE;
      }
    /* end optional attributes */
    
    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "name", cb->name, required);
    ret |= scl_get_attr (sxDecCtrl, "datSet", cb->datSet, required);
    ret |= scl_get_attr (sxDecCtrl, "logName", cb->logName, required);
    if (ret != SD_SUCCESS)
      return;
    /* end required attributes */

    sx_push (sxDecCtrl, sizeof(LogControlElements)/sizeof(SX_ELEMENT), LogControlElements, SD_FALSE);
    }
  else /* reason = SX_ELEMENT_END */
    {
    cb = sclDecCtrl->cb;

    ret = scl_lcb_add(sclDecCtrl->sclInfo, cb->name, cb->desc, cb->datSet,
                      cb->intgPd, cb->logName, cb->logEna, cb->reasonCode,
                      cb->TrgOps);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_lcb_add", SX_USER_ERROR);

    chk_free(sclDecCtrl->cb);
    sx_pop (sxDecCtrl);
    }
  }

/************************************************************************/
/*			_GSEControl_SFun				*/
/************************************************************************/

static ST_VOID _GSEControl_SFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;
ST_CHAR desc[MAX_IDENT_LEN] = {0};
ST_UINT confRev = 0;
ST_CHAR type[MAX_IDENT_LEN] = {0};
ST_CHAR name[MAX_IDENT_LEN];
ST_CHAR datSet[MAX_IDENT_LEN];
ST_CHAR appID[MAX_IDENT_LEN];
ST_BOOLEAN isGoose;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  /* start optional attributes */
  ret = scl_get_attr (sxDecCtrl, "desc", desc, required);
  ret = scl_get_uint_attr (sxDecCtrl, "confRev", &confRev, required);
  ret = scl_get_attr (sxDecCtrl, "type", type, required);
  /* end optional attributes */
    
  /* start required attributes */
  required = SD_TRUE;
  ret = scl_get_attr (sxDecCtrl, "name", name, required);
  ret |= scl_get_attr (sxDecCtrl, "datSet", datSet, required);
  ret |= scl_get_attr (sxDecCtrl, "appID", appID, required);
  if (ret != SD_SUCCESS)
    return;
  /* end required attributes */

  if (strcmp(type, "GSSE") == 0)
    isGoose = SD_FALSE;
  else
    isGoose = SD_TRUE;

  ret = scl_gcb_add(sclDecCtrl->sclInfo, name, desc, datSet,
                    confRev, isGoose, appID);
  if (ret != SD_SUCCESS)
    scl_stop_parsing (sxDecCtrl, "scl_gcb_add", SX_USER_ERROR);
  }

/************************************************************************/
/*			_TrgOps_SFun					*/
/************************************************************************/

static ST_VOID _TrgOps_SFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR str[MAX_IDENT_LEN];
ST_RET ret;
CONTROL_BLOCK *cb;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;
  cb = sclDecCtrl->cb;
  
  /* start optional attributes */
  ret = scl_get_attr (sxDecCtrl, "dchg", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->TrgOps, TRGOPS_BITNUM_DATA_CHANGE);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "qchg", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->TrgOps, TRGOPS_BITNUM_QUALITY_CHANGE);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "dupd", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->TrgOps, TRGOPS_BITNUM_DATA_UPDATE);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "period", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->TrgOps, TRGOPS_BITNUM_INTEGRITY);
      }
    }
  /* end optional attributes */
  }

/************************************************************************/
/*			_OptFlds_SFun					*/
/************************************************************************/

static ST_VOID _OptFlds_SFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR str[MAX_IDENT_LEN];
ST_RET ret;
CONTROL_BLOCK *cb;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;
  cb = sclDecCtrl->cb;

  /* start optional attributes */
  ret = scl_get_attr (sxDecCtrl, "seqNum", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->OptFlds, OPTFLD_BITNUM_SQNUM);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "timeStamp", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->OptFlds, OPTFLD_BITNUM_TIMESTAMP);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "dataSet", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->OptFlds, OPTFLD_BITNUM_DATSETNAME);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "reasonCode", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->OptFlds, OPTFLD_BITNUM_REASON);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "dataRef", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->OptFlds, OPTFLD_BITNUM_DATAREF);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "bufOvfl", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->OptFlds, OPTFLD_BITNUM_BUFOVFL);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "entryID", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->OptFlds, OPTFLD_BITNUM_ENTRYID);
      }
    }

  ret = scl_get_attr (sxDecCtrl, "configRef", str, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(str, "true") == 0)
      {
      BSTR_BIT_SET_ON(cb->OptFlds, OPTFLD_BITNUM_CONFREV);
      }
    }
  /* end optional attributes */
  }

/************************************************************************/
/*			_DOI_SEFun					*/
/************************************************************************/

static ST_VOID _DOI_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR ix[MAX_IDENT_LEN] = {0};
ST_CHAR name[MAX_IDENT_LEN];
ST_RET ret;
DAI_CONTROL *dc;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl->dc = (DAI_CONTROL *) chk_calloc (1, sizeof(DAI_CONTROL));
    dc = sclDecCtrl->dc;

    /* start optional attributes */
    ret = scl_get_attr (sxDecCtrl, "ix", ix, required);
    /* end optional attributes */

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "name", name, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    /* end required attributes */

    /* Start creation of flattened name */
    strncpy (dc->flatName, name, MAX_FLAT_LEN+1);
    if (strlen(ix) > 0)
      {
      strncat (dc->flatName, "[", MAX_FLAT_LEN+1);
      strncat (dc->flatName, ix, MAX_FLAT_LEN+1);
      strncat (dc->flatName, "]", MAX_FLAT_LEN+1);
      }

    /* allowed extra char. If used, return error	*/
    if (strlen (dc->flatName) > MAX_FLAT_LEN)
      {
      sxDecCtrl->errCode = SX_USER_ERROR;
      sxDecCtrl->termFlag = SD_TRUE;
      SXLOG_ERR1 ("ERROR: flattened name '%s' too long", dc->flatName);
      return;
      }

    SXLOG_CDEC1 ("SCL PARSE: Created flattened variable: '%s'", dc->flatName);

    sx_push (sxDecCtrl, sizeof(DOIElements)/sizeof(SX_ELEMENT), DOIElements, SD_FALSE);    
    }
  else
    {
    chk_free (sclDecCtrl->dc);
    sx_pop (sxDecCtrl);
    }
  }

/************************************************************************/
/*			_SDI_SEFun					*/
/************************************************************************/

static ST_VOID _SDI_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR ix[MAX_IDENT_LEN] = {0};
ST_CHAR name[MAX_IDENT_LEN];
ST_RET ret;
ST_CHAR *p;
DAI_CONTROL *dc;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;
  dc = sclDecCtrl->dc;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    /* start optional attributes */
    ret = scl_get_attr (sxDecCtrl, "ix", ix, required);
    /* end optional attributes */

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "name", name, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    /* end required attributes */

    /* Continue creation of flattened name */
    strncat (dc->flatName, "$", MAX_FLAT_LEN+1);
    strncat (dc->flatName, name, MAX_FLAT_LEN+1);
    if (strlen(ix) > 0)
      {
      strncat (dc->flatName, "[", MAX_FLAT_LEN+1);
      strncat (dc->flatName, ix, MAX_FLAT_LEN+1);
      strncat (dc->flatName, "]", MAX_FLAT_LEN+1);
      }

    /* allowed extra char. If used, return error	*/
    if (strlen (dc->flatName) > MAX_FLAT_LEN)
      {
      sxDecCtrl->errCode = SX_USER_ERROR;
      sxDecCtrl->termFlag = SD_TRUE;
      SXLOG_ERR1 ("ERROR: flattened name '%s' too long", dc->flatName);
      return;
      }

    SXLOG_CDEC1 ("SCL PARSE: Appended to flattened variable: '%s'", dc->flatName);

    sx_push (sxDecCtrl, sizeof(SDIElements)/sizeof(SX_ELEMENT), SDIElements, SD_FALSE);    
    }
  else /* reason = SX_ELEMENT_END */
    {
    /* Remove the last item from the flattened string */
    p = strrchr(dc->flatName, '$');
    if (p != NULL)
      *p = 0;
    SXLOG_CDEC1 ("SCL PARSE: Removed last item from flattened variable: '%s'", dc->flatName);
    sx_pop (sxDecCtrl);
    }
  }

/************************************************************************/
/*			_DAI_SEFun					*/
/************************************************************************/

static ST_VOID _DAI_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR ix[MAX_IDENT_LEN] = {0};
ST_CHAR sAddr[MAX_IDENT_LEN] = {0};
ST_CHAR valKind[MAX_IDENT_LEN] = {0};
ST_CHAR name[MAX_IDENT_LEN];
ST_RET ret;
DAI_CONTROL *dc;
ST_CHAR *p;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;
  dc = sclDecCtrl->dc;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    /* start optional attributes */
    ret = scl_get_attr (sxDecCtrl, "ix", ix, required);
    ret = scl_get_attr (sxDecCtrl, "sAddr", sAddr, required);
    ret = scl_get_attr (sxDecCtrl, "valKind", valKind, required);

    if (strlen(valKind) == 0)
      strcpy (valKind, "Set"); /* default */
    /* end optional attributes */

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "name", name, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    /* end required attributes */

    /* Continue creation of flattened name */
    strncat (dc->flatName, "$", MAX_FLAT_LEN+1);
    strncat (dc->flatName, name, MAX_FLAT_LEN+1);
    if (strlen(ix) > 0)
      {
      strncat (dc->flatName, "[", MAX_FLAT_LEN+1);
      strncat (dc->flatName, ix, MAX_FLAT_LEN+1);
      strncat (dc->flatName, "]", MAX_FLAT_LEN+1);
      }

    /* allowed extra char. If used, return error	*/
    if (strlen (dc->flatName) > MAX_FLAT_LEN)
      {
      sxDecCtrl->errCode = SX_USER_ERROR;
      sxDecCtrl->termFlag = SD_TRUE;
      SXLOG_ERR1 ("ERROR: flattened name '%s' too long", dc->flatName);
      return;
      }

    SXLOG_CDEC1 ("SCL PARSE: Appended to flattened variable: '%s'", dc->flatName);

    sx_push (sxDecCtrl, sizeof(DAIElements)/sizeof(SX_ELEMENT), DAIElements, SD_FALSE);    
    }
  else /* reason = SX_ELEMENT_END */
    {
    /* Call the DAI function */
    SXLOG_CDEC1 ("SCL PARSE: Calling scl_dai_add with flattened variable: '%s'", dc->flatName);
    ret = scl_dai_add(sclDecCtrl->sclInfo, dc->flatName, dc->daiVal, 
                      dc->sAddr, dc->valKind);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_dai_add", SX_USER_ERROR);
    else
      {
      /* Remove the last item from the flattened string */
      p = strrchr(dc->flatName, '$');
      if (p != NULL)
        *p = 0;
      SXLOG_CDEC1 ("SCL PARSE: Removed last item from flattened variable: '%s'", dc->flatName);
      }
    sx_pop (sxDecCtrl);
    }
  }

/************************************************************************/
/*			_Val_SEFun					*/
/* Called by _DA_Val_SEFun and _BDA_Val_SEFun				*/
/************************************************************************/

static ST_VOID _Val_SEFun (SX_DEC_CTRL *sxDecCtrl, ST_CHAR *val)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_RET ret;
ST_INT strLen;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl->num = 0;
    
    /* start optional attributes */
    ret = scl_get_uint_attr (sxDecCtrl, "sGroup", &sclDecCtrl->num, required);
    /* end optional attributes */
    }
  else /* reason = SX_ELEMENT_END */
    {
    strLen = 0;
    sx_get_string (sxDecCtrl, val, &strLen);
    log_attr_str ("Val", val);
    }
  }

/************************************************************************/
/*			_DAI_Val_EFun					*/
/************************************************************************/

static ST_VOID _DAI_Val_EFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR val[MAX_IDENT_LEN];
DAI_CONTROL *dc;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;
  dc = sclDecCtrl->dc;
  _Val_SEFun(sxDecCtrl, val);

  strncpy(dc->daiVal, val, sizeof(dc->daiVal));
  }

/************************************************************************/
/*			_DataTypeTemplates_SEFun			*/
/************************************************************************/

static ST_VOID _DataTypeTemplates_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
  if (sxDecCtrl->reason == SX_ELEMENT_START)
    sx_push (sxDecCtrl, sizeof(DataTypeTemplatesElements)/sizeof(SX_ELEMENT), DataTypeTemplatesElements, SD_FALSE);    
  else
    sx_pop (sxDecCtrl);
  }

/************************************************************************/
/*			_LNodeType_SEFun				*/
/************************************************************************/

static ST_VOID _LNodeType_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR id[MAX_IDENT_LEN];
ST_CHAR lnClass[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "id", id, required);
    ret |= scl_get_attr (sxDecCtrl, "lnClass", lnClass, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    /* end required attributes */

    ret = scl_lntype_create(sclDecCtrl->sclInfo, id, lnClass);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_lntype_create", SX_USER_ERROR);
    else
      sx_push (sxDecCtrl, sizeof(LNodeTypeElements)/sizeof(SX_ELEMENT), LNodeTypeElements, SD_FALSE);    
    }
  else
    sx_pop (sxDecCtrl);
  }

/************************************************************************/
/*			_DO_SFun					*/
/************************************************************************/

static ST_VOID _DO_SFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR name[MAX_IDENT_LEN];
ST_CHAR type[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  /* start required attributes */
  required = SD_TRUE;
  ret = scl_get_attr (sxDecCtrl, "name", name, required);
  ret |= scl_get_attr (sxDecCtrl, "type", type, required);
  if (ret != SD_SUCCESS)
    {
    return;
    }
  /* end required attributes */

  ret = scl_lntype_add_do(sclDecCtrl->sclInfo, name, type);
  if (ret != SD_SUCCESS)
    scl_stop_parsing (sxDecCtrl, "scl_lntype_add_do", SX_USER_ERROR);
  }

/************************************************************************/
/*			_DOType_SEFun					*/
/************************************************************************/

static ST_VOID _DOType_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR id[MAX_IDENT_LEN];
ST_CHAR cdc[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "id", id, required);
    ret |= scl_get_attr (sxDecCtrl, "cdc", cdc, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    /* end required attributes */

    ret = scl_dotype_create(sclDecCtrl->sclInfo, id, cdc);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_dotype_create", SX_USER_ERROR);
    else
      sx_push (sxDecCtrl, sizeof(DOTypeElements)/sizeof(SX_ELEMENT), DOTypeElements, SD_FALSE);    
    }
  else
    sx_pop (sxDecCtrl);
  }

/************************************************************************/
/*			_DA_SFun					*/
/************************************************************************/

static ST_VOID _DA_SFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR desc[MAX_IDENT_LEN] = {0};
ST_CHAR sAddr[MAX_IDENT_LEN] = {0};
ST_CHAR valKind[MAX_IDENT_LEN] = {0};
ST_CHAR type[MAX_IDENT_LEN] = {0};
ST_CHAR dchg[MAX_IDENT_LEN] = {0};
ST_CHAR qchg[MAX_IDENT_LEN] = {0};
ST_CHAR dupd[MAX_IDENT_LEN] = {0};
ST_BOOLEAN bDchg = SD_FALSE;
ST_BOOLEAN bQchg = SD_FALSE;
ST_BOOLEAN bDupd = SD_FALSE;
ST_UINT count = 0;
ST_CHAR name[MAX_IDENT_LEN];
ST_CHAR bType[MAX_IDENT_LEN];
ST_CHAR fc[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  /* start optional attributes */
  ret = scl_get_attr (sxDecCtrl, "desc", desc, required);
  ret = scl_get_attr (sxDecCtrl, "sAddr", sAddr, required);
  ret = scl_get_attr (sxDecCtrl, "valKind", valKind, required);
  if (strlen(valKind) == 0)
    strcpy (valKind, "Set"); /* default */
  ret = scl_get_attr (sxDecCtrl, "type", type, required);
  ret = scl_get_uint_attr (sxDecCtrl, "count", &count, required);
  ret = scl_get_attr (sxDecCtrl, "dchg", dchg, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(dchg, "true") == 0)
      bDchg = SD_TRUE;
    }
  ret = scl_get_attr (sxDecCtrl, "qchg", qchg, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(dchg, "true") == 0)
      bQchg = SD_TRUE;
    }
  ret = scl_get_attr (sxDecCtrl, "dupd", dupd, required);
  if (ret == SD_SUCCESS)
    {
    if (stricmp(dchg, "true") == 0)
      bDupd = SD_TRUE;
    }
  /* end optional attributes */

  /* start required attributes */
  required = SD_TRUE;
  ret = scl_get_attr (sxDecCtrl, "name", name, required);
  ret |= scl_get_attr (sxDecCtrl, "bType", bType, required);
  ret |= scl_get_attr (sxDecCtrl, "fc", fc, required);
  if (ret != SD_SUCCESS)
    {
    return;
    }
  /* end required attributes */

  ret = scl_dotype_add_da(sclDecCtrl->sclInfo, name, desc, 
  		     sAddr, bType, valKind, type, count,
  		     fc, bDchg, bQchg, bDupd);
  if (ret != SD_SUCCESS)
    scl_stop_parsing (sxDecCtrl, "scl_dotype_add_da", SX_USER_ERROR);
  }

/************************************************************************/
/*			_SDO_SFun					*/
/************************************************************************/

static ST_VOID _SDO_SFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR desc[MAX_IDENT_LEN] = {0};
ST_CHAR name[MAX_IDENT_LEN];
ST_CHAR type[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  /* start optional attributes */
  ret = scl_get_attr (sxDecCtrl, "desc", desc, required);
  /* end optional attributes */

  /* start required attributes */
  required = SD_TRUE;
  ret = scl_get_attr (sxDecCtrl, "name", name, required);
  ret |= scl_get_attr (sxDecCtrl, "type", type, required);
  if (ret != SD_SUCCESS)
    {
    return;
    }
  /* end required attributes */

  ret = scl_dotype_add_sdo(sclDecCtrl->sclInfo, name, desc, type);
  if (ret != SD_SUCCESS)
    scl_stop_parsing (sxDecCtrl, "scl_dotype_add_sdo", SX_USER_ERROR);
  }

/************************************************************************/
/*			_DA_Val_SEFun					*/
/************************************************************************/

static ST_VOID _DA_Val_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR val[MAX_IDENT_LEN];
ST_RET ret;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;
  _Val_SEFun(sxDecCtrl, val);
    
  ret = scl_dotype_add_da_val(sclDecCtrl->sclInfo, val, sclDecCtrl->num);
  if (ret != SD_SUCCESS)
    scl_stop_parsing (sxDecCtrl, "scl_dotype_add_da_val", SX_USER_ERROR);
  }

/************************************************************************/
/*			_DAType_SEFun					*/
/************************************************************************/

static ST_VOID _DAType_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR id[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "id", id, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    /* end required attributes */

    ret = scl_datype_create(sclDecCtrl->sclInfo, id);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_datype_create", SX_USER_ERROR);
    else
      sx_push (sxDecCtrl, sizeof(DATypeElements)/sizeof(SX_ELEMENT), DATypeElements, SD_FALSE);    
    }
  else
    sx_pop (sxDecCtrl);
  }

/************************************************************************/
/*			_BDA_SFun					*/
/************************************************************************/

static ST_VOID _BDA_SFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR desc[MAX_IDENT_LEN] = {0};
ST_CHAR sAddr[MAX_IDENT_LEN] = {0};
ST_CHAR valKind[MAX_IDENT_LEN] = {0};
ST_CHAR type[MAX_IDENT_LEN] = {0};
ST_UINT count = 0;
ST_CHAR name[MAX_IDENT_LEN];
ST_CHAR bType[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  /* start optional attributes */
  ret = scl_get_attr (sxDecCtrl, "desc", desc, required);
  ret = scl_get_attr (sxDecCtrl, "sAddr", sAddr, required);
  ret = scl_get_attr (sxDecCtrl, "valKind", valKind, required);
  if (strlen(valKind) == 0)
    strcpy (valKind, "Set"); /* default */
  ret = scl_get_attr (sxDecCtrl, "type", type, required);
  ret = scl_get_uint_attr (sxDecCtrl, "count", &count, required);
  /* end optional attributes */

  /* start required attributes */
  required = SD_TRUE;
  ret = scl_get_attr (sxDecCtrl, "name", name, required);
  ret |= scl_get_attr (sxDecCtrl, "bType", bType, required);
  if (ret != SD_SUCCESS)
    {
    return;
    }
  /* end required attributes */

  ret = scl_datype_add_bda(sclDecCtrl->sclInfo, name, desc, 
  		     sAddr, bType, valKind, type, count);
  if (ret != SD_SUCCESS)
    scl_stop_parsing (sxDecCtrl, "scl_datype_add_bda", SX_USER_ERROR);
  }

/************************************************************************/
/*			_BDA_Val_SEFun					*/
/************************************************************************/

static ST_VOID _BDA_Val_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR val[MAX_IDENT_LEN];
ST_RET ret;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  _Val_SEFun(sxDecCtrl, val);
    
  ret = scl_datype_add_bda_val(sclDecCtrl->sclInfo, val, sclDecCtrl->num);
  if (ret != SD_SUCCESS)
    scl_stop_parsing (sxDecCtrl, "scl_datype_add_bda_val", SX_USER_ERROR);
  }

/************************************************************************/
/*			_EnumType_SEFun					*/
/************************************************************************/

static ST_VOID _EnumType_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR id[MAX_IDENT_LEN];
ST_RET ret;
ST_BOOLEAN required = SD_FALSE;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_attr (sxDecCtrl, "id", id, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    /* end required attributes */

    ret = scl_enumtype_create(sclDecCtrl->sclInfo, id);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_enumtype_create", SX_USER_ERROR);
    else
      sx_push (sxDecCtrl, sizeof(EnumTypeElements)/sizeof(SX_ELEMENT), EnumTypeElements, SD_FALSE);    
    }
  else
    sx_pop (sxDecCtrl);
  }

/************************************************************************/
/*			_EnumVal_SEFun					*/
/************************************************************************/

static ST_VOID _EnumVal_SEFun (SX_DEC_CTRL *sxDecCtrl)
  {
SCL_DEC_CTRL *sclDecCtrl;
ST_CHAR EnumVal[MAX_IDENT_LEN];
ST_RET ret;
ST_INT strLen;
ST_BOOLEAN required = SD_FALSE;

  sclDecCtrl = (SCL_DEC_CTRL *) sxDecCtrl->usr;

  if (sxDecCtrl->reason == SX_ELEMENT_START)
    {
    sclDecCtrl->sint = 0;
    
    /* start required attributes */
    required = SD_TRUE;
    ret = scl_get_int_attr (sxDecCtrl, "ord", &sclDecCtrl->sint, required);
    if (ret != SD_SUCCESS)
      {
      return;
      }
    /* end required attributes */
    }
  else /* reason = SX_ELEMENT_END */
    {
    strLen = 0;
    sx_get_string (sxDecCtrl, EnumVal, &strLen);

    ret = scl_enumtype_add_enumval(sclDecCtrl->sclInfo, sclDecCtrl->sint, EnumVal);
    if (ret != SD_SUCCESS)
      scl_stop_parsing (sxDecCtrl, "scl_enumtype_add_enumval", SX_USER_ERROR);
    }
  }

/************************************************************************/
/*			_scl_unknown_el_start				*/
/************************************************************************/

static ST_RET _scl_unknown_el_start (SX_DEC_CTRL *sxDecCtrl, ST_CHAR *tag)
  {
  SXLOG_DEC1 ("SCL PARSE: Unneeded or unknown element '%s'", tag);
  return (SD_SUCCESS);
  }

/************************************************************************/
/*			_scl_unknown_el_end				*/
/************************************************************************/

static ST_RET _scl_unknown_el_end (SX_DEC_CTRL *sxDecCtrl, ST_CHAR *tag)
  {
  return (SD_SUCCESS);
  }


