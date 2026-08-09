/************************************************************************/
/* SISCO SOFTWARE MODULE HEADER *****************************************/
/************************************************************************/
/*	(c) Copyright Systems Integration Specialists Company, Inc.,	*/
/*	2004-2005 All Rights Reserved					*/
/*									*/
/* MODULE NAME : sclproc.c						*/
/* PRODUCT(S)  : MMS-EASE-LITE						*/
/*									*/
/* MODULE DESCRIPTION :							*/
/*	Functions to "post-proccess" information parsed from SCL file.	*/
/*									*/
/* GLOBAL FUNCTIONS DEFINED IN THIS MODULE :				*/
/*			scl2_datatype_create_all			*/
/*			scl2_ld_create_all				*/
/*									*/
/* NOTE: FC must be "ST" "MX" "CO" "SP" "SG" "SE" "SV" "CF" "DC" or "EX"*/
/*									*/
/* MODIFICATION LOG :							*/
/*  Date     Who   Rev     Comments					*/
/* --------  ---  ------   -------------------------------------------  */
/* 09/15/05  JRB    20     Fix spelling.				*/
/* 07/27/05  JRB    19     Don't set OptFlds len=9 (default=10 is good).*/
/*			   Don't set OptFlds bits bufovfl, entryID for URCB.*/
/* 07/25/05  JRB    18     scl2_ld_create_all: Add brcb_bufsize arg.	*/
/* 07/21/05  JRB    17     Set initial vals for LCB, GCB, SCB.		*/
/* 07/11/05  JRB    16     scl2_ld_create_all: Call			*/
/*			   mvl61850_ctl_lastapplerror_create.		*/
/* 06/27/05  JRB    15     Use mvl_nvl_add (mvlu_rpt_nvl_add is obsolete).*/
/* 05/27/05  JRB    14     Construct NVL name from LN & DataSet name	*/
/*			   as 61850-8-1 requires.			*/
/* 05/25/05  JRB    13     Del all code to generate RCB name & just use	*/
/*			   name configured in SCL file (scl_rcb->name).	*/
/*			   Add errflag so if one call to tdladd_string	*/
/*			   fails, subsequent calls fail too.		*/
/* 05/09/05  JRB    12     Chg leaf write functions for SqNum (in BRCB	*/
/*			   & URCB) to u_no_write_allowed.		*/
/* 04/05/05  MDE    11     Supress invalid log messages			*/
/* 03/18/05  JRB    10     Use mvl_max_dyn when creating domains.	*/
/* 02/15/05  JRB    09     Use new generated scl_ld->domName, not	*/
/*			   scl_ld->inst as domain name.			*/
/*			   Use new generated scl_fcda->domName, not	*/
/*			   scl_fcda->ldInst as domain name.		*/
/*			   Use new scl_ln->varName, generated once,	*/
/*			   instead of generating ln_name repeatedly.	*/
/*			   Compute max_num_var for mvl_dom_add call.	*/
/* 01/19/05  JRB    08     Add scl2_dai_set_value_all & use it to init	*/
/*			    data from DOI/SDI/DAI entries in SCL file.	*/
/*			   Fix len on all strncat calls.		*/
/*			   scl2_rcb_create_all: init ln_name just once.	*/
/*			   Improve some logging.			*/
/* 09/01/04  JRB    07     Map Octet64 to OVstring64 (to match 61850-8-1)*/
/* 08/29/04  JRB    06     Chg Quality type back to BVstring13 because	*/
/*			   final IEC-61850-8-1 changed back.		*/
/* 08/19/04  JRB    05     Init return value in scl2_ld_create_all.	*/
/* 07/19/04  JRB    04     Add tdladd_lg, tdladd_go_or_gs.		*/
/* 07/14/04  JRB    03     Chg Quality type to BVstring14.		*/
/* 07/09/04  JRB    02     scl2_ld_create_all: add reportScanRate arg	*/
/*			   to this and lower level functions.		*/
/* 07/02/04  JRB    01     Initial Revision.				*/
/************************************************************************/
#include "glbtypes.h"
#include "sysincs.h"
#include "scl.h"
#include "sx_log.h"
#include "mvl_defs.h"
#include "mvl_uca.h"
#include "mvl_log.h"
#include "str_util.h"	/* for strn..._safe	protos	*/
#include "sx_arb.h"	/* for sxaText.... proto	*/

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = __FILE__;
#endif

typedef struct
  {
  ST_CHAR *tdlptr;	/* ptr to current pos in TDL buffer	*/
  ST_INT len_avail;	/* num bytes left in TDL buffer		*/
  ST_BOOLEAN errflag;	/* Set when first error detected	*/
			/* CALLER MUST init "errflag=SD_FALSE"	*/
  } TDLADD_CTXT;

/* CRITICAL: this struct must be compatible with TDL "lcb_tdl".	*/
/* If either one changes, the other must change to match.	*/
typedef struct
  {
  ST_UINT8 LogEna;		/* Bool	*/
  ST_CHAR LogRef[66];		/* Vstring65	*/
  ST_CHAR DatSet[66];		/* Vstring65	*/
  MMS_BTIME6 OldEntrTim;	/* Btime6	*/
  MMS_BTIME6 NewEntrTim;	/* Btime6	*/
  ST_UINT8 OldEntr[8];		/* Ostring8	*/
  ST_UINT8 NewEntr[8];		/* Ostring8	*/
  MMS_BVSTRING TrgOps;	/* BVstring6 - struct includes 1 byte data. Enough.*/
  ST_UINT32 IntgPd;		/* Ulong	*/
  } MVL61850_LCB_DATA;	/* struct to store data for LCB (IEC Log Control Block)	*/

/* CRITICAL: this struct must be compatible with TDL "gcb_tdl".	*/
/* If either one changes, the other must change to match.	*/
typedef struct
  {
  ST_BOOLEAN GoEna;
  ST_CHAR GoID[66];
  ST_CHAR DatSet[66];
  ST_UINT32 ConfRev;
  ST_BOOLEAN NdsCom;
  struct
    {
    ST_UCHAR Addr[6];
    ST_UINT8 PRIORITY;
    ST_UINT16 VID;
    ST_UINT16 APPID;
    } DstAddress;
  } MVL61850_GCB_DATA;	/* struct to store data for GCB (GOOSE Control Block)	*/

/* CRITICAL: this struct must be compatible with TDL "scb_tdl".	*/
/* If either one changes, the other must change to match.	*/
typedef struct
  {
  ST_BOOLEAN GsEna;
  ST_CHAR GsID[66];
  ST_CHAR DNALabels[32][66];
  ST_CHAR UserSTLabels[128][66];
  struct
    {
    ST_CHAR GsID[66];
    MMS_BTIME6 t;
    ST_UINT32 SqNum;
    ST_UINT32 StNum;
    ST_UINT32 TAL;
    ST_UINT32 usec;
    ST_UINT16 PhsID;
    ST_UCHAR DNA[8];
    ST_UCHAR UserST[32];
    } LSentData;
  } MVL61850_SCB_DATA;	/* struct to store data for SCB (GSSE Control Block)	*/

/************************************************************************/
/* Fixed TDL for defining IEC Unbuffered Report Control Block (urcb)	*/
/************************************************************************/
ST_CHAR *urcb_tdl = "{\
(RptID)Vstring65,\
(RptEna)Bool,\
(Resv)Bool,\
(DatSet)Vstring65,\
(ConfRev)Ulong,\
(OptFlds)BVstring10,\
(BufTim)Ulong,\
(SqNum)Ubyte,\
(TrgOps)BVstring6,\
(IntgPd)Ulong,\
(GI)Bool\
},\n";	/* TDL for IEC Unbuffered Report Control Block	*/

/************************************************************************/
/* Fixed TDL for defining IEC Unbuffered Report Control Block (urcb)	*/
/************************************************************************/
ST_CHAR *brcb_tdl = "{\
(RptID)Vstring65,\
(RptEna)Bool,\
(DatSet)Vstring65,\
(ConfRev)Ulong,\
(OptFlds)BVstring10,\
(BufTim)Ulong,\
(SqNum)Ushort,\
(TrgOps)BVstring6,\
(IntgPd)Ulong,\
(GI)Bool,\
(PurgeBuf)Bool,\
(EntryID)Ostring8,\
(TimeofEntry)Btime6\
},\n";	/* TDL for IEC Buffered Report Control Block	*/

/************************************************************************/
/* STATIC FUNCTION PROTOTYPES						*/
/* Need prototypes for these static functions because tdladd_da_struct	*/
/* calls tdladd_da_or_bda and vice versa.				*/
/* Other static functions are just defined in the order they are needed	*/
/* so prototypes are not needed.					*/
/************************************************************************/
static ST_RET tdladd_da_struct (
	TDLADD_CTXT *tdl_ctxt,
	SCL_INFO *scl_info,
	ST_CHAR *type_id);
static ST_RET tdladd_da_or_bda (
	TDLADD_CTXT *tdl_ctxt,
	SCL_INFO *scl_info,
	ST_CHAR *name,		/* DA or BDA name	*/
	ST_CHAR *bType,		/* DA or BDA bType	*/
	ST_CHAR *type,		/* DA or BDA type	*/
	ST_UINT count);		/* DA or BDA count	*/

/************************************************************************/
/*			unique_type_name				*/
/* Create unique type name for a LN.					*/
/* NOTE: do not use '$'. This will confuse "mvlu_set_leaf_param".	*/ 
/************************************************************************/
ST_VOID unique_type_name (SCL_LD *scl_ld, SCL_LN *scl_ln,
                          ST_CHAR *type_name, ST_INT type_name_size)
  {	/* Create unique type name for this LN.	*/
  strncpy_safe (type_name, scl_ld->inst, type_name_size-1);	/* domain name	*/
  strncat_safe (type_name, scl_ln->prefix,  type_name_size-1-strlen(type_name));
  strncat_safe (type_name, scl_ln->lnClass, type_name_size-1-strlen(type_name));
  strncat_safe (type_name, scl_ln->inst,    type_name_size-1-strlen(type_name));
  }
/************************************************************************/
/*			scl_find_dotype					*/
/************************************************************************/
static SCL_DOTYPE *scl_find_dotype (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *type_id)
  {
SCL_DOTYPE *scl_dotype;

  for (scl_dotype = (SCL_DOTYPE *) list_find_last ((DBL_LNK *) scl_info->doTypeHead);
       scl_dotype != NULL;
       scl_dotype = (SCL_DOTYPE *) list_find_prev ((DBL_LNK *) scl_info->doTypeHead, (DBL_LNK *) scl_dotype))
    {
    if (strcmp (scl_dotype->id, type_id) ==0)
      return (scl_dotype);
    }
  return (NULL);	/* match not found	*/
  }
/************************************************************************/
/*			scl_find_datype					*/
/************************************************************************/
static SCL_DATYPE *scl_find_datype (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *type_id)
  {
SCL_DATYPE *scl_datype;

  for (scl_datype = (SCL_DATYPE *) list_find_last ((DBL_LNK *) scl_info->daTypeHead);
       scl_datype != NULL;
       scl_datype = (SCL_DATYPE *) list_find_prev ((DBL_LNK *) scl_info->daTypeHead, (DBL_LNK *) scl_datype))
    {
    if (strcmp (scl_datype->id, type_id) ==0)
      return (scl_datype);
    }
  return (NULL);	/* match not found	*/
  }
/************************************************************************/
/************************************************************************/
static SCL_DATASET *scl_find_dataset (
	SCL_LN *scl_ln,
	ST_CHAR *dataset_name)
  {
SCL_DATASET *scl_dataset;

  for (scl_dataset = (SCL_DATASET *) list_find_last ((DBL_LNK *) scl_ln->datasetHead);
       scl_dataset != NULL;
       scl_dataset = (SCL_DATASET *) list_find_prev ((DBL_LNK *) scl_ln->datasetHead, (DBL_LNK *) scl_dataset))
    {
    if (strcmp (scl_dataset->name, dataset_name) ==0)
      return (scl_dataset);
    }
  return (NULL);	/* match not found	*/
  }
