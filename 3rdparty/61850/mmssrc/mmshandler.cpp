#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include <QCoreApplication>
#include <QHostInfo>
#include <QtDebug>
#include <QHostAddress>
#include <QBitArray>
#include <QTcpSocket>
#include <QSettings>
#include <QDateTime>

#include "mmshandler.h"
#include "glbtypes.h"
#include "mvl_acse.h"
#include "mvl_defs.h"
#include "lean_a.h"
//#include "../tool/toolapi.h"

#define	TP0_ENABLED
#include "tp4.h"
#include "acse2.h"
#define PLATFORM_DIR_CONFIG "../etc"

// mvl_cfg_info 是 SISCO 栈内部的全局配置指针（mvl_start_acse 用 chk_calloc 分配，
// mvl_end_acse 不释放）；启停周期内由本模块负责释放，避免反复重启泄漏。
extern MVL_CFG_INFO *mvl_cfg_info;
static ST_CHAR *spareMem;   // 供 init_mem/mem_chk 错误处理使用的备用内存

// —— 移植适配（pointmatchguide）——
// 原实现以进程 CWD 为基准读取 ../etc/p61850.ini，启动方式不同会失效；
// 改为相对可执行文件（<appDir>/../etc/p61850.ini，与 MMSServer::getPathByRootDir 一致）。
static QString p61850IniPath()
{
    return QCoreApplication::applicationDirPath() + "/../etc/p61850.ini";
}

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = (char*)__FILE__;
#endif

MMSHandler::MMSHandler(QObject *parent) :
    QObject(parent)
{

    m_timeError=false;
    m_timeFail=false;
    m_doingEvent=false;
    m_bStarted=false;
    connect(&m_thread,
            SIGNAL(DoEvent()),
            this,
            SLOT(DoEvent())
            );
    QSettings s(p61850IniPath(), QSettings::IniFormat);
    s.beginGroup("MMS");
    m_pduSize = s.value("pdu_size", 1024).toInt();
    s.endGroup();
	m_instance = this;

}


MMSHandler::~MMSHandler()
{
    // 复用 stopThread：停止事件线程并拆除 ACSE 栈，避免与重启路径逻辑分叉
    stopThread();
}

void MMSHandler::stopThread()
{
    // 先撤下"栈可用"标志：m_thread 在退出前可能已 emit 最后一帧 DoEvent，
    // 该事件会在本线程拆除栈之后才被事件循环派发；若不设守卫，DoEvent 会
    // 进入已释放的 mvl_comm_serve（tp0_conn_arr 已置空）造成析构期 use-after-free。
    const bool needTeardown = m_bStarted;
    m_bStarted = false;
    m_thread.SetStop(true);
    // 等待事件线程退出后再拆除 ACSE 栈，避免拆除期间仍有事件在跑
    if (!m_thread.wait(1000))
        return;
    if (needTeardown) {
        // 拆除连接并终止 COPP，使后续 InitServer 可再次 mvl_start_acse 成功
        mvl_end_acse();
    }
    // 释放启停周期分配的堆资源（InitServer/init_mem/mvl_start_acse），
    // 避免服务反复启停时内存持续泄漏。
    if (spareMem) {
        free(spareMem);
        spareMem = nullptr;
    }
    if (mvl_init_resp_info) {
        delete mvl_init_resp_info;
        mvl_init_resp_info = nullptr;
    }
    if (mvl_cfg_info) {
        chk_free(mvl_cfg_info);
        mvl_cfg_info = nullptr;
    }
    // 复位停止标志，允许事件线程在重启时再次 start() 运行
    m_thread.SetStop(false);
}

bool MMSHandler::IsDoingEvent()
{
    return m_doingEvent;
}

void MMSHandler::DoEvent()
{
    m_doingEvent=true;
    // 守卫：stopThread 已将 m_bStarted 置 false（栈拆除中/已拆），
    // 残留排队的 DoEvent 直接退出，不得触碰已释放的 ACSE 栈。
    while (m_bStarted && mvl_comm_serve ()) {
        ;
    }
    m_doingEvent=false;
}

MMSHandler* MMSHandler::m_instance=0;

MMSHandler* MMSHandler::GetInstance()
{
    if(!m_instance){
        m_instance = new MMSHandler(qApp);
    }
    return m_instance;
}

