/************************************************************************/
/*   (c) Copyright Systems Integration Specialists Company, Inc.,       */
/*              1996 - 2004 All Rights Reserved                         */
/*									*/
/* PRODUCT(S)  : Marben Stack						*/
/*									*/
/* MODULE DESCRIPTION : 						*/
/*									*/
/* GLOBAL FUNCTIONS DEFINED IN THIS MODULE :				*/
/*	NONE								*/
/*									*/
/* MODIFICATION LOG :							*/
/*  Date     Who   Rev			Comments			*/
/* --------  ---  ------   -------------------------------------------	*/
/* 11/08/04  EJV    35     ProcessReadBlock: log error and continue if	*/
/*			     incorrect frame len received.		*/
/* 11/04/04  EJV    34     ethsapon: add more info in log - open osillc	*/
/* 06/10/04  EJV    33     Corr log to catch ReadPackets != MaxReadOut	*/
/* 02/13/04  EJV    32     Chg log to catch ReadPackets != MaxReadOut	*/
/*			     OSILLC & OSILL2 registry parameters.	*/
/* 11/18/03  JRB    31     Pass NULL as 7th arg to DeviceIoControl,	*/
/*			   avoids risks of data corruption on Win 98	*/
/*			   if data written AFTER DeviceIo.. returns.	*/
/* 08/12/02  DSF    30	   Changed the criteria for out of sequence 	*/
/*			   frames					*/
/* 01/17/02  DSF    29     Added QueryMediumType ()			*/
/* 01/16/02  JRB    28     Add "driver not found" MessageBox.		*/
/* 12/10/01  EJV    27     llcsetup: Added some more info to MessageBox.*/
/* 11/08/01  DSF    26     Free pWriteEvents only if it's been allocated*/
/* 03/27/01  DSF    25     For NT/2000, build a list of useable drivers	*/
/*			   and use those instead of the names passed to	*/
/*			   ethsapon					*/
/* 10/26/00  JRB    24     Free pWriteEvents in ethsapoff		*/
/* 07/25/00  JRB    23     Lint cleanup & fix slog macro.		*/ 
/* 05/01/00  JRB    22     Use macros for slog; disable if Lite & !DEBUG*/
/* 04/05/00  JRB    21     Added #ifdef MMS_LITE for MMS-EASE Lite.	*/
/*			   Removed unused code.				*/
/* 09/10/99  DSF    20     Don't put up Message Boxes if bOsiRequired 	*/
/*			   is false					*/
/* 04/01/99  DSF    19     Win98 port					*/
/* 09/13/98  DSF    18     Driver events are now manual reset		*/
/* 06/02/98  DSF    17     Provide for blocking receive mode		*/
/* 05/19/98  DSF    16     Check for bogus frame length			*/
/* 05/01/98  DSF    15     Use Completion Routines for NT		*/
/* 04/21/98  DSF    14     Discard non-OSI frames			*/
/* 04/13/98  DSF    13     Added support for pacing			*/
/* 01/26/98  DSF    12     Old NT Driver no longer supported		*/
/* 11/19/97  DSF    11     Better messages in Message Boxes		*/
/* 06/12/97  DSF    10     Added Slogging				*/
/*			   Added stats					*/
/* 02/05/97  DSF    09     Added a check for valid LLC frame length in	*/
/*			   ethin ()					*/
/* 09/17/96  DSF    08     Allow for up to 4 Physical Addresses		*/
/* 09/10/96  DSF    07     Allow passing ESH's up			*/
/* 09/09/96  DSF    06     Handle multiple subnets			*/
/* 09/05/96  DSF    05     Handle STATUS_PENDING for Win95		*/
/* 08/14/96  DSF    04     Added Completion Event for 95		*/
/* 08/06/96  DSF    03     Added handling of ERROR_IO_PENDING		*/
/* 07/22/96  DSF    02     Better logging				*/
/* 04/04/96  DSF    01     Initial Release				*/
/*									*/
/************************************************************************/

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0400
#endif

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(MMS_LITE)
#include "ethsub.h"	/* definitions modified for Lite	*/
#else	/* !MMS_LITE	*/
/****************************************************************/
/*                General OSIAM_C include files                 */
#include "genupdef"          /* GENeral User-Provider DEFine    */
#include "genupcon"          /* GENeral User-Provider CONstants */
#include "genuptyp"          /* GENeral User-Provider TYPes     */
#include "genuptyc"          /* GENeral User-Provider Commands  */
#include "genupmac"          /* GENeral User-Provider MACros    */

#include "e2iprdef"
#include "e2iprtyp"	     /* ES-IS Provider TYPes		*/
/*                                                              */
/****************************************************************/

/****************************************************************/
/*             PORTING KIT include files                        */
/*                                                              */
#include "pktupcon"          /* Porting Kit User-Prov CONstants */
#include "pktupdef"
#include "pktuptyp"          /* Porting Kit User-Provider TYPes */
#include "pktprctx"          /* Porting Kit Provider Context    */
#include "pktprmac"          /* Porting Kit Provider Macros     */
#include "llcprctx"    	     /* LLC Provider contexts     	*/

/****************************************************************/
/*		Include files required to interface with	*/
/*		OSI LLC NDIS Ethernet Driver			*/
/*                                                              */
/****************************************************************/

#include "conpack.h"
#include "osillc.h"

#include "llcupcon"		/* LLC User/Provider CONstants	*/
#include "llcuptyp"		/* LLC User/Provider TYPes	*/
#include "clnupint"		/* CLNp User/Provider INTeractions */
#include "clnupins"		/* CLNp User/Provider INteration Structures */

#include "glbtypes.h"
#include "slog.h"
#include "stime.h"

/*                                                              */
/****************************************************************/

/****************************************************************/
/*                 General OSIAM_C variables                    */
/*                                                              */
extern intcbTp  GIP ;        /* General Interaction Pointer     */
extern chcbTp   GCP ;        /* General Channel Pointer         */
extern gcbT     GCB ;        /* General Control Block           */
extern bufferTp GBP ;        /* General Buffer Pointer          */
extern lecbTp   GLP ;        /* General Layer Pointer           */
extern STp      LPDUP ;      /* Logical PDU Pointer             */
extern llcxcbTp GCCP ;       /* General Current Context Pointer */
extern llcxcbTp GDCP ;       /* General Default Context Pointer */
extern int      GSAP ;       /* General SAP                     */
extern sapentTp saptable[] ; /* Array of SAP table pointer      */
extern int      sapnb ;      /* Number of defined SAPs          */
extern STTenT ST_table[] ;   /* Subnet Type Descriptor Table	*/
/*                                                              */
/****************************************************************/

/****************************************************************/
/*                 General OSIAM_C functions                    */
/*                                                              */
extern llcxcbTp osigxcb();   /* Get context                     */
extern chcbTp   getchcb();   /* Get channel                     */
extern llcxcbTp osilxcb();   /* Locate context                  */
/*                                                              */
/****************************************************************/

/****************************************************************/
/*              Global PORTING KIT variables                    */
/*                                                              */
extern llcxcbTp HCCP ;       /* Register context pointer        */
/*                                                              */
/****************************************************************/
#endif	/* !MMS_LITE	*/

/****************************************************************/
/*              Global LLC AM variables                    	*/
/*                                                              */
extern int llc_trace_level;	/* for frame tracing		*/
extern unsigned char macaddr1[];		/* for display			*/
extern unsigned char macaddr2[];		/* for display			*/
extern unsigned char macaddr3[];		/* for display			*/
extern unsigned char macaddr4[];		/* for display			*/
extern BOOL bServiceControl;
extern BOOL bUseOldDriver;
extern BOOL bNT;
extern BOOL bOsiRequired;
extern DWORD Priority;
extern int MaxWriteOut;
extern int MaxReadOut;
extern int FramesPerBlock;
extern int ReceptionMode;
extern int DriverID;

int NumWriteOut;


/*                                                              */
/****************************************************************/
HANDLE 		hIoEvent;

/****************************************************************/
/*              LLC ETH AM Driver Management functions          */
/*                                                              */
/****************************************************************/
/*
*/

static intcbTp NIP;
static unsigned long msgXmitOk = 0;
static unsigned long msgRcvOk = 0;
static unsigned long msgXmitError = 0;
static unsigned long msgRcvError = 0;
static unsigned long msgRcvUnknown = 0;

