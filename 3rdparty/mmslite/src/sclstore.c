/************************************************************************/
/* SISCO SOFTWARE MODULE HEADER *****************************************/
/************************************************************************/
/*	(c) Copyright Systems Integration Specialists Company, Inc.,	*/
/*	2004-2004 All Rights Reserved					*/
/*									*/
/* MODULE NAME : sclstore.c						*/
/* PRODUCT(S)  : MMS-EASE-LITE						*/
/*									*/
/* MODULE DESCRIPTION :							*/
/*	Functions to store information parsed from SCL file.		*/
/*									*/
/* GLOBAL FUNCTIONS DEFINED IN THIS MODULE :				*/
/*			scl_lntype_create				*/
/*			scl_lntype_add_do				*/
/*			scl_dotype_create				*/
/*			scl_dotype_add_da				*/
/*			scl_dotype_add_sdo				*/
/*			scl_dotype_add_da_val				*/
/*			scl_datype_create				*/
/*			scl_datype_add_bda				*/
/*			scl_datype_add_bda_val				*/
/*			scl_enumtype_create				*/
/*			scl_enumtype_add_enumval			*/
/*			scl_fcda_add					*/
/*			scl_dai_add					*/
/*			scl_dataset_add					*/
/*			scl_rcb_add					*/
/*			scl_lcb_add					*/
/*			scl_gcb_add					*/
/*			scl_ln_add					*/
/*			scl_ld_create					*/
/*			scl_header_save					*/
/*			scl_info_destroy				*/
/*									*/
/* CRITICAL: all functions in this module expect (ST_CHAR *) args to 	*/
/*	     be !=NULL. However, args may be empty strings (i.e. "").	*/
/*									*/
/* MODIFICATION LOG :							*/
/*  Date     Who   Rev     Comments					*/
/* --------  ---  ------   -------------------------------------------  */
/* 07/25/05  JRB    06     If nameStructure!=IEDName, ignore it and	*/
/*			   assume nameStructure=IEDName anyway.		*/
/* 06/29/05  CRM    05     Add scl_info_destroy.			*/
/* 06/24/05  JRB    04     Chg "ord" from unsigned to signed value.	*/
/* 02/15/05  JRB    03     Chg scl_ld_create to generate scl_ld->domName.*/
/*			   Chg scl_fcda_add to generate scl_fcda->domName.*/
/*			   Chg scl_ln_add to generate scl_ln->varName.	*/
/*			   Add scl_header_save.				*/
/* 07/19/04  JRB    02     Add scl_lcb_add, scl_gcb_add.		*/
/* 06/10/04  JRB    01     Initial Revision.				*/
/************************************************************************/
#include "glbtypes.h"
#include "sysincs.h"
#include "scl.h"
#include "sx_log.h"
#include "str_util.h"

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = __FILE__;
#endif


/* NOTE:
 * Functions with "scl_" prefix used while parsing SCL file to
 * store data in linked lists.
 * Functions with "scl2_" prefix (see sclproc.c) used to read info from
 * linked lists and create MMS objects (Domains, variables, NVLs, etc.).
 */

/************************************************************************/
/*			scl_lntype_create				*/
/* Begin creation of a Logical Node Type (LNodeType).			*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_lntype_create (
		SCL_INFO *scl_info,	/* struct to store all SCL info	*/
		ST_CHAR *id,		/* name used to reference this LN Type*/
		ST_CHAR *lnClass)	/* logical node class		*/
  {
SCL_LNTYPE *scl_lntype;

  scl_lntype = chk_calloc (1, sizeof (SCL_LNTYPE));
  strncpy (scl_lntype->id, id, sizeof (scl_lntype->id)-1);
  strncpy (scl_lntype->lnClass, lnClass, sizeof (scl_lntype->lnClass)-1);
  /* Add LNType to front of LNType List.	*/
  list_add_first (&scl_info->lnTypeHead, scl_lntype);
  return (SD_SUCCESS);
  }

