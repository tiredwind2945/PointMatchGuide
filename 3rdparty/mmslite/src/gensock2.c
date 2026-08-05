/************************************************************************/
/* SOFTWARE MODULE HEADER ***********************************************/
/************************************************************************/
/*   (c) Copyright Systems Integration Specialists Company, Inc.,       */
/*          2002 - 2005, All Rights Reserved                            */
/*                                                                      */
/* MODULE NAME : gensock2.c                                             */
/*                                                                      */
/* MODULE DESCRIPTION :                                                 */
/*   general socket routines                                            */
/*                                                                      */
/*                                                                      */
/* MODIFICATION LOG :                                                   */ 
/*  Date     Who   Rev                     Comments                     */
/* --------  ---  ------   -------------------------------------------  */
/* 07/18/05  EJV    34     sockSelectResultProcess: corr UNIX,LINUX,QNX	*/
/*			     check if socket connection successful.	*/
/* 07/11/05  EJV    33     Added convertIPAddr.				*/
/* 07/05/05  EJV    32     sockInitCalling, sockInitListen, _sockAccept:*/
/*			     close hSock if hSock >= FD_SETSIZE		*/
/* 06/17/05  EJV    31     sockTx: clearer log.				*/
/* 06/10/05  JRB    30     "_sockClose" deleted. Use "sockClose".	*/
/*			   Don't close listen socket on accept error.	*/
/* 05/23/05  EJV    29     Add sockLogMaskMapCtrl for parsing logcfg.xml*/
/*			   Moved sock_debug_sel from slog.c.		*/
/* 05/12/05  EJV    28     MMSEASE_MOSI:listenSocket=NULL GS_ROLE_CALLED*/
/* 05/10/05  EJV           Exposed _sockAllocSock, _sockAddSock protos.	*/
/*			   sockServiceWake: chg NERR to FLOW log.	*/
/* 05/04/05  MDE    27     Changed recv NERR log to FLOW        	*/
/* 05/04/05  EJV    26     Corr sockGetRemAddrInfo (chg peer to pp)	*/
/* 05/03/05  MDE    25     OK to get EINPROGRESS & EINTR in select	*/
/* 04/15/05  ASK    24     Signed/unsigned warning cleanup. Comment chg.*/
/* 03/23/05  EJV    23     Exposed sockCreateWakeupSockets.		*/
/* 03/16/05  JRB    22     Disconnect socket if uSockHunt returns	*/
/*			   GENSOCK_HUNT_DISCONNECT.			*/
/* 02/14/05  MDE    21     _sockRecv now looks for SOCK_INPROGRESS too	*/
/* 02/10/05  MDE    20     Added sockGetRemAddrInfo			*/
/* 02/02/05  MDE    37     Allow header only receive (empty body)	*/
/* 12/20/04  ASK    36     Change gs_wakeup_port to 55050.		*/
/*			   _sockCreateWakeupSockets: try up to 100 ports*/
/*			   in range. Change XSocket logs to ERR.	*/
/* 09/22/04  JRB    35     Change "..Connect Failed.." logs to NERR.	*/
/*			   Change "expected" select err log to FLOW.	*/
/* 08/12/04  EJV    34     sockInitFds corr: do not use FD_SET directly!*/
/* 07/22/04  EJV    33     Added filio.h for sun.			*/
/*			   Moved _gUsrCount up (out of define).		*/
/* 06/21/04  EJV    32     sockInitListen: chg to return errno.		*/
/* 05/21/04  MDE    31     Added user count _gUsrCount			*/
/* 05/20/04  EJV    30     Log port number when unable to bind.		*/
/* 05/17/04  MDE    29     Removed send assert forcing data buffer to 	*/
/* 			   be allocated as part of GEN_SOCK_DATA 	*/
/* 05/03/04  ASK    28     Log errno when unable to send 		*/
/* 04/09/04  ASK    27     sockSelectResultProcess:log SOCK_INTR as NERR*/
/* 04/22/04  MDE    26     Minor logging cleanup			*/
/* 03/19/04  MDE    25     Added broken pipe handler for QNX		*/
/* 03/04/04  ASK    24     Switched code in _sockClose.			*/
/* 02/26/04  EJV    23     Switched code in sockClose.			*/
/*			   Use SOCK_OPTLEN and SOCK_ADDRLEN.		*/
/* 01/30/04  EJV    22     sockSelectResultProcess: fix previous change.*/
/* 01/27/04  EJV    21     sockSelectResultProcess: chg log to NERR.	*/
/* 01/23/04  EJV    20     sockLogState: added locking semaphore.	*/
/*			   sockTxQueueAdd: free the sockData if error.	*/
/* 01/22/04  EJV    19     Replaced time() calls with sGetMsTime().	*/
/* 01/12/04  ASK    18     Don't use socket if closed in _sockAccept.	*/
/*                         Add log msg if select() fails.		*/
/*                         Sleep for a second if select() fails.	*/
/*	     EJV	   Moved sock_debug_sel to slog.c		*/
/*			   Add sockTxQueuedGroupCnt update.		*/
/*		           Add sockTxQueueGroupCntGet func.		*/
/* 11/04/03  JRB    17     Replace gs_sleep calls with sMsSleep.	*/
/* 07/07/03  JRB    16     Fix some log macros.				*/
/* 06/25/03  JRB    15     Chg log macros. Chg FLOW log to ERR.		*/
/* 06/23/03  EJV    14     Added 'first' param to sockTxQueueAdd.	*/
/* 06/23/03  ASK    13 	   Set rc to SD_SUCCESS in sockTxQueueProc	*/
/* 06/20/03  EJV    12     Added sockTxQueueDestroy. Log conn errors.	*/
/* 06/19/03  EJV    11     Chg some logs. Chg gSock to pSock in funs.	*/
/*			   Moved pSock->sockStats.numSend.		*/
/* 06/19/03  JRB    10     Make Rx/Tx names more consistent.		*/
/* 06/19/03  JRB    09     Fix ioctlsocket calls chging to non-blocking	*/
/*			   mode (last arg must point to non-zero ulong).*/
/* 06/18/03  JRB    08     Chk FD_SETSIZE if !(_WIN32).			*/
/*			   Add sockInitAllFds.				*/
/*			   Add sockTxMsg, sockTxQueue*: these		*/
/*			     use new txMutex & uSockTxBufFree func ptr.	*/
/*			   Set REUSEADDR option only on listen socket.	*/
/*			   Init totalfds,selectnfds=0 in sockInitFds.	*/
/*			   Chg some logging. Fix some ";".		*/
/*			   Chk for SOCK_INPROGRESS too.			*/
/* 06/03/03  MDE    07     More user poll featuresAdded sockGetFds	*/
/* 06/02/03  ASK    06     _sockRecv(): Log err before calling sockClose*/
/* 05/28/03  JRB    05     Fix setting of timeout for select call.	*/
/*			   Del unused code.				*/
/* 05/14/03  MDE    04     Added sockGetFds				*/
/* 05/09/03  JRB    03     Don't use SOCKET_ERROR (only defined on WIN32)*/
/* 04/07/03  EJV    02     Preset  sock_debug_sel to SOCK_LOG_ERR	*/
/* 02/17/03  MDE    01     Created                                      */
/************************************************************************/

#include "gensock2.h"

#if defined(sun)
#include <sys/filio.h>
#endif

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = __FILE__;
#endif

/************************************************************************/
/************************************************************************/
/* Global variables */


ST_UINT sock_debug_sel;		/* init in sockStart()		*/

#ifdef DEBUG_SISCO
LOGCFGX_VALUE_MAP sockLogMaskMaps[] =
{
    {"SOCK_LOG_ERR",	SOCK_LOG_ERR,	&sock_debug_sel, _LOGCFG_DATATYPE_UINT_MASK, "Error"},
    {"SOCK_LOG_NERR",	SOCK_LOG_NERR,	&sock_debug_sel, _LOGCFG_DATATYPE_UINT_MASK, "Notice"},
    {"SOCK_LOG_FLOW",	SOCK_LOG_FLOW,	&sock_debug_sel, _LOGCFG_DATATYPE_UINT_MASK, "Flow"},
    {"SOCK_LOG_RX",	SOCK_LOG_RX,	&sock_debug_sel, _LOGCFG_DATATYPE_UINT_MASK, "Receive"},
    {"SOCK_LOG_TX",	SOCK_LOG_TX,	&sock_debug_sel, _LOGCFG_DATATYPE_UINT_MASK, "Transmit"}
};

LOGCFG_VALUE_GROUP sockLogMaskMapCtrl =
{
    {NULL,NULL},
    "SOCKETS",
    sizeof(sockLogMaskMaps)/sizeof(LOGCFGX_VALUE_MAP),
    sockLogMaskMaps
};
#endif /* DEBUG_SISCO */

/* Lists */
GEN_SOCK_CTRL *_sockServiceList;
GEN_SOCK      *_sockClosedList;

/* 移植适配（pointmatchguide）：外部注入的监听 socket（root 提权预绑定），
   由 sockSetExternalListenSock 设置，sockInitListen 消费一次后复位。 */
static SOCKET gs_externalListenSock = INVALID_SOCKET;

#if defined(GENSOCK_THREAD_SUPPORT)
/* Port used for wakeup sockets */
ST_UINT16 gs_wakeup_port = 55050;

/* Used by list service thread */
ST_INT gs_select_timeout = 100000;

/* List protection mutex */
ST_MUTEX_SEM gSockMutex;
ST_MUTEX_SEM txMutex;		/* protect "transmit" list	*/

/* If set user will poll */
ST_BOOLEAN gs_poll_mode;
#endif

/* Logging */
SD_CONST ST_CHAR *SD_CONST  SOCK_LOG_FLOW_TEXT = "SOCK_LOG_FLOW";
SD_CONST ST_CHAR *SD_CONST  SOCK_LOG_NERR_TEXT = "SOCK_LOG_NERR";
SD_CONST ST_CHAR *SD_CONST  SOCK_LOG_ERR_TEXT  = "SOCK_LOG_ERR";
SD_CONST ST_CHAR *SD_CONST  SOCK_LOG_RX_TEXT   = "SOCK_LOG_RX";
SD_CONST ST_CHAR *SD_CONST  SOCK_LOG_TX_TEXT   = "SOCK_LOG_TX";

/************************************************************************/
/* Static variables */

static ST_INT _gUsrCount;
#if defined(GENSOCK_THREAD_SUPPORT)
static ST_BOOLEAN _gTerminateFree;
static ST_BOOLEAN _gTerminateService;

static ST_THREAD_HANDLE _gThFree;
static ST_THREAD_ID     _gTIdFree;
static ST_EVENT_SEM     _gFreeEvent;
static ST_THREAD_RET ST_THREAD_CALL_CONV _sockServiceThread (ST_THREAD_ARG pArg);
static ST_THREAD_RET ST_THREAD_CALL_CONV _sockThreadFree (ST_THREAD_ARG pArg);