static X aes[7] = {0x06, 0x09, 0x00, 0x2b, 0x00, 0x00, 0x04};
static X ais[7] = {0x06, 0x09, 0x00, 0x2b, 0x00, 0x00, 0x05};


CRITICAL_SECTION csOsiList;   /* Critical Section object for OSI Event List */
HANDLE hLlcEvent;
void osifreeevt (osievtTp evt);
osievtTp osiallocevt ();
void osiputevt (osievtTp evt);
osievtTp osigetevt ();

osievtTp osiEvtListHead = NULL;
osievtTp osiEvtListTail = NULL;	/* list pointers	*/

DWORD QueryPacket(HANDLE hDriver, ULONG ioctl, BYTE* inBuffer, DWORD cbIn, 
				  BYTE* outBuffer, DWORD cbOut);
BOOL QueryOid(HANDLE hDriver, ULONG ulOid, PBYTE pBuffer, ULONG ulLength);
BOOL SetOid(HANDLE hDriver, ULONG ulOid, PBYTE pBuffer, ULONG ulLength);
void QueryMacName(HANDLE hDriver, PBYTE pMacName, DWORD dwLength);
BOOL QueryMediaType(HANDLE hDriver);
BOOL IoctlRequest (HANDLE hDriver, ULONG ioctl, BYTE* inBuffer, DWORD cbIn, 
		   BYTE* outBuffer, DWORD cbOut, DWORD* pcbRet);
int GetBindInfo(int binding);

void PostReads ();
void OsiReadThread (LPDWORD lpdwParam);
void WriteMonitorThread (LPDWORD lpdwParam);

void CALLBACK WriteCompletion (DWORD error, DWORD length, OVERLAPPED *ovlp);
void CALLBACK ReadCompletion (DWORD error, DWORD length, OVERLAPPED *ovlp);
void ProcessReadBlock (OVERLAPPED *ovlp, readT *readBlock);

/************************************************************************/
/* Simple logging macros.						*/
/************************************************************************/
#if defined(MMS_LITE) && (!defined(DEBUG_SISCO))
#define ETHLOG_0(a)
#define ETHLOG_1(a,b)
#define ETHLOG_2(a,b,c)
#define ETHLOG_3(a,b,c,d)
#define ETHLOG_H(a,b)
#else
#define ETHLOG_0(a)	{slog (sLogCtrl,7001, __FILE__,__LINE__,a);}
#define ETHLOG_1(a,b)	{slog (sLogCtrl,7001, __FILE__,__LINE__,a,b);}
#define ETHLOG_2(a,b,c)	{slog (sLogCtrl,7001, __FILE__,__LINE__,a,b,c);}
#define ETHLOG_3(a,b,c,d) {slog (sLogCtrl,7001, __FILE__,__LINE__,a,b,c,d);}
#define ETHLOG_H(a,b)	{slogHex (sLogCtrl, SLOG_CONT, __FILE__, __LINE__,a,b);}
#endif

/* Lite doesn't use ethin, ethdw. Has it's own version of ethdown.*/
#if !defined(MMS_LITE)
/** -------------------------------------------------- **
 **   This is the function called when an external     **
 **  event for AM 5 has been returned from the read    **
 **  G-mbx (pt_mb_ir())                                **
 **                                                    **
 **                                                    **
 ** -------------------------------------------------- **/
ethin ()
  {
intcbTp nip;
nudtaTp NIPP;
nudtaTp NIPP2;
osievtTp evt;
int lg;
int status;

  evt = osigetevt ();

  if (evt)
    {
    getintcb (nip);	/* get interaction CB */

    NIPP = (nudtaTp) (&(nip->intparm[0]));
    NIPP2 = (nudtaTp) (&(evt->nip.intparm[0]));

    nip->intevnt = evt->nip.intevnt;

    /* read MAC addresses from frame buffer */
    osicopy (&(NIPP2->nudtona[1]), &(NIPP->nudtona[1]), LLC_MAC_ADD_LEN);
    NIPP->nudtona[0] = LLC_MAC_ADD_LEN;
    osicopy (&(NIPP2->nudfrna[1]), &(NIPP->nudfrna[1]), LLC_MAC_ADD_LEN);
    NIPP->nudfrna[0] = LLC_MAC_ADD_LEN;

    NIPP->nudopt = NIPP2->nudopt;
    NIPP->nudloc = NIPP2->nudloc;

    nip->intbf1p = (STp) evt->nip.intbf1p;

    /* transfer interaction to kernel */
    osiyfer (nip, (evt->gccp)->locsap);
    osifreeevt (evt);

    return (1);
    }
  else
    return (0);
  }

/** -------------------------------------------------- **
 **   This is the function called when an interaction  **
 **  exits from a low interface sap with low AM to 5   **
 **  towards Low Interface .                           **
 **                                                    **
 **    GIP  points to outgoing interaction             **
 **    GDCP points to LI default ctx                   **
 **    GCCP points to ctx attched to channel (if any   **
 **         and if not an initial interaction)         **
 **    GCP  points to current channel (if cnx-orientd) **
 **    GLP  points to low interface lecb               **
 **    GSAP is the current sap number                  **
 **                                                    **
 **  Important notes:                                  **
 **   + It is the responsability of this AM to release **
 **     buffers GIP->intbf1p and GIP->intbf2p          **
 **   + GIP is released by caller unless called fct    **
 **     (llcdw()) resets GIP.                          **
 **                                                    **
 ** -------------------------------------------------- **/
ethdw()
{
short lg;
bufferTp osibuf, osibuf2;
nudtaTp NIPP;
X tmpbuf[LLC_MAX_LSDU];	/* receive buffer	*/

  /* Check if loop-back desired */
  if (osicomp (((nudtaTp) GIP->intparm)->nudtona, GCCP->macaddr))
    {
    osibuf = (bufferTp) GIP->intbf1p;
    while (osibuf)
      {
      getintcb (NIP);	/* get interaction CB */

      NIPP = (nudtaTp) (&(NIP->intparm[0]));

      NIP->intevnt = ENUDTID;	/* Network Unitdata Indication */

      NIPP->nudopt = (X) 0;		/* direct */

      /* set subnet value (hardcoded 0) */
      NIPP->nudloc = (0 << 8) + GCCP->locsap;

      /* TO and FROM addresses must be the same */
      osicopy (((nudtaTp) GIP->intparm)->nudtona, NIPP->nudtona, LLC_MAC_ADD_LEN + 1);
      osicopy (((nudtaTp) GIP->intparm)->nudtona, NIPP->nudfrna, LLC_MAC_ADD_LEN + 1);

      /* copy data from original buffer to OSIAM buffer */
      /* First read out of original buffer, then write into new buffer */

      lg = osibuf->bufulg;
      /* get an OSIAM buffer with right length */
      getbuf (osibuf2, lg);

      sreadbuf (osibuf, tmpbuf, lg);
      swritebuf (osibuf2, tmpbuf, lg);

      /* Update NIP */
      NIP->intbf1p = (STp) osibuf2;

      /* transfer interaction to kernel */
      osiyfer (NIP, GCCP->locsap);

      osibuf = osibuf->bufnxt;
      }

    return;
    }

  ethdown ();
}