/************************************************************************/
/*			btype_to_raw_tdl					*/
/************************************************************************/
static ST_CHAR *btype_to_raw_tdl (ST_CHAR *btype)
  {
  if (strcmp (btype, "BOOLEAN") == 0)
    return ("Bool");
  if (strcmp (btype, "INT8") == 0)
    return ("Byte");
  if (strcmp (btype, "INT16") == 0)
    return ("Short");
  if (strcmp (btype, "INT32") == 0)
    return ("Long");
  if (strcmp (btype, "INT8U") == 0)
    return ("Ubyte");
  if (strcmp (btype, "INT16U") == 0)
    return ("Ushort");
  if (strcmp (btype, "INT32U") == 0)
    return ("Ulong");
  if (strcmp (btype, "FLOAT32") == 0)
    return ("Float");
  if (strcmp (btype, "FLOAT64") == 0)
    return ("Double");
  if (strcmp (btype, "Dbpos") == 0)
    return ("Bstring2");
  if (strcmp (btype, "Tcmd") == 0)
    return ("Bstring2");
  if (strcmp (btype, "Quality") == 0)
    return ("BVstring13");
  if (strcmp (btype, "Timestamp") == 0)
    return ("Utctime");
  if (strcmp (btype, "VisString32") == 0)    
    return ("Vstring32");
  if (strcmp (btype, "VisString64") == 0)
    return ("Vstring64");
  if (strcmp (btype, "VisString255") == 0)
    return ("Vstring255");
  if (strcmp (btype, "Octet64") == 0)
    return ("OVstring64");	/* 61850-8-1 says all octet strings are variable length*/
  if (strcmp (btype, "EntryTime") == 0)
    return ("Btime6");
  if (strcmp (btype, "Unicode255") == 0)
    return ("UTF8Vstring255");
  return (NULL);	/* ERROR: Btype not recognized	*/
  }
/************************************************************************/
/*			tdladd_string					*/
/* NOTE: When an error is detected, errflag is set in TDLADD_CTXT.	*/
/*       Then all subsequent calls will fail for this TDLADD_CTXT.	*/
/************************************************************************/
static ST_RET tdladd_string (
	TDLADD_CTXT *tdl_ctxt,
	ST_CHAR *text_to_add)
  {
ST_INT len_added;
  /* If error already detected, just return without logging.	*/
  if (tdl_ctxt->errflag)
    return (SD_FAILURE);

  /* Remove "," before end of array. Is there a better way?	*/
  if (*text_to_add == ']' && *(tdl_ctxt->tdlptr-1) == ',')
    {
    tdl_ctxt->tdlptr -= 1;
    tdl_ctxt->len_avail += 1;
    }
  len_added = strlen (text_to_add);

  if (len_added > tdl_ctxt->len_avail)
    {
    SXLOG_ERR1 ("Not enough room in TDL buffer to add string='%s'", text_to_add);
    tdl_ctxt->errflag = SD_TRUE;
    return (SD_FAILURE);	/* not enough space left to add this	*/
    }
  strcpy (tdl_ctxt->tdlptr, text_to_add);
  tdl_ctxt->tdlptr += len_added;
  tdl_ctxt->len_avail -= len_added;
  return (SD_SUCCESS);
  }
