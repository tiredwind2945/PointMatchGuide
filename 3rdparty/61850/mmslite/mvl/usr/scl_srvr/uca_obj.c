
/************************************************************************/
/*  This file created from input file '..\..\mvl\usr\scl_srvr\uca_obj.odf'
    Leaf Access Parameter (LAP) File: '..\..\mvl\usr\scl_srvr\leafmap.xml'
	Created Wed Sep 26 14:03:20 2007
*/

#include "glbtypes.h"
#include "sysincs.h"
#include "mmsdefs.h"
#include "mms_pvar.h"
#include "mms_vvar.h"
#include "mvl_acse.h"
#include "uca_obj.h"

#include "uca_srvr.h"	/* User Specified */

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = __FILE__; 
#endif


/************************************************************************/
MVL_TYPE_CTRL *mvl_type_ctrl;
ST_INT mvl_num_types;
MVL_VMD_CTRL mvl_vmd;

/************************************************************************/

/* Init alignment table according to 'align.cfg'	*/
ST_INT m_lite_data_algn_tbl [NUM_ALGN_TYPES] = /* Data Alignment Table*/
  {
  0x0000,  /* ARRSTRT_ALGN   00  */
  0x0000,  /* ARREND_ALGN    01  */
  0x0000,  /* STRSTRT_ALGN   02  */
  0x0000,  /* STREND_ALGN    03  */
  0x0000,  /* INT8_ALGN      04  */
  0x0001,  /* INT16_ALGN     05  */
  0x0003,  /* INT32_ALGN     06  */
  0x0007,  /* INT64_ALGN     07  */
  0x0003,  /* FLOAT_ALGN     08  */
  0x0007,  /* DOUBLE_ALGN    09  */
  0x0000,  /* OCT_ALGN       10  */
  0x0000,  /* BOOL_ALGN      11  */
  0x0000,  /* BCD1_ALGN      12  */
  0x0001,  /* BCD2_ALGN      13  */
  0x0003,  /* BCD4_ALGN      14  */
  0x0000,  /* BIT_ALGN       15  */
  0x0000   /* VIS_ALGN       16  */
  };

/* Init structure alignment mode variables according to 'align.cfg'	*/
ST_INT m_struct_start_algn_mode = M_STRSTART_MODE_LARGEST;	/* value of M_STRSTART_MODE from align.cfg*/
ST_INT m_struct_end_algn_mode = M_STREND_MODE_LARGEST;	/* value of M_STREND_MODE from align.cfg*/
/************************************************************************/


/*	Common Strings Table	*/
ST_INT numMvlRtNames;
#ifdef USE_RT_TYPE_2
#else	/* !USE_RT_TYPE_2	*/
SD_CONST ST_CHAR *SD_CONST foMvlRtNames[] =
  {
  NULL
  };

ST_CHAR **mvlRtNames;
ST_INT maxMvlRtNames;
#endif	/* !USE_RT_TYPE_2	*/

/************************************************************************/

/* MMS OBJECT INITIALIZATION */

ST_VOID mvl_init_type_ctrl (ST_VOID);
static ST_VOID mvl_init_vmd_vars (ST_VOID);
static ST_VOID mvl_init_dom_vars (ST_VOID);
static ST_VOID mvl_init_aa_vars (ST_VOID);
static ST_VOID mvl_init_vmd_varLists (ST_VOID);
static ST_VOID mvl_init_dom_varLists (ST_VOID);
static ST_VOID mvl_init_aa_varLists (ST_VOID);
static ST_VOID mvl_init_journals (ST_VOID);

