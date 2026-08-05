/************************************************************************/
/* SISCO SOFTWARE MODULE HEADER *****************************************/
/************************************************************************/
/*   (c) Copyright Systems Integration Specialists Company, Inc.,	*/
/*	1996-2000, All Rights Reserved.					*/
/*									*/
/*		    PROPRIETARY AND CONFIDENTIAL			*/
/*									*/
/* MODULE NAME : clnp_w32.c						*/
/* PRODUCT(S)  : MOSI Stack						*/
/*									*/
/* MODULE DESCRIPTION : 						*/
/*		This module provides the interface between the		*/
/*		Connectionless-mode Network Protocol (CLNP) and the	*/
/*		Ethernet Windows 95/98/NT driver.			*/
/*									*/
/*									*/
/* GLOBAL FUNCTIONS DEFINED IN THIS MODULE :				*/
/*									*/
/*			clnp_snet_init					*/
/*			clnp_snet_term					*/
/*			clnp_snet_read					*/
/*			clnp_snet_write					*/
/*			clnp_snet_add_multicast_mac			*/
/*									*/
/* MODIFICATION LOG :							*/
/*  Date     Who   Rev			Comments			*/
/* --------  ---  ------   -------------------------------------------	*/
/* 11/18/03  JRB    18     Pass NULL as 7th arg to DeviceIoControl,	*/
/*			   avoids risks of data corruption on Win 98	*/
/*			   if data written AFTER DeviceIo.. returns.	*/
/* 12/03/02  ASK    17     Added clnp_etype_write, ethdown_etype.       */
/*			   Changed QueueRxPacket to handle Ethertype	*/
/*			   frames. Include ethertyp.h. 			*/
/* 10/24/02  NAV    16     Add clnp_snet_rx_multicast_stop fun          */
/* 12/07/01  JRB    15     Add more "multicast" functions.		*/
/* 10/08/01  JRB    14     Log if write to OSI LLC driver fails.	*/
/* 05/01/00  JRB    13     Chg "slog" calls to "CLNP_LOG_ERR*" macros.	*/
/* 04/27/00  MDE    12     Lint cleanup					*/
/* 04/06/00  JRB    11     Overhauled to use new Ethernet driver.	*/
/* 04/06/00  JRB    10     Use new subnet function "clnp_snet_free"	*/
/*			   instead of "free_lpdu" flag. More flexible.	*/
/* 09/13/99  MDE    09     Added SD_CONST modifiers			*/
/* 08/05/99  JRB    08     Create hMMSEvent for NT too.			*/
/* 12/02/98  JRB    07     Added clnp_snet_add_multicast_mac function.	*/
/* 12/02/98  JRB    06     Del common functs. Instead use "clnp_eth.c".	*/
/* 11/10/98  JRB    05     Use global hMMSEvent for WIN95.		*/
/*			   Call SetEvent from list_put for WINNT.	*/
/* 08/13/98  JRB    04     Lint cleanup.				*/
/* 06/19/98  JRB    03     Update NT code to work with V2.10 driver.	*/
/* 02/16/98  EJV    02     Use func _beginthread instead of CreateThread*/
/*                         Use func   _endthread instead of   ExitThread*/
/*                         Eliminated warning for var ArmComplete.	*/
/* 12/01/97  EJV    01     Created from clnp_e95.c and ethsub.c		*/
/************************************************************************/
#include <windows.h>
#include <process.h>
#include "glbtypes.h"
#include "sysincs.h"

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = __FILE__;  /* Define for SLOG mechanism    */
#endif
#include "clnp_log.h"	/* temporary for debug */

#include "clnp_usr.h"
#include "clnp_sne.h"
#include "clnp_llc.h"

#include "ethsub.h"
#include "ethertyp.h"