/************************************************************************/
/*			tdladd_sdo					*/
/* NOTE: if (error) returned, caller should break out of loop.		*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET tdladd_sdo (
	TDLADD_CTXT *tdl_ctxt,
	SCL_INFO *scl_info,
	ST_CHAR *FC,		/* FC to match	*/
	ST_CHAR *name,		/* SDO name	*/
	ST_CHAR *type)		/* SDO type	*/
  {
SCL_DOTYPE *scl_dotype;
SCL_DA *scl_da;
ST_CHAR work_buf [100];		/* temporary buffer for writing TDL	*/
ST_RET retcode;
ST_CHAR *save_start;			/* to save initial ptr		*/
ST_INT save_avail;			/* to save initial len avail	*/
ST_CHAR *save_ptr_after_head;	/* to save ptr after header written	*/

  /* Save initial ptr and len available.	*/
  save_start = tdl_ctxt->tdlptr;
  save_avail = tdl_ctxt->len_avail;

  /* First add SDO name (passed to this funct). May need rollback later	*/
  sprintf (work_buf, "(%s){", name);
  if (tdladd_string (tdl_ctxt, work_buf)!=SD_SUCCESS)
    return (SD_FAILURE);	/* error (already logged)	*/

  save_ptr_after_head = tdl_ctxt->tdlptr;	/* save ptr after header written*/

  /* Find DOType whose "id" matches the SDO "type".	*/
  scl_dotype = scl_find_dotype (scl_info, type);
  if (scl_dotype)
    {
    /* Find all DA or SDO in this DO that match the FC	*/
    /* NOTE: linked list is in reverse order from data in SCL file,	*/
    /*     so get off list in reverse order.				*/
    for (scl_da = (SCL_DA *) list_find_last ((DBL_LNK *) scl_dotype->daHead);
         scl_da != NULL;
         scl_da = (SCL_DA *) list_find_prev ((DBL_LNK *) scl_dotype->daHead, (DBL_LNK *) scl_da))
      {
      if (scl_da->objtype == SCL_OBJTYPE_SDO)
        {		/* ERROR: just break & ret NULL	*/	
        SXLOG_ERR1 ("SDO named '%s' defined inside another SDO: not supported.", scl_da->name);
        return (SD_FAILURE);	/* error	*/
        }
      else
        {	/* objtype must be SCL_OBJTYPE_DA	*/
        if (strcmp (scl_da->fc, FC) == 0)	/* FC of this DA matches FC	*/
          {
          retcode = tdladd_da_or_bda (tdl_ctxt, scl_info, scl_da->name, scl_da->bType,
                    scl_da->type, scl_da->count);
          if (retcode != SD_SUCCESS)	/* error (already logged)	*/
            return (retcode);			/* error	*/
          }
        }
      }	/* end "for (scl_da...)" loop	*/
   
    }
  else
    {
    SXLOG_ERR1 ("SDO type '%s' cannot be found", type);
    return (SD_FAILURE);	/* error	*/
    }

  if (tdl_ctxt->tdlptr > save_ptr_after_head)
    {		/* tdl was added. Finish it.	*/
    if (tdladd_string (tdl_ctxt, "},\n")!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/
    }
  else
    {				/* SDO is empty so rollback changes	*/
    tdl_ctxt->tdlptr = save_start;		/* restore orig ptr		*/
    tdl_ctxt->len_avail = save_avail;	/* restore orig len		*/
    *save_start = '\0';			/* write NULL at orig ptr	*/
    }
  return (SD_SUCCESS);	/* only successful return	*/
  }
/************************************************************************/
/*			tdladd_da_or_bda				*/
/* NOTE: if (error) returned, caller should break out of loop.	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET tdladd_da_or_bda (
	TDLADD_CTXT *tdl_ctxt,
	SCL_INFO *scl_info,
	ST_CHAR *name,		/* DA or BDA name	*/
	ST_CHAR *bType,		/* DA or BDA bType	*/
	ST_CHAR *type,		/* DA or BDA type	*/
	ST_UINT count)		/* DA or BDA count	*/
  {
ST_CHAR work_buf [100];		/* temporary buffer for writing TDL	*/
ST_RET retcode;
ST_CHAR *save_start;			/* to save initial ptr		*/
ST_INT save_avail;			/* to save initial len avail	*/
ST_CHAR *raw_tdl;

  /* Save initial ptr and len available.	*/
  save_start = tdl_ctxt->tdlptr;
  save_avail = tdl_ctxt->len_avail;

  /* Add DA or BDA name for ANY "bType"	*/
  sprintf (work_buf, "(%s)", name);
  if (tdladd_string (tdl_ctxt, work_buf)!=SD_SUCCESS)
    return (SD_FAILURE);	/* error (already logged)	*/

  /* If count!=0, this is array.	*/
  if (count)
    {				/* this DA is array	*/
    sprintf (work_buf, "[%u:", count);
    if (tdladd_string (tdl_ctxt, work_buf)!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/
    }

  /* Add different text depending on "bType" (Struct, Enum, or BasicType).	*/
  if (strcmp (bType, "Struct") == 0)
    {
    /* NOTE: this may cause recursion		*/
    /* (i.e. tdladd_da_struct may call tdladd_da_or_bda).*/
    retcode = tdladd_da_struct (tdl_ctxt, scl_info, type);
    if (retcode != SD_SUCCESS)
      {
      SXLOG_ERR1 ("SCL ERROR: Can't create TDL for BDA Struct type=%s", type);
      return (retcode);
      }
    }
  else if (strcmp (bType, "Enum") == 0)
    {
    /* DEBUG: for now assume all enums are 8-bit	*/
    /* Someday may need to chk for maximum "EnumVal ord" to determine # of bits	*/
    if (tdladd_string (tdl_ctxt, "Byte,")!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/
    }
  else
    {				/* must be BasicType, convert to raw TDL*/
    /* NOTE: converting these to raw TDL makes later conversion	*/
    /*       from TDL to RUNTIME_TYPE much more efficient.	*/
    raw_tdl = btype_to_raw_tdl (bType);
    if (raw_tdl == NULL)
      {
      SXLOG_ERR2 ("Unrecognized bType=%s for DA or BDA name=%s", bType, name);
      return (SD_FAILURE);	/* error (already logged)	*/
      }

    if (tdladd_string (tdl_ctxt, raw_tdl)!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/

    if (tdladd_string (tdl_ctxt, ",")!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/
    }

  /* If count!=0, this is array.	*/
  if (count)
    {				/* this BDA is array	*/
    if (tdladd_string (tdl_ctxt, "],")!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/
    }

  assert (strlen(save_start));	/* must never never be empty	*/
  return (SD_SUCCESS);	/* only successful return	*/
  }
/************************************************************************/
/*			tdladd_da_struct				*/
/* Concatinate the TDL for DA that is "Struct".				*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET tdladd_da_struct (
	TDLADD_CTXT *tdl_ctxt,
	SCL_INFO *scl_info,
	ST_CHAR *type_id)
  {
SCL_DATYPE *scl_datype;
SCL_BDA *scl_bda;
ST_RET retcode;
ST_CHAR *save_start;			/* to save initial ptr		*/
ST_INT save_avail;			/* to save initial len avail	*/

  /* Save initial ptr and len available.	*/
  save_start = tdl_ctxt->tdlptr;
  save_avail = tdl_ctxt->len_avail;

  scl_datype = scl_find_datype (scl_info, type_id);
  if (scl_datype)
    {
    if (tdladd_string (tdl_ctxt, "{")!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/

    /* Add TDL for all BDA in this DAType.	*/
    /* NOTE: linked list is in reverse order from data in SCL file,	*/
    /*     so get off list in reverse order.				*/
    for (scl_bda = (SCL_BDA *) list_find_last ((DBL_LNK *) scl_datype->bdaHead);
         scl_bda != NULL;
         scl_bda = (SCL_BDA *) list_find_prev ((DBL_LNK *) scl_datype->bdaHead, (DBL_LNK *) scl_bda))
      {
      retcode = tdladd_da_or_bda (tdl_ctxt, scl_info, scl_bda->name, scl_bda->bType,
              scl_bda->type, scl_bda->count);
      if (retcode != SD_SUCCESS)	/* error (already logged)	*/
        return (retcode);			/* error	*/
      }	/* end "for (scl_bda...)" loop	*/

    if (tdladd_string (tdl_ctxt, "},")!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/
    }
  else
    {
    SXLOG_ERR1 ("SCL ERROR: DAType id=%s not found", type_id);
    return (SD_FAILURE);	/* error	*/
    }

  return (SD_SUCCESS);	/* only successful return	*/
  }
/************************************************************************/
/*			tdladd_do					*/
/* Concatinate the TDL for one DO to the specified buffer "tdlbuf".	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET tdladd_do (
	TDLADD_CTXT *tdl_ctxt,
	char *FC,
	SCL_INFO *scl_info,
	ST_CHAR *do_name,
	SCL_DOTYPE *scl_dotype)
  {
SCL_DA *scl_da;
ST_CHAR work_buf [100];		/* temporary buffer for writing TDL	*/
ST_RET retcode;
ST_CHAR *save_start;			/* to save initial ptr		*/
ST_INT save_avail;			/* to save initial len avail	*/
ST_CHAR *save_ptr_after_head;	/* to save ptr after header written	*/

  /* Save initial ptr and len available.	*/
  save_start = tdl_ctxt->tdlptr;
  save_avail = tdl_ctxt->len_avail;

  sprintf (work_buf, "(%s){", do_name);
  assert (strlen (work_buf) < sizeof (work_buf));

  if (tdladd_string (tdl_ctxt, work_buf)!=SD_SUCCESS)
    return (SD_FAILURE);	/* error (already logged)	*/

  save_ptr_after_head = tdl_ctxt->tdlptr;	/* save ptr after header written*/

  /* Find all DA or SDO in this DO that match the FC	*/
  /* NOTE: linked list is in reverse order from data in SCL file,	*/
  /*     so get off list in reverse order.				*/
  for (scl_da = (SCL_DA *) list_find_last ((DBL_LNK *) scl_dotype->daHead);
       scl_da != NULL;
       scl_da = (SCL_DA *) list_find_prev ((DBL_LNK *) scl_dotype->daHead, (DBL_LNK *) scl_da))
    {
    if (scl_da->objtype == SCL_OBJTYPE_SDO)
      {
      /* Only "name" and "type" used for SDO.	*/
      retcode = tdladd_sdo (tdl_ctxt, scl_info, FC, scl_da->name, scl_da->type);
      if (retcode != SD_SUCCESS)		/* error (already logged)	*/
        return (retcode);			/* error	*/
      }
    else
      {	/* objtype must be SCL_OBJTYPE_DA	*/
      if (strcmp (scl_da->fc, FC) == 0)	/* FC of this DA matches FC	*/
        {
        retcode = tdladd_da_or_bda (tdl_ctxt, scl_info, scl_da->name, scl_da->bType,
                  scl_da->type, scl_da->count);
        if (retcode != SD_SUCCESS)	/* error (already logged)	*/
          return (retcode);			/* error	*/
        }
      }
    }	/* end "for (scl_da...)" loop	*/

  if (tdl_ctxt->tdlptr > save_ptr_after_head)
    {		/* tdl was added. Finish it.	*/
    if (tdladd_string (tdl_ctxt, "},\n")!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/
    }
  else
    {				/* DO is empty so rollback changes	*/
    tdl_ctxt->tdlptr = save_start;		/* restore orig ptr		*/
    tdl_ctxt->len_avail = save_avail;	/* restore orig len		*/
    *save_start = '\0';			/* write NULL at orig ptr	*/
    }

  return (SD_SUCCESS);	/* only successful return	*/
  }
/************************************************************************/
/*			tdladd_fc					*/
/* RETURNS:	SD_SUCCESS or error code				*/
/* Add the TDL for one FC at the current pointer (tdl_ctxt->tdlptr).	*/
/* Increase (tdl_ctxt->tdlptr) by the number of bytes added.		*/
/* Decrease (tdl_ctxt->len_avail) by the number of bytes added.		*/
/************************************************************************/
static ST_RET tdladd_fc (
	TDLADD_CTXT *tdl_ctxt,
	ST_CHAR *FC,
	SCL_INFO *scl_info,
	SCL_LNTYPE *scl_lntype)
  {
SCL_DO *scl_do;
SCL_DOTYPE *scl_dotype;
ST_CHAR work_buf [100];		/* temporary buffer for writing TDL	*/
ST_RET retcode;
ST_CHAR *save_start;			/* to save initial ptr		*/
ST_INT save_avail;			/* to save initial len avail	*/
ST_CHAR *save_ptr_after_head;	/* to save ptr after header written	*/

  /* Save initial ptr and len available.	*/
  save_start = tdl_ctxt->tdlptr;
  save_avail = tdl_ctxt->len_avail;

  /* Add component name for this FC. May have to remove later if no DA's found*/
  sprintf (work_buf, "(%s){\n", FC);
  assert (strlen (work_buf) < sizeof (work_buf));
  if (tdladd_string (tdl_ctxt, work_buf)!=SD_SUCCESS)
    return (SD_FAILURE);

  save_ptr_after_head = tdl_ctxt->tdlptr;	/* save ptr after header written*/

  /* NOTE: linked list is in reverse order from data in SCL file,	*/
  /*     so get off list in reverse order.				*/
  for (scl_do = (SCL_DO *) list_find_last ((DBL_LNK *) scl_lntype->doHead);
       scl_do != NULL;
       scl_do = (SCL_DO *) list_find_prev ((DBL_LNK *) scl_lntype->doHead, (DBL_LNK *) scl_do))
    {
    /* Find DOType for this DO.	*/
    scl_dotype = scl_find_dotype (scl_info, scl_do->type);
    if (scl_dotype)	/* found DOType	*/
      {
      retcode = tdladd_do (tdl_ctxt, FC, scl_info, scl_do->name, scl_dotype);
      if (retcode != SD_SUCCESS)
        {
        SXLOG_ERR1 ("ERROR adding TDL for DO='%s'", scl_do->name);
        return (retcode);
        }
      }
    else
      {	/* can't find DOType for this DO. Cannot continue.	*/
      SXLOG_ERR2 ("Cannot find DOType='%s' for DO='%s'.",
                    scl_do->type, scl_do->name);
      return (SD_FAILURE);
      }
    }	/* end "for (scl_do...)" loop	*/

  if (tdl_ctxt->tdlptr > save_ptr_after_head)
    {		/* tdl was added. Finish it.	*/
    /* add ending text "},\n"	*/
    if (tdladd_string (tdl_ctxt, "},\n")!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/
    }
  else
    {				/* FC is empty so rollback changes	*/
    tdl_ctxt->tdlptr = save_start;		/* restore orig ptr		*/
    tdl_ctxt->len_avail = save_avail;	/* restore orig len		*/
    *save_start = '\0';			/* write NULL at orig ptr	*/
    }

  return (SD_SUCCESS);		/* this is only "good" return	*/
  }	/* end tdladd_fc	*/
/************************************************************************/
/*			tdladd_rp_or_br					*/
/* RETURNS:	SD_SUCCESS or error code				*/
/* Add the TDL for special FC=RP or FC=BR at the current pointer	*/
/* (tdl_ctxt->tdlptr).							*/
/* Increase (tdl_ctxt->tdlptr) by the number of bytes added.		*/
/* Decrease (tdl_ctxt->len_avail) by the number of bytes added.		*/
/* CRITICAL: Last arg "buffered" must be SD_TRUE or SD_FALSE (other	*/
/*           non-zero values NOT treated the same as SD_TRUE).		*/
/************************************************************************/
static ST_RET tdladd_rp_or_br (
	TDLADD_CTXT *tdl_ctxt,
	SCL_INFO *scl_info,
	SCL_LNTYPE *scl_lntype,
	SCL_LN *scl_ln,
	ST_BOOLEAN buffered)	/* SD_TRUE to add "buffered" reports	*/
				/* SD_FALSE to add "unbuffered" reports	*/
				/* CRITICAL: no other values allowed	*/
  {
SCL_RCB *scl_rcb;
ST_INT count = 0;
SCL_RCB_COUNTERS scl_rcb_counters;
SCL_DATASET *scl_dataset;
ST_RET retcode = SD_SUCCESS;

  /* CRITICAL: start with all 0 in struct.	*/
  memset (&scl_rcb_counters, 0, sizeof (scl_rcb_counters));

  for (scl_rcb = (SCL_RCB *) list_find_last ((DBL_LNK *) scl_ln->rcbHead);
       scl_rcb != NULL;
       scl_rcb = (SCL_RCB *) list_find_prev ((DBL_LNK *) scl_ln->rcbHead, (DBL_LNK *) scl_rcb))
    {
    /* If RCB doesn't match the kind we're looking for, ignore it.	*/
    if (scl_rcb->buffered != buffered)
      continue;

    scl_dataset = scl_find_dataset (scl_ln, scl_rcb->datSet);
    if (scl_dataset == NULL)
      {
      SXLOG_ERR1 ("tdladd_rp_or_br: datSet='%s' not found", scl_rcb->datSet);
      return (SD_FAILURE);
      }

    /* NOTE: if NOT the type we're looking for, never get here (see 'continue' above)*/
    /* NOTE: don't chk every tdladd.. return. If one call fails, subsequent calls fail too.*/
    if (buffered)	/* looking for buffered & this is buffered	*/
      {
      if (count==0)
        tdladd_string (tdl_ctxt, "(BR){\n");	/* first one needs (BR)	*/
      }
    else		/* looking for unbuffered & this is unbuffered	*/
      {
      if (count==0)
        tdladd_string (tdl_ctxt, "(RP){\n");	/* first one needs (RP)	*/
      }
    tdladd_string (tdl_ctxt, "(");
    tdladd_string (tdl_ctxt, scl_rcb->name);

    if (tdladd_string (tdl_ctxt, ")")!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/

    /* NOTE: if NOT the type we're looking for, never get here (see 'continue' above)*/
    if (buffered)	/* looking for buffered & this is buffered	*/
      retcode = tdladd_string (tdl_ctxt, brcb_tdl);
    else		/* looking for unbuffered & this is unbuffered	*/
      retcode = tdladd_string (tdl_ctxt, urcb_tdl);

    if (retcode)		/* if error, stop	*/
      return (retcode);	

    count++;	/* increment count of rcb	*/
    }	/* end loop	*/

  /* If any found, add ending text.	*/
  if (count>0)
    retcode = tdladd_string (tdl_ctxt, "},\n");

  return (retcode);	/* NOTE: may have returned sooner on some errors*/
  }	/* end tdladd_rp_or_br	*/

/************************************************************************/
/*			tdladd_lg					*/
/* RETURNS:	SD_SUCCESS or error code				*/
/* Add the TDL for special FC=LG at the current pointer (tdl_ctxt->tdlptr).*/
/* Increase (tdl_ctxt->tdlptr) by the number of bytes added.		*/
/* Decrease (tdl_ctxt->len_avail) by the number of bytes added.		*/
/* NOTE: OptFlds in 61850-7-2 not mapped to MMS.			*/
/************************************************************************/
ST_CHAR *lcb_tdl = "{\
(LogEna)Bool,\
(LogRef)Vstring65,\
(DatSet)Vstring65,\
(OldEntrTim)Btime6,\
(NewEntrTim)Btime6,\
(OldEntr)Ostring8,\
(NewEntr)Ostring8,\
(TrgOps)BVstring6,\
(IntgPd)Ulong,\
},\n";	/* TDL for LCB (IEC Log Control Block)	*/

static ST_RET tdladd_lg (
	TDLADD_CTXT *tdl_ctxt,
	SCL_INFO *scl_info,
	SCL_LNTYPE *scl_lntype,
	SCL_LN *scl_ln)
  {
SCL_LCB *scl_lcb;
ST_INT count = 0;
SCL_DATASET *scl_dataset;
ST_RET retcode = SD_SUCCESS;

  for (scl_lcb = (SCL_LCB *) list_find_last ((DBL_LNK *) scl_ln->lcbHead);
       scl_lcb != NULL;
       scl_lcb = (SCL_LCB *) list_find_prev ((DBL_LNK *) scl_ln->lcbHead, (DBL_LNK *) scl_lcb))
    {
    scl_dataset = scl_find_dataset (scl_ln, scl_lcb->datSet);
    if (scl_dataset == NULL)
      {
      SXLOG_ERR1 ("tdladd_lg: datSet='%s' not found", scl_lcb->datSet);
      return (SD_FAILURE);
      }

    if (count==0)
      retcode = tdladd_string (tdl_ctxt, "(LG){\n(");	/* first one needs (LG)	*/
    else
      retcode = tdladd_string (tdl_ctxt, "(");

    if (retcode)		/* if error, stop	*/
      return (retcode);

    /* Add lcb name as component name.*/  
    if (tdladd_string (tdl_ctxt, scl_lcb->name)!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/

    if (tdladd_string (tdl_ctxt, ")")!=SD_SUCCESS)	/* add end of comp name	*/
      return (SD_FAILURE);	/* error (already logged)	*/

    retcode = tdladd_string (tdl_ctxt, lcb_tdl);

    if (retcode)		/* if error, stop	*/
      return (retcode);	

    count++;	/* increment count of lcb	*/
    }	/* end loop	*/

  /* If any found, add ending text.	*/
  if (count>0)
    retcode = tdladd_string (tdl_ctxt, "},\n");

  return (retcode);	/* NOTE: may have returned sooner on some errors*/
  }	/* end tdladd_lg	*/

/************************************************************************/
/*			tdladd_go_or_gs					*/
/* RETURNS:	SD_SUCCESS or error code				*/
/* Add the TDL for special FC=GO or FC=GS at the current pointer	*/
/* (tdl_ctxt->tdlptr).							*/
/* Increase (tdl_ctxt->tdlptr) by the number of bytes added.		*/
/* Decrease (tdl_ctxt->len_avail) by the number of bytes added.		*/
/************************************************************************/
ST_CHAR *gcb_tdl = "{\
(GoEna)Bool,\
(GoID)Vstring65,\
(DatSet)Vstring65,\
(ConfRev)Ulong,\
(NdsCom)Bool,\
(DstAddress) {\
  (Addr)Ostring6,\
  (PRIORITY)Ubyte,\
  (VID)Ushort,\
  (APPID)Ushort,\
},\
},\n";	/* TDL for GCB (GOOSE Control Block)	*/

ST_CHAR *scb_tdl = "{\
(GsEna)Bool,\
(GsID)Vstring65,\
(DNALabels)[32:Vstring65],\
(UserSTLabels)[128:Vstring65],\
(LSentData) {\
  (GsID)Vstring65,\
  (t)Btime6,\
  (SqNum)Ulong,\
  (StNum)Ulong,\
  (TAL)Ulong,\
  (usec)Ulong,\
  (PhsID)Ushort,\
  (DNA)Bstring64,\
  (UserST)Bstring256,\
},\
},\n";	/* TDL for SCB (GSSE Control Block)	*/

static ST_RET tdladd_go_or_gs (
	TDLADD_CTXT *tdl_ctxt,
	SCL_INFO *scl_info,
	SCL_LNTYPE *scl_lntype,
	SCL_LN *scl_ln,
	ST_BOOLEAN isGoose)	/* SD_TRUE to add GOOSE (FC=GO)		*/
				/* SD_FALSE to add GSSE (FC=GS)		*/
				/* CRITICAL: no other values allowed	*/
  {
SCL_GCB *scl_gcb;
ST_INT count = 0;
SCL_DATASET *scl_dataset;
ST_RET retcode = SD_SUCCESS;

  for (scl_gcb = (SCL_GCB *) list_find_last ((DBL_LNK *) scl_ln->gcbHead);
       scl_gcb != NULL;
       scl_gcb = (SCL_GCB *) list_find_prev ((DBL_LNK *) scl_ln->gcbHead, (DBL_LNK *) scl_gcb))
    {
    /* If GCB doesn't match the kind we're looking for, ignore it.	*/
    if (scl_gcb->isGoose != isGoose)
      continue;

    /* NOTE: if NOT the type we're looking for, never get here (see 'continue' above)*/
    if (scl_gcb->isGoose)
      {
      /* GOOSE needs dataset. Find it now.	*/
      scl_dataset = scl_find_dataset (scl_ln, scl_gcb->datSet);
      if (scl_dataset == NULL)
        {
        SXLOG_ERR1 ("tdladd_go_or_gs: datSet='%s' not found", scl_gcb->datSet);
        return (SD_FAILURE);
        }

      if (count==0)
        retcode = tdladd_string (tdl_ctxt, "(GO){\n(");	/* first one needs (GO)	*/
      else
        retcode = tdladd_string (tdl_ctxt, "(");
      }
    else
      {
      if (count==0)
        retcode = tdladd_string (tdl_ctxt, "(GS){\n(");	/* first one needs (GS)	*/
      else
        retcode = tdladd_string (tdl_ctxt, "(");
      }

    if (retcode)		/* if error, stop	*/
      return (retcode);

    /* Add gcb name as component name.*/  
    if (tdladd_string (tdl_ctxt, scl_gcb->name)!=SD_SUCCESS)
      return (SD_FAILURE);	/* error (already logged)	*/

    if (tdladd_string (tdl_ctxt, ")")!=SD_SUCCESS)	/* add end of comp name	*/
      return (SD_FAILURE);	/* error (already logged)	*/

    /* NOTE: if NOT the type we're looking for, never get here (see 'continue' above)*/
    if (scl_gcb->isGoose)	/* looking for GOOSE & this is GOOSE	*/
      retcode = tdladd_string (tdl_ctxt, gcb_tdl);
    else			/* looking for GSSE & this is GSSE	*/
      retcode = tdladd_string (tdl_ctxt, scb_tdl);

    if (retcode)		/* if error, stop	*/
      return (retcode);	

    count++;	/* increment count of gcb	*/
    }	/* end loop	*/

  /* If any found, add ending text.	*/
  if (count>0)
    retcode = tdladd_string (tdl_ctxt, "},\n");

  return (retcode);	/* NOTE: may have returned sooner on some errors*/
  }	/* end tdladd_go_or_gs	*/

/************************************************************************/
/*			scl2_datatype_create				*/
/* Create MMS Data type for one Logical Node Type (LNodeType)		*/
/* defined in SCL.							*/
/* This function needs a user buffer for constructing TDL strings.	*/
/* TDL is generated by calling "tdladd_*" functions. A ptr to a		*/
/* TDLADD_CTXT structure is passed to each "tdladd_*" function.		*/
/* The structure is used to keep track of the current ptr in the TDL	*/
/* buffer and the space remaining in the buffer.			*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_datatype_create (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	SCL_LNTYPE *scl_lntype,	/* info for this LNType			*/
	ST_CHAR *tdlbuf,	/* buffer to use for constructing TDL	*/
				/* reused for each LNType in list	*/
	size_t tdlbuflen,	/* len of tdlbuf buffer in bytes	*/
	SCL_LD *scl_ld_special,	/* LD containing LN with "special stuff"*/
				/* (i.e. ReportControl, LogControl, etc)*/
				/* NULL if nothing special in LN.	*/
	SCL_LN *scl_ln_special)	/* LN with "special stuff"		*/
				/* NULL if nothing special in LN.	*/
  {
ST_RET retcode;
ST_INT type_id;
TDLADD_CTXT tdl_ctxt;
MVL_TYPE_CTRL *type_ctrl;
ST_CHAR type_name[MAX_IDENT_LEN+2];	/* one extra byte for NULL, another to catch if limit exceeded*/

  /* Generate type_name.	*/
  if (scl_ln_special)
    {	/* Create unique type name for this LN.	*/
    unique_type_name (scl_ld_special, scl_ln_special, type_name, sizeof(type_name));
    }
  else
    strcpy (type_name, scl_lntype->id);	/* no RCBs. Use LNType "id".*/

/* Go through all linked lists and create COMPLETE TDL.	*/
/* NOTE: order of FC specified in 61850-8-1 (section 6.1.3).	*/

  /* Initialize tdl_ctxt struct.	*/
  tdl_ctxt.tdlptr = tdlbuf;
  tdl_ctxt.len_avail = tdlbuflen;
  tdl_ctxt.errflag = SD_FALSE;

  /* NOTE: SCL only allows "ST" "MX" "CO" "SP" "SG" "SE" "SV" "CF" "DC" "EX".*/
  /*       "RP", "LG", and "BR" are special cases.			*/
  do
    {	/* "do-while" loop: only needed so we can break on first error.	*/
    /* if any tdladd_* call fails, break and return error.	*/
    if ((retcode = tdladd_string (&tdl_ctxt, "{\n")) != SD_SUCCESS)
      break;
    if ((retcode = tdladd_fc (&tdl_ctxt, "MX", scl_info, scl_lntype)) != SD_SUCCESS)
      break;
    if ((retcode = tdladd_fc (&tdl_ctxt, "ST", scl_info, scl_lntype)) != SD_SUCCESS)
      break;
    if ((retcode = tdladd_fc (&tdl_ctxt, "CO", scl_info, scl_lntype)) != SD_SUCCESS)
      break;
    if ((retcode = tdladd_fc (&tdl_ctxt, "CF", scl_info, scl_lntype)) != SD_SUCCESS)
      break;
    if ((retcode = tdladd_fc (&tdl_ctxt, "DC", scl_info, scl_lntype)) != SD_SUCCESS)
      break;
    if ((retcode = tdladd_fc (&tdl_ctxt, "SP", scl_info, scl_lntype)) != SD_SUCCESS)
      break;
    if ((retcode = tdladd_fc (&tdl_ctxt, "SG", scl_info, scl_lntype)) != SD_SUCCESS)
      break;
  
    /* FC=RP is special case. Call special function.	*/
    if (scl_ln_special)
      {		/* special type for LN containing RCBs	*/
      if ((retcode = tdladd_rp_or_br (&tdl_ctxt, scl_info, scl_lntype, scl_ln_special, SD_FALSE)) != SD_SUCCESS)
        break;
      }

    /* FC=LG is special case. Call special function.	*/
    if (scl_ln_special)
      {
      if ((retcode = tdladd_lg (&tdl_ctxt, scl_info, scl_lntype, scl_ln_special)) != SD_SUCCESS)
        break;
      }

    /* FC=BR is special case. Call special function.	*/
    if (scl_ln_special)
      {		/* special type for LN containing RCBs	*/
      if ((retcode = tdladd_rp_or_br (&tdl_ctxt, scl_info, scl_lntype, scl_ln_special, SD_TRUE)) != SD_SUCCESS)
        break;
      }

    if (scl_ln_special)
      {
      /* FC=GO is special case. Call special function (last arg SD_TRUE).	*/ 
      if ((retcode = tdladd_go_or_gs (&tdl_ctxt, scl_info, scl_lntype, scl_ln_special, SD_TRUE)) != SD_SUCCESS)
        break;
      /* FC=GS is special case. Call special function (last arg SD_FALSE).	*/ 
      if ((retcode = tdladd_go_or_gs (&tdl_ctxt, scl_info, scl_lntype, scl_ln_special, SD_FALSE)) != SD_SUCCESS)
        break;
      }

    if ((retcode = tdladd_fc (&tdl_ctxt, "SV", scl_info, scl_lntype)) != SD_SUCCESS)
      break;
    if ((retcode = tdladd_fc (&tdl_ctxt, "SE", scl_info, scl_lntype)) != SD_SUCCESS)
      break;

    /* DEBUG: add something here for "MS" and "US" (sampled value control blocks) someday.*/

    if ((retcode = tdladd_fc (&tdl_ctxt, "EX", scl_info, scl_lntype)) != SD_SUCCESS)
      break;
    if ((retcode = tdladd_string (&tdl_ctxt, "}")) != SD_SUCCESS)
      break;
    } while (0);	/* end of "do-while" loop: only needed so we can break on first error.	*/

  assert (tdlbuf + strlen(tdlbuf) == tdl_ctxt.tdlptr);
  assert (strlen(tdlbuf) < tdlbuflen);	/* memory already corrupted	*/
  assert (strlen(tdlbuf) + tdl_ctxt.len_avail == tdlbuflen);

  /* If retcode==SD_SUCCESS, ALL "tdladd_fc" calls were successful, so create type here	*/
  if (retcode == SD_SUCCESS)
    {
    /* NOTE: if generated type_name is > MAX_IDENT_LEN, this will fail.	*/
    type_id = mvl_type_id_create_from_tdl (type_name, tdlbuf);
    if (type_id < 0)
      retcode = SD_FAILURE;
    else
      {
      type_ctrl = mvl_type_ctrl_find (type_id);

      /* CRITICAL: we want the same leaf function for every leaf, so	*/
      /* set leaf functions now in every RUNTIME_TYPE element.		*/
      /* NOTE: leaf functions never used for RT_STR_START, RT_ARR_START,*/
      /*       etc. but they're set anyway because it's easier to set all.*/
      /* NOTE: this function may be customized for each application.	*/
      /*       It should be placed in a "user" module.			*/

      retcode = u_set_all_leaf_functions (type_ctrl->rt_ctrl);
      }
    }

  /* NOTE: these may not log entire TDL unless default "sl_max_msg_size" is increased.*/
  if (retcode)
    SXLOG_ERR3 ("scl2_datatype_create FAILED for type_name=%s\nTDL len=%u\nTDL=%s",
                 type_name, strlen(tdlbuf), tdlbuf);
  else
    SXLOG_FLOW3 ("scl2_datatype_create SUCCESSFUL for type_name=%s\nTDL len=%u\nTDL=%s",
                 type_name, strlen(tdlbuf), tdlbuf);

  /* Don't need to save or return type_id. Use "mvl_typename_to_typeid" later to find it.*/
  return (retcode);
  }


/************************************************************************/
/*			scl2_datatype_create_all			*/
/* Create MMS Data types for all Logical Node Types (LNodeType)		*/
/* defined in SCL.							*/
/* This function needs a user buffer for constructing TDL strings.	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl2_datatype_create_all (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *tdlbuf,	/* buffer to use for constructing TDL	*/
				/* reused for each LNType in list	*/
	size_t tdlbuflen)	/* len of tdlbuf buffer in bytes	*/
  {
ST_RET retcode;
SCL_LNTYPE *scl_lntype;
SCL_LD *scl_ld;
SCL_LN *scl_ln;

  /* NOTE: linked list is in reverse order from data in SCL file,	*/
  /*     so get off list in reverse order.				*/
  for (scl_lntype = (SCL_LNTYPE *) list_find_last ((DBL_LNK *) scl_info->lnTypeHead);
       scl_lntype != NULL;
       scl_lntype = (SCL_LNTYPE *) list_find_prev ((DBL_LNK *) scl_info->lnTypeHead, (DBL_LNK *) scl_lntype))
    {
    retcode = scl2_datatype_create (scl_info, scl_lntype, tdlbuf, tdlbuflen, NULL, NULL);
    if (retcode)	/* error (already logged)	*/
      break;	/* if one fails, stop processing	*/
    /* Find all Logical Nodes that use this type. For each one that
     * contains "special stuff" (i.e. ReportControl, LogControl, GSEControl),
     * create a special type that includes the "special stuff".
     * Must check all Logical Nodes (scl_ln) in all Logical Devices (scl_ld).
     */ 
    for (scl_ld = (SCL_LD *) list_find_last ((DBL_LNK *) scl_info->ldHead);
         scl_ld != NULL;
         scl_ld = (SCL_LD *) list_find_prev ((DBL_LNK *) scl_info->ldHead, (DBL_LNK *) scl_ld))
      {
      for (scl_ln = (SCL_LN *) list_find_last ((DBL_LNK *) scl_ld->lnHead);
           scl_ln != NULL;
           scl_ln = (SCL_LN *) list_find_prev ((DBL_LNK *) scl_ld->lnHead, (DBL_LNK *) scl_ln))
        {
        /* If rcbHead!=NULL, this LN contains ReportControl.		*/
        /* If lcbHead!=NULL, this LN contains LogControl.		*/
        /* If gcbHead!=NULL, this LN contains GSEControl.		*/
        /* NOTE: do nothing if it fails. Detected later when rcb created.*/
        if ((scl_ln->rcbHead || scl_ln->lcbHead || scl_ln->gcbHead) &&
            strcmp (scl_ln->lnType, scl_lntype->id) == 0)
          {
          /* Last 2 args point to LD & LN containing special info (rcb, gcb, etc.).*/
          scl2_datatype_create (scl_info, scl_lntype, tdlbuf, tdlbuflen, scl_ld, scl_ln);
          }
        }
      }
    }
  return (retcode);
  }

/************************************************************************/
/*			scl2_ln_init_lcb_vals				*/
/* Use mvlu_find_comp_type to find the data offset of each LCB in the LN.*/
/* Then write the SCL data there.					*/
/************************************************************************/
static ST_VOID scl2_ln_init_lcb_vals (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	SCL_LD *scl_ld,
	SCL_LN *scl_ln)
  {
ST_CHAR flatname [MAX_IDENT_LEN +1];
SCL_LCB *scl_lcb;
MVL61850_LCB_DATA *lcb_data;
RUNTIME_TYPE *comp_rt_type;	/* first rt_type of component	*/
ST_INT comp_rt_num;		/* num of rt_types in component	*/
ST_RET retcode = SD_SUCCESS;

  for (scl_lcb = (SCL_LCB *) list_find_last ((DBL_LNK *) scl_ln->lcbHead);
       scl_lcb != NULL;
       scl_lcb = (SCL_LCB *) list_find_prev ((DBL_LNK *) scl_ln->lcbHead, (DBL_LNK *) scl_lcb))
    {
    /* NOTE: mvlu_find_comp_type uses flattened name without LN prefix.	*/
    sprintf (flatname, "LG$%s", scl_lcb->name);
    retcode = mvlu_find_comp_type (scl_ln->mvl_var_assoc->type_id,
           flatname, &comp_rt_type, &comp_rt_num);
    if (retcode!=SD_SUCCESS)
      {
      SXLOG_ERR2 ("Cannot find component '%s' in var '%s'. Initial values not set.",
                  flatname, scl_ln->mvl_var_assoc->name);
      }
    else
      {
      lcb_data = (MVL61850_LCB_DATA *)((ST_CHAR *) scl_ln->mvl_var_assoc->data + comp_rt_type->mvluTypeInfo.offSet);
      /* Use SCL info to initialize LCB data.	*/
      strcpy (lcb_data->DatSet, scl_lcb->datSet);
      lcb_data->IntgPd = (ST_UINT32) scl_lcb->intgPd;
      strcpy (lcb_data->LogRef, scl_lcb->logName);
      lcb_data->LogEna = scl_lcb->logEna;
      /* NOTE: "scl_lcb->reasonCode" may be read from SCL file, but it	*/
      /* is not in LCB (according to 61850-8-1) so just ignore it.	*/
      lcb_data->TrgOps.len = 6;		/* Var len 6-bit bitstring	*/
      lcb_data->TrgOps.data[0] = scl_lcb->TrgOps[0];	/* 1 byte of data	*/
      }
    }	/* end loop	*/
  }
/************************************************************************/
/*			scl2_ln_init_gcb_vals				*/
/* Use mvlu_find_comp_type to find the data offset of each GCB in the LN.*/
/* Then write the SCL data there.					*/
/************************************************************************/
static ST_VOID scl2_ln_init_gcb_vals (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	SCL_LD *scl_ld,
	SCL_LN *scl_ln)
  {
ST_CHAR flatname [MAX_IDENT_LEN +1];
SCL_GCB *scl_gcb;
MVL61850_GCB_DATA *gcb_data;	/* GOOSE Control Block data	*/
MVL61850_SCB_DATA *scb_data;	/* GSSE Control Block data	*/
RUNTIME_TYPE *comp_rt_type;	/* first rt_type of component	*/
ST_INT comp_rt_num;		/* num of rt_types in component	*/
ST_RET retcode = SD_SUCCESS;
ST_CHAR *dataptr;

  for (scl_gcb = (SCL_GCB *) list_find_last ((DBL_LNK *) scl_ln->gcbHead);
       scl_gcb != NULL;
       scl_gcb = (SCL_GCB *) list_find_prev ((DBL_LNK *) scl_ln->gcbHead, (DBL_LNK *) scl_gcb))
    {
    /* NOTE: mvlu_find_comp_type uses flattened name without LN prefix.	*/
    if (scl_gcb->isGoose)	/* GOOSE	*/
      sprintf (flatname, "GO$%s", scl_gcb->name);
    else			/* GSSE		*/
      sprintf (flatname, "GS$%s", scl_gcb->name);
    retcode = mvlu_find_comp_type (scl_ln->mvl_var_assoc->type_id,
           flatname, &comp_rt_type, &comp_rt_num);
    if (retcode!=SD_SUCCESS)
      {
      SXLOG_ERR2 ("Cannot find component '%s' in var '%s'. Initial values not set.",
                  flatname, scl_ln->mvl_var_assoc->name);
      }
    else
      {
      dataptr = (ST_CHAR *) scl_ln->mvl_var_assoc->data
                + comp_rt_type->mvluTypeInfo.offSet;
      /* Use SCL info to initialize GCB data.	*/
      if (scl_gcb->isGoose)
        {			/* GOOSE	*/
        gcb_data = (MVL61850_GCB_DATA *) dataptr;
        strcpy (gcb_data->DatSet, scl_gcb->datSet);
        gcb_data->ConfRev = (ST_UINT32) scl_gcb->confRev;
        /* 61850-8-1 maps appID to GoID	*/
        strcpy (gcb_data->GoID, scl_gcb->appID);
        }
      else
        {			/* GSSE		*/
        scb_data = (MVL61850_SCB_DATA *) dataptr;
        /* datSet, confRev ignored for GSSE.	*/
        /* 61850-8-1 maps appID to GsID	*/
        strcpy (scb_data->GsID, scl_gcb->appID);
        }
      }
    }	/* end loop	*/
  }
/************************************************************************/
/*			scl2_ln_create			*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_ln_create (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	SCL_LD *scl_ld,
	SCL_LN *scl_ln)
  {
ST_INT type_id;
MVL_VAR_ASSOC *var_assoc;
OBJECT_NAME object_name;
ST_VOID *data;		/* buffer to store logical node data. Allocated here.*/
MVL_TYPE_CTRL *type_ctrl;
ST_RET retcode;
ST_CHAR type_name[MAX_IDENT_LEN+2];	/* one extra byte for NULL, another to catch if limit exceeded*/

  retcode = SD_FAILURE;	/* assume failure	*/

  /* Generate type_name.	*/
  if (scl_ln->rcbHead)
    {	/* If LN contains RCBs, use custom type.	*/
    unique_type_name (scl_ld, scl_ln, type_name, sizeof (type_name));  
    }
  else
    strcpy (type_name, scl_ln->lnType);	/* no RCBs. Use LNType "id".*/

  /* Get typeid from type name	*/
  type_id = mvl_typename_to_typeid (type_name);
  if (type_id < 0)
    SXLOG_ERR2 ("Cannot find type='%s' for logical node='%s'", scl_ln->lnType, scl_ln->varName);
  else
    {
    /* CRITICAL: alloc buffer to store "data". All data for this LN stored here.*/
    /* This data buffer constitutes the "Data Cache" described in Design Doc.	*/
    /* NOTE: type_ctrl->data_size==type_ctrl->rt_ctrl->rt_first->offset_to_last*/
    type_ctrl = mvl_type_ctrl_find (type_id);
    data = chk_calloc (1, type_ctrl->data_size);

    /* Construct object name from LD & LN info.		*/
    object_name.object_tag = DOM_SPEC;	/* ALWAYS Domain specific	*/
    object_name.domain_id = scl_ld->domName;
    object_name.obj_name.vmd_spec = scl_ln->varName;

    /* Create the MMS variable (Logical Node).	*/
    var_assoc = mvl_var_add (&object_name,
                    NULL,	/* MVL_NET_INFO *	*/
                    type_id,
                    data, 
                    NULL,	/* MVL_VAR_PROC *	*/
                    SD_TRUE);	/* ALWAYS copy name to var_assoc	*/
    if (var_assoc == NULL)
      SXLOG_ERR2 ("Cannot create LN='%s' in LD='%s'", scl_ln->varName, scl_ld->domName);
    else
      {
      var_assoc->flags = MVL_VAR_FLAG_UCA;	/* CRITICAL: must make it a UCA variable*/
      /* NOTE: var_assoc->use_static_data flag is automatically set	*/
      /*       by mvl_var_add because data is never NULL.		*/
      scl_ln->mvl_var_assoc = var_assoc;	/* save var_assoc for later*/
      retcode = SD_SUCCESS;
      }
    }
  if (retcode == SD_SUCCESS)
    {
    /* Set initial vals for LCB, GCB, & SCB (i.e. GSSE control block).	*/
    scl2_ln_init_lcb_vals (scl_info, scl_ld, scl_ln);
    scl2_ln_init_gcb_vals (scl_info, scl_ld, scl_ln);
    }
  return (retcode);
  }
/************************************************************************/
/*			scl2_dataset_create				*/
/* Create one DataSet (SCL_DATASET) for this Logical Node (SCL_LN).	*/
/* A DataSet maps to a MMS NamedVariableList (NVL).			*/
/* The MMS NVL name follows the form "LogicalNodeName$DataSetName".	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_dataset_create (
	SCL_LD *scl_ld,
	SCL_LN *scl_ln,
	SCL_DATASET *scl_dataset)
  {
OBJECT_NAME nvl_obj;
MVL_NVLIST_CTRL *nvlist_ctrl;
ST_INT num_var = 0;
OBJECT_NAME *var_obj;	/* array of var names	*/
SCL_FCDA *scl_fcda;
ST_RET ret;
/* allow extra char in var_name so strncat can go beyond limit. If it does, return error.*/
ST_CHAR *var_name_buf;	/* one buf allocated to hold all var names	*/
ST_CHAR *var_name;	/* ptr to current name being constructed	*/
ST_CHAR *dot_ptr;			/* ptr to '.' within var_name	*/
ST_CHAR nvl_name [MAX_IDENT_LEN+1];	/* one extra byte for NULL	*/

  ret = SD_SUCCESS;	/* assume success	*/

  /* Construct NVL object name from LD, LN, and DataSet info.		*/
  if (strlen (scl_ln->prefix) + strlen (scl_ln->lnClass) + strlen (scl_ln->inst)
      + strlen (scl_dataset->name) + 1 > MAX_IDENT_LEN)
    {
    SXLOG_ERR1 ("Constructed NVL name would be too long for dataset '%s'.", scl_dataset->name);
    return (SD_FAILURE);
    }
  sprintf (nvl_name, "%s%s%s$%s", scl_ln->prefix, scl_ln->lnClass, scl_ln->inst, scl_dataset->name);
  nvl_obj.object_tag = DOM_SPEC;	/* ALWAYS Domain specific	*/
  nvl_obj.domain_id = scl_ld->domName;
  nvl_obj.obj_name.vmd_spec = nvl_name;	/* use constructed NVL name	*/ 

  /* Go through list once just to count number of variables.		*/
  for (scl_fcda = (SCL_FCDA *) list_find_last ((DBL_LNK *) scl_dataset->fcdaHead);
       scl_fcda != NULL;
       scl_fcda = (SCL_FCDA *) list_find_prev ((DBL_LNK *) scl_dataset->fcdaHead, (DBL_LNK *) scl_fcda))
    {
    num_var++;
    }
  /* Allocate var_obj array.	*/
  var_obj = chk_calloc (num_var, sizeof (OBJECT_NAME));

  /* NOTE: this is a bit tricky. OBJECT_NAME struct contains only a ptr
   *     to name, no storage. Need to allocate storage for names. Here we
   *     allocate one big buffer for all names. In the loop below,
   *     we use part of this buffer for each name.
   */
  var_name_buf = chk_calloc (num_var, MAX_IDENT_LEN+2);	/* Note +2 for NULL plus extra char*/

  /* Go through list again to fill in var_obj array.	*/
  num_var = 0;
  for (scl_fcda = (SCL_FCDA *) list_find_last ((DBL_LNK *) scl_dataset->fcdaHead);
       scl_fcda != NULL;
       scl_fcda = (SCL_FCDA *) list_find_prev ((DBL_LNK *) scl_dataset->fcdaHead, (DBL_LNK *) scl_fcda))
    {
    /* Set "var_name" pointing to proper section of big buffer.	*/
    var_name = var_name_buf + num_var*(MAX_IDENT_LEN+2);
    /* Fill in "var_name".	*/
    strncpy (var_name, scl_fcda->prefix, MAX_IDENT_LEN+1);
    strncat (var_name, scl_fcda->lnClass, MAX_IDENT_LEN+1-strlen(var_name));
    strncat (var_name, scl_fcda->lnInst,  MAX_IDENT_LEN+1-strlen(var_name));
    strncat (var_name, "$",               MAX_IDENT_LEN+1-strlen(var_name));
    strncat (var_name, scl_fcda->fc,      MAX_IDENT_LEN+1-strlen(var_name));
    if (strlen (scl_fcda->doName))
      {
      strncat (var_name, "$",              MAX_IDENT_LEN+1-strlen(var_name));
      strncat (var_name, scl_fcda->doName, MAX_IDENT_LEN+1-strlen(var_name));
      }
    if (strlen (scl_fcda->daName))
      {
      strncat (var_name, "$",              MAX_IDENT_LEN+1-strlen(var_name));
      strncat (var_name, scl_fcda->daName, MAX_IDENT_LEN+1-strlen(var_name));
      }
    /* doName or daName may contain '.'. Each '.' must be replaced with '$'.*/
    dot_ptr = var_name;
    while ((dot_ptr = strchr (dot_ptr, '.')) != NULL)
      *dot_ptr++ = '$';
    if (strlen (var_name) > MAX_IDENT_LEN)
      {
      SXLOG_ERR1 ("Variable name generated from FCDA info too long '%s'", var_name);
      ret = SD_FAILURE;
      break;	/* stop looping	*/
      }

    /* var_name generated, now fill in this "var_obj".	*/
    var_obj[num_var].object_tag = DOM_SPEC;	/* ALWAYS Domain specific	*/
    var_obj[num_var].domain_id = scl_fcda->domName;
    var_obj[num_var].obj_name.vmd_spec = var_name;
    num_var++;
    }

  if (ret == SD_SUCCESS)
    {
    nvlist_ctrl = mvl_nvl_add (&nvl_obj, NULL, num_var, var_obj, SD_TRUE);
    if (nvlist_ctrl)
      ret = SD_SUCCESS;
    else
      ret = SD_FAILURE;
    }
  /* NOTE: can free these now because mvl_nvl_add copied this info.*/
  chk_free (var_obj);
  chk_free (var_name_buf);
  return (ret);
  }
/************************************************************************/
/*			scl2_dataset_create_all				*/
/* Create all DataSets (SCL_DATASET) for this Logical Node (SCL_LN).	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_dataset_create_all (
	SCL_LD *scl_ld,
	SCL_LN *scl_ln)
  {
SCL_DATASET *scl_dataset;
ST_RET ret;

  ret = SD_SUCCESS;	/* assume success	*/

  /* NOTE: linked list is in reverse order from data in SCL file,	*/
  /*       so get off list in reverse order.				*/
  for (scl_dataset = (SCL_DATASET *) list_find_last ((DBL_LNK *) scl_ln->datasetHead);
       scl_dataset != NULL;
       scl_dataset = (SCL_DATASET *) list_find_prev ((DBL_LNK *) scl_ln->datasetHead, (DBL_LNK *) scl_dataset))
    {
    ret = scl2_dataset_create (scl_ld, scl_ln, scl_dataset);
    if (ret)
      {
      SXLOG_ERR3 ("scl2_dataset_create FAILED for '%s' (LD=%s LN=%s)",
                  scl_dataset->name, scl_ld->domName, scl_ln->varName);
      break;	/* if one fails, stop processing	*/
      }
    else
      {
      SXLOG_FLOW3 ("scl2_dataset_create DONE for '%s' (LD=%s LN=%s)",
                  scl_dataset->name, scl_ld->domName, scl_ln->varName);
      }
    }
  return (ret);
  }
/************************************************************************/
/*			scl2_rcb_create					*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_rcb_create (
	SCL_INFO *scl_info,
	SCL_LD *scl_ld,
	SCL_LN *scl_ln,
	SCL_RCB *scl_rcb,
	SCL_RCB_COUNTERS *scl_rcb_counters,
	ST_UINT reportScanRate)	/* report scan rate (millisec)	*/
  {
ST_RET ret;
MVLU_RPT_CTRL *rpt_ctrl;
ST_CHAR basrcb_var_name [MAX_IDENT_LEN + 1];
ST_CHAR basrcb_type_name [MAX_IDENT_LEN + 1];	/* for setting leaf functions*/
ST_CHAR leaf_name [MAX_IDENT_LEN + 1];
MVL_VAR_ASSOC *base_va;
ST_INT rcb_type;
ST_INT buftim_action;
OBJECT_NAME base_var_oname;
OBJECT_NAME nvl_oname;
MVL_NVLIST_CTRL *nvl;
SCL_DATASET *scl_dataset;
ST_INT set_flags;	/* flags for mvlu_set_leaf_param_name	*/
ST_CHAR nvl_name [MAX_IDENT_LEN+1];

  /* Initialize basrcb_type_name. Add $BR.. or $RP.. later.	*/
  unique_type_name (scl_ld, scl_ln, basrcb_type_name, sizeof (basrcb_type_name));  

  scl_dataset = scl_find_dataset (scl_ln, scl_rcb->datSet);
  if (scl_dataset == NULL)
    {
    SXLOG_ERR1 ("scl2_rcb_create: datSet='%s' not found", scl_rcb->datSet);
    return (SD_FAILURE);
    }

  if (scl_rcb->buffered)
    rcb_type = RCB_TYPE_IEC_BRCB;
  else
    rcb_type = RCB_TYPE_IEC_URCB;

  /* Generate basrcb_var_name from SCL info. The code below should generate a unique
   * basrcb_var_name for every RCB in this LN.
   */
  strcpy (basrcb_var_name, scl_ln->varName);	/* never too long	*/
  if (scl_rcb->buffered)
    {
    strncat_safe (basrcb_var_name,  "$BR$", MAX_IDENT_LEN-strlen(basrcb_var_name));
    strncat_safe (basrcb_type_name, "$BR$", MAX_IDENT_LEN-strlen(basrcb_type_name));
    }
  else
    {
    strncat_safe (basrcb_var_name,  "$RP$", MAX_IDENT_LEN-strlen(basrcb_var_name));
    strncat_safe (basrcb_type_name, "$RP$", MAX_IDENT_LEN-strlen(basrcb_type_name));
    }
  /* Add RCB name (read from SCL file).	*/
  strncat_safe (basrcb_var_name,  scl_rcb->name, MAX_IDENT_LEN-strlen(basrcb_var_name));
  strncat_safe (basrcb_type_name, scl_rcb->name, MAX_IDENT_LEN-strlen(basrcb_type_name));

  /* Make sure there's room for longest suffix	*/
  if (strlen (basrcb_var_name) > (MAX_IDENT_LEN-sizeof("$TimeOfEntry")))
    {
    SXLOG_ERR1 ("BasRCB variable name '%s' too long", basrcb_var_name);
    return (SD_FAILURE);
    }
  if (strlen (basrcb_type_name) > (MAX_IDENT_LEN-sizeof("$TimeOfEntry")))
    {
    SXLOG_ERR1 ("BasRCB type name '%s' too long", basrcb_type_name);
    return (SD_FAILURE);
    }

  /* Find the "base_va". Needed as arg to mvlu_create_rpt_ctrl.	*/
  base_var_oname.object_tag = DOM_SPEC;
  base_var_oname.domain_id = scl_ld->domName;

  base_var_oname.obj_name.item_id = scl_ln->varName;
  base_va = mvl_find_va (&base_var_oname);
  if (base_va == NULL)
    {
    SXLOG_ERR1 ("Cannot find base variable='%s' for RCB", scl_ln->varName);
    return (SD_FAILURE);
    }

  /* Construct NVL object name from LD, LN, and DataSet info.		*/
  if (strlen (scl_ln->prefix) + strlen (scl_ln->lnClass) + strlen (scl_ln->inst)
      + strlen (scl_rcb->datSet) + 1 > MAX_IDENT_LEN)
    {
    SXLOG_ERR1 ("Constructed NVL name would be too long for dataset '%s'.", scl_rcb->datSet);
    return (SD_FAILURE);
    }
  sprintf (nvl_name, "%s%s%s$%s", scl_ln->prefix, scl_ln->lnClass, scl_ln->inst, scl_rcb->datSet);
  nvl_oname.object_tag = DOM_SPEC;
  nvl_oname.domain_id = scl_ld->domName;	/* domain name	*/
  nvl_oname.obj_name.item_id = nvl_name;	/* use constructed NVL name	*/ 
  nvl = mvl_find_nvl (&nvl_oname);
  if (nvl == NULL)
    {
    SXLOG_ERR3 ("Cannot find NVL '%s' in domain '%s' to create RCB '%s'", 
         nvl_oname.obj_name.item_id,
         nvl_oname.domain_id,
         basrcb_var_name);
    return (SD_FAILURE);
    }

  /* DEBUG: nothing in SCL to set buftim_action. Is there another way to get this info?	*/
  buftim_action = MVLU_RPT_BUFTIM_SEND_NOW;

  /* Set all leaf functions required to implement RCB.
   * NOTE: these leaf functions replace the default leaf functions
   *       set by "u_set_all_leaf_functions" when the datatype was created.
   */

  /* Use same flags for all leafs	*/
  set_flags = MVLU_SET_RD_FUN | MVLU_SET_WR_FUN | MVLU_SET_REF;

  /* Start with good return value & OR all returns together. If ANY call
   * to mvlu_set_leaf_param_name fails, this function will fail.
   */
  ret = SD_SUCCESS;
  /* CRITICAL: len of basrcb_type_name chked above, so none of these "sprintf"s
   * will cause leaf_name to be exceeded.
   */
  sprintf (leaf_name, "%s$RptID", basrcb_type_name);
  ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_rptid_rd_ind_fun",
          "mvlu_rptid_wr_ind_fun",
          "");
  sprintf (leaf_name, "%s$RptEna", basrcb_type_name);
  ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_rptena_rd_ind_fun",
          "mvlu_rptena_wr_ind_fun",
          "");
  if (!scl_rcb->buffered)	/* "Resv" only for Unbuffered	*/
    {
    sprintf (leaf_name, "%s$Resv", basrcb_type_name);
    ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_resv_rd_ind_fun",
          "mvlu_resv_wr_ind_fun",
          "");
    }
  sprintf (leaf_name, "%s$DatSet", basrcb_type_name);
  ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_datsetna_rd_ind_fun",
          "u_no_write_allowed",		/* NOT writable	*/
          "");
  sprintf (leaf_name, "%s$ConfRev", basrcb_type_name);
  ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_confrev_rd_ind",
          "u_no_write_allowed",		/* NOT writable	*/
          "");
  sprintf (leaf_name, "%s$OptFlds", basrcb_type_name);
  ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_optflds_rd_ind_fun",
          "mvlu_optflds_wr_ind_fun",
          "");
  sprintf (leaf_name, "%s$BufTim", basrcb_type_name);
  ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_buftim_rd_ind_fun",
          "mvlu_buftim_wr_ind_fun",
          "");
  sprintf (leaf_name, "%s$SqNum", basrcb_type_name);
  if (scl_rcb->buffered)
    {	/* Buffered uses INT16U for SqNum	*/
    ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_sqnum_int16u_rd_ind_fun",
          "u_no_write_allowed",
          "");
    }
  else
    {	/* Unbuffered uses INT8U for SqNum	*/
    ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_sqnum_rd_ind_fun",
          "u_no_write_allowed",
          "");
    }
  sprintf (leaf_name, "%s$TrgOps", basrcb_type_name);
  ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_trgops_rd_ind_fun",
          "mvlu_trgops_wr_ind_fun",
          "");
  sprintf (leaf_name, "%s$IntgPd", basrcb_type_name);
  ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_intgpd_rd_ind_fun",
          "mvlu_intgpd_wr_ind_fun",
          "");
  sprintf (leaf_name, "%s$GI", basrcb_type_name);
  ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_gi_rd_ind",
          "mvlu_gi_wr_ind",
          "");
  if (scl_rcb->buffered)	/* only for Buffered	*/
    {
    sprintf (leaf_name, "%s$PurgeBuf", basrcb_type_name);
    ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_purgebuf_rd_ind",
          "mvlu_purgebuf_wr_ind",
          "");
    sprintf (leaf_name, "%s$EntryID", basrcb_type_name);
    ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_entryid_rd_ind",
          "mvlu_entryid_wr_ind",
          "");
    sprintf (leaf_name, "%s$TimeofEntry", basrcb_type_name);
    ret |= mvlu_set_leaf_param_name (set_flags,
          leaf_name,
          "mvlu_timeofentry_rd_ind",
          "u_no_write_allowed",		/* NOT writable	*/
          "");
    }	/* only for Buffered	*/

  if (ret)
    {
    SXLOG_ERR1 ("At least one leaf function could not be found for RCB '%s'", basrcb_var_name);
    return (ret);
    }

  rpt_ctrl = mvlu_create_rpt_ctrl (basrcb_var_name, nvl, 
               base_va,
               rcb_type,
               buftim_action,
               scl_info->brcb_bufsize,	/* BRCB bufsize	*/
               scl_rcb->confRev);	/* ConfRev	*/
  if (rpt_ctrl)
    {
    /* Use other info in scl_rcb to initialize data in rpt_ctrl->basrcb.*/

    /* If RptID configured in SCL, overwrite default RptID generated by mvlu_create_rpt_ctrl	*/
    if (strlen (scl_rcb->rptID))
      strncpy_safe (rpt_ctrl->common_basrcb.RptID, scl_rcb->rptID, sizeof (rpt_ctrl->common_basrcb.RptID)-1);
    /* Use other info in scl_rcb to initialize data in rpt_ctrl->common_basrcb.*/
    /* NOTE: no use for scl_rcb->name, scl_rcb->desc			*/
    rpt_ctrl->common_basrcb.IntgPd = scl_rcb->intgPd;
    rpt_ctrl->common_basrcb.BufTim = scl_rcb->bufTime;

    rpt_ctrl->common_basrcb.TrgOps.len = 6;	/* BVstring. Assume max len*/
    rpt_ctrl->common_basrcb.TrgOps.data [0] = scl_rcb->TrgOps [0];

    rpt_ctrl->common_basrcb.OptFlds.data_1 [0] = scl_rcb->OptFlds [0];
    rpt_ctrl->common_basrcb.OptFlds.data_1 [1] = scl_rcb->OptFlds [1];
    if (!scl_rcb->buffered)
      {	/* For URCB, 61850-8-1 says to ignore buffer-overflow, entryID bits, so clear them*/
      BSTR_BIT_SET_OFF (rpt_ctrl->common_basrcb.OptFlds.data_1, OPTFLD_BITNUM_BUFOVFL);
      BSTR_BIT_SET_OFF (rpt_ctrl->common_basrcb.OptFlds.data_1, OPTFLD_BITNUM_ENTRYID);
      }

    /* CRITICAL: If reportScanRate != 0, must set up SCAN CONTROL to	*/
    /*           periodically scan for data changes.			*/
    if (reportScanRate)
      mvlu_rpt_create_scan_ctrl2 (nvl,
               NULL,		/* don't need "scan_done_fun"	*/
               reportScanRate);	/* this funct never fails	*/

    ret = SD_SUCCESS;
    }
  else
    ret = SD_FAILURE;
  return (ret);
  }