/* mvl_init_mms_objs may be called more than once, but only first call	*/
/* has any effect.							*/
ST_VOID mvl_init_mms_objs ()
  {
#if defined(OBSOLETE_AA_OBJ_INIT)
ST_INT i;
#endif	/*#if defined(OBSOLETE_AA_OBJ_INIT)*/
static ST_BOOLEAN _mvlInitMmsObjsCalled = SD_FALSE;

/* If already called once, do NOTHING.	*/
  if (_mvlInitMmsObjsCalled)
    return;
  _mvlInitMmsObjsCalled = SD_TRUE;

  if (mvl_max_dyn.aa_nvls == 0)
    mvl_max_dyn.aa_nvls = MVL_NUM_DYN_AA_NVLS;

  if (mvl_max_dyn.aa_vars == 0)
    mvl_max_dyn.aa_vars = MVL_NUM_DYN_AA_VARS;

  if (mvl_max_dyn.doms == 0)
    mvl_max_dyn.doms = MVL_NUM_DYN_DOMS;

  if (mvl_max_dyn.dom_nvls == 0)
    mvl_max_dyn.dom_nvls = MVL_NUM_DYN_DOM_NVLS;

  if (mvl_max_dyn.dom_vars == 0)
    mvl_max_dyn.dom_vars = MVL_NUM_DYN_DOM_VARS;

  if (mvl_max_dyn.journals == 0)
    mvl_max_dyn.journals = MVL_NUM_DYN_JOUS;

  if (mvl_max_dyn.types == 0)
    mvl_max_dyn.types = MVLU_NUM_DYN_TYPES;

  if (mvl_max_dyn.vmd_nvls == 0)
    mvl_max_dyn.vmd_nvls = MVL_NUM_DYN_VMD_NVLS;

  if (mvl_max_dyn.vmd_vars == 0)
    mvl_max_dyn.vmd_vars = MVL_NUM_DYN_VMD_VARS;


#if defined(OBSOLETE_AA_OBJ_INIT)
/* Make sure conn_ctrl allocated (by mvl_start_acse)	*/
  assert (mvl_calling_conn_ctrl || mvl_called_conn_ctrl);

/* Set up the AA Control structures */
  for (i = 0; i < mvl_cfg_info->num_called; ++i)
    mvl_called_conn_ctrl[i].aa_objs = (MVL_AA_OBJ_CTRL *) M_CALLOC (MSMEM_STARTUP, 1, sizeof(MVL_AA_OBJ_CTRL));
  for (i = 0; i < mvl_cfg_info->num_calling; ++i)
    mvl_calling_conn_ctrl[i].aa_objs = (MVL_AA_OBJ_CTRL *) M_CALLOC (MSMEM_STARTUP, 1, sizeof(MVL_AA_OBJ_CTRL));
#endif	/*#if defined(OBSOLETE_AA_OBJ_INIT)*/

  mvl_init_type_ctrl ();
  mvl_init_vmd_vars ();
  mvl_init_dom_vars ();
  mvl_init_aa_vars ();
  mvl_init_vmd_varLists ();
  mvl_init_dom_varLists ();
  mvl_init_aa_varLists ();
  mvl_init_journals ();
  }
/************************************************************************/

/* VMD WIDE NAMED VARIABLE ASSOCIATION INITIALIZATION */

static ST_VOID mvl_init_vmd_vars ()
  {
MVL_VAR_ASSOC **ppva;

  mvl_vmd.max_num_var_assoc = 0 + mvl_max_dyn.vmd_vars;
  mvl_vmd.num_var_assoc = 0;
  if (mvl_vmd.max_num_var_assoc)
    mvl_vmd.var_assoc_tbl = ppva = (MVL_VAR_ASSOC **) M_CALLOC (MSMEM_STARTUP, mvl_vmd.max_num_var_assoc, sizeof (MVL_VAR_ASSOC *));
  }
/************************************************************************/

/* DOMAIN VARIABLE INITIALIZATION */
static ST_VOID mvl_init_dom_vars ()
  {
MVL_DOM_CTRL **ppdom;

  mvl_vmd.num_dom = 0;
  mvl_vmd.max_num_dom = 0 + mvl_max_dyn.doms;
  if (mvl_vmd.max_num_dom)
    mvl_vmd.dom_tbl = ppdom = (MVL_DOM_CTRL **) M_CALLOC (MSMEM_STARTUP, mvl_vmd.max_num_dom, sizeof (MVL_DOM_CTRL *));
  }

/************************************************************************/

