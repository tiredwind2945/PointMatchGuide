#include <QEvent>
#include <QCoreApplication>
#include <QtDebug>
#include "controlhandler.h"
#include "p6data.h"
#include "toolapi.h"
#include "p61850server.h"
#include "p61850handler.h"

#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

////////////////////////////////////////////////////
ControlEvent::ControlEvent()
    :QEvent(User)
{
    m_data=LastApplError;
}

/////////////////////////////////////////////////
ControlHandler::ControlHandler(QObject *parent) :
    P6DataHandler(parent)
{
    m_state = Unselected;
    m_Control=0;
    m_SBOw=0;
    m_Oper=0;
    m_Cancel=0;
    m_client=0;
    m_controlModal=4;
    m_result=MMS_DA_OK;
    m_LastApplError = new P6Data(this);
    m_CntrlObj = (P6Data*)m_LastApplError->AddChild("CntrlObj");
    m_CntrlObj->SetTDL("Vstring129");
    m_Error = (P6Data*)m_LastApplError->AddChild("Error");
    m_Error->SetTDL("byte");
    m_Origin = (P6Data*)m_LastApplError->AddChild("Origin");
    m_orCat = (P6Data*)m_Origin->AddChild("orCat");
    m_orCat->SetTDL("byte");
    m_orIdent = (P6Data*)m_Origin->AddChild("orIdent");
    m_orIdent->SetTDL("Ovstring64");
    m_ctlNum = (P6Data*)m_LastApplError->AddChild("ctlNum");
    m_ctlNum->SetTDL("Ubyte");
    m_AddCause =(P6Data*)m_LastApplError->AddChild("AddCause");
    m_AddCause->SetTDL("byte");

    m_CurrentData=0;

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer,
            SIGNAL(timeout()),
            this,
            SLOT(TimerOut())
            );
    m_AddCausePosted=false;
    m_addCauseClient=0;
}

//0. 遥控命令的入口
int ControlHandler::WriteValue(P6Data *data, const QVariant &v, void *clientID, bool &update)
{
	qDebug() << "\n";
	DEBUG_MARK_POS;
    qDebug()<<"m_controlModal="<< m_controlModal <<",control write:"<<v<<data->GetRefInIed();
    update=false;
    if(m_controlModal==0){
        return MMS_OBJ_NONEXISTENT;
    }
    m_client = clientID;
    m_req=v;
    m_result=MMS_DA_OK;
    m_CurrentData=data;
    QVariantMap map = v.toMap();
    m_ctlNum->SetValue(map.value("ctlNum"));
    m_Origin->SetValue(map.value("origin"));
    QString ld  = m_CurrentData->GetLDName();
    QString ref = m_CurrentData->GetDataName();
    m_CntrlObj->SetValue((ld+"/"+ref).toLatin1());
    m_Error->SetValue(AppUnknown);
	P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
	if (!p61850server)
	{
		qDebug() << "获取p61850server失败";
	}
    if(m_CurrentData == m_SBOw){
		DEBUG_MARK_POS;
		DEBUG_RAWSTR("收到遥控选择命令:",ref);
		qDebug() << "ctlNum=" << m_req.toMap().value("ctlNum").toInt();
        Select();//加强安全型遥控才会执行这一步
		emit p61850server->signalSendLog("遥控选择", ref, (AddCause)m_AddCause->GetValue().toInt());
    }
    else if(m_CurrentData==m_Oper){
		DEBUG_MARK_POS;
		DEBUG_RAWSTR("收到遥控执行命令:", ref);
		qDebug() << "ctlNum=" << m_req.toMap().value("ctlNum").toInt();
        Oper();
		QString strTemp = "";
		if ((AddCause)m_AddCause->GetValue().toInt() < 0.001 && m_req.toMap().contains("setMag"))
		{
			strTemp = QString(" 遥调数值")+QString::number(m_req.toMap().value("setMag").toMap().value("f").toInt());
		}
		emit p61850server->signalSendLog("遥控执行", ref+ strTemp, (AddCause)m_AddCause->GetValue().toInt());
		
    }
    else if(m_CurrentData==m_Cancel){
		DEBUG_MARK_POS;
		DEBUG_RAWSTR("收到遥控取消命令:", ref);
		emit p61850server->signalSendLog("遥控取消", ref, (AddCause)m_AddCause->GetValue().toInt());
        Cancel();
    }
    if(m_result!=MMS_DA_OK){
		DEBUG_MARK_POS;
		DEBUG_RAWSTR("发送错误原因:", ref);
        SendAddCause();
    }
    return m_result;
}

