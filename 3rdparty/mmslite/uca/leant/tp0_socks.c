/************************************************************************/
/* SISCO SOFTWARE MODULE HEADER *****************************************/
/************************************************************************/
/*	(c) Copyright Systems Integration Specialists Company, Inc.,	*/
/*	2003-2005, All Rights Reserved					*/
/*									*/
/* MODULE NAME : tp0_socks.c						*/
/* PRODUCT(S)  : Lean-T Stack						*/
/*									*/
/* MODULE DESCRIPTION :							*/
/*	TP0 functions for dealing with secured sockets interface (SSL).	*/
/*	Uses "gensock2" as intermediate interface to sockets.		*/
/*									*/
/* GLOBAL FUNCTIONS DEFINED IN THIS MODULE :				*/
/*									*/
/* MODIFICATION LOG :							*/
/*  Date     Who   Rev     Comments					*/
/* --------  ---  ------   -------------------------------------------  */
/* 08/03/05  EJV    20     Reworked rekeyTime to be per connection.	*/
/*			   Use sockCtx glb (instead saving it in usr1).	*/
/* 07/19/05  EJV    19     _processConnectInd: set usr2 back to NULL.	*/
/*			   _processConnectDone: if secEnable don't free	*/
/*			   sock_info. Check state.			*/
/* 			   np_disconnect_req:check other states, add log*/
/* 07/01/05  EJV    18     _uSockWritable CORR: removed state chg.	*/
/* 06/24/05  EJV    17     Added code to prevent queues buildup.	*/
/* 05/02/05  JRB    16     Add RFC1006_LISTENER task code (MMSEASE_MOSI)*/
/*           EJV           Added _sockSetDefaults.			*/
/* 05/05/05  EJV    15     Use rfc1006_listen_port if configured	*/
/* 04/21/05  JRB    14     Fix logging of sin_port (use ntohs).		*/
/*			   Del unused vars.				*/
/* 04/13/05  EJV    13     Corr EADDRINUSE to SOCK_EADDRINUSE		*/
/* 03/22/05  EJV    12     LINUX (MMSEASE_MOSI): implemented events.	*/
/*			   _sockInitListen: allow to SO_REUSEADDR.	*/
/*			   Added indTypeStr. Added/chg logging.		*/
/* 03/16/05  JRB    11     _uSockHunt: allow any val for 2nd byte &	*/
/*			   ret ..HUNT_DISCONNECT on err to cause disconn*/
/*			   For speed, set ptr to strings instead of strcpy.*/
/*			   Use RFC1006 defines from tp0_sock.h.		*/
/* 03/07/05  EJV    10     Fixed queuing bug where connectInd sometimes	*/
/*			   processed AFTER disconnectInd by moving	*/
/*			   sec cleanup from _uSockDisconnectInd to	*/
/*			   _processDisconnectInd.			*/
/*			   Moved sec code from _uSockConnectDone to 	*/
/*			   _processConnectDone,for consistency w/con ind*/
/*			   Use secEnable (in place of other sec fields)	*/
/* 02/19/04  EJV    09     np_end: chg sleep from 1000 to 100 ms	*/
/* 02/18/04  JRB    08     _uSockDisconnectInd: DON'T chk state, only	*/
/*			   safe from main thread (_processDisconnectInd)*/
/*			   np_end: allow disconnects to finish.		*/
/* 02/06/04  JRB    07     np_disconnect_req:Chg assert to log & ret err*/
/* 01/28/04  EJV    06     _handleRekeying:chk if connected before rekey*/
/* 01/23/04  EJV    05     np_data_req: sockTxMsg will free sockData.	*/
/* 01/21/04  JRB    04     Do most disconnect processing in callback	*/
/*			   _uSockDisconnectInd.				*/
/*	     EJV           Change test for rekey to '>='		*/
/* 01/14/04  EJV    03     np_data_req: added eot param.		*/
/*			     Free buff if sockTxMsg fails.		*/
/*			   Added np_get_tx_queue_cnt func.		*/
/* 10/16/03  JRB    02     Port to LINUX. Chg SOCKET to (GEN_SOCK *).	*/
/*			   Compare (GEN_SOCK *) to NULL, not INVALID_...*/
/* 07/29/03  EJV    01     New. Replacement for tp0_sock.c using	*/
/*			   gensock2 to interface to sockets.		*/
/*			   Used tp0_sock2.c and snapmain.c		*/
/************************************************************************/
#include "glbtypes.h"
#include "sysincs.h"
#include "mem_chk.h"
#include "tp4api.h"		/* User definitions for tp4	*/
#include "tp4.h"		/* Internal definitions for tp4	*/
#include "tp4_log.h" 
#include "tp0_sock.h"
#include "ssec.h"
#include "ssec_int.h"
#include "sock_log.h"
#if defined(MMSEASE_MOSI)
#include "gensock2.h"
#include <sys/un.h>		/* for sockaddr_un	*/
#endif

#ifdef MMS_LITE
#include "mvl_acse.h"		/* Need "mvl_num_called".	*/
#endif

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = __FILE__;
#endif

/* This many messages can accumulate in the receiving ind queue 	*/
/* for given socket before we stop receiving, start receiving after	*/
/* we reach low mark.							*/
#define SOCK_RX_QUE_HIGH_MARK	10		/* >= stop  receiving	*/
#define SOCK_RX_QUE_LOW_MARK	 1		/* <= start receiving	*/

/* Socket Indication types for "indType" in USER_SOCK_IND_CTRL	*/
#define SOCK_IND_CONNECT	1		/* connect indication	*/
#define SOCK_IND_CONNECT_DONE	2		/* connect req done	*/
#define SOCK_IND_DISCONNECT	3		/* socket disconnected	*/
#define SOCK_IND_RXDATA		4		/* received data on sock*/

ST_CHAR *indTypeStr[5] =
  {
  "UNKNOWN",
  "CONNECT_IND",
  "CONNECT_DONE",
  "DISCONNECT",
  "RXDATA"
  };

typedef struct
  {
  DBL_LNK        l;
  ST_INT         indType;	/* type of indication (SOCK_IND_RXDATA, etc.)	*/
  GEN_SOCK      *pSock;
  GEN_SOCK_DATA *sockData;
  } USER_SOCK_IND_CTRL;

/* Similar to sock_info_alloc but uses GEN_SOCK.	*/
SOCK_INFO *sock_info_alloc2 (GEN_SOCK *genSock, ST_INT state, ST_LONG user_conn_id);

/* Functions to process indications/events.	*/
static ST_RET  _setSecInfo (GEN_SOCK *pSock, S_SEC_ENCRYPT_CTRL *encrypt_ctrl);
static ST_VOID _processConnectInd (GEN_SOCK *pSock);
static ST_VOID _processConnectDone (GEN_SOCK *pSock);
static ST_VOID _processDisconnectInd (GEN_SOCK *pSock);
static ST_VOID _processRxInd (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData);

/* gensock2 callback functions	*/
static ST_RET  _uSockConnectDone (GEN_SOCK *pSock);
static ST_RET  _uSockConnectInd (GEN_SOCK *pSock);
static ST_VOID _uSockDisconnectInd (GEN_SOCK *pSock);
static ST_VOID _uSockRxInd (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData);
static ST_VOID _uSockWritable (GEN_SOCK *pSock);
static ST_VOID _uSockHunt (GEN_SOCK *pSock, ST_INT *huntStateIo,
                     ST_CHAR *buf, ST_INT bufCount, ST_INT *lenOut);
static ST_VOID _uSockDataAlloc (GEN_SOCK *pSock, ST_INT dataLen, 
			  GEN_SOCK_DATA **sockDataOut);
static ST_VOID _uSockDataFree (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData);

/* misc functions */
static ST_VOID _addSockInd (GEN_SOCK *pSock, ST_INT indType, 
			    GEN_SOCK_DATA *sockData);
static ST_RET  _handleRekeying (ST_VOID);

#define SOCK_REKEY_TIME		1000	/* check every 1000 ms if we need to rekey	*/


/************************************************************************/
/* Global variables.							*/
/************************************************************************/
int pipe_to_main;	/* Linker needs this, but it is never used.	*/

USER_SOCK_IND_CTRL *sockIndList;
SOCK_INFO          *secureSockList;	/* list of secured sockets	*/

/* ---- 61850 MMS 原始报文流量钩子 ----
 * 由 Qt 侧（Ported61850Server）注册，在每个完整 TPKT 帧（含 4 字节
 * RFC1006 头）接收（handle_data）与发送（np_data_req）时回调，
 * 供 log.comm.packet.mms 报文日志使用。
 * 保持纯 C 接口（无 Qt 依赖）：direction="TX"/"RX"，data 指向原始帧，
 * len 为帧长度。类型定义见 tp0_sock.h。 */
static NP_TRAFFIC_HOOK_FN g_npTrafficHook = NULL;

ST_VOID np_set_traffic_hook (NP_TRAFFIC_HOOK_FN hook)
  {
  g_npTrafficHook = hook;
  }

#if defined(_WIN32)
ST_EVENT_SEM        hTcpEvent;	/* to notify user about network events	*/
#endif