static ST_RET _sockStartFreeThread (ST_VOID);
static ST_RET _sockAddServiceThread (GEN_SOCK_CTRL *serviceCtrl);
#define SIGNAL_FREE_THREAD {if (!gs_poll_mode)gs_signal_event_sem (_gFreeEvent);}
#else
#define SIGNAL_FREE_THREAD
#endif


/* static functions                                                    */
static GEN_SOCK_CTRL *_sockAddServiceCtrl (ST_VOID);
static ST_RET _sockAccept (GEN_SOCK *pListenSock);
static ST_INT _sockCheckRxData (GEN_SOCK *pSock);
static ST_VOID _sockServiceDiscardSock (GEN_SOCK_CTRL *serviceCtrl, 
                                        GEN_SOCK *pSock);

/************************************************************************/
/************************************************************************/
/*                      sockStart                                       */
/************************************************************************/

ST_RET sockStart ()
{
    GEN_SOCK_CTRL *serviceCtrl;
#ifdef _WIN32
    WSADATA wsaData;        /* WinSock data */
#endif
#if defined(GENSOCK_THREAD_SUPPORT)
    ST_RET  rc;
#endif

    S_LOCK_COMMON_RESOURCES();
    ++_gUsrCount;
    if (_gUsrCount > 1)
    {
        S_UNLOCK_COMMON_RESOURCES();
        return (SD_SUCCESS);
    }
    S_UNLOCK_COMMON_RESOURCES();

    /* do not put any logging above */
#if DEBUG_SISCO
    sock_debug_sel |= SOCK_LOG_ERR;
#endif
    SOCK_LOG_FLOW0 ("sockStart");

#ifdef _WIN32
    /* init WinSock interface       */
    if (WSAStartup(0x0101, &wsaData))
    {
        SOCK_LOG_ERR0 ("Can't initialize WinSock interface");
        return (SD_FAILURE);
    }
#endif

#if defined(GENSOCK_THREAD_SUPPORT)
    rc = gs_mutex_create (&gSockMutex);
    if (rc != SD_SUCCESS)
    {
        SOCK_LOG_ERR1 ("Could not create socket mutex: %d", rc);
        return (rc);
    }

    rc = gs_mutex_create (&txMutex);
    if (rc != SD_SUCCESS)
    {
        SOCK_LOG_ERR1 ("Could not create 'TX' (transmit) mutex: %d", rc);
        return (rc);
    }

    /* Start with one service control */
    serviceCtrl = _sockAddServiceCtrl ();

    if (!gs_poll_mode)
    {
        _gTerminateService = SD_FALSE;
        _gTerminateFree = SD_FALSE;

        /* Start the service control thread */
        _sockAddServiceThread (serviceCtrl);

        /* Start the socket free thread */
        rc = _sockStartFreeThread ();
    }
#else
    /* Start with one service control */
    serviceCtrl = _sockAddServiceCtrl ();
#endif

#if !defined(_WIN32)
    signal (SIGPIPE, SIG_IGN);
#endif
    return (SD_SUCCESS);
}

/************************************************************************/
/*                      sockEnd                                         */
/************************************************************************/

#define MAX_SOCK_END_WAIT 20000		/* 20 seconds */

ST_RET sockEnd ()
{
    GEN_SOCK_CTRL *serviceCtrl;
    GEN_SOCK_CTRL *nextServiceCtrl;
    GEN_SOCK *pSock;
#if defined(GENSOCK_THREAD_SUPPORT)
    ST_DOUBLE startTime;
    ST_RET rc;
#endif

    SOCK_LOG_FLOW0 ("sockEnd");

    S_LOCK_COMMON_RESOURCES();
    --_gUsrCount;
    if (_gUsrCount > 0)
    {
        S_UNLOCK_COMMON_RESOURCES();
        return (SD_SUCCESS);
    }
    S_UNLOCK_COMMON_RESOURCES();

    /* First let's terminate terminate all service threads and the free thread */
#if defined(GENSOCK_THREAD_SUPPORT)
    if (!gs_poll_mode)
    {
        /* Set flag for service threads to terminate, then wake them */
        _gTerminateService = SD_TRUE;
        sockServiceWakeAll ();

        /* Wait for all service threads to terminate */
        serviceCtrl = _sockServiceList;
        while (serviceCtrl != NULL)
        {
            GET_SOCKET_MUTEX
                    nextServiceCtrl = list_get_next (_sockServiceList, serviceCtrl);
            RELEASE_SOCKET_MUTEX
                    rc = gs_wait_thread (serviceCtrl->thService, serviceCtrl->tIdService, 10000);
            rc = gs_close_thread (serviceCtrl->thService);

            GET_SOCKET_MUTEX
                    list_unlink (&_sockServiceList, serviceCtrl);
            RELEASE_SOCKET_MUTEX
                    gs_free_event_sem (serviceCtrl->serviceEvent);
            chk_free (serviceCtrl);
            serviceCtrl = nextServiceCtrl;
        }

        /* Let the free thread pass all disconnect to the user and the user free's      */
        SIGNAL_FREE_THREAD
                startTime = sGetMsTime ();
        while (SD_TRUE)
        {
            if (_sockClosedList == NULL)
                break;
            sMsSleep (2);
            if (sGetMsTime () - startTime > (ST_DOUBLE) MAX_SOCK_END_WAIT)
            {
                SOCK_LOG_ERR0 ("Gensock threads failed to terminate");
                return (SD_FAILURE);
            }
        }

        /* OK, terminate the free thread */
        _gTerminateFree = SD_TRUE;
        SIGNAL_FREE_THREAD
                rc = gs_wait_thread (_gThFree, _gTIdFree, 10000);
        rc = gs_close_thread (_gThFree);
        gs_free_event_sem (_gFreeEvent);
    }
    else	/* Polled mode */
#endif
    {

        /* Clean up the service controls */
        serviceCtrl = _sockServiceList;
        while (serviceCtrl != NULL)
        {
            nextServiceCtrl = list_get_next (_sockServiceList, serviceCtrl);

            /* Close all sockets associated with the service control */
            while (serviceCtrl->sockList)
            {
                pSock = serviceCtrl->sockList;
                _sockServiceDiscardSock (serviceCtrl, pSock);
            }

            list_unlink (&_sockServiceList, serviceCtrl);
            chk_free (serviceCtrl);
            serviceCtrl = nextServiceCtrl;
        }

        sockServiceFreeList ();
    }

#if defined(GENSOCK_THREAD_SUPPORT)
    rc = gs_mutex_destroy (&txMutex);
    rc = gs_mutex_destroy (&gSockMutex);
#endif
    SOCK_LOG_FLOW0 ("sockEnd complete");
    return (SD_SUCCESS);
}

/************************************************************************/
/*                      sockServiceFreeList                             */
/************************************************************************/

ST_RET sockServiceFreeList ()
{
    GEN_SOCK *pSock;
    GEN_SOCK *pNextSock;

    pSock = _sockClosedList;
    while (pSock)
    {
        GET_SOCKET_MUTEX
                pNextSock = list_get_next (_sockClosedList, pSock);
        RELEASE_SOCKET_MUTEX

                /* See if the user needs to be told that the socket is closed */
                if (pSock->usrCloseCalled == SD_FALSE)
        {
            pSock->usrCloseCalled = SD_TRUE;
            if (pSock->sockCfg.secDisconnectProc == NULL)
            {
                SOCK_LOG_FLOW1 ("Socket %08lx: calling uSockDisconnect", pSock);
                (*pSock->sockCfg.uSockDisconnect)(pSock);
            }
            else
            {
                SOCK_LOG_FLOW1 ("Socket %08lx: calling secDisconnectProc", pSock);
                (*pSock->sockCfg.secDisconnectProc)(pSock);
            }
        }

        if (pSock->readyToFree == SD_TRUE)
        {
            /* We can free this socket if:                                      */
            /*  1. It is not a listen socket, or                                */
            /*  2. It is a listen socket with no called socket references       */

            if (pSock->role != GS_ROLE_LISTENING || pSock->numActive == 0)
            {
                /* Remove from the tracking list and free it */
                SOCK_LOG_FLOW1 ("Socket %08lx: freeing", pSock);
                GET_SOCKET_MUTEX
                        list_unlink (&_sockClosedList, pSock);
                pSock->serviceCtrl = NULL;
                RELEASE_SOCKET_MUTEX
                        chk_free (pSock);
            }
        }
        pSock = pNextSock;
    }
    return (SD_SUCCESS);
}


/************************************************************************/
/************************************************************************/
/*                      sockInitCalling                                 */
/************************************************************************/
ST_RET sockInitCalling (GEN_SOCK_CONFIG *sockCfg, ST_UINT16 portNo, 
                        ST_CHAR *ipAddr, GEN_SOCK **pSockOut)
{
    GEN_SOCK *pSock;
    SOCKET hSock;
    struct hostent *pHost;
    int sRet;
    ST_RET rc;
    int err;
    int tcur;
    hSock = socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (hSock == INVALID_SOCKET)
    {
        SOCK_LOG_ERR0 ("Socket: socket failure");
        return (SOCKET_ERRORNO);
    }
#if !defined(_WIN32)
    if (hSock >= FD_SETSIZE)
    {	/* Can't use this socket because illegal to use in "select" call*/
        SOCK_LOG_ERR1 ("Socket: socket num %d > FD_SETSIZE", hSock);
        CLOSE_SOCKET (hSock);
        return (SD_FAILURE);
    }
#endif

    pSock = _sockAllocSock (GS_ROLE_CALLING, GS_STATE_CONNECTING, hSock, sockCfg);
    SOCK_LOG_FLOW1 ("Socket %08lx: sockInitCalling", pSock);
    *pSockOut = pSock;

    /* Set up the socket address */
    if (strchr(ipAddr, '.') != NULL)      /* dotted address format */
    {
        pSock->sockAddrIn.sin_family = AF_INET;
        pSock->sockAddrIn.sin_addr.s_addr = inet_addr (ipAddr);
    }
    else          /* host address format, get dotted address */
    {
        pHost = gethostbyname (ipAddr);
        if (pHost == NULL)
        {
            err = SOCKET_ERRORNO;
            SOCK_LOG_NERR2 ("Socket %08lx: gethostbyname failed for host='%s'", pSock, ipAddr);
            CLOSE_SOCKET (pSock->hSock);
            chk_free (pSock);
            return (err);
        }
        pSock->sockAddrIn.sin_family = pHost->h_addrtype;
        pSock->sockAddrIn.sin_addr.s_addr = ((struct in_addr *)(pHost->h_addr))->s_addr;
    }
    pSock->sockAddrIn.sin_port = htons (portNo);


    /* Do non-blocking connect */
    sRet = connect (pSock->hSock, (struct sockaddr *)&pSock->sockAddrIn,
                    sizeof(pSock->sockAddrIn));
    if (sRet >= 0)
    {
        SOCK_LOG_FLOW1 ("Socket %08lx: Connected", pSock);
        pSock->sockState = GS_STATE_CONNECTED;
        pSock->sockStats.activeTime = time (NULL);
        if (pSock->sockCfg.secConnectProc == NULL)
            rc = (*pSock->sockCfg.uSockConnect)(pSock);
        else
            rc = (*pSock->sockCfg.secConnectProc)(pSock);

        if (rc == SD_SUCCESS)
            _sockAddSock (pSock);     /* Add to a service list */
        else
        {
            CLOSE_SOCKET (pSock->hSock);
            chk_free (pSock);
            return (SD_FAILURE);
        }
    }
    else
    {
        err = SOCKET_ERRORNO;
        if (err == SOCK_WOULDBLOCK || err == SOCK_INPROGRESS)
            _sockAddSock (pSock);     /* Add to a service list */
        else
        {
            SOCK_LOG_NERR4 ("Socket %08lx: connect error %d connecting to host=%s, port=%d",
                            pSock, err, ipAddr, portNo);
            CLOSE_SOCKET (pSock->hSock);
            chk_free (pSock);
            return (SD_FAILURE);
        }
    }
    return (SD_SUCCESS);
}

