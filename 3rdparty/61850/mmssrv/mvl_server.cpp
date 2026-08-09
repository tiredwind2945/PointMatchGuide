#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif
#include <QThread>
#include <QDateTime>
#include <qglobal.h>
#include <QtDebug>
#include <QStringList>
#include "glbtypes.h"
#include "sysincs.h"
#include "mmsdefs.h"
#include "mms_pvar.h"
#include "mms_vvar.h"
#include "mms_pvmd.h"
#include "mms_err.h"
#include "mms_pcon.h"
#include "asn1defs.h"
#include "mem_chk.h"
#include "mvl_acse.h"
#include "mvl_log.h"
#include "tp4api.h"
#include "mmsop_en.h"
#include <errno.h>
#include "tp4.h"
#include "acse2.h"
#include "mmshandler.h"
#include "mmsserver.h"
#include "mmssrvdata.h"
#include <QDir>
#include <QDateTime>
#include <QVector>
//#include "tool/toolapi.h"
//#define PLATFORM_DIR_DATA "MMS_ROOT"
#define	TP0_ENABLED
#define MAX_CALLING	10
#define MAX_CALLED	20
#define MAXBUF_NUM	1000
#ifdef MVLU_NUM_DYN_TYPES
#undef MVLU_NUM_DYN_TYPES
#endif
#define MVLU_NUM_DYN_TYPES 8000

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = (char*)__FILE__;
#endif

static ST_RET va_proc_pre_read(struct mvl_var_assoc **va,
                               ST_BOOLEAN alt_acc_pres,
                               ALT_ACCESS *alt_acc,
                               MVL_NET_INFO *ni,
                               ST_INT *aa_mode_out)
{
    Q_UNUSED(ni);
    Q_UNUSED(alt_acc);
    Q_UNUSED(alt_acc_pres);
    Q_UNUSED(aa_mode_out);

    MMSData* data = (MMSData*)(*va)->user_info;
    if(!data){
        qWarning()<<"Read value error no data";
        return SD_FAILURE;
    }
    data->UpdateValue();
    QVariant v = data->GetValue();
    QByteArray ba = MMSHandler::GetInstance()->SetValueToBuf(
                (*va)->type_id,
                v
                );
    memcpy((*va)->data,ba.data(),ba.size());
    return SD_SUCCESS;
}

static ST_RET va_proc_pre_write(struct mvl_var_assoc *va,
                                ST_BOOLEAN alt_acc_pres,
                                ALT_ACCESS *alt_acc,
                                MVL_NET_INFO *ni,
                                ST_CHAR *write_data,
                                ST_INT write_data_size)
{
    Q_UNUSED(alt_acc_pres);
    Q_UNUSED(alt_acc);
    MMSData* data = (MMSData*)va->user_info;
    if(!data){
        qWarning()<<"write no data";
        return SD_FAILURE;
    }
    QByteArray buf;
    buf.resize(write_data_size);
    memcpy(buf.data(),write_data,buf.size());
    QVariant val = MMSHandler::GetInstance()->GetValueFromBuf(
                buf,va->type_id);

    int ret = data->WriteValue(val,ni);
    if(ret!=MMS_DA_OK){
        qWarning()<<"write error:"<<data->GetLDName()<<data->GetDataName()<<ret;
    }
    return ret;
}

static MVL_VAR_PROC g_va_proc =/*此全局变量成员为7个函数指针*/
{
        va_proc_pre_read,		/* pre_read_aa		*/
        NULL,		/* post_read_aa		*/
        NULL,		/* proc_write_aa	*/
        va_proc_pre_write,		/* pre_write_aa		*/
        NULL,		/* post_write_aa	*/
        NULL,			/* pre_info		*/
        NULL,			/* post_info		*/
        };

// 将 MMS 客户端请求的文件路径解析为 dat 根目录内的相对路径：
// 去掉前导 '/'、拒绝绝对路径与 .. 越界，防止文件服务穿越读写任意文件。
static QString safeDatRel(const QString &name)
{
    QString rel = name;
    while (rel.startsWith(QLatin1Char('/')))
        rel.remove(0, 1);
    if (rel.isEmpty())
        rel = QStringLiteral(".");
    const QString datDir = MMSServer::getPathByRootDir("dat");
    if (datDir.isEmpty())
        return QString();
    const QString cleaned = QDir::cleanPath(rel);
    if (QFileInfo(cleaned).isAbsolute())
        return QString();
    const QDir root(datDir);
    const QString abs = QDir::cleanPath(root.filePath(cleaned));
    const QString rootAbs = QDir::cleanPath(datDir);
    const QString prefix = rootAbs + QLatin1Char('/');
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    if (abs == rootAbs || abs.startsWith(prefix, cs))
        return cleaned;
    return QString();
}

static MVL_VAR_ASSOC* CreateVA(MMSData* data)
{
    if(data){
        int typeID = MMSHandler::GetInstance()
                ->GetTypeIdFromTdl(data->GetType());
        int size = MMSHandler::GetInstance()
                ->GetTypeSize(typeID);
        if(size<=0){
            //qWarning()<<"11111111111";
            return 0;
        }
        MVL_VAR_ASSOC * va = new MVL_VAR_ASSOC;
        memset(va,0,sizeof(MVL_VAR_ASSOC));
        QByteArray name = data->GetDataName().toUtf8();
        va->name= new char[name.length()+1];
        strcpy(va->name,name.data());
        va->proc=&g_va_proc;
        va->type_id = typeID;
        va->user_info = data;
        va->data= new char[size];
        //qDebug()<<"new va:"<<va;
        return va;
    }
    return 0;
}

