/************************************************************************/
/* SISCO SOFTWARE MODULE HEADER *****************************************/
/************************************************************************/
/*	(c) Copyright Systems Integration Specialists Company, Inc.,	*/
/*	2002-2005 All Rights Reserved					*/
/*									*/
/* MODULE NAME : mvl61850.c						*/
/* PRODUCT(S)  : MMSEASE-LITE						*/
/*									*/
/* MODULE DESCRIPTION :							*/
/*	Code to support IEC-61850 Reporting as a Server.		*/
/*									*/
/* GLOBAL FUNCTIONS DEFINED IN THIS MODULE :				*/
/*	mvl61850_rcb_chk_state						*/
/*	mvl61850_brcb_client_service					*/
/*	mvl61850_urcb_client_service					*/
/*	mvl61850_brcb_rpt_enc						*/
/*	mvl61850_brcb_rpt_send						*/
/*	mvl61850_rcb_build						*/
/*	mvl61850_brcb_rpt_lists_clean					*/
/*									*/
/* MODIFICATION LOG :							*/
/*  Date     Who   Rev     Comments					*/
/* --------  ---  ------   -------------------------------------------  */
/* 07/11/05  JRB     17    BUG FIX: Set cur_bufsize=0 after PurgeBuf write.*/
/*			   Set BufOvfl=SD_FALSE after PurgeBuf write	*/
/*			   (not clear in 61850, but passes KEMA test).	*/
/* 07/08/05  JRB     16    For URCB, ignore BUFOVFL, ENTRYID bits in	*/
/*			   OptFlds to conform to 61850-8-1.		*/
/* 06/27/05  JRB     15    mvlu_entryid_rd_ind: return lastSentEntryID.	*/
/*			   Old code returned "last queued" EntryID.	*/
/* 06/27/05  JRB     14    _mvlu_get_rd_rcb: add (MVLU_RPT_CLIENT **) arg*/
/* 05/16/05  JRB     13    Set failure=ARE_TEMP_UNAVAIL when trying to	*/
/*			   write RCB elements while RptEna=TRUE.	*/
/*			   Del mvlu_sqnum_int16u_wr.. (not writable).	*/
/* 05/04/05  JRB     12    Call u_mvlu_rpt_time_get just once BEFORE	*/
/*			   main loop in ..rcb_build so that each	*/
/*			   segmented report has the same time stamp.	*/
/* 01/19/05  JRB     11    Add mvl61850_beh_stval_rd_ind.		*/
/* 08/20/04  JRB     10    Increment EntryID before encoding rpt,	*/
/*			   so EntryID encoded in rpt matches EntryID	*/
/*			   stored in BUFLIST_ENTRY struct.		*/
/* 08/06/04  EJV     09    mvlu_entryid_wr_ind: add typecast.		*/
/* 06/30/04  JRB     08    Add mvlu_sqnum_int16u_rd(wr)_ind_fun & use	*/
/*			   SqNumInt16u instead of SqNum for BRCB.	*/
/*			   Chg RptID type to vstring65.			*/
/*			   Del SCL parsing functions:			*/
/*			    mvl61850_ln_create_start, mvl61850_do_create,*/
/*			    mvl61850_da_create, mvl61850_ln_create_finish,*/
/*			    & mvl61850_ln_destroy. New SCL standard	*/
/*			    makes these obsolete.			*/
/* 03/18/04  JRB     07    Fix dataref in reports by adding scope.	*/
/* 12/17/03  JRB     06    61850-8-1 FDIS changes:			*/
/*			   Add ConfRev to rpt if enabled by OptFlds.	*/
/*			   Move SubSeqNum, MoreSegmentsFollow to just	*/
/*			   before inclusion bitstring.			*/
/*			   Save TimeofEntry in "basrcb".		*/
/*			   Add mvlu_timeofentry_rd_ind.			*/
/* 07/09/03  JRB     05    Del assert in mvlu_gi_scan_done so GI works	*/
/*			   for URCB too.				*/
/* 04/14/03  JRB     04    Eliminate compiler warnings.			*/
/* 04/04/03  JRB     03    Fix integrity/GI scan code so multiple	*/
/*			   concurrent scans don't corrupt one another.	*/
/* 03/13/03  JRB     02    Add URCB support: rename/rearrange some things*/
/*			   Add code for 61850 dynamic type creation.	*/
/*			   Trigger Intg Rpt ONLY by setting IntgPd!=0.	*/
/*			   Trigger GI ONLY by writing GI!=0.		*/
/*			   Move bstrcpy, bvstrcpy to "asn1r.c".		*/
/*			   Fix report segmenting (see chk_seg_needed).	*/
/* 12/15/02  JRB     01    Created					*/
/************************************************************************/
#include "glbtypes.h"
#include "sysincs.h"
#include "mvl_uca.h"
#include "mvl_log.h"
#include "mvl_acse.h"	/* need mvl_cfg_info	*/

/* DEBUG: Should "mvl_enc_va_data" be moved to a common module?	*/

/* DEBUG: 61850 doesn't say when to clear the BufOvfl flag.	*/
/*        It may make sense to clear it when PurgeBuf received.	*/

/* BUFFERING OF REPORTS:
 * --------------------
 * All buffering of reports for Buffered Report Controls are handled
 * automatically (no user intervention). For each BRCB, 2 buffers (linked lists)
 * are maintained, "rpts_queued_list" and "rpts_sent_list".
 * The "rpts_sent_list" is required because IEC-61850 allows the client
 * to request resending of reports by specifying the EntryID of the last report
 * it received. The maximum number of bytes to store in the buffers
 * ("rpts_queued_list" and "rpts_sent_list" combined) is a user
 * configurable parameter.
 *
 * When the maximum number of bytes is exceeded, the oldest report in the
 * "rpts_sent_list" buffer is discarded. If the "rpts_sent_list" buffer
 * is empty, then the oldest report in the "rpts_queued_list" buffer
 * is discarded, and the "Buffer Overflow" flag (BufOvfl) is set in
 * the BRCB.
 * 
 * The standard SISCO linked list functions are used for buffering of reports.
 */

/* NOTE: "brcbCtrl.max_pdu_size" is used to determine if a BRCB has been enabled
 * once before (i.e. max_pdu_size != 0 if BRCB was enabled once before).
 */

/************************************************************************/
/* For debug version, use a static pointer to avoid duplication of	*/
/* __FILE__ strings.							*/
/************************************************************************/

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = __FILE__;
#endif


static ST_BOOLEAN chk_seg_needed (MVLU_RPT_CLIENT *rptClient,
			ST_INT cur_va_index,	/* input arg	*/
			ST_INT *next_va_index);	/* output arg	*/
static ST_RET mvl61850_brcb_rpt_set_entryid (MVLU_RPT_CLIENT *rptClient, ST_UCHAR *EntryID);

/************************************************************************/
/*			print macros for debugging			*/
/************************************************************************/
#if 0	/* enable to see queue activity.	*/
#define print_queues(brcb_ctrl) \
	do { ST_INT j; \
	  printf ("QUEUED"); \
	  for (j=0;j<brcb_ctrl->rpts_queued_count;j++)  putchar('.'); \
	  printf (" SENT"); \
	  for (j=0;j<brcb_ctrl->rpts_sent_count;j++)  putchar('.'); \
	  putchar('\n'); \
	  } while (0)
#define print_msg0(fmt)		printf (fmt)
#define print_msg1(fmt,a)	printf (fmt,a)
#else
#define print_queues(brcb_ctrl)
#define print_msg0(fmt)
#define print_msg1(fmt,a)
#endif