/************************************************************************/
/*			scl2_rcb_create_all			*/
/* Create all Report Control Blocks (SCL_RCB) for this Logical Node (SCL_LN).*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_rcb_create_all (
	SCL_INFO *scl_info,
	SCL_LD *scl_ld,
	SCL_LN *scl_ln,
	ST_UINT reportScanRate)	/* report scan rate (millisec)	*/
  {
SCL_RCB *scl_rcb;
ST_RET ret;
SCL_RCB_COUNTERS scl_rcb_counters;

  ret = SD_SUCCESS;	/* assume success	*/

  /* CRITICAL: start with all 0 in struct.	*/
  memset (&scl_rcb_counters, 0, sizeof (scl_rcb_counters));

  /* NOTE: linked list is in reverse order from data in SCL file,	*/
  /*       so get off list in reverse order.				*/
  for (scl_rcb = (SCL_RCB *) list_find_last ((DBL_LNK *) scl_ln->rcbHead);
       scl_rcb != NULL;
       scl_rcb = (SCL_RCB *) list_find_prev ((DBL_LNK *) scl_ln->rcbHead, (DBL_LNK *) scl_rcb))
    {
    ret = scl2_rcb_create (scl_info, scl_ld, scl_ln, scl_rcb, &scl_rcb_counters,
                           reportScanRate);
    if (ret)
      {
      SXLOG_ERR3 ("scl2_rcb_create FAILED for '%s' (LD=%s LN=%s)",
                  scl_rcb->name, scl_ld->domName, scl_ln->varName);
      break;	/* if one fails, stop processing	*/
      }
    else
      SXLOG_FLOW3 ("scl2_rcb_create DONE for '%s' (LD=%s LN=%s)",
                  scl_rcb->name, scl_ld->domName, scl_ln->varName);
    }
  return (ret);
  }