static void ReleaseVA(MVL_VAR_ASSOC* va)
{
    //qDebug()<<"release va:"<<va;
    if(!va){
        return;
    }
    delete[] (char*)va->data;
    delete[] va->name;
    delete va;
}

static MVL_NVLIST_CTRL * CreateNVL(MMSDataSet* ds)
{
    if(!ds){
        return 0;
    }
    QList<MMSData*> vars = ds->GetVars();
    MVL_NVLIST_CTRL* nvl = new MVL_NVLIST_CTRL;
    memset(nvl,0,sizeof(MVL_NVLIST_CTRL));
    nvl->num_of_entries = vars.count();
    nvl->mms_deletable=false;
    nvl->nvl_scope.scope = DOM_SPEC;

    nvl->user_info = ds;
    nvl->entries = new MVL_VAR_ASSOC*[vars.count()];
    nvl->va_scope = new MVL_SCOPE[vars.count()];

    for(int i=0;i<vars.count();i++){
        nvl->va_scope[i].scope = DOM_SPEC;
        nvl->va_scope[i].dom = new MVL_DOM_CTRL;
        memset(nvl->va_scope[i].dom,0,sizeof(MVL_DOM_CTRL));
        QByteArray name = vars[i]->GetLDName().toUtf8();
        nvl->va_scope[i].dom->name = new char[name.count()+1];
        strcpy(nvl->va_scope[i].dom->name,name.data());
        nvl->entries[i] = CreateVA(vars[i]);
    }

    return nvl;
}

static void ReleaseNVL(MVL_NVLIST_CTRL * nvl)
{
    for (int i = 0; i < nvl->num_of_entries; ++i)   {
        ReleaseVA(nvl->entries[i]);
        delete[] nvl->va_scope[i].dom->name;
        delete nvl->va_scope[i].dom;
    }
    delete[] nvl->entries;
    delete[] nvl->va_scope;
    delete nvl;
}


int mvl_add_client(MVL_NET_INFO *cc  ,void * server);
ST_ACSE_AUTH u_mvl_connect_ind_ex (MVL_NET_INFO *cc, INIT_INFO *init_info,ACSE_AUTH_INFO *req_auth_info, ACSE_AUTH_INFO *rsp_auth_info)
{
    void* server = MMSServer::Instance()
            ->BindServer(MMSHandler::GetInstance()
                         ->GetRemoteIpOfNetInfo(cc),
                         MMSHandler::GetInstance()
                         ->GetLocalIpOfNetInfo(cc));
    if(!server){
        //qDebug()<<"关联失败，拒绝";
        return ACSE_DIAG_NO_REASON;
    }
    mvl_add_client(cc,server);
    qWarning()<< QString("client connected:%1").arg(MMSHandler::GetInstance()->GetIpOfNetInfo(cc));
    cc->user_info = server;
    Q_UNUSED(init_info);
    Q_UNUSED(req_auth_info);
    Q_UNUSED(rsp_auth_info);

    return ACSE_AUTH_SUCCESS;
}


ST_VOID u_mvl_free_nvl (ST_INT service, MVL_NVLIST_CTRL *nvl,  MVL_NET_INFO *netInfo)
{
    Q_UNUSED(service);
    Q_UNUSED(netInfo);
    ReleaseNVL(nvl);
}

ST_VOID u_mvl_free_va (ST_INT service, MVL_VAR_ASSOC *va,  MVL_NET_INFO *netInfo)
{
    Q_UNUSED(service);
    Q_UNUSED(netInfo);
    ReleaseVA(va);
}

ST_VOID u_mvl_info_rpt_ind (MVL_COMM_EVENT *event)
{
    Q_UNUSED(event);

}

ST_VOID u_mvl_getvlist_ind (MVL_IND_PEND *ind_ctrl)
{
    MMSServer::Instance()->SetCurrentServer(ind_ctrl->event->net_info->user_info);
    mvlas_getvlist_resp (ind_ctrl);
}