/******
 *			mvl61850_rcb_chk_state
 * Check RCB state and build/send report if necessary. This function works for
 * BRCB or URCB.
 */
ST_VOID mvl61850_rcb_chk_state (MVLU_RPT_CTRL *rptCtrl,
			MVLU_RPT_CLIENT *rptClient, 
			ST_DOUBLE timeNow)
  {
  /* If URCB enabled or BRCB enabled ONCE, chk Integrity period & triggers.*/
  if (rptClient->basrcb.RptEna
      || (rptClient->rpt_ctrl->rcb_type == RCB_TYPE_IEC_BRCB
          && rptClient->rpt_ctrl->brcbCtrl.max_pdu_size))	
    {
    /* Chk for Integrity Period timeout.	*/
    mvlu_integrity_timeout (rptClient, timeNow);

    /* Chk for other triggers.	*/
    /* NOTE: numTrgs ONLY incremented if changes matched the TrgOps.	*/
    if (rptClient->numTrgs > 0)
      {
      /* If BufTim disabled (=0) OR BufTim expired, send report now.	*/
      if (rptClient->basrcb.BufTim == 0 || timeNow > rptClient->buf_time_done)
        {
        MVLU_LOG_FLOW1 ("Non-Integrity report for client %08lx", rptClient);
        mvl61850_rcb_build (rptCtrl, rptClient, MVLU_RPT_TYPE_RBE);
        }
      }
    }	/* end if rpt enabled at least once	*/
  return;
  }

/******
 *			mvl61850_brcb_client_service
 *
 * Check the BRCB state and, if necessary,
 * encode, queue, AND/OR send IEC "Buffered" reports.
 */
ST_VOID mvl61850_brcb_client_service (MVLU_RPT_CTRL *rptCtrl,
			MVLU_RPT_CLIENT *rptClient, 
			ST_DOUBLE timeNow)
  {
BUFLIST_ENTRY *entry;

  /* Check BRBC state and, if necessary, encode AND queue up report.	*/
  mvl61850_rcb_chk_state (rptCtrl, rptClient, timeNow);

  /* Now, examine BRCB state and send report if necessary.
   * If connected, reports are enabled, reports are queued, AND stack buffers
   * are available, send a report.
   */
  if (rptClient->netInfo  &&			/* connected	*/
      rptClient->basrcb.RptEna  &&		/* rpts enabled	*/
      rptCtrl->brcbCtrl.rpts_queued_list)	/* rpts queued	*/
    {
    if (mvl_ureq_bufs_avail (rptClient->netInfo) > 0)	/* stack bufs avail to send rpt	*/
      {
      S_LOCK_COMMON_RESOURCES();
      entry = list_get_first (&rptCtrl->brcbCtrl.rpts_queued_list);
      S_UNLOCK_COMMON_RESOURCES();
      rptCtrl->brcbCtrl.rpts_queued_count--;
      assert (entry);	/* get should never fail in this case	*/
      mvl61850_brcb_rpt_send (rptClient->netInfo, &rptCtrl->brcbCtrl, entry);
      }
    else
      print_msg0 ("STACK BUFFERS NOT AVAILABLE TO SEND REPORT\n");
    }
  return;
  }


/******
 *			mvl61850_urcb_client_service
 *
 * Check the URCB state and, if necessary,
 * encode AND send IEC "Unbuffered" reports.
 */
ST_VOID mvl61850_urcb_client_service (MVLU_RPT_CTRL *rptCtrl,
			MVLU_RPT_CLIENT *rptClient, 
			ST_DOUBLE timeNow)
  {
  /* If no buffers are available to send unbuffered reports, don't waste time
   * checking timers, scanning, etc.
   */
  if (mvl_ureq_bufs_avail (rptClient->netInfo) <= 0)	/* stack bufs avail to send rpt	*/
    {
    print_msg0 ("STACK BUFFERS NOT AVAILABLE TO SEND REPORT\n");
    return;
    }

  /* Check URBC state and, if necessary, encode AND send report.	*/
  mvl61850_rcb_chk_state (rptCtrl, rptClient, timeNow);
  return;
  }


/******
 *			mvl61850_brcb_rpt_enc
 *
 * Encodes an Information Report for a BRCB, then saves it on a linked list.
 * The user must periodically call "mvl61850_brcb_client_service" to get 
 * info rpts off the linked list and send them.
 * NOTE: Similar to "mvl_info_variables" but does NOT send.
 */
ST_RET mvl61850_brcb_rpt_enc (MVLU_RPT_CLIENT *rptClient)
{
BUFLIST_ENTRY *entry;
ST_INT target_bufsize;	/* size needed to have room for this rpt	*/
ST_RET retCode;
ASN1_ENC_CTXT aCtx;
ST_UCHAR *my_enc_buf;
ST_UCHAR *enc_ptr;			/* ptr to ASN.1 encoded message	*/
ST_INT    enc_len;			/* len of ASN.1 encoded message	*/
MVL_NET_INFO *net_info;
MVL_NVLIST_CTRL *rptNvl;
MVL61850_BRCB_CTRL *brcb_ctrl;
ST_BOOLEAN listOfVars = SD_FALSE;	/* Rpts ALWAYS sent as NVL.	*/

  net_info =	rptClient->netInfo;
  rptNvl =	&rptClient->rpt_ctrl->rptNvl;
  brcb_ctrl =	&rptClient->rpt_ctrl->brcbCtrl;

  my_enc_buf = mvl_enc_buf_alloc (mmsl_enc_buf_size);

  /* Encode the Information Report	*/
  asn1r_strt_asn1_bld (&aCtx, my_enc_buf, mmsl_enc_buf_size);/*CRITICAL*/
  retCode = mvl_encode_info_rpt (net_info, rptNvl, listOfVars, &aCtx);

  if (retCode == SD_SUCCESS)		/* encode successful	*/
    {
    /* Get the ptr and len of the encoded Information Report.	*/
    enc_ptr = ASN1_ENC_PTR(&aCtx);
    enc_len = ASN1_ENC_LEN(&aCtx);

    /* Buffer must be at least big enough for this rpt.	*/
    assert (brcb_ctrl->brcb_bufsize >= enc_len);

    target_bufsize = brcb_ctrl->brcb_bufsize - enc_len;

    /* If not enough room, discard oldest report sent.	*/
    while (brcb_ctrl->cur_bufsize > target_bufsize && brcb_ctrl->rpts_sent_list != NULL)
      {
    S_LOCK_COMMON_RESOURCES();
      entry = list_get_first (&brcb_ctrl->rpts_sent_list);
    S_UNLOCK_COMMON_RESOURCES();
      brcb_ctrl->rpts_sent_count--;
      brcb_ctrl->cur_bufsize -= entry->data_len;
      buflist_entry_destroy (entry);
      }
    /* If still not enough room, discard oldest report to send.	*/
    while (brcb_ctrl->cur_bufsize > target_bufsize && brcb_ctrl->rpts_queued_list != NULL)
      {
    S_LOCK_COMMON_RESOURCES();
      entry = list_get_first (&brcb_ctrl->rpts_queued_list);
    S_UNLOCK_COMMON_RESOURCES();
      brcb_ctrl->rpts_queued_count--;
      brcb_ctrl->cur_bufsize -= entry->data_len;
      buflist_entry_destroy (entry);
      brcb_ctrl->BufOvfl = SD_TRUE;	/* lost rpts. set overflow flag	*/
      brcb_ctrl->rpts_lost_count++;	/* keep a count of lost reports	*/
      print_msg1 ("Dropping QUEUED report. Num dropped = %d\n",
                  brcb_ctrl->rpts_lost_count);
      }

    /* At this point there MUST be room for this report.	*/
    brcb_ctrl->cur_bufsize += enc_len;

    /* Alloc list entry and copy data to it.	*/
    entry = buflist_entry_create (rptClient->basrcb.EntryID, enc_ptr, enc_len);

    /* Add list entry to list.	*/
    S_LOCK_COMMON_RESOURCES();
    retCode = list_add_last (&brcb_ctrl->rpts_queued_list, entry);
    S_UNLOCK_COMMON_RESOURCES();
    brcb_ctrl->rpts_queued_count++;
    print_queues (brcb_ctrl);			/* just for debug	*/
    }	/* end if encode successful	*/

  /* Data has been copied to list. Enc buf is no longer needed.*/
  mvl_enc_buf_free (my_enc_buf);

  return (retCode);
}