#if defined(MMSEASE_MOSI)
/*----------------------------------------------------------------------*/
/* NOTES:								*/
/* 1. We set SO_KEEPALIVE opt on TCP sockets (in/out connections).	*/
/* 2. We set SO_REUSEADDR on TCP sockets (in connections).		*/
/* 3. The domain socket and TCP sockets are all non-blocking.		*/
/* 4. How many fds we can FD_SET (for TCP connections in gensock2) ?	*/
/*      From the Linux: in the /usr/include/linux/posix_types.h the	*/
/*      __FD_SETSIZE is 1024  (FD_SETSIZE)				*/
/*    In gensock2.c there will be one service thread for every		*/
/*      GS_MAX_SOCK_PER_SERVICE defined to be (FD_SETSIZE - 1).		*/
/*----------------------------------------------------------------------*/

ST_BOOLEAN use_rfc1006_listener_task = SD_TRUE;		/*DEBUG:: add to tp0_cfg struct? */
#else
ST_BOOLEAN use_rfc1006_listener_task = SD_FALSE;
#endif

#if defined(MMSEASE_MOSI)
#if !defined(GENSOCK_THREAD_SUPPORT)
#error GENSOCK_THREAD_SUPPORT must be defined for MMSEASE_MOSI
#endif

/* globals for MMSEASE_MOSI */
ST_UINT16 tcpEventWakeupPortBase  = 55051;	/* base listen port		*/
ST_UINT   tcpEventWakeupPortRange = 100;	/* range to search for free port*/
ST_UINT16 tcpEventWakeupPort;			/* actual wakeup port		*/
SOCKET    hTcpEventSender = INVALID_SOCKET;	/* set by gensock2 service thread*/

/* NOTE:  These two sockets below need to be added to user's application	*/
/*        select() statement.							*/
/*        The mms_event_fd must always be added since it indicates events on	*/
/*        all the TCP connections.						*/
/*        The domsock_listener need to be added only if	the flag		*/
/*        use_rfc1006_listener_task=SD_TRUE.					*/ 
SOCKET    mms_event_fd = INVALID_SOCKET;	/* wakeup socket, indicating TCP Events	*/
SOCKET    domsock_listener = INVALID_SOCKET;	/* domain socket connected to the 	*/
						/* RFC1006_LISTENER task.		*/
ST_CHAR   listenerIPCDir[256]; 		/* IPC directory (where to find domsock file).	*/
		   	/* This global can be set by calling setListenerIPCDir fun.	*/
		   	/* If it is not set by user application the default dir		*/
		   	/* RFC1006_LISTENER_IPC_PATH will be used. 			*/

#endif /* defined(MMSEASE_MOSI) */

#if defined(GENSOCK_THREAD_SUPPORT)
ST_MUTEX_SEM listsMutex;		/* to protect sockIndList or sockSecList	*/
#endif

	/*----------------------------------------------*/
	/*  Security related structs, variables,	*/
	/*  and function prototypes.			*/
	/*----------------------------------------------*/
#include "ssec.h"

/* listening socket types */
#define	SOCK_LISTEN_NON_SSL	1
#define	SOCK_LISTEN_SSL		2

/* struct to hold configuration and communication info for secured and	*/
/* non-secured connections.						*/
typedef struct sock_ctx_tag
  {
  S_SEC_CONFIG  *secCfg;		/* ptr to global configuration				*/
  GEN_SOCK      *remListenSock;		/* listen socket for non-secured cons from remotes  	*/
  GEN_SOCK      *remListenSockSSL[S_SSL_MAX_LISTEN_PORTS]; /* tbl of secure listen sockets for	*/
							   /* connections from remotes		*/
  } SOCK_CTX;

SOCK_CTX	sockCtx;

static ST_RET _sockSetDefaults (GEN_SOCK_CONFIG *sockCfg);
static ST_RET _sockInitListen (ST_UINT    type,
			       ST_UINT    idx,
			       ST_INT     max_num_conns);
static ST_RET _sockClean (ST_VOID);


/************************************************************************/
/************************************************************************/
#if defined(MMSEASE_MOSI)

/* use macro to simplify the code */
#define  CLOSE_THIS_SOCKET(hSock) \
  { \
  if (hSock != INVALID_SOCKET) \
    { \
    CLOSE_SOCKET (hSock); \
    hSock = INVALID_SOCKET; \
    } \
  }

/************************************************************************/
/*			setListenerIPCDir				*/
/* This function would be called by user application to set the		*/
/* RFC1006_LISTENER daemon IPC directory where UNIX domain socket	*/
/* should be created. If this function is not called the default path	*/
/* RFC1006_LISTENER_IPC_PATH will be used.				*/
/************************************************************************/
ST_RET setListenerIPCDir (ST_CHAR *dirPath)
  {
ST_RET rtn = SD_FAILURE;

  if (dirPath && strlen (dirPath) > 0)
    {
    strcpy (listenerIPCDir, dirPath);		/* path to domsock file	*/
    rtn = SD_SUCCESS;
    }
  return (rtn);
  }


/* This section copied exactly from tp0_unix.c */

/************************************************************************/
/* This a special recv function only for receiving the socket handle	*/
/* from the "rfc1006_listener" task. It waits as long as the error is	*/
/* SOCK_WOULDBLOCK. On any other error, it stops waiting and returns.	*/
/************************************************************************/
ssize_t recvwait_fd (int fd, void *ptr, size_t nbytes, int *recvfd)
  {
struct msghdr msg;
struct iovec iov[1];
ssize_t ret;
int     err;

#if OLD_WAY
  /* DEBUG: uses msg_accrights. see book if we ever need it. */
#else
/* this just helps get alignment right	*/
union
  {
  struct cmsghdr cm;
  char control [CMSG_SPACE(sizeof(int))];
  } control_un;
struct cmsghdr *cmptr;
  
  SOCK_LOG_FLOW1 ("domsock %d: in recvwait_fd()", fd);

  msg.msg_control = control_un.control;
  msg.msg_controllen = sizeof (control_un.control);
#endif
  
  msg.msg_name = NULL;
  msg.msg_namelen = 0;
  
  iov[0].iov_base = ptr;
  iov[0].iov_len = nbytes;
  msg.msg_iov = iov;
  msg.msg_iovlen = 1;
  
  /* Wait for data as long as error is SOCK_WOULDBLOCK. Stop on any other error.*/
  /* NOTE: at this time there is only 1 byte of dummy data sent with this	*/
  /*       special message, but if this is changed to more bytes then the	*/
  /*       non-blocking recvmsg function may return with partial bytes.		*/
  while ((ret = recvmsg(fd, &msg, 0)) < 0) 
    {
    err = SOCKET_ERRORNO;
    if (!(err == SOCK_WOULDBLOCK || err == SOCK_INTR ||
          err == SOCK_TIMEDOUT   || err == SOCK_INPROGRESS))
      break;	/* some non-recoverable socket error */
    }
  if (ret <= 0)
    {
    SOCK_LOG_NERR2 ("domsock %d: recvmsg() failed, errno = %d", fd, err);
    return (ret);	/* error we can't handle	*/
    }
  
#if OLD_WAY
  /* DEBUG: uses msg_accrights. see book if we ever need it. */
#else
  if ((cmptr = CMSG_FIRSTHDR(&msg)) != NULL &&
      cmptr->cmsg_len == CMSG_LEN(sizeof(int)))
    {
    if (cmptr->cmsg_level != SOL_SOCKET)
      {
      SOCK_LOG_NERR1 ("domsock %d: cmsg_level != SOL_SOCKET", fd);
      *recvfd = -1; /* DEBUG: error. Book uses err_quit.*/
      }
    else if (cmptr->cmsg_type != SCM_RIGHTS)
      {
      SOCK_LOG_NERR1 ("domsock %d: cmsg_type != SCM_RIGHTS", fd);
      *recvfd = -1; /* DEBUG: error. Book uses err_quit. */
      }
    else
      *recvfd = *((int *) CMSG_DATA(cmptr));
    }
  else
    *recvfd = -1;	/* descriptor was not passed	*/
#endif
  if (*recvfd == -1)
    SOCK_LOG_NERR1 ("domsock %d: DID NOT receive socket handle from RFC1006_LISTENER task", fd);
  else
    SOCK_LOG_FLOW2 ("domsock %d: received socket handle = %d from RFC1006_LISTENER task",
                    fd, *recvfd);
  return (ret);
  }

/************************************************************************/
/*			check_domsock					*/
/* This function checks if the there are any events pending from	*/
/* RFC1006_LISTENER task.						*/
/* Note that this function does not non-blocking select.		*/
/************************************************************************/
ST_RET check_domsock (int domsock)
  {
fd_set rset, allset;
int nready;
int maxfd = 0;
struct timeval stTimeVal;

  if (domsock == INVALID_SOCKET)
    return (SD_FALSE);

  FD_ZERO (&allset);
  FD_SET (domsock, &allset);
  maxfd = max (maxfd, domsock);
  
  rset = allset;
  /* 0 timeout on select. Don't want to wait here.	*/
  stTimeVal.tv_sec  = 0;
  stTimeVal.tv_usec = 0;
  nready = select (maxfd + 1, &rset, NULL, NULL,  &stTimeVal);
  if (nready > 0 && FD_ISSET (domsock, &rset))
    return (SD_TRUE);
  return (SD_FALSE);
  }