/*读变量回调函数*/
ST_VOID u_mvl_read_ind (MVL_IND_PEND *ind_ctrl)
{
    MMSServer* mms=MMSServer::Instance();
    mms->SetCurrentServer(ind_ctrl->event->net_info->user_info);
    QList<MMSData*> list;
    MVLAS_READ_CTRL& rd=ind_ctrl->u.rd;
    //qDebug()<<"u_mvl_read_ind:"<<rd.numVar;
    for(int i=0;i<rd.numVar;i++){
        if(!rd.vaCtrlTbl[i].va){
            continue;
        }
        MMSData* d = (MMSData*)rd.vaCtrlTbl[i].va->user_info;
        if(d){
            list.append(d);
        }
    }
    if(!list.isEmpty()){
        mms->HandleMMSRead(list);
    }
    foreach (MMSData* d, list) {
		Q_UNUSED(d);
        //qDebug()<<"读取值："<<d->GetLDName()+d->GetDataName()<<d->GetValue();
    }
    mvlas_read_resp (ind_ctrl);
}
/*写变量回调函数*/
ST_VOID u_mvl_write_ind (MVL_IND_PEND *ind_ctrl)
{
    MMSServer::Instance()
            ->SetCurrentServer(ind_ctrl->event->net_info->user_info);

    mvlas_write_resp (ind_ctrl);
}
/*得到变量属性回调函数*/
ST_VOID u_mvl_getvar_ind (MVL_IND_PEND *ind_ctrl)
{
    MMSServer::Instance()
            ->SetCurrentServer(ind_ctrl->event->net_info->user_info);

    mvlas_getvar_resp (ind_ctrl);
}
/*得到域属性回调函数*/
ST_VOID u_mvl_getdom_ind (MVL_IND_PEND *ind_ctrl)
{
    MMSServer::Instance()
            ->SetCurrentServer(ind_ctrl->event->net_info->user_info);

    mvlas_getdom_resp (ind_ctrl);
}

ST_VOID u_mvl_namelist_ind (MVL_IND_PEND *ind_ctrl)
{
    MMSServer::Instance()
            ->SetCurrentServer(ind_ctrl->event->net_info->user_info);

    mvlas_namelist_resp (ind_ctrl);
}

MVL_NVLIST_CTRL *u_mvl_get_nvl (ST_INT service, OBJECT_NAME *obj, MVL_NET_INFO *netInfo)
{
    Q_UNUSED(service);
    Q_UNUSED(netInfo);
    //qDebug()<<"u_mvl_get_nvl:"<<obj->object_tag<<service;
    if(obj->object_tag == DOM_SPEC ) {
        //qDebug()<<"u_mvl_get_nvl:"<<obj->domain_id<<obj->obj_name.item_id;
        MMSDataSet* ds = MMSServer::Instance()
                ->FindDataSet(obj->domain_id,obj->obj_name.item_id);
        return CreateNVL(ds);
    }
    return 0;
}

/*获得名称表回调函数*/
ST_INT u_gnl_ind_vars (NAMELIST_REQ_INFO *req_info, ST_CHAR **ptr, ST_BOOLEAN *moreFollowsOut, ST_INT maxNames)
{
    bool more;
    QStringList sl = MMSServer::Instance()
            ->GetNameList(req_info->dname,
                          maxNames,
                          more,
                          req_info->cont_after_pres,
                          req_info->continue_after);
    if(sl.isEmpty() && more){
        return -1;
    }
    *moreFollowsOut=more;
    static QList<QByteArray> list;
    list.clear();
    foreach (QString s,sl) {
        list.append(s.toUtf8());
    }
    for(int i=0;i<list.count();i++) {
        QByteArray& ba = list[i];
        *ptr = ba.data();
        ptr++;
    }
    return list.count();
}

/*获得变量列表属性回调函数*/
ST_INT u_gnl_ind_nvls (NAMELIST_REQ_INFO *req_info,ST_CHAR **ptr, ST_BOOLEAN *moreFollowsOut,ST_INT maxNames)
{
    bool more;
    QStringList sl = MMSServer::Instance()
            ->GetDSNameList(req_info->dname,
                            maxNames,
                            more,
                            req_info->cont_after_pres,
                            req_info->continue_after);
    if(sl.isEmpty() && more){
        return -1;
    }
    //qDebug()<<sl;
    *moreFollowsOut=more;
    static QList<QByteArray> list;
    list.clear();
    foreach (QString s,sl) {
        list.append(s.toUtf8());
    }
    for(int i=0;i<list.count();i++) {
        QByteArray& ba = list[i];
        *ptr = ba.data();
        ptr++;
    }
    return list.count();
}

ST_INT u_gnl_ind_jous (NAMELIST_REQ_INFO *req_info,
                       ST_CHAR **ptr, ST_BOOLEAN *moreFollowsOut,
                       ST_INT maxNames)
{
    bool more;
    QStringList sl = MMSServer::Instance()
            ->GetLogNameList(req_info->dname,
                            maxNames,
                            more,
                            req_info->cont_after_pres,
                            req_info->continue_after);
    if(sl.isEmpty() && more){
        return -1;
    }
    //qDebug()<<sl;
    *moreFollowsOut=more;
    static QList<QByteArray> list;
    list.clear();
    foreach (QString s,sl) {
        list.append(s.toUtf8());
    }
    for(int i=0;i<list.count();i++) {
        QByteArray& ba = list[i];
        *ptr = ba.data();
        ptr++;
    }
    return list.count();
}

/*获得域属性回调函数*/
ST_INT u_gnl_ind_doms (NAMELIST_REQ_INFO *req_info, ST_CHAR **ptr, ST_BOOLEAN *moreFollowsOut,ST_INT maxNames)
{
    QStringList lds = MMSServer::Instance()
            ->GetLDs();
    //qDebug()<<lds;
    static QList<QByteArray> list;
    list.clear();
    foreach (QString s,lds) {
        list.append(s.toUtf8());
    }
    int count=0;
    bool start = !req_info->cont_after_pres;
    for(int i=0;i<list.count();i++) {
        QByteArray& ba = list[i];
        if(start){
            if(count>=maxNames){
                *moreFollowsOut=true;
                break;
            }
            else{
                *ptr = ba.data();
                ptr++;
                count++;
            }
        }
        else{
            if(ba == QByteArray(req_info->continue_after)){
                start=true;
            }
        }
    }
    return count;
}