/************************************************************************/
/*			scl_lntype_add_do				*/
/* Add a Data Object (DO) to a Logical Node Type (LNodeType).		*/
/* Adds to lntype created by most recent call to "scl_lntype_create".	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_lntype_add_do (
		SCL_INFO *scl_info,	/* add to this SCL info struct	*/
		ST_CHAR *name,		/* data object name		*/
		ST_CHAR *type)		/* data object type		*/

  {
SCL_DO *scl_do;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->lnTypeHead)
    {
    scl_do = chk_calloc (1, sizeof (SCL_DO));
    strncpy (scl_do->name, name, sizeof (scl_do->name)-1);
    strncpy (scl_do->type, type, sizeof (scl_do->type)-1);
    /* Add DO to front of DO List in first entry of LNType list	*/
    list_add_first (&scl_info->lnTypeHead->doHead, scl_do);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add DO to NULL LNTYPE");
  return (retCode);
  }

/************************************************************************/
/*			scl_dotype_create				*/
/* Begin creation of a Data Object Type (DOType).			*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_dotype_create (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *id,		/* name used to reference this DO Type*/
	ST_CHAR *cdc)		/* CDC name		*/
  {
SCL_DOTYPE *scl_dotype;

  scl_dotype = chk_calloc (1, sizeof (SCL_DOTYPE));
  strncpy (scl_dotype->id, id, sizeof (scl_dotype->id)-1);
  strncpy (scl_dotype->cdc, cdc, sizeof (scl_dotype->cdc)-1);
  /* Add DOType to front of DOType List.	*/
  list_add_first (&scl_info->doTypeHead, scl_dotype);
  return (SD_SUCCESS);
  }

/************************************************************************/
/*			scl_dotype_add_da				*/
/* Add a Data Attribute (DA) to a Data Object Type (DOType).		*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_dotype_add_da (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *name,		/* DA name		*/
	ST_CHAR *desc,		/* DA description (optional)*/
	ST_CHAR *sAddr,		/* DA sAddr	*/
	ST_CHAR *bType,		/* DA bType	*/
	ST_CHAR *valKind,	/* Spec, Conf, RO, or Set	*/
	ST_CHAR *type,		/* needed if bType="Struct" or "Enum"*/
	ST_UINT count,		/* num array entries*/
	ST_CHAR *fc,		/* functional constraint	*/
	ST_BOOLEAN dchg,	/* TrgOp (data change)	*/
	ST_BOOLEAN qchg,	/* TrgOp (quality change)	*/
	ST_BOOLEAN dupd)	/* TrgOp (data update)	*/
  {
SCL_DA *scl_da;

ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->doTypeHead)
    {
    scl_da = chk_calloc (1, sizeof (SCL_DA));
    /* CRITICAL: DA and SDO use same struct, "objtype" tells which one it is.*/
    scl_da->objtype = SCL_OBJTYPE_DA;
    /* Fill in appropriate structure members for DA.	*/
    strncpy (scl_da->name, name, sizeof (scl_da->name)-1);
    strncpy (scl_da->desc, desc, sizeof (scl_da->desc)-1);
    strncpy (scl_da->sAddr, sAddr, sizeof (scl_da->sAddr)-1);
    strncpy (scl_da->bType, bType, sizeof (scl_da->bType)-1);
    strncpy (scl_da->valKind, valKind, sizeof (scl_da->valKind)-1);
    strncpy (scl_da->type, type, sizeof (scl_da->type)-1);
    scl_da->count = count;
    strncpy (scl_da->fc, fc, sizeof (scl_da->fc)-1);
    scl_da->dchg = dchg;
    scl_da->qchg = qchg;
    scl_da->dupd = dupd;
    /* Add DA to front of DA List in first entry of DOType list	*/
    list_add_first (&scl_info->doTypeHead->daHead, scl_da);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add DA to NULL DO");
  return (retCode);
  }

/************************************************************************/
/*			scl_dotype_add_sdo				*/
/* Add a (SDO) to a Data Object Type (DOType).				*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_dotype_add_sdo (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *name,		/* SDO name				*/
	ST_CHAR *desc,		/* SDO description (optional)		*/
	ST_CHAR *type)		/* SDO type (ref to lower DOType)	*/
  {
SCL_DA *scl_da;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->doTypeHead)
    {
    scl_da = chk_calloc (1, sizeof (SCL_DA));
    /* CRITICAL: DA and SDO use same struct, "objtype" tells which one it is.
     * NOTE: Because this is SDO, the sAddr, bType, and valKind members of
     * the scl_da structure are NOT used.
     */
    scl_da->objtype = SCL_OBJTYPE_SDO;
    /* Fill in appropriate structure members for SDO.	*/
    strncpy (scl_da->name, name, sizeof (scl_da->name)-1);
    strncpy (scl_da->desc, desc, sizeof (scl_da->desc)-1);
    strncpy (scl_da->type, type, sizeof (scl_da->type)-1);
    /* Add DA to front of DA List in first entry of DOType list	*/
    list_add_first (&scl_info->doTypeHead->daHead, scl_da);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add SDO to NULL DO");
  return (retCode);
  }