/******
 *			mvl61850_brcb_rpt_send
 *
 * Sends Information Report for BRCB.
 */
ST_RET mvl61850_brcb_rpt_send (MVL_NET_INFO *net_info, 
			MVL61850_BRCB_CTRL *brcb_ctrl,
			BUFLIST_ENTRY *entry)
  {
ST_RET retCode;

  retCode = _mvl_send_msg (entry->data_buf,entry->data_len,net_info);
  if (retCode != SD_SUCCESS)
    {
    MVL_LOG_ERR1 ("Sending IEC-61850 Buffered Report failed, ret = %x. Will try again later.", retCode);
    /* Put back at head of list, to try again later.	*/
  S_LOCK_COMMON_RESOURCES();
    retCode = list_add_first (&brcb_ctrl->rpts_queued_list, entry);
  S_UNLOCK_COMMON_RESOURCES();
    brcb_ctrl->rpts_queued_count++;
    }
  else
    {
  S_LOCK_COMMON_RESOURCES();
    retCode = list_add_last (&brcb_ctrl->rpts_sent_list, entry);
    brcb_ctrl->lastSentEntryID = entry->EntryID;	/* save last sent EntryID*/
  S_UNLOCK_COMMON_RESOURCES();
    brcb_ctrl->rpts_sent_count++;
    print_queues (brcb_ctrl);			/* just for debug	*/
    }

  /* NOTE: do NOT have to update "cur_bufsize" here, because rpt is still
   *       saved on one of the 2 linked lists.
   */
  return (retCode);
  }

/******
 *			buflist_entry_create
 *
 * Allocates and initializes BUFLIST_ENTRY structure.
 * Allocates (sizeof (BUFLIST_ENTRY) + buf_len) so there is room for the buffer.
 * Then data is copied from "buf_ptr" to "data_buf" in the BUFLIST_ENTRY struct,
 * so "data_buf" effectively extends beyond the end of the structure.
 */
BUFLIST_ENTRY *buflist_entry_create (ST_INT EntryID, ST_UCHAR *buf_ptr,
		ST_INT buf_len)
  {
BUFLIST_ENTRY *entry;

  /* Alloc BUFLIST_ENTRY structure plus space for message.	*/
  entry = (BUFLIST_ENTRY *) M_MALLOC (MSMEM_GEN, sizeof (BUFLIST_ENTRY) + buf_len);

  /* Copy message to BUFLIST_ENTRY structure.	*/
  entry->EntryID = EntryID;
  entry->data_len = buf_len;
  memcpy (entry->data_buf, buf_ptr, buf_len);
  return (entry);
  }


/******
 *			buflist_entry_destroy
 */
ST_VOID buflist_entry_destroy (BUFLIST_ENTRY *entry)
  {
  M_FREE (MSMEM_GEN, entry);
  }


/************************************************************************/
/*			mvlu_gi_scan_va_done				*/
/* This function is called by 'mvlu_rd_prim_done' when all "leaf"	*/
/* functions for a VA have been completed (i.e. data ready for this VA).*/
/* NOTE: Same as "_mvlu_rpt_va_reads_done" except this function ALWAYS	*/
/*       calls mvlu_rpt_va_change and sets reason_for_inclusion=GI.	*/
/************************************************************************/

ST_VOID mvlu_gi_scan_va_done (MVL_IND_PEND *indCtrl, 
					MVL_VAR_ASSOC *va)
  {
  mvlu_rpt_va_change (va, MVLU_TRGOPS_GI, NULL);
  }

/************************************************************************/
/*			mvlu_gi_scan_done				*/
/* Same as "_mvlu_rpt_scan_done" except arg is (MVL_IND_PEND *)		*/
/* instead of (MVLU_RPT_SCAN_CTRL *).					*/
/*									*/
/* This function is called when the gi scan is complete.		*/
/* (i.e. 'mvlu_rd_prim_done' has been called for all "leafs" of all	*/
/* variables in the report). Everything is ready to build a report,	*/
/* so build it now.							*/
/************************************************************************/

ST_RET mvlu_gi_scan_done (MVL_IND_PEND *indCtrl)
  {
ST_RET retCode;
MVLU_RPT_CLIENT *rptClient;

  /* Get "rptClient", saved in "indCtrl" when scan initialized.	*/
  rptClient = (MVLU_RPT_CLIENT *) indCtrl->usr_ind_ctrl;

  /* Assume this is a BRCB or URCB. Should never get here otherwise.	*/

  /* Build the report.	*/
  retCode = mvl61850_rcb_build (rptClient->rpt_ctrl, rptClient,
                                   MVLU_RPT_TYPE_INTEGRITY_OR_GI);

  if (retCode != SD_SUCCESS)
    MVLU_LOG_FLOW1 ("GI report send failed: err=0x%X", retCode);

  mvlu_integrity_scan_destroy (indCtrl);	/* destroy temporary struct*/
  return (retCode);
  }


/******
 *			mvl61850_rcb_build
 *
 * Set up all info needed to build an Information Report
 * for a BRCB or a URCB, then:
 *    For BRCB, call "mvl61850_brcb_rpt_enc" to encode/queue it.
 *    For URCB, call "mvl_info_variables"    to encode/send it.
 */