ST_VOID u_mvl_ident_ind (MVL_IND_PEND *ind_ctrl)
{
    IDENT_RESP_INFO identify_response_info =
    {
        "SISCO",
        "MMS-EASE Lite",
        "4.01P12",  0,
    };
    ind_ctrl->u.ident.resp_info = &identify_response_info;
    mplas_ident_resp (ind_ctrl);
}

/*获得VMD状态回调函数*/
ST_VOID u_mvl_status_ind (MVL_IND_PEND *ind_ctrl)
{
    STATUS_RESP_INFO status_resp_info;
    status_resp_info.logical_stat=0;
    status_resp_info.physical_stat=0;
    status_resp_info.local_detail_pres=0;
    status_resp_info.local_detail_len=0;
    status_resp_info.local_detail[0]=0;

    ind_ctrl->u.status.resp_info = &status_resp_info;
    mplas_status_resp (ind_ctrl);
}

ST_VOID u_mvl_fopen_ind (MVL_IND_PEND *ind_ctrl)
{
    FILE *fp=0;
    FOPEN_RESP_INFO resp_info;

    QString strReqFile = QString::fromUtf8(ind_ctrl->u.fopen.filename);
    const QString relFile = safeDatRel(strReqFile);
    if (relFile.isEmpty()) {
        qWarning() << "FileOpen rejected (outside dat):" << strReqFile;
        _mplas_err_resp (ind_ctrl, 11, 6);	/* File-access denied	*/
        return;
    }
    QString strFile = MMSServer::getPathByRootDir("dat");
    strFile += "/";
    strFile += relFile;
    QFileInfo fi(strFile);
    if(!fi.exists())
    {
        qWarning()<<"File doesn't exist: "<<strFile;
        _mplas_err_resp (ind_ctrl, 11, 7);		/* FILE-NON-EXISTENT	*/
        return;
    }

    fp = fopen (strFile.toLocal8Bit().data(), "rb");	/* CRITICAL: use "b" flag for binary transfer*/
    if (fp == NULL)
    {
        _mplas_err_resp (ind_ctrl, 11, 6);		/* File-access denied	*/
        return;
    }

    if (fseek (fp, ind_ctrl->u.fopen.init_pos, SEEK_SET))
    {
        _mplas_err_resp (ind_ctrl, 11, 5);		/* Position invalid	*/
        fclose(fp);
        return;
    }
    int id = MmsSrvData::GetInstance()
            ->UpdateFile(fp);
    resp_info.frsmid = id;
    resp_info.ent.fsize    = fi.size();
    resp_info.ent.mtimpres = SD_TRUE;
    resp_info.ent.mtime    = fi.lastModified().toTime_t();
    ind_ctrl->u.fopen.resp_info = &resp_info;
    mplas_fopen_resp (ind_ctrl);
}
/*读文件回调函数*/
ST_VOID u_mvl_fread_ind (MVL_IND_PEND *ind_ctrl)
{
    FILE *fp;
    MVLAS_FREAD_CTRL *fread_ctrl = &ind_ctrl->u.fread;
    FREAD_RESP_INFO resp_info;
    fp = MmsSrvData::GetInstance()->GetFile(fread_ctrl->req_info->frsmid);
    if (fp == NULL)
    {
        _mplas_err_resp (ind_ctrl, 11, 6);		/* File-access denied	*/
        return;
    }
    /* Do NOT read more than "max_size".				*/
    QByteArray baRead;
    baRead.resize(fread_ctrl->max_size);
    resp_info.fd_len = fread (baRead.data(), 1, fread_ctrl->max_size, fp);
    resp_info.filedata = (uchar*)baRead.data();
    if (feof(fp))
        resp_info.more_follows = SD_FALSE;
    else
        resp_info.more_follows = SD_TRUE;
    fread_ctrl->resp_info = &resp_info;
    mplas_fread_resp (ind_ctrl);
    MmsSrvData::GetInstance()
            ->UpdateFile(fp);
}
/*关闭文件回调函数*/
ST_VOID u_mvl_fclose_ind (MVL_IND_PEND *ind_ctrl)
{
    FILE *fp;
    MVLAS_FCLOSE_CTRL *fclose_ctrl = &ind_ctrl->u.fclose;
    fp = MmsSrvData::GetInstance()->GetFile(fclose_ctrl->req_info->frsmid);
    if (fp == NULL)
    {
        _mplas_err_resp (ind_ctrl, 11, 6);		/* File-access denied	*/
        return;
    }
    if (fclose (fp)){
        _mplas_err_resp (ind_ctrl, 11, 0);	/* File problem, other	*/
    }
    else{
        mplas_fclose_resp (ind_ctrl);
    }
    MmsSrvData::GetInstance()->RemoveFile(fp);
}
/*获取文件目录回调函数*/
ST_VOID u_mvl_fdir_ind (MVL_IND_PEND *ind_ctrl)
{
    MMSServer::Instance()
            ->SetCurrentServer(ind_ctrl->event->net_info->user_info);

    MVLAS_FDIR_CTRL *fdir_ctrl;
    MVL_FDIR_RESP_INFO resp_info;
    fdir_ctrl = &ind_ctrl->u.fdir;
    bool more=false;
    QString after=fdir_ctrl->ca_filename;
    QVariantList list = MMSServer::Instance()
            ->Dir(fdir_ctrl->fs_filename,
                  after,
                  more);
    if(list.isEmpty() && more){
        qWarning()<<"File doesn't exist: "<<fdir_ctrl->fs_filename;
        _mplas_err_resp (ind_ctrl, 11, 7);	/* FILE-NON-EXISTENT	*/
        return;
    }
    QByteArray baDirEnt;
    if(baDirEnt.isEmpty()){
        baDirEnt.resize(sizeof(MVL_DIR_ENT)*32);
    }
    resp_info.more_follows = more;
    resp_info.num_dir_ent = list.count();
    resp_info.dir_ent=(MVL_DIR_ENT *)baDirEnt.data();
    MVL_DIR_ENT* de=resp_info.dir_ent;
    foreach (QVariant fi, list) {
        QVariantMap map=fi.toMap();
        de->fsize=map.value("size").toUInt();
        de->mtimpres=SD_TRUE;
        de->mtime = (time_t)map.value("mtime").toDateTime().toTime_t();
        QString dname = map.value("name").toString();
        strcpy(de->filename,dname.toUtf8().data());
        de++;
    }
    fdir_ctrl->resp_info = &resp_info;
    mplas_fdir_resp (ind_ctrl);
}
/*删除文件回调函数*/
ST_VOID u_mvl_fdelete_ind (MVL_IND_PEND *ind_ctrl)
{
    MVLAS_FDELETE_CTRL* control=&ind_ctrl->u.fdelete;
    QString fname=control->filename;
    if(MMSServer::Instance()->MMSDeleteFile(fname)){
        mplas_fdelete_resp(ind_ctrl);
    }
    else{
        _mplas_err_resp (ind_ctrl, 11, 0);
    }
}
/*文件名修改回调函数*/
ST_VOID u_mvl_frename_ind (MVL_IND_PEND *ind_ctrl)
{
    MVLAS_FRENAME_CTRL *frename_ctrl = &ind_ctrl->u.frename;
    const QString curRel = safeDatRel(QString::fromUtf8(frename_ctrl->curfilename));
    const QString newRel = safeDatRel(QString::fromUtf8(frename_ctrl->newfilename));
    if (curRel.isEmpty() || newRel.isEmpty()) {
        fprintf (stderr, "Error Number (%x): ", errno);
        _mplas_err_resp (ind_ctrl, 11, 0);
        return;
    }
    const QString datDir = MMSServer::getPathByRootDir("dat");
    const QString curPath = datDir + "/" + curRel;
    const QString newPath = datDir + "/" + newRel;
    if (!QFile::rename(curPath, newPath)) {
        fprintf (stderr, "Error Number (%x): ", errno);
        _mplas_err_resp (ind_ctrl, 11, 0);
    }
    else  mplas_frename_resp (ind_ctrl);
}