/************************************************************************/
/*			rfc1006_listener_connect			*/
/* Connects to the UNIX domain socket of the RFC1006 Listener task.	*/ 
/* Stores the connected socket handle at the address pointed to by	*/
/* domsock.								*/
/************************************************************************/
ST_RET rfc1006_listener_connect (SOCKET *domsock)
  {
struct sockaddr_un sun;
ST_ULONG nonblock_on=1;	/* CRITICAL: must be non-zero to enable non-blocking*/
int retcode;
  
  *domsock = socket (AF_LOCAL, SOCK_STREAM, 0);	/*DEBUG: why does some code use AF_UNIX */
  if (*domsock == INVALID_SOCKET)
    {
    SOCK_LOG_ERR1 ("Cannot create UNIX domain socket(), errno=%d", SOCKET_ERRORNO);
    return (SD_FAILURE);
    }

  sun.sun_family = AF_LOCAL;
  if (strlen (listenerIPCDir) == 0)
    sprintf (sun.sun_path, "%s/%s", RFC1006_LISTENER_IPC_PATH, RFC1006_LISTENER_DOMSOCK);
  else
    /* use the IPC directory that user set with call to setListenerIPCDir	*/
    sprintf (sun.sun_path, "%s/%s", listenerIPCDir, RFC1006_LISTENER_DOMSOCK);
  retcode = connect (*domsock, (struct sockaddr *) &sun, sizeof (sun));
  if (retcode == 0)
    {
    SOCK_LOG_FLOW2 ("domsock %d: connected to RFC1006_LISTENER task (DomSockFile=%s)",
                    *domsock, sun.sun_path);
    /* make the socket non-blocking */
    if (ioctlsocket (*domsock, FIONBIO, &nonblock_on) == -1)
      SOCK_LOG_ERR2 ("domsock %d: cannot set socket to non-blocking mode, errno = %d.",
                      *domsock, SOCKET_ERRORNO);
    }
  else
    {
    SOCK_LOG_ERR3 ("domsock %d: cannot connect() to RFC1006_LISTENER task (DomSockFile=%s), errno=%d, closing socket.",
                   *domsock, sun.sun_path, SOCKET_ERRORNO);
    CLOSE_SOCKET (*domsock);
    *domsock = INVALID_SOCKET;
    }

  return (retcode);
  }

/************************************************************************/
/*			sockAcceptFromListenerTask			*/
/************************************************************************/
ST_RET sockAcceptFromListenerTask (SOCKET hNewSock, 
	char *tpkt_buf,	/* ptr to TP0 connect.ind received from rfc1006_listener */
	int tpkt_len)
  {
ST_RET           rc;
GEN_SOCK_CONFIG  sockCfg;
GEN_SOCK        *pSock;

#if !defined(_WIN32)
  if (hNewSock >= FD_SETSIZE)
    {	/* Can't use this socket because illegal to use in "select" call*/
    SOCK_LOG_ERR1 ("sockAcceptFromListenerTask: socket num %d > FD_SETSIZE", hNewSock);
    CLOSE_SOCKET (hNewSock);
    return (SD_FAILURE);
    }
#endif

  /* Usually get sockCfg from pListenSock, but don't have that here, so just init local var*/
  rc = _sockSetDefaults (&sockCfg);

  /* OK, we have a go ... */
  pSock = _sockAllocSock (GS_ROLE_CALLED, GS_STATE_CONNECTED, hNewSock, &sockCfg);
  pSock->listenSocket = NULL;	/* "listenSocket" not used with rfc1006_listener task	*/

  SOCK_LOG_FLOW2 ("Socket %08lx: new TCP connection passed from RFC1006_LISTENER, socket handle = %d",
                  pSock, hNewSock);

  /* Set callingAddr and callingAddrLen.	*/
  pSock->callingAddrLen = sizeof (SOCKADDR_IN);
  if (sockGetRemAddrInfo (pSock, &pSock->callingAddr, NULL, NULL) != SD_SUCCESS)
    {
    SOCK_LOG_ERR1 ("Socket %08lx: error getting remote address info", pSock);
    }

  /* only non-secured TCP connections */
  rc = (*pSock->sockCfg.uSockConnect)(pSock);

  if (rc == SD_SUCCESS)
    _sockAddSock (pSock);       /* Add to a service list */
  else
    {
    CLOSE_SOCKET (hNewSock);
    chk_free (pSock);
    }

  SOCK_LOG_FLOW2 ("Socket %08lx: first packet received len = %d", pSock, tpkt_len);

  /* Allocate pSock->sockData and copy packet data to it.	*/
  (*pSock->sockCfg.uSockRxBufAlloc) (pSock, tpkt_len, &pSock->sockData);
  memcpy (pSock->sockData->data, tpkt_buf, tpkt_len);
  pSock->sockData->dataLen = tpkt_len;
  pSock->sockData->result = SD_SUCCESS;

  /* Pass packet up to user just like normal packet.	*/
  (*pSock->sockCfg.uSockRx)(pSock, pSock->sockData);

  return (SD_SUCCESS);
  }

/************************************************************************/
/*			rfc1006_listener_event				*/
/************************************************************************/
ST_BOOLEAN rfc1006_listener_event (ST_VOID)
  {
char tpkt_buf [1024];	/* this buffer is big enough for TP0 CR	(per JRB) */
int tpkt_len;
int recv_ret;
ST_RET retcode;
SOCKET hSockConnected;
RFC1006_IPC_MSG ipc_msg;
char dummy_byte;	/* one byte msg to read with recvwait_fd	*/

ST_BOOLEAN activityFlag = SD_FALSE;	/* assume no events processed	*/

  if (check_domsock (domsock_listener))
    {	
    /* received msg on domain socket. Process it completely here.	*/
    /* receiwait & recvwait_fd read TP0 connect.ind pdu from the listener task.
     * It also gets the socket handle in hSockConnected.
     */
    SOCK_LOG_FLOW1 ("domsock %d: receiving msg from RFC1006_LISTENER...", domsock_listener);
    recv_ret = recvwait (domsock_listener, &ipc_msg, sizeof (RFC1006_IPC_MSG), 0);
    if (recv_ret == sizeof (RFC1006_IPC_MSG))
      {			/* NOTE: other opcodes maybe implemeted later	*/
      if (ipc_msg.opcode != RFC1006_IPC_OP_CONNECT)
        {
        SOCK_LOG_ERR2  ("domsock %d: received invalid opcode=%u",
                        domsock_listener, (ST_UINT) ipc_msg.opcode);
        return (activityFlag);
        }
      /* recvwait_fd waits for the socket handle in hSockConnected.	*/
      recv_ret = recvwait_fd (domsock_listener, &dummy_byte, 1, &hSockConnected);
      if (recv_ret > 0)
        {
        assert (recv_ret == 1);	/* must ALWAYS be this size	*/
        /* This recvwait reads TP0 connect.ind pdu from the listener task.*/
        /* NOTE: read (data_len-1) because 1 byte already read with recvwait_fd.*/
        assert (ipc_msg.data_len-1 <= sizeof (tpkt_buf));
        tpkt_len = recv_ret = recvwait (domsock_listener, tpkt_buf, ipc_msg.data_len-1, 0);
        if (tpkt_len > 0 && hSockConnected >= 0)
          {
          /* rfc1006_listener task already did the "accept".	*/
          /* This funct should get the whole machine running.	*/
          retcode = sockAcceptFromListenerTask (hSockConnected, tpkt_buf, tpkt_len);
          activityFlag = SD_TRUE;
          }
        }
      }

/* DEBUG: In the future we could add code to reconnect to the RFC1006_LISTENER task	*/
/*         and bind our selectors. For now just let the application to continue working.*/
    if (recv_ret == 0)
      {
      SOCK_LOG_ERR1 ("domsock %d: recvwait() detected RFC1006_LISTENER socket disconnect", domsock_listener);
      CLOSE_THIS_SOCKET(domsock_listener);
      }
    else if (recv_ret < 0)
      {
      SOCK_LOG_ERR2 ("domsock %d: recvwait() detected error (errno=%d), closing RFC1006_LISTENER socket",
                     domsock_listener, SOCKET_ERRORNO);
      CLOSE_THIS_SOCKET(domsock_listener);
      }
    }
  return (activityFlag);
  }
#endif  /* defined(MMSEASE_MOSI) */  

	/*----------------------------------------------*/
	/*	Initialization / Cleanup		*/
	/*----------------------------------------------*/