ST_RET mvl61850_rcb_build (MVLU_RPT_CTRL *rptCtrl,
			MVLU_RPT_CLIENT *rptClient,
			ST_INT rpt_type)
  {
MVL_NVLIST_CTRL *dsNvl;
MVL_NVLIST_CTRL *rptNvl;
MVL_VAR_ASSOC *va;
ST_INT j;		/* loop counter	*/
ST_RET retCode;
ST_INT sendIndex;
ST_INT sendIndexSave;	/* save index before data, compare after data	*/
ST_UINT8 *optFlds;
MVLU_BASRCB *basrcb;
ST_INT incSize;		/* num bytes for inclusion bitstring	*/
MVL_VAR_ASSOC *tmp_va_arr;	/* alloc array of structs	*/
ST_INT tmp_va_arr_size;		/* num of entries in tmp_va_arr	*/
MVL_VAR_ASSOC *tmp_va;		/* current entry in tmp_va_arr	*/
ST_UCHAR tmpEntryID [8];	/* To encode ST_INT in octet string.	*/
/* For Segmented reports, all segments are generated by this function,
 * so these parameters can be local variables.
 */
ST_INT cur_va_index, next_va_index;	/* indices into dsNvl va array	*/
ST_BOOLEAN segNeeded;		/* If TRUE, segmenting needed	*/
ST_UINT16 SubSeqNum = 0;
ST_BOOLEAN MoreSegmentsFollow;
ST_CHAR *tmp_dataref_buf;

  basrcb = &rptClient->basrcb;

  optFlds = basrcb->OptFlds.data_1;
  dsNvl = rptCtrl->dsNvl;
  rptNvl = &rptCtrl->rptNvl;

  incSize = BSTR_NUMBITS_TO_NUMBYTES(dsNvl->num_of_entries);

  if (rptCtrl->rcb_type == RCB_TYPE_IEC_BRCB)
    MVLU_LOG_FLOW1 ("Building IEC-61850 BRCB Report, MVL_NET_INFO %08lx", rptClient->netInfo);
  else
    MVLU_LOG_FLOW1 ("Building IEC-61850 URCB Report, MVL_NET_INFO %08lx", rptClient->netInfo);

  /* Need tmp va's for options, array of data_refs, array of reasons_data.*/
  tmp_va_arr_size = MVLU_MAX_RPT_OPTS + (dsNvl->num_of_entries * 2);
  tmp_va_arr = M_CALLOC (MSMEM_GEN, sizeof (MVL_VAR_ASSOC), tmp_va_arr_size);

  /* Need tmp buffer for datarefs. One buffer for all.		*/
  /* Allow max len plus NULL for each dataref.			*/
  tmp_dataref_buf = M_CALLOC (MSMEM_GEN, (MVL61850_MAX_OBJREF_LEN+1), dsNvl->num_of_entries);

  assert (rptCtrl->dsNvl->num_of_entries);	/* must be >0 entries	*/

  /* Call user function to get report time. Called here before loop	*/
  /* so that all segmented reports get the same time stamp.		*/
  u_mvlu_rpt_time_get (&basrcb->TimeofEntry);

  for (cur_va_index = 0, next_va_index = 0;
       next_va_index < rptCtrl->dsNvl->num_of_entries;
       cur_va_index = next_va_index, SubSeqNum++)
    {	/* BEGIN MAIN LOOP	*/
    tmp_va = tmp_va_arr;	/* start loop pointing to first entry	*/
    sendIndex = 0;		/* start with first rptNvl->entries.	*/

    /* Prepares a UCA Report NVL to be sent, based on the		*/
    /* options, data, and inclusion bitstring in the rptCtrl. After this*/
    /* function completes, the rptCtrl->rptNvl is ready to be sent.	*/

    /* If this is Integrity (or GI) report, just set all inclusion bits.*/
    if (rpt_type == MVLU_RPT_TYPE_INTEGRITY_OR_GI)
      memset (rptClient->changed_flags, 0xff, incSize);

    /* CRITICAL: rptClient->changed_flags must be set before call to chk_seg_needed.*/
    segNeeded = chk_seg_needed (rptClient, cur_va_index, &next_va_index);

    if (next_va_index - cur_va_index == 0)
      {
      MVL_LOG_ERR0 ("MMS PDU size too small to fit ANY variables in IEC-61850 Report. Report not sent.");
      return (SD_FAILURE);
      }

    /* We will create a NVL to send, using the dsNvl as a model ...	*/

    /* RptID and OptFlds are always the first 2 entries in the Rpt NVL.	*/
    tmp_va->type_id = rptCtrl->rpt_typeids.vstring65;
    tmp_va->data = basrcb->RptID;
    rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
    MVLU_LOG_CFLOW1 ("  RptID='%s", basrcb->RptID);

    /* NOTE: For IEC, type of OptFlds in RPT is different from OptFlds in RCB.*/
    tmp_va->type_id = rptCtrl->rpt_typeids.bvstring10;
    tmp_va->data = &basrcb->OptFlds;
    rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
    MVLU_LOG_CFLOW2 ("  OptFld = 0x%02x 0x%02x", basrcb->OptFlds.data_1[0],
                     basrcb->OptFlds.data_1[1]);	/* 10 bit bstr (2 bytes)	*/

    /* Add optional RCB vars to NVL, depending on OptFlds.	*/

    /* The following optional vars are controlled by the same OptFlds bits,
     * are of the same type, and are in the same order as in UCA, so that
     * UCA clients can decode reports if only these options are used.
     */

    if (BSTR_BIT_GET(optFlds, OPTFLD_BITNUM_SQNUM))
      {
      if (rptCtrl->rcb_type == RCB_TYPE_IEC_BRCB)
        {	/* SqNum in BRCB is INT16U	*/
        tmp_va->type_id = rptCtrl->rpt_typeids.int16u;
        tmp_va->data = &basrcb->SqNumInt16u;
        rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
        MVLU_LOG_CFLOW1 ("    SqNum : %u", (unsigned) basrcb->SqNumInt16u);
        }
      else
        {	/* SqNum in URCB is INT8U	*/
        /* NOTE: 61850-7-2 says SqNum in Report is INT16U, but we encode
         *       INT8U from URCB. ASN.1 encodes same either way, so client
         *       may decode as INT16U if needed.
         */
        tmp_va->type_id = rptCtrl->rpt_typeids.int8u;
        tmp_va->data = &basrcb->SqNum;
        rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
        MVLU_LOG_CFLOW1 ("    SqNum : %u", (unsigned) basrcb->SqNum);
        }
      }
    if (BSTR_BIT_GET(optFlds, OPTFLD_BITNUM_TIMESTAMP))
      {
      MVLU_LOG_CFLOW2 ("    RptTim : %lums, %lu days",
              basrcb->TimeofEntry.ms, basrcb->TimeofEntry.day);

      tmp_va->type_id = rptCtrl->rpt_typeids.btime6;
      tmp_va->data = &basrcb->TimeofEntry;
      rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
      }
    if (BSTR_BIT_GET(optFlds, OPTFLD_BITNUM_DATSETNAME))
      {
      /* UCA called it OutDat instead of DataSetName. Value is same.	*/ 
      MVLU_LOG_CFLOW1 ("    DataSetName : %s", basrcb->DatSetNa);
      tmp_va->type_id = rptCtrl->rpt_typeids.vstring65;	/* Obj Ref	*/
      tmp_va->data = basrcb->DatSetNa;
      rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
      }

    /* The following optional vars are NOT supported by UCA. The OptFlds bits
     * must never be set by UCA clients, and the corresponding data
     * must NOT be sent to UCA clients.
     */

    /* For URCB, ignore BUFOVFL bit in OptFlds.	*/
    if (BSTR_BIT_GET(optFlds, OPTFLD_BITNUM_BUFOVFL) && rptCtrl->rcb_type != RCB_TYPE_IEC_URCB)
      {
      tmp_va->type_id = rptCtrl->rpt_typeids.mmsbool;
      tmp_va->data = &rptCtrl->brcbCtrl.BufOvfl;
      rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
      }

    /* For URCB, ignore ENTRYID bit in OptFlds.	*/
    if (BSTR_BIT_GET(optFlds, OPTFLD_BITNUM_ENTRYID) && rptCtrl->rcb_type != RCB_TYPE_IEC_URCB)
      {
      /* Increment EntryID only here, so EntryID encoded		*/
      /* in rpt matches EntryID stored in BUFLIST_ENTRY struct.		*/
      basrcb->EntryID++;

      /* Encode ST_INT in octet string.	*/
      memset (tmpEntryID, 0, sizeof (tmpEntryID));	/* start with all 0	*/
      *(ST_INT *) tmpEntryID = basrcb->EntryID;

      tmp_va->type_id = rptCtrl->rpt_typeids.ostring8;
      tmp_va->data = tmpEntryID;
      rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
      }

    /* Add "ConfRev" if enabled by "OptFlds".	*/
    if (BSTR_BIT_GET(optFlds, OPTFLD_BITNUM_CONFREV))
      {
      tmp_va->type_id = rptCtrl->rpt_typeids.int32u;
      tmp_va->data = &basrcb->ConfRev;
      rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
      }

    if (segNeeded)
      {
      /* Set appropriate bit in OptFlds.			*/
      /* NOTE: this bit only for output. Never used as input.	*/
      BSTR_BIT_SET_ON (optFlds,OPTFLD_BITNUM_SUBSEQNUM);

      tmp_va->type_id = rptCtrl->rpt_typeids.int16u;
      tmp_va->data = &SubSeqNum;
      rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
      
      if (next_va_index < rptCtrl->dsNvl->num_of_entries)
        MoreSegmentsFollow = SD_TRUE;
      else
        MoreSegmentsFollow = SD_FALSE;

      tmp_va->type_id = rptCtrl->rpt_typeids.mmsbool;
      tmp_va->data = &MoreSegmentsFollow;
      rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
      }
    else
      {
      BSTR_BIT_SET_OFF (optFlds,OPTFLD_BITNUM_SUBSEQNUM);
      }

    /* Add inclusion bitstring.	*/
    tmp_va->type_id = rptCtrl->inclusion_typeid;
    if (segNeeded)
      {
      /* just set the bits included in this segment.	*/
      memset (rptClient->segmented_inclusion, 0, incSize);	/* start clean	*/
      for (j = cur_va_index; j < next_va_index; ++j)
        {
        if (BSTR_BIT_GET (rptClient->changed_flags, j))
          BSTR_BIT_SET_ON (rptClient->segmented_inclusion, j);
        }
      tmp_va->data = rptClient->segmented_inclusion;
      }
    else
      tmp_va->data = rptClient->changed_flags;
    rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/

    /* If data-Ref enabled, go through inclusion_data to decide what to send*/
    if (BSTR_BIT_GET(optFlds, OPTFLD_BITNUM_DATAREF))
      {
      for (j = cur_va_index; j < next_va_index; ++j)
        {
        if (BSTR_BIT_GET (rptClient->changed_flags, j))
          {
          ST_UINT maxcatlen;	/* use this to make sure string not too long*/
          tmp_va->type_id = rptCtrl->rpt_typeids.vstring65;	/* Obj Ref*/
          /* point to right part of tmp buffer & construct dataref	*/
          tmp_va->data = &tmp_dataref_buf [j * (MVL61850_MAX_OBJREF_LEN+1)];
          if (dsNvl->va_scope[j].scope == DOM_SPEC)
            {
            strcpy (tmp_va->data, dsNvl->va_scope[j].dom->name);
            strcat (tmp_va->data, "/");
            }
          else if (dsNvl->va_scope[j].scope == VMD_SPEC)
            strcpy (tmp_va->data, "/");
          else			/* must be AA_SPEC	*/
            strcpy (tmp_va->data, "@");
          maxcatlen = MVL61850_MAX_OBJREF_LEN - strlen (tmp_va->data);
          strncat (tmp_va->data, dsNvl->entries[j]->name, maxcatlen);
          rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
          }
        }  
      }

    /* HERE'S DATA: Go through inclusion_data to decide what to send	*/
    sendIndexSave = sendIndex;	/* save index before data included	*/
    for (j = cur_va_index; j < next_va_index; ++j)
      {
      if (BSTR_BIT_GET (rptClient->changed_flags, j))
        {
        va = dsNvl->entries[j];
        MVLU_LOG_CFLOW3 ("  Including variable %d ('%s'), reason=0x%02X",
                        j, va->name, rptClient->reasons_data[j]);
        rptNvl->entries[sendIndex++] = va;
        /* va->data already points to latest data. No need to copy data.*/
        }
      }  
    assert (sendIndex>sendIndexSave);	/* make sure SOME data included	*/
      
    print_msg1 ("Num variables in RPT = %d\n", sendIndex-sendIndexSave);

    /* If "reason" enabled, go through inclusion_data to decide what to send*/
    if (BSTR_BIT_GET(optFlds, OPTFLD_BITNUM_REASON))
      {
      for (j = cur_va_index; j < next_va_index; ++j)
        {
        if (BSTR_BIT_GET (rptClient->changed_flags, j))
          {
          /* Don't need BVSTR here, because size is fixed.	*/
          tmp_va->type_id = rptCtrl->rpt_typeids.bstr6;
          tmp_va->data = &rptClient->reasons_data[j];
          rptNvl->entries[sendIndex++] = tmp_va++;	/* set entry & point to next*/
          }
        }  
      }
    rptNvl->num_of_entries = sendIndex;
    assert (rptNvl->num_of_entries <= rptCtrl->maxNumRptVars);	/* past end of array?*/
    assert ((tmp_va-tmp_va_arr) <= tmp_va_arr_size);	/* past end of array?*/

    /* Encode the InformationReport in ASN.1.	*/
    if (rptClient->rpt_ctrl->rcb_type == RCB_TYPE_IEC_BRCB)
      retCode = mvl61850_brcb_rpt_enc (rptClient);	/* BRCB: encode & queue*/
    else 
      retCode = mvl_info_variables (rptClient->netInfo,	/* URCB: encode & send*/
                        &rptClient->rpt_ctrl->rptNvl,
                        SD_FALSE);	/* FALSE means "send as NVL"	*/
    }	/* END MAIN LOOP	*/

  /* Increment seq number for next rpt.	*/
  basrcb->SqNum++;		/* used only for URCB	*/
  basrcb->SqNumInt16u++;	/* used only for BRCB	*/

  /* Reset reasons, etc. to prepare for new report triggers.	*/
  memset (rptClient->reasons_data, 0, dsNvl->num_of_entries);
  memset (rptClient->changed_flags, 0, incSize);
  rptClient->numTrgs = 0;
  if (retCode != SD_SUCCESS)
    MVLU_LOG_FLOW1 ("Report Build failed: err=0x%X", retCode);
  M_FREE (MSMEM_GEN, tmp_va_arr);
  M_FREE (MSMEM_GEN, tmp_dataref_buf);
  return (retCode);
  }