ethdown ()
  {
int lg;
llc1Tp llc1adr;
frameTp llcframe;
OVERLAPPED *ovlp;
frameTp framep;
int status;
bufferTp osibuf, osibuf2;
nudtaTp NIPP;
int i;

 osibuf = (bufferTp) GIP->intbf1p;
 while (osibuf)
   {
   /* Block until there's room in the pipe */
   while (NumWriteOut >= MaxWriteOut)
     SleepEx (100, TRUE);

   // For NT, allocate required structures dynamically
   // For 95/98, find available structures
   if (bNT)
     {
     llcframe = (frameTp) calloc (1, sizeof (frameT));
     ovlp = (OVERLAPPED *) calloc (1, sizeof (OVERLAPPED));
     }
   else
     {
     for (i = 0; i < MaxWriteOut; i++)
       {
       if (!GCCP->pWriteEvents[i].inuse)
         break;
       }

     if (i == MaxWriteOut)
       {
       ETHLOG_0 ( 
             "No write buffers available");
       return;
       }

     // This block is available - use it
     GCCP->pWriteEvents[i].inuse = 1;

     llcframe = GCCP->pWriteEvents[i].framep;
     ovlp = GCCP->pWriteEvents[i].ovlp;
     memset (ovlp, 0, sizeof (OVERLAPPED));
     ovlp->hEvent = GCCP->pWriteEvents[i].hEvent;
     }

   framep = llcframe;
   llc1adr = (llc1Tp) framep->data;

   /* build LLC frame (header and data) */

   llc1adr->ssap = (X) LLC_ISO_SAP;
   llc1adr->dsap = (X) LLC_ISO_SAP;

   llc1adr->control = (X) LLC_UI;

   /* copy Network PDU */
   lg = ((bufferTp) osibuf)->bufulg;
   sreadbuf (osibuf, llc1adr->information, lg);

   /* now build MAC header */
   framep->length[0] = (X) (((lg + LLC_HEAD_LEN) & 0xff00) >> 8);
   framep->length[1] = (X) ((lg + LLC_HEAD_LEN) & 0x00ff);

   /* dest address found in interaction CB */
   lg = (short) (((nudtaTp) GIP->intparm)->nudtona[0]);
   osicopy (&((nudtaTp) GIP->intparm)->nudtona[1], framep->dstadr, lg);

   /* source address was discovered at initialization time */
   osicopy (&GCCP->macaddr[1], framep->srcadr, (int) GCCP->macaddr[0]);

   /* frame completed, write to Ethernet driver */
   /* make sure length is at least 60 octets (padding required) */
   lg = (((short) framep->length[0] << 8) | (short) framep->length[1])
         + MAC_HEAD_LEN;
   lg = lg < 60 ? 60 : lg;

   if (llc_trace_level & LLC_DEBUG_DOWN)
     {
     ETHLOG_0 ("LLC Frame sent:");
     ETHLOG_H (lg, framep);
     }

   if (bNT)
     {
     NumWriteOut++;
     ovlp->hEvent = (HANDLE) framep;
     if (WriteFileEx (GCCP->hFile, 
                      framep, lg, 
                      ovlp,
                      (LPOVERLAPPED_COMPLETION_ROUTINE) WriteCompletion) == FALSE)
       {
       status = GetLastError ();
       ETHLOG_1 ( 
             "WriteFileEx () failed, error = %d", status);
       msgXmitError++;
       NumWriteOut--;
       free (framep);
       free (ovlp);
       }
     else
       msgXmitOk++;
     }
   else
     {
     EnterCriticalSection (&csOsiList);
     NumWriteOut++;
     LeaveCriticalSection (&csOsiList);
     if (DeviceIoControl (GCCP->hFile, 
			  IOCTL_OSILLC_WRITE, 
                          framep, lg, NULL, 0, NULL, ovlp) == FALSE)
       {
       // Make sure return code is IO_PENDING
       status = GetLastError ();
       if (status != ERROR_IO_PENDING)
         {
         ETHLOG_1 ( 
               "DeviceIoControl () failed, error = %d", status);
         msgXmitError++;
         EnterCriticalSection (&csOsiList);
         NumWriteOut--;
         LeaveCriticalSection (&csOsiList);
	 }
       else
         msgXmitOk++;
       }
     else
       msgXmitOk++;
     }

   osibuf = osibuf->bufnxt;
   }
  }
#endif	/* !MMS_LITE */

/************************************************************************/
/*			WriteCompletion					*/
/* This function gets called when a write operation completes		*/
/************************************************************************/
void CALLBACK WriteCompletion (DWORD error, DWORD length, OVERLAPPED *ovlp)
  {

  NumWriteOut--;
  if (error)
    {
    ETHLOG_1 ( 
             "WriteCompletion: WriteFileEx () failed, error = %d", error);
    }

  free (ovlp->hEvent);	/* Frame buffer */
  free (ovlp);
  }

/**

 ** -------------------------------------------------- **
 **   AM #5 SPECIAL FUNCTIONS activation algorithm     **
 ** -------------------------------------------------- **
 **   command  : "VAR ENT 0 ON" or "START"             **
 **                                                    **
 **   calling                                          **
 **   sequence : for each dummy sap with liam == 5     **
 **                call llclopen();                    **
 **              for each normal sap with liam == 5    **
 **                call llclon();                      **
 ** -------------------------------------------------- **
 **   command  : "VAR ENT 0 OFF"  (soft shutdown)      **
 **                                                    **
 **   calling                                          **
 **   sequence : for each normal sap with liam == 5    **
 **                call llcloff(SNULL);                **
 **              for each dummy sap with liam == 5     **
 **                call llclclose();                   **
 **                                                    **
 ** -------------------------------------------------- **
 **   command  : "VAR ENT 0 FORCE" (immediate shutdown)**
 **                                                    **
 **   calling                                          **
 **   sequence : for each channel in sap with liam == 5 *
 **                call llclcan();                     **
 **              for each normal sap with liam == 5    **
 **                call llcloff(force);                **
 **              for each dummy sap with liam == 5     **
 **                call llclclose();                   **
 **                                                    **
 ** -------------------------------------------------- **/


/** -------------------------------------------------- **
 **   This is the function called to close Low         **
 **  Interface for each Low interface NORMAL SAP with  **
 **  low interface AM == 5                             **
 **    GSAP is the current sap number                  **
 **    GLP  points to low interface lecb               **
 **    GDCP points to LI default ctx                   **
 **                                                    **
 ** -------------------------------------------------- **/
void ethsapoff (void)
{
DWORD cbRet;
int j;

  if (GCCP->hFile != INVALID_HANDLE_VALUE)
    {
    if (!bNT)
      {
      // Unbind from the MAC Driver first
      IoctlRequest (GCCP->hFile, (ULONG)IOCTL_OSILLC_UNBIND,
	            "0000", 5,
		    NULL, 0, &cbRet);
      }
    CloseHandle (GCCP->hFile);  
    }

  GCCP->hFile = INVALID_HANDLE_VALUE;
  if (!bNT && GCCP->pWriteEvents)
    {
    for (j = 0; j < MaxWriteOut; j++)
      {
      free (GCCP->pWriteEvents[j].ovlp);
      free (GCCP->pWriteEvents[j].framep);
      }
    free (GCCP->pWriteEvents);
    }
}

/** -------------------------------------------------- **
 **   This is the function called to open  Low         **
 **  Interface for each Low interface NORMAL SAP with  **
 **  low interface AM == 5                             **
 **    GSAP is the current sap number                  **
 **    GLP  points to low interface lecb               **
 **    GDCP points to LI default ctx                   **
 **                                                    **
 ** -------------------------------------------------- **/
static int timesCalled;
static char drvList[16][32];
static int numDrivers;
extern int nSubnets;