/************************************************************************/
/*			np_init						*/
/* NOTE: max_num_conns arg used only by listen sockets.			*/
/************************************************************************/
ST_RET np_init (ST_INT max_num_conns)
  {
ST_RET rc;
ST_INT i;

  SOCK_LOG_FLOW1 ("np_init: initializing Network layer ... TCP max_num_conns = %d.", max_num_conns);

  /* Create "TCP" Event Semaphore.	*/
#if defined(_WIN32)
  if (!(hTcpEvent = gs_get_event_sem (SD_FALSE)))
    {
    SOCK_LOG_ERR0 ("np_init: error creating TCP Event Semaphore.");
    return (SD_FAILURE);
    }
#endif
#if defined(GENSOCK_THREAD_SUPPORT)
  rc = gs_mutex_create (&listsMutex);
  if (rc != SD_SUCCESS)
    {
    SOCK_LOG_ERR1 ("np_init: create listsMutex failed, rc=%d", rc);
    return (rc);
    }
#endif

  /* initialize gensock2 before calling any of the socket functions */ 
  rc = sockStart ();
  if (rc != SD_SUCCESS)
    {
    SOCK_LOG_ERR1 ("np_init: sockStart() failed, rc=%d", rc);
#if defined(_WIN32)
    gs_free_event_sem (hTcpEvent);
#endif
#if defined(GENSOCK_THREAD_SUPPORT)
    gs_mutex_destroy (&listsMutex);
#endif
    return (rc);
    }

#if defined(MMSEASE_MOSI)
  if ((rc = sockCreateWakeupSockets (
                                  tcpEventWakeupPortBase, tcpEventWakeupPortRange,
                                  &tcpEventWakeupPort,
                                  &hTcpEventSender, &mms_event_fd)) != SD_SUCCESS)
    {
#if defined(GENSOCK_THREAD_SUPPORT)
    gs_mutex_destroy (&listsMutex);
#endif
    sockEnd ();
    return (rc);
    }
#endif /* defined(MMSEASE_MOSI) */

  /* start the security components */
  rc = sSecStart (&sockCtx.secCfg);
  if (rc != SD_SUCCESS)
    {
    SOCK_LOG_ERR1 ("np_init: sSecStart() failed, rc=%d", rc);
    _sockClean ();
    return (rc);
    }
 
#if defined(MMSEASE_MOSI)
  /* MMSEASE_MOSI uses the RFC1006_LISTENER task to listen for TCP connections,	*/
  /* but it is not required to do so. Instead the application could listen for	*/
  /* TCP connections itself if it is the only RFC1006 port listener in the system.*/
  /* This is an undocumented option that maybe exposed in the future to		*/
  /* selected customers when need arises.					*/
  if (use_rfc1006_listener_task)
    {
    /* NOTE: if RFC1006_LITENER task is used then the UNIX domain socket will	*/
    /*       handle only non-secure connections.				*/
    rc = rfc1006_listener_connect (&domsock_listener);
    if (rc != SD_SUCCESS)
      _sockClean ();
    return (rc);
    }
#endif /* defined(MMSEASE_MOSI) */
  /* If !use_rfc1006_listener_task, continue with default code.			*/
#if !defined(MMSEASE_MOSI)
  /* only MMS_LITE configures num_called */
  if (mvl_cfg_info->num_called)
#endif
    {
    /* start listening for non-secured connections from remotes		*/
    if (!sockCtx.secCfg->secureModeEnabled || sockCtx.secCfg->encryptReqCalled == SD_FALSE)
      {
      rc = _sockInitListen (SOCK_LISTEN_NON_SSL, 0, max_num_conns);
      if (rc != SD_SUCCESS)
        {
        _sockClean ();
        return (rc);
        }
      }

    /* start listening for secured connections from remotes (multiple ports maybe configured)	*/
    if (sockCtx.secCfg->secureModeEnabled)
      {
      for (i=0; i<sockCtx.secCfg->numSslListenPorts; ++i)
        {
        rc = _sockInitListen (SOCK_LISTEN_SSL, i, max_num_conns);
        if (rc != SD_SUCCESS)
          {
          rc = _sockClean ();
          return (SD_FAILURE);
          }
        }
      }
    }

  if (rc == SD_SUCCESS)
    SOCK_LOG_FLOW0 ("np_init: initialization successful.");

  return (rc);
  }

/************************************************************************/
/*			_sockSetDefaults				*/
/*----------------------------------------------------------------------*/
/* Initialize socket cfg params (used for secure/non-secure connections)*/
/************************************************************************/
static ST_RET _sockSetDefaults (GEN_SOCK_CONFIG *sockCfg)

{ 
ST_RET rc = SD_SUCCESS;

  SOCK_LOG_FLOW0 ("in _sockSetDefaults()");

  memset (sockCfg, 0, sizeof (GEN_SOCK_CONFIG));	/* start clean	*/

  /* set socket parameters */

  sockCfg->hdrSize     = RFC1006_HEAD_LEN;	/* RFC1006 header len	*/

  /* set sockopt parameters */
  sockCfg->setSockOpts = SD_TRUE;
  sockCfg->noDelay     = SD_TRUE;
  sockCfg->keepAlive   = SD_TRUE;
  sockCfg->reuseAddr   = SD_TRUE;  	/* SO_REUSEADDR for quick restart */
  sockCfg->rcvBufSize  = 0;		/* use default socket buffer size */
  sockCfg->sndBufSize  = 0;		/* use default socket buffer size */

  sockCfg->pauseRecv   = SD_FALSE;	/* used to apply back pressure	  */
  sockCfg->listenBacklog = 0;		/* if 0,  SOMAXCONN used	  */

  /* set callback funcs for non-secured connections from remotes	*/
  sockCfg->uSockConnect    = &_uSockConnectInd;
  sockCfg->uSockDisconnect = &_uSockDisconnectInd;
  sockCfg->uSockRx         = &_uSockRxInd;
  sockCfg->uSockWritable   = &_uSockWritable;
  sockCfg->uSockHunt       = &_uSockHunt;
  sockCfg->uSockRxBufAlloc = &_uSockDataAlloc;
  sockCfg->uSockTxBufFree  = &_uSockDataFree;

  /*  sockCfg->recvEvent    = not used				*/
  /*  sockCfg->usr1         = not used				*/

  return (rc);
}

/************************************************************************/
/*			_sockInitListen					*/
/*----------------------------------------------------------------------*/
/* Initialize listen socket. 						*/
/************************************************************************/
static ST_RET _sockInitListen (ST_UINT    type,
			       ST_UINT    idx,
			       ST_INT     max_num_conns)

{ 
ST_RET          rc;
GEN_SOCK_CONFIG sockCfg;
ST_UINT16       listenPort;
ST_UINT         maxActive;
GEN_SOCK      **pListenSock;

  SOCK_LOG_FLOW0 ("in _sockInitListen()");

  /* set socket parameters */

  rc = _sockSetDefaults (&sockCfg);

  if (type == SOCK_LISTEN_SSL)
    {
    /* set callback functions for secure connections from remotes */
    setGenSockSSL (&sockCfg); /* sets sockCfg.secEnable=SD_TRUE & secure fun ptrs */
    listenPort  =  sockCtx.secCfg->sslListenPorts[idx];
    maxActive   =  max_num_conns;
    pListenSock = &sockCtx.remListenSockSSL[idx];
    }
  else
    {
    /* SOCK_LISTEN_NON_SSL */
    if (tp0_cfg.rfc1006_listen_port)
      listenPort  =  tp0_cfg.rfc1006_listen_port;
    else
      listenPort  =  IPPORT_RFC1006;		/* use the default port */
    maxActive   =  max_num_conns;
    pListenSock = &sockCtx.remListenSock;
    }

  /* init the listening socket */
  rc = sockInitListen (&sockCfg, listenPort,tp0_cfg.listen_addr, maxActive, pListenSock);
  if (rc != SD_SUCCESS)
    {
    SOCK_LOG_ERR3 ("sockInitListen() failed for port=%u, rc=%d %s",
                 (ST_UINT) listenPort, rc, (rc== SOCK_EADDRINUSE) ? "(port already used)" : "");
    *pListenSock = NULL;	/* need to be set if bind fails	*/
    return (SD_FAILURE);
    }

  SOCK_LOG_FLOW2 ("lisSocket %08lx: _sockInitListen() initialized Port=%u",
                 *pListenSock, (ST_UINT) listenPort);

  return (SD_SUCCESS);
}

/************************************************************************/
/*			_sockClean					*/
/************************************************************************/
static ST_RET _sockClean (ST_VOID)
{
ST_RET rc;
ST_INT i;

  SOCK_LOG_FLOW0("in _sockClean()");

/* CRITICAL: release resources in reverse order.	*/

  /* close all listen sockets */
  if (sockCtx.secCfg)
    for (i=0; i<sockCtx.secCfg->numSslListenPorts; ++i)
      if (sockCtx.remListenSockSSL[i])
        {
        SOCK_LOG_FLOW2("lisSocket %08lx: closing listening port=%d",
                      sockCtx.remListenSockSSL[i], sockCtx.secCfg->sslListenPorts[i]);
        rc = sockClose (sockCtx.remListenSockSSL[i]);
	}

  if (sockCtx.remListenSock)
    {
    SOCK_LOG_FLOW1("Socket %08lx: closing RFC1006 listening port", sockCtx.remListenSock);
    rc = sockClose (sockCtx.remListenSock);
    }

  /* terminate Security Manager  */
  rc = sSecEnd ();

  /* cleanup gensock2 resources, terminate threads,... */
  rc = sockEnd ();

  /* free events and mutexes */
#if defined(_WIN32)
  gs_free_event_sem (hTcpEvent);
#endif
#if defined(MMSEASE_MOSI)
  CLOSE_THIS_SOCKET(domsock_listener);
  CLOSE_THIS_SOCKET(hTcpEventSender);
  CLOSE_THIS_SOCKET(mms_event_fd);
#endif
#if defined(GENSOCK_THREAD_SUPPORT)
  gs_mutex_destroy (&listsMutex);
#endif

  return (SD_SUCCESS);
}