/************************************************************************/
/*			scl2_dai_set_value				*/
/* Set initial data value from DAI input from SCL file.			*/
/* Use sxaTextToLocal to convert the text to data.			*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_dai_set_value (
	SCL_LD *scl_ld,
	SCL_LN *scl_ln,
	SCL_DAI *scl_dai)
  {
ST_CHAR fixed_name [MAX_IDENT_LEN +1];
ST_RET ret = SD_FAILURE;
MVL_VAR_ASSOC *var;	/* MVL Variable Association created from LN info*/
RUNTIME_TYPE *comp_rt_type;	/* first rt_type of component	*/
ST_INT comp_rt_num;		/* num of rt_types in component	*/
ST_UINT mvl_debug_sel_save;

  var = scl_ln->mvl_var_assoc;

  if (strlen (scl_dai->flattened) <= (MAX_IDENT_LEN-3))
    {
    /* Turn off false NERR log messages */
    mvl_debug_sel_save = mvl_debug_sel;
    mvl_debug_sel &= ~MVLLOG_NERR;

    /* Find the attribute type. Don't know the FC, so try all possible	*/
    /* FC (i.e."ST" "MX" "CO" "SP" "SG" "SE" "SV" "CF" "DC" or "EX").	*/
    do		/* use "do-while" loop only so we can break out on success*/
      {
      strcpy (fixed_name, "ST$");    /* Try "ST" first.		*/
      strcat (fixed_name, scl_dai->flattened);
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/

      strncpy (fixed_name, "MX", 2);	/* replace FC prefix*/
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/

      strncpy (fixed_name, "CO", 2);	/* replace prefix*/
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/

      strncpy (fixed_name, "SP", 2);	/* replace prefix*/
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/

      strncpy (fixed_name, "SG", 2);	/* replace prefix*/
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/

      strncpy (fixed_name, "SE", 2);	/* replace prefix*/
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/

      strncpy (fixed_name, "SV", 2);	/* replace prefix*/
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/

      strncpy (fixed_name, "CF", 2);	/* replace prefix*/
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/

      strncpy (fixed_name, "DC", 2);	/* replace prefix*/
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/

      strncpy (fixed_name, "EX", 2);	/* replace prefix*/
      if ((ret = mvlu_find_comp_type (var->type_id, fixed_name, &comp_rt_type, &comp_rt_num)) == SD_SUCCESS)
        break;	/* found it. done	*/
      } while (0);	/* end of do-while loop	*/

  /* Restore MVL log mask settings */
    mvl_debug_sel = mvl_debug_sel_save;
    }

  /* Tried all possible FC. Did we find a match.	*/
  if (ret != SD_SUCCESS)
    SXLOG_ERR2 ("scl2_dai_set_value: Attribute '%s' in '%s' not found.",
                scl_dai->flattened, scl_ln->varName);
  else if (comp_rt_num !=1)
    {
    SXLOG_ERR2 ("scl2_dai_set_value: Attribute '%s' in '%s' not a primitive type.",
                scl_dai->flattened, scl_ln->varName);
    ret = SD_FAILURE;
    }

  if (ret == SD_SUCCESS)
    {
    ret = sxaTextToLocal (scl_dai->Val, (ST_INT8*)(var->data)+comp_rt_type->mvluTypeInfo.offSet, comp_rt_num,	/* always 1	*/
                         comp_rt_type);
    if (ret != SD_SUCCESS)
      SXLOG_ERR2 ("scl2_dai_set_value: Cannot convert DAI Val='%s' to data for '%s' attribute.",
                  scl_dai->Val, fixed_name);
    }

  if (ret == SD_SUCCESS)
    SXLOG_FLOW2 ("scl2_dai_set_value for '%s' in '%s' SUCCESSFUL",
                scl_dai->flattened, scl_ln->varName);

  return (ret);
  }