void ethsapon (A drvname)
{
char name[100];
UINT mb_opts;
DWORD cbRet;
int binding;
char bindname[128];
HANDLE handle;
int i;

 timesCalled++;
 if (timesCalled > nSubnets)
   return;

 if (timesCalled == 1)
   {
   hIoEvent = CreateEvent (NULL, TRUE, FALSE, NULL);

#if !defined(MMS_LITE)
   hLlcEvent = CreateEvent (NULL, TRUE, FALSE, NULL);
   evntadd (LLCAM, hLlcEvent, GCCP);
#endif	/* !MMS_LITE	*/

   InitializeCriticalSection (&csOsiList);
   
   if (bNT)
     {
     /* Build a list of useable drivers */
     for (i = 0; i < 64; i++)
       {
       sprintf (name, "\\\\.\\osillc%d", i + 1);
       handle = CreateFile (name,
  		            GENERIC_READ | GENERIC_WRITE,
		            FILE_SHARE_READ | FILE_SHARE_WRITE,
		            NULL,
		            OPEN_EXISTING,
		            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED,
		            NULL);
       if (handle != INVALID_HANDLE_VALUE)
         {
	 /* Now check to see which media the driver supports */
	 if (QueryMediaType (handle))
	   strcpy (drvList[numDrivers++], name);
	 CloseHandle (handle);
	 if (numDrivers == 16)
	   break;
	 }
       }
     }
   }

 if (bNT)
   {
   if (bServiceControl)
     mb_opts = MB_OK | MB_ICONEXCLAMATION | MB_SERVICE_NOTIFICATION;
   else
     mb_opts = MB_OK | MB_ICONEXCLAMATION;

   if (numDrivers == 0  &&  GSAP == 1  &&  bOsiRequired)
     {
     MessageBox (NULL, 
                 "OSILLC driver not found.\nOSI support disabled.",
                 "OSI Stack Initialization Error", 
                 mb_opts);
     return;		/* something is seriously messed up */
     }

   /* Get the name of the appropriate driver */

   i = drvname[6] - '1';
   strcpy (name, drvList[i]);
   
   /* open Driver, initialize it, and prepare it for operations */
   GCCP->hFile = CreateFile (name,
  		             GENERIC_READ | GENERIC_WRITE,
		             FILE_SHARE_READ | FILE_SHARE_WRITE,
		             NULL,
		             OPEN_EXISTING,
		             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED,
		             NULL);
   if (GCCP->hFile == INVALID_HANDLE_VALUE)
     {
     char errmsg[200];
     sprintf (errmsg,"drvname='%s' mapped to '%s', driver open failed (errno=%d)", drvname, name, GetLastError());
     bmshdr (LLC_BMR_GENERIC, mSabnorm, LLCAM);
     osibxhdr ();
     osibcstr (LLC_BMR_INIT_FAILED, errmsg);
     osibflush ();
     if (GSAP == 1)
       {
       /* Check to see if OSI support is required */
       if (bOsiRequired)
         {
         MessageBox (NULL, 
                     "Could not open OSILLC Driver.\n"
		     "OSI support disabled.", 
                     "OSI Stack Initialization Error", 
             	     mb_opts);
         }
       }

     return;		/* something is seriously messed up */
     }
   }
 else
   {
   /* open VxD, initialize it, and prepare it for operations */
   GCCP->hFile = CreateFile ("\\\\.\\osillc98.vxd",
 			     0, 0,
		             NULL,
		             CREATE_NEW,
 		             FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OVERLAPPED,
		             NULL);
   if (GCCP->hFile == INVALID_HANDLE_VALUE)
     {
     bmshdr (LLC_BMR_GENERIC, mSabnorm, LLCAM);
     osibxhdr ();
     osibcstr (LLC_BMR_INIT_FAILED, "VxD Open failed");
     osibflush ();
     if (GSAP == 1)
       {
       /* Check to see if OSI support is required */
       if (bOsiRequired)
         {
         MessageBox (NULL, 
                     "Could not open OSILLC VxD.\n"
		     "OSI support disabled.", 
                     "OSILL2 Initialization Error", 
                     MB_OK | MB_ICONEXCLAMATION);
         }
       }

     return;		/* something is seriously messed up */
     }

   // Attempt to bind to the appropriate MAC driver
   if (DriverID == -1)
     {
     binding = GetBindInfo (timesCalled);
     if (binding == -1)
       {
       bmshdr (LLC_BMR_GENERIC, mSabnorm, LLCAM);
       osibxhdr ();
       osibcstr (LLC_BMR_INIT_FAILED, "VxD Bind failed");
       osibflush ();
       /* Check to see if OSI support is required */
       if (bOsiRequired)
         {
         MessageBox (NULL, 
                     "Could not find appropriate binding.\n",
                     "OSILL2 Initialization Error", 
                     MB_OK | MB_ICONEXCLAMATION);
         }

       CloseHandle (GCCP->hFile);  
       GCCP->hFile = INVALID_HANDLE_VALUE;

       return;
       }
     }
   else
     binding = DriverID;

   sprintf (bindname, "000%d", binding);
   if (!IoctlRequest(GCCP->hFile, (ULONG)IOCTL_OSILLC_BIND,
   	             bindname, 5, NULL, 0, &cbRet))
     {
     bmshdr (LLC_BMR_GENERIC, mSabnorm, LLCAM);
     osibxhdr ();
     osibcstr (LLC_BMR_INIT_FAILED, "VxD Bind failed");
     osibflush ();
     if (GSAP == 1)
       {
       /* Check to see if OSI support is required */
       if (bOsiRequired)
         {
         MessageBox (NULL, 
                     "Could not bind to MAC Driver.\n"
		     "OSI support disabled.", 
                     "OSILL2 Initialization Error", 
                     MB_OK | MB_ICONEXCLAMATION);
         }
       }

     CloseHandle (GCCP->hFile);  
     GCCP->hFile = INVALID_HANDLE_VALUE;

     return;
     }
   }

 GCCP->pWriteEvents = NULL;
 llcsetup ();
}


/************************************************************************/
/************************************************************************/
/* Special support functions that handle Ethernet Driver management	*/
/************************************************************************/
/************************************************************************/

/************************************************************************/
/* llcsetup								*/
/************************************************************************/

llcsetup ()
 {
UINT mb_opts;
char macaddr[LLC_MAC_ADD_LEN];
char multilist[2 * LLC_MAC_ADD_LEN];
LONG filter;
HANDLE hThread;
DWORD dwThreadId;
int i;

  if (bServiceControl)
    mb_opts = MB_OK | MB_ICONEXCLAMATION | MB_SERVICE_NOTIFICATION;
  else
    mb_opts = MB_OK | MB_ICONEXCLAMATION;

 /* Discover the hardware address */
 if (QueryOid (GCCP->hFile, OID_802_3_CURRENT_ADDRESS, 
               macaddr, LLC_MAC_ADD_LEN) == FALSE)
   {
   /* Check to see if OSI support is required */
   if (bOsiRequired)
     {
     MessageBox (NULL, 
                 "GetCurrentAddress failed.\n"
	         "Make sure OSI LLC Protocol Driver V2.00 or later is installed.\n"
		 "For multiple adapters in the system you may need to configure specific adapter to be used.",
                 "OSI Stack Initialization Error", 
                 mb_opts);
     }
   bmshdr (LLC_BMR_GENERIC, mSabnorm, LLCAM);
   osibxhdr ();
   osibcstr (LLC_BMR_INIT_FAILED, "GetCurrentAddress failed");
   osibflush ();

   ethsapoff ();
   return (-1);
   }

 /* Save the local address for future use */
#if defined(MMS_LITE)
 memcpy (clnp_param.loc_mac, macaddr, LLC_MAC_ADD_LEN);
#else	/* !defined(MMS_LITE)	*/
 osicopy(macaddr, &GCCP->macaddr[1], LLC_MAC_ADD_LEN);
 GCCP->macaddr[0] = (X) LLC_MAC_ADD_LEN;

 switch (GSAP)
   {
   case 1:
     osicopy(macaddr, &macaddr1[1], LLC_MAC_ADD_LEN);
     macaddr1[0] = (X) LLC_MAC_ADD_LEN;
   break;

   case 4:
     osicopy(macaddr, &macaddr2[1], LLC_MAC_ADD_LEN);
     macaddr2[0] = (X) LLC_MAC_ADD_LEN;
   break;

   case 7:
     osicopy(macaddr, &macaddr3[1], LLC_MAC_ADD_LEN);
     macaddr3[0] = (X) LLC_MAC_ADD_LEN;
   break;

   case 10:
     osicopy(macaddr, &macaddr4[1], LLC_MAC_ADD_LEN);
     macaddr4[0] = (X) LLC_MAC_ADD_LEN;
   break;
   }
#endif	/* !defined(MMS_LITE)	*/


 /* Add ES and IS Multicast */
 multilist[0] = 0x09;
 multilist[1] = 0x00;
 multilist[2] = 0x2B;
 multilist[3] = 0x00;
 multilist[4] = 0x00;
 multilist[5] = 0x04;
 multilist[6] = 0x09;
 multilist[7] = 0x00;
 multilist[8] = 0x2B;
 multilist[9] = 0x00;
 multilist[10] = 0x00;
 multilist[11] = 0x05;

 if (SetOid (GCCP->hFile, OID_802_3_MULTICAST_LIST,
             multilist, 2 * LLC_MAC_ADD_LEN) == FALSE)
   {
   /* Check to see if OSI support is required */
   if (bOsiRequired)
     {
     MessageBox (NULL, 
                 "SetMulticast failed.\n"
	         "Make sure OSI LLC Protocol Driver V2.00 or later "
	         "is installed.", 
                 "OSI Stack Initialization Error", 
                 mb_opts);
     }
   bmshdr (LLC_BMR_GENERIC, mSabnorm, LLCAM);
   osibxhdr ();
   osibcstr (LLC_BMR_INIT_FAILED, "SetMulticast failed");
   osibflush ();

   ethsapoff ();
   return (-1);
   }

 filter = NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_MULTICAST;
 if (SetOid (GCCP->hFile, OID_GEN_CURRENT_PACKET_FILTER, 
            (PBYTE)&filter, sizeof(DWORD)) == FALSE)
   {
   /* Check to see if OSI support is required */
   if (bOsiRequired)
     {
     MessageBox (NULL, 
                 "SetFilter () failed"
	         "Make sure OSI LLC Protocol Driver V2.00 or later "
	         "is installed.", 
                 "OSI Stack Initialization Error", 
                 mb_opts);
     }
   bmshdr (LLC_BMR_GENERIC, mSabnorm, LLCAM);
   osibxhdr ();
   osibcstr (LLC_BMR_INIT_FAILED, "SetFilter failed");
   osibflush ();

   CloseHandle (GCCP->hFile);
   GCCP->hFile = INVALID_HANDLE_VALUE;
   return (-1);
   }

 // For 95/98, create write event objects and spawn a thread
 // to monitor them
 if (!bNT)
   {
   // Restrict number of oustanding write reqs to max.
   // number of objects you can wait on
   if (MaxWriteOut > MAXIMUM_WAIT_OBJECTS)
     MaxWriteOut = MAXIMUM_WAIT_OBJECTS;

   GCCP->pWriteEvents = calloc (MaxWriteOut, sizeof (readT));
   for (i = 0; i < MaxWriteOut; i++)
     {
     GCCP->pWriteEvents[i].inuse = 0;
     GCCP->pWriteEvents[i].hEvent = CreateEvent (NULL, TRUE, FALSE, NULL);
     GCCP->pWriteEvents[i].ovlp = malloc (sizeof (OVERLAPPED));
     GCCP->pWriteEvents[i].framep = malloc (sizeof (frameT));
     GCCP->pWriteEvents[i].gccp = GCCP;
     }

   hThread = CreateThread (NULL, 0, 
 			   (LPTHREAD_START_ROUTINE) WriteMonitorThread,
			   GCCP, 0, &dwThreadId) ;
   }

 if (bNT && ReceptionMode == 0)
   {
   PostReads ();
   }
 else
   {
   hThread = CreateThread (NULL, 0, 
 			   (LPTHREAD_START_ROUTINE) OsiReadThread,
			   GCCP, 0, &dwThreadId) ;
   }

 return (0);
 }   
   