/******
 *			mvl61850_brcb_rpt_lists_clean
 *
 * Delete and destroy all entries on the "rpts_queued_list" & "rpts_sent_list"
 * for this BRCB.
 */
ST_VOID mvl61850_brcb_rpt_lists_clean (MVL61850_BRCB_CTRL *brcbCtrl)
  {
BUFLIST_ENTRY *entry;
  while ((entry = (BUFLIST_ENTRY *) list_get_first (&brcbCtrl->rpts_queued_list)))
    buflist_entry_destroy (entry);

  brcbCtrl->rpts_queued_count = 0;	/* clear count	*/
        
  while ((entry = (BUFLIST_ENTRY *) list_get_first (&brcbCtrl->rpts_sent_list)))
    buflist_entry_destroy (entry);

  brcbCtrl->rpts_sent_count = 0;	/* clear count	*/

  brcbCtrl->cur_bufsize = 0;		/* reset buffer size	*/
  brcbCtrl->BufOvfl = SD_FALSE;		/* Clear BufOvfl flag	*/
  }

/******
 *			chk_seg_needed
 * Check if segmenting is needed.
 * Set (*next_va_index) = first va to send in "next" report.
 * CRITICAL: rptClient->changed_flags must be set BEFORE calling this funct.
 * RETURN: SD_FALSE if segmenting NOT needed.
 *         SD_TRUE if segmenting IS needed.
 */
