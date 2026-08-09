#ifndef CONTROLHANDLER_H
#define CONTROLHANDLER_H
#include <QTimer>
#include <QVariant>
#include "p6datahandler.h"
#include <QEvent>

class P6Data;

class ControlEvent: public  QEvent
{
public:
    enum Type{
        UserOper,
        LastApplError
    };
public:
    ControlEvent();
public:
    int m_data;
};

class ControlHandler : public P6DataHandler
{
    Q_OBJECT
public:
    enum State{
        Unselected,
        WaitForSelection,
        Ready,
        WaitForExecution,
        WaiForChange
    };

    enum AppError{
        AppNoError,
        AppUnknown,
        AppTimerOutTestNotOk,
        AppOperatorTestNotOk
    };

	enum CTL_MODEL
	{
		ctlStatusOnly=0,
		ctlDirect=1,
		ctlSboNormal=2,
		ctlDirectEnhanced=3,
		ctlSboEnhanced=4
	};

public:
    explicit ControlHandler(QObject *parent = 0);
    virtual int WriteValue(P6Data *data, 
							const QVariant &v, 
							void *clientID, 
							bool &update);


    void Init();

    void SendAddCause();

    void SelectResult(int result, bool finish, int ac);

    void OperResult(int result, bool finish, int ac);

protected:
    void customEvent(QEvent *);
private:
    void Select();

    void Oper();
	void OperReadyCheck();

    void Cancel();
    void SendLastAppError();
    void SendOper();
    void UserOper();
    void StartWait(int ms);
private slots:
    void TimerOut();
private:
    State m_state;
    void* m_client;
    void* m_selClient;
    void* m_addCauseClient;
    QVariant m_req;
    QVariant m_selVal;
    int m_result;
    bool m_AddCausePosted;
    P6Data* m_LastApplError;
    P6Data* m_CntrlObj ;
    P6Data* m_Error;
    P6Data* m_Origin ;
    P6Data* m_orCat;
    P6Data* m_orIdent;
    P6Data* m_ctlNum;
    P6Data* m_AddCause ;
    P6Data* m_CurrentData;
    QTimer* m_timer;
public:
    P6Data* m_Control;
    P6Data* m_SBOw;
    P6Data* m_Oper;
    P6Data* m_Cancel;
    int m_controlModal;
};

#endif // CONTROLHANDLER_H