/************************************************************************/
/*			np_end						*/
/* This function will terminate the operation of the Network layer	*/
/*									*/
/* Parameters:								*/
/*	ST_VOID			none					*/
/*									*/
/* Return:								*/
/*	SD_SUCCESS (0)		if termination successful		*/
/*	error code		otherwise				*/
/************************************************************************/
ST_RET np_end (ST_VOID)
  {
ST_RET rc;
USER_SOCK_IND_CTRL *sdi;

#if defined(MMSEASE_MOSI)
  /* disconnect domain socket to avoid incoming connections	*/
  if (use_rfc1006_listener_task)
    CLOSE_THIS_SOCKET(domsock_listener);
#endif

  /* Finish processing of disconnect events. Ignore all other events.	*/
  sMsSleep (100);	/* let other threads finish disconnects		*/
  while (sockIndList != NULL)
    {
    GSOCK_MUTEX_LOCK (&listsMutex);
    sdi = list_get_first (&sockIndList);
    GSOCK_MUTEX_UNLOCK (&listsMutex);
    if (sdi->indType == SOCK_IND_DISCONNECT)
      {
      SOCK_LOG_FLOW1 ("np_end: Socket %08lx: processing Event Indication IndType=DISCONNECT.",
                sdi->pSock);
      _processDisconnectInd (sdi->pSock);
      }
    else
      SOCK_LOG_FLOW3 ("np_end: Socket %08lx: IGNORING Event Indication IndType=%d (%s).",
                sdi->pSock, sdi->indType,
                (sdi->indType < sizeof(indTypeStr)) ? indTypeStr[sdi->indType] : "UNKNOWN");

    chk_free (sdi);
    }	/* end "while (sockIndList!=NULL)"	*/

  rc = _sockClean ();

  return (rc);
  }

	/*----------------------------------------------*/
	/*	Event/Indication Handling		*/
	/*----------------------------------------------*/

#if defined(MMSEASE_MOSI)
ST_VOID drain_wakeup_sock (ST_VOID)
  {
ST_CHAR dataBucket[256];
ST_INT  recvRet;
ST_INT  err;

  /* Non-blocking receive, dump wakeup data */
  if (mms_event_fd != INVALID_SOCKET)
    {
    recvRet = recv (mms_event_fd, dataBucket, sizeof (dataBucket), 0);
    if (recvRet > 0)
      {
      SOCK_LOG_FLOW2 ("Received %d wakeup bytes, byte[0]=%d",
                    recvRet, (ST_UINT) ((ST_UCHAR) dataBucket[0]));
      }
    else  if (recvRet == 0)
      {
      SOCK_LOG_ERR0 ("ERROR: Wakeup socket disconnected");
      CLOSE_THIS_SOCKET(mms_event_fd);
      }
    else
      {
      err = SOCKET_ERRORNO;
      if (err == SOCK_WOULDBLOCK || err == SOCK_INTR ||
          err == SOCK_TIMEDOUT   || err == SOCK_INPROGRESS)
        {
        /* recoverable error or nothing received */
        }
      else
        {
        SOCK_LOG_ERR2 ("Wakeup socket error, recv() returned %d, errno = %d",
                       recvRet, err);
        CLOSE_THIS_SOCKET(mms_event_fd);
        }
      }
    }
  }
#endif /* defined(MMSEASE_MOSI) */

/************************************************************************/
/*			np_event					*/
/* This function is called to process network events.			*/
/************************************************************************/
ST_BOOLEAN np_event (ST_VOID)
  {
USER_SOCK_IND_CTRL *sdi;
ST_BOOLEAN activityFlag = SD_FALSE;	/* assume no events processed	*/

#if defined(MMSEASE_MOSI)
  if (use_rfc1006_listener_task)
    rfc1006_listener_event ();
#endif	/* defined(MMSEASE_MOSI) */

#if !defined(GENSOCK_THREAD_SUPPORT)
  /* Service all sockets.						*/
  /* NOTE: this may add "many" entries to the linked list.		*/
  /* User should have already waited for event, so use timeout=0 here.	*/
  sockServiceAll (0);	/* arg is timeout in milliseconds*/
#endif	/* !GENSOCK_THREAD_SUPPORT	*/

#if defined(MMSEASE_MOSI)
  drain_wakeup_sock ();
#endif

  /* CRITICAL: Get one and only one entry off linked list. If we get more,*/
  /* MVL queue fills up, and user can't process other events, including TP4.*/
  if (sockIndList != NULL)
    {
    activityFlag = SD_TRUE;		/* 1 event processed	*/
    GSOCK_MUTEX_LOCK (&listsMutex);
    sdi = list_get_first (&sockIndList);
    /* check if we need to enable reception of data (we have flow control to	*/
    /* prevent excessive memory allocations when data messages are received	*/
    /* faster than the application can process)					*/
    if (sdi->indType == SOCK_IND_RXDATA)
      {
      SOCK_INFO *sock_info = sdi->pSock->sockCfg.usr2; /* get (SOCK_INFO *) from GEN_SOCK	*/
      if (sock_info->recvCnt > 0)
        --sock_info->recvCnt;
      if (sock_info->recvCnt <= SOCK_RX_QUE_LOW_MARK && sdi->pSock->sockCfg.pauseRecv == SD_TRUE)
        {
        sdi->pSock->sockCfg.pauseRecv = SD_FALSE;
        SOCK_LOG_FLOW2 ("Socket %08lx: recvCnt=%u setting pauseRecv=SD_FALSE",
                         sdi->pSock, sock_info->recvCnt);
        sockServiceWakeAll ();
	}
      }
    GSOCK_MUTEX_UNLOCK (&listsMutex);
    SOCK_LOG_FLOW3 ("Socket %08lx: processing Event Indication IndType=%d (%s).",
                sdi->pSock, sdi->indType,
                (sdi->indType < sizeof(indTypeStr)) ? indTypeStr[sdi->indType] : "UNKNOWN");

    switch (sdi->indType)
      {
      case SOCK_IND_CONNECT:
        _processConnectInd (sdi->pSock);
      break;

      case SOCK_IND_CONNECT_DONE:
        _processConnectDone (sdi->pSock);
      break;

      case SOCK_IND_DISCONNECT:
        _processDisconnectInd (sdi->pSock);
      break;

      case SOCK_IND_RXDATA:
        _processRxInd (sdi->pSock, sdi->sockData);
      break;

      default:
        assert (0);	/* Unknown indType	*/
      }
    chk_free (sdi);
    }	/* end "if (sockIndList!=NULL)"	*/

  /* we have to take care of rekeying every once a while, since this	*/
  /* function is called periodically (at least once every 1 sec) we	*/
  /* use it to do the job						*/
  _handleRekeying ();

  return (activityFlag);
  }

/************************************************************************/
/*			_setSecInfo					*/
/************************************************************************/
static ST_RET _setSecInfo (GEN_SOCK *pSock, S_SEC_ENCRYPT_CTRL *encrypt_ctrl)
{
ST_RET  rc;

  rc = sSecGetCipherSuite (pSock, &encrypt_ctrl->u.ssl.cipherSuite);
  if (rc != SD_SUCCESS)
    {
    SOCK_LOG_NERR2 ("Socket %08lx: failed to obtain Cipher Suite (rc=%d)", pSock, rc);
    return (rc);
    }

  rc = sSecGetCertCtrl (pSock, &encrypt_ctrl->u.ssl.sslCert);
  if (rc == SD_SUCCESS)
    {
    /* SD_SUCCESS means that this is a secured connection	*/
    encrypt_ctrl->encryptMode = S_SEC_ENCRYPT_SSL;

    /* if the remote certificate is not config the function above may return	*/
    /* NULL for the sslCert pointer						*/
    if (encrypt_ctrl->u.ssl.sslCert)
      encrypt_ctrl->u.ssl.sslCertMatched = SD_TRUE;
    else
      encrypt_ctrl->u.ssl.sslCertMatched = SD_FALSE;
    }
  else
    SOCK_LOG_NERR2 ("Socket %08lx: failed to obtain Certificate Ctrl (rtn=%d)", pSock, rc);

  return (rc);
}

/************************************************************************/
/*			_processConnectInd				*/
/* Accepted new socket connection, let user know.			*/
/************************************************************************/
static ST_VOID _processConnectInd (GEN_SOCK *pSock)
  {
ST_RET              rc;
SOCK_INFO          *sock_info;
S_SEC_ENCRYPT_CTRL *encrypt_ctrl;

  /* For a listening socket we will attach the GEN_SOCK to our user ctrl*/
  /* Pass (GEN_SOCK *) instead of SOCKET as first arg.			*/
  /* This saves (GEN_SOCK *) in SOCK_INFO.				*/
  sock_info = sock_info_alloc2 (pSock, SOCK_STATE_ACCEPTED,
                               INVALID_CONN_ID);
  sock_info->ip_addr = pSock->callingAddr.sin_addr.s_addr; /* Save remote IP addr	*/
  pSock->sockCfg.usr2 = sock_info;			   /* Save (SOCK_INFO *) in GEN_SOCK*/
  encrypt_ctrl = &sock_info->encrypt_ctrl;

  /* if secured connection extract encryption info */
  if (pSock->sockCfg.secEnable)
    {
    rc = _setSecInfo (pSock, encrypt_ctrl);
    if (rc != SD_SUCCESS)
      {
      pSock->sockCfg.usr2 = NULL;	/* to prevent use of invalid sock_info	*/
      sock_info_free (sock_info);
      sockClose (pSock);
      return;
      }
    sock_info->rekeyTime = sGetMsTime() + SOCK_REKEY_TIME;
    /* add sock_info to list of secured sockets */
    GSOCK_MUTEX_LOCK (&listsMutex);
    list_add_last (&secureSockList, sock_info);
    GSOCK_MUTEX_UNLOCK (&listsMutex);
    }

  handle_accepted_conn (sock_info);
  }

/************************************************************************/
/*			handle_accepted_conn				*/
/************************************************************************/
ST_VOID handle_accepted_conn (SOCK_INFO *sock_info)
  {
  /* User only cares about T-CONNECT.ind.  Just log this.		*/
  SOCK_LOG_RX1 ("N-CONNECT.ind:  sock_info = 0x%X", sock_info);
  sock_info->state = SOCK_STATE_CONNECTED;
  }