static ST_BOOLEAN chk_seg_needed (MVLU_RPT_CLIENT *rptClient,
			ST_INT cur_va_index,	/* input arg	*/
			ST_INT *next_va_index)	/* output arg	*/
  {
ST_INT negotiatedPduSize;
ST_INT unusedSize;
ST_INT num_entries;
ST_INT loopIndex;
ST_UCHAR *tmp_asn1_buf;
ST_UCHAR *asn1_ptr;	/* Only needed to pass to mvl_enc_va_data	*/
ST_BOOLEAN segNeeded;

  /* For BRCB, use "saved" PDU size (may not be connected).
   * For URCB, use "current" PDU size (must be connected).
   */
  if (rptClient->rpt_ctrl->rcb_type == RCB_TYPE_IEC_BRCB)
    negotiatedPduSize = rptClient->rpt_ctrl->brcbCtrl.max_pdu_size;
  else
    negotiatedPduSize = rptClient->netInfo->max_pdu_size;

  num_entries = rptClient->rpt_ctrl->dsNvl->num_of_entries;
  tmp_asn1_buf = M_MALLOC (MSMEM_ASN1_DATA_ENC, mvl_cfg_info->max_msg_size);

  /* Subtract overhead from max "negotiated" PDU size.	*/
  /* Very verbose, but most data are constants so compiler should simplify.*/
  unusedSize = negotiatedPduSize
		- 32	/* InfoRpt overhead (ROUGH estimate)	*/
		- 67	/* RptID	(Vstring65)	*/
		- 5	/* OptFlds	(Bstring10)	*/
		- 4	/* SqNum	(Int16)		*/
		- 67	/* DataSetNam	(Vstring65)	*/
		- 3	/* BufOvfl	(Boolean)	*/
		- 8	/* TimeOfEntry	(Btime6)	*/
		- 4	/* SubSeqNum	(Int16)		*/
		- 3	/* MoreSegFoll	(Boolean)	*/
		-10	/* EntryID	(Ostring8)	*/
		-(3+num_entries/8)	/* Inclusion Bitstring	*/
		;

  /* In a loop, encode each va's data. Re-use encode buffer.	*/
  for (loopIndex = cur_va_index; loopIndex < num_entries; ++loopIndex)
    {
    if (BSTR_BIT_GET (rptClient->changed_flags, loopIndex))
      {
      unusedSize -= 67;		/* DataRef	(Vstring65)	*/
      unusedSize -= 4;		/* ReasonForInclusion	(Bstring4?)	*/
      /* Don't waste time on data if already too small. Need at least	*/
      /* 3 bytes to encode ANY data.					*/
      if (unusedSize < 3)
        break;
      unusedSize -= mvl_enc_va_data (rptClient->rpt_ctrl->dsNvl->entries[loopIndex],
                           tmp_asn1_buf, mvl_cfg_info->max_msg_size,&asn1_ptr);
      }
    if (unusedSize < 0)
      break;	/* cannot fit this va. Break out of loop.	*/
    }  
  /* When loop ends, "loopIndex" is index to first variable of "next" report.*/
  M_FREE (MSMEM_ASN1_DATA_ENC, tmp_asn1_buf);

  *next_va_index = loopIndex;
  if (cur_va_index == 0 && (*next_va_index) == num_entries)
    segNeeded = SD_FALSE;	/* All fit in one PDU (no segmenting)	*/
  else
    segNeeded = SD_TRUE;
  return (segNeeded);
  }

/************************************************************************/
/*			mvl_enc_va_data					*/
/* Encodes variable data in ASN.1.					*/
/* RETURN: length of ASN.1 encoded data (in bytes).			*/
/************************************************************************/

ST_INT mvl_enc_va_data (MVL_VAR_ASSOC *va,	/* IN: variable to encode*/
			ST_UCHAR *enc_buf,	/* IN: encode buffer	*/
			ST_INT enc_buf_len,	/* IN: enc buffer len	*/
			ST_UCHAR **enc_ptr)	/* OUT: encoded data ptr*/
  {
RUNTIME_TYPE *rt_first;
ST_INT rt_num;
ST_RET retCode;
ST_INT enc_len;
ASN1_ENC_CTXT aCtx;	/* tmp ASN.1 context for this encode	*/

  retCode = mvl_get_runtime (va->type_id, &rt_first, &rt_num);
  if (retCode != SD_SUCCESS)
    {
    MVL_LOG_ERR1 ("Read: mvl_get_runtime failed, retCode = %x", retCode);
    return (retCode);			/* bad type id		*/
    }

/* If we got here, we have a valid runtime and have resolved local	*/
/* data pointer and size. Go ahead and build the ASN.1 data element.	*/

/* Initialize the ASN.1 encode tools.	*/
  asn1r_strt_asn1_bld (&aCtx, enc_buf, enc_buf_len);

/* Do the encode	*/
  retCode = ms_local_to_asn1 (&aCtx, rt_first, rt_num, (ST_CHAR *) va->data);

  if (retCode == SD_SUCCESS)
    {
    /* Set output parameters (len & ptr).	*/
    enc_len = ASN1_ENC_LEN(&aCtx);
    *enc_ptr = ASN1_ENC_PTR(&aCtx);
    }
  else
    {
    enc_len = 0;	/* Assume 0 len indicates error	*/
    MVL_LOG_ERR1 ("ms_local_to_asn1 error: 0x%04x", retCode);
    }
  return (enc_len);
  }

/************************************************************************/
/*			mvlu_confrev_rd_ind				*/
/* NOTE: confrev write funct should be something like u_no_write_allowed*/
/************************************************************************/
ST_VOID mvlu_confrev_rd_ind (MVLU_RD_VA_CTRL *mvluRdVaCtrl)
  {
ST_UINT32 *dest;
MVLU_BASRCB *rcb;
ST_RET rc;

  rc = SD_FAILURE;
  rcb = _mvlu_get_rd_rcb (mvluRdVaCtrl, NULL);
  if (rcb != NULL)
    {
    dest = (ST_UINT32 *) mvluRdVaCtrl->primData;
    *dest = rcb->ConfRev;
    rc = SD_SUCCESS;
    }
  mvlu_rd_prim_done (mvluRdVaCtrl, rc);
  }

/************************************************************************/
/*			mvlu_purgebuf_rd_ind				*/
/************************************************************************/
ST_VOID mvlu_purgebuf_rd_ind (MVLU_RD_VA_CTRL *mvluRdVaCtrl)
  {
ST_BOOLEAN *dest;
MVLU_BASRCB *rcb;
ST_RET rc;

  rc = SD_FAILURE;
  rcb = _mvlu_get_rd_rcb (mvluRdVaCtrl, NULL);
  if (rcb != NULL)
    {
    dest = (ST_BOOLEAN *) mvluRdVaCtrl->primData;
    *dest = 0;		/* no data stored. ALWAYS return 0	*/
    rc = SD_SUCCESS;
    }
  mvlu_rd_prim_done (mvluRdVaCtrl, rc);
  }