//1. 选择遥控命令
void ControlHandler::Select()
{
	QVariantMap req = m_req.toMap();
	uint orCat = req.value("origin").toMap().value("orCat").toUInt();
	if (orCat == 0 || orCat>8) {
		m_result = MMS_TEMP_UNAVAIL;
		m_AddCause->SetValue(AddCause_Not_supported);
		return;
	}
	switch (m_state) {
	case Unselected:
	{
			P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
			if (p61850server)
			{
				int status = p61850server->getDeviceStatus();
				if (status != 0)
				{
					DEBUG_MARK_POS;
					DEBUG_RAWSTR("装置被打到闭锁状态.","");
					m_result = MMS_TEMP_UNAVAIL;
					m_AddCause->SetValue(AddCause_Blocked_by_health);
					return;
				}
			}
	
			m_state = WaitForSelection;
			m_selVal = m_req;
			m_selClient = m_client;
			StartWait(60000);

			if (p61850server)
			{
				p61850server->ControlSelect(m_Control, m_req);
				m_AddCause->SetValue(AddCause_Unknown);
			}
		
	}
	break;
	case WaitForSelection:
	case Ready:
	{
		m_result = MMS_TEMP_UNAVAIL;
		m_AddCause->SetValue(AddCause_Command_already_in_execution);
	}
	break;
	case WaitForExecution:
	{
		m_result = MMS_TEMP_UNAVAIL;
		m_AddCause->SetValue(AddCause_Command_already_in_execution);
	}
	break;
	default:
	{
		m_result = MMS_TEMP_UNAVAIL;
		m_AddCause->SetValue(AddCause_Not_supported);
	}
	break;
	}
}

//2. 执行遥控命令
void ControlHandler::Oper()
{
    QVariantMap req = m_req.toMap();
    uint orCat = req.value("origin").toMap().value("orCat").toUInt();
    if(orCat==0 || orCat>8){
        m_result=MMS_OBJ_ACC_UNSUPPORTED;
        m_AddCause->SetValue(AddCause_Not_supported);
        return;
    }
    switch (m_state) 
	{
		case Unselected:
		case WaitForSelection:
		{
			DEBUG_MARK_POS;
			DEBUG_RAWSTR("加强型带选择遥控,不可直接执行,需要先预置:", m_controlModal);
			m_result=MMS_OBJ_ACCESS_DENIED;
			m_AddCause->SetValue(AddCause_Object_not_selected);
		}
        break;
		
		case Ready:
		{
			OperReadyCheck();			
		}
        break;

		case WaitForExecution:
		{
			m_result=MMS_TEMP_UNAVAIL;
			m_AddCause->SetValue(AddCause_Command_already_in_execution);
		}
		break;

		default:
		{
			m_result=MMS_TEMP_UNAVAIL;
			m_AddCause->SetValue(AddCause_Not_supported);
		}
        break;
    }
}