/************************************************************************/
/*			_processConnectDone				*/
/* Socket connection established, let user know.			*/
/************************************************************************/
static ST_VOID _processConnectDone (GEN_SOCK *pSock)
  {
ST_RET              rc;
SOCK_INFO          *sock_info = pSock->sockCfg.usr2; /* get (SOCK_INFO *) from GEN_SOCK	*/
S_SEC_ENCRYPT_CTRL *encrypt_ctrl;

  assert (sock_info);
  sock_info->genSock = pSock;	/* CRITICAL: save pSock now	*/

  /* if secured connection extract encryption info */
  if (pSock->sockCfg.secEnable)
    {
    encrypt_ctrl = &sock_info->encrypt_ctrl;
    rc = _setSecInfo (pSock, encrypt_ctrl);
    if (rc != SD_SUCCESS)
      {
      sockClose (pSock);
      return;
      }
    sock_info->rekeyTime = sGetMsTime() + SOCK_REKEY_TIME;
    /* add sock_info to list of secured sockets */
    GSOCK_MUTEX_LOCK (&listsMutex);
    list_add_last (&secureSockList, sock_info);
    GSOCK_MUTEX_UNLOCK (&listsMutex);
    }

  /* it is possible that if the connection took long time then the application 	*/
  /* called already np_disconnect_req						*/
  if (sock_info->state == SOCK_STATE_CONNECT_CANCELLED)
    sockClose (pSock);	/* couldn't call this function from np_disconnect_req	*/
  else if (sock_info->state == SOCK_STATE_CONNECTING)
    handle_connect_success (sock_info);
  else
    SOCK_LOG_ERR2 ("Socket %08lx: _processConnectDone invalid state=%d",
                  pSock, sock_info->state);
  }

/************************************************************************/
/*			handle_connect_success				*/
/************************************************************************/
ST_VOID handle_connect_success (SOCK_INFO *sock_info)
  {
  /* Pass up N-CONNECT.cnf+ to user.	*/          
  SOCK_LOG_RX1 ("N-CONNECT.cnf+ (pos): user_conn=%d", sock_info->user_conn_id);
  np_connect_cnf_pos (sock_info, sock_info->user_conn_id);
  sock_info->state = SOCK_STATE_CONNECTED;
  }

/************************************************************************/
/*			_processDisconnectInd				*/
/************************************************************************/
static ST_VOID _processDisconnectInd (GEN_SOCK *pSock)
  {
SOCK_INFO *sock_info = pSock->sockCfg.usr2;

  if (pSock->sockCfg.secEnable)
    {
    if (sock_info)
      {
      /* del sock_info from list of secured sockets */
      GSOCK_MUTEX_LOCK (&listsMutex);
      list_unlink (&secureSockList, sock_info);
      GSOCK_MUTEX_UNLOCK (&listsMutex);
      }
    else
      {
      /* in this case a remote node attempted to connect on a secured port	*/
      /* but for some SSL reason the socket connection need to be terminated	*/
      if (!pSock->readyToFree)	/* if not free already */
        {
        sockClose (pSock);
        sockFree (pSock);
        }
      return;	/* can't do anything else	*/
      }
    }

  if (sock_info)
    {
    /* If we disconnected, don't call handle_disconnect.	*/
    if (!(sock_info->state == SOCK_STATE_DISCONNECTING ||
          sock_info->state == SOCK_STATE_CONNECT_CANCELLED))
      handle_disconnect (sock_info);
  
    sock_info_free (sock_info);
    }
  else
    SOCK_LOG_ERR1 ("Socket %08lx: _processDisconnectInd sock_info=NULL", pSock);

  sockFree (pSock);	/* Totally done with this socket now.	*/
  }

/************************************************************************/
/*			handle_disconnect				*/
/************************************************************************/
ST_VOID handle_disconnect (SOCK_INFO *sock_info)
  {
  SOCK_LOG_RX2 ("N-DISCONNECT.ind:  sock_info = 0x%X, user_conn = %d",
          sock_info, sock_info->user_conn_id);
  np_disconnect_ind (sock_info);
  }

/************************************************************************/
/*			_processRxInd					*/
/************************************************************************/
static ST_VOID _processRxInd (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData)
  {
  /* data is only valid if result==SD_SUCCESS	*/
  if (sockData->result == SD_SUCCESS)
    {
    /* rxData->data includes 4-byte RFC-1006 header. That's what handle_data wants.*/
    assert (sockData->dataLen <= 65535);	/* RFC-1006 limit	*/
    handle_data ((SOCK_INFO *)pSock->sockCfg.usr2, sockData->data,
                 (ST_UINT16)sockData->dataLen);
    }
  _uSockDataFree (pSock, sockData);
  }

/************************************************************************/
/*			handle_data					*/
/* Parameters:								*/
/* 	sock_info	ptr to socket tracking struct			*/
/*	tpkt_ptr	ptr to RFC1006 TPKT.				*/
/*	tpkt_len	len of RFC1006 TPKT.				*/
/************************************************************************/
ST_VOID handle_data (SOCK_INFO *sock_info, ST_UCHAR *tpkt_ptr, ST_UINT16 tpkt_len)
  {
  SOCK_LOG_RX3 ("N-DATA.ind:  sock_info = 0x%X, user_conn = %d tpkt_len = %d",
     sock_info, sock_info->user_conn_id, tpkt_len);
  SOCK_LOG_RXH (tpkt_len, tpkt_ptr);
  if (g_npTrafficHook != NULL)
    g_npTrafficHook ("RX", tpkt_ptr, (ST_INT) tpkt_len);
  np_data_ind (sock_info, tpkt_ptr, tpkt_len);
  }

	/*----------------------------------------------*/
	/*	Connection Request / Indication		*/
	/*----------------------------------------------*/

/************************************************************************/
/*			np_connect_req					*/
/* RETURNS:								*/
/*	SOCK_INFO *	ptr to socket info for new socket,  OR		*/
/*			NULL if connect fails immediately.		*/
/************************************************************************/
SOCK_INFO *np_connect_req (ST_LONG user_conn_id, ST_ULONG ipAddr, ST_UINT16 rem_port,
                           S_SEC_ENCRYPT_CTRL *encrypt_ctrl)
  {
ST_RET          rc;
SOCK_INFO      *sock_info;	/* new tracking struct for this conn.	*/
struct in_addr  sin_addr;	/* inet_ntoa needs this addr format	*/
ST_CHAR        *tmp_ptr;
ST_CHAR         addr_string [32];		/* local copy of addr	*/
GEN_SOCK_CONFIG sockCfg = {0};
ST_UINT16       port;
GEN_SOCK       *pGenSock;

  SOCK_LOG_TX1 ("N-CONNECT.req:        user_conn=%d", user_conn_id);

  /* MMS Lite stores IP Addr as ULONG. Must convert back to string.	*/
  sin_addr.s_addr = ipAddr;
  tmp_ptr = inet_ntoa (sin_addr);
  assert (strlen (tmp_ptr) < sizeof (addr_string));
  strcpy (addr_string, tmp_ptr);

  /* Must do this first, because connect ind callback may be called
   * before returning from sockInitCalling!
   */
  sock_info = sock_info_alloc2 (NULL, SOCK_STATE_CONNECTING, user_conn_id);


  /* setup rem socket params and connect to the rem IP Addr, Port	*/
  sockCfg.hdrSize     = RFC1006_HEAD_LEN;  /* RFC1006 header length	*/

  /* set sockopt parameters */
  sockCfg.setSockOpts = SD_TRUE;
  sockCfg.noDelay     = SD_TRUE;
  sockCfg.keepAlive   = SD_TRUE;
  sockCfg.reuseAddr   = SD_FALSE;  	/* SD_TRUE; */
  sockCfg.rcvBufSize  = 0;		/* use default socket buffer size */
  sockCfg.sndBufSize  = 0;		/* use default socket buffer size */

  sockCfg.pauseRecv     = SD_FALSE;	/* used to apply back pressure	  */
  sockCfg.listenBacklog = 0;		/* if 0,  SOMAXCONN used */

  /* set callback functions */
  sockCfg.uSockConnect    = &_uSockConnectDone;
  sockCfg.uSockDisconnect = &_uSockDisconnectInd;
  sockCfg.uSockRx         = &_uSockRxInd;
  sockCfg.uSockWritable   = &_uSockWritable;
  sockCfg.uSockHunt       = &_uSockHunt;
  sockCfg.uSockRxBufAlloc = &_uSockDataAlloc;
  sockCfg.uSockTxBufFree  = &_uSockDataFree;

  /*  sockCfg.recvEvent   = not used  */

  /* save our control ptr (used in callback functions) */
  sockCfg.usr2 = (ST_VOID *) sock_info;

  if (encrypt_ctrl->encryptMode == S_SEC_ENCRYPT_SSL)
    {
    /* secure connection requested, set the security functions hooks	*/
    setGenSockSSL (&sockCfg); /* sets sockCfg.secEnable=SD_TRUE & secure fun ptrs */
    port = encrypt_ctrl->u.ssl.port;
    }
  else
    {
    /* non-secured connection */
    if (rem_port)
      port = rem_port;			/* use configured remote port	*/
    else
      port = IPPORT_RFC1006; 
    }

  /* connect to Remote */
  /* NOTE: The callback may be called before 
   * sockInitCalling returns, so just save the (GEN_SOCK *) to "sock_info->genSock"
   * in the callback function (_uSockConnectInd).
   */
  SOCK_LOG_TX4 ("N-CONNECT.req:        sock_info=0x%X, connection pending to IP Address='%s' Port=%u %s",
                  sock_info, addr_string, port,
                  (encrypt_ctrl->encryptMode==S_SEC_ENCRYPT_SSL) ? "(SSL)" : "");

  rc = sockInitCalling (&sockCfg, port, addr_string, &pGenSock);
  /* DEBUG Note: the pGenSock may need to be in the SOCK_INFO struct */

  if (rc != SD_SUCCESS)
    {		/* failed, clean up	*/
    sock_info_free (sock_info);
    sock_info = NULL;
    }

  return (sock_info);
  }