/* AA VARIABLE INITIALIZATION */
static ST_VOID mvl_init_aa_vars ()
  {
#if defined(OBSOLETE_AA_OBJ_INIT)
MVL_AA_OBJ_CTRL *aa;
MVL_VAR_ASSOC **ppva;
ST_INT i;
ST_INT j;

/* Do AA specific variables */
  i = 0;
  for (j = 0; j < mvl_cfg_info->num_called; ++j, ++i)
    {
    aa = (MVL_AA_OBJ_CTRL *) mvl_called_conn_ctrl[j].aa_objs;
    aa->foundry_objects = SD_TRUE;
    aa->max_num_var_assoc = 0 + mvl_max_dyn.aa_vars;
    aa->num_var_assoc = 0;
    if (aa->max_num_var_assoc)
      aa->var_assoc_tbl = ppva = (MVL_VAR_ASSOC **) M_CALLOC (MSMEM_STARTUP, aa->max_num_var_assoc, sizeof (MVL_VAR_ASSOC *));
    }
  for (j = 0; j < mvl_cfg_info->num_calling; ++j, ++i)
    {
    aa = (MVL_AA_OBJ_CTRL *) mvl_calling_conn_ctrl[j].aa_objs;
    aa->foundry_objects = SD_TRUE;
    aa->max_num_var_assoc = 0 + mvl_max_dyn.aa_vars;
    aa->num_var_assoc = 0;
    if (aa->max_num_var_assoc)
      aa->var_assoc_tbl = ppva = (MVL_VAR_ASSOC **) M_CALLOC (MSMEM_STARTUP, aa->max_num_var_assoc, sizeof (MVL_VAR_ASSOC *));
    }
#endif	/*#if defined(OBSOLETE_AA_OBJ_INIT)*/
  }

/************************************************************************/

/* NAMED VARIABLE LIST INITIALIZATION */

static ST_VOID mvl_init_vmd_varLists ()
  {
MVL_NVLIST_CTRL **ppvl;

/* Do VMD wide variable lists */
  mvl_vmd.max_num_nvlist = 0 + mvl_max_dyn.vmd_nvls;
  mvl_vmd.num_nvlist = 0;
  if (mvl_vmd.max_num_nvlist)
    mvl_vmd.nvlist_tbl = ppvl = (MVL_NVLIST_CTRL **) M_CALLOC (MSMEM_STARTUP, mvl_vmd.max_num_nvlist, sizeof (MVL_NVLIST_CTRL *));
  }
/************************************************************************/

/* DOMAIN VARIABLE LIST INITIALIZATION */
static ST_VOID mvl_init_dom_varLists ()
  {
  }

/************************************************************************/

/* AA VARIABLE LIST INITIALIZATION */
static ST_VOID mvl_init_aa_varLists ()
  {
#if defined(OBSOLETE_AA_OBJ_INIT)
MVL_AA_OBJ_CTRL *aa;
MVL_NVLIST_CTRL **ppvl;
ST_INT i;


/* Now do AA specific Variable Lists */
  for (i = 0; i < mvl_cfg_info->num_called; ++i)
    {
    aa = (MVL_AA_OBJ_CTRL *) mvl_called_conn_ctrl[i].aa_objs;
    aa->foundry_objects = SD_TRUE;
    aa->max_num_nvlist = 0 + mvl_max_dyn.aa_nvls;
    aa->num_nvlist = 0;
    if (aa->max_num_nvlist)
      aa->nvlist_tbl = ppvl = (MVL_NVLIST_CTRL **) M_CALLOC (MSMEM_STARTUP, aa->max_num_nvlist, sizeof (MVL_NVLIST_CTRL *));
    }
  for (i = 0; i < mvl_cfg_info->num_calling; ++i)
    {
    aa = (MVL_AA_OBJ_CTRL *) mvl_calling_conn_ctrl[i].aa_objs;
    aa->foundry_objects = SD_TRUE;
    aa->max_num_nvlist = 0 + mvl_max_dyn.aa_nvls;
    aa->num_nvlist = 0;
    if (aa->max_num_nvlist)
      aa->nvlist_tbl = ppvl = (MVL_NVLIST_CTRL **) M_CALLOC (MSMEM_STARTUP, aa->max_num_nvlist, sizeof (MVL_NVLIST_CTRL *));
    }
#endif	/*#if defined(OBSOLETE_AA_OBJ_INIT)*/
  }

/************************************************************************/

/* JOURNAL INITIALIZATION */
static ST_VOID mvl_init_journals ()
  {
MVL_JOURNAL_CTRL **ppjou;

  /* initialize VMD_SPEC journals */

  mvl_vmd.max_num_jou = 0 + mvl_max_dyn.journals;
  mvl_vmd.num_jou = 0;
  if (mvl_vmd.max_num_jou)
    mvl_vmd.jou_tbl = ppjou = (MVL_JOURNAL_CTRL **) M_CALLOC (MSMEM_STARTUP, mvl_vmd.max_num_jou, sizeof (MVL_JOURNAL_CTRL *));
  }