/*得到文件回调函数*/
ST_VOID u_mvl_obtfile_ind (MVL_IND_PEND *ind_ctrl)
{
    QString dest=QString::fromUtf8(ind_ctrl->u.obtfile.destfilename);
    const QString relDest = safeDatRel(dest);
    if (relDest.isEmpty()) {
        _mplas_err_resp (ind_ctrl, 11, 0);
        return;
    }
    const QString path = MMSServer::getPathByRootDir("dat") + "/" + relDest;
    const QByteArray pathBytes = path.toLocal8Bit();
    qDebug()<<"file put path:"<<path;
    if(pathBytes.length()>MAX_FILE_NAME){
        _mplas_err_resp (ind_ctrl, 11, 0);
        return;
    }
    strncpy(ind_ctrl->u.obtfile.destfilename,pathBytes.data(),MAX_FILE_NAME+1);
    mvlas_obtfile_resp (ind_ctrl);      /* indicate state machine starting */
}

ST_VOID u_mvl_obtfile_over(const char* destfile)
{
    qDebug()<<"client put file:"<<destfile;
    MMSServer::Instance()->PutFileOver(destfile);
}


/*定义变量列表回调*/
ST_VOID u_mvl_defvlist_ind (MVL_IND_PEND *ind_ctrl)
{
    mvlas_defvlist_resp(ind_ctrl);
}

/*删除变量列表回调*/
ST_VOID u_mvl_delvlist_ind (MVL_IND_PEND *ind_ctrl)
{
    mvlas_delvlist_resp(ind_ctrl);
    //_mplas_err_resp (ind_ctrl,4,0);
}

/*初始化日志回调函数*/
ST_VOID u_mvl_jinit_ind (MVL_IND_PEND *ind_ctrl)
{
    mplas_jinit_resp(ind_ctrl);
}


/*获得日志状态回调函数*/
ST_VOID u_mvl_jstat_ind (MVL_IND_PEND *ind_ctrl)
{
    JSTAT_RESP_INFO resp;
    resp.cur_entries=0;
    resp.mms_deletable=false;
    ind_ctrl->u.jstat.resp_info=&resp;
    mplas_jstat_resp(ind_ctrl);
}