/************************************************************************/
/*			scl_dotype_add_da_val				*/
/* Add a Val element to a DA which is being added to a DOType.		*/
/* Add to DA created by most recent call to scl_dotype_add_da.		*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_dotype_add_da_val (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *Val,		/* Val to add			*/
	ST_UINT sGroup)		/* optional Setting Group Number*/
  {
SCL_DA *scl_da;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->doTypeHead
      && scl_info->doTypeHead->daHead)
    {
    scl_da = scl_info->doTypeHead->daHead;	/* find first DA on list	*/
    assert (scl_da->objtype == SCL_OBJTYPE_SDO);	/* must be DA, not SDO	*/
    /* Fill in optional "Val" and "sGroup" members	*/
    scl_da->Val = chk_malloc (strlen(Val)+1);
    strcpy (scl_da->Val, Val);
    scl_da->sGroup = sGroup;
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add VAL to NULL DA");
  return (retCode);
  }

/************************************************************************/
/*			scl_datype_create				*/
/* Begin creation of a Data Attribute Type (DAType).			*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_datype_create (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *id)		/* name used to reference this DA Type*/
  {
SCL_DATYPE *scl_datype;

  scl_datype = chk_calloc (1, sizeof (SCL_DATYPE));
  strncpy (scl_datype->id, id, sizeof (scl_datype->id)-1);
  /* Add DAType to front of DAType List.	*/
  list_add_first (&scl_info->daTypeHead, scl_datype);
  return (SD_SUCCESS);
  }
/************************************************************************/
/*			scl_datype_add_bda				*/
/* Add a Basic Data Attribute (BDA) to a Data Attribute Type (DAType).	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_datype_add_bda (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *name,		/* BDA name		*/
	ST_CHAR *desc,		/* BDA description (optional)*/
	ST_CHAR *sAddr,
	ST_CHAR *bType,		/* data attribute type		*/
	ST_CHAR *valKind,	/* Spec, Conf, RO, or Set	*/
	ST_CHAR *type,		/* only used if bType="Struct" or "Enum"*/
	ST_UINT count)		/* num array entries	*/
  {
SCL_BDA *scl_bda;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->daTypeHead)
    {
    scl_bda = chk_calloc (1, sizeof (SCL_BDA));
    strncpy (scl_bda->name, name, sizeof (scl_bda->name)-1);
    strncpy (scl_bda->desc, desc, sizeof (scl_bda->desc)-1);
    strncpy (scl_bda->sAddr, sAddr, sizeof (scl_bda->sAddr)-1);
    strncpy (scl_bda->bType, bType, sizeof (scl_bda->bType)-1);
    strncpy (scl_bda->valKind, valKind, sizeof (scl_bda->valKind)-1);
    strncpy (scl_bda->type, type, sizeof (scl_bda->type)-1);
    scl_bda->count = count;
    /* Add BDA to front of BDA List in first entry of DAType list	*/
    list_add_first (&scl_info->daTypeHead->bdaHead, scl_bda);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add BDA to NULL DATYPE");
  return (retCode);
  }
/************************************************************************/
/*			scl_datype_add_bda_val				*/
/* Add a Val element to a BDA which is being added to a DAType.		*/
/* Add to BDA created by most recent call to scl_datype_add_bda.	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_datype_add_bda_val (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *Val,		/* Val to add			*/
	ST_UINT sGroup)		/* optional Setting Group Number*/
  {
SCL_BDA *scl_bda;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->daTypeHead
      && scl_info->daTypeHead->bdaHead)
    {
    scl_bda = scl_info->daTypeHead->bdaHead;	/* find first BDA on list	*/
    /* Fill in optional "Val" and "sGroup" members	*/
    scl_bda->Val = chk_malloc (strlen(Val)+1);
    strcpy (scl_bda->Val, Val);
    scl_bda->sGroup = sGroup;
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add VAL to NULL BDA");
  return (retCode);
  }