/*----------------------------------------------------------------------*/
/* NOTE: This module interfaces to the Ethernet driver for Win95/98/NT.	*/
/*       It calls functions in the "marben26\osiam\l95\src\ethsub.c"	*/
/*       which was modified for MMS_LITE.				*/
/*       MMS_LITE must be defined when "ethsub.c" is compiled.		*/
/*----------------------------------------------------------------------*/

/*----------------------------------------------------------------------*/
/* Global variables needed by ethsub.c					*/
/*----------------------------------------------------------------------*/
llcxcbT GCC;		/* General Current Context */
llcxcbTp GCCP;		/* General Current Context Pointer */

DWORD Priority = THREAD_PRIORITY_NORMAL;
int MaxWriteOut = 5;
int MaxReadOut = 5;
int FramesPerBlock = 5;
int DriverID = -1;
int ReceptionMode = 0;		/* Fast mode				*/

int nSubnets = 1;		/* Don't allow multiple subnets.	*/
int GSAP = 1;			/* General SAP				*/
BOOL bOsiRequired = TRUE;	/* This code called only if OSI needed	*/
BOOL bServiceControl = FALSE;
int llc_trace_level;

/*----------------------------------------------------------------------*/
/* defines and variables local to this module				*/
/*----------------------------------------------------------------------*/
HANDLE hMMSEvent;	/* Event Object to be triggered */

BOOL   bNT;

/************************************************************************/
/*			clnp_snet_init					*/
/*----------------------------------------------------------------------*/
/* This function will initialize the interface between the CLNP and	*/
/* underlying sub-network.						*/
/*									*/
/* Parameters:								*/
/*	CLNP_PARAM	*clnp_param	POinter to CLNP parameters.	*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if initialization successful		*/
/*	error code		otherwise				*/
/************************************************************************/
ST_RET clnp_snet_init (CLNP_PARAM *param)
{
OSVERSIONINFO OsVersion;

  /* Create Event Semaphore.  Use for Win95 OR for NT.			*/
  if (hMMSEvent == NULL)
    hMMSEvent = CreateEvent (NULL,	// No Security
                          FALSE,	// Automatic reset.
                          FALSE,	// Initially non-signaled.
                          NULL);

  /*----------------------------*/
  /* Determine OS Version	*/
  /*----------------------------*/
  OsVersion.dwOSVersionInfoSize = sizeof (OsVersion);
  GetVersionEx (&OsVersion);
  if (OsVersion.dwPlatformId == VER_PLATFORM_WIN32_NT)
    bNT = SD_TRUE;
  else
    bNT = SD_FALSE;

  GCCP = &GCC;		/* Init global pointer used by ethsapon.	*/
  GCCP->hFile = INVALID_HANDLE_VALUE;
  ethsapon ("osillc1");
  if (GCCP->hFile == INVALID_HANDLE_VALUE)
    {
    CLNP_LOG_ERR0 ("Error starting OSI LLC driver. OSI support disabled.");
    return (SNET_ERR_DRV_OPEN);
    }
  return (SD_SUCCESS);
}

/************************************************************************/
/*			clnp_snet_term					*/
/*----------------------------------------------------------------------*/
/* This function will terminate the interface between the CLNP and	*/
/* undelying sub-network.						*/
/*									*/
/* Parameters:								*/
/*	ST_VOID			none					*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if termination successful		*/
/*	error code		otherwise				*/
/************************************************************************/
ST_RET clnp_snet_term (ST_VOID)
{
ST_RET ret;

  ethsapoff ();
  ret = SD_SUCCESS;		/* assume termination successful	*/
  return (ret);
}