/************************************************************************/
/*			scl2_dai_set_value_all			*/
/* Initialize data for all DAI in this logical node.			*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_dai_set_value_all (
	SCL_LD *scl_ld,
	SCL_LN *scl_ln)
  {
SCL_DAI *scl_dai;
ST_RET ret;

  ret = SD_SUCCESS;	/* assume success	*/

  /* NOTE: linked list is in reverse order from data in SCL file,	*/
  /*       so get off list in reverse order.				*/
  for (scl_dai = (SCL_DAI *) list_find_last ((DBL_LNK *) scl_ln->daiHead);
       scl_dai != NULL;
       scl_dai = (SCL_DAI *) list_find_prev ((DBL_LNK *) scl_ln->daiHead, (DBL_LNK *) scl_dai))
    {
    ret = scl2_dai_set_value (scl_ld, scl_ln, scl_dai);
    if (ret)
      {
      SXLOG_ERR3 ("scl2_dai_set_value FAILED for '%s' (LD=%s LN=%s)",
                  scl_dai->flattened, scl_ld->domName, scl_ln->varName);
      break;	/* if one fails, stop processing	*/
      }
    else
      SXLOG_FLOW3 ("scl2_dai_set_value DONE for '%s' (LD=%s LN=%s)",
                  scl_dai->flattened, scl_ld->domName, scl_ln->varName);
    }
  return (ret);
  }