/*获得能力回调函数*/
ST_VOID u_mvl_getcl_ind (MVL_IND_PEND *ind)
{
    ST_INT16 num_of_capab;
    GETCL_RESP_INFO *info;	/* Same as "ind->u.getcl.resp_info".	*/
    /* Only used to simpify filling it in.	*/
    ST_CHAR **capab_list;

    num_of_capab = 2;
    /* Allocate space for Resp struct AND array of pointers to capabilities.*/
    info = ind->u.getcl.resp_info = (GETCL_RESP_INFO* )chk_malloc (sizeof(GETCL_RESP_INFO) + num_of_capab * sizeof(ST_CHAR *));
    /* Fill in response structure.		*/
    info->more_follows = SD_FALSE;
    info->num_of_capab = num_of_capab;
    /* Fill in array of ptrs to capabilities.	*/
    capab_list = (ST_CHAR **) (info + 1);	/* Point after struct.	*/
    if (num_of_capab > 0)    capab_list [0] = (char*)"Report";
    if (num_of_capab > 1)    capab_list [1] = (char*)"RemoteControl";
    mplas_getcl_resp (ind);	/* Primitive		*/
    chk_free (info);		/* Done with struct, so free it.	*/
}


ST_VOID u_mvl_jread_ind (MVL_IND_PEND *ind_ctrl)
{
    //qWarning()<<"jread";
    JREAD_REQ_INFO * req=ind_ctrl->u.jread.req_info;
    QString ld=req->jou_name.domain_id;
    QString logName=req->jou_name.obj_name.item_id;
    QVariantMap q;

    static uchar dd[] = {0x30, 0x0d, 0xa0, 0x06, 0x06,	0x04, 0x2b, 0xce, 0x0f, 0x21,0xa2, 0x03, 0x02, 0x01, 0x21};

    if(req->range_start_pres){
        if(req->start_tag==0){
            QDateTime dt(QDate(1984,1,1).addDays(req->start_time.day),
                         QTime(0,0),
                         Qt::UTC);
            dt=dt.addMSecs(req->start_time.ms);
            q["start"]=dt.toLocalTime();
        }
        else{
            if(req->start_entry){
                quint64 entry=0;
                if(req->start_entry_len==8){
                    entry=*((quint64*)req->start_entry);
                }
                else if(req->start_entry_len==4){
                    entry=*((quint32*)req->start_entry);
                }
                else if(req->start_entry_len==2){
                    entry=*((quint16*)req->start_entry);
                }
                else {
                    entry=*((quint8*)req->start_entry);
                }
                q["start"]=entry;
            }
        }
    }
    if(req->range_stop_pres){
        if(req->stop_tag==0){
            QDateTime dt(QDate(1984,1,1).addDays(req->end_time.day),
                         QTime(0,0),
                         Qt::UTC);
            dt=dt.addMSecs(req->end_time.ms);
            q["end"]=dt.toLocalTime();
        }
        else{
            q["num"]=(int)req->num_of_entries;
        }
    }
    q["after"]=req->sa_entry_pres;
    if(req->sa_entry_pres){
        quint64 entry=0;
        if(req->entry_spec){
            if(req->entry_spec_len==8){
                entry=*((quint64*)req->entry_spec);
            }
            else if(req->entry_spec_len==4){
                entry=*((quint32*)req->entry_spec);
            }
            else if(req->entry_spec_len==2){
                entry=*((quint16*)req->entry_spec);
            }
            else {
                entry=*((quint8*)req->entry_spec);
            }
        }
        q["entry"]=entry;
    }
    q["name"]=ld+"/"+logName;
    qWarning()<<"read log"<<q;
    QVariantMap result= MMSServer::Instance()->QueryLog(q);
    //qWarning()<<result;

    QVariantList list=result.value("list").toList();
    if(list.isEmpty() && result.value("more").toBool()){
        _mplas_err_resp(ind_ctrl,7,2); 	/* access, non-existent	*/
        return;
    }
    int noje = list.count();
    int nvars = noje*2;
    QByteArray buf;
    buf.resize(sizeof(JREAD_RESP_INFO)+noje*sizeof(JOURNAL_ENTRY)+nvars*sizeof(VAR_INFO));
    QByteArray bufEnt;
    bufEnt.resize(noje*8);
    quint64* pEntry=(quint64*)bufEnt.data();
    JREAD_RESP_INFO* resp= (JREAD_RESP_INFO*)buf.data();
    ind_ctrl->u.jread.resp_info=resp;
    resp->num_of_jou_entry=noje;
    resp->more_follows=result.value("more").toBool();
    QString ds = result.value("ds").toString();
    ds=ds.section("/",-1);
    QByteArray cds=ds.toLatin1();
    JOURNAL_ENTRY* je=(JOURNAL_ENTRY*)(resp+1);
    QByteArray domain = ld.toLatin1();

    QVector<QByteArray> arr_ref;
    arr_ref.resize(noje);

    QVector<QByteArray> arr_data;
    arr_data.resize(noje);

    QVector<QByteArray> arr_reason_ref;
    arr_reason_ref.resize(noje);

    QVector<QByteArray> arr_reason_data;
    arr_reason_data.resize(noje);

    for(int i=0;i<noje;i++){
        QVariantMap mje=list.at(i).toMap();
        //qWarning()<<mje;
        je->entry_id_len=8;
        pEntry[i]=mje.value("entry").toULongLong();
        je->entry_id=(uchar*)(pEntry+i);
        je->orig_ae_len=15;
        je->orig_ae=dd;

        ENTRY_CONTENT* ce=&je->ent_content;
        ce->occur_time.form=MMS_BTOD6;
        QDateTime dt=mje.value("time").toDateTime().toUTC();
        ce->occur_time.day=QDate(1984,1,1).daysTo(dt.date());
        ce->occur_time.ms=QTime(0,0,0).msecsTo(dt.time());
        ce->addl_detail_pres=false;
        ce->addl_detail_len=0;
        ce->addl_detail=0;

        ce->entry_form_tag=2;
        ce->ef.data.event_pres=true;
        ce->ef.data.evcon_name.object_tag=DOM_SPEC;
        ce->ef.data.evcon_name.domain_id=domain.data();
        ce->ef.data.evcon_name.obj_name.vmd_spec=cds.data();
        ce->ef.data.cur_state=2;
        ce->ef.data.list_of_var_pres=true;
        ce->ef.data.num_of_var=2;

        VAR_INFO* var=(VAR_INFO*)(je+1);
        QString ref=mje.value("ref").toString();
        arr_ref[i]=ref.toLatin1();
        var->var_tag= arr_ref[i].data();
        arr_data[i]=mje.value("data").toByteArray();
        var->value_spec.data=(uchar*)arr_data[i].data();
        var->value_spec.len=arr_data[i].size();

        var++;
        arr_reason_ref[i]=(ref+"|reasonCode").toLatin1();
        var->var_tag= arr_reason_ref[i].data();
        arr_reason_data[i]=mje.value("reason").toByteArray();
        var->value_spec.data=(uchar*)arr_reason_data[i].data();
        var->value_spec.len=arr_reason_data[i].size();

        je=(JOURNAL_ENTRY*)(var+1);
    }
    mplas_jread_resp (ind_ctrl);
}