/************************************************************************/
/*			scl_enumtype_create				*/
/* Begin creation of an EnumType.					*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_enumtype_create (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *id)		/* name used to reference this EnumType*/
  {
SCL_ENUMTYPE *scl_enumtype;

  scl_enumtype = chk_calloc (1, sizeof (SCL_ENUMTYPE));
  strncpy (scl_enumtype->id, id, sizeof (scl_enumtype->id)-1);
  /* Add EnumType to front of EnumType List.	*/
  list_add_first (&scl_info->enumTypeHead, scl_enumtype);
  return (SD_SUCCESS);
  }


/************************************************************************/
/*			scl_enumtype_add_enumval			*/
/* Add an EnumVal to an EnumType.					*/
/* Add to EnumType created by most recent call to scl_enumtype_create.	*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_enumtype_add_enumval (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_INT ord,		/* ord attribute		*/
	ST_CHAR *EnumVal)	/* EnumVal element		*/
  {
SCL_ENUMVAL *scl_enumval;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->enumTypeHead)
    {
    scl_enumval = chk_calloc (1, sizeof (SCL_ENUMVAL));
    scl_enumval->ord = ord;
    strncpy (scl_enumval->EnumVal, EnumVal, sizeof (scl_enumval->EnumVal)-1);
    /* Add EnumVal to front of EnumVal List in first entry of EnumType list	*/
    list_add_first (&scl_info->enumTypeHead->enumvalHead, scl_enumval);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add ENUMVAL to NULL ENUMTYPE");
  return (retCode);
  }


/************************************************************************/
/*			scl_fcda_add				*/
/* Allocates a SCL_FCDA struct, fills it in,				*/
/* and adds it to the linked list "fcdaHead" in SCL_DATASET.		*/
/************************************************************************/
ST_RET scl_fcda_add (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *ldInst,
	ST_CHAR *prefix,
	ST_CHAR *lnInst,
	ST_CHAR *lnClass,
	ST_CHAR *doName,
	ST_CHAR *daName,
	ST_CHAR *fc)
  {
SCL_FCDA *scl_fcda;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  scl_fcda = chk_calloc (1, sizeof (SCL_FCDA));	/* free it on any error	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->ldHead
      && scl_info->ldHead->lnHead
      && scl_info->ldHead->lnHead->datasetHead)
    {
    /* Allow nameStructure="IEDName" (domain name = IED name + LDevice inst)	*/
    if (scl_info->Header.nameStructure == SCL_NAMESTRUCTURE_IEDNAME)
      {
      if (strlen(scl_info->iedName) + strlen(ldInst) <= MAX_IDENT_LEN)
        {
        strcpy (scl_fcda->domName, scl_info->iedName);	/* construct domain name*/
        strcat (scl_fcda->domName, ldInst);
        retCode = SD_SUCCESS;
        }
      else
        SXLOG_ERR0 ("Cannot add FCDA: constructed domain name too long");
      }
    else
      {		/* Must be SCL_NAMESTRUCTURE_FUNCNAME	*/
      /* DEBUG: replace this log with code to handle nameStructure="FuncName"*/
      SXLOG_ERR0 ("Cannot add FCDA: nameStructure='FuncName' not currently supported");
      }
    }
  else
    SXLOG_ERR0 ("Cannot add FCDA to NULL DATASET");

  if (retCode == SD_SUCCESS)
    {
    strncpy (scl_fcda->ldInst, ldInst, sizeof (scl_fcda->ldInst)-1);
    strncpy (scl_fcda->prefix, prefix, sizeof (scl_fcda->prefix)-1);
    strncpy (scl_fcda->lnInst, lnInst, sizeof (scl_fcda->lnInst)-1);
    strncpy (scl_fcda->lnClass, lnClass, sizeof (scl_fcda->lnClass)-1);
    strncpy (scl_fcda->doName, doName, sizeof (scl_fcda->doName)-1);
    strncpy (scl_fcda->daName, daName, sizeof (scl_fcda->daName)-1);
    strncpy (scl_fcda->fc, fc, sizeof (scl_fcda->fc)-1);
    /* Add FCDA to front of FCDA List.	*/
    list_add_first (&scl_info->ldHead->lnHead->datasetHead->fcdaHead, scl_fcda);
    }
  else
    chk_free (scl_fcda);

  return (retCode);
  }