/************************************************************************/
/************************************************************************/
/*                      sockInitListen                                  */
/* Returns:								*/
/*	SD_SUCCESS (0)		listen socket initialized		*/
/*	SD_FAILURE or errno	otherwise				*/
/************************************************************************/

ST_RET sockInitListen (GEN_SOCK_CONFIG *sockCfg, ST_UINT16 portNo,ST_UINT32 ip,
                       ST_INT maxActive, GEN_SOCK **pListenSockOut)
{
    GEN_SOCK *pListenSock;
    ST_INT    listenBacklog;
    int sRet;
    SOCKET hSock;
    struct sockaddr_in localAddr;
    int err;
    ST_BOOLEAN externalSock = SD_FALSE;

    /* 移植适配：外部提权已绑定并监听的 socket 直接接管，跳过创建与 bind */
    if (gs_externalListenSock != INVALID_SOCKET)
    {
        hSock = gs_externalListenSock;
        gs_externalListenSock = INVALID_SOCKET;
        externalSock = SD_TRUE;
    }
    else
    {
        hSock = socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
    }
    if (hSock == INVALID_SOCKET)
    {
        err = SOCKET_ERRORNO;
        SOCK_LOG_ERR1 ("Socket: socket failure errno=%d", err);
        return (err);
    }
#if !defined(_WIN32)
    if (hSock >= FD_SETSIZE && !externalSock)
    {	/* Can't use this socket because illegal to use in "select" call*/
        SOCK_LOG_ERR1 ("Socket: socket num %d > FD_SETSIZE", hSock);
        CLOSE_SOCKET (hSock);
        return (SD_FAILURE);
    }
#endif

    pListenSock = _sockAllocSock (GS_ROLE_LISTENING, GS_STATE_LISTENING,
                                  hSock, sockCfg);
    SOCK_LOG_FLOW1 ("Socket %08lx: sockInitListen", pListenSock);
    *pListenSockOut = pListenSock;
    pListenSock->maxActive = maxActive;

    if (!externalSock)
    {
        memset((char *)(&localAddr), 0, sizeof(localAddr));
        localAddr.sin_family = AF_INET;
        localAddr.sin_port = htons(portNo);
        localAddr.sin_addr.s_addr = htonl (ip);
        sRet = bind (pListenSock->hSock, (struct sockaddr *)&localAddr, sizeof(localAddr));
        if (sRet != 0)
        {
            err = SOCKET_ERRORNO;
            SOCK_LOG_NERR4 ("Socket %08lx: Bind error on port=%d, errno=%d %s",
                            pListenSock, portNo, err,
                            (err == SOCK_EADDRINUSE) ? "(port in use)" : " ");
            CLOSE_SOCKET (pListenSock->hSock);
            chk_free (pListenSock);
            return (err);
        }
    }
    SOCK_LOG_FLOW1 ("Socket %08lx: Bind OK", pListenSock);

    if (!externalSock)
    {
        if (pListenSock->sockCfg.listenBacklog == 0)
            listenBacklog = SOMAXCONN;
        else
            listenBacklog = pListenSock->sockCfg.listenBacklog;

        sRet = listen (pListenSock->hSock, 1000);
        if (sRet != 0)
        {
            err = SOCKET_ERRORNO;
            SOCK_LOG_NERR2 ("Socket %08lx: Listen error=%d", pListenSock, err);
            CLOSE_SOCKET (pListenSock->hSock);
            chk_free (pListenSock);
            return (err);
        }
    }
    SOCK_LOG_FLOW1 ("Socket %08lx: Listen OK", pListenSock);

    /* Add to a service list */
    _sockAddSock (pListenSock);

    return (SD_SUCCESS);
}

/* 移植适配：设置外部注入的监听 socket（见头文件说明） */
ST_RET sockSetExternalListenSock (SOCKET hSock)
{
    if (hSock == INVALID_SOCKET)
        return (SD_FAILURE);
    gs_externalListenSock = hSock;
    return (SD_SUCCESS);
}

/************************************************************************/
/*			sockTxMsg					*/
/* Send complete message. Some data may be queued for later delivery.	*/
/* "sockTxQueueProc" must be called periodically to send any data that	*/
/* has been queued up.							*/
/************************************************************************/
ST_RET sockTxMsg (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData)
{
    ST_RET retVal;
    retVal = sockTxQueueAdd (pSock, sockData, SD_FALSE);	/* queue data	*/
    if (retVal==SD_SUCCESS)
        retVal = sockTxQueueProc (pSock);	/* send what we can from queue	*/
    return (retVal);
}

/************************************************************************/
/*			sockTxQueueAdd					*/
/* Queue data for later delivery.					*/
/* "sockTxQueueProc" must be called periodically to send any data that	*/
/* has been queued up.							*/
/************************************************************************/
ST_RET sockTxQueueAdd (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData, ST_BOOLEAN first)
{
    ST_RET retVal;

    /* Put on our pending send list */
    GSOCK_MUTEX_LOCK (&txMutex);
    if (first)
        retVal = list_add_first (&pSock->sockTxPend, sockData);
    else
        retVal = list_add_last (&pSock->sockTxPend, sockData);
    if (retVal == SD_SUCCESS)
    {
        if (sockData->eot)
            ++pSock->sockTxQueueGroupCnt;
    }
    else
        /* user expects that sockTxMsg will free the sockData buff in any case */
        (*pSock->sockCfg.uSockTxBufFree) (pSock, sockData);

    GSOCK_MUTEX_UNLOCK (&txMutex);

    return (retVal);
}

/************************************************************************/
/*			sockTxQueueDestroy				*/
/* Free all queued messages.						*/
/************************************************************************/
ST_RET sockTxQueueDestroy (GEN_SOCK *pSock)
{
    GEN_SOCK_DATA *sockData;

    /* Free all queued messages from list */
    GSOCK_MUTEX_LOCK (&txMutex);
    while (pSock->sockTxPend != NULL)
    {
        sockData = pSock->sockTxPend;
        list_unlink (&pSock->sockTxPend, sockData);
        (*pSock->sockCfg.uSockTxBufFree) (pSock, sockData);
    }
    pSock->sockTxQueueGroupCnt = 0;
    GSOCK_MUTEX_UNLOCK (&txMutex);

    return (SD_SUCCESS);
}

/************************************************************************/
/*			sockTxQueueProc					*/
/* Must be called periodically to send any data queued up by calls to	*/
/* "sockTxQueueAdd".							*/
/************************************************************************/
ST_RET sockTxQueueProc (GEN_SOCK *pSock)
{
    GEN_SOCK_DATA *sockData;
    ST_INT numSent;
    ST_RET rc = SD_SUCCESS;

    GSOCK_MUTEX_LOCK (&txMutex);

    /* Send as much data as possible */
    while (pSock->sockTxPend != NULL)
    {
        sockData = pSock->sockTxPend;
        rc = sockTx (pSock, sockData, &numSent);
        if (rc == SD_SUCCESS)
        {
            if (numSent == sockData->dataLen)
            {
                /* OK, we were able to send the rest of the buffer */
                ++pSock->sockStats.numSend;		/* num of RFC1006 msgs sent	*/
                list_unlink (&pSock->sockTxPend, sockData);
                if (sockData->eot)
                {
                    if (pSock->sockTxQueueGroupCnt > 0 )
                        --pSock->sockTxQueueGroupCnt;	/* tx last msg from a group	*/
                    else
                        SOCK_LOG_ERR1 ("Socket %08lx: tx queue count invalid.", pSock);
                }
                (*pSock->sockCfg.uSockTxBufFree) (pSock, sockData);
            }
            else
            {
                /* Prepare for next send attempt */
                sockData->data += numSent;
                sockData->dataLen -= numSent;

                /* Stop trying to send */
                break;
            }
        }
        else	/* Send error */
        {
            SOCK_LOG_NERRC0 ("Send failed, emptying send queue.");
            /* Free all queued send data ... */
            sockTxQueueDestroy (pSock);
            break;
        }
    }
    GSOCK_MUTEX_UNLOCK (&txMutex);
    return (rc);
}

/************************************************************************/
/*			sockTxQueueGroupCntGet				*/
/************************************************************************/
ST_UINT sockTxQueueGroupCntGet (GEN_SOCK *pSock)
{
    ST_UINT queCnt;

    GSOCK_MUTEX_LOCK (&txMutex);
    queCnt = pSock->sockTxQueueGroupCnt;
    GSOCK_MUTEX_UNLOCK (&txMutex);

    return (queCnt);
}

/************************************************************************/
/************************************************************************/
/*			sockTx						*/
/************************************************************************/

ST_RET sockTx (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData, ST_INT *numSentOut)
{
    ST_RET ret;

    if (pSock->sockState != GS_STATE_CONNECTED)
    {
        SOCK_LOG_NERR1 ("Socket %08lx: sockTx failed, socket not connected", pSock);
        return (SD_FAILURE);
    }

    if (pSock->sockCfg.secTxProc == NULL)
        ret = _sockTx (pSock, sockData, numSentOut);
    else
        ret = (*pSock->sockCfg.secTxProc) (pSock, sockData, numSentOut);

    return (ret);
}

/************************************************************************/
/*			_sockTx						*/
/************************************************************************/

