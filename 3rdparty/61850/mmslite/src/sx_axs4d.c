/************************************************************************/
/* SISCO SOFTWARE MODULE HEADER *****************************************/
/************************************************************************/
/*   (c) Copyright Systems Integration Specialists Company, Inc.,       */
/*	           1994 - 2004 All Rights Reserved			*/
/*									*/
/* MODULE NAME : SX_AXS4D.C  						*/
/* PRODUCT(S)  : 							*/
/*									*/
/* MODULE DESCRIPTION :                                                 */
/*	Functions to convert local data to text and vice versa.		*/
/*									*/
/* GLOBAL FUNCTIONS DEFINED IN THIS MODULE :                            */
/*			sxaLocalToText					*/
/*			sxaTextToLocal					*/
/*                                                                      */
/* MODIFICATION LOG :                                                   */
/*  Date    Who  Rev    Comments                                    	*/
/* -------- --- ------  ----------------------------------------------- */
/* 09/01/04 EJV    16   Added new include "sx_arb.h"			*/
/* 03/16/04 EJV    15   Added ST_(U)LONG typecast to sprintf,on some sys*/
/*			     ST_(U)INT32 can be (unsigned) long or int.	*/
/*			Use SISCO types in place of C types.		*/
/* 01/23/04 JRB    14   Add LYNX support.				*/
/* 01/08/04 EJV    13   Ported 64-bit funcs to sun.			*/
/* 10/17/03 JRB    12   Add SD_CONST.					*/
/* 10/13/03 EJV    11   Replaced defined(QNX) with defined(__QNX__).	*/
/* 07/09/03 JRB    10   Add module description.				*/
/* 06/11/03 EJV    09   __alpha: eliminated warning in sxaTextToLocInt16*/
/* 04/14/03 JRB    08   Add linux support. Use #error.			*/
/* 08/16/02 EJV    07   Ported 64-bit funcs to UNIX.			*/
/* 07/07/02 GLB    06   Remove unreferenced sxaLocToTextUtc             */
/*                      Remove unreferenced sxaTextToLocUtc             */
/* 04/24/02 EJV    05   Replaced ltoa with sprintf for !(_WIN32 || QNX).*/
/*			Replaced gcvt with sprintf for !(_WIN32	|| QNX).*/
/*			Added DEBUG_SISCO, SD_CONST for thisFileName.	*/
/*			sxaCheckOctetString: initialized nibble.	*/
/*			Added empty sxaLocToTextUtc and sxaTextToLocUtc	*/
/*			Corrected 2-nd param name (static fun protos)	*/
/* 04/18/02 EJV    04   Added NULL to sxaTextToLocTbl for UTC Time fun.	*/
/* 06/08/01 EJV    03   Changed 2nd param to time_t in sxaLocToTextGtime*/
/*			sxaTextToLocGtime.				*/
/* 05/21/01 MDE    02   Fixups for QNX					*/
/* 03/23/01 MDE    01   New, derived from axs4data.c			*/
/************************************************************************/

#include "glbtypes.h"
#include "sysincs.h"
#include "time.h" 
#include "time_str.h"
#include "sx_defs.h"
#include "sx_arb.h"
#include "sx_log.h"
#include "mem_chk.h"

/************************************************************************/
/* Define for SLOG debugging mechanism                                  */
/************************************************************************/
/************************************************************************/
/* Use a static pointer to avoid duplication of __FILE__ strings.	*/

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = __FILE__;
#endif

/************************************************************************/
#define MAX_DDE_DATA_SIZE  30000
#define TEMP_DATA_BUF_SIZE 20000
/*#define DATA_SEPARATOR	   0x7c	 a pipe '|'	*/
#define DATA_SEPARATOR1	   0x0d		/* carraige return */
#define DATA_SEPARATOR2	   0x0a		/* line feed 	*/
/************************************************************************/

#if defined(_WIN32)				/* VC++, 32-Bit		*/
static __declspec (thread) ST_INT  nStrLen;       /* Current string array total length 	*/
static __declspec (thread) ST_INT  nDataIdx;      /* Current index in work buffer		*/
static __declspec (thread) ST_CHAR *sTmpData;     /* Temporary work buffer			*/
static __declspec (thread) ST_INT  nStringCount;  /* count strings added to buffer		*/
static __declspec (thread) ST_BOOLEAN textDataErrorDetected;
static __declspec (thread) ST_CHAR *sxaTextWorkBuf = NULL;
#else
static ST_INT  nStrLen;       /* Current string array total length 	*/
static ST_INT  nDataIdx;      /* Current index in work buffer		*/
static ST_CHAR *sTmpData;     /* Temporary work buffer			*/
static ST_INT  nStringCount;  /* count strings added to buffer		*/
static ST_BOOLEAN textDataErrorDetected;
static ST_CHAR *sxaTextWorkBuf = NULL;
#endif

/************************************************************************/

static ST_VOID sxaAddString (ST_CHAR *str);
static ST_INT sxaGetNextString (ST_VOID);
static ST_VOID leftTrim (ST_CHAR *pString);

static ST_INT sxaCheckIntString (ST_CHAR*);
static ST_INT sxaCheckUintString (ST_CHAR*);
static ST_INT sxaCheckFloatString (ST_CHAR*);
static ST_VOID SkipWhiteSpace (ST_CHAR**);
static ST_INT sxaCheckOctetString (ST_CHAR*, ST_CHAR*, ST_INT*);
static ST_INT sxaCheckBitString (ST_CHAR*, ST_CHAR*, ST_INT*);


/************************************************************************/
/************************************************************************/
/* LOCAL TO TEXT DATA CONVERSION					*/
/************************************************************************/
/************************************************************************/
/* This table is used as input to the MMS-EASE arbitrary data handling	*/
/* function.  All functions return SUCCESS or FAILURE			*/