int MMSHandler::GetTypeSize(int typeID)
{
    RUNTIME_TYPE 	*rt;
    ST_INT 		rt_len;
    if (mvl_get_runtime (typeID, &rt, &rt_len) == SD_SUCCESS)
        return rt->offset_to_last;
    else return -1;
}

QString MMSHandler::GetTypeTDL(int id)
{
    QString tdl;
    if(id == -1) {
        return tdl;
    }
    QByteArray buf;
    buf.resize(5000);
    ST_INT	rt_num;
    RUNTIME_TYPE* rt;
    mvl_get_runtime (id, &rt, &rt_num);
    if(ms_runtime_to_tdl (rt, rt_num, buf.data(), 5000) <= 0) {
        return tdl;
    }
    return buf;
}

int MMSHandler::GetTypeIdFromAsn1(const QByteArray& asn1)
{
    char* tdl = ms_asn1_to_tdl((uchar*)asn1.data(),asn1.size(),2048);
    if(!tdl){
        return -1;
    }
    QString stdl = tdl;
    chk_free(tdl);
    return GetTypeIdFromTdl(stdl);
}

int MMSHandler::GetTypeIdFromTdl(const QString &tdl)
{
    QMap<QString,int>::Iterator it = m_mapType.find(tdl);
    if(it!=m_mapType.end()){
        return it.value();
    }
    int id = mvl_type_id_create_from_tdl (0, (char*)tdl.toUtf8().data());
    if(id<0){
        return -1;
    }
    m_mapType[tdl]=id;
    return id;
}

void MMSHandler::SetTimeFail(bool v)
{
    m_timeFail=v;
}

void MMSHandler::SetTimeError(bool v)
{
    m_timeError=v;
}

bool MMSHandler::IsTimeFail()
{
    return m_timeFail;
}

bool MMSHandler::IsTimeError()
{
    return m_timeError;
}

bool MMSHandler::InitClient()
{
    if(m_thread.isRunning()){
        return true;
    }
    if(!Init()){
        return false;
    }
    tp0_cfg.max_tpdu_len = m_pduSize;
    tp0_cfg.max_num_conns = 1000;
    tp0_cfg.keepalive = SD_TRUE;
    tp0_cfg.max_spdu_outst = 100;
    if(!InitCfg(1000,0,50000)){
        return false;
    }
    // 与 InitServer 保持一致：先置栈就绪标志再启动事件线程，DoEvent 守卫依赖它
    m_bStarted = true;
    m_thread.start();
    return true;
}

QString MMSHandler::GetIpOfNetInfo(MVL_NET_INFO *net_info)
{
    if(!net_info) {
        return QString();
    }
    ACSE_CONN*  pConn = (ACSE_CONN *)(net_info->acse_conn_id) ;
    if( !pConn) {
        return QString();
    }

    ST_INT num = pConn->tp4_conn_id-MIN_TP0_CONN_ID;
    if(num < 0) {
        return QString();
    }
    if(num >= tp0_cfg.max_num_conns) {
        return QString();
    }

    uint ip_addr =  tp0_conn_arr[num].sock_info->ip_addr;
    QHostAddress addr;
    addr.setAddress(ntohl(ip_addr));
    return addr.toString();
}

uint MMSHandler::GetRemoteIpOfNetInfo(MVL_NET_INFO *net_info)
{
    if(!net_info) {
        return 0;
    }
    ACSE_CONN*  pConn = (ACSE_CONN *)(net_info->acse_conn_id) ;
    if( !pConn)  {
        return 0;
    }

    ST_INT num = pConn->tp4_conn_id-MIN_TP0_CONN_ID;
    if(num < 0) {
        return 0;
    }
    if(num >= tp0_cfg.max_num_conns){
        return 0;
    }
    SOCK_INFO* sock = tp0_conn_arr[num].sock_info;
    SOCKADDR_IN addrLocal;
    memset(&addrLocal,0,sizeof(addrLocal));
    int len = sizeof(addrLocal);
#ifndef WIN32
    getpeername(sock->genSock->hSock,
                (SOCKADDR*)&addrLocal,
                (socklen_t*)&len);
#else
    getpeername(sock->genSock->hSock,
                (SOCKADDR*)&addrLocal,
                &len);
#endif
    QHostAddress a;
    a.setAddress((SOCKADDR*)&addrLocal);
    return a.toIPv4Address();
}