//2.1 执行遥控命令(准备好)
void ControlHandler::OperReadyCheck()
{
	/*加强型遥控*/
	if (m_controlModal == ctlSboEnhanced)
	{
		if (m_selClient != m_client)
		{
			m_result = MMS_TEMP_UNAVAIL;
			m_AddCause->SetValue(AddCause_Locked_by_other_client);
			return;
		}

		/*<DAType id="CN_SBOw_Oper_SDPC">
		<BDA bType="BOOLEAN" name="ctlVal" />
		<BDA bType="Struct"  name="origin" type="CN_Originator" />
		<BDA bType="INT8U"   name="ctlNum" />
		<BDA bType="Timestamp" name="T" />
		<BDA bType="BOOLEAN"   name="Test" />
		<BDA bType="Check"     name="Check" />
		</DAType>*/

		QVariantMap sel = m_selVal.toMap();
		QVariantMap req = m_req.toMap();
		bool ctlValSel = sel["ctlVal"].toBool();
		bool ctlValOper = req["ctlVal"].toBool();


		uint orCatSel = sel.value("origin").toMap().value("orCat").toUInt();
		uint orCatOper = req.value("origin").toMap().value("orCat").toUInt();

		uint orIndentSel = sel.value("origin").toMap().value("orIdent").toUInt();
		uint orIndentOper = req.value("origin").toMap().value("orIdent").toUInt();

		if (   ctlValSel != ctlValOper
			|| orCatSel != orCatOper
			|| orIndentSel != orIndentOper)
		{
			DEBUG_MARK_POS;
			DEBUG_RAWSTR("选择参数与执行参数不一致:", "sel != req");
			m_result = MMS_TEMP_UNAVAIL;
			m_AddCause->SetValue(AddCause_Parameter_change_in_execution);
			return;
		}

		uint ctlNumSel = sel["ctlNum"].toUInt();
		uint ctlNumOper = req["ctlNum"].toUInt();

#if 0 
		if (ctlNumSel != ctlNumOper && (ctlNumSel + 1) != ctlNumOper)
		{
			DEBUG_MARK_POS;
			DEBUG_RAWSTR("选择ctlNum与执行ctlNum不一致:", "ctlNumSel != ctlNumOper");
			m_result = MMS_TEMP_UNAVAIL;
			m_AddCause->SetValue(AddCause_Parameter_change_in_execution);
			return;
		}
#else
		DEBUG_MARK_POS;
		DEBUG_RAWSTR("选择ctlNum与执行ctlNum不进行校验:", "");

#endif
	}



	m_state = WaitForExecution;
	StartWait(60000);

	if (P61850Handler::GetInstance()->m_ctlOperWriteSuccess)
	{
		UserOper();//用户自定义控制行为
	}
	else
	{
		P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
		if (p61850server)
		{
			int status = p61850server->getDeviceStatus();
			if (status != 0)
			{
				DEBUG_MARK_POS;
				DEBUG_RAWSTR("装置被打到闭锁状态.", "");
				m_result = MMS_TEMP_UNAVAIL;
				m_AddCause->SetValue(AddCause_Blocked_by_health);
				return;
			}

			p61850server->ControlOper(m_Control, m_req);//装置设备控制行为

			OperResult(m_result, true, 0);
		}
	}
}

//3. 取消遥控命令
void ControlHandler::Cancel()
{
	P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
	if (p61850server)
	{
		p61850server->ControlCancel(m_Control, m_req);
	}
    Init();
}

//5. 超时
void ControlHandler::TimerOut()
{
    qWarning()<<"control wait timeout"<<m_Control->GetRefInIed();
    if(m_state==Ready){
        Cancel();
    }
    else{
        Init();
    }
}

//超时计时器开始启动(选择和执行都要启动计时器来判断是否超时)
void ControlHandler::StartWait(int ms)
{
    m_timer->stop();
    m_timer->setInterval(ms);
    m_timer->start();
}