/************************************************************************/
/*			scl_dai_add					*/
/* Allocates a SCL_DAI struct, fills it in,				*/
/* and adds it to the linked list "daiHead" in SCL_LN.			*/
/************************************************************************/
ST_RET scl_dai_add (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *flattened,	/* flattened attribute name		*/
				/* constructed from "name" & "ix"	*/
				/* from DOI, SDI, & DAI			*/
	ST_CHAR *Val,		/* attribute value text from DAI	*/
				/* allocate appropriate size buffer	*/
	ST_CHAR *sAddr,		/* from DAI				*/
	ST_CHAR *valKind)	/* from DAI				*/
  {
SCL_DAI *scl_dai;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->ldHead
      && scl_info->ldHead->lnHead)
    {
    scl_dai = chk_calloc (1, sizeof (SCL_DAI));
    strncpy (scl_dai->flattened, flattened, sizeof (scl_dai->flattened)-1);
    scl_dai->Val = chk_malloc (strlen(Val)+1);	/* alloc "Val"		*/
    strcpy (scl_dai->Val, Val);
    strncpy (scl_dai->sAddr, sAddr, sizeof (scl_dai->sAddr)-1);
    strncpy (scl_dai->valKind, valKind, sizeof (scl_dai->valKind)-1);
    /* Add DAI to front of DAI List.	*/
    list_add_first (&scl_info->ldHead->lnHead->daiHead, scl_dai);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add DAI to NULL LN");
  return (retCode);
  }

/************************************************************************/
/*			scl_dataset_add				*/
/* Allocates a SCL_DATASET struct, fills it in,				*/
/* and adds it to the linked list "datasetHead" in SCL_LN.		*/
/************************************************************************/
ST_RET scl_dataset_add (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *name,		/* DataSet name				*/
	ST_CHAR *desc)		/* DataSet description (optional)	*/
				/* TRUNCATED if longer than buffer	*/
  {
SCL_DATASET *scl_dataset;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->ldHead
      && scl_info->ldHead->lnHead)
    {
    scl_dataset = chk_calloc (1, sizeof (SCL_DATASET));
    strncpy (scl_dataset->name, name, sizeof (scl_dataset->name)-1);
    strncpy (scl_dataset->desc, desc, sizeof (scl_dataset->desc)-1);
    /* Add DATASET to front of DATASET List.	*/
    list_add_first (&scl_info->ldHead->lnHead->datasetHead, scl_dataset);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add DATASET to NULL LN");
  return (retCode);
  }

/************************************************************************/
/*			scl_rcb_add					*/
/* Allocates a SCL_RCB struct, fills it in,				*/
/* and adds it to the linked list "rcbHead" in SCL_LN.			*/
/* NOTE: the RptEnabled element of the SCL file is ignored. SISCO software*/
/*	does not need to know which clients may access the RCB.		*/
/************************************************************************/
ST_RET scl_rcb_add (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *name,		/* RCB name				*/
	ST_CHAR *desc,		/* RCB description (optional)		*/
				/* TRUNCATED if longer than buffer	*/
	ST_CHAR *datSet,
	ST_UINT intgPd,
	ST_CHAR *rptID,
	ST_UINT confRev,
	ST_BOOLEAN buffered,	/* TRUE if this is buffered RCB		*/
	ST_UINT bufTime,
	ST_UINT8 *TrgOps,	/* 8-bit bitstring			*/
				/* Pointer to 1-byte array		*/
				/* Boolean vals from SCL file		*/
				/* (dchg, qchg, dupd, & period)		*/
				/* used to set bits in TrgOps bitstring	*/
	ST_UINT8 *OptFlds)	/* 9-bit bitstring			*/
				/* Pointer to 2-byte array		*/
				/* Boolean vals from SCL file		*/
				/* (seqNum, timeStamp, dataSet,		*/
				/* reasonCode, dataRef, bufOvfl,	*/
				/* entryID, configRef)			*/
				/* segmentation boolean is ignored	*/
				/* used to set bits in OptFlds bitstring*/
  {
SCL_RCB *scl_rcb;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->ldHead
      && scl_info->ldHead->lnHead)
    {
    scl_rcb = chk_calloc (1, sizeof (SCL_RCB));
    strncpy (scl_rcb->name, name, sizeof (scl_rcb->name)-1);
    strncpy (scl_rcb->desc, desc, sizeof (scl_rcb->desc)-1);
    strncpy (scl_rcb->datSet, datSet, sizeof (scl_rcb->datSet)-1);
    scl_rcb->intgPd = intgPd;
    strncpy (scl_rcb->rptID, rptID, sizeof (scl_rcb->rptID)-1);
    scl_rcb->confRev = confRev;
    scl_rcb->buffered = buffered;
    scl_rcb->bufTime = bufTime;
    scl_rcb->TrgOps [0] = TrgOps [0];	/* just one byte array	*/
    scl_rcb->OptFlds [0] = OptFlds [0];	/* 2 byte array		*/
    scl_rcb->OptFlds [1] = OptFlds [1];

    /* Add RCB to front of RCB List.	*/
    list_add_first (&scl_info->ldHead->lnHead->rcbHead, scl_rcb);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add RCB to NULL LN");
  return (retCode);
  }