uint MMSHandler::GetLocalIpOfNetInfo(MVL_NET_INFO *net_info)
{
    if(!net_info) {
        return 0;
    }
    ACSE_CONN*  pConn = (ACSE_CONN *)(net_info->acse_conn_id) ;
    if( !pConn)  {
        return 0;
    }

    ST_INT num = pConn->tp4_conn_id-MIN_TP0_CONN_ID;
    if(num < 0) {
        return 0;
    }
    if(num >= tp0_cfg.max_num_conns){
        return 0;
    }
    SOCK_INFO* sock = tp0_conn_arr[num].sock_info;
    SOCKADDR_IN addrLocal;
    memset(&addrLocal,0,sizeof(addrLocal));
    int len = sizeof(addrLocal);
#ifndef WIN32
    getsockname(sock->genSock->hSock,
                (SOCKADDR*)&addrLocal,
                (socklen_t*)&len);
#else
    getsockname(sock->genSock->hSock,
                (SOCKADDR*)&addrLocal,
                &len);
#endif
    QHostAddress a;
    a.setAddress((SOCKADDR*)&addrLocal);
    return a.toIPv4Address();
}

void MMSHandler::EmitDisConnected(void* client)
{
    emit DisConnected(client);
}

QByteArray MMSHandler::LocalDataToAsn1(int typeID,const QByteArray& data )
{
    RUNTIME_TYPE * rt;
    int rt_len=0;
    int asn1Len=0;
    QByteArray out;
    out.resize(1024*8);
    uchar* ptr=0;
    if(mvl_get_runtime(typeID,&rt,&rt_len) == SD_SUCCESS){
        ptr=ms_local_to_asn1_easy(rt,rt_len,(char*)data.data(),(uchar*)out.data(),1024*8,&asn1Len);
        //qWarning()<<"asn1Len"<<asn1Len<<ptr-(uchar*)out.data()<<rt_len;
    }
    else{
        return QByteArray();
    }
    QByteArray ba;
    ba.resize(asn1Len);
    //qDebug()<<ba.size();
    memcpy(ba.data(),ptr,asn1Len);
    //qDebug()<<ba.size();
    return ba;
}