/************************************************************************/

ST_VOID mvl_init_type_ctrl ()
  {
static ST_BOOLEAN _mvlInitTypeCtrlCalled = SD_FALSE;

  if (_mvlInitTypeCtrlCalled == SD_TRUE)
    return;
  _mvlInitTypeCtrlCalled = SD_TRUE;

#ifndef USE_RT_TYPE_2
  maxMvlRtNames = 0;
  numMvlRtNames = 0;
  mvlRtNames = foMvlRtNames;
#endif
  mvl_num_types = 14 + mvl_max_dyn.types;

  if (mvl_num_types)
    mvl_type_ctrl = (MVL_TYPE_CTRL *) M_CALLOC (MSMEM_STARTUP, mvl_num_types, sizeof(MVL_TYPE_CTRL));
#if defined USR_SUPPLIED_RT
  u_mvl_start_init_rt_tbl (14, 14);
#endif

/* RTYP_BOOL : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_BOOL_TYPEID].tdl = 
  "<BOOL>";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_BOOL_TYPEID].asn1_len = 2;
  mvl_type_ctrl[RTYP_BOOL_TYPEID].asn1 = "\x83\x00";
#endif
  mvl_type_ctrl[RTYP_BOOL_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_BOOL_TYPEID].data_size = 1;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_BOOL_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_BOOL_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_BOOL_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_BOOL_TYPEID].type_name, "RTYP_BOOL");

/* RTYP_BTIME6 : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_BTIME6_TYPEID].tdl = 
  "<BTIME6>";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_BTIME6_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_BTIME6_TYPEID].asn1 = "\x8c\x01\x01";
#endif
  mvl_type_ctrl[RTYP_BTIME6_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_BTIME6_TYPEID].data_size = 8;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_BTIME6_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_BTIME6_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_BTIME6_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_BTIME6_TYPEID].type_name, "RTYP_BTIME6");

/* RTYP_BSTR6 : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_BSTR6_TYPEID].tdl = 
  "Bstring6";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_BSTR6_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_BSTR6_TYPEID].asn1 = "\x84\x01\x06";
#endif
  mvl_type_ctrl[RTYP_BSTR6_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_BSTR6_TYPEID].data_size = 1;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_BSTR6_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_BSTR6_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_BSTR6_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_BSTR6_TYPEID].type_name, "RTYP_BSTR6");

/* RTYP_BSTR8 : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_BSTR8_TYPEID].tdl = 
  "Bstring8";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_BSTR8_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_BSTR8_TYPEID].asn1 = "\x84\x01\x08";
#endif
  mvl_type_ctrl[RTYP_BSTR8_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_BSTR8_TYPEID].data_size = 1;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_BSTR8_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_BSTR8_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_BSTR8_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_BSTR8_TYPEID].type_name, "RTYP_BSTR8");

/* RTYP_BSTR9 : Client needs for writing OptFlds */
/*
  mvl_type_ctrl[RTYP_BSTR9_TYPEID].tdl = 
  "Bstring9";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_BSTR9_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_BSTR9_TYPEID].asn1 = "\x84\x01\x09";
#endif
  mvl_type_ctrl[RTYP_BSTR9_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_BSTR9_TYPEID].data_size = 2;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_BSTR9_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_BSTR9_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_BSTR9_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_BSTR9_TYPEID].type_name, "RTYP_BSTR9");

/* RTYP_BVSTR6 : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_BVSTR6_TYPEID].tdl = 
  "Bvstring6";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_BVSTR6_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_BVSTR6_TYPEID].asn1 = "\x84\x01\xfa";
#endif
  mvl_type_ctrl[RTYP_BVSTR6_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_BVSTR6_TYPEID].data_size = 3;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_BVSTR6_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_BVSTR6_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_BVSTR6_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_BVSTR6_TYPEID].type_name, "RTYP_BVSTR6");

/* RTYP_BVSTR8 : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_BVSTR8_TYPEID].tdl = 
  "Bvstring8";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_BVSTR8_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_BVSTR8_TYPEID].asn1 = "\x84\x01\xf8";
#endif
  mvl_type_ctrl[RTYP_BVSTR8_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_BVSTR8_TYPEID].data_size = 3;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_BVSTR8_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_BVSTR8_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_BVSTR8_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_BVSTR8_TYPEID].type_name, "RTYP_BVSTR8");

/* RTYP_BVSTR10 : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_BVSTR10_TYPEID].tdl = 
  "Bvstring10";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_BVSTR10_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_BVSTR10_TYPEID].asn1 = "\x84\x01\xf6";
#endif
  mvl_type_ctrl[RTYP_BVSTR10_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_BVSTR10_TYPEID].data_size = 4;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_BVSTR10_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_BVSTR10_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_BVSTR10_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_BVSTR10_TYPEID].type_name, "RTYP_BVSTR10");

/* RTYP_INT8U : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_INT8U_TYPEID].tdl = 
  "<INT8U>";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_INT8U_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_INT8U_TYPEID].asn1 = "\x86\x01\x08";
#endif
  mvl_type_ctrl[RTYP_INT8U_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_INT8U_TYPEID].data_size = 1;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_INT8U_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_INT8U_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_INT8U_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_INT8U_TYPEID].type_name, "RTYP_INT8U");

/* RTYP_INT16U : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_INT16U_TYPEID].tdl = 
  "<INT16U>";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_INT16U_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_INT16U_TYPEID].asn1 = "\x86\x01\x10";
#endif
  mvl_type_ctrl[RTYP_INT16U_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_INT16U_TYPEID].data_size = 2;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_INT16U_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_INT16U_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_INT16U_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_INT16U_TYPEID].type_name, "RTYP_INT16U");

/* RTYP_OSTR8 : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_OSTR8_TYPEID].tdl = 
  "Ostring8";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_OSTR8_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_OSTR8_TYPEID].asn1 = "\x89\x01\x08";
#endif
  mvl_type_ctrl[RTYP_OSTR8_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_OSTR8_TYPEID].data_size = 8;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_OSTR8_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_OSTR8_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_OSTR8_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_OSTR8_TYPEID].type_name, "RTYP_OSTR8");

/* RTYP_VSTR32 : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_VSTR32_TYPEID].tdl = 
  "<VSTR32>";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_VSTR32_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_VSTR32_TYPEID].asn1 = "\x8a\x01\xe0";
#endif
  mvl_type_ctrl[RTYP_VSTR32_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_VSTR32_TYPEID].data_size = 33;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_VSTR32_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_VSTR32_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_VSTR32_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_VSTR32_TYPEID].type_name, "RTYP_VSTR32");

/* RTYP_VSTR65 : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_VSTR65_TYPEID].tdl = 
  "<VSTR65>";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_VSTR65_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_VSTR65_TYPEID].asn1 = "\x8a\x01\xbf";
#endif
  mvl_type_ctrl[RTYP_VSTR65_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_VSTR65_TYPEID].data_size = 66;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_VSTR65_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_VSTR65_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_VSTR65_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_VSTR65_TYPEID].type_name, "RTYP_VSTR65");

/* RTYP_INT32U : UCAreporttypes */
/*
  mvl_type_ctrl[RTYP_INT32U_TYPEID].tdl = 
  "<INT32U>";
*/
#if !defined(MVL_DYN_ASN1_TYPES)
  mvl_type_ctrl[RTYP_INT32U_TYPEID].asn1_len = 3;
  mvl_type_ctrl[RTYP_INT32U_TYPEID].asn1 = "\x86\x01\x20";
#endif
  mvl_type_ctrl[RTYP_INT32U_TYPEID].num_rt = 1;
  mvl_type_ctrl[RTYP_INT32U_TYPEID].data_size = 4;
#if defined USR_SUPPLIED_RT
  mvl_type_ctrl[RTYP_INT32U_TYPEID].rt = u_mvl_get_rt_tbl (RTYP_INT32U_TYPEID, 1);
#else
  mvl_type_ctrl[RTYP_INT32U_TYPEID].rt = mvl_rt_tables[rt_table_index++];
#endif /* #if defined USR_SUPPLIED_RT */
  strcpy (mvl_type_ctrl[RTYP_INT32U_TYPEID].type_name, "RTYP_INT32U");


#if defined USR_SUPPLIED_RT
  u_mvl_end_init_rt_tbl ();
#endif
  }