/************************************************************************/
/*                      _uSockConnectDone                               */
/* This is gensock2 callback function called when socket connection	*/
/* to the remote has been established.					*/
/************************************************************************/

static ST_RET _uSockConnectDone (GEN_SOCK *pSock)
  {
  SOCK_LOG_FLOW1 ("Socket %08lx: in _uSockConnectDone()", pSock);

  _addSockInd (pSock, SOCK_IND_CONNECT_DONE, NULL);
  return (SD_SUCCESS);
  }

/************************************************************************/
/*                      _uSockConnectInd                                */
/* This is gensock2 callback function when a socket connection has been	*/
/* accepted from remote.						*/
/************************************************************************/

static ST_RET _uSockConnectInd (GEN_SOCK *pSock)
  {
ST_CHAR *SSLstr;

  if (pSock->sockCfg.secEnable)
    SSLstr = "SSL";
  else
    SSLstr = "";
  SOCK_LOG_FLOW4 ("Socket %08lx: in _uSockConnectInd(), received %s connection from IP Address=%s Port=%u",
    pSock, SSLstr, inet_ntoa (pSock->callingAddr.sin_addr), (ST_UINT) ntohs (pSock->callingAddr.sin_port));

  _addSockInd (pSock, SOCK_IND_CONNECT, NULL);
  return (SD_SUCCESS);
  }

	/*----------------------------------------------*/
	/*	Disconnection Request / Indication	*/
	/*----------------------------------------------*/

/************************************************************************/
/*			np_disconnect_req				*/
/* This function is called by the user to break connection		*/
/************************************************************************/

ST_RET np_disconnect_req (SOCK_INFO *sock_info)
  {
ST_RET retCode;
  SOCK_LOG_TX2 ("N-DISCONNECT.req:  sock_info = 0x%X, user_conn = %d",
     sock_info, sock_info->user_conn_id);


  if (sock_info->genSock == NULL)
    {
    /* this is the case when application issues connect request but calls disconnect	*/
    /* before the socket connection gets established (for example because of timeout).	*/
    SOCK_LOG_NERR3 ("N-DISCONNECT.req:  disconnect delayed (connect pending), sock_info = 0x%X, user_conn = %d, state = %d",
        sock_info, sock_info->user_conn_id, sock_info->state);
     /* change the state to avoid calling any transport functions from this point on 	*/
    sock_info->state = SOCK_STATE_CONNECT_CANCELLED;
    retCode = SD_FAILURE;
    }
  else
    {
    /* change the state to avoid calling any transport functions from this point on 	*/
    sock_info->state = SOCK_STATE_DISCONNECTING;
    retCode = sockClose (sock_info->genSock);
    }

  return (retCode);
  /* sock_info is not freed until _processDisconnectInd.	*/
  }

/************************************************************************/
/*                      _uSockDisconnectInd                             */
/* This is gensock2 callback function when socket gets disconnected or	*/
/* we call sockClose.							*/
/************************************************************************/
static ST_VOID _uSockDisconnectInd (GEN_SOCK *pSock)
  {
ST_CHAR   *errptr;
ST_INT     i;

  switch (pSock->disconnectReason)
    {
    case GS_DISCONNECT_CONNECT_FAILED:	errptr= "GS_DISCONNECT_CONNECT_FAILED"; break;
    case GS_DISCONNECT_USR_REFUSED:	errptr= "GS_DISCONNECT_USR_REFUSED"; break;
    case GS_DISCONNECT_SEND_FAILURE:	errptr= "GS_DISCONNECT_SEND_FAILURE"; break;
    case GS_DISCONNECT_RECV_FAILED:	errptr= "GS_DISCONNECT_RECV_FAILED"; break;
    case GS_DISCONNECT_ACCEPT_FAILED:	errptr= "GS_DISCONNECT_ACCEPT_FAILED"; break;
    case GS_DISCONNECT_CLOSED:		errptr= "GS_DISCONNECT_CLOSED"; break;
    case GS_DISCONNECT_TERMINATING:	errptr= "GS_DISCONNECT_TERMINATING"; break;

    case GS_DISCONNECT_UNKNOWN:
    default:				errptr= "GS_DISCONNECT_UNKNOWN"; break;
    }
  SOCK_LOG_FLOW2 ("Socket %08lx: in _uSockDisconnectInd() reason=%s", pSock, errptr);

  /* CRITICAL: deal with GS_ROLE_LISTENING now. This happens when server is
   * exiting. _processDisconnectInd may not be called again.
   */
  if (pSock->role == GS_ROLE_LISTENING)
    {
    if (pSock == sockCtx.remListenSock)
      {
      SOCK_LOG_FLOWC0 (" for non-secured RFC1006 listening port");
      sockCtx.remListenSock = NULL;
      }
    else
      {
      for (i=0; i<S_SSL_MAX_LISTEN_PORTS; ++i)
        {
        if (pSock == sockCtx.remListenSockSSL[i])
	  {
          SOCK_LOG_FLOWC1 (" for secured listening port=%d", sockCtx.secCfg->sslListenPorts[i]);
          sockCtx.remListenSockSSL[i] = NULL;
	  break;
	  }
        }
      }
    sockFree (pSock);
    return;
    }
  
  _addSockInd (pSock, SOCK_IND_DISCONNECT, NULL);
  }

	/*----------------------------------------------*/
	/*	Data Request / Indication		*/
	/*----------------------------------------------*/

/************************************************************************/
/* np_data_req								*/
/* Parameters:								*/
/*  eot			SD_TRUE if last TPDU msg in a SPDU.		*/
/* RETURN CODES:							*/
/*	SD_SUCCESS or SD_FAILURE					*/
/************************************************************************/
ST_RET np_data_req (SOCK_INFO *sock_info, ST_INT tpkt_len, ST_UCHAR *tpkt_ptr,
                    ST_BOOLEAN eot)
  {
GEN_SOCK_DATA *sockData;
ST_RET rc;

  assert (sock_info->genSock != NULL);

  /* check if queueing limit has been reached to prevent the excessive	*/
  /* growth of the outbound queue in gensock2.c				*/
  if (sockTxQueueGroupCntGet (sock_info->genSock) >= tp0_cfg.max_spdu_outst)
    {
    SOCK_LOG_ERR2 ("N-DATA.req:  sock_info = 0x%X, error sending (queue limit = %u reached)",
                   sock_info, tp0_cfg.max_spdu_outst);
    return (SD_FAILURE);
    }

  /* _uSockDataAlloc allocs "sockData" (plus space for data) and initializes it.*/
  _uSockDataAlloc (sock_info->genSock, tpkt_len, &sockData);
  memcpy (sockData->data, tpkt_ptr, tpkt_len);	/* copy the data	*/
  sockData->eot = eot;

  rc = sockTxMsg (sock_info->genSock, sockData);

  if (rc == SD_SUCCESS)
    {
    SOCK_LOG_TX3 ("N-DATA.req:  sock_info = 0x%X, user_conn = %d tpkt_len = %d",
       sock_info, sock_info->user_conn_id, tpkt_len);
    SOCK_LOG_TXH (tpkt_len, tpkt_ptr);
    if (g_npTrafficHook != NULL)
      g_npTrafficHook ("TX", tpkt_ptr, (ST_INT) tpkt_len);
    }
  else
    SOCK_LOG_ERR1 ("N-DATA.req:  sock_info = 0x%X, error sending", sock_info);

  return (rc);
  }

/************************************************************************/
/*			np_get_tx_queue_cnt				*/
/* Returns number of queued SPDUs. 					*/
/************************************************************************/
ST_UINT np_get_tx_queue_cnt (SOCK_INFO *sock_info)
  {
  assert (sock_info->genSock != NULL);
  return (sockTxQueueGroupCntGet (sock_info->genSock));
  }

/************************************************************************/
/*                      _uSockWritable                                  */
/* This function is called by gensock2 when the socket becomes writable.*/
/************************************************************************/
static ST_VOID _uSockWritable (GEN_SOCK *pSock)
  {
ST_RET     rc;

  SOCK_LOG_FLOW1 ("Socket %08lx: in _uSockWritable()", pSock);

  /* the socket is writable, so send something from the transmit queue.	*/
  rc = sockTxQueueProc (pSock);
  if (rc != SD_SUCCESS)
    {
    SOCK_LOG_ERR1 ("Socket %08lx: sockTxQueueProc failed, closing socket", pSock);
    /* DEBUG: this change of state will cause problem,	*/
    /*        app will not be notified about disconnect */
    /*    sock_info->state = SOCK_STATE_DISCONNECTING; 	*/
    sockClose (pSock);
    }
  }