void ControlHandler::SendOper()
{
    MMSVarVal val;
    val.m_type=m_Oper->GetType();
    val.m_value=m_req;
    P61850Server::Instance()
            ->SendOper(m_Oper->GetLDName()+"/"+
                       m_Oper->GetDataName(),
                       val,
                       m_client);
    qDebug()<<"send oper:"
           <<m_Oper->GetLDName()+"/"+m_Oper->GetDataName()
             <<val.m_type<<val.m_value;
	P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
	QString strTemp = "";
	if (m_req.toMap().contains("setMag") && p61850server)
	{
		strTemp = QString::number(m_req.toMap().value("setMag").toMap().value("f").toInt());
		emit p61850server->signalSendLog("遥调数值", strTemp, AddCause_Unknown);
	}
}

void ControlHandler::SendLastAppError()
{
    if(!m_CurrentData){
        return;
    }
    MMSVarVal val;
    val.m_type=m_CurrentData->GetType();
    val.m_value=m_req;

    P61850Server::Instance()
            ->SendLastAppError(m_LastApplError->GetVarValue(),
                               //m_CurrentData->GetLDName()+"/"+m_CurrentData->GetDataName(),
                               //val,
                               m_addCauseClient);
    qWarning()<<"send LastApplError"
           <<m_LastApplError->GetValue();
}

void ControlHandler::SelectResult(int result,bool finish, int ac)
{
    qDebug()<<"select result"<<m_Control->GetLDName()
           <<"/"+m_Control->GetDataName()<<result;
    if(m_state != WaitForSelection){
        return;
    }
    m_result= result;
    if(result==MMS_DA_OK){
        qDebug()<<"select succ"<<m_Control->GetLDName()
               <<"/"+m_Control->GetDataName();
        if(finish){
            m_state = Ready;
            //选择状态保留2分钟
            StartWait(120000);
        }
    }
    else{
        qWarning()<<"select fail:"<<m_Control->GetLDName()
               <<"/"<<m_Control->GetDataName()
              <<":"<<ac;
        m_AddCause->SetValue(ac);
        SendAddCause();
        Init();
    }
}

void ControlHandler::OperResult(int result, bool finish, int ac)
{
    qDebug()<<"oper result"<<m_Control->GetLDName()
           <<"/"+m_Control->GetDataName()<<result;
    if(m_state != WaitForExecution){
        return;
    }
    m_result = result;
    if(result!=MMS_DA_OK){
        m_AddCause->SetValue(ac);
        SendAddCause();
        qWarning()<<"oper fail"<<m_Control->GetLDName()
               <<"/"+m_Control->GetDataName()
              <<":"<<ac;
        Init();
    }
    else{
        qDebug()<<"oper succ"<<m_Control->GetLDName()
               <<"/"+m_Control->GetDataName();
        if(finish){
            SendOper();
            Init();
        }
    }
}

void ControlHandler::UserOper()
{
    ControlEvent* e = new ControlEvent;
    e->m_data=ControlEvent::UserOper;
    qApp->postEvent(this,e);
}

void ControlHandler::SendAddCause()
{
    if(!m_client){
        return;
    }
    //if(m_AddCausePosted){
    //    return;
    //}
    m_addCauseClient=m_client;
    //m_AddCausePosted=true;
    //ControlEvent* e = new ControlEvent;
    //e->m_data=ControlEvent::LastApplError;
    //qApp->sendEvent(this,e);
    SendLastAppError();
}

void ControlHandler::customEvent(QEvent *e)
{
    if(e->type() == QEvent::User){
        ControlEvent* ce=(ControlEvent*)e;
        if(ce->m_data==ControlEvent::LastApplError){
            SendLastAppError();
            m_AddCausePosted=false;
        }else
		{
			P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
			if (p61850server)
			{
				p61850server->ControlOper(m_Control, m_req);
			}
        }
    }
    P6DataHandler::customEvent(e);
}

void ControlHandler::Init()
{
    if(m_controlModal==ctlSboEnhanced || m_controlModal == ctlSboNormal){
        m_state = Unselected;
    }
    else{
        m_state = Ready;
    }
    m_CurrentData=0;
    m_timer->stop();
    m_client=0;
    m_selClient=0;
    m_selVal=QVariant();
    m_req=QVariant();
}