/************************************************************************/
/*			clnp_snet_read					*/
/*----------------------------------------------------------------------*/
/* This function will receive a LPDU from a sub-network.		*/
/*									*/
/* Parameters:								*/
/*	SN_UNITDATA *sn_req	Pointer to Sub-network Unit Data request*/
/*				to be received.				*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if read successful			*/
/*	error code		otherwise				*/
/************************************************************************/
ST_RET clnp_snet_read (SN_UNITDATA *sn_req)
{
ST_RET     ret= SNET_ERR_READ;	/* assume read failed (nothing arrived)	*/
osievtTp evt;

  /* CRITICAL: Call SleepEx now to enter "alertable" state, just in 	*/
  /* case user never did. This allows completion routines to be called.	*/
  SleepEx (0, TRUE);		/* alertable	*/
  evt = osigetevt ();
  if (evt)
    {		/* Got a packet		*/
    memcpy (sn_req, &evt->sn_req, sizeof (SN_UNITDATA));
    osifreeevt (evt);
    ret = SD_SUCCESS;
    }
  return (ret);
}


/************************************************************************/
/*			clnp_snet_write					*/
/*----------------------------------------------------------------------*/
/* This function will send a LPDU to a sub-network.			*/
/*									*/
/* Parameters:								*/
/*	SN_UNITDATA *sn_req	Pointer to Sub-network Unit Data request*/
/*				to be sent.				*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if write successful			*/
/*	error code		otherwise				*/
/************************************************************************/
ST_RET clnp_snet_write (SN_UNITDATA *sn_req)
{
ST_RET  ret;

  /* CRITICAL: Call SleepEx now to enter "alertable" state, just in 	*/
  /* case user never did. This allows completion routines to be called.	*/
  SleepEx (0, TRUE);		/* alertable	*/
  ret = SNET_ERR_WRITE;		/* assume write failed */

  if (sn_req->lpdu_len > ETHE_MAX_LEN_UDATA)
    {
    ret = SNET_ERR_UDATA_LEN;
    return (ret);
    }

  ethdown (sn_req);
  ret = SD_SUCCESS;	/* ethdown doesn't return anything. Assume success.*/
  return (ret);
}

/************************************************************************/
/*			clnp_etype_write     				*/
/*----------------------------------------------------------------------*/
/* This function will send an Ethertype encoded PDU to a sub-network.	*/
/*									*/
/* Parameters:								*/
/*	SN_UNITDATA *sn_req	Pointer to Sub-network Unit Data request*/
/*				to be sent.				*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if write successful			*/
/*	error code		otherwise				*/
/************************************************************************/
ST_RET clnp_etype_write (SN_UNITDATA *sn_req)
{
ST_RET  ret;

  /* CRITICAL: Call SleepEx now to enter "alertable" state, just in 	*/
  /* case user never did. This allows completion routines to be called.	*/
  SleepEx (0, TRUE);		/* alertable	*/
  ret = SNET_ERR_WRITE;		/* assume write failed */

  if (sn_req->lpdu_len > ETHE_MAX_LEN_UDATA)
    {
    ret = SNET_ERR_UDATA_LEN;
    return (ret);
    }

  ethdown_etype (sn_req);
  ret = SD_SUCCESS;	/* ethdown_etype doesn't return anything. Assume success.*/
  return (ret);
}

/************************************************************************/
/*			clnp_snet_add_multicast_mac			*/
/*----------------------------------------------------------------------*/
/* This function will add the MAC to the set of multicast addresses	*/
/* on which to accept incoming packets.					*/
/*									*/
/* Parameters:								*/
/*	ST_UCHAR  *mac_buf	Pointer to buffer for MAC address.	*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if successfully added			*/
/*	error code		otherwise				*/
/************************************************************************/
ST_RET clnp_snet_add_multicast_mac (ST_UCHAR *mac_buf)
{
DWORD filter;

  /* Using the OID_802_3_MULTICAST_LIST command to add a multicast,	*/
  /* disables previous multicasts (like ALL-ES, ALL-IS). NOT GOOD.	*/
  /* So, instead, just enable ALL multicasts here.			*/
  filter = NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_ALL_MULTICAST;
  if (SetOid (GCCP->hFile, OID_GEN_CURRENT_PACKET_FILTER, 
            (ST_UCHAR *)&filter, sizeof(DWORD)) == FALSE)
    return (SNET_ERR_DRV_ADD_ES_ADDR);

  return (SD_SUCCESS);
}