/************************************************************************/
/* PostReads								*/
/************************************************************************/

void PostReads ()
  {
OVERLAPPED *ovlp;
int result;
DWORD dwErrorCode;
readT	*readBlock;
OSILLC_PACKET_BLOCK	*PacketBlock;
int i;

  for (i = 0; i < MaxReadOut; i++)
    {
    if (bNT)
      {
      PacketBlock = (OSILLC_PACKET_BLOCK *) calloc (FramesPerBlock, 
    					      sizeof (OSILLC_PACKET_BLOCK));
      PacketBlock->NumberOfPackets = FramesPerBlock;

      readBlock = (readT *) calloc (1, sizeof (readT));
      readBlock->pb = PacketBlock;
      readBlock->gccp = GCCP;

      ovlp = (OVERLAPPED *) calloc (1, sizeof (OVERLAPPED));
      ovlp->hEvent = (HANDLE) readBlock;

      result = ReadFileEx (GCCP->hFile, PacketBlock, 
    		           FramesPerBlock * sizeof (OSILLC_PACKET_BLOCK), 
                           ovlp,
		           (LPOVERLAPPED_COMPLETION_ROUTINE) ReadCompletion);
      if (!result)
        {
        dwErrorCode = GetLastError();

        ETHLOG_3 ( 
              "ReadFileEx () failed, error = %d (MaxReadOut=%d, i=%d) \n"
              "\\My Computer\\HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\OSILLC\\Parameters\\ReadPackets and \n"
              "\\My Computer\\HKEY_LOCAL_MACHINE\\Software\\SISCO\\Osill2\\CurrentVersion\\Parameters\\MaxReadOut \n"
              "parameters should be the same.",
                 dwErrorCode, MaxReadOut, i);

        free (PacketBlock);
        free (ovlp);
        break;
	}
      }
    else
      {
      memset (GCCP->pReadEvents[i].ovlp, 0, sizeof (OVERLAPPED));
      GCCP->pReadEvents[i].ovlp->hEvent = GCCP->pReadEvents[i].hEvent;
      result = DeviceIoControl (GCCP->hFile, 
                                IOCTL_OSILLC_READ, 
				GCCP->pReadEvents[i].pb, 
    		                sizeof (OSILLC_PACKET_BLOCK),
				GCCP->pReadEvents[i].pb, 
    		                sizeof (OSILLC_PACKET_BLOCK),
				NULL, 
				GCCP->pReadEvents[i].ovlp);
      if (!result)
        {
        dwErrorCode = GetLastError();

	if (dwErrorCode != ERROR_IO_PENDING)
	  {
          ETHLOG_1 ( 
                "DeviceIoControl () failed, error = %d", dwErrorCode);
	  }
	}
      }
    }
  }


/************************************************************************/
/* ReadCompletion							*/
/************************************************************************/

void CALLBACK ReadCompletion (DWORD error, DWORD length, OVERLAPPED *ovlp)
  {
int i;
readT *readBlock;
OSILLC_PACKET_BLOCK *PacketBlock;
llcxcbTp gccp;
int result;

  readBlock = (readT *) ovlp->hEvent;
  PacketBlock = (OSILLC_PACKET_BLOCK *) readBlock->pb;
  gccp = readBlock->gccp;

  if (error)
    {
    ETHLOG_1 ( 
          "ReadFileEx () failed, error = %d", error);
    msgRcvError++;

    if (gccp->hFile != INVALID_HANDLE_VALUE)
      {
      result = ReadFileEx (gccp->hFile, PacketBlock, 
    		           FramesPerBlock * sizeof (OSILLC_PACKET_BLOCK), 
                           ovlp,
		           (LPOVERLAPPED_COMPLETION_ROUTINE) ReadCompletion);
      if (!result)
        {
        error = GetLastError();

        ETHLOG_1 ( 
              "ReadFileEx () failed, error = %d", error);

        free (PacketBlock);
        free (readBlock);
        free (ovlp);
        }
      }
    }
  else    
    {
    /* Check to see if this is the sequence number we expect */
    if (PacketBlock->SeqNumber > gccp->seq)
      {
      ETHLOG_2 ( 
            "Frame received out of sequence (E=%d R=%d)", 
            gccp->seq, PacketBlock->SeqNumber);
      /* got one out of sequence, set it aside */
      /* and deal with it later */
      for (i = 0; i < 10; i++)
        {
	if (gccp->readlst[i] == NULL)
	  break;
	}

      if (i < 10)
	gccp->readlst[i] = ovlp;
      else
        {
        ETHLOG_2 ( 
              "Received 10 frames out of sequence (E=%d R=%d)", 
	      gccp->seq, PacketBlock->SeqNumber);
	}

      return;
      }

    ProcessReadBlock (ovlp, NULL);

    /* Check to see if we previously got a block out of sequence */
    for (i = 0; i < 10; i++)
      {
      if (gccp->readlst[i] == NULL)
        break;

      ProcessReadBlock ((OVERLAPPED *) gccp->readlst[i], NULL);
      gccp->readlst[i] = NULL;
      }
    }
  }



#if !defined(MMS_LITE)	/* Lite has it's own version.	*/
/************************************************************************/
/* ProcessReadBlock							*/
/************************************************************************/