QByteArray MMSHandler::SetValueToBuf(int typeID, const QVariant &val)
{
    QByteArray buf;
    RUNTIME_CTRL rt_ctrl;
    ST_RET ret = mvl_get_runtime (typeID, &rt_ctrl.rt_first, &rt_ctrl.rt_num);
    if(ret != SD_SUCCESS) {
        return buf;
    }
    // 模板按固定布局；可变长字段（UTF8/OCTET/BIT 串、UTC/BINARY_TIME）实际
    // 写入可能超过模板 el_size（如 BINARY_TIME(6) 写 8 字节、长 UTF8 串写实际
    // 长度、OCTET/BIT 串变长时多 2 字节长度头），而 pos 按 el_size 递增，
    // 导致写越界 → 堆损坏（0xC0000374）。分配余量缓冲防越界，
    // 返回时截断到模板大小，避免报文膨胀。
    const int templateSize = rt_ctrl.rt_first->offset_to_last;
    buf.resize(templateSize + 1024);
    buf.fill(0);
    QList<QVariant> stack;
    QVariant current=val;
    QString name;
    int pos = 0;
    for (int j=0; j < rt_ctrl.rt_num; j++){
        RUNTIME_TYPE* rtt = &rt_ctrl.rt_first[j];
        uchar* pBuf = (uchar*)buf.data()+pos;
        name = ms_comp_name_find(rtt);

        if(!name.isEmpty()){
            if(!stack.isEmpty()){
                QMap<QString,QVariant> v = stack.back().toMap();
                current=v.value(name);
            }
        }
        //qDebug()<<pos<<","<<name<<"<="<<current;
        switch(rtt->el_tag){
        case RT_BOOL:
        {
            uchar v = current.toBool()?1:0;
            //qDebug()<<"BOOL"<<v;
            memcpy(pBuf,&v,1);
        }
            break;
        case RT_BIT_STRING:
        {
            QBitArray bta;
            if(current.type() == QVariant::BitArray){
                bta= current.toBitArray();
            }
            else{
                uint uv = current.toUInt();
                bta.resize(32);
                for(int i=0;i<32;i++){
                    bool bit = uv &(1<<i);
                    bta.setBit(i, bit);
                }
            }
            int len = rtt->u.p.el_len;
            if(len<0){
                len = -len;
                quint16 ulen=bta.size();
                if(ulen<len){
                    len = ulen;
                }
                memcpy(pBuf,&len,2);
                pBuf+=2;
            }
            for(int i=0;i<len;i++){
                bool bit = bta.testBit(i);
                int byte_off = i/8;
                int bit_off = i%8;
                uchar* pVal = pBuf+byte_off;
                uchar mask = 1<<(7-bit_off);
                if(bit){
                    *pVal |= mask;
                }
                else{
                    *pVal &= (~mask);
                }
            }
        }
            break;
        case RT_INTEGER:
        {
            if(current.type()==QVariant::BitArray){
                QBitArray bits=current.toBitArray();
                uint iv=0;
                for(int i=0;i<bits.size();i++){
                    if(bits.testBit(i)){
                        iv+=(1<<(bits.size()-1-i));
                    }
                }
                current=iv;
            }
            int sz = rtt->u.p.el_len;
            if(sz==1){
                qint8 v = current.toInt();
                memcpy(pBuf,&v,1);
            }
            else if(sz==2){
                qint16 v = current.toInt();
                memcpy(pBuf,&v,2);
            }
            else if(sz==4){
                qint32 v=current.toInt();
                memcpy(pBuf,&v,4);
            }
            else if(sz==8){
                qint64 v=current.toLongLong();
                memcpy(pBuf,&v,8);
            }
        }
            break;
        case RT_UNSIGNED:
        {
            if(current.type()==QVariant::BitArray){
                QBitArray bits=current.toBitArray();
                uint iv=0;
                for(int i=0;i<bits.size();i++){
                    if(bits.testBit(i)){
                        iv+=(1<<(bits.size()-1-i));
                    }
                }
                current=iv;
            }
            int sz = rtt->u.p.el_len;
            if(sz==1){
                quint8 v = current.toUInt();
                memcpy(pBuf,&v,1);
            }
            else if(sz==2){
                quint16 v=current.toUInt();
                memcpy(pBuf,&v,2);
            }
            else if(sz==4){
                quint32 v=current.toUInt();
                memcpy(pBuf,&v,4);
            }
            else if(sz==8){
                quint64 v=current.toULongLong();
                memcpy(pBuf,&v,8);
            }
        }
            break;
        case RT_FLOATING_POINT:
        {
            int sz = rtt->u.p.el_len;
            if(sz==4){
                float v=current.toFloat();
                memcpy(pBuf,&v,4);
            }
            else if(sz==8){
                double v=current.toDouble();
                memcpy(pBuf,&v,8);
            }
        }
            break;
        case RT_OCTET_STRING:
        {
            QByteArray ba = current.toByteArray();
            int len = rtt->u.p.el_len;
            quint16 ulen= ba.size();
            if(len<0){
                len=-len;
                if(ulen<len){
                    len = ulen;
                }
                memcpy(pBuf,&len,2);
                pBuf+=2;
            }
            else{
                if(ulen<len){
                    len = ulen;
                }
            }
            memcpy(pBuf,ba.data(),len);
        }
            break;
        case RT_VISIBLE_STRING:
        {
            QByteArray ba=current.toByteArray();
            int sz = rtt->u.p.el_len;
            if(sz<0){
                sz=-sz;
            }
            int copyLen = qMin(ba.size(), sz - 1);
            for (int ci = 0; ci < copyLen; ci++) {
                pBuf[ci] = ba[ci];
            }
        }
            break;
        case RT_UTF8_STRING:
        {
            QString s = current.toString();
            QByteArray ba ;
            if(UNICODE_LOCAL_FORMAT==UNICODE_UTF8){
                ba= s.toUtf8();
            }
            else{
                ba.resize(s.length()*2);
                memcpy(ba.data(),s.utf16(),ba.size());
            }
            //int sz = rtt->u.p.el_len;
            //if(sz<0){
            //    sz=-sz;
            //}
            memcpy((char*)pBuf,ba.data(),ba.size());
        }
            break;
        case RT_UTC_TIME:
        {
            QDateTime v=current.toDateTime();
            quint32 t =v.toTime_t();
            memcpy(pBuf,&t,4);
            pBuf+=4;
            uint nMSec = v.time().msec();
            t = nMSec*16777;
            memcpy(pBuf,&t,4);
            pBuf+=4;
            uint quality=0x0a;
            if(m_timeFail){
                quality|=0x20;
            }
            if(m_timeError){
                quality|=0x40;
            }
            memcpy(pBuf,&quality,4);
        }
            break;
        case RT_GENERAL_TIME:
        {
            QDateTime v=current.toDateTime();
            quint32 t =v.toTime_t();
            memcpy(pBuf,&t,4);
        }
            break;
        case RT_BINARY_TIME:
        {
            int sz = rtt->u.p.el_len;
            if(sz==4){
                QDateTime v = current.toDateTime();
                if(v.isNull()){
                    v= QDateTime(QDate(2000,1,1),QTime(0,0));
                }
                v=v.toUTC();
                quint32 t = QTime(0,0).msecsTo(v.time());
                memcpy(pBuf,&t,4);
            }
            else if(sz==6){
                QDateTime v = current.toDateTime();
                if(v.isNull()){
                    v= QDateTime(QDate(2000,1,1),QTime(0,0));
                }
                v=v.toUTC();
                QTime tm = v.time();
                quint32 t = QTime(0,0).msecsTo(tm);
                memcpy(pBuf,&t,4);
                pBuf+=4;

                QDate d=v.date();
                t = QDate(1984,1,1).daysTo(d);
                memcpy(pBuf,&t,4);
            }
        }
            break;
        case RT_STR_START:
        {
            stack.push_back(current);
        }
            break;
        case RT_STR_END:
        {
            current = stack.back();
            stack.pop_back();
        }
            break;
        default:
            break;
        }
        pos+=rtt->el_size;
    }
    // 截断到模板大小：余量区只用于吸收越界写入，防止堆损坏（见上方注释）
    return buf.left(templateSize);
}