MVL_VAR_ASSOC *u_mvl_get_va_aa (ST_INT service, OBJECT_NAME *obj, MVL_NET_INFO *netInfo, ST_BOOLEAN alt_access_pres,ALT_ACCESS *alt_acc,ST_BOOLEAN *alt_access_done_out)
{
    Q_UNUSED(netInfo);
    Q_UNUSED(alt_acc);
    if (alt_access_pres)    *alt_access_done_out = SD_TRUE;
    if(obj->object_tag == DOM_SPEC) {
        //qDebug()<<"u_mvl_get_va_aa:"<<service<<obj->domain_id<<obj->obj_name.item_id;
        if(service == MMSOP_GET_VAR || service == MMSOP_READ || service == MMSOP_WRITE) {
            MMSData* data = MMSServer::Instance()
                    ->FindData(obj->domain_id,	obj->obj_name.item_id);
            //qDebug()<<obj->domain_id<<","<<obj->obj_name.item_id;
            if(!data){
                qWarning()<<"fail:::"<<obj->domain_id<<","<<obj->obj_name.item_id;
                return 0;
            }
            return CreateVA(data);
        }
    }
    return NULL;
}

void mvl_init_type_ctrl ()
{
    if (_mvlu_num_dyn_types == 0)   _mvlu_num_dyn_types = MVLU_NUM_DYN_TYPES;
    mvl_num_types = 0 + _mvlu_num_dyn_types;
    mvl_type_ctrl = (MVL_TYPE_CTRL *) M_CALLOC (MSMEM_STARTUP, 0 + _mvlu_num_dyn_types, sizeof(MVL_TYPE_CTRL));
    qDebug()<<"mvl_type_ctrl:"<<mvl_type_ctrl;
}

static void mvl_init_vmd_vars ()
{
    MVL_VAR_ASSOC **ppva;
    mvl_vmd.max_num_var_assoc = 0 + MVL_NUM_DYN_VMD_VARS;
    mvl_vmd.num_var_assoc = 0;
    if(mvl_vmd.max_num_var_assoc!=0)
        mvl_vmd.var_assoc_tbl = ppva = (MVL_VAR_ASSOC **) M_CALLOC (MSMEM_STARTUP, 0 + MVL_NUM_DYN_VMD_VARS, sizeof (MVL_VAR_ASSOC *));
}

static void mvl_init_dom_vars ()
{
    mvl_vmd.num_dom = 0;
}

static void mvl_init_aa_vars ()
{
    MVL_AA_OBJ_CTRL *aa;
    MVL_VAR_ASSOC 	**ppva;
    ST_INT 		i,j;
    /* Do AA specific variables */
    i = 0;
    for (j = 0; j < mvl_cfg_info->num_called; ++j, ++i) {
        aa = (MVL_AA_OBJ_CTRL *) mvl_called_conn_ctrl[j].aa_objs;
        aa->foundry_objects = SD_TRUE;
        aa->max_num_var_assoc = 0 + MVL_NUM_DYN_AA_VARS;
        aa->num_var_assoc = 0;
        if (aa->max_num_var_assoc){
            aa->var_assoc_tbl = ppva = (MVL_VAR_ASSOC **) M_CALLOC (MSMEM_STARTUP, 0 + MVL_NUM_DYN_AA_VARS, sizeof (MVL_VAR_ASSOC *));
        }
    }
    for (j = 0; j < mvl_cfg_info->num_calling; ++j, ++i) {
        aa = (MVL_AA_OBJ_CTRL *) mvl_calling_conn_ctrl[j].aa_objs;
        aa->foundry_objects = SD_TRUE;
        aa->max_num_var_assoc = 0 + MVL_NUM_DYN_AA_VARS;
        aa->num_var_assoc = 0;
        if (aa->max_num_var_assoc){
            aa->var_assoc_tbl = ppva = (MVL_VAR_ASSOC **) M_CALLOC (MSMEM_STARTUP, 0 + MVL_NUM_DYN_AA_VARS, sizeof (MVL_VAR_ASSOC *));
        }
    }
}