void ProcessReadBlock (OVERLAPPED *ovlp, readT *readBlock)
  {
BYTE frame[LLC_MAX_LSDU];
frameTp llcframep;
llc1Tp llc1adr;
bufferTp osibuf;
nudtaTp NIPP;
int llc_lg, llcframelen;
int i, lg;
osievtTp evt;
OSILLC_PACKET_BLOCK *PacketBlock;
llcxcbTp gccp;
int result;
DWORD error;
DWORD cbRet;

  // For NT, readBlock parameter is ignored
  if (bNT)
    readBlock = (readT *) ovlp->hEvent;
  PacketBlock = (OSILLC_PACKET_BLOCK *) readBlock->pb;
  gccp = readBlock->gccp;

#if 0
ETHLOG_2 ( 
      "Process Frame: Seq=%d NumPackets=%d", 
      PacketBlock->SeqNumber, PacketBlock->NumberOfPackets);
#endif

  /* Calculate next expected sequence number */
  gccp->seq = PacketBlock->SeqNumber + 1;

  for (i = 0; i < PacketBlock->NumberOfPackets; i++)
    {
    llcframep = (frameTp) PacketBlock->PacketData[i].Data;
    llcframelen = (frameTp) PacketBlock->PacketData[i].Length;

    if (llcframep->data[0] != 0xFE || llcframep->data[1] != 0xFE)
      continue;

    /* get an OSIAM buffer with right length */
    llc_lg = (((short) llcframep->length[0] << 8) | (short) llcframep->length[1]);
    if (llc_lg + 14 > llcframelen)
      {
      /* did not received the whole frame length */
      ETHLOG_2 ("Received partial frame len=%d, expected LLC len=%d+14. Discarding frame...retransmission expected",
        llcframelen, llc_lg);
      msgRcvError++;
      continue;
      }
    lg = llc_lg - LLC_HEAD_LEN;

    if (lg > (LLC_MAX_LSDU - LLC_MAC_ADD_LEN))
      {
      /* too large frame received */
      ETHLOG_2 ("Received too large frame LLC len=%d (expecting <= %d bytes)). Discarding frame...retransmission expected",
        lg, (LLC_MAX_LSDU - LLC_MAC_ADD_LEN));
      msgRcvError++;
      continue;
      }

    if (llc_trace_level & LLC_DEBUG_UP)
      {
      ETHLOG_2 ("LLC Frame received (%d, %d):", PacketBlock->SeqNumber, i);
      ETHLOG_H (lg + LLC_HEAD_LEN + MAC_HEAD_LEN, llcframep);
      }

    evt = osiallocevt ();

    NIPP = (nudtaTp) (&(evt->nip.intparm[0]));

    evt->nip.intevnt = ENUDTID;	/* Network Unitdata Indication */

    /* read MAC addresses from frame buffer */
    osicopy (llcframep->srcadr, &(NIPP->nudtona[1]), LLC_MAC_ADD_LEN);
    NIPP->nudtona[0] = LLC_MAC_ADD_LEN;
    osicopy (llcframep->dstadr, &(NIPP->nudfrna[1]), LLC_MAC_ADD_LEN);
    NIPP->nudfrna[0] = LLC_MAC_ADD_LEN;

    /* determine if frame is destined for ALL_ISN */
    if (osicomp (NIPP->nudfrna, ais))
      {
      NIPP->nudopt = (X) 0x40;		/* ALL_ISN */
      }
    else
      {
      /* determine if frame is destined for ALL_ESN */
      if (osicomp (NIPP->nudfrna, aes))
        NIPP->nudopt = (X) 0x80;		/* ALL_ESN */
      else
        {
        /* make sure directed frame is for us */
        if (osicomp (NIPP->nudfrna, gccp->macaddr))
          NIPP->nudopt = (X) 0;		/* direct */
        else
          {
          msgRcvUnknown++;
          osifreeevt (evt);		/* somebody else's frame */
          continue;
          }
        }
      }

    /* set subnet value (hardcoded 0) */
    NIPP->nudloc = (0 << 8) + gccp->locsap;

    msgRcvOk++;

    getbuf (osibuf, lg);

    /* copy data from receive buffer to OSIAM buffer */
    llc1adr = (llc1Tp) llcframep->data;
    swritebuf (osibuf, (A) llc1adr->information, lg);
  
    /* Update NIP */
    evt->nip.intbf1p = (STp) osibuf;

    evt->gccp = gccp;
    osiputevt (evt);
    }

  if (gccp->hFile != INVALID_HANDLE_VALUE)
    {
    if (bNT)
      {
      PacketBlock->NumberOfPackets = FramesPerBlock;
      result = ReadFileEx (gccp->hFile, PacketBlock, 
    		           FramesPerBlock * sizeof (OSILLC_PACKET_BLOCK), 
                           ovlp,
		           (LPOVERLAPPED_COMPLETION_ROUTINE) ReadCompletion);
      if (!result)
        {
        error = GetLastError();

        ETHLOG_1 ("ReadFileEx () failed, error = %d", error);

        free (PacketBlock);
        free (readBlock);
        free (ovlp);
	}
      }
    else
      {
      memset (readBlock->ovlp, 0, sizeof (OVERLAPPED));
      readBlock->ovlp->hEvent = readBlock->hEvent;
      ((OSILLC_PACKET_BLOCK *) readBlock->pb)->NumberOfPackets = FramesPerBlock;
      result = DeviceIoControl (gccp->hFile, 
                                IOCTL_OSILLC_READ, 
				readBlock->pb, 
    		                sizeof (OSILLC_PACKET_BLOCK),
				readBlock->pb, 
    		                sizeof (OSILLC_PACKET_BLOCK),
				NULL, 
				readBlock->ovlp);
      if (!result)
        {
        error = GetLastError();

	if (error != ERROR_IO_PENDING)
	  {
          ETHLOG_1 ("DeviceIoControl () failed, error = %d", error);
	  }
	}
      }
    }
  }
#endif	/* !MMS_LITE */


/************************************************************************/
/* WriteMonirorThread							*/
/************************************************************************/

void WriteMonitorThread (LPDWORD lpdwParam)
  {
llcxcbTp gccp = (llcxcbTp) lpdwParam;
HANDLE *phWriteEvents;
DWORD result;
DWORD dwErrorCode;
int i;

  SetThreadPriority (GetCurrentThread (), Priority);

  phWriteEvents = (HANDLE *) calloc (MaxWriteOut, sizeof (HANDLE));
  for (i = 0; i < MaxWriteOut; i++)
    phWriteEvents[i] = gccp->pWriteEvents[i].hEvent;

  while (1)
    {
    result = WaitForMultipleObjects (MaxWriteOut, phWriteEvents, 
    				     FALSE, INFINITE);
    if (result == WAIT_FAILED)
      {
      dwErrorCode = GetLastError ();

      ETHLOG_1 ( 
            "WaitForMultipleObjects () failed, error = %d", dwErrorCode);

      continue;
      }

    i = result - WAIT_OBJECT_0;
#if 0
    result = GetOverlappedResult (gccp->hFile,
    				  gccp->pWriteEvents[i].ovlp,
				  &cbRet, TRUE);
#endif
    ResetEvent (phWriteEvents[i]);
    EnterCriticalSection (&csOsiList);
    gccp->pWriteEvents[i].inuse = 0;
    NumWriteOut--;
    LeaveCriticalSection (&csOsiList);

#if 0
    // Queue an APC to main thread to wake it up if sleeping
    if (!QueueUserAPC (WriteAPC, hMainThread, 0))
      {
      dwErrorCode = GetLastError ();

      ETHLOG_1 ( 
            "QueueUserAPC () failed, error = %d", dwErrorCode);
      }
#endif
    }
  }


#if !defined(MMS_LITE)	/* Lite has it's own version.	*/
/************************************************************************/
/* OsiReadThread							*/
/************************************************************************/