QVariant MMSHandler::GetValueFromBuf(const QByteArray& buf, int typeID)
{
    QVariant v;
    RUNTIME_CTRL rt_ctrl;
    ST_RET ret = mvl_get_runtime (typeID, &rt_ctrl.rt_first, &rt_ctrl.rt_num);
    if(ret != SD_SUCCESS) {
        return v;
    }
    QList<QVariant> stack;
    QVariant current;
    QString name;
    int pos = 0;
    for (int j=0; j < rt_ctrl.rt_num; j++){
        RUNTIME_TYPE* rtt = &rt_ctrl.rt_first[j];
        uchar* pBuf = (uchar*)buf.data()+pos;
        name = ms_comp_name_find(rtt);
        switch(rtt->el_tag){
        case RT_BOOL:
        {
            uchar v;
            memcpy(&v,pBuf,1);
            current = (bool)v;
        }
            break;
        case RT_BIT_STRING:
        {
            QBitArray bta;
            int len = rtt->u.p.el_len;
            if(len<0){
                quint16 ulen;
                memcpy(&ulen,pBuf,2);
                len = -len;
                if(ulen<len){
                    len=ulen;
                }
                pBuf+=2;
            }
            bta.resize(len);
            for(int i=0;i<len;i++){
                int byte_off = i/8;
                int bit_off = i%8;
                uchar* pVal = pBuf+byte_off;
                bool bV = (*pVal) & (1<<(7-bit_off));
                bta.setBit(i,bV);
            }
            current = bta;
        }
            break;
        case RT_INTEGER:
        {
            int sz = rtt->u.p.el_len;
            if(sz==1){
                qint8 v;
                memcpy(&v,pBuf,1);
                current=v;
            }
            else if(sz==2){
                qint16 v;
                memcpy(&v,pBuf,2);
                current=v;
            }
            else if(sz==4){
                qint32 v;
                memcpy(&v,pBuf,4);
                current=v;
            }
            else if(sz==8){
                qint64 v;
                memcpy(&v,pBuf,8);
                current=v;
            }
            else{
                current=0;
            }
        }
            break;
        case RT_UNSIGNED:
        {
            int sz = rtt->u.p.el_len;
            if(sz==1){
                quint8 v;
                memcpy(&v,pBuf,1);
                current=v;
            }
            else if(sz==2){
                quint16 v;
                memcpy(&v,pBuf,2);
                current=v;
            }
            else if(sz==4){
                quint32 v;
                memcpy(&v,pBuf,4);
                current=v;
            }
            else if(sz==8){
                quint64 v;
                memcpy(&v,pBuf,8);
                current=v;
            }
            else{
                current=0;
            }
        }
            break;
        case RT_FLOATING_POINT:
        {
            int sz = rtt->u.p.el_len;
            if(sz==4){
                float v;
                memcpy(&v,pBuf,4);
                current=v;
            }
            else if(sz==8){
                double v;
                memcpy(&v,pBuf,8);
                current=v;
            }
            else{
                current=0.0;
            }

        }
            break;
        case RT_OCTET_STRING:
        {
            QByteArray ba;
            //qDebug()<<"Ostring";
            int len = rtt->u.p.el_len;
            //qDebug()<<len;
            if(len<0){
                quint16 ulen;
                memcpy(&ulen,pBuf,2);
                len = -len;
                if(ulen<len){
                    len=ulen;
                }
                pBuf+=2;
            }
            ba.resize(len);
            memcpy(ba.data(),pBuf,len);
            current=ba;
        }
            break;
        case RT_VISIBLE_STRING:
        {
            QByteArray ba;
            ba = (char*)pBuf;
            current=ba;
        }
            break;
        case RT_UTF8_STRING:
        {
            QString s;
            if(UNICODE_LOCAL_FORMAT==UNICODE_UTF8){
                s= QString::fromUtf8((char*)pBuf);
            }
            else{
                s= QString::fromUtf16((ushort*)pBuf);
            }
            current=s;
        }
            break;
        case RT_UTC_TIME:
        {
            QDateTime v;
            quint32 t ;
            memcpy(&t,pBuf,4);
            v.setTime_t(t);
            pBuf+=4;
            memcpy(&t,pBuf,4);
            uint nMSec = (t / 16777 )% 1000;
            QTime tm = v.time();
            tm = tm.addMSecs(nMSec);
            v.setTime(tm);
            current=v;
        }
            break;
        case RT_GENERAL_TIME:
        {
            QDateTime v;
            quint32 t ;
            memcpy(&t,pBuf,4);
            v.setTime_t(t);
            current=v;
        }
            break;
        case RT_BINARY_TIME:
        {
            int sz = rtt->u.p.el_len;
            if(sz==4){
                QTime v(0,0);
                quint32 t ;
                memcpy(&t,pBuf,4);
                v = v.addMSecs(t);
                QDateTime dt(QDate::currentDate(),v,Qt::UTC);
                current=dt.toLocalTime();
            }
            else if(sz==6){
                QDate d(1984,1,1);
                quint32 t ;
                memcpy(&t,pBuf,4);
                QTime tm(0,0);
                tm=tm.addMSecs(t);

                pBuf+=4;
                memcpy(&t,pBuf,4);
                d=d.addDays(t);
                QDateTime v(d,tm,Qt::UTC);
                current=v.toLocalTime();
            }
            else{
                QDateTime v=QDateTime::currentDateTime();
                current=v;
            }
        }
            break;
        case RT_STR_START:
        {
            current = QMap<QString,QVariant>();
            stack.push_back(name);
            stack.push_back(current);
            name = QString();
        }
            break;
        case RT_STR_END:
        {
            current = stack.back();
            stack.pop_back();
            name = stack.back().toString();
            stack.pop_back();
        }
            break;
        default:
            current=QVariant();
            break;
        }
        if(!name.isEmpty()){
            if(!stack.isEmpty()){
                QMap<QString,QVariant> v = stack.back().toMap();
                stack.pop_back();
                v[name]=current;
                stack.push_back(v);
            }
        }
        pos+=rtt->el_size;
    }
    return current;
}