/************************************************************************/
/*			scl2_ld_create_part1			*/
/* Create Domain and all variables in it.				*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_ld_create_part1 (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	SCL_LD *scl_ld)
  {
ST_RET ret = SD_SUCCESS;	/* Assume success	*/
MVL_DOM_CTRL *dom_ctrl;
ST_INT max_num_var;	/* compute from scl_ld info	*/
ST_INT max_num_nvl;
ST_INT max_num_jou;
SCL_LN *scl_ln;

  /* Make sure there's room for all Logical Nodes (variables) defined in SCL.*/
  /* plus room for the configured maximum number of dynamic variables.	*/
  max_num_var = list_get_sizeof (scl_ld->lnHead) + mvl_max_dyn.dom_vars;
  max_num_nvl = mvl_max_dyn.dom_nvls;
  max_num_jou = mvl_max_dyn.journals;

  /* First create MMS domain	*/
  dom_ctrl = mvl_dom_add (
                 scl_ld->domName,	/* domain name	*/
                 max_num_var, 
		 max_num_nvl,
                 max_num_jou,
		 SD_TRUE);	/* always copy name to dom_ctrl	*/
  if (!dom_ctrl)
    ret = SD_FAILURE;

  /* If MMS domain created successfully, create all MMS variables (logical nodes).	*/
  if (ret == SD_SUCCESS)
    {
    /* NOTE: linked list is in reverse order from data in SCL file,	*/
    /*     so get off list in reverse order.				*/
    for (scl_ln = (SCL_LN *) list_find_last ((DBL_LNK *) scl_ld->lnHead);
         scl_ln != NULL;
         scl_ln = (SCL_LN *) list_find_prev ((DBL_LNK *) scl_ld->lnHead, (DBL_LNK *) scl_ln))
      {
      ret = scl2_ln_create (scl_info, scl_ld, scl_ln);
      if (ret)
        {
        SXLOG_ERR1 ("scl2_ln_create FAILED for %s", scl_ln->varName);
        break;	/* if one fails, stop processing	*/
        }
      else
        SXLOG_FLOW1 ("scl2_ln_create for %s SUCCESSFUL", scl_ln->varName);
      }
    }

  return (ret);
  }