/************************************************************************/
/*			clnp_snet_free					*/
/* Upper (CLNP) layer calls this function to free anything allocated	*/
/* for the SN-UNITDATA PDU.						*/
/************************************************************************/
ST_VOID clnp_snet_free (SN_UNITDATA *sn_req)
  {
  /* Free the lpdu which was allocated by QueueRxPacket.		*/
  /* NOTE: Free must be thread-safe because lpdu was "allocated" from	*/
  /*       another thread (see QueueRxPacket).				*/
  free (sn_req->lpdu);
  }

/************************************************************************/
/*			ethdown						*/
/* Based on function in "ethsub.c" used by MMS-EASE.			*/
/************************************************************************/
#undef	_GOOSE_ /*added by wwl*/
#define _GSSE_ /*added by wwl*/
void ethdown (SN_UNITDATA *sn_req)	/* Lite needs "sn_req" arg.	*/
  {
int lg;
frameTp llcframe;
OVERLAPPED *ovlp;
frameTp framep;
int status,i;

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
      CLNP_LOG_ERR0 ("No write buffers available");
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
  /* Copy "sn_req" to "framep", and set the frame length "lg".	*/
  #ifdef _GSSE_ /*added by wwl*/
  memcpy (framep->dstadr, sn_req->rem_mac, sizeof (framep->dstadr));
  memcpy (framep->srcadr, sn_req->loc_mac, sizeof (framep->srcadr));
  framep->length [0] = (ST_UCHAR) (sn_req->lpdu_len >> 8);
  framep->length [1] = (ST_UCHAR) (sn_req->lpdu_len & 0xff);
  memcpy (framep->data, sn_req->lpdu, sn_req->lpdu_len);
  lg = sn_req->lpdu_len + MAC_HEAD_LEN;	/* total frame length.	*/
  lg = lg < 60 ? 60 : lg;			/* minumum len = 60	*/
  #endif /*added by wwl*/
#ifdef _GOOSE_
  memcpy (framep->dstadr, sn_req->rem_mac, sizeof (framep->dstadr));
  memcpy (framep->srcadr, sn_req->loc_mac, sizeof (framep->srcadr));
  framep->length [0] = sn_req->lpdu[0];
  framep->length [1] = sn_req->lpdu[1];
  memcpy (framep->data, &sn_req->lpdu[2], sn_req->lpdu_len-2);
  lg = sn_req->lpdu_len-2 + MAC_HEAD_LEN;	/* total frame length.	*/
  lg = lg < 60 ? 60 : lg;			/* minumum len = 6*/
#endif

  if (bNT)
    {
    NumWriteOut++;
    ovlp->hEvent = (HANDLE) framep;
    if (WriteFileEx (GCCP->hFile, 
                     framep, lg, 
                     ovlp,
                     (LPOVERLAPPED_COMPLETION_ROUTINE) WriteCompletion) == FALSE)
      {
      CLNP_LOG_ERR0 ("Error writing to OSI LLC driver.");
      NumWriteOut--;
      free (framep);
      free (ovlp);
      }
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
        CLNP_LOG_ERR1 ("Error %d writing to OSI LLC driver.", status);
        EnterCriticalSection (&csOsiList);
        NumWriteOut--;
        LeaveCriticalSection (&csOsiList);
        }
      }
    }
  }