static ST_VOID init_mem ();

bool MMSHandler::InitServer()
{
#ifdef MMSSRV_DLL
    init_mem();
    if(!Init()){
        return false;
    }

    tp0_cfg.max_tpdu_len = 65531;
    tp0_cfg.max_num_conns = 1000;
    tp0_cfg.keepalive = SD_TRUE;
    tp0_cfg.max_spdu_outst = 2000;

    QSettings set(p61850IniPath(),QSettings::IniFormat);
    set.beginGroup("MMSServer");
    int maxConnection=set.value("maxConnection",1000).toInt();
    int maxMsgSize =set.value("maxMsgSize",64000).toInt();
    int maxReqCalling=set.value("maxReqCalling",10).toInt();
    int maxReqCalled=set.value("maxReqCalled",10).toInt();
    QString listen_ip=set.value("listen_addr","0.0.0.0").toString();
    QHostAddress ha(listen_ip);
    tp0_cfg.listen_addr = ha.toIPv4Address();
#ifdef Q_OS_WIN
    tp0_cfg.rfc1006_listen_port=set.value("listen_port",102).toUInt();
#else
    tp0_cfg.rfc1006_listen_port=set.value("listen_port",102).toUInt();
#endif
    set.endGroup();
	qDebug()<<"maxConnection="<<maxConnection<<"maxMsgSize="<<maxMsgSize;
	qDebug()<<"maxReqCalling="<<maxReqCalling<<"maxReqCalled="<<maxReqCalled;
    if(!InitCfg(0,maxConnection,maxMsgSize)){
        qWarning()<<"mms init fail";
        return false;
    }
    qDebug()<<"mms init succ";
    mvl_init_resp_info = new INIT_INFO;
    mvl_init_resp_info->mms_p_context_pres = SD_TRUE;
    mvl_init_resp_info->max_segsize_pres = SD_TRUE;
    mvl_init_resp_info->max_segsize = mvl_cfg_info->max_msg_size;
    mvl_init_resp_info->maxreq_calling = maxReqCalling;
    mvl_init_resp_info->maxreq_called = maxReqCalled;
    mvl_init_resp_info->max_nest_pres = SD_TRUE;
    mvl_init_resp_info->max_nest = 5;
    mvl_init_resp_info->mms_detail_pres = SD_TRUE;
    mvl_init_resp_info->version = 1;
    mvl_init_resp_info->num_cs_init = 0;
    mvl_init_resp_info->core_position = 0;
    mvl_init_resp_info->param_supp[0] = m_param[0];
    mvl_init_resp_info->param_supp[1] = m_param[1];
    memcpy (mvl_init_resp_info->serv_supp, m_service_resp,11);

    // 先置"栈可用"标志再启动事件线程：DoEvent 守卫依赖该标志，
    // 确保 m_thread 发出第一帧 DoEvent 前栈已标记就绪
    m_bStarted = true;
    m_thread.start();
    // 标记 ACSE 栈已启动：stopThread 需据此拆除栈，保证重启可再次 mvl_start_acse
#endif

    return true;
}