/************************************************************************/
/*			scl_lcb_add					*/
/* Add a LOG Control Block (LCB).					*/
/* Allocates a SCL_LCB struct, fills it in,				*/
/* and adds it to the linked list "lcbHead" in SCL_LN.			*/
/************************************************************************/
ST_RET scl_lcb_add (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *name,		/* LCB name				*/
	ST_CHAR *desc,		/* LCB description (optional)		*/
				/* TRUNCATED if longer than buffer	*/
	ST_CHAR *datSet,
	ST_UINT intgPd,
	ST_CHAR *logName,
	ST_BOOLEAN logEna,
	ST_BOOLEAN reasonCode,
	ST_UINT8 *TrgOps)	/* 8-bit bitstring			*/
				/* Pointer to 1-byte array		*/
				/* Boolean vals from SCL file		*/
				/* (dchg, qchg, dupd, & period)		*/
				/* used to set bits in TrgOps bitstring	*/
  {
SCL_LCB *scl_lcb;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->ldHead
      && scl_info->ldHead->lnHead)
    {
    scl_lcb = chk_calloc (1, sizeof (SCL_LCB));
    strncpy (scl_lcb->name, name, sizeof (scl_lcb->name)-1);
    strncpy (scl_lcb->desc, desc, sizeof (scl_lcb->desc)-1);
    strncpy (scl_lcb->datSet, datSet, sizeof (scl_lcb->datSet)-1);
    scl_lcb->intgPd = intgPd;
    strncpy (scl_lcb->logName, logName, sizeof (scl_lcb->logName)-1);
    scl_lcb->logEna = logEna;
    scl_lcb->reasonCode = reasonCode;
    scl_lcb->TrgOps [0] = TrgOps [0];	/* just one byte array	*/

    /* Add LCB to front of LCB List.	*/
    list_add_first (&scl_info->ldHead->lnHead->lcbHead, scl_lcb);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add LCB to NULL LN");
  return (retCode);
  }

/************************************************************************/
/*			scl_gcb_add					*/
/* Add a GOOSE Control Block (GCB).					*/
/* Allocates a SCL_GCB struct, fills it in,				*/
/* and adds it to the linked list "gcbHead" in SCL_LN.			*/
/* NOTE: The SCL file may also contain one or more "IEDName" elements to*/
/*       indicate IEDs that should subscribe for GOOSE data. We have no	*/
/*       way to use this information, so it is ignored.			*/
/************************************************************************/
ST_RET scl_gcb_add (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *name,		/* GCB name				*/
	ST_CHAR *desc,		/* GCB description (optional)		*/
				/* TRUNCATED if longer than buffer	*/
	ST_CHAR *datSet,
	ST_UINT confRev,
	ST_BOOLEAN isGoose,
	ST_CHAR *appID)
  {
SCL_GCB *scl_gcb;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->ldHead
      && scl_info->ldHead->lnHead)
    {
    scl_gcb = chk_calloc (1, sizeof (SCL_GCB));
    strncpy (scl_gcb->name, name, sizeof (scl_gcb->name)-1);
    strncpy (scl_gcb->desc, desc, sizeof (scl_gcb->desc)-1);
    strncpy (scl_gcb->datSet, datSet, sizeof (scl_gcb->datSet)-1);
    scl_gcb->confRev = confRev;
    scl_gcb->isGoose = isGoose;
    strncpy (scl_gcb->appID, appID, sizeof (scl_gcb->appID)-1);

    /* Add GCB to front of GCB List.	*/
    list_add_first (&scl_info->ldHead->lnHead->gcbHead, scl_gcb);
    retCode = SD_SUCCESS;
    }
  else
    SXLOG_ERR0 ("Cannot add GCB (GOOSE Control Block) to NULL LN");
  return (retCode);
  }