/************************************************************************/
/*                      _uSockRxInd                                     */
/************************************************************************/
static ST_VOID _uSockRxInd (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData)
  {
  if (pSock && sockData)
    SOCK_LOG_FLOW3 ("Socket %08lx: in _uSockRxInd() result=%s, bytes=%d",
                   pSock, (sockData->result == SD_SUCCESS) ? "SD_SUCCESS" : "SD_FAILURE",
                   sockData->dataLen);
  else
    {
    SOCK_LOG_ERR2 ("Socket %08lx: in _uSockRxInd() sockData=%08lx",
       pSock, sockData);
    if (sockData)
      _uSockDataFree (pSock, sockData);
    return;
    }

  if (sockData->result != SD_SUCCESS)
    {
    /* socket is disconnecting, any received data buffers need to be free */
    _uSockDataFree (pSock, sockData);
    return;
    }

  /* received data on the socket, queue indication for user */
  _addSockInd (pSock, SOCK_IND_RXDATA, sockData);
  }

/************************************************************************/
/*                      	uSockHunt				*/
/* This function will get the length of received message on a socket.	*/
/* We expect the size field to be RFC1006_HEAD_LEN bytes.		*/
/************************************************************************/

static ST_VOID _uSockHunt (GEN_SOCK *pSock, ST_INT *huntStateIo,
                     ST_CHAR *buf, ST_INT bufCount, ST_INT *lenOut)
  {
ST_INT16 *pInt;

  /* Better get our 4 byte RFC-1006 header ... */
  if (bufCount != RFC1006_HEAD_LEN)
    {
    SOCK_LOG_ERR1 ("Socket %08lx: Socket Hunt for start of message failed.\n"
                   " Error could be unrecoverable.", pSock);
    *huntStateIo = GENSOCK_HUNT_DISCONNECT;
    return;
    }

  if (buf[0] != RFC1006_VERSION)
    {
    SOCK_LOG_NERR1 ("Socket %08lx: Received message with invalid RFC1006 version (first byte). Header:", pSock);
    SOCK_LOG_NERRH (4, buf);
    *huntStateIo = GENSOCK_HUNT_DISCONNECT;
    return;
    }

  /* len is in 3rd/4th bytes, in network byte order, and includes len of header.
   * Convert to host byte order, & subtract header len.
   */
  pInt = (ST_INT16 *) (buf+2);
  *lenOut = ntohs (*pInt) - RFC1006_HEAD_LEN;	/* convert from network byte order	*/
  *huntStateIo = GENSOCK_HUNT_DONE;
  }

	/*----------------------------------------------*/
	/*		Alloc / Free			*/
	/*----------------------------------------------*/

/************************************************************************/
/*			sock_info_alloc2				*/
/* Allocate a SOCK_INFO struct and fill it in.				*/
/************************************************************************/
SOCK_INFO *sock_info_alloc2 (GEN_SOCK *genSock, ST_INT state, ST_LONG user_conn_id)
  {
SOCK_INFO *sock_info;

  /* Allocate SOCK_INFO struct.						*/
  sock_info = (SOCK_INFO *) M_CALLOC (MSMEM_SOCK_INFO, 1, sizeof (SOCK_INFO));
  /* Fill in SOCK_INFO struct.						*/
  /* NOTE: sock_info->hSock is NOT used. sock_info->genSock is used instead.*/
  sock_info->genSock = genSock;
  sock_info->state = state;
  sock_info->user_conn_id = user_conn_id;
  sock_info->encrypt_ctrl.encryptMode = S_SEC_ENCRYPT_NONE;
  sock_info->recvCnt = 0;
  return (sock_info);
  }

/************************************************************************/
/*			sock_info_free					*/
/* Free a SOCK_INFO struct.						*/
/************************************************************************/
ST_VOID sock_info_free (SOCK_INFO *sock_info)
  {
  /* NOTE: gensock2 handles closing of the socket.	*/
  M_FREE (MSMEM_SOCK_INFO, sock_info);
  }

/************************************************************************/
/*			_uSockDataAlloc					*/
/************************************************************************/
static ST_VOID _uSockDataAlloc (GEN_SOCK *pSock, ST_INT dataLen, 
			         GEN_SOCK_DATA **sockDataOut)
  {
GEN_SOCK_DATA *sockData;

  sockData = chk_malloc (sizeof (GEN_SOCK_DATA) + dataLen);
  sockData->data = (ST_UCHAR *) (sockData + 1);
  sockData->dataLen = dataLen;
  /* We don't use sockData->usrBufBase, sockData->usrBufLen */

  *sockDataOut = sockData;
  }
/************************************************************************/
/*			_uSockDataFree					*/
/************************************************************************/
static ST_VOID _uSockDataFree (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData)
  {
  /* Allocated in _uSockDataAlloc using "chk_malloc", so use "chk_free".*/
  chk_free (sockData);
  }

	/*----------------------------------------------*/
	/*			Misc			*/
	/*----------------------------------------------*/

/************************************************************************/
/*			_addSockInd					*/
/************************************************************************/
static ST_VOID _addSockInd (GEN_SOCK *pSock, ST_INT indType, GEN_SOCK_DATA *sockData)
  {
USER_SOCK_IND_CTRL *sdi;
#if defined(MMSEASE_MOSI)
static ST_UCHAR tcpEventWakeupData = 1;
ST_INT          numSent = 0;
#endif

  SOCK_LOG_FLOW1 ("Socket %08lx: in _addSockInd", pSock);

  sdi = chk_calloc (1, sizeof (USER_SOCK_IND_CTRL));
  sdi->indType = indType;
  sdi->pSock = pSock;

  sdi->sockData = sockData;
  GSOCK_MUTEX_LOCK (&listsMutex);
  list_add_last (&sockIndList, sdi);
  /* if application can't process incoming data msgs as fast as they are*/
  /* received by the socket then the best way to prevent uncontrolled	*/
  /* growth of the receiving queue is to apply back pressure to the	*/
  /* sending socket.							*/
  if (indType == SOCK_IND_RXDATA)
    {
    SOCK_INFO *sock_info = pSock->sockCfg.usr2; /* get (SOCK_INFO *) from GEN_SOCK	*/
    /* this is a bit tricky, if we accept connection from rfc1006listener	*/
    /* then the first packet will be queued before the sock_info is allocated	*/
    /* so we must check here if the ptr is NULL					*/
    if (sock_info)
      {
      ++sock_info->recvCnt;		
      if (sock_info->recvCnt >= SOCK_RX_QUE_HIGH_MARK && pSock->sockCfg.pauseRecv == SD_FALSE)
        {
        pSock->sockCfg.pauseRecv = SD_TRUE;
        SOCK_LOG_FLOWC2 ("Socket %08lx: recvCnt=%u, setting pauseRecv=SD_TRUE", pSock, sock_info->recvCnt);
        }
      }
    }
  GSOCK_MUTEX_UNLOCK (&listsMutex);

  /* wake up main thread	*/
#if defined(_WIN32)
  gs_signal_event_sem (hTcpEvent);	/* wake up main thread	*/
  SOCK_LOG_FLOW2 ("Socket %08lx: in _addSockInd() signaled hTcpEvent=%lu", pSock, (ST_ULONG) hTcpEvent);
#endif

#if defined(MMSEASE_MOSI)
  if (hTcpEventSender != INVALID_SOCKET)
    {
    numSent = send (hTcpEventSender, &tcpEventWakeupData, sizeof(tcpEventWakeupData), 0);
    if (numSent == sizeof (tcpEventWakeupData))
      {
      SOCK_LOG_FLOW2 ("Sent %d Wakeup data (value=%u)", numSent, (ST_UINT) tcpEventWakeupData);
      }
    else
      {
      /* when a lot of indications are received in short time, EWOULDBLOCK and EAGAIN	*/
      /* errors could happen often with this 1-byte packets				*/
      SOCK_LOG_FLOW2 ("Wakeup data send() error (numSent=%d), errno=%d",
                      numSent, SOCKET_ERRORNO);
      /* ignore any errors */
      }
    ++tcpEventWakeupData;
    }
#endif /* defined(MMSEASE_MOSI) */
  }

/************************************************************************/
/*			_handleRekeying					*/
/* Call function driving security rekeying on every secured socket.	*/
/************************************************************************/
static ST_RET _handleRekeying (ST_VOID)
{
ST_RET         rc;
S_SEC_CONFIG  *pSecCfg;

  rc = secManAccessCfg (&pSecCfg);
  if (rc != SD_SUCCESS)
    return (rc);
  
  /* we have to drive the checking for periodic rekeying, to do that call	*/
  /* the TX func with no data to send						*/
  if (pSecCfg->secureModeEnabled)
    {
    SOCK_INFO     *sock_info;

    GSOCK_MUTEX_LOCK (&listsMutex);
    sock_info = secureSockList;
    while (sock_info)
      {
      if (sGetMsTime () >= sock_info->rekeyTime &&
          sock_info->genSock != NULL && sock_info->genSock->sockState == GS_STATE_CONNECTED)
        {
        GEN_SOCK_DATA  sockData={{0}};	/* first in struct is struct, so need double braces	*/
        ST_INT         numSent;
        sockTx (sock_info->genSock, &sockData, &numSent);
        /* set the time for next check	*/
        sock_info->rekeyTime = sGetMsTime() + SOCK_REKEY_TIME;
	}
      sock_info = list_get_next (secureSockList, sock_info);
      }
    GSOCK_MUTEX_UNLOCK (&listsMutex);
    }

  secManReleaseCfg();
  return (rc);
}