ST_RET _sockTx (GEN_SOCK *pSock, GEN_SOCK_DATA *sockData, ST_INT *numSentOut)
{
    ST_INT numSent;
    ST_INT err;

#ifdef SOCK_FLOW_PRINT	/* DEBUG: enable this to see data flow.	*/
    printf ("|");
#endif
    SOCK_LOG_FLOW2 ("Socket %08lx: _sockTx send request %d bytes",
                    pSock, sockData->dataLen);
    numSent = send (pSock->hSock, sockData->data, sockData->dataLen, 0);
    if (numSent > 0)  /* Did we manage to send something? */
    {
        SOCK_LOG_FLOWC3 ("Socket %08lx: _sockTx sent %d vs. %d requested",
                         pSock, numSent, sockData->dataLen);
        if (numSent < sockData->dataLen)
        {
            pSock->sockCfg.chkWritable = SD_TRUE;
            sockServiceWake (pSock->serviceCtrl);
        }
        *numSentOut = numSent;
        return (SD_SUCCESS);
    }

    if (numSent < 0)	/* error	*/
    {
        err = SOCKET_ERRORNO;
        switch (err)
        {
        case SOCK_WOULDBLOCK:
        case SOCK_NOBUFS:
        case SOCK_INTR:
        case SOCK_INPROGRESS:
        case SOCK_TIMEDOUT:
            SOCK_LOG_FLOWC2 ("Socket %08lx: _sockTx sent 0, error (%d), no send buffers?",
                             pSock, err);
            pSock->sockCfg.chkWritable = SD_TRUE;
            sockServiceWake (pSock->serviceCtrl);
            *numSentOut = 0;
            return (SD_SUCCESS);
            break;

        default:
            SOCK_LOG_NERR2 ("Socket %08lx: Socket send error (%d)", pSock, err);
            break;
        }
    }
    else	/* This should not happen ... */
    {
        SOCK_LOG_ERR1 ("Socket %08lx: Socket send returned 0", pSock);
        err = SD_FAILURE;
    }

    GET_SOCKET_MUTEX
            if (pSock->sockState == GS_STATE_CONNECTED)
    {
        pSock->disconnectReason = GS_DISCONNECT_SEND_FAILURE;
        sockClose (pSock);  /* Close and wake the service thread */
    }
    RELEASE_SOCKET_MUTEX
            return (SD_FAILURE);
}

/************************************************************************/
/*                      sockClose                                       */
/************************************************************************/

ST_RET sockClose (GEN_SOCK *pSock)
{
    SOCK_LOG_FLOW1 ("Socket %08lx: sockClose", pSock);

    GET_SOCKET_MUTEX
            if (pSock->sockState != GS_STATE_CLOSED)
    {
        pSock->sockState = GS_STATE_CLOSED;

        /* On AIX the close() will not return until select() returns.	*/
        /* Wake the service thread (or terminate the select) */
        sockServiceWake (pSock->serviceCtrl);

        CLOSE_SOCKET (pSock->hSock);
    }
    RELEASE_SOCKET_MUTEX
            return SD_SUCCESS;
}

/************************************************************************/
/*                      sockFree                                        */
/************************************************************************/
/* Must be called after (or from) disconnect callback */

ST_RET sockFree (GEN_SOCK *pSock)
{
    SOCK_LOG_FLOW1 ("Socket %08lx: sockFree", pSock);
    if (pSock->sockState != GS_STATE_CLOSED)
    {
        SOCK_LOG_NERR1 ("Socket %08lx: socket not closed, can't free", pSock);
        return (SD_FAILURE);
    }

    if (pSock->sockCfg.secSockFree != NULL)
        (*pSock->sockCfg.secSockFree) (pSock);

    pSock->readyToFree = SD_TRUE;
    SIGNAL_FREE_THREAD
            return SD_SUCCESS;
}

/************************************************************************/
/*                      _sockAddServiceCtrl                              */
/************************************************************************/

static GEN_SOCK_CTRL *_sockAddServiceCtrl ()
{
    GEN_SOCK_CTRL *serviceCtrl;

    serviceCtrl = chk_calloc (1, sizeof (GEN_SOCK_CTRL));
    GET_SOCKET_MUTEX
            list_add_last (&_sockServiceList, serviceCtrl);
    RELEASE_SOCKET_MUTEX
            return (serviceCtrl);
}


/************************************************************************/
/*			sockServiceWakeAll				*/
/************************************************************************/

ST_VOID sockServiceWakeAll ()
{
#if defined(GENSOCK_THREAD_SUPPORT)
    GEN_SOCK_CTRL *serviceCtrl;

    serviceCtrl = _sockServiceList;
    while (serviceCtrl != NULL)
    {
        sockServiceWake (serviceCtrl);
        serviceCtrl = list_get_next (_sockServiceList, serviceCtrl);
    }
    /*  sockServiceFreeList (); */
#endif
}

/************************************************************************/
/*                      sockServiceWake                          */
/************************************************************************/

ST_VOID sockServiceWake (GEN_SOCK_CTRL *serviceCtrl)
{
#if defined(GENSOCK_THREAD_SUPPORT)
    ST_INT numSent;
    static ST_UCHAR wakeupData = 1;

    if (gs_poll_mode)
        return;

    /* Be sure it was not set NULL */
    if (serviceCtrl == NULL)
        return;

    gs_signal_event_sem (serviceCtrl->serviceEvent);
    if (serviceCtrl->xCalledSock == 0)
        return;

    /* OK, there is a wakeup port for this sock service */
    numSent = send (serviceCtrl->xCalledSock, &wakeupData, sizeof(wakeupData), 0);
    if (numSent == sizeof (wakeupData))
    {
        SOCK_LOG_FLOW1 ("Sent %d wakeup bytes", numSent);
    }
    else
    {
        /* when a lot of packets are received in short time, EWOULDBLOCK and EAGAIN	*/
        /* errors could happen often with this 1-byte packets			*/
        SOCK_LOG_FLOW2 ("Wakeup data send() error (%d), errno=%d)", numSent, SOCKET_ERRORNO);
    }
    ++wakeupData;
#endif
}


/************************************************************************/
/************************************************************************/
/*			sockCtrlService					*/
/************************************************************************/

ST_INT sockCtrlService (GEN_SOCK_CTRL *serviceCtrl, ST_LONG timeOut)
{
    GENSOCK_FD_SET sockFds;
    struct timeval selectTimeout;
    int nfds;
    ST_INT retVal;

    /* Build the set of sockets to listen to */
    sockInitFds (serviceCtrl, &sockFds,0);
    if (sockFds.totalfds == 0)
        return (GS_SELECT_NO_ACTIVE_SOCK);

    /* Now wait for some activity */
    selectTimeout.tv_sec  = timeOut / 1000;
    selectTimeout.tv_usec = (timeOut % 1000) * 1000;
    nfds = select (sockFds.selectnfds, &sockFds.readfds, &sockFds.writefds, &sockFds.exceptfds, &selectTimeout);

#if defined(GENSOCK_THREAD_SUPPORT)
    /* Make sure we are not supposed to terminate .. */
    if (_gTerminateService == SD_TRUE)
        return (GS_SELECT_TERMINATED);
#endif

    retVal = sockSelectResultProcess (serviceCtrl, nfds, &sockFds);
    return (retVal);
}


/************************************************************************/
/*			sockInitAllFds					*/
/* Initialize the GENSOCK_FD_SET struct for "all" sockets, so that	*/
/* "select" call can include all sockets.				*/
/* Assume there is only one entry on the linked list "_sockServiceList"	*/
/* and just use it.							*/
/************************************************************************/
ST_VOID sockInitAllFds (GENSOCK_FD_SET *sockFds)
{
    //assert (_sockServiceList->l.next == (DBL_LNK *) _sockServiceList);	/* make sure only one on list*/
    sockInitFds (_sockServiceList, sockFds,1);
}

/************************************************************************/
/*			sockInitFds					*/
/************************************************************************/

ST_VOID sockInitFds (GEN_SOCK_CTRL *serviceCtrl, GENSOCK_FD_SET *sockFds,int check)
{
    GEN_SOCK *pSock;
    GEN_SOCK *pNextSock;
    GEN_SOCK_CONFIG *sockCfg;

    /* CRITICAL: start with clean sockFds.	*/
    sockFds->totalfds = 0;
    sockFds->selectnfds = 0;
    sockFds->numReadfds = 0;
    sockFds->numWritefds = 0;
    sockFds->numExceptfds = 0;
    FD_ZERO (&sockFds->readfds);
    FD_ZERO (&sockFds->writefds);
    FD_ZERO (&sockFds->exceptfds);

#if defined(GENSOCK_THREAD_SUPPORT)
    if (serviceCtrl->xCallingSock)
        sockAddReadFds (sockFds, serviceCtrl->xCallingSock);
#endif

    GET_SOCKET_MUTEX
            pSock = serviceCtrl->sockList;
    while (pSock)
    {
        pNextSock = list_get_next (serviceCtrl->sockList, pSock);

        if (pSock->sockState == GS_STATE_CONNECTED)
        {
            sockCfg = &pSock->sockCfg;

            if (sockCfg->pauseRecv == SD_FALSE)
                sockAddReadFds (sockFds, pSock->hSock);
            if (sockCfg->chkWritable)
                sockAddWriteFds (sockFds, pSock->hSock);
        }
        else if (pSock->sockState == GS_STATE_CONNECTING)
        {
            sockAddWriteFds (sockFds, pSock->hSock);
            sockAddExceptFds (sockFds, pSock->hSock);
        }
        else if (pSock->sockState == GS_STATE_LISTENING)
            sockAddReadFds (sockFds, pSock->hSock);
        else if (check==0 && pSock->sockState == GS_STATE_CLOSED)
            _sockServiceDiscardSock (serviceCtrl, pSock);

        pSock = pNextSock;
    }
    RELEASE_SOCKET_MUTEX
}


/************************************************************************/
/*			                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 sockAddReadFds					*/
/************************************************************************/

ST_VOID sockAddReadFds (GENSOCK_FD_SET *sockFds, SOCKET hSock)
{
#if !defined(_WIN32)
    assert (hSock < FD_SETSIZE);	/* FD_SET assumes this is true	*/
#endif
    FD_SET (hSock, &sockFds->readfds);
    if ((hSock+1) > (sockFds->selectnfds))
        sockFds->selectnfds = (hSock+1);

    ++sockFds->numReadfds;
    ++sockFds->totalfds;
}

/************************************************************************/
/*			sockAddWriteFds					*/
/************************************************************************/

ST_VOID sockAddWriteFds (GENSOCK_FD_SET *sockFds, SOCKET hSock)
{
#if !defined(_WIN32)
    assert (hSock < FD_SETSIZE);	/* FD_SET assumes this is true	*/
#endif
    FD_SET (hSock, &sockFds->writefds);
    if ((hSock+1) > (sockFds->selectnfds))
        sockFds->selectnfds = (hSock+1);

    ++sockFds->numWritefds;
    ++sockFds->totalfds;
}

/************************************************************************/
/*			sockAddExceptFds				*/
/************************************************************************/

ST_VOID sockAddExceptFds (GENSOCK_FD_SET *sockFds, SOCKET hSock)
{
#if !defined(_WIN32)
    assert (hSock < FD_SETSIZE);	/* FD_SET assumes this is true	*/
#endif
    FD_SET (hSock, &sockFds->exceptfds);
    if ((hSock+1) > (sockFds->selectnfds))
        sockFds->selectnfds = (hSock+1);

    ++sockFds->numExceptfds;
    ++sockFds->totalfds;
}

/************************************************************************/
/*			sockSelectResultProcess				*/
/************************************************************************/