/************************************************************************/
/************************************************************************/
/*				init_mem				*/
/************************************************************************/

static ST_VOID mem_chk_error_detected (ST_VOID);
static ST_VOID *my_malloc_err (ST_UINT size);
static ST_VOID *my_calloc_err (ST_UINT num, ST_UINT size);
static ST_VOID *my_realloc_err (ST_VOID *old, ST_UINT size);

static ST_VOID init_mem ()
{
    /* Allocate spare memory to allow logging/printing memory errors	*/
    if (!spareMem)   /* 重启时复用，避免每次 InitServer 泄漏 500B */
        spareMem = (ST_CHAR *) malloc (500);

    /* trap mem_chk errors							*/
    mem_chk_err = mem_chk_error_detected;
    m_memerr_fun = my_malloc_err;
    c_memerr_fun = my_calloc_err;
    r_memerr_fun = my_realloc_err;

#if 0
    m_heap_check_enable = SD_TRUE;
    m_check_list_enable = SD_TRUE;
    m_no_realloc_smaller = SD_TRUE;
    m_fill_en = SD_TRUE;
#endif
    m_mem_debug = SD_TRUE;
}

/************************************************************************/
/* This function is called from the DEBUG version of the mem library	*/
/* when an error of any type is detected.				*/
/************************************************************************/

static ST_INT memErrDetected;

static ST_VOID mem_chk_error_detected (ST_VOID)
{
    if (!memErrDetected)
    {
        free (spareMem);
        memErrDetected = SD_TRUE;
        printf ("\n Memory Error Detected!");
        dyn_mem_ptr_status ();
    }
}

/************************************************************************/
/* Memory Allocation Error Handling Functions.				*/
/* These functions are called from mem_chk when it is unable to 	*/
/* perform the requested operation. These functions must either return 	*/
/* a valid buffer or not return at all.					*/
/************************************************************************/