/************************************************************************/
/* RUNTIME TYPE DATA */


#if !defined USR_SUPPLIED_RT

/************************************************************************/
/* RTYP_BOOL : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_0[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_BOOL,		/* el_tag				*/
    1,				/* el_size				*/
    1,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      1,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_BTIME6 : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_1[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_BINARY_TIME,		/* el_tag				*/
    8,				/* el_size				*/
    8,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      6,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_BSTR6 : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_2[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_BIT_STRING,		/* el_tag				*/
    1,				/* el_size				*/
    1,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      6,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_BSTR8 : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_3[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_BIT_STRING,		/* el_tag				*/
    1,				/* el_size				*/
    1,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      8,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_BSTR9 : Client needs for writing OptFlds */

SD_CONST static RUNTIME_TYPE mvl_rt_table_4[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_BIT_STRING,		/* el_tag				*/
    2,				/* el_size				*/
    2,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      9,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_BVSTR6 : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_5[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_BIT_STRING,		/* el_tag				*/
    3,				/* el_size				*/
    3,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      -6,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_BVSTR8 : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_6[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_BIT_STRING,		/* el_tag				*/
    3,				/* el_size				*/
    3,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      -8,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_BVSTR10 : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_7[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_BIT_STRING,		/* el_tag				*/
    4,				/* el_size				*/
    4,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      -10,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_INT8U : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_8[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_UNSIGNED,		/* el_tag				*/
    1,				/* el_size				*/
    1,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      1,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_INT16U : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_9[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_UNSIGNED,		/* el_tag				*/
    2,				/* el_size				*/
    2,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      2,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_OSTR8 : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_10[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_OCTET_STRING,		/* el_tag				*/
    8,				/* el_size				*/
    8,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      8,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_VSTR32 : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_11[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_VISIBLE_STRING,		/* el_tag				*/
    33,				/* el_size				*/
    33,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      -32,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_VSTR65 : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_12[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_VISIBLE_STRING,		/* el_tag				*/
    66,				/* el_size				*/
    66,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      -65,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/
/* RTYP_INT32U : UCAreporttypes */

SD_CONST static RUNTIME_TYPE mvl_rt_table_13[1] =
  {
    {				/* rt[0] init data ...			*/
    RT_UNSIGNED,		/* el_tag				*/
    4,				/* el_size				*/
    4,				/* offset_to_last			*/
      {				/* u					*/
      {				/* p					*/
      4,			/*   el_len				*/
      0			/*   pad				*/
      }				/* end 'p'				*/
      },			/* end 'u'				*/
#ifdef USE_RT_TYPE_2
    NULL,				/* comp_name_ptr 				*/
#else	/* !USE_RT_TYPE_2	*/
    0,				/* name_index 				*/
#endif	/* !USE_RT_TYPE_2	*/
      {				/* mvluTypeInfo				*/
      0,			/*   sortedNum				*/
      0,			/*   offSet				*/
      -1,			/*   rdIndFunIndex			*/
      -1,			/*   wrIndFunIndex			*/
      0			/*   ref			*/
      }
    }
  };

/************************************************************************/


ST_INT rt_table_index;

SD_CONST RUNTIME_TYPE * SD_CONST mvl_rt_tables[] =
  {
  mvl_rt_table_0,
  mvl_rt_table_1,
  mvl_rt_table_2,
  mvl_rt_table_3,
  mvl_rt_table_4,
  mvl_rt_table_5,
  mvl_rt_table_6,
  mvl_rt_table_7,
  mvl_rt_table_8,
  mvl_rt_table_9,
  mvl_rt_table_10,
  mvl_rt_table_11,
  mvl_rt_table_12,
  mvl_rt_table_13
  };


#endif /* #if defined USR_SUPPLIED_RT */


/************************************************************************/
/* UCA READ INDICATION FUNCTIONS                                           */
/* ReadInd functions are to put the primitive data in the dest buffer.    */
/* The app is to call 'mvlu_rd_prim_done' to let MVLU know that the data   */
/* is available for encoding.                                              */
/* This can be done in this function or asynchronously.                    */

/* UCA WRITE INDICATION FUNCTIONS                                          */
/* WriteInd functions are to move the primitive data from the src buffer   */
/* and deal with it, then call 'mvlu_wr_prim_done' to let MVLU know        */
/* that we are done with it.                                               */
/* This can be done in this function or asynchronously.                    */
/************************************************************************/

/************************************************************************/
/* Leaf Access Function Pointer Tables                    */
MVLU_RD_FUN_INFO mvluRdFunInfoTbl[] =
  {
    {_MVLU_LEAF_FUN_INIT (u_custom_rd_ind)},	/* 0=U_CUSTOM_RD_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (u_ctl_sbo_rd_ind)},	/* 1=U_CTL_SBO_RD_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvl61850_beh_stval_rd_ind)},	/* 2=MVL61850_BEH_STVAL_RD_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_rptena_rd_ind_fun)},	/* 3=MVLU_RPTENA_RD_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_rptid_rd_ind_fun)},	/* 4=MVLU_RPTID_RD_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_datsetna_rd_ind_fun)},	/* 5=MVLU_DATSETNA_RD_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_confrev_rd_ind)},	/* 6=MVLU_CONFREV_RD_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_optflds_rd_ind_fun)},	/* 7=MVLU_OPTFLDS_RD_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_buftim_rd_ind_fun)},	/* 8=MVLU_BUFTIM_RD_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_sqnum_rd_ind_fun)},	/* 9=MVLU_SQNUM_RD_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_sqnum_int16u_rd_ind_fun)},	/* 10=MVLU_SQNUM_INT16U_RD_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_trgops_rd_ind_fun)},	/* 11=MVLU_TRGOPS_RD_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_intgpd_rd_ind_fun)},	/* 12=MVLU_INTGPD_RD_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_gi_rd_ind)},	/* 13=MVLU_GI_RD_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_purgebuf_rd_ind)},	/* 14=MVLU_PURGEBUF_RD_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_entryid_rd_ind)},	/* 15=MVLU_ENTRYID_RD_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_timeofentry_rd_ind)},	/* 16=MVLU_TIMEOFENTRY_RD_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_resv_rd_ind_fun)}	/* 17=MVLU_RESV_RD_IND_FUN_INDEX	*/
  };
ST_INT mvluNumRdFunEntries = sizeof(mvluRdFunInfoTbl)/sizeof(MVLU_RD_FUN_INFO);

MVLU_WR_FUN_INFO mvluWrFunInfoTbl[] =
  {
    {_MVLU_LEAF_FUN_INIT (u_custom_wr_ind)},	/* 0=U_CUSTOM_WR_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (u_no_write_allowed)},	/* 1=U_NO_WRITE_ALLOWED_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (u_ctl_sbow_comp_wr_ind)},	/* 2=U_CTL_SBOW_COMP_WR_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (u_ctl_oper_ctlval_wr_ind)},	/* 3=U_CTL_OPER_CTLVAL_WR_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (u_ctl_oper_other_wr_ind)},	/* 4=U_CTL_OPER_OTHER_WR_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (u_cancel_comp_wr_ind)},	/* 5=U_CANCEL_COMP_WR_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_rptena_wr_ind_fun)},	/* 6=MVLU_RPTENA_WR_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_rptid_wr_ind_fun)},	/* 7=MVLU_RPTID_WR_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_optflds_wr_ind_fun)},	/* 8=MVLU_OPTFLDS_WR_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_buftim_wr_ind_fun)},	/* 9=MVLU_BUFTIM_WR_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_trgops_wr_ind_fun)},	/* 10=MVLU_TRGOPS_WR_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_intgpd_wr_ind_fun)},	/* 11=MVLU_INTGPD_WR_IND_FUN_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_gi_wr_ind)},	/* 12=MVLU_GI_WR_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_purgebuf_wr_ind)},	/* 13=MVLU_PURGEBUF_WR_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_entryid_wr_ind)},	/* 14=MVLU_ENTRYID_WR_IND_INDEX	*/
    {_MVLU_LEAF_FUN_INIT (mvlu_resv_wr_ind_fun)}	/* 15=MVLU_RESV_WR_IND_FUN_INDEX	*/
  };
ST_INT mvluNumWrFunEntries = sizeof(mvluWrFunInfoTbl)/sizeof(MVLU_WR_FUN_INFO);

/************************************************************************/