ST_INT sockSelectResultProcess (GEN_SOCK_CTRL *serviceCtrl, 
                                int nfds, GENSOCK_FD_SET *sockFds)
{
    GEN_SOCK *pSock;
    GEN_SOCK *pNextSock;
    GEN_SOCK_CONFIG *sockCfg;
    ST_RET rc;
    ST_INT startState;
    ST_INT err;
    ST_RET sockErrorDetected;
#if defined(GENSOCK_THREAD_SUPPORT)
    ST_CHAR bitBucket[100];
    ST_INT recvRet;
#endif

    /* Check for timeout							*/
    if (nfds == 0)
        return (GS_SELECT_TIMEOUT);

    /* Check for error (may happen when sockets are closed while in select)	*/
    if (nfds < 0)
    {
        /* error	*/
        err = SOCKET_ERRORNO;
        if (err == SOCK_INPROGRESS || err == SOCK_INTR)
            return (GS_SELECT_ACTIVE);

#if defined(GENSOCK_THREAD_SUPPORT)
        if (!gs_poll_mode && (err == SOCK_NOTSOCK || err == SOCK_INTR))
            /* If one or more sockets were closed by another thread, this error is expected.*/
            SOCK_LOG_FLOW1 ("Socket select call failed. Expected if one or more sockets closed by another thread. Error: %d", err);
        else
            SOCK_LOG_ERR1 ("Socket select call failed. Error: %d", err);
#else
        SOCK_LOG_ERR1 ("Socket select call failed. Error: %d", err);
#endif
        return (GS_SELECT_ERROR);
    }

    /* OK now we have got some data to read from at least one of the sockets */
    pSock = serviceCtrl->sockList;
    while (pSock && nfds > 0)
    {
        GET_SOCKET_MUTEX
                pNextSock = list_get_next (serviceCtrl->sockList, pSock);
        RELEASE_SOCKET_MUTEX

                sockErrorDetected = SD_FALSE;
        sockCfg = &pSock->sockCfg;

        if (pSock->sockState == GS_STATE_CONNECTED)
        {
            /* Check for data or disconnect on this socket ...  */
            if (FD_ISSET (pSock->hSock, &sockFds->readfds))
            {       /* We have data or a disconnect */
                --nfds;

                startState = pSock->recvState;
                if (_sockCheckRxData (pSock) != SD_SUCCESS)
                    sockErrorDetected = SD_TRUE;
            }

            /* See if we are checking for writability too */
            if (sockCfg->chkWritable && FD_ISSET (pSock->hSock, &sockFds->writefds))
            {
                SOCK_LOG_FLOW1 ("Socket %08lx: Writable", pSock);
                sockCfg->chkWritable = SD_FALSE;	/* one-shot */
                if (sockCfg->secEnable == SD_FALSE)
                    (*sockCfg->uSockWritable)(pSock);
                else
                    (*sockCfg->secWritable)(pSock);
            }
        }
        else if (pSock->sockState == GS_STATE_CONNECTING)
        {  /* Check for activity on this socket ...  */
            /* NOTE: On UNIX, LINUX, QNX the writefds is used to indicate that the	*/
            /*       connection completed or failed. Must call the getsocketopt()	*/
            /*       to check the connection status!					*/
            /*       On Windows writefds set indicates successful connection		*/
            /*       (exceptfds is used to indicate failed connection).		*/
            if (FD_ISSET (pSock->hSock, &sockFds->writefds))
            {
#if !defined(_WIN32)
                SOCK_OPTLEN optlen;
                ST_INT sRet;
                ST_INT connError = 0;

                optlen = sizeof(connError);
                sRet = getsockopt (pSock->hSock, SOL_SOCKET, SO_ERROR, (ST_CHAR *) &connError, &optlen);
                if (sRet == 0)
                {
                    if (connError != 0)
                    {
                        SOCK_LOG_NERR2 ("Socket %08lx: Connect Failed. Error = %d", pSock, connError);
                        pSock->disconnectReason = GS_DISCONNECT_CONNECT_FAILED;
                        sockErrorDetected = SD_TRUE;
                    }
                }
                else
                {
                    SOCK_LOG_ERR2 ("Socket %08lx: getsockopt(...,SOL_SOCKET, SO_ERROR,...) failed, errno=%d.",
                                   pSock, SOCKET_ERRORNO);
                    pSock->disconnectReason = GS_DISCONNECT_CONNECT_FAILED;
                    sockErrorDetected = SD_TRUE;
                }
#endif /* !defined(_WIN32) */

                --nfds;

                if (!sockErrorDetected)
                {
                    SOCK_LOG_FLOW1 ("Socket %08lx: Connected", pSock);
                    pSock->sockState = GS_STATE_CONNECTED;
                    pSock->sockStats.activeTime = time (NULL);

                    if (sockCfg->secConnectProc == NULL)
                        rc = (*sockCfg->uSockConnect)(pSock);
                    else
                        rc = (*sockCfg->secConnectProc)(pSock);

                    if (rc == SD_SUCCESS)
                    {
                        /* See if we got data already ... */
                        if (_sockCheckRxData (pSock) != SD_SUCCESS)
                            sockErrorDetected = SD_TRUE;
                    }
                    else    /* User does not want */
                    {
                        pSock->disconnectReason = GS_DISCONNECT_USR_REFUSED;
                        /* No need to lock, user will not free or access anymore */
                        sockClose (pSock);
                        sockFree (pSock);     /* Allow it to be free'd                */
                    }
                }
            }
            else if (FD_ISSET (pSock->hSock, &sockFds->exceptfds))
            {       /* Connect failed (WNIDOWS ONLY) */
                SOCK_OPTLEN optlen;
                ST_INT sRet;
                ST_INT connError;

                optlen = sizeof(connError);
                sRet = getsockopt (pSock->hSock, SOL_SOCKET, SO_ERROR, (ST_CHAR *) &connError, &optlen);
                if (sRet == 0)
                    SOCK_LOG_NERR2 ("Socket %08lx: Connect Failed. Error = %d", pSock, connError);
                else
                    SOCK_LOG_ERR2 ("Socket %08lx: getsockopt(...,SOL_SOCKET, SO_ERROR,...) failed, errno=%d.",
                                   pSock, SOCKET_ERRORNO);
                --nfds;
                pSock->disconnectReason = GS_DISCONNECT_CONNECT_FAILED;
                sockErrorDetected = SD_TRUE;
            }
        }
        else if (pSock->sockState == GS_STATE_LISTENING)
        {  /* Check for activity on this socket ...  */
            if (FD_ISSET (pSock->hSock, &sockFds->readfds))
            {
                --nfds;
                _sockAccept (pSock);
            }
        }
        else  /* Not really interesting             */
        {
            if (FD_ISSET (pSock->hSock, &sockFds->readfds))
                --nfds;
        }

        if (sockErrorDetected == SD_TRUE)
            _sockServiceDiscardSock (serviceCtrl, pSock);

        pSock = pNextSock;
    } /* While sockets and nfds */

#if defined(GENSOCK_THREAD_SUPPORT)
    /* See if someone woke us by sending us data */
    if (nfds > 0)
    {
        if (FD_ISSET (serviceCtrl->xCallingSock, &sockFds->readfds))
        {
            /* Non-blocking receive, dump data */
            recvRet = recv (serviceCtrl->xCallingSock, bitBucket, sizeof (bitBucket), 0);
            if (recvRet > 0)
            {
                SOCK_LOG_FLOW1 ("Received %d wakeup bytes", recvRet);
            }
            else if (recvRet == 0)
            {
                SOCK_LOG_NERR0 ("Wakeup socket disconnected");
            }
        }
    }
#endif

    return (GS_SELECT_ACTIVE);
}

/************************************************************************/
/*                      _sockServiceDiscardSock                         */
/************************************************************************/
/* Remove a pSock from a service control and allow it to be free'd      */

static ST_VOID _sockServiceDiscardSock (GEN_SOCK_CTRL *serviceCtrl, 
                                        GEN_SOCK *pSock)
{
    SOCK_LOG_FLOW1 ("Socket %08lx: preparing to free", pSock);

    /* The service control is done with this socket, clean it up            */
    /* See if we need to return a receive buffer to the user */
    if (pSock->recvState == RECV_STATE_DATA)
    {
        pSock->sockData->result = SD_FAILURE;
        (*pSock->sockCfg.uSockRx)(pSock, pSock->sockData);
    }

    /* If the socket has not been closed, time to do so */
    GET_SOCKET_MUTEX

            /* Dec the active socket count for a called socket. Note that the     */
            /* listen socket will not be free'd until numActive = 0               */
            if (pSock->role == GS_ROLE_CALLED && pSock->listenSocket)
            --pSock->listenSocket->numActive;

    sockClose (pSock);

    list_unlink (&serviceCtrl->sockList, pSock);
    pSock->serviceCtrl = NULL;
    --serviceCtrl->numSock;
    list_add_last (&_sockClosedList, pSock);
    SIGNAL_FREE_THREAD
            RELEASE_SOCKET_MUTEX
}

/************************************************************************/
/*                      _sockAccept                                    */
/************************************************************************/

static ST_RET _sockAccept (GEN_SOCK *pListenSock)
{
    GEN_SOCK *pSock;
    SOCKET hNewSock;
    ST_BOOLEAN okToAccept;
    ST_INT rc;
    SOCK_ADDRLEN callingAddrLen;
    SOCKADDR_IN callingAddr;

    /* This accept should succeed immediately */
    callingAddrLen = sizeof (callingAddr);
    hNewSock = accept (pListenSock->hSock,
                       (SOCKADDR *) &callingAddr, &callingAddrLen);
    if (hNewSock == INVALID_SOCKET)
    {
        SOCK_LOG_NERR1 ("Socket %08lx: Accept error", pListenSock);
        if (pListenSock->sockState == GS_STATE_LISTENING)
        {
            pListenSock->disconnectReason = GS_DISCONNECT_ACCEPT_FAILED;
        }
        return (SD_FAILURE);
    }

#if !defined(_WIN32)
    if (hNewSock >= FD_SETSIZE)
    {	/* Can't use this socket because illegal to use in "select" call*/
        SOCK_LOG_ERR2 ("Socket %08lx: socket num %d > FD_SETSIZE", pListenSock, hNewSock);
        CLOSE_SOCKET (hNewSock);
        return (SD_FAILURE);
    }
#endif

    /* Got a connection, see if we are still listening ... */
    SOCK_LOG_FLOW1 ("Socket %08lx: Accept success", pListenSock);
    GET_SOCKET_MUTEX
            if (pListenSock->maxActive != 0 && (pListenSock->numActive >= pListenSock->maxActive))
            okToAccept = SD_FALSE;
    else
    okToAccept = SD_TRUE;
    RELEASE_SOCKET_MUTEX
            if (okToAccept == SD_FALSE)
    {
        SOCK_LOG_FLOW1 ("Socket %08lx: Cannot accept, reached maxActive", pListenSock);
        CLOSE_SOCKET (hNewSock);
        return (SD_FAILURE);
    }

    /* OK, we have a go ... */
    pSock = _sockAllocSock (GS_ROLE_CALLED, GS_STATE_CONNECTED,
                            hNewSock, &pListenSock->sockCfg);

    SOCK_LOG_FLOW2 ("Socket %08lx: New called socket %08lx", pListenSock, pSock);

    pSock->listenSocket = pListenSock;
    pSock->callingAddrLen = callingAddrLen;
    pSock->callingAddr = callingAddr;

    if (pSock->sockCfg.secConnectProc == NULL)
        rc = (*pSock->sockCfg.uSockConnect)(pSock);
    else
        rc = (*pSock->sockCfg.secConnectProc)(pSock);

    if (rc == SD_SUCCESS)
        _sockAddSock (pSock);       /* Add to a service list */
    else
    {
        CLOSE_SOCKET (hNewSock);
        chk_free (pSock);
    }
    return (SD_SUCCESS);
}