static ST_VOID *my_malloc_err (ST_UINT size)
{
    Q_UNUSED(size);
    mem_chk_error_detected ();
    printf ("\n Malloc");
    exit (2);
    return (NULL);
}

static ST_VOID *my_calloc_err (ST_UINT num, ST_UINT size)
{
    Q_UNUSED(num);
    Q_UNUSED(size);
    mem_chk_error_detected ();
    exit (3);
    return (NULL);
}

static ST_VOID *my_realloc_err (ST_VOID *old, ST_UINT size)
{
    Q_UNUSED(old);
    Q_UNUSED(size);
    mem_chk_error_detected ();
    exit (4);
    return (NULL);
}


///////////////////////////////////////////////////////////////////////
static void my_dics_func(MVL_NET_INFO* pNetInfo, ST_INT discType)
{
    Q_UNUSED(discType);
    MMSHandler::GetInstance()->EmitDisConnected(pNetInfo);
    qDebug()<<"Client disconnect:"<< MMSHandler::GetInstance()->GetIpOfNetInfo(pNetInfo);
    pNetInfo->user_info=0;
}

bool MMSHandler::Init()
{
    if(gs_init() != SD_SUCCESS) {
        qDebug()<<"MMS sem fail";
        return false;
    }
    if(stimeInit() != SD_SUCCESS) {
        qDebug()<<"stime init fail";
        return false;
    }
    u_mvl_disc_ind_fun  = my_dics_func;
    InitLocalDibTable();
    return true;
}

bool MMSHandler::InitCfg(int calling, int called, int msgSize)
{
    MVL_CFG_INFO cfg;
    cfg.num_called=called;
    cfg.num_calling= calling;
    cfg.max_msg_size = msgSize;
    QString name = QHostInfo::localHostName();
    strcpy (cfg.local_ar_name, name.toUtf8().data());
    return mvl_start_acse(&cfg) ==SD_SUCCESS;
}

void MMSHandler::InitLocalDibTable()
{
    static char hostName[100];
    QString name = QHostInfo::localHostName();
    strcpy(hostName,name.toUtf8().data());
    DIB_ENTRY* localDibTable = new DIB_ENTRY;

    localDibTable[0].reserved = 0;
    localDibTable[0].name = hostName;
    localDibTable[0].local = SD_TRUE;
    localDibTable[0].AP_title_pres = SD_TRUE;
    localDibTable[0].AP_title.num_comps = 4;
    localDibTable[0].AP_title.comps[0] = 1;
    localDibTable[0].AP_title.comps[1] = 3;
    localDibTable[0].AP_title.comps[2] = 9999;
    localDibTable[0].AP_title.comps[3] = 33;
    localDibTable[0].AP_inv_id_pres = SD_FALSE;
    localDibTable[0].AP_invoke_id = 0;
    localDibTable[0].AE_qual_pres = SD_TRUE;
    localDibTable[0].AE_qual_pres = SD_TRUE;
    localDibTable[0].AE_qual = 33;
    localDibTable[0].AE_inv_id_pres = SD_FALSE;
    localDibTable[0].AE_invoke_id = 0;
    localDibTable[0].pres_addr.psel_len = 4;
    localDibTable[0].pres_addr.psel[0] = 0;
    localDibTable[0].pres_addr.psel[1] = 0;
    localDibTable[0].pres_addr.psel[2] = 0;
    localDibTable[0].pres_addr.psel[3] = 1;
    localDibTable[0].pres_addr.ssel_len = 2;
    localDibTable[0].pres_addr.ssel[0] = 0;
    localDibTable[0].pres_addr.ssel[1] = 1;
    localDibTable[0].pres_addr.tp_type = TP_TYPE_TCP;
    localDibTable[0].pres_addr.tsel_len = 2;
    localDibTable[0].pres_addr.tsel[0] = 0;
    localDibTable[0].pres_addr.tsel[1] = 1;
    localDibTable[0].pres_addr.nsap_len = 20;
    for(int i=0; i<CLNP_MAX_LEN_NSAP; i++) {
        localDibTable[0].pres_addr.netAddr.nsap[i]=0;
    }
    num_loc_dib_entries = 1;
    loc_dib_table = localDibTable;
}