/************************************************************************/
/*			scl_ln_add					*/
/* Allocates a SCL_LN struct, fills it in,				*/
/* and adds it to the linked list "lnHead" in SCL_LD.			*/
/************************************************************************/
ST_RET scl_ln_add (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *desc,		/* LN description (optional)		*/
				/* TRUNCATED if longer than buffer	*/
	ST_CHAR *lnType,	/* LN lnType				*/
	ST_CHAR *lnClass,	/* LN lnClass				*/
	ST_CHAR *inst,		/* LN inst				*/
	ST_CHAR *prefix)	/* LN prefix				*/
  {
SCL_LN *scl_ln;
ST_RET retCode = SD_FAILURE;	/* assume failure	*/

  /* All higher level linked lists must be initialized.	*/
  if (scl_info->ldHead)
    {
    if (strlen(prefix) + strlen(lnClass) + strlen(inst) <= MAX_IDENT_LEN)
      {
      scl_ln = chk_calloc (1, sizeof (SCL_LN));
      strcpy (scl_ln->varName, prefix);	/* construct variable name*/
      strcat (scl_ln->varName, lnClass);
      strcat (scl_ln->varName, inst);

      strncpy (scl_ln->desc, desc, sizeof (scl_ln->desc)-1);
      strncpy (scl_ln->lnType, lnType, sizeof (scl_ln->lnType)-1);
      strncpy (scl_ln->lnClass, lnClass, sizeof (scl_ln->lnClass)-1);
      strncpy (scl_ln->inst, inst, sizeof (scl_ln->inst)-1);
      strncpy (scl_ln->prefix, prefix, sizeof (scl_ln->prefix)-1);
      /* Add LN to front of LN List.	*/
      list_add_first (&scl_info->ldHead->lnHead, scl_ln);
      retCode = SD_SUCCESS;
      }
    else
      SXLOG_ERR0 ("Cannot add LN: constructed variable name too long");
    }
  else
    SXLOG_ERR0 ("Cannot add LN to NULL LD");
  return (retCode);
  }

/************************************************************************/
/*			scl_ld_create					*/
/* Allocates SCL_LD struct						*/
/* and adds it to the linked list "ldHead" in SCL_INFO.			*/
/************************************************************************/
ST_RET scl_ld_create (
	SCL_INFO *scl_info,	/* main struct where all SCL info stored*/
	ST_CHAR *desc,		/* LD description (optional)		*/
				/* TRUNCATED if longer than buffer	*/
	ST_CHAR *inst)		/* LD inst				*/
  {
SCL_LD *scl_ld;
ST_RET retcode = SD_FAILURE;	/* assume failure	*/

  scl_ld = chk_calloc (1, sizeof (SCL_LD));	/* free it on any error	*/

  /* Allow "nameStructure=IEDName" (domain name = IED name + LDevice inst)	*/
  if (scl_info->Header.nameStructure == SCL_NAMESTRUCTURE_IEDNAME)
    {
    if (strlen(scl_info->iedName) + strlen(inst) <= MAX_IDENT_LEN)
      {
      strcpy (scl_ld->domName, scl_info->iedName);	/* construct domain name*/
      strcat (scl_ld->domName, inst);
      retcode = SD_SUCCESS;
      }
    else
      SXLOG_ERR0 ("Cannot create LD: constructed domain name too long");
    }
  else
    {		/* Must be SCL_NAMESTRUCTURE_FUNCNAME	*/
    /* DEBUG: replace this log with code to handle nameStructure="FuncName"*/
    SXLOG_ERR0 ("Cannot create LD: nameStructure='FuncName' not currently supported");
    }

  if (retcode == SD_SUCCESS)
    {
    strncpy (scl_ld->desc, desc, sizeof (scl_ld->desc)-1);
    strncpy (scl_ld->inst, inst, sizeof (scl_ld->inst)-1);
    /* Add LD to front of LD List.	*/
    list_add_first (&scl_info->ldHead, scl_ld);
    }
  else
    chk_free (scl_ld);

  return (retcode);
  }