static ST_RET sxaLocToTextBool (ST_VOID *usr, ST_BOOLEAN *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextInt8 (ST_VOID *usr, ST_INT8 *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextInt16 (ST_VOID *usr, ST_INT16 *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextInt32 (ST_VOID *usr, ST_INT32 *pSrc, RUNTIME_TYPE *rt);
#if defined(INT64_SUPPORT)
static ST_RET sxaLocToTextInt64 (ST_VOID *usr, ST_INT64 *pSrc, RUNTIME_TYPE *rt);
#endif
static ST_RET sxaLocToTextUint8 (ST_VOID *usr, ST_UINT8 *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextUint16 (ST_VOID *usr, ST_UINT16 *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextUint32 (ST_VOID *usr, ST_UINT32 *pSrc, RUNTIME_TYPE *rt);
#if defined(INT64_SUPPORT)
static ST_RET sxaLocToTextUint64 (ST_VOID *usr, ST_UINT64 *pSrc, RUNTIME_TYPE *rt);
#endif
static ST_RET sxaLocToTextBcd1 (ST_VOID *usr, ST_INT8 *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextBcd2 (ST_VOID *usr, ST_INT16 *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextBcd4 (ST_VOID *usr, ST_INT32 *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextFlt (ST_VOID *usr, ST_FLOAT *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextDbl (ST_VOID *usr, ST_DOUBLE *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextStr (ST_VOID *usr, ST_CHAR *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextOct (ST_VOID *usr, ST_UCHAR *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextBs  (ST_VOID *usr, ST_UCHAR *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextBtime4 (ST_VOID *usr, ST_INT32 *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextBtime6 (ST_VOID *usr, ST_INT32 *pSrc, RUNTIME_TYPE *rt);
static ST_RET sxaLocToTextGtime (ST_VOID *usr, time_t *pSrc, RUNTIME_TYPE *rt);
#if 0
static ST_RET sxaLocToTextUtc   (ST_VOID *usr, MMS_UTC_TIME *pSrc, RUNTIME_TYPE *rt);
#endif
static SXD_ARB_DATA_CTRL sxaLocToTextTbl =
  {
  NULL,				/* arrStart 	*/
  NULL,				/* arrEnd    	*/
  NULL,				/* strStart  	*/
  NULL,				/* strEnd    	*/
  sxaLocToTextInt8,  		/* int8      	*/
  sxaLocToTextInt16,		/* int16     	*/
  sxaLocToTextInt32, 		/* int32     	*/
#if defined(INT64_SUPPORT)
  sxaLocToTextInt64,		/* int64	*/
#endif
  sxaLocToTextUint8, 		/* uint8     	*/
  sxaLocToTextUint16,		/* uint16    	*/
  sxaLocToTextUint32,		/* uint32    	*/
#if defined(INT64_SUPPORT)
  sxaLocToTextUint64,		/* uint64	*/
#endif
  sxaLocToTextFlt,   		/* flt       	*/
  sxaLocToTextDbl,   		/* dbl       	*/
  sxaLocToTextOct,		/* oct       	*/
  sxaLocToTextBool,		/* bool      	*/
  sxaLocToTextBcd1, 	    	/* bcd1      	*/
  sxaLocToTextBcd2, 	    	/* bcd2      	*/
  sxaLocToTextBcd4, 	    	/* bcd4      	*/
  sxaLocToTextBs,		/* bs	       	*/
  sxaLocToTextStr,		/* visible str	*/
  sxaLocToTextBtime4,		/* Bin Time    	*/
  sxaLocToTextBtime6,		/* Bin Time    	*/
  sxaLocToTextGtime,		/* Gen Time    	*/
  NULL 				/* UTC Time	*/
  };				

/************************************************************************/
/*			sxaLocalToText					*/
/************************************************************************/
/* This is the main entry point for LOCAL->TEXT data conversion 	*/

ST_CHAR *sxaLocalToText (ST_VOID *dataPtr, SD_CONST RUNTIME_TYPE *rtHead, ST_INT numRt)
  {
ST_CHAR tempDataBuf[TEMP_DATA_BUF_SIZE];
ST_RET rtnVal;

/* Make a global temporary buffer available (easier than calloc..)	*/
  sTmpData = tempDataBuf;

  if (!sxaTextWorkBuf)
    sxaTextWorkBuf = chk_calloc (1, MAX_DDE_DATA_SIZE);

  nStrLen = 0;
  nDataIdx = 0;	     
  nStringCount = 0;

  textDataErrorDetected = SD_FALSE;

  rtnVal = sxd_process_arb_data (dataPtr, rtHead, numRt, NULL, 
			         &sxaLocToTextTbl, NULL);

  if (rtnVal != SD_SUCCESS)
    {
    return (NULL);
    }

  if (textDataErrorDetected)
    {
    return (NULL);
    }

  /* Null terminate the string						*/
  sxaTextWorkBuf[nStrLen + 1] = 0;

  return (sxaTextWorkBuf);
  }

/************************************************************************/
/*			sxaLocToTextInt8 ()				*/
/************************************************************************/

static ST_RET sxaLocToTextInt8 (ST_VOID *usr, ST_INT8 *pSrc, RUNTIME_TYPE *rt)
  {
  sprintf (sTmpData,"%d", (ST_INT) *pSrc);
  sxaAddString (sTmpData);
  return (SD_SUCCESS);
  }

/************************************************************************/
/*			sxaLocToTextInt16 ()				*/
/************************************************************************/

static ST_RET sxaLocToTextInt16 (ST_VOID *usr, ST_INT16 *pSrc, RUNTIME_TYPE *rt)		
  {
  sprintf (sTmpData,"%d",(ST_INT) *pSrc);
  sxaAddString (sTmpData);
  return (SD_SUCCESS);
  }

/************************************************************************/
/*			sxaLocToTextInt32 ()				*/
/************************************************************************/

static ST_RET sxaLocToTextInt32 (ST_VOID *usr, ST_INT32 *pSrc, RUNTIME_TYPE *rt)
  {
  sprintf (sTmpData,"%ld", (ST_LONG) *pSrc);
  sxaAddString (sTmpData);
  return (SD_SUCCESS);
  }

/************************************************************************/
/*			sxaLocToTextInt64 ()				*/
/************************************************************************/

#if defined(INT64_SUPPORT)
static ST_RET sxaLocToTextInt64 (ST_VOID *usr, ST_INT64 *pSrc, RUNTIME_TYPE *rt)
  {
#ifdef _WIN32
  sprintf (sTmpData,"%I64d",*pSrc);
#elif defined(_AIX) || defined(__hpux) || defined(linux) || defined(sun) || defined(__LYNX)
  sprintf (sTmpData,"%lld",*pSrc);
#elif (defined(__alpha) && !defined(__VMS)) 
  sprintf (sTmpData,"%ld",*pSrc);
#else
  #error Missing INT64 code for this platform.
#endif
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }
#endif

/************************************************************************/
/*			sxaLocToTextUint8 ()				*/
/************************************************************************/

static ST_RET sxaLocToTextUint8 (ST_VOID *usr, ST_UINT8 *pSrc, RUNTIME_TYPE *rt)
  {
  sprintf (sTmpData,"%u",(ST_UINT) *pSrc);
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextUint16 ()				*/
/************************************************************************/

static ST_RET sxaLocToTextUint16 (ST_VOID *usr, ST_UINT16 *pSrc, RUNTIME_TYPE *rt)
  {
  sprintf (sTmpData,"%u",(ST_UINT) *pSrc);
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextUint32 ()				*/
/************************************************************************/

static ST_RET sxaLocToTextUint32 (ST_VOID *usr, ST_UINT32 *pSrc, RUNTIME_TYPE *rt)
  {
  sprintf (sTmpData,"%lu", (ST_ULONG) *pSrc);
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextUint64 ()				*/
/************************************************************************/

#if defined(INT64_SUPPORT)
static ST_RET sxaLocToTextUint64 (ST_VOID *usr, ST_UINT64 *pSrc, RUNTIME_TYPE *rt)
  {
#ifdef _WIN32
  sprintf (sTmpData,"%I64u", *pSrc);
#elif defined(_AIX) || defined(__hpux) || defined(linux) || defined(sun) || defined(__LYNX)
  sprintf (sTmpData,"%llu", *pSrc);
#elif (defined(__alpha) && !defined(__VMS)) 
  sprintf (sTmpData,"%lu", *pSrc);
#else
  #error Missing INT64 code for this platform.
#endif
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }
#endif

/************************************************************************/
/*			sxaLocToTextBcd1 ()			 	*/
/************************************************************************/

static ST_RET sxaLocToTextBcd1 (ST_VOID *usr, ST_INT8 *pSrc, RUNTIME_TYPE *rt)
  {
  sprintf (sTmpData,"%d", (ST_INT) *pSrc);
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextBcd2 ()				*/
/************************************************************************/

static ST_RET sxaLocToTextBcd2 (ST_VOID *usr, ST_INT16 *pSrc, RUNTIME_TYPE *rt)		
  {
  sprintf (sTmpData,"%d",(ST_INT) *pSrc);
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }	     

/************************************************************************/
/*			sxaLocToTextBcd4 ()				*/
/************************************************************************/

static ST_RET sxaLocToTextBcd4 (ST_VOID *usr, ST_INT32 *pSrc, RUNTIME_TYPE *rt)
  {
  sprintf (sTmpData,"%ld", (ST_LONG) *pSrc);
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextBool ()		      		*/
/************************************************************************/

static ST_RET sxaLocToTextBool (ST_VOID *usr, ST_BOOLEAN *pSrc, RUNTIME_TYPE *rt)
  {     
  sprintf (sTmpData,"%u",(ST_UINT) *pSrc);
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextFlt ()				*/
/************************************************************************/

static ST_RET sxaLocToTextFlt (ST_VOID *usr, ST_FLOAT *pSrc, RUNTIME_TYPE *rt)
  {
#if defined(_WIN32) || defined(__QNX__)
  /* 7 significant digits */
  gcvt((ST_DOUBLE) *pSrc, 7, sTmpData);
#else
  sprintf (sTmpData, "%.7g", (ST_DOUBLE) (*pSrc));
#endif
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextDbl ()		     		*/
/************************************************************************/

static ST_RET sxaLocToTextDbl (ST_VOID *usr, ST_DOUBLE *pSrc, RUNTIME_TYPE *rt)
  {
#if defined(_WIN32) || defined(__QNX__)
  /* 16 significant digits */
  gcvt(*pSrc, 16, sTmpData);
#else
  sprintf (sTmpData, "%.16g", *pSrc);
#endif
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextStr ()		      		*/
/************************************************************************/

static ST_RET sxaLocToTextStr (ST_VOID *usr, ST_CHAR *pSrc, RUNTIME_TYPE *rt)
  {
  sxaAddString (pSrc);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextOct				*/
/************************************************************************/

static ST_RET sxaLocToTextOct (ST_VOID *usr, ST_UCHAR *pSrc, RUNTIME_TYPE *rt)
  {
ST_INT i, k;
ST_INT numBytes;
ST_INT16 *sp;
ST_CHAR *destBuf;

  sTmpData[0] = 0;
  numBytes = rt->u.p.el_len;

  if (numBytes < 0)		/* a variable length octet string	*/
    {
    sp = (ST_INT16 *) pSrc;
    numBytes = *sp;
    k=2;
    }
  else
    k=0;

  /* We take 3 bytes per octet, make sure it fits			*/
  if (numBytes > TEMP_DATA_BUF_SIZE/3)
    {
    SXLOG_NERR0 ("Octet String to encode too long");
    return SD_FAILURE;
    }

  destBuf = sTmpData;
  for (i = 0; i < numBytes; ++i, ++k)
    {
    sprintf (destBuf, "%02x ", (ST_UINT) pSrc[k]);
    destBuf += 3;
    }

  /* Eliminate the trailing space					*/
  *(destBuf - 1) = 0;
  sxaAddString (sTmpData);
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaLocToTextBs					*/
/************************************************************************/

static ST_RET sxaLocToTextBs  (ST_VOID *usr, ST_UCHAR *pSrc, RUNTIME_TYPE *rt)
  {
ST_INT i;
ST_INT j;
ST_INT k;
ST_INT numBits;
ST_INT16 *sp;
ST_CHAR *destBuf;
ST_UCHAR mask;

  sTmpData[0] = 0;
  numBits = rt->u.p.el_len;

/* We take 1 dest byte per bit, make sure it fits				*/
  if (numBits > TEMP_DATA_BUF_SIZE-1)
    {
    SXLOG_NERR0 ("Bit String to encode too long");
    return (SD_FAILURE);
    }

  if (numBits < 0)		/* a variable length bit string	*/
    {
    sp = (ST_INT16 *) pSrc;
    numBits = *sp;
    k=2;
    }
  else 
    k=0;

  destBuf = sTmpData;
  for (i = 0; i < numBits; ++k)	/* for each byte, while bits remain	*/
    {
    mask = 0x80;
    for (j = 0; j < 8 && i < numBits; ++i, ++j)
      {
      if (pSrc[k] & mask)
        destBuf[i] = '1';
      else
        destBuf[i] = '0';
      mask >>= 1;
      }
    }
  destBuf[i] = 0;
  sxaAddString (sTmpData);
  return (SD_SUCCESS);
  }

/************************************************************************/
/*			sxaLocToTextBtime4				*/
/************************************************************************/

static ST_RET sxaLocToTextBtime4 (ST_VOID *usr, ST_INT32 *pSrc, RUNTIME_TYPE *rt)
  {
ST_CHAR timeString[MAX_TIME_STRING_LEN];
  
  if (Btime4ValsToString (timeString, *pSrc))
    {
    SXLOG_NERR0 ("Btime4 String conversion error.");
    return (SD_FAILURE);
    }

  sxaAddString (timeString);
  return (SD_SUCCESS);
  }


/************************************************************************/
/*			sxaLocToTextBtime6				*/
/************************************************************************/

static ST_RET sxaLocToTextBtime6 (ST_VOID *usr, ST_INT32 *pSrc, RUNTIME_TYPE *rt)
  {
ST_INT32 *pDays, *pMsec;
ST_CHAR timeString[MAX_TIME_STRING_LEN];
  
  pMsec = pSrc;
  pDays = (pSrc+1);
  if (Btime6ValsToString (timeString, *pDays, *pMsec))
    {
    SXLOG_NERR0 ("Btime6 String conversion error.");
    return (SD_FAILURE);
    }

  sxaAddString (timeString);
  return (SD_SUCCESS);
  }

/************************************************************************/
/*			sxaLocToTextGtime				*/
/************************************************************************/

static ST_RET sxaLocToTextGtime (ST_VOID *usr, time_t *pSrc, RUNTIME_TYPE *rt)
  {
ST_CHAR timeString[MAX_TIME_STRING_LEN];

  if (tstrTimeToString (*pSrc, timeString))
    {
    SXLOG_NERR0 ("Time to String conversion error");
    return (SD_FAILURE);
    }

  sxaAddString (timeString);
  return (SD_SUCCESS);
  }
#if 0
/************************************************************************/
/*			sxaLocToTextUtc					*/
/************************************************************************/

static ST_RET sxaLocToTextUtc (ST_VOID *usr, MMS_UTC_TIME *pSrc, RUNTIME_TYPE *rt)
  {
    SXLOG_ERR0 ("sxaLocToTextUtc error: function not implemented");
    return (SD_FAILURE);
  }
#endif
/************************************************************************/
/*			sxaAddString					*/
/************************************************************************/
/* This function is used to add a string to the working string buffer	*/

static ST_VOID sxaAddString (ST_CHAR *str)
  {

  /* Watch out for overrun						*/
  if ((nStrLen + strlen (str) + 3) >= MAX_DDE_DATA_SIZE)
    {
    SXLOG_NERR0 ("Local->Text buffer overrun");
    textDataErrorDetected = SD_TRUE;
    }

  /* If not the first one, need to add seperators			*/
  if (nStringCount > 0)
    {
/*    sxaTextWorkBuf[nStrLen++] = DATA_SEPARATOR;			*/
    sxaTextWorkBuf[nStrLen++] = DATA_SEPARATOR1;
    sxaTextWorkBuf[nStrLen++] = DATA_SEPARATOR2;
    sxaTextWorkBuf[nStrLen] = 0x00;
    strcat (sxaTextWorkBuf,str);
    }
  else
    strcpy (sxaTextWorkBuf,str);

  nStringCount++;
  nStrLen += strlen (str);
  }

/************************************************************************/
/************************************************************************/
/* TEXT TO LOCAL DATA CONVERSION					*/
/************************************************************************/
/************************************************************************/
/* This table is used as input to the MMS-EASE arbitrary data handling	*/
/* function.  All functions return SUCCESS or FAILURE			*/

static ST_RET sxaTextToLocBool (ST_VOID *usr, ST_BOOLEAN *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocInt8 (ST_VOID *usr, ST_INT8 *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocInt16 (ST_VOID *usr, ST_INT16 *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocInt32 (ST_VOID *usr, ST_INT32 *pDest, RUNTIME_TYPE *rt);
#if defined(INT64_SUPPORT)
static ST_RET sxaTextToLocInt64 (ST_VOID *usr, ST_INT64 *pDest, RUNTIME_TYPE *rt);
#endif
static ST_RET sxaTextToLocUint8 (ST_VOID *usr, ST_UINT8 *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocUint16 (ST_VOID *usr, ST_UINT16 *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocUint32 (ST_VOID *usr, ST_UINT32 *pDest, RUNTIME_TYPE *rt);
#if defined(INT64_SUPPORT)
static ST_RET sxaTextToLocUint64 (ST_VOID *usr, ST_UINT64 *pDest, RUNTIME_TYPE *rt);
#endif
static ST_RET sxaTextToLocBcd1 (ST_VOID *usr, ST_INT8 *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocBcd2 (ST_VOID *usr, ST_INT16 *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocBcd4 (ST_VOID *usr, ST_INT32 *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocFlt (ST_VOID *usr, ST_FLOAT *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocDbl (ST_VOID *usr, ST_DOUBLE *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocStr (ST_VOID *usr, ST_CHAR *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocOct (ST_VOID *usr, ST_UCHAR *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocBs  (ST_VOID *usr, ST_UCHAR *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocBtime4 (ST_VOID *usr, ST_INT32 *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocBtime6 (ST_VOID *usr, ST_INT32 *pDest, RUNTIME_TYPE *rt);
static ST_RET sxaTextToLocGtime (ST_VOID *usr, time_t *pDest, RUNTIME_TYPE *rt);
#if 0
static ST_RET sxaTextToLocUtc   (ST_VOID *usr, MMS_UTC_TIME *pDest, RUNTIME_TYPE *rt);
#endif

static SXD_ARB_DATA_CTRL sxaTextToLocTbl =
  {
  NULL,				/* arrStart 	*/
  NULL,				/* arrEnd    	*/
  NULL,				/* strStart  	*/
  NULL,				/* strEnd    	*/
  sxaTextToLocInt8,  		/* int8      	*/
  sxaTextToLocInt16,		/* int16     	*/
  sxaTextToLocInt32, 		/* int32     	*/
#if defined(INT64_SUPPORT)
  sxaTextToLocInt64,		/* int64	*/
#endif
  sxaTextToLocUint8, 		/* uint8     	*/
  sxaTextToLocUint16,		/* uint16    	*/
  sxaTextToLocUint32,		/* uint32    	*/
#if defined(INT64_SUPPORT)
  sxaTextToLocUint64,		/* uint64	*/
#endif
  sxaTextToLocFlt,   		/* flt       	*/
  sxaTextToLocDbl,   		/* dbl       	*/
  sxaTextToLocOct,		/* oct       	*/
  sxaTextToLocBool,		/* bool      	*/
  sxaTextToLocBcd1, 	    	/* bcd1      	*/
  sxaTextToLocBcd2, 	    	/* bcd2      	*/
  sxaTextToLocBcd4, 	    	/* bcd4      	*/
  sxaTextToLocBs,		/* bs	       	*/
  sxaTextToLocStr,		/* visible str	*/
  sxaTextToLocBtime4,		/* Bin Time    	*/
  sxaTextToLocBtime6,		/* Bin Time    	*/
  sxaTextToLocGtime,		/* Gen Time    	*/
  NULL 				/* UTC Time	*/
  };				
		
/************************************************************************/
/*			sxaTextToLocal					*/
/************************************************************************/
/* This is the main entry point for LOCAL->TEXT data conversion 	*/

ST_RET sxaTextToLocal (ST_CHAR *pSource, ST_VOID *pDest, ST_INT numRt, SD_CONST RUNTIME_TYPE *rtHead)
  {
ST_CHAR tempDataBuf[TEMP_DATA_BUF_SIZE];
ST_RET rtnVal;

/* Make a global temporary buffer available (easier than calloc..)	*/
  sTmpData = tempDataBuf;

  if (!sxaTextWorkBuf)
    sxaTextWorkBuf = chk_calloc (1, MAX_DDE_DATA_SIZE);

  strcpy (sxaTextWorkBuf, pSource);
  nStrLen = strlen (sxaTextWorkBuf);
  nDataIdx = 0;	     
  nStringCount = 0;

  textDataErrorDetected = SD_FALSE;

  rtnVal = sxd_process_arb_data (pDest, rtHead, numRt, NULL, 
			         &sxaTextToLocTbl, NULL);
  if (textDataErrorDetected)
    rtnVal = SD_FAILURE;

  return (rtnVal);
  }

/************************************************************************/
/*			sxaTextToLocBool ()					*/
/************************************************************************/

static ST_RET sxaTextToLocBool (ST_VOID *usr, ST_BOOLEAN *pDest, RUNTIME_TYPE *rt)
  {
ST_INT nDest;

/* Get the next sub-string from the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckIntString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%d", &nDest) == 1) &&
      (nDest >= 0 && nDest <= 255))
    {
    *pDest = (ST_UCHAR) nDest;
    }
  else
    {	   
    SXLOG_NERR1 ("Text '%s' to Local error for type Boolean",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocInt8 ()			 	*/
/************************************************************************/

static ST_RET sxaTextToLocInt8 (ST_VOID *usr, ST_INT8 *pDest, RUNTIME_TYPE *rt)
  {
ST_INT nDest;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckIntString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%d", &nDest) == 1) &&
      (nDest >= -128 && nDest <= 127))
    {
    *pDest = (ST_CHAR) nDest;
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Integer8",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocInt16 ()		      		*/
/************************************************************************/

static ST_RET sxaTextToLocInt16 (ST_VOID *usr, ST_INT16 *pDest, RUNTIME_TYPE *rt)
  {
ST_INT32 nDest;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckIntString (sTmpData) == SD_SUCCESS && 
#if (defined(__alpha) && !defined(__VMS)) 
      (sscanf (sTmpData, "%d", &nDest) == 1) &&
#else
      (sscanf (sTmpData, "%ld", &nDest) == 1) &&
#endif
      (nDest >= -32768 && nDest <= 32767))
    {
    *pDest = (ST_INT16) nDest;
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Integer16",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  } 

/************************************************************************/
/*			sxaTextToLocInt32 ()				*/
/************************************************************************/

static ST_RET sxaTextToLocInt32 (ST_VOID *usr, ST_INT32 *pDest, RUNTIME_TYPE *rt)
  {
ST_LONG nDest;
ST_CHAR temp[35];
ST_CHAR *tempPtr;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckIntString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%ld", &nDest) == 1))
    {
#if defined(_WIN32) || defined(__QNX__)
    ltoa(nDest, temp, 10);
#else
    sprintf (temp, "%ld", nDest);
#endif

    /* look out for leading zero's					*/
    if (nDest != 0L)					
      {
      tempPtr = sTmpData;
      while (tempPtr[0] == '0')
        tempPtr++;
      sTmpData = tempPtr;
      }

    if (strcmp(sTmpData, temp))
      {
      SXLOG_NERR1 ("Text '%s' to Local error for type Integer32",
                      sTmpData);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      } 
    else  
      *pDest = nDest;
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Integer32",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }

  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocInt64 ()				*/
/************************************************************************/

#if defined(INT64_SUPPORT)
static ST_RET sxaTextToLocInt64 (ST_VOID *usr, ST_INT64 *pDest, RUNTIME_TYPE *rt)
  {
ST_INT64 nDest;
ST_CHAR temp[35];
ST_CHAR *tempPtr;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckIntString (sTmpData) == SD_SUCCESS && 
#ifdef _WIN32
      (sscanf (sTmpData, "%I64d", &nDest) == 1)
#elif defined(_AIX) || defined(__hpux) || defined(linux) || defined(sun) || defined(__LYNX)
      (sscanf (sTmpData, "%lld", &nDest) == 1)
#elif (defined(__alpha) && !defined(__VMS)) 
      (sscanf (sTmpData, "%ld", &nDest) == 1)
#else
  #error Missing INT64 code for this platform.
#endif
      )
    {
#ifdef _WIN32
    _i64toa(nDest, temp, 10);
#elif defined(_AIX) || defined(__hpux) || defined(linux) || defined(sun) || defined(__LYNX)
    sprintf (temp,"%lld", nDest);
#elif (defined(__alpha) && !defined(__VMS)) 
    sprintf (temp,"%ld", nDest);
#else
  #error Missing INT64 code for this platform.
#endif

    /* look out for leading zero's					*/
    if (nDest != 0L)					
      {
      tempPtr = sTmpData;
      while (tempPtr[0] == '0')
        tempPtr++;
      sTmpData = tempPtr;
      }

    if (strcmp(sTmpData, temp))
      {
      SXLOG_NERR1 ("Text '%s' to Local error for type Integer64",
                      sTmpData);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      } 
    else  
      *pDest = nDest;
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Integer64",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  } 
#endif

/************************************************************************/
/*			sxaTextToLocUint8 ()				*/
/************************************************************************/

static ST_RET sxaTextToLocUint8 (ST_VOID *usr, ST_UINT8 *pDest, RUNTIME_TYPE *rt)
  {
ST_UINT nDest;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckUintString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%d", &nDest) == 1) &&
      (nDest <= 255))
    {
    *pDest = (ST_UCHAR) nDest;
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Unsigned8",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocUint16 ()				*/
/************************************************************************/

static ST_RET sxaTextToLocUint16 (ST_VOID *usr, ST_UINT16 *pDest, RUNTIME_TYPE *rt)
  {
ST_ULONG nDest;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckUintString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%lu", &nDest) == 1) &&
      (nDest <= 65535))
    {
    *pDest = (ST_UINT16) nDest;
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Unsigned16",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  } 

/************************************************************************/
/*			sxaTextToLocUint32 ()				*/
/************************************************************************/

static ST_RET sxaTextToLocUint32 (ST_VOID *usr, ST_UINT32 *pDest, RUNTIME_TYPE *rt)
  {
ST_ULONG nDest;
ST_CHAR temp[35];
ST_CHAR *tempPtr;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckUintString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%lu", &nDest) == 1))
    {
#if defined(_WIN32) || defined(__QNX__)
    ultoa(nDest, temp, 10);
#else
    sprintf (temp, "%lu", nDest);
#endif

    /* look out for leading zero's					*/
    if (nDest != 0L)					
      {
      tempPtr = sTmpData;
      while (tempPtr[0] == '0')
        tempPtr++;
      sTmpData = tempPtr;
      }

    if (strcmp(sTmpData, temp))
      {
      SXLOG_NERR1 ("Text '%s' to Local error for type Unsigned32",
                      sTmpData);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      } 
    else 
      *pDest = nDest;
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Unsigned32",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }


/************************************************************************/
/*			sxaTextToLocUint64 ()				*/
/************************************************************************/

#if defined(INT64_SUPPORT)
static ST_RET sxaTextToLocUint64 (ST_VOID *usr, ST_UINT64 *pDest, RUNTIME_TYPE *rt)
  {
ST_UINT64 nDest;
ST_CHAR temp[35];
ST_CHAR *tempPtr;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckUintString (sTmpData) == SD_SUCCESS && 
#ifdef _WIN32
      (sscanf (sTmpData, "%I64u", &nDest) == 1)
#elif defined(_AIX) || defined(__hpux) || defined(linux) || defined(sun) || defined(__LYNX)
      (sscanf (sTmpData, "%llu", &nDest) == 1)
#elif (defined(__alpha) && !defined(__VMS)) 
      (sscanf (sTmpData, "%lu", &nDest) == 1)
#else
  #error Missing INT64 code for this platform.
#endif
      )
    {
#ifdef _WIN32
    _ui64toa(nDest, temp, 10);
#elif defined(_AIX) || defined(__hpux) || defined(linux) || defined(sun) || defined(__LYNX)
    sprintf (temp,"%llu", nDest);
#elif (defined(__alpha) && !defined(__VMS)) 
    sprintf (temp,"%lu", nDest);
#else
  #error Missing INT64 code for this platform.
#endif

    /* look out for leading zero's					*/
    if (nDest != 0L)					
      {
      tempPtr = sTmpData;
      while (tempPtr[0] == '0')
        tempPtr++;
      sTmpData = tempPtr;
      }

    if (strcmp(sTmpData, temp))
      {
      SXLOG_NERR1 ("Text '%s' to Local error for type Unsigned64",
                      sTmpData);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      } 
    else 
      *pDest = nDest;
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Unsigned64",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }
#endif

/************************************************************************/
/*			sxaTextToLocBcd1 ()				*/
/************************************************************************/

static ST_RET sxaTextToLocBcd1 (ST_VOID *usr, ST_INT8 *pDest, RUNTIME_TYPE *rt)
  {
ST_INT nDest;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckIntString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%d", &nDest) == 1))
    {
    if ( (rt->u.p.el_len == 1) && (nDest >= 0 && nDest <= 9) )
      *pDest = (ST_CHAR) nDest;
    else if ( (rt->u.p.el_len == 2) && (nDest >= 0 && nDest <= 99) )
      *pDest = (ST_CHAR) nDest;
    else
      {
      SXLOG_NERR2 ("Text '%s' to Local error for type BCD%d",
                      sTmpData, rt->u.p.el_len);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      }
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type BCD1",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocBcd2 ()					*/
/************************************************************************/

static ST_RET sxaTextToLocBcd2 (ST_VOID *usr, ST_INT16 *pDest, RUNTIME_TYPE *rt)
  {
ST_UINT nDest;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckIntString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%u", &nDest) == 1))
    {
    if ( (rt->u.p.el_len == 3) && (nDest <= 999) )
      *pDest = (ST_INT16) nDest;
    else if ( (rt->u.p.el_len == 4) && (nDest <= 9999) )
      *pDest = (ST_INT16) nDest;
    else
      {
      SXLOG_NERR2 ("Text '%s' to Local error for type BCD%d",
                      sTmpData, rt->u.p.el_len);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      }
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type BCD2",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocBcd4 ()				*/
/************************************************************************/


static ST_RET sxaTextToLocBcd4 (ST_VOID *usr, ST_INT32 *pDest, RUNTIME_TYPE *rt)
  {
ST_LONG nDest;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckIntString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%ld", &nDest) == 1))
    {
    if ( (rt->u.p.el_len == 5) && (nDest >= 0 && nDest <= 99999L) )
      *pDest = nDest;
    else if ( (rt->u.p.el_len == 6) && (nDest >= 0 && nDest <= 999999L) )
      *pDest = nDest;
    else if ( (rt->u.p.el_len == 7) && 
              (nDest >= 0 && (ST_ULONG) nDest <= 9999999L) )
      *pDest = nDest;
    else if ( (rt->u.p.el_len == 8) &&
              ((ST_ULONG) nDest <= 99999999L) )
      *pDest = nDest;
    else
      {
      SXLOG_NERR2 ("Text '%s' to Local error for type BCD%d",
                      sTmpData, rt->u.p.el_len);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      }
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type BCD4",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocFlt ()				*/
/************************************************************************/

static ST_RET sxaTextToLocFlt (ST_VOID *usr, ST_FLOAT *pDest, RUNTIME_TYPE *rt)
  {
ST_DOUBLE dDest;


/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/
  if (sxaCheckFloatString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%lf", &dDest) == 1))
    { 

    *pDest = (ST_FLOAT) dDest;
    
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Float",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocDbl ()					*/
/************************************************************************/
  
static ST_RET sxaTextToLocDbl (ST_VOID *usr, ST_DOUBLE *pDest, RUNTIME_TYPE *rt)
  {
ST_DOUBLE dDest;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* trim any leading blanks						*/
  leftTrim (sTmpData);

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckFloatString (sTmpData) == SD_SUCCESS && 
      (sscanf (sTmpData, "%lf", &dDest) == 1))
    {
    *pDest = dDest;
    }
  else
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Double",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocStr ()		       		*/
/************************************************************************/

static ST_RET sxaTextToLocStr (ST_VOID *usr, ST_CHAR *pDest, RUNTIME_TYPE *rt)
  {

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    {
    sTmpData[0] = 0x00;
    }
  

/* Verify that the string will fit into the destination			*/
  if (strlen (sTmpData) > (ST_UINT) (rt->el_size - 1))
    {
    textDataErrorDetected = SD_TRUE;
    SXLOG_NERR2 ("String too long (%d max) : '%s'", (ST_INT) (rt->el_size - 1),
    						       sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }

  strcpy (pDest, sTmpData);
  return SD_SUCCESS;
  }


/************************************************************************/
/*			sxaTextToLocOct					*/
/************************************************************************/

static ST_RET sxaTextToLocOct (ST_VOID *usr, ST_UCHAR *pDest, RUNTIME_TYPE *rt)
  {
ST_CHAR outData[TEMP_DATA_BUF_SIZE];
ST_INT outDataLen;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/

  if (sxaCheckOctetString (sTmpData, outData, &outDataLen) != SD_SUCCESS)
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Octet String",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }

  if (rt->u.p.el_len <0)
    {
    if (outDataLen > (ST_INT) abs(rt->u.p.el_len))
      {
      SXLOG_NERR2 ("Octet String too long (%d max) : '%s'", 
    		       abs (rt->u.p.el_len), sTmpData);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      }
    *((ST_INT16 *) pDest) = (ST_INT16) outDataLen;
    memcpy (pDest+2, outData, outDataLen);
    }
  else
    {
    if (outDataLen != (ST_INT) rt->u.p.el_len)
      {
      SXLOG_NERR2 ("Invalid Length Octet String (required length=%d octets) : '%s'",
       		      rt->u.p.el_len, sTmpData);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      }
    memcpy (pDest, outData, outDataLen);
    }

  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocBs					*/
/************************************************************************/

static ST_RET sxaTextToLocBs  (ST_VOID *usr, ST_UCHAR *pDest, RUNTIME_TYPE *rt)
  {
ST_CHAR outData[TEMP_DATA_BUF_SIZE];
ST_INT outDataLen, bstringLength;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

/* Verify the string contents are correct for the data type		*/
/* then convert to local format						*/
  
  if (sxaCheckBitString (sTmpData, outData, &outDataLen) != SD_SUCCESS)
    {
    SXLOG_NERR1 ("Text '%s' to Local error for type Bit String",
                      sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }

  bstringLength = strlen(sTmpData);
  if (rt->u.p.el_len <0)		/* variable length bit string 	*/
    {
    if (bstringLength > abs(rt->u.p.el_len))
      {
      SXLOG_NERR2 ("Variable Length Bit String too long (%d bits max) : '%s'",
        	      abs(rt->u.p.el_len), sTmpData);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      }
    *((ST_INT16 *) pDest) = (ST_INT16) bstringLength;
    memcpy (pDest+2, outData, outDataLen);
    }
  else
    {
    if (bstringLength != rt->u.p.el_len)
      {
      SXLOG_NERR2 ("Invlid Length Bit String  (required length=%d bits) : '%s'", 
                      rt->u.p.el_len, sTmpData);
      textDataErrorDetected = SD_TRUE;
      return SD_FAILURE;
      }
    memcpy (pDest, outData, outDataLen);
    }

  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocBtime4				*/
/************************************************************************/

static ST_RET sxaTextToLocBtime4 (ST_VOID *usr, ST_INT32 *pDest, RUNTIME_TYPE *rt)
  {
ST_INT32 nDest;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

  if (Btime4StringToVals (sTmpData, &nDest))
    {
    SXLOG_NERR1 ("Local Btime4 conversion error '%s'", sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }

  memcpy(pDest, &nDest, sizeof(ST_INT32));
  return SD_SUCCESS;
  }


/************************************************************************/
/*			sxaTextToLocBtime6				*/
/************************************************************************/

static ST_RET sxaTextToLocBtime6 (ST_VOID *usr, ST_INT32 *pDest, RUNTIME_TYPE *rt)
  {
ST_INT32 nDest[2];

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

  if (Btime6StringToVals (sTmpData, &nDest[1], &nDest[0]))
    {
    SXLOG_NERR1 ("Local Btime6 conversion error '%s'", sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }

  memcpy(pDest, nDest, 2*sizeof(ST_INT32));
  return SD_SUCCESS;
  }

/************************************************************************/
/*			sxaTextToLocGtime					*/
/************************************************************************/

static ST_RET sxaTextToLocGtime (ST_VOID *usr, time_t *pDest, RUNTIME_TYPE *rt)
  {
time_t t;

/* Get the next sub-string frm the source string into 'sTmpData'	*/
  if (sxaGetNextString () != SD_SUCCESS)
    return SD_FAILURE;

  if (tstrStringToTime (sTmpData, &t))
    {
    SXLOG_NERR1 ("Local time conversion error '%s'", sTmpData);
    textDataErrorDetected = SD_TRUE;
    return SD_FAILURE;
    }

  *pDest = t;
  return SD_SUCCESS;
  }

#if 0
/************************************************************************/
/*			sxaTextToLocUtc					*/
/************************************************************************/

static ST_RET sxaTextToLocUtc (ST_VOID *usr, MMS_UTC_TIME *pDest, RUNTIME_TYPE *rt)
  {
    SXLOG_ERR0 ("sxaTextToLocUtc error: function not implemented");
    return (SD_FAILURE);
  }
#endif

/************************************************************************/
/************************************************************************/
/*			sxaGetNextString				*/
/************************************************************************/
/* Get the next sub-string frm the source string into 'sTmpData'	*/

static ST_INT sxaGetNextString (ST_VOID)
  {
ST_INT  nCount;
ST_INT  nIdx;
ST_CHAR c;

/* Copy the data from data buffer to temporary data buffer.		*/
/* Start at the current position, strip off learing delimiters, 	*/
/* accept characters until the next delimiter				*/
/*									*/
/* CF_TEXT:  Each line ends with a carriage return/linefeed combination.*/
/*	     A null character signals the end of the data.		*/
  nCount = 0;
  nIdx = nDataIdx;
  while (nStrLen > 0)
    {
    nStrLen--;
    c = sxaTextWorkBuf[nIdx++];
    if (c == 0x00 || c == 0x0d)
      {
      break;	/* This is the end of this component of the string	*/
      }

    sTmpData[nCount++] = c;
    }

  while (nStrLen > 0)
    {
    c = sxaTextWorkBuf[nIdx];
    if (c != 0x00 && c != 0x0a )
      {
      break;	/* This is strips out the linefeed			*/
      }
    nIdx++;
    nStrLen--;
    }

  nDataIdx = nIdx;
  sTmpData[nCount] = 0x00;
  return (SD_SUCCESS);
  }


/************************************************************************/
/*			sxaTextToLoc					*/
/************************************************************************/
/* This is the main entry point for Text->LOCAL data conversion for	*/

ST_RET sxaTextToLoc (ST_CHAR *pText, RUNTIME_TYPE *rt, 
		      ST_INT numRt, ST_VOID *dataBuf)
  {
ST_CHAR tempDataBuf[TEMP_DATA_BUF_SIZE];
 
  /* Make a global temporary buffer available (easier than calloc..)	*/
  sTmpData = tempDataBuf;

  nStrLen = 0;
  nDataIdx = 0;	     

  /* Get copy of data to work on from the data passed			*/
  strcpy (sxaTextWorkBuf, pText);
  nStrLen = strlen (sxaTextWorkBuf);

  if (sxd_process_arb_data (dataBuf, rt, numRt, NULL, 
			         &sxaTextToLocTbl, NULL) != SD_SUCCESS)
    {
    return (SD_FAILURE);
    }

  /* Check to be sure none of the data functions had problems		*/
  if (textDataErrorDetected == SD_TRUE)
    return (SD_FAILURE);

  return (SD_SUCCESS);
  }

/************************************************************************/
/* leftTrim:  remove leading spaces from text string			*/
/************************************************************************/

static ST_VOID leftTrim (ST_CHAR *pString)
  {
ST_CHAR outData[TEMP_DATA_BUF_SIZE];
ST_INT len, startPos=0, i=0;

  len = (strlen (pString));
  if (!len)
    return;

  strcpy (outData, pString);
  while (i<len && outData[i] == ' ')
    {
    startPos++;
    i++;
    }

  strcpy (pString, &outData[startPos]);
  }

/************************************************************************/
/************************************************************************/
/*			sxaCheckIntString				*/
/************************************************************************/
/* Verify that this is valid integer data				*/

static ST_INT sxaCheckIntString (ST_CHAR *pC)
  {
ST_INT slen;
ST_INT i;

  slen = strlen (pC);

/* Make sure there are some characers to look at			*/
  if (!slen)
    return (SD_FAILURE);

/* Look at each character in the string and verify it is valid		*/
  for (i = 0; i < slen; ++i) 
    {
    if (isdigit(pC[i]))
      continue;
    if (i == 0  && (pC[i] == '-'))
      continue;

    return (SD_FAILURE);
    }
  return (SD_SUCCESS);
  }


/************************************************************************/
/*			sxaCheckUintString				*/
/************************************************************************/
/* Verify that this is valid unsigned integer data			*/

static ST_INT sxaCheckUintString (ST_CHAR *pC)
  {
ST_INT slen;
ST_INT i;

  slen = strlen (pC);

/* Make sure there are some characters to look at			*/
  if (!slen)
    return (SD_FAILURE);

/* Look at each character in the string and verify it is valid		*/
  for (i = 0; i < slen; ++i) 
    {
    if (isdigit(pC[i]))
      continue;

    return (SD_FAILURE);
    }
  return (SD_SUCCESS);
  }


/************************************************************************/
/*			sxaCheckFloatString				*/
/************************************************************************/
/* Verify that this is valid floating point data			*/

static ST_INT sxaCheckFloatString (ST_CHAR *pC)
  {
ST_INT slen;
ST_INT i;

  slen = strlen (pC);

/* Make sure there are some characers to look at			*/
  if (!slen)
    return (SD_FAILURE);

/* Look at each character in the string and verify it is valid		*/
  for (i = 0; i < slen; ++i) 
    {
    if (isdigit(pC[i]))
      continue;

    if (pC[i] == 'e' ||
        pC[i] == 'E' ||
        pC[i] == '+' ||
        pC[i] == '-' ||
        pC[i] == '.')
      {
      continue;
      }
    return (SD_FAILURE);
    }
  return (SD_SUCCESS);
  }


/************************************************************************/
/*			sxaCheckOctetString				*/
/************************************************************************/
/* Verify that this is valid octet string data				*/

static ST_VOID SkipWhiteSpace (ST_CHAR **p)
  {
ST_CHAR *r;

  r = *p;

  while (isspace (*r) && *r != '\0')
    r++;

  *p = r;
  }


static ST_INT sxaCheckOctetString (ST_CHAR *pC, ST_CHAR *pOutData, ST_INT *pOutLen)
  {
ST_CHAR *p = pC;
ST_BOOLEAN done = SD_FALSE;
ST_INT i = 0;
ST_INT nibble = 1;		/* init to error case				*/
ST_INT digit;

  SkipWhiteSpace (&p);	/* skip white space after delimiter		*/

  while (!done)
    {
    if (*p == '\0')
      done = SD_TRUE;
    else
      {
      if (!isxdigit (*p))		/* bad number			*/
        return (SD_FAILURE);

      i = 0;
      nibble = 0;
      while (isxdigit (*p))		/* while hex digits		*/
	{
	if (i > 2000)
	  return (SD_FAILURE);		/* length too long		*/
	digit = *p++;			/* separate nibbles		*/
	digit = isdigit (digit) ? digit - '0' : 10 + (toupper (digit) - 'A'); 
	if (nibble)
	  {
	  nibble = 0;
					/* set low byte			*/
	  pOutData[i] = (pOutData[i] | (ST_CHAR) digit);
	  i++;
          SkipWhiteSpace (&p);
	  }
	else
	  {
	  nibble = 1;
	  pOutData[i] = (ST_CHAR) digit << 4;	/* set high byte*/
	  }
	}
      }
    }

  /* set data length */
  if (nibble == 0)
    *pOutLen = i;
  else
    return (SD_FAILURE);

  return (SD_SUCCESS);
  }


/************************************************************************/
/*			sxaCheckBitString				*/
/************************************************************************/
/* Verify that this is valid bitstring data				*/

static ST_INT sxaCheckBitString (ST_CHAR *pC, ST_CHAR *pOutData, ST_INT *pOutLen)
  {
ST_CHAR *p = pC;
ST_INT i, j;
ST_UCHAR mask;

  i = 0;
  j = 0;
  mask = 0x80;
  while (*p != '\0')
    {

    switch (*p)
      {
      case '0':
        pOutData[i] &= ~mask;
      break;

      case '1':
        pOutData[i] |= mask;
      break;

      default:
        return (SD_FAILURE);
      break;
      }

    j++;		/* check next bit				*/
    mask >>= 1;

    if (j == 8)
      {
      i++;		/* do next byte					*/
      j = 0;
      mask = 0x80;
      }

    p++;
    }

  if (j > 0) 
    i++;
  *pOutLen = i;

  return (SD_SUCCESS);
  }