void OsiReadThread (LPDWORD lpdwParam)
  {
llcxcbTp gccp = (llcxcbTp) lpdwParam;
OVERLAPPED ovlp;
HANDLE hEvent;
int result;
DWORD cbRet;
DWORD dwErrorCode;
OSILLC_PACKET_BLOCK	*PacketBlock;
BYTE frame[LLC_MAX_LSDU];
frameTp llcframep;
llc1Tp llc1adr;
bufferTp osibuf;
nudtaTp NIPP;
int i, lg;
osievtTp evt;

  SetThreadPriority (GetCurrentThread (), Priority);

  hEvent = CreateEvent (NULL, TRUE, FALSE, NULL);

  PacketBlock = (OSILLC_PACKET_BLOCK *) calloc (FramesPerBlock, 
  					    sizeof (OSILLC_PACKET_BLOCK));

  while (gccp->hFile != INVALID_HANDLE_VALUE)
    {
    memset (&ovlp, '\0', sizeof (OVERLAPPED));
    ovlp.hEvent = hEvent;

    PacketBlock->NumberOfPackets = FramesPerBlock;
    if (bNT)
      {
      result = ReadFile (gccp->hFile, PacketBlock, 
    		         FramesPerBlock * sizeof (OSILLC_PACKET_BLOCK), 
                         &cbRet, &ovlp);
      }
    else
      {
      result = DeviceIoControl (gccp->hFile, 
                                IOCTL_OSILLC_READ, 
				PacketBlock, 
    		                sizeof (OSILLC_PACKET_BLOCK),
				PacketBlock, 
    		                sizeof (OSILLC_PACKET_BLOCK),
				NULL, 
				&ovlp);
      }

    if (!result)
      {
      dwErrorCode = GetLastError();

      if (dwErrorCode == ERROR_IO_PENDING)
        result = GetOverlappedResult (gccp->hFile, &ovlp, &cbRet, TRUE);
      }
  
    if (result == TRUE)
      {
      if (PacketBlock->SeqNumber != gccp->seq)
        {
        ETHLOG_2 ( 
              "Frame received out of sequence (E=%d R=%d)", 
              gccp->seq, PacketBlock->SeqNumber);
	}
      gccp->seq = PacketBlock->SeqNumber + 1;

      for (i = 0; i < PacketBlock->NumberOfPackets; i++)
        {
        llcframep = (frameTp) PacketBlock->PacketData[i].Data;

        /* get an OSIAM buffer with right length */
        lg = (((short) llcframep->length[0] << 8) | (short) llcframep->length[1])  
              - LLC_HEAD_LEN;

        if (llc_trace_level & LLC_DEBUG_UP)
          {
          ETHLOG_0 ( "LLC Frame received:");
          ETHLOG_H (
	           lg + LLC_HEAD_LEN + MAC_HEAD_LEN, llcframep);
	  }

        evt = osiallocevt ();

        NIPP = (nudtaTp) (&(evt->nip.intparm[0]));

        evt->nip.intevnt = ENUDTID;	/* Network Unitdata Indication */

        /* read MAC addresses from frame buffer */
        osicopy (llcframep->srcadr, &(NIPP->nudtona[1]), LLC_MAC_ADD_LEN);
        NIPP->nudtona[0] = LLC_MAC_ADD_LEN;
        osicopy (llcframep->dstadr, &(NIPP->nudfrna[1]), LLC_MAC_ADD_LEN);
        NIPP->nudfrna[0] = LLC_MAC_ADD_LEN;

        /* determine if frame is destined for ALL_ISN */
        if (osicomp (NIPP->nudfrna, ais))
          {
          NIPP->nudopt = (X) 0x40;		/* ALL_ISN */
          }
        else
          {
          /* determine if frame is destined for ALL_ESN */
          if (osicomp (NIPP->nudfrna, aes))
            NIPP->nudopt = (X) 0x80;		/* ALL_ESN */
          else
            {
            /* make sure directed frame is for us */
            if (osicomp (NIPP->nudfrna, gccp->macaddr))
              NIPP->nudopt = (X) 0;		/* direct */
            else
              {
              msgRcvUnknown++;
              osifreeevt (evt);		/* somebody else's frame */
	      continue;
	      }
            }
          }

        /* set subnet value (hardcoded 0) */
        NIPP->nudloc = (0 << 8) + gccp->locsap;

        if (lg > (LLC_MAX_LSDU - LLC_MAC_ADD_LEN))
          {
          msgRcvError++;
          osifreeevt (evt);		/* bogus frame */
	  continue;
          }

        msgRcvOk++;

        getbuf (osibuf, lg);

        /* copy data from receive buffer to OSIAM buffer */
        llc1adr = (llc1Tp) llcframep->data;
        swritebuf (osibuf, (A) llc1adr->information, lg);
    
        /* Update NIP */
        evt->nip.intbf1p = (STp) osibuf;

        evt->gccp = gccp;
        osiputevt (evt);
        }
      }
    else
      {
      dwErrorCode = GetLastError();

      ETHLOG_1 ( 
            "ReadFile () failed, error = %x", dwErrorCode);

      msgRcvError++;
      }
    }

  ExitThread (1);
  }
#endif	/* !MMS_LITE */

/************************************************************************/
/* QueryPacket								*/
/************************************************************************/

DWORD QueryPacket (HANDLE hDriver, ULONG ioctl, BYTE* inBuffer, DWORD cbIn, 
		   BYTE* outBuffer, DWORD cbOut)
  {
DWORD cbRet;
OVERLAPPED ovlp = {0,0,0,0,0};
   
  ovlp.hEvent = hIoEvent;
  
  if (!DeviceIoControl (hDriver, ioctl, inBuffer, cbIn, outBuffer, cbOut, NULL, &ovlp))
    {
    if (GetLastError() == ERROR_IO_PENDING)                         
      {
      //
      // DeviceIoControl call will have returned without completing
      // requested function. GetOverlappedResult at this point
      // should return ERROR_IO_INCOMPLETE if called w/ fWait=FALSE.
      //
      if ( !GetOverlappedResult(hDriver, &ovlp, &cbRet, FALSE))
        {
      	if (GetLastError() != ERROR_IO_INCOMPLETE)
	  return (FALSE);
        }

      // suspend this thread until the operation is completed by the driver
      GetOverlappedResult (hDriver, &ovlp, &cbRet, TRUE);
      }
    }

  return cbRet;
  }


/************************************************************************/
/* QueryOid								*/
/************************************************************************/

BOOL QueryOid(HANDLE hDriver, ULONG ulOid, PBYTE pBuffer, ULONG ulLength)
  {
DWORD cbIn = sizeof(OSILLC_OID_DATA) + ulLength;
DWORD cbRet, dwErrorCode;
BYTE QueryBuffer[100];
POSILLC_OID_DATA pOidData = (POSILLC_OID_DATA)QueryBuffer;
OVERLAPPED ovlp = {0,0,0,0,0};

  memset (pBuffer, 0, ulLength);

  pOidData->Oid    = ulOid;
  pOidData->Length = ulLength;

  ovlp.hEvent = hIoEvent;
  
  if (!DeviceIoControl (hDriver, (ULONG)IOCTL_OSILLC_QUERY_OID, pOidData, cbIn,
  			pOidData, cbIn, NULL, &ovlp))
    {
    dwErrorCode = GetLastError();
    if (dwErrorCode == ERROR_IO_PENDING)                         
      {
      //
      // DeviceIoControl call will have returned without completing
      // requested function. GetOverlappedResult at this point
      // should return ERROR_IO_INCOMPLETE if called w/ fWait=FALSE.
      //
      if ( !GetOverlappedResult(hDriver, &ovlp, &cbRet, FALSE))
        {
        dwErrorCode = GetLastError();
      	if (dwErrorCode != ERROR_IO_INCOMPLETE)
	  return (FALSE);
        }

      // suspend this thread until the operation is completed by the driver
      if (GetOverlappedResult (hDriver, &ovlp, &cbRet, TRUE))
      	memcpy (pBuffer, pOidData->Data, ulLength);
      }
    }

  return (cbRet > 0) ? TRUE : FALSE;
  }


/************************************************************************/
/* SetOid								*/
/************************************************************************/

BOOL SetOid(HANDLE hDriver, ULONG ulOid, PBYTE pBuffer, ULONG ulLength)
  {
DWORD cbIn = sizeof(OSILLC_OID_DATA) + ulLength;
DWORD cbRet, dwErrorCode;
BYTE SetBuffer[100];
POSILLC_OID_DATA pOidData = (POSILLC_OID_DATA)SetBuffer;
OVERLAPPED ovlp = {0,0,0,0,0};
   

  pOidData->Oid    = ulOid;
  pOidData->Length = ulLength;
  memcpy (pOidData->Data, pBuffer, ulLength);
  
  ovlp.hEvent = hIoEvent;
    
  if (!DeviceIoControl (hDriver, (ULONG)IOCTL_OSILLC_SET_OID, pOidData, cbIn,
			pOidData, cbIn, NULL, &ovlp))
    {
    dwErrorCode = GetLastError();
    if (dwErrorCode == ERROR_IO_PENDING)                         
      {
      //
      // DeviceIoControl call will have returned without completing
      // requested function. GetOverlappedResult at this point
      // should return ERROR_IO_INCOMPLETE if called w/ fWait=FALSE.
      //
      if (!GetOverlappedResult (hDriver, &ovlp, &cbRet, FALSE))
        {
        dwErrorCode = GetLastError();
      	if (dwErrorCode != ERROR_IO_INCOMPLETE)
	  return (FALSE);
        }

      // suspend this thread until the operation is completed by the driver
      GetOverlappedResult(hDriver, &ovlp, &cbRet, TRUE);
      }
    }


  return (cbRet > 0) ? TRUE : FALSE;
  }

/************************************************************************/
/* QueryMacName								*/
/************************************************************************/

void QueryMacName(HANDLE hDriver, PBYTE pMacName, DWORD dwLength)
  {
DWORD cbRet;

  memset(pMacName, 0, dwLength);

  cbRet = QueryPacket (hDriver, (ULONG)IOCTL_OSILLC_GET_MACNAME,
		       pMacName, dwLength, pMacName, dwLength);
  }


/************************************************************************/
/* QueryMediaType							*/
/************************************************************************/