/************************************************************************/
/*                      _sockCheckRxData                                */
/************************************************************************/

static ST_INT _sockCheckRxData (GEN_SOCK *pSock)
{
    ST_INT numRxd;
    ST_INT totalSize;
    ST_INT bodySize;
    ST_INT huntState;
    ST_RET rc;
    ST_CHAR *rxDest;
    ST_INT rxBufSize;
    ST_BOOLEAN secDataLeft;
    ST_BOOLEAN foundHeader;

    secDataLeft = SD_FALSE;
    do
    {
        foundHeader = SD_FALSE;
        rxDest = pSock->recvBuf+pSock->recvCurrCount;
        rxBufSize =  pSock->recvDoneCount - pSock->recvCurrCount;

        /* Use a non-blocking recv to get what's there */
        /* See if we need to pass it to a receive processing subsystem */
        if (pSock->sockCfg.secRxProc == NULL)
            rc = _sockRecv (pSock, rxDest, rxBufSize, 0, &numRxd);
        else
            rc = (*pSock->sockCfg.secRxProc) (pSock, rxDest, rxBufSize, 0,
                                              &numRxd, &secDataLeft);

        if (rc == SD_SUCCESS)
        {
            if (numRxd)
            {
#ifdef SOCK_FLOW_PRINT	/* DEBUG: enable this to see data flow.	*/
                printf (".");
#endif
                SOCK_LOG_FLOW2 ("Socket %08lx: received %d bytes", pSock, numRxd);
                pSock->recvCurrCount += numRxd;
                if (pSock->recvDoneCount == pSock->recvCurrCount)
                {
                    /* We got all the data we wanted, see if it is the header or data */
                    if (pSock->recvState == RECV_STATE_HUNT)
                    {
                        huntState = GENSOCK_HUNT_UNDERWAY;
                        (*pSock->sockCfg.uSockHunt) (pSock, &huntState,
                                                     pSock->recvBuf, pSock->recvCurrCount, &bodySize);
                        if (huntState == GENSOCK_HUNT_DONE)
                        {
                            /* OK, the hunt is over and we have the length of the buffer to read  */
                            totalSize = pSock->sockCfg.hdrSize + bodySize;
                            SOCK_LOG_FLOWC2 ("Socket %08lx: hunt complete, expecting %d more bytes", pSock, bodySize);
                            (*pSock->sockCfg.uSockRxBufAlloc) (pSock, totalSize, &pSock->sockData);
                            pSock->sockData->dataLen = totalSize;
                            memcpy (pSock->sockData->data, pSock->recvBuf, pSock->sockCfg.hdrSize);

                            if (bodySize)
                            {
                                pSock->recvState = RECV_STATE_DATA;
                                pSock->recvBuf = (ST_CHAR *) pSock->sockData->data + pSock->sockCfg.hdrSize;
                                pSock->recvCurrCount = 0;
                                pSock->recvDoneCount = bodySize;
                                foundHeader = SD_TRUE;
                            }
                            else /* No body, just header */
                            {
                                ++pSock->sockStats.numRecv;

                                /* Give the data to the user... */
                                pSock->sockData->result = SD_SUCCESS;
                                (*pSock->sockCfg.uSockRx)(pSock, pSock->sockData);

                                /* Now hunt for the next */
                                pSock->recvState = RECV_STATE_HUNT;
                                pSock->recvDoneCount = pSock->sockCfg.hdrSize;
                                pSock->recvCurrCount = 0;
                                pSock->recvBuf = pSock->hdrBuf;
                            }
                        }
                        else if (huntState == GENSOCK_HUNT_RESET)
                        {
                            huntState = GENSOCK_HUNT_UNDERWAY;
                            pSock->recvCurrCount = 0;
                        }
                        else if (huntState == GENSOCK_HUNT_DISCONNECT)
                        {		/* beginning of packet is invalid	*/
                            pSock->recvCurrCount = 0;
                            rc = SD_FAILURE; 	/* this should cause an immediate disconnect*/
                        }
                    }
                    else /* Not hunting, state is RECV_STATE_DATA */
                    {
                        SOCK_LOG_FLOWC1 ("Socket %08lx: got body", pSock);
                        ++pSock->sockStats.numRecv;

                        /* Give the data to the user... */
                        pSock->sockData->result = SD_SUCCESS;
                        (*pSock->sockCfg.uSockRx)(pSock, pSock->sockData);

                        /* Now hunt for the next */
                        pSock->recvState = RECV_STATE_HUNT;
                        pSock->recvDoneCount = pSock->sockCfg.hdrSize;
                        pSock->recvCurrCount = 0;
                        pSock->recvBuf = pSock->hdrBuf;
                    }
                } /* Got all expected data */
            } /* Got some data */
        }
    } while (rc == SD_SUCCESS && (secDataLeft == SD_TRUE || foundHeader == SD_TRUE));
    return (rc);
}

/************************************************************************/
/*                      _sockRecv                                       */
/************************************************************************/

ST_RET _sockRecv (GEN_SOCK *pSock, ST_CHAR *dest, 
                  ST_INT maxRx, ST_INT flags, ST_INT *rxCountOut)
{
    ST_INT recvRet;
    ST_RET retVal;
    int err;

    /* All socketa are non-blocking, so recv will NOT block.	*/
    recvRet = recv (pSock->hSock, dest, maxRx, flags);
    if (recvRet > 0)
    {
        *rxCountOut = recvRet;
        return (SD_SUCCESS);
    }

    /* Not a clean receive, see if we have a disconnect */
    if (recvRet == 0)
    {
        pSock->disconnectReason = GS_DISCONNECT_CLOSED;
        SOCK_LOG_FLOW1 ("Socket %08lx: Socket disconnect detected by recv",pSock);
        sockClose (pSock);
        return (SD_FAILURE);
    }

    /* Some kind of error */
    err = SOCKET_ERRORNO;
    switch (err)			/* See if recoverable */
    {
    case SOCK_WOULDBLOCK:
    case SOCK_INTR:
    case SOCK_TIMEDOUT:
    case SOCK_INPROGRESS:	/* Seen for Solaris 8 */
        *rxCountOut = 0;
        retVal = SD_SUCCESS;
        break;

    default:
        SOCK_LOG_FLOW2 ("Socket %08lx: Socket error detected by recv (%d)",
                        pSock, err);
        pSock->disconnectReason = GS_DISCONNECT_RECV_FAILED;
        sockClose (pSock);
        retVal = SD_FAILURE;
        break;
    }

    return (retVal);
}

/************************************************************************/
/*                      _sockAllocSock                                  */
/************************************************************************/

GEN_SOCK *_sockAllocSock (ST_INT role, ST_INT sockState, 
                          SOCKET hSock, GEN_SOCK_CONFIG *sockCfg)
{
    GEN_SOCK *pSock;
    ST_ULONG nonblock_on=1;	/* CRITICAL: must be non-zero to enable non-blocking*/
    int sRet;
    /* yang modify */
#ifdef WIN32
    //	YANGTCP_KEEPALIVE inKeepAlive, outKeepAlive;
    //	unsigned long ulInLen, ulOutLen, ulBytesReturn;
#else 
    int keepIdle, keepInterval, keepCount;
#endif

#if !defined(_WIN32)
    assert (hSock < FD_SETSIZE);	/* this should have already been checked*/
#endif

    pSock = chk_calloc (1, sizeof (GEN_SOCK));
    pSock->hSock = hSock;
    pSock->role = role;
    pSock->sockCfg = *sockCfg; /* Copy socket config */
    if (sockCfg->setSockOpts)
    {
        if (role == GS_ROLE_LISTENING)
        {		/* set REUSEADDR option ONLY if Listen socket	*/
            sRet = setsockopt (hSock, SOL_SOCKET, SO_REUSEADDR,
                               (ST_CHAR *) &sockCfg->reuseAddr, sizeof(sockCfg->reuseAddr));
        }
        else
        {		/* set all other options ONLY if NOT Listen socket	*/
            sRet = setsockopt (hSock, IPPROTO_TCP, TCP_NODELAY,
                               (ST_CHAR *) &sockCfg->noDelay, sizeof(sockCfg->noDelay));

            sRet = setsockopt (hSock, SOL_SOCKET, SO_KEEPALIVE,
                               (ST_CHAR *) &sockCfg->keepAlive, sizeof(sockCfg->keepAlive));

            /*yang modify*/
            if (sockCfg->keepAlive){
                sRet = setsockopt (hSock, SOL_SOCKET, SO_KEEPALIVE,
                                   (ST_CHAR *) &sockCfg->keepAlive, sizeof(sockCfg->keepAlive));
#ifdef WIN32
                /*        ulInLen = sizeof(YANGTCP_KEEPALIVE);
        ulOutLen = sizeof(YANGTCP_KEEPALIVE);
        ulBytesReturn = 0;

        //设置socket的keep alive为5秒，并且发送次数为3次
        inKeepAlive.onoff = 1;
        inKeepAlive.keepaliveinterval = 5000;
        inKeepAlive.keepalivetime = 15000;
        outKeepAlive.onoff = 0;
        outKeepAlive.keepaliveinterval = 0;
        outKeepAlive.keepalivetime = 0;
        
        sRet = WSAIoctl((unsigned int)hSock, SIO_KEEPALIVE_VALS, (LPVOID)&inKeepAlive, ulInLen,
                                        (LPVOID)&outKeepAlive, ulOutLen, &ulBytesReturn, NULL, NULL);
*/
#else
#ifndef sun
                keepIdle = 15;
                keepInterval = 5;
                keepCount = 3;

                sRet = setsockopt(hSock, SOL_TCP,TCP_KEEPIDLE, (void *)&keepIdle, sizeof(keepIdle));
                sRet = setsockopt(hSock, SOL_TCP,TCP_KEEPINTVL, (void *)&keepInterval, sizeof(keepInterval));
                sRet = setsockopt(hSock, SOL_TCP,TCP_KEEPCNT, (void *)&keepCount, sizeof(keepCount));
#endif
#endif
            }

            if (sockCfg->rcvBufSize > 0)
            {
                sRet = setsockopt (hSock, SOL_SOCKET, SO_RCVBUF,
                                   (ST_CHAR *) &sockCfg->rcvBufSize, sizeof(sockCfg->rcvBufSize));
            }
            if (sockCfg->sndBufSize > 0)
            {
                sRet = setsockopt (hSock, SOL_SOCKET, SO_SNDBUF,
                                   (ST_CHAR *) &sockCfg->sndBufSize, sizeof(sockCfg->sndBufSize));
            }
        }
    }

    pSock->sockState = sockState;

    /* Make the socket non-blocking */
    sRet = ioctlsocket (pSock->hSock, FIONBIO, &nonblock_on);

    pSock->sockStats.createdTime = time (NULL);
    return (pSock);
}