/************************************************************************/
/*			ethdown_etype	    				*/
/* Based on function in "ethdown", above.				*/
/************************************************************************/
void ethdown_etype (SN_UNITDATA *sn_req)	/* Lite needs "sn_req" arg.	*/
  {
int lg;
frameTp llcframe;
OVERLAPPED *ovlp;
frameTp framep;
int status;
int i;
unsigned short len;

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
      CLNP_LOG_ERR0 ("No write buffers available");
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
  /* Copy "sn_req" to "framep", and set the frame length "lg".	*/
  memcpy (framep->dstadr, sn_req->rem_mac, sizeof (framep->dstadr));
  memcpy (framep->srcadr, sn_req->loc_mac, sizeof (framep->srcadr));
  
  /* The "length" field of the frame is just the VLAN TPID */
  framep->length [0] = sn_req->lpdu[0];
  framep->length [1] = sn_req->lpdu[1];

  /* The real length is buried in the LPDU data */
  len = (((short) sn_req->lpdu[8] << 8) | (short) sn_req->lpdu[9]);
  /* and adjust it to account for the total frame length */
  len += VLAN_HEAD_LEN;

  /* Now we need to skip over the first two bytes (VLAN TPID) */
  memcpy (framep->data, sn_req->lpdu+2, len);
  
  lg = len + MAC_HEAD_LEN;	/* total frame length.	*/
  lg = lg < 60 ? 60 : lg;	/* minumum len = 60	*/

  if (bNT)
    {
    NumWriteOut++;
    ovlp->hEvent = (HANDLE) framep;
    if (WriteFileEx (GCCP->hFile, 
                     framep, lg, 
                     ovlp,
                     (LPOVERLAPPED_COMPLETION_ROUTINE) WriteCompletion) == FALSE)
      {
      CLNP_LOG_ERR0 ("Error writing to OSI LLC driver.");
      NumWriteOut--;
      free (framep);
      free (ovlp);
      }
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
        CLNP_LOG_ERR1 ("Error %d writing to OSI LLC driver.", status);
        EnterCriticalSection (&csOsiList);
        NumWriteOut--;
        LeaveCriticalSection (&csOsiList);
        }
      }
    }
  }

/************************************************************************/
/* ProcessReadBlock							*/
/* Based on function in "ethsub.c" used by MMS-EASE.			*/
/* Only used for NT (i.e. bNT = TRUE).					*/
/************************************************************************/

void ProcessReadBlock (OVERLAPPED *ovlp, readT *readBlock)
  {
DWORD i;
OSILLC_PACKET_BLOCK *PacketBlock;
llcxcbTp gccp;
int result;
DWORD error;

  readBlock = (readT *) ovlp->hEvent;
  PacketBlock = (OSILLC_PACKET_BLOCK *) readBlock->pb;
  gccp = readBlock->gccp;

  /* Calculate next expected sequence number */
  gccp->seq = PacketBlock->SeqNumber + 1;

  for (i = 0; i < PacketBlock->NumberOfPackets; i++)
    {
    QueueRxPacket ((frameTp) PacketBlock->PacketData[i].Data);
    }

  if (gccp->hFile != INVALID_HANDLE_VALUE)
    {
    PacketBlock->NumberOfPackets = FramesPerBlock;
    result = ReadFileEx (gccp->hFile, PacketBlock, 
                 FramesPerBlock * sizeof (OSILLC_PACKET_BLOCK), 
                 ovlp,
                 (LPOVERLAPPED_COMPLETION_ROUTINE) ReadCompletion);
    if (!result)
      {
      error = GetLastError();
      CLNP_LOG_ERR1 ("ReadFileEx () failed, error = %d", error);
      free (PacketBlock);
      free (readBlock);
      free (ovlp);
      }
    }
  }