/************************************************************************/
/*			scl2_ld_create_part2			*/
/* Create all NVLs and RCBs in this domain.				*/
/* NOTE: this cannot be done in "scl2_ld_create_part1" because NVL	*/
/* may include VAR from another Domain that was not defined yet.	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
static ST_RET scl2_ld_create_part2 (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	SCL_LD *scl_ld,
	ST_UINT reportScanRate)	/* report scan rate (millisec)	*/
  {
ST_RET ret = SD_SUCCESS;	/* Assume success	*/
SCL_LN *scl_ln;

  /* Create all MMS NVLs (DataSets).
   * IEC 61850 defines a DataSet "inside" a Logical Node.
   * This should seem a little strange, because
   * a Logical Node maps to a MMS Variable, and a DataSet maps to a
   * MMS Named Variable List, and of course, a Named Variable List CANNOT
   * be "inside" of a Variable.
   * This is resolved by simply creating a normal Named Variable List, and just
   * adding it to the same Domain as the Variable.
   * CRITICAL: THIS IS DONE AFTER ALL VARIABLES (LOGICAL NODES) CREATED BECAUSE
   *           DATASET MAY REFERENCE OTHER LOGICAL NODES.
   */
  if (ret == SD_SUCCESS)
    {
    /* NOTE: linked list is in reverse order from data in SCL file,	*/
    /*     so get off list in reverse order.				*/
    for (scl_ln = (SCL_LN *) list_find_last ((DBL_LNK *) scl_ld->lnHead);
         scl_ln != NULL;
         scl_ln = (SCL_LN *) list_find_prev ((DBL_LNK *) scl_ld->lnHead, (DBL_LNK *) scl_ln))
      {
      ret = scl2_dataset_create_all (scl_ld, scl_ln);
      if (ret)
        {
        break;	/* if one fails, stop processing (error already logged)	*/
        }
      }
    }

  /* If all successful up to here, create all RCBs.	*/
  if (ret == SD_SUCCESS)
    {
    /* NOTE: linked list is in reverse order from data in SCL file,	*/
    /*     so get off list in reverse order.				*/
    for (scl_ln = (SCL_LN *) list_find_last ((DBL_LNK *) scl_ld->lnHead);
         scl_ln != NULL;
         scl_ln = (SCL_LN *) list_find_prev ((DBL_LNK *) scl_ld->lnHead, (DBL_LNK *) scl_ln))
      {
      ret = scl2_rcb_create_all (scl_info, scl_ld, scl_ln, reportScanRate);
      if (ret)
        {
        break;	/* if one fails, stop processing (error already logged)	*/
        }
      }
    }

  /* If all successful up to here, set initial data values from		*/
  /* DOI/SDI/DAI entries found in the SCL file.				*/
  if (ret == SD_SUCCESS)
    {
    /* NOTE: linked list is in reverse order from data in SCL file,	*/
    /*     so get off list in reverse order.				*/
    for (scl_ln = (SCL_LN *) list_find_last ((DBL_LNK *) scl_ld->lnHead);
         scl_ln != NULL;
         scl_ln = (SCL_LN *) list_find_prev ((DBL_LNK *) scl_ld->lnHead, (DBL_LNK *) scl_ln))
      {
      ret = scl2_dai_set_value_all (scl_ld, scl_ln);
      if (ret)
        {
        break;	/* if one fails, stop processing (error already logged)	*/
        }
      }
    }

  return (ret);
  }
/************************************************************************/
/*			scl2_ld_create_all				*/
/* Create all Logical Devices from SCL info saved in "scl_info".	*/
/* NOTE: must be done in 2 parts, because NVLs created in part2, may	*/
/* reference Vars from different domains created in part1.		*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl2_ld_create_all (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_UINT reportScanRate,	/* report scan rate (millisec)	*/
	ST_INT brcb_bufsize)	/* BRCB buffer size			*/
  {
ST_RET ret;
SCL_LD *scl_ld;

  /* Save BRCB buffer size in scl_info so lower functions can access it.*/
  scl_info->brcb_bufsize = brcb_bufsize;

  ret = SD_SUCCESS;	/* default ret val: returned if LD linked list empty.*/

  /* NOTE: linked list is in reverse order from data in SCL file,	*/
  /*     so get off list in reverse order.				*/
  for (scl_ld = (SCL_LD *) list_find_last ((DBL_LNK *) scl_info->ldHead);
       scl_ld != NULL;
       scl_ld = (SCL_LD *) list_find_prev ((DBL_LNK *) scl_info->ldHead, (DBL_LNK *) scl_ld))
    {
    ret = scl2_ld_create_part1 (scl_info, scl_ld);
    if (ret)
      {
      SXLOG_ERR1 ("scl2_ld_create_part1 for '%s' FAILED", scl_ld->domName);
      break;	/* if one fails, stop processing	*/
      }
    else
      {
      SXLOG_FLOW1 ("scl2_ld_create_part1 for '%s' SUCCESSFUL", scl_ld->domName);
      }
    }
  /* NOTE: linked list is in reverse order from data in SCL file,	*/
  /*     so get off list in reverse order.				*/
  for (scl_ld = (SCL_LD *) list_find_last ((DBL_LNK *) scl_info->ldHead);
       scl_ld != NULL;
       scl_ld = (SCL_LD *) list_find_prev ((DBL_LNK *) scl_info->ldHead, (DBL_LNK *) scl_ld))
    {
    ret = scl2_ld_create_part2 (scl_info, scl_ld, reportScanRate);
    if (ret)
      {
      SXLOG_ERR1 ("scl2_ld_create_part2 for '%s' FAILED", scl_ld->domName);
      break;	/* if one fails, stop processing	*/
      }
    else
      {
      SXLOG_FLOW1 ("scl2_ld_create_part2 for '%s' SUCCESSFUL", scl_ld->domName);
      }
    }
  /* Create "LastApplError" variable (required if "Control with		*/
  /* enhanced security" supported).					*/
  if (ret == SD_SUCCESS)
    ret = mvl61850_ctl_lastapplerror_create ();
  return (ret);
  }