/************************************************************************/
/*			mvlu_gi_rd_ind					*/
/************************************************************************/
ST_VOID mvlu_gi_rd_ind (MVLU_RD_VA_CTRL *mvluRdVaCtrl)
  {
ST_BOOLEAN *dest;
MVLU_BASRCB *rcb;
ST_RET rc;

  rc = SD_FAILURE;
  rcb = _mvlu_get_rd_rcb (mvluRdVaCtrl, NULL);
  if (rcb != NULL)
    {
    dest = (ST_BOOLEAN *) mvluRdVaCtrl->primData;
    *dest = 0;		/* no data stored. ALWAYS return 0	*/
    rc = SD_SUCCESS;
    }
  mvlu_rd_prim_done (mvluRdVaCtrl, rc);
  }


/************************************************************************/
/*			mvlu_entryid_rd_ind				*/
/************************************************************************/
ST_VOID mvlu_entryid_rd_ind (MVLU_RD_VA_CTRL *mvluRdVaCtrl)
  {
MVLU_BASRCB *rcb;
ST_RET rc;
ST_CHAR *tmpEntryID;	/* To encode ST_INT in octet string.	*/
MVLU_RPT_CLIENT *rptClient;	/* can access all rpt info from this struct.*/

  rc = SD_FAILURE;

  rcb = _mvlu_get_rd_rcb (mvluRdVaCtrl, &rptClient);
  if (rcb != NULL)
    {
    tmpEntryID = (ST_CHAR *) mvluRdVaCtrl->primData;
    /* Encode ST_INT in octet string (unused bytes = 0).	*/
    memset (tmpEntryID, 0, 8);	/* start with all 0	*/
    /* NOTE: Normally this is same as EntryID in the last entry of	*/
    /*   "rpts_sent_list" but list may be empty if buffer overflow occurred.*/
    *(ST_INT *) tmpEntryID = rptClient->rpt_ctrl->brcbCtrl.lastSentEntryID;
#if 0	/* NOTE: old code returned "last queued" EntryID, as follows:	*/
    *(ST_INT *) tmpEntryID = rcb->EntryID;
#endif
    rc = SD_SUCCESS;
    }
  mvlu_rd_prim_done (mvluRdVaCtrl, rc);
  }

/************************************************************************/
/*			mvlu_timeofentry_rd_ind				*/
/************************************************************************/

ST_VOID mvlu_timeofentry_rd_ind (MVLU_RD_VA_CTRL *mvluRdVaCtrl)
  {
MVLU_BASRCB *rcb;
ST_RET rc;

  rc = SD_FAILURE;
  rcb = _mvlu_get_rd_rcb (mvluRdVaCtrl, NULL);
  if (rcb != NULL)
    {
    memcpy (mvluRdVaCtrl->primData, &rcb->TimeofEntry, sizeof (MMS_BTIME6));
    rc = SD_SUCCESS;
    }
  mvlu_rd_prim_done (mvluRdVaCtrl, rc);
  }

/************************************************************************/
/*                       mvlu_purgebuf_wr_ind				*/
/************************************************************************/
ST_VOID mvlu_purgebuf_wr_ind (MVLU_WR_VA_CTRL *mvluWrVaCtrl)
  {
ST_BOOLEAN newval;	/* val to write to RptEna	*/
MVLU_BASRCB *rcb;
MVLU_RPT_CLIENT *rptClient;
ST_RET rc;

  rc = SD_FAILURE;
  rcb = _mvlu_get_wr_rcb (mvluWrVaCtrl, &rptClient);
  if (rcb != NULL && rcb->RptEna == SD_FALSE)
    {					/* rcb found and NOT enabled	*/
    rc = SD_SUCCESS;			/* allow write		*/
    newval = *(ST_BOOLEAN *) mvluWrVaCtrl->primData;

    /* If the client is enabling the Purge, dump rpts_sent & rpts_queued */
    if (newval != 0)	/* any non-zero val means "enable"	*/ 
      {
      /* this function does just what we want.		*/
      mvl61850_brcb_rpt_lists_clean (&rptClient->rpt_ctrl->brcbCtrl);
      }

    /* NOTE: don't actually change any value because PurgeBuf is	*/
    /* automatically set back to 0 when Purge is complete.		*/
    }
  else
    mvluWrVaCtrl->wrVaCtrl->failure = ARE_TEMP_UNAVAIL;
  mvlu_wr_prim_done (mvluWrVaCtrl, rc);
  }

/************************************************************************/
/*                       mvlu_gi_wr_ind					*/
/************************************************************************/
ST_VOID mvlu_gi_wr_ind (MVLU_WR_VA_CTRL *mvluWrVaCtrl)
  {
ST_BOOLEAN newval;	/* val to write to RptEna	*/
MVLU_BASRCB *rcb;
MVLU_RPT_CLIENT *rptClient;
ST_RET rc;

  rc = SD_FAILURE;
  rcb = _mvlu_get_wr_rcb (mvluWrVaCtrl, &rptClient);

  /* If rcb found, allow write & start GI scan.	*/
  /* NOTE: this is only rcb attribute that's writable when rpt enabled.	*/
  if (rcb != NULL)
    {
    /* If URCB enabled or BRCB enabled ONCE, allow write.	*/
    if (rptClient->basrcb.RptEna
        || (rptClient->rpt_ctrl->rcb_type == RCB_TYPE_IEC_BRCB
            && rptClient->rpt_ctrl->brcbCtrl.max_pdu_size))	
      {
      rc = SD_SUCCESS;			/* allow write		*/
      newval = *(ST_BOOLEAN *) mvluWrVaCtrl->primData;

      /* If the client is enabling the GI, start integrity scan. */
      if (newval != 0)	/* any non-zero val means "enable"	*/ 
        mvlu_integrity_scan_read (rptClient,
                mvlu_gi_scan_va_done,
                mvlu_gi_scan_done); /* begin GI scan*/

      /* NOTE: don't actually change any value because GI is automatically*/
      /* set back to 0 when GI is complete.				*/
      }
    else
      MVL_LOG_NERR1 ("Write of GI for RptID='%s' FAILED because Rpt never enabled",
           rcb->RptID);
    } 
  if (rc)	/* for any error, return TEMP_UNAVAIL	*/
    mvluWrVaCtrl->wrVaCtrl->failure = ARE_TEMP_UNAVAIL;
  mvlu_wr_prim_done (mvluWrVaCtrl, rc);
  }

/************************************************************************/
/*                      mvlu_entryid_wr_ind				*/
/************************************************************************/
ST_VOID mvlu_entryid_wr_ind (MVLU_WR_VA_CTRL *mvluWrVaCtrl)
  {
MVLU_BASRCB *rcb;
MVLU_RPT_CLIENT *rptClient;
ST_RET rc;

  rc = SD_FAILURE;
  rcb = _mvlu_get_wr_rcb (mvluWrVaCtrl, &rptClient);
  if (rcb != NULL && rcb->RptEna == SD_FALSE)	/* if enabled, can't write*/
    {
    /* NOTE: primData points to EntryID as Ostring8.	*/
    rc = mvl61850_brcb_rpt_set_entryid (rptClient, (ST_UCHAR *) mvluWrVaCtrl->primData);
    }
  else
    mvluWrVaCtrl->wrVaCtrl->failure = ARE_TEMP_UNAVAIL;
  mvlu_wr_prim_done (mvluWrVaCtrl, rc);
  }

/******
 *			mvl61850_brcb_rpt_set_entryid
 */