/************************************************************************/
/* OsiReadThread							*/
/* Based on function in "ethsub.c" used by MMS-EASE.			*/
/* Only used for 95/98 (i.e. bNT = FALSE).				*/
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
DWORD i;

  hEvent = CreateEvent (NULL, TRUE, FALSE, NULL);

  PacketBlock = (OSILLC_PACKET_BLOCK *) calloc (FramesPerBlock, 
  					    sizeof (OSILLC_PACKET_BLOCK));

  while (gccp->hFile != INVALID_HANDLE_VALUE)
    {
    memset (&ovlp, '\0', sizeof (OVERLAPPED));
    ovlp.hEvent = hEvent;

    PacketBlock->NumberOfPackets = FramesPerBlock;
    result = DeviceIoControl (gccp->hFile, 
                                IOCTL_OSILLC_READ, 
				PacketBlock, 
    		                sizeof (OSILLC_PACKET_BLOCK),
				PacketBlock, 
    		                sizeof (OSILLC_PACKET_BLOCK),
				NULL, 
				&ovlp);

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
        CLNP_LOG_ERR2 ("Frame received out of sequence (E=%d R=%d)", 
              gccp->seq, PacketBlock->SeqNumber);
	}
      gccp->seq = PacketBlock->SeqNumber + 1;

      for (i = 0; i < PacketBlock->NumberOfPackets; i++)
        {
        QueueRxPacket ((frameTp) PacketBlock->PacketData[i].Data);
        }
      }
    else
      {
      dwErrorCode = GetLastError();
      }
    }

  ExitThread (1);
  }

/************************************************************************/
/*			QueueRxPacket					*/
/* This is called from ProcessReadBlock or OsiReadThread		*/
/* to queue up a received packet.					*/
/************************************************************************/
void QueueRxPacket (frameTp framep)
  {
osievtTp evt;
unsigned short lpdu_len;
unsigned short apdu_len;

  /* The driver is not supposed to pass up packets that we sent,	*/
  /* but the WIN32 driver does. THROW THEM AWAY NOW.			*/
  if (memcmp (clnp_param.loc_mac, framep->srcadr, LLC_MAC_ADD_LEN) == 0)
    return;	/* This is echo of packet we sent. Throw it away.	*/
    
  /* Get encoded length (i.e. LPDU len).				*/
  /* Should equal total	length of PDU minus MAC header len (14).	*/
  lpdu_len = (((short) framep->length[0] << 8) | (short) framep->length[1]);
  
  /* First make sure that we don't have the VLAN type */
  if(lpdu_len == ETYPE_VLAN_TYPE_ID)
    {
    /* In this case we have to pull the packet length from the 7th and 8th
     * bytes of the data and adjust it to account for the length of the 
     * total frame.
     */
    apdu_len = (((short) framep->data[6] << 8) | (short) framep->data[7]);
    apdu_len += VLAN_HEAD_LEN;
    
    if (apdu_len + MAC_HEAD_LEN > LLC_MAX_LSDU)
      return;	/* Packet must be corrupt. Throw it away.		*/
    }
  else
    {
    if (lpdu_len + MAC_HEAD_LEN > LLC_MAX_LSDU)
      return;	/* Packet must be corrupt. Throw it away.		*/
    }

  evt = osiallocevt ();
  
  memcpy (evt->sn_req.loc_mac, framep->dstadr, LLC_MAC_ADD_LEN);
  memcpy (evt->sn_req.rem_mac, framep->srcadr, LLC_MAC_ADD_LEN);
  
  evt->sn_req.lpdu_len = lpdu_len;

  /* Allocate LPDU. Must be "thread-safe" because freed from another thread.*/
  /* CLNP layer calls "clnp_snet_free" to free it.			*/
  /* Allocate max to avoid fragmenting memory.				*/
  evt->sn_req.lpdu = malloc (LLC_MAX_LSDU-MAC_HEAD_LEN);
  
  if(lpdu_len == ETYPE_VLAN_TYPE_ID)
    {
    memcpy (evt->sn_req.lpdu, framep->data, apdu_len);
    }
  else
    {
    memcpy (evt->sn_req.lpdu, framep->data, lpdu_len);
    }
  
  osiputevt (evt);
  }
