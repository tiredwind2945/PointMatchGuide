#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "mmseventthread.h"
#include "glbtypes.h"
#include "mvl_acse.h"
#include "mvl_defs.h"
#include "lean_a.h"
#include "glbsem.h"
#include <QMutexLocker>
#include <QSettings>
#include "../tool/toolapi.h"
#include "mmshandler.h"

MMSEventThread::MMSEventThread(QObject *parent) :
    QThread(parent)
{
    QSettings s("/p61850.ini",QSettings::IniFormat);
    s.beginGroup("MMS");
    m_eventWait=s.value("event_wait",50).toInt();
    s.endGroup();

    m_stopFlag = false;
    moveToThread(this);
}

bool MMSEventThread::IsStop()
{
    QMutexLocker lock(&m_mutex);
    return m_stopFlag;
}

void MMSEventThread::SetStop(bool s)
{
    QMutexLocker lock(&m_mutex);
    m_stopFlag = s;
}

void MMSEventThread::run()
{
    while(1){
        if(IsStop()){
           break;
        }
        wait_any_event(m_eventWait);
        if(!MMSHandler::GetInstance()->IsDoingEvent()){
            emit DoEvent();
        }
    }
}