/************************************************************************/
/*			scl_header_save					*/
/* Save "Header" information from SCL file.				*/
/* RETURNS:	SD_SUCCESS or error code				*/
/************************************************************************/
ST_RET scl_header_save (SCL_INFO *sclInfo, ST_CHAR *id, ST_CHAR *nameStructure)
  {
ST_RET retcode = SD_SUCCESS;
  strncpy_safe (sclInfo->Header.id, id, MAX_IDENT_LEN);
  /* Only nameStructure=IEDName allowed. If nameStructure!=IEDName,	*/
  /* ignore it and assume nameStructure=IEDName anyway.			*/
  if (strcmp(nameStructure, "IEDName") != 0)
    SXLOG_ERR1 ("Header attribute nameStructure=%s not allowed. Assuming nameStructure=IEDName (i.e. 'Product Naming')", nameStructure);
  sclInfo->Header.nameStructure = SCL_NAMESTRUCTURE_IEDNAME;	/* always this*/

  return (retcode);
  }

/************************************************************************/
/*			scl_info_destroy				*/
/* Destroy all info stored in the SCL_INFO structure by "scl_parse".	*/
/************************************************************************/
ST_VOID scl_info_destroy (SCL_INFO *scl_info)
  {
SCL_LNTYPE *lnType;	
SCL_DO *scl_do;
SCL_LD *scl_ld;
SCL_LN *scl_ln;
SCL_RCB *scl_rcb;
SCL_LCB *scl_lcb;
SCL_GCB *scl_gcb;
SCL_DAI *scl_dai;
SCL_DATASET *scl_dataset;
SCL_FCDA *scl_fcda;
SCL_DATYPE * scl_daType;
SCL_BDA *scl_bda;
SCL_ENUMTYPE *scl_enum;
SCL_ENUMVAL *scl_enumval;
SCL_DOTYPE *scl_doType;	
SCL_DA *scl_da;	

  while ((scl_daType = (SCL_DATYPE *) list_get_first (&scl_info->daTypeHead)) != NULL)
    {	
    while ((scl_bda = (SCL_BDA *) list_get_first (&scl_daType->bdaHead)) != NULL)
      {	
      chk_free (scl_bda);
      }
    chk_free (scl_daType);
    }

  while ((lnType = (SCL_LNTYPE *) list_get_first (&scl_info->lnTypeHead)) != NULL)
    {	
    while ((scl_do = (SCL_DO *) list_get_first (&lnType->doHead)) != NULL)
      {	
      chk_free (scl_do);
      }
    chk_free (lnType);
    }
  while ((scl_doType = (SCL_DOTYPE *) list_get_first (&scl_info->doTypeHead)) != NULL)
    {	
    while ((scl_da = (SCL_DA *) list_get_first (&scl_doType->daHead)) != NULL)
      {	
      chk_free (scl_da);
      }
    chk_free (scl_doType);
    }
  while ((scl_enum = (SCL_ENUMTYPE *) list_get_first (&scl_info->enumTypeHead)) != NULL)
    {	
    while ((scl_enumval = (SCL_ENUMVAL *) list_get_first (&scl_enum->enumvalHead)) != NULL)
      {	
      chk_free (scl_enumval);
      }
    chk_free (scl_enum);
    }
  while ((scl_ld = (SCL_LD *) list_get_first (&scl_info->ldHead)) != NULL)
    {	
    while ((scl_ln = (SCL_LN *) list_get_first (&scl_ld->lnHead)) != NULL)
      {	
      while ((scl_dai = (SCL_DAI *) list_get_first (&scl_ln->daiHead)) != NULL)
	{	
        chk_free (scl_dai->Val);
	chk_free (scl_dai);
	}

      while ((scl_dataset = (SCL_DATASET *) list_get_first (&scl_ln->datasetHead)) != NULL)
	{	
	while ((scl_fcda = (SCL_FCDA *) list_get_first (&scl_dataset->fcdaHead)) != NULL)
	  {	
	  chk_free (scl_fcda);
	  }
	chk_free (scl_dataset);
	}

      while ((scl_rcb = (SCL_RCB *) list_get_first (&scl_ln->rcbHead)) != NULL)
	{	
	chk_free (scl_rcb);
	}

      while ((scl_lcb = (SCL_LCB *) list_get_first (&scl_ln->lcbHead)) != NULL)
	{	
	chk_free (scl_lcb);
	}

      while ((scl_gcb = (SCL_GCB *) list_get_first (&scl_ln->gcbHead)) != NULL)
	{	
	chk_free (scl_gcb);
	}
      chk_free (scl_ln);
      }
    chk_free (scl_ld);
    }
  }