static void mvl_init_vmd_varLists ()
{
    MVL_NVLIST_CTRL **ppvl;
    mvl_vmd.max_num_nvlist = 0 + MVL_NUM_DYN_VMD_NVLS;
    mvl_vmd.num_nvlist = 0;
    if (mvl_vmd.max_num_nvlist != 0)
        mvl_vmd.nvlist_tbl = ppvl = (MVL_NVLIST_CTRL **) M_CALLOC (MSMEM_STARTUP, 0 + MVL_NUM_DYN_VMD_NVLS, sizeof (MVL_NVLIST_CTRL *));
}

static void mvl_init_dom_varLists ()
{

}

static void mvl_init_aa_varLists ()
{
    MVL_AA_OBJ_CTRL 	*aa;
    MVL_NVLIST_CTRL 	**ppvl;
    ST_INT 			i;
    for (i = 0; i < mvl_cfg_info->num_called; ++i) {
        aa = (MVL_AA_OBJ_CTRL *) mvl_called_conn_ctrl[i].aa_objs;
        aa->foundry_objects = SD_TRUE;
        aa->max_num_nvlist = 0 + MVL_NUM_DYN_AA_NVLS;
        aa->num_nvlist = 0;
        if (aa->max_num_nvlist){
            aa->nvlist_tbl = ppvl = (MVL_NVLIST_CTRL **) M_CALLOC (MSMEM_STARTUP, 0 + MVL_NUM_DYN_AA_NVLS, sizeof (MVL_NVLIST_CTRL *));
        }
    }
    for (i = 0; i < mvl_cfg_info->num_calling; ++i) {
        aa = (MVL_AA_OBJ_CTRL *) mvl_calling_conn_ctrl[i].aa_objs;
        aa->foundry_objects = SD_TRUE;
        aa->max_num_nvlist = 0 + MVL_NUM_DYN_AA_NVLS;
        aa->num_nvlist = 0;
        if (aa->max_num_nvlist){
            aa->nvlist_tbl = ppvl = (MVL_NVLIST_CTRL **) M_CALLOC (MSMEM_STARTUP, 0 + MVL_NUM_DYN_AA_NVLS, sizeof (MVL_NVLIST_CTRL *));
        }
    }
}

static void mvl_init_journals ()
{
    MVL_JOURNAL_CTRL 	*jou;
    MVL_JOURNAL_CTRL 	**ppjou;
    jou = (MVL_JOURNAL_CTRL *) M_CALLOC (MSMEM_STARTUP, 1, sizeof (MVL_JOURNAL_CTRL));
    mvl_vmd.max_num_jou = 1 + MVL_NUM_DYN_JOUS;
    mvl_vmd.num_jou = 1;
    if (mvl_vmd.max_num_jou != 0)    mvl_vmd.jou_tbl = ppjou = (MVL_JOURNAL_CTRL **) M_CALLOC (MSMEM_STARTUP, 1 + MVL_NUM_DYN_JOUS, sizeof (MVL_JOURNAL_CTRL *));
    jou->name = (char*)"SampleJournal";
    *ppjou++ = jou++;
}

ST_VOID mvl_init_mms_objs ()
{
    ST_INT 	i;
    static 	ST_BOOLEAN _mvlInitMmsObjsCalled=SD_FALSE;
    //assert (_mvlInitMmsObjsCalled == SD_FALSE);
    if(_mvlInitMmsObjsCalled)
        return ;
    _mvlInitMmsObjsCalled=SD_TRUE;
    assert (mvl_calling_conn_ctrl || mvl_called_conn_ctrl);
    for (i = 0; i < mvl_cfg_info->num_called; ++i)	mvl_called_conn_ctrl[i].aa_objs = (MVL_AA_OBJ_CTRL *) M_CALLOC (MSMEM_STARTUP, 1, sizeof(MVL_AA_OBJ_CTRL));
    for (i = 0; i < mvl_cfg_info->num_calling; ++i)	mvl_calling_conn_ctrl[i].aa_objs = (MVL_AA_OBJ_CTRL *) M_CALLOC (MSMEM_STARTUP, 1, sizeof(MVL_AA_OBJ_CTRL));
    //mvl_init_type_ctrl ();
    mvl_init_vmd_vars ();
    mvl_init_dom_vars ();
    mvl_init_aa_vars ();
    mvl_init_vmd_varLists ();
    mvl_init_dom_varLists ();
    mvl_init_aa_varLists ();
    mvl_init_journals ();
}