/************************************************************************/
/*                      _sockAddSock                                    */
/************************************************************************/

ST_VOID _sockAddSock (GEN_SOCK *pSock)
{
    GEN_SOCK_CTRL *serviceCtrl;

    if (pSock->role == GS_ROLE_CALLED && pSock->listenSocket)
        ++pSock->listenSocket->numActive;

    /* Set receive mode to start hunting ... not needed for listen socks    */
    pSock->recvState = RECV_STATE_HUNT;
    pSock->recvDoneCount = pSock->sockCfg.hdrSize;
    pSock->recvCurrCount = 0;
    pSock->recvBuf = pSock->hdrBuf;

    /* Find a service thread with capacity */
    GET_SOCKET_MUTEX
            serviceCtrl = _sockServiceList;
    while (serviceCtrl != NULL)
    {
        if (serviceCtrl->numSock < GS_MAX_SOCK_PER_SERVICE)
            break;

        serviceCtrl = list_get_next (_sockServiceList, serviceCtrl);
    }
    if (serviceCtrl == NULL)
    {
        serviceCtrl = _sockAddServiceCtrl ();
#if defined(GENSOCK_THREAD_SUPPORT)
        if (!gs_poll_mode)
            _sockAddServiceThread (serviceCtrl);
#endif
    }
    /* Add to the tracking list */
    list_add_last (&serviceCtrl->sockList, pSock);
    pSock->serviceCtrl = serviceCtrl;
    ++serviceCtrl->numSock;
    sockServiceWake (serviceCtrl);
    RELEASE_SOCKET_MUTEX
}

/************************************************************************/
/************************************************************************/
/* POLLING MODEL SPECIFIC 						*/
/************************************************************************/
/*                      sockServiceAll                                  */
/************************************************************************/

/* For use in polled environment */
ST_VOID sockServiceAll (ST_LONG timeOut)
{
    GEN_SOCK_CTRL *serviceCtrl;

    /* This function only executes in the polled mode */
#if defined(GENSOCK_THREAD_SUPPORT)
    if (!gs_poll_mode)
        return;
#endif

    serviceCtrl = _sockServiceList;
    while (serviceCtrl != NULL)
    {
        sockCtrlService (serviceCtrl, timeOut);
        serviceCtrl = list_get_next (_sockServiceList, serviceCtrl);
    }
    sockServiceFreeList ();
}

/************************************************************************/
/* End of polling specific functions 					*/
/************************************************************************/
/************************************************************************/
/* THREAD MODEL SPECIFIC 						*/
/************************************************************************/
#if defined(GENSOCK_THREAD_SUPPORT)
/************************************************************************/
/*                      _sockAddServiceThread                            */
/************************************************************************/

static ST_RET _sockAddServiceThread (GEN_SOCK_CTRL *serviceCtrl)
{
    ST_RET rc;

    serviceCtrl->serviceEvent = gs_get_event_sem (SD_FALSE);
    if (!serviceCtrl->serviceEvent)
    {
        SOCK_LOG_ERR0 ("Could not get service event");
    }

    /* Create a set of wakeup sockets for this service control */
    if (!gs_poll_mode)
        rc = sockCreateWakeupSockets (gs_wakeup_port, 100,
                                      &serviceCtrl->wakeupPort,
                                      &serviceCtrl->xCallingSock, &serviceCtrl->xCalledSock);

    rc = gs_start_thread (_sockServiceThread, serviceCtrl,
                          &serviceCtrl->thService,
                          &serviceCtrl->tIdService);
    return (rc);
}

/************************************************************************/
/*                      _sockServiceThread                              */
/************************************************************************/

static ST_THREAD_RET ST_THREAD_CALL_CONV _sockServiceThread (ST_THREAD_ARG pArg)
{
    GEN_SOCK_CTRL *serviceCtrl;
    GEN_SOCK *pSock;
    ST_INT ret;

    serviceCtrl = (GEN_SOCK_CTRL *) pArg ;
    while (_gTerminateService == SD_FALSE)
    {
        ret = sockCtrlService (serviceCtrl, gs_select_timeout);
        switch (ret)
        {
        case GS_SELECT_NO_ACTIVE_SOCK:    /* Nothing on our list  */
            gs_wait_event_sem (serviceCtrl->serviceEvent, 10000);
            break;

        case GS_SELECT_ACTIVE:            /* Action!              */
            break;

        case GS_SELECT_TIMEOUT:           /* No action            */
            break;

        case GS_SELECT_ERROR:             /* Error                */
            gs_wait_event_sem (serviceCtrl->serviceEvent, 1000);
            break;

        case GS_SELECT_TERMINATED:        /* Terminating          */
            break;

        default:
            break;
        }
    } /* While not terminate */


    /* Close all sockets associated with the service control */
    while (serviceCtrl->sockList)
    {
        pSock = serviceCtrl->sockList;
        _sockServiceDiscardSock (serviceCtrl, pSock);
    }

    return (ST_THREAD_RET_VAL);
}

/************************************************************************/
/*                      _sockStartFreeThread                             */
/************************************************************************/

static ST_RET _sockStartFreeThread ()
{
    ST_RET  rc;

    _gFreeEvent = gs_get_event_sem (SD_FALSE);
    if (!_gFreeEvent)
    {
        SOCK_LOG_ERR0 ("Could not get free event");
        return SD_FAILURE;
    }

    rc = gs_start_thread (_sockThreadFree, NULL, &_gThFree, &_gTIdFree);
    if (rc != SD_SUCCESS)
    {
        SOCK_LOG_ERR0 ("Could not start free thread");
        gs_free_event_sem (_gFreeEvent);
        return SD_FAILURE;
    }
    return (SD_SUCCESS);
}

/************************************************************************/
/*                      _sockThreadFree                                 */
/************************************************************************/

static ST_THREAD_RET ST_THREAD_CALL_CONV _sockThreadFree (ST_THREAD_ARG pArg)
{
    SOCK_LOG_FLOW0 ("sockThreadFree");
    while (_gTerminateFree == SD_FALSE)
    {
        /* Wait for some change to the 'closed' list */
        gs_wait_event_sem (_gFreeEvent, 10000);
        sockServiceFreeList ();
    }

    return (ST_THREAD_RET_VAL);
}

/************************************************************************/
/************************************************************************/
/*                      sockCreateWakeupSockets                         */
/* This function will create pair of sockets that can be used for	*/
/* signaling an event.							*/
/************************************************************************/

ST_RET sockCreateWakeupSockets (ST_UINT16 basePort, ST_UINT portRange,
                                ST_UINT16 *usedPort,
                                SOCKET *callingSock, SOCKET *calledSock)
{
    ST_UINT16 wakeupPort = basePort;
    SOCKET xCallingSock, xCalledSock;
    SOCKET hListenSock;
    SOCK_ADDRLEN callingAddrLen;
    SOCKADDR_IN callingAddr;
    ST_ULONG nonblock_on=1;	/* CRITICAL: must be non-zero to enable non-blocking*/
    struct sockaddr_in localAddr;
    ST_INT noDelay;
    ST_INT keepAlive;
    ST_INT reuseAddr;
    ST_UINT i;
    int sRet;

    /* Step 1: Make a non-blocking listen socket */
    hListenSock = socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (hListenSock == INVALID_SOCKET)
    {
        SOCK_LOG_ERR0 ("XSocket: socket() failed");
        return (SD_FAILURE);
    }

    sRet = ioctlsocket (hListenSock, FIONBIO, &nonblock_on);
    reuseAddr = 0;
    sRet = setsockopt (hListenSock, SOL_SOCKET, SO_REUSEADDR,
                       (ST_CHAR *) &reuseAddr, sizeof(reuseAddr));

    memset((char *)(&localAddr), 0, sizeof(localAddr));
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons (wakeupPort);
    localAddr.sin_addr.s_addr = htonl (INADDR_ANY);

    /* Try up to the next <portRange> ports in this range */
    for (i = 0; i < portRange; ++i)
    {
        sRet = bind (hListenSock, (struct sockaddr *)&localAddr, sizeof(localAddr));
        if (sRet == 0)
        {
            SOCK_LOG_FLOW1 ("XSocket Bind on port: %d", (ST_UINT) wakeupPort);
            break;
        }

        SOCK_LOG_FLOW2 ("XSocket Bind failure on port: %d. XSocket bind() error: %d", (ST_UINT) wakeupPort, SOCKET_ERRORNO);
        wakeupPort++;
        localAddr.sin_port = htons(wakeupPort);

        sMsSleep (2);
    }

    /* App may still function if unable to create Wakeup Socket, but let user know with ERR log */
    if (sRet != 0)
    {
        SOCK_LOG_ERR1 ("Unable to create Wakeup Socket. XSocket bind() error: %d", SOCKET_ERRORNO);
        CLOSE_SOCKET (hListenSock);
        return (SD_FAILURE);
    }

    sRet = listen (hListenSock, 1000);
    if (sRet != 0)
    {
        SOCK_LOG_ERR1 ("XSocket listen() error %d", SOCKET_ERRORNO);
        CLOSE_SOCKET (hListenSock);
        return (SD_FAILURE);
    }


    /* Step 2: Do a non-blocking connect */
    xCallingSock = socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (xCallingSock == INVALID_SOCKET)
    {
        SOCK_LOG_ERR0 ("XSocket: socket() failure");
        CLOSE_SOCKET (hListenSock);
        return (SD_FAILURE);
    }

    noDelay = 1;
    keepAlive = 0;
    sRet = setsockopt (xCallingSock, IPPROTO_TCP, TCP_NODELAY,
                       (ST_CHAR *) &noDelay, sizeof(noDelay));
    sRet = setsockopt (xCallingSock, SOL_SOCKET, SO_KEEPALIVE,
                       (ST_CHAR *) &keepAlive, sizeof(keepAlive));

    /* Set up the socket address */
    memset((char *)(&localAddr), 0, sizeof(localAddr));
    localAddr.sin_family = AF_INET;
    localAddr.sin_addr.s_addr = inet_addr ("127.0.0.1");
    localAddr.sin_port = htons (wakeupPort);

    /* Make the calling socket non-blocking */
    sRet = ioctlsocket (xCallingSock, FIONBIO, &nonblock_on);

    /* Do non-blocking connect */
    sRet = connect (xCallingSock, (struct sockaddr *)&localAddr, sizeof(localAddr));
    if (sRet >= 0)
    {
        SOCK_LOG_FLOW1 ("XSocket connected on port=%d", (ST_UINT) wakeupPort);
    }
    else
    {
        sRet = SOCKET_ERRORNO;
        if (sRet == SOCK_WOULDBLOCK || sRet == SOCK_INPROGRESS)
        {
            SOCK_LOG_FLOW0 ("XSocket Connection pending");
        }
        else
        {
            CLOSE_SOCKET (hListenSock);
            CLOSE_SOCKET (xCallingSock);
            SOCK_LOG_ERR1 ("XSocket connect() error %d", sRet);
            return (SD_FAILURE);
        }
    }

    /* Step 3: Do non-blocking accept */
    callingAddrLen = sizeof (callingAddr);

    for (i = 0; i < 50; ++i)
    {
        xCalledSock = accept (hListenSock, (SOCKADDR *) &callingAddr, &callingAddrLen);
        if (xCalledSock != INVALID_SOCKET)
            break;
        sMsSleep (2);
    }

    if (xCalledSock == INVALID_SOCKET)
    {
        sRet = SOCKET_ERRORNO;
        CLOSE_SOCKET (xCallingSock);
        CLOSE_SOCKET (hListenSock);
        SOCK_LOG_ERR1 ("XSocket accept() error %d", sRet);
        return (SD_FAILURE);
    }

    SOCK_LOG_FLOW1 ("XSocket Accept success on port=%d", wakeupPort);
    noDelay = 1;
    keepAlive = 0;
    sRet = setsockopt (xCalledSock, IPPROTO_TCP, TCP_NODELAY,
                       (ST_CHAR *) &noDelay, sizeof(noDelay));
    sRet = setsockopt (xCalledSock, SOL_SOCKET, SO_KEEPALIVE,
                       (ST_CHAR *) &keepAlive, sizeof(keepAlive));

    /* Make the called socket non-blocking */
    sRet = ioctlsocket (xCalledSock, FIONBIO, &nonblock_on);

    CLOSE_SOCKET (hListenSock);

    /* wakeup sockets pair connected */
    *usedPort = wakeupPort;
    *callingSock = xCallingSock;
    *calledSock = xCalledSock;
    return (SD_SUCCESS);
}