static ST_RET mvl61850_brcb_rpt_set_entryid (MVLU_RPT_CLIENT *rptClient, ST_UCHAR *EntryID)
  {
ST_INT j;
ST_INT EntryIDInt;	/* EntryID as Ostring converted to ST_INT	*/
BUFLIST_ENTRY *entry;
BUFLIST_ENTRY *foundEntry = NULL;	/* matching entry, assume NULL (not found)*/
MVL61850_BRCB_CTRL *brcb_ctrl;
ST_RET rc;

  /* Assume this is a BRCB. Should never get here otherwise.	*/
  assert (rptClient->rpt_ctrl->rcb_type == RCB_TYPE_IEC_BRCB);
  brcb_ctrl = &rptClient->rpt_ctrl->brcbCtrl;

  /* If any bytes after the number required for an INT are not 0, then	*/
  /* this cannot possibly be a good EntryID, because we generate all	*/
  /* EntryIDs from integers.						*/
  for (j = sizeof(ST_INT); j<8; j++)
    {
    if (EntryID[j] != 0)
      return (SD_FAILURE);
    }
  EntryIDInt = *(ST_INT *) EntryID;
  /* Search "sent" list for this ID.	*/
  S_LOCK_COMMON_RESOURCES();	/* LOCK once for all list manipulations	*/
  for (entry = brcb_ctrl->rpts_sent_list;
       entry != NULL;
       entry = (BUFLIST_ENTRY *) list_get_next (brcb_ctrl->rpts_sent_list, entry))
    {
    if (entry->EntryID == EntryIDInt)
      {
      foundEntry = entry;
      break;
      }
    }
  if (foundEntry)
    {	/* Entry FOUND, move NEWER entries back to HEAD of "queued" list.*/
    /* In a loop, check the last (i.e. NEWEST) entry on "sent" list.
     * If EntryID DOESN'T match, move entry to first (i.e. OLDEST) position
     * on "queued" list.
     */
    while ((entry = (BUFLIST_ENTRY *) list_find_last ((DBL_LNK *)brcb_ctrl->rpts_sent_list))
           != foundEntry)
      {
      assert (entry != NULL);	/* List CANNOT be empty.	*/
      list_unlink (&brcb_ctrl->rpts_sent_list, entry);		
      brcb_ctrl->rpts_sent_count--;	/* decrement "sent" count	*/
      list_add_first (&brcb_ctrl->rpts_queued_list, entry);
      brcb_ctrl->rpts_queued_count++;	/* increment "queued" count	*/
      }
    rc = SD_SUCCESS;
    }
  else
    rc = SD_FAILURE;	/* Entry NOT found, send error response.	*/

  S_UNLOCK_COMMON_RESOURCES();	/* End LOCK for all list manipulations	*/

  /* NOTE: don't bother searching "queued" list. Client should never	*/
  /* choose EntryID that they have never seen. 				*/
  return (rc);
  }

/************************************************************************/
/*			mvlu_sqnum_int16u_rd_ind_fun			*/
/* Same as mvlu_sqnum_rd_ind_fun except uses SqNumInt16u		*/
/* (UINT16 instead of UINT8).						*/
/************************************************************************/

ST_VOID mvlu_sqnum_int16u_rd_ind_fun (MVLU_RD_VA_CTRL *mvluRdVaCtrl)
  {
ST_UINT16 *dest;
MVLU_BASRCB *rcb;
ST_RET rc;

  rc = SD_FAILURE;
  rcb = _mvlu_get_rd_rcb (mvluRdVaCtrl, NULL);
  if (rcb != NULL)
    {
    dest = (ST_UINT16 *) mvluRdVaCtrl->primData;
    *dest = rcb->SqNumInt16u;
    rc = SD_SUCCESS;
    }
  mvlu_rd_prim_done (mvluRdVaCtrl, rc);
  }

/************************************************************************/
/*			mvl61850_beh_stval_rd_ind			*/
/************************************************************************/
ST_VOID mvl61850_beh_stval_rd_ind (MVLU_RD_VA_CTRL *mvluRdVaCtrl)
  {
MVL_VAR_ASSOC *base_var;
MVL_VAR_ASSOC *lln0_var;
ST_RET retcode = SD_SUCCESS;
ST_INT32 mod_stval;	/* ST$Mod$stVal from this LN	*/
ST_INT32 lln0mod_stval;	/* ST$Mod$stVal from LLN0	*/
ST_INT32 beh_stval;	/* ST$Beh$stVal from this LN (computed)	*/
MVL_DOM_CTRL *dom;
ST_INT j;

  base_var = mvluRdVaCtrl->rdVaCtrl->va->base_va;

  /* Get value of "ST$Mod$stVal" in this LN.	*/
  retcode = mvlu_get_leaf_val_int32 (base_var, "ST$Mod$stVal", &mod_stval);

  if (retcode == SD_SUCCESS)
    {
    /* Get value of "ST$Mod$stVal" in LLN0 of the same domain.	*/
    lln0_var = NULL;	/* assume it's not found	*/
    assert (mvluRdVaCtrl->rdVaCtrl->va_scope.scope == DOM_SPEC);	
    dom = mvluRdVaCtrl->rdVaCtrl->va_scope.dom;
    for (j = 0; j < dom->num_var_assoc; j++)
      {
      /* Use "strstr" because name may have prefix and suffix*/
      if (strstr (dom->var_assoc_tbl[j]->name, "LLN0") != NULL)
        {
        lln0_var = dom->var_assoc_tbl[j];
        break;	/* found it. stop looping	*/
        }
      }
    if (lln0_var)
      retcode = mvlu_get_leaf_val_int32 (lln0_var, "ST$Mod$stVal", &lln0mod_stval);
    else
      retcode = SD_FAILURE;
    }

  if (retcode == SD_SUCCESS)
    {	/* both successful. combine results.	*/
    switch (lln0mod_stval)
      {
      case 1:
        if (mod_stval > 0 && mod_stval <= 5)
          beh_stval = mod_stval;
        else
          beh_stval = 0;	/* Mod is illegal, so set Beh to illegal value too*/
        break;

      case 2:
        switch (mod_stval)
          {
          case 1:
          case 2:
            beh_stval = 2; break;
          case 3:
          case 4:
            beh_stval = 4; break;
          case 5:
            beh_stval = 5; break;
          default:
            beh_stval = 0; break;	/* Mod is illegal, so set Beh to illegal value too*/
          }
        break;

      case 3:
        switch (mod_stval)
          {
          case 1:
            beh_stval = 3; break;
          case 2:
            beh_stval = 4; break;
          case 3:
            beh_stval = 3; break;
          case 4:
            beh_stval = 4; break;
          case 5:
            beh_stval = 5; break;
          default:
            beh_stval = 0; break;	/* Mod is illegal, so set Beh to illegal value too*/
          }
        break;

      case 4:
        switch (mod_stval)
          {
          case 1:
          case 2:
          case 3:
          case 4:
            beh_stval = 4; break;
          case 5:
            beh_stval = 5; break;
          default:
            beh_stval = 0; break;	/* Mod is illegal, so set Beh to illegal value too*/
          }
        break;

      case 5:
        if (mod_stval > 0 && mod_stval <= 5)
          beh_stval = 5;
        else
          beh_stval = 0;	/* Mod is illegal, so set Beh to illegal value too*/
        break;

      default:
        beh_stval = 0;	/* LLNO Mod is illegal, so set Beh to illegal value too*/
        break;
      }	/* end outer switch	*/
    }

  if (retcode == SD_SUCCESS)
    *(ST_INT32 *) mvluRdVaCtrl->primData = beh_stval;	/* copy data	*/
  mvlu_rd_prim_done (mvluRdVaCtrl, retcode);
  }