/************************************************************************/
/*			clnp_snet_set_multicast_filter			*/
/*----------------------------------------------------------------------*/
/* This function sets the multicast MAC addresses on which to accept	*/
/* incoming packets.							*/
/* IMPORTANT: If the ES-IS protocol is needed (e.g. for 7-Layer OSI	*/
/*	stack), the ALL-ES & ALL-IS MACs must be included in the list	*/
/*	of MAC addresses.						*/
/*									*/
/* Parameters:								*/
/*	ST_UCHAR  *mac_list	Pointer to list of MAC addresses.	*/
/*	ST_INT     num_macs	Number of MAC addresses in list.	*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if successfully set			*/
/*	error code		otherwise				*/
/************************************************************************/
#define MAX_MULTICAST_FILTER	6	//DEBUG: what can Win handle??
ST_RET clnp_snet_set_multicast_filter (ST_UCHAR *mac_list,
				ST_INT num_macs)
  {
DWORD filter;

  if (num_macs > MAX_MULTICAST_FILTER)	/* don't exceed max*/
    return (SNET_ERR_DRV_ADD_ES_ADDR);

  if (SetOid (GCCP->hFile, OID_802_3_MULTICAST_LIST,
             mac_list, num_macs * 6) == FALSE)
    return (SNET_ERR_DRV_ADD_ES_ADDR);

  filter = NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_MULTICAST;
  if (SetOid (GCCP->hFile, OID_GEN_CURRENT_PACKET_FILTER, 
            (PBYTE)&filter, sizeof(DWORD)) == FALSE)
    return (SNET_ERR_DRV_ADD_ES_ADDR);

  return (SD_SUCCESS);
  }

/************************************************************************/
/*			clnp_snet_rx_all_multicast_start		*/
/*----------------------------------------------------------------------*/
/* This function tells the driver to BEGIN accepting ALL incoming	*/
/* multicast packets.							*/
/*									*/
/* Parameters:								*/
/*	NONE								*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if successfully STARTED discovery mode	*/
/*	error code		otherwise				*/
/************************************************************************/
ST_RET clnp_snet_rx_all_multicast_start (ST_VOID)
  {
DWORD filter;
  filter = NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_ALL_MULTICAST;
  if (SetOid (GCCP->hFile, OID_GEN_CURRENT_PACKET_FILTER, 
            (ST_UCHAR *)&filter, sizeof(DWORD)) == FALSE)
    return (SNET_ERR_DRV_ADD_ES_ADDR);

  return (SD_SUCCESS);
  }
/************************************************************************/
/*			clnp_snet_rx_all_multicast_stop			*/
/*----------------------------------------------------------------------*/
/* This function tells the driver to STOP accepting ALL incoming	*/
/* multicast packets.							*/
/* NOTE: If multicast filters were previously set up by calling		*/
/*	gse_set_multicast_filter, they will automatically be active	*/
/*	again when this function returns.				*/
/*									*/
/* Parameters:								*/
/*	NONE								*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if successfully STOPPED discovery mode	*/
/*	error code		otherwise				*/
/************************************************************************/
ST_RET clnp_snet_rx_all_multicast_stop (ST_VOID)
  {
DWORD filter;

  filter = NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_MULTICAST;
  if (SetOid (GCCP->hFile, OID_GEN_CURRENT_PACKET_FILTER, 
            (PBYTE)&filter, sizeof(DWORD)) == FALSE)
    return (SNET_ERR_DRV_ADD_ES_ADDR);

  return (SD_SUCCESS);
  }

/************************************************************************/
/*			clnp_snet_rx_multicast_stop			*/
/*----------------------------------------------------------------------*/
/* This function tells the driver to STOP accepting incoming	        */
/* multicast packets.							*/
/*									*/
/* Parameters:								*/
/*	NONE								*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if successfully STOPPED filter mode	*/
/*	error code		otherwise				*/
/************************************************************************/

ST_RET clnp_snet_rx_multicast_stop (ST_VOID)
  {
DWORD filter;

  filter = NDIS_PACKET_TYPE_DIRECTED;
  if (SetOid (GCCP->hFile, OID_GEN_CURRENT_PACKET_FILTER, 
            (PBYTE)&filter, sizeof(DWORD)) == FALSE)
    return (SNET_ERR_DRV_ADD_ES_ADDR);

  return (SD_SUCCESS);
  }