/************************************************************************/
/* End of thread specific functions 					*/
#endif /* #if defined(GENSOCK_THREAD_SUPPORT */
/************************************************************************/

/************************************************************************/
/************************************************************************/
/*                      sockLogState                                    */
/************************************************************************/

ST_VOID sockLogState ()
{
    GEN_SOCK_CTRL *serviceCtrl;
    GEN_SOCK *pSock;
    ST_INT serviceCount;
    ST_INT sockCount;

    GET_SOCKET_MUTEX

            SLOGALWAYS0 ("GEN_SOCK STATE:");
    SLOGCALWAYS1 ("  Service Control List (%d)", list_get_sizeof (_sockServiceList));
    serviceCtrl = _sockServiceList;

    serviceCount = 1;
    while (serviceCtrl != NULL)
    {
        SLOGCALWAYS1 ("    %d) Service Control", serviceCount++);
        SLOGCALWAYS1 ("        %d sockets", serviceCtrl->numSock);
#if defined(GENSOCK_THREAD_SUPPORT)
        SLOGCALWAYS3 ("        Wakeup Port: %d, xCalledSock: %d xCallingSock: %d",
                      serviceCtrl->wakeupPort,
                      serviceCtrl->xCalledSock,
                      serviceCtrl->xCallingSock);
#endif
        sockCount = 1;
        pSock = serviceCtrl->sockList;
        while (pSock != NULL)
        {
            SLOGCALWAYS1 ("        %d) Socket Control", sockCount++);
            sockLogSockState (pSock,"              ");
            pSock = list_get_next (serviceCtrl->sockList, pSock);
        }
        serviceCtrl = list_get_next (_sockServiceList, serviceCtrl);
    }

    SLOGCALWAYS1 ("  Socket Free List (%d)", list_get_sizeof (_sockClosedList));
    sockCount = 1;
    pSock = _sockClosedList;
    while (pSock)
    {
        SLOGCALWAYS1 ("    %d) Socket Control", sockCount++);
        sockLogSockState (pSock, "         ");
        pSock = list_get_next (_sockClosedList, pSock);
    }

    RELEASE_SOCKET_MUTEX
}


/************************************************************************/
/*                      sockLogSockState                                */
/************************************************************************/

ST_VOID sockLogSockState (GEN_SOCK *pSock, ST_CHAR *prefix)
{
    ST_CHAR *str;

    if (prefix == NULL)
        prefix = "";

    switch (pSock->role)
    {
    case GS_ROLE_CALLED:
        str = "Called";
        break;
    case GS_ROLE_CALLING:
        str = "Calling";
        break;
    case GS_ROLE_LISTENING:     /* Not valid */
        str = "Lisening";
        break;
    default:
        str = "Invalid";
        break;
    }
    SLOGCALWAYS2 ("%sRole : %s", prefix, str);


    switch (pSock->sockState)
    {
    case GS_STATE_LISTENING  :
        str = "LISTENING";
        break;

    case GS_STATE_FAILED_LISTEN  :
        str = "FAILED LISTEN";
        break;

    case GS_STATE_STOPPING_LISTEN :
        str = "STOPPING_LISTEN";

    case GS_STATE_CONNECTING :
        str = "CONNECTING";
        break;

    case GS_STATE_CONNECTED  :
        str = "CONNECTED";
        break;

    case GS_STATE_CLOSED  :
        str = "CLOSED";
        break;

    default:
        str = "Invalid";
        break;
    }

    SLOGCALWAYS2 ("%sState: %s", prefix, str);
    str = ctime (&pSock->sockStats.createdTime);
    str[24] = 0;
    SLOGCALWAYS2 ("%sTime Created: %s", prefix, str);
    if (pSock->sockStats.activeTime)
    {
        str = ctime (&pSock->sockStats.activeTime);
        str[24] = 0;
        SLOGCALWAYS2 ("%sTime Active: %s", prefix, str);
    }
    SLOGCALWAYS2 ("%sNum Group Msgs Queued: %d", prefix, pSock->sockTxQueueGroupCnt);
    SLOGCALWAYS2 ("%sNum Msgs (RFC1006) Sent: %ld", prefix, pSock->sockStats.numSend);
    SLOGCALWAYS2 ("%sNum Msgs (RFC1006) Recv: %ld", prefix, pSock->sockStats.numRecv);
    SLOGCALWAYS2 ("%sReady to Free: %d", prefix, pSock->readyToFree);
}


/************************************************************************/
/*			sockGetRemAddrInfo				*/
/************************************************************************/

ST_RET sockGetRemAddrInfo (GEN_SOCK *pSock, SOCKADDR_IN *remSockAddrDest, 
                           ST_CHAR **remAddrTxtOut, ST_INT *portOut)
{
    SOCKADDR_IN peer;
    SOCKADDR_IN *pp;
    ST_INT len;
    ST_RET ret;

    if (remSockAddrDest)
        pp = remSockAddrDest;
    else
        pp = &peer;

    len = sizeof (SOCKADDR_IN);
    ret = getpeername (pSock->hSock, (struct sockaddr *) pp, &len);
    if (ret == SD_SUCCESS)
    {
        if (remAddrTxtOut != NULL)
            *remAddrTxtOut = inet_ntoa (pp->sin_addr);

        if (portOut != NULL)
            *portOut =  (ST_INT) ntohs (pp->sin_port);
    }
    return (ret);
}

/* --------------------------------------------	*/
/*	Misc socket related functions		*/
/* --------------------------------------------	*/

/************************************************************************/
/*			convertIpAddr					*/
/*----------------------------------------------------------------------*/
/* This function will take pointer to IP address (host string or dotted	*/
/* notation string) and convert it to unsigned long value.		*/
/* If the useGetHostByName is SD_TRUE the gethostbyname() function will	*/
/* be called when the inet_addr(ipAddrStr) produced INADDR_NONE return.	*/
/* (host name was used or dotted notation was invalid).			*/
/* RETURN:								*/
/*	ULONG != 0	converted IP Addr to ST_ULONG value or		*/
/*	0		if function failed				*/
/*			Note: 0.0.0.0 would be invalid because we	*/
/*                            return 0 for conversion error.		*/
/************************************************************************/
ST_ULONG convertIPAddr (ST_CHAR *ipAddrStr, ST_BOOLEAN useGetHostByName)
{
    ST_ULONG   ipAddr = 0;
    ST_CHAR   *dotPtr;

#ifdef _WIN32
    /* init WinSock interface	*/
    static ST_BOOLEAN bWSAStarted = SD_FALSE;
    WSADATA	wsaData;
    ST_INT  wRet;

    /* make sure sockets initialized before we call any socket functions	*/
    if (!bWSAStarted)
    {
        if (wRet = WSAStartup(0x0101, &wsaData))
        {
            SLOGALWAYS1 ("convertIPAddr: unable to initialize WinSock interface to use version 1.1 (error=%d)", wRet);
            return (ipAddr);
        }
        bWSAStarted = SD_TRUE;
    }
#endif /* _WIN32 */

    if (ipAddrStr == NULL || strlen(ipAddrStr) == 0)
    {
        SLOGALWAYS0 ("convertIPAddr: conversion failed, ipAddrStr=NULL or ipAddrStr is empty");
        return (ipAddr);
    }

    /* Since inet_addr() considers following addresses valid:
     a.b.c.d  (Internet addr)
     a.b.c    (Class B addr)
     a.b      (Class A addr)
     a        stored directly
     we will pass to  inet_addr only valid ipAddrStr in form of Internet Addr	*/

    /* call inet_addr if we find 3 '.' in the ipAddrStr (and do not use strtok)	*/
    if ((dotPtr = strstr(ipAddrStr, ".")) != NULL)
        if ((dotPtr+1 < ipAddrStr+strlen(ipAddrStr)) && (dotPtr = strstr(dotPtr+1, ".")) != NULL)
            if ((dotPtr+1 < ipAddrStr+strlen(ipAddrStr)) && (dotPtr = strstr(dotPtr+1, ".")) != NULL)
            {
                ipAddr = (ST_ULONG) inet_addr (ipAddrStr);
                /* NOTE: some systems return from the inet_addr() unsigned int (LINUX)	*/
                /*       and some return unsigned long (Windows).			*/
            }

    if (ipAddr == 0 || ipAddr == htonl(INADDR_NONE))
    {
        if (useGetHostByName)
        {
            struct hostent *pHostEnt = NULL;	/* host database entry for remote host	*/
            /* UNIX IEEE: the behavior of gethostbyname() when passed a numeric	*/
            /*            address string is unspecified 				*/
            /*            DEBUG: should we check for it?				*/
            pHostEnt = gethostbyname(ipAddrStr);
            if (pHostEnt != NULL)
                ipAddr = (ST_ULONG) (*(ST_UINT32 *)(pHostEnt->h_addr));
            else
            {
                ipAddr = 0;
                SLOGALWAYS2 ("convertIPAddr : gethostbyname IPAddr='%s'conversion error=0x%x",
                             ipAddrStr, SOCKET_ERRORNO);
            }
        }
        else
        {
            ipAddr = 0;
            SLOGALWAYS1 ("convertIPAddr : IPAddr='%s'conversion error", ipAddrStr);
        }
    }

    return (ipAddr);
}