typedef enum _NDIS_MEDIUM {
    NdisMedium802_3,
    NdisMedium802_5,
    NdisMediumFddi,
    NdisMediumWan,
    NdisMediumLocalTalk,
    NdisMediumDix,
    NdisMediumArcnetRaw,
    NdisMediumArcnet878_2,
    NdisMediumAtm,
    NdisMediumWirelessWan,
    NdisMediumIrda,
    NdisMediumMax
} NDIS_MEDIUM, *PNDIS_MEDIUM;


BOOL QueryMediaType(HANDLE hDriver)
  {
BYTE QueryBuffer[128 + sizeof (OSILLC_OID_DATA)];
DWORD cbIn = sizeof(QueryBuffer);
DWORD cbRet, dwErrorCode, dwMediumType;
BOOL ret = FALSE;
POSILLC_OID_DATA pOidData = (POSILLC_OID_DATA)QueryBuffer;
OVERLAPPED ovlp = {0,0,0,0,0};
int i;

  memset (QueryBuffer, 0, cbIn);

  pOidData->Oid    = OID_GEN_MEDIA_IN_USE;
  pOidData->Length = 128;

  ovlp.hEvent = hIoEvent;
  
  if (!DeviceIoControl (hDriver, (ULONG)IOCTL_OSILLC_QUERY_OID, pOidData, cbIn,
  			pOidData, cbIn, NULL, &ovlp))
    {
    dwErrorCode = GetLastError();
    if (dwErrorCode == ERROR_IO_PENDING)                         
      {
      //
      // DeviceIoControl call will have returned without completing
      // requested function. GetOverlappedResult at this point
      // should return ERROR_IO_INCOMPLETE if called w/ fWait=FALSE.
      //
      if ( !GetOverlappedResult(hDriver, &ovlp, &cbRet, FALSE))
        {
        dwErrorCode = GetLastError();
      	if (dwErrorCode != ERROR_IO_INCOMPLETE)
	  return (FALSE);
        }

      // suspend this thread until the operation is completed by the driver
      if (GetOverlappedResult (hDriver, &ovlp, &cbRet, TRUE))
        {
	if (pOidData->Length > 0)
	  {
	  i = 0;
	  while (cbRet)
	    {
	    dwMediumType = * ((DWORD *) &pOidData->Data[i]);
	    switch (dwMediumType)
	      {
	      case NdisMedium802_3:
	      case NdisMedium802_5:
	      case NdisMediumWan:
	      case NdisMediumDix:
	      case NdisMediumWirelessWan:
	        ret = TRUE;
	      break;
	      
	      default:
	      break;
	      }
	    
	    if (ret == TRUE)
	      break;
	      
	    pOidData->Length -= 4;
	    i += 4;
	    }
	  }
	else
	  ret = TRUE;
	}
      }
    }

  return ret;
  }


/************************************************************************/
/* IoctlRequest								*/
/************************************************************************/

BOOL IoctlRequest (HANDLE hDriver, ULONG ioctl, BYTE* inBuffer, DWORD cbIn, 
		   BYTE* outBuffer, DWORD cbOut, DWORD* pcbRet)
  {
HANDLE      hEvent = 0;
OVERLAPPED  ovlp = {0,0,0,0,0};

  *pcbRet = 0;
   
  if (!(hEvent = CreateEvent(NULL, TRUE, FALSE, NULL)))
    {
    return FALSE;
    }

  if (!ResetEvent(hEvent)) 
    {
    return FALSE;
    }

  ovlp.hEvent = hEvent;
    
  if (!DeviceIoControl(hDriver, ioctl, inBuffer, cbIn, outBuffer, cbOut, NULL, &ovlp))
    {
    DWORD dwErrorCode;

    if ((dwErrorCode = GetLastError()) == ERROR_IO_PENDING)                         
      {
      // suspend this thread until the operation is completed by the driver
      if (!GetOverlappedResult(hDriver, &ovlp, pcbRet, TRUE))
        {
        dwErrorCode = GetLastError();
        return FALSE;
        }
      }
    else
      return FALSE;
    }

  CloseHandle(hEvent);

  return TRUE;
  }

/************************************************************************/
/* GetBindInfo								*/
/************************************************************************/

int GetBindInfo(int binding)
  {
HKEY	hKey, hSubKey;
DWORD	i, j;
DWORD	retCode;
char	szNetKey[] = "System\\CurrentControlSet\\Services\\Class\\Net";
char	szSubKey[MAX_PATH];
int		dwBindingsFound = 0;
DWORD   dwIndex;

  retCode = RegOpenKeyEx(HKEY_LOCAL_MACHINE, szNetKey,
			0, KEY_ENUMERATE_SUB_KEYS | KEY_EXECUTE, &hKey);

  if (retCode != ERROR_SUCCESS)
    return -1;

  for (i = 0; dwBindingsFound < binding; i++)
    {
    DWORD retValue;
    char  strKeyName[MAX_PATH];
    DWORD dwcKeyName = MAX_PATH;
    FILETIME ftLastWritten;

    retValue = RegEnumKeyEx(hKey, i, strKeyName, &dwcKeyName, NULL, NULL, NULL, &ftLastWritten);
    if (retValue != ERROR_SUCCESS || retValue == ERROR_NO_MORE_ITEMS)
    	break;

    strKeyName[dwcKeyName] = '\0';
    dwIndex = atoi(strKeyName);
    sprintf(szSubKey, "%s\\%s", szNetKey, strKeyName);

    retCode = RegOpenKeyEx(HKEY_LOCAL_MACHINE, szSubKey, 0,
    			   KEY_EXECUTE | KEY_QUERY_VALUE, &hSubKey);

    if (retCode != ERROR_SUCCESS)
      continue;

    for (j = 0; ; j++)
      {
      DWORD	retValue;
      char	ValueName[MAX_PATH];
      DWORD	dwcValueName = MAX_PATH;
      BYTE	lpData[MAX_PATH];
      DWORD	cbData = MAX_PATH;

      ValueName[0] = '\0';

      retValue = RegEnumValue(hSubKey, j, ValueName, &dwcValueName,
      			      NULL, NULL, lpData, &cbData);

      if (retValue == ERROR_NO_MORE_ITEMS || retValue != ERROR_SUCCESS)
      	break;

      if (lstrcmpi (ValueName, "DeviceVxDs") == 0)
        {
	if (lstrcmpi ("pppmac.vxd", (LPCTSTR)lpData) == 0)
          break;
	if (lstrcmpi ("netpptp.sys", (LPCTSTR)lpData) == 0)
          break;

        dwBindingsFound++;
        }
      }

    RegCloseKey(hSubKey);
    }

  // Close the key handle.
  RegCloseKey(hKey);   

  if (dwBindingsFound < binding)
    return -1;

  return dwIndex;
  }

/****************************************************************/
/*			osiallocevt				*/
/* This function is used to create (alloc) an event structure	*/
/* and return a pointer to it to caller				*/
/****************************************************************/

osievtTp osiallocevt ()
  {
  return ((osievtTp) calloc (1, sizeof (osievtT)));
  }

/****************************************************************/
/*			osifreeevt				*/
/* This function is used to release (free) an event structure	*/
/****************************************************************/

void osifreeevt (osievtTp evt)
  {
  free (evt);
  }

/****************************************************************/
/*			osiputevt				*/
/* This function is used to put an event structure on user	*/
/* event list and signal the event object attached to the list	*/
/****************************************************************/

void osiputevt (osievtTp evt)
  {
  evt->nxevt = NULL;	/* should be NULL already, but just in case... */
  EnterCriticalSection (&csOsiList);

  if (osiEvtListHead == NULL)
    {					/* Empty list.	*/
    osiEvtListHead = osiEvtListTail = evt;
    }
  else
    {
    osiEvtListTail->nxevt = evt;
    osiEvtListTail = evt;
    }

  LeaveCriticalSection (&csOsiList);

#if defined(MMS_LITE)
  SetEvent (hMMSEvent);
#else
  SetEvent (hLlcEvent);
#endif
  }



/****************************************************************/
/*			osigetevt				*/
/* This function is used to get an event structure from upbound	*/
/* event list							*/
/****************************************************************/

osievtTp osigetevt ()
  {
osievtTp evt;

  EnterCriticalSection (&csOsiList);

  if (osiEvtListHead)
    {
    evt = osiEvtListHead;
    osiEvtListHead = osiEvtListHead->nxevt;
    }
  else
    {
    evt = NULL;
    }
  LeaveCriticalSection (&csOsiList);

  return (evt);
  }
