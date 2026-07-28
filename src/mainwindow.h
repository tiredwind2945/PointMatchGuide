#pragma once

#include <QWidget>
#include <QPointer>
#include <QSet>
#include <QMenu>
#include <QTcpSocket>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class QEvent;
class QGraphicsScene;
class QGraphicsSvgItem;
class QLineEdit;
class Simu104FilterProxy;
class Simu61850FilterProxy;
class QTreeView;
class QStandardItemModel;
class QStandardItem;
class QProgressDialog;
class QThread;
class QTreeWidgetItem;
class QLabel;
#include "parser/scdparser.h"
#include "dbmanager.h"
#include "validate/validate_types.h"
#include "models/simu_table_model.h"
#include "models/simu104_model.h"
#include "models/simu61850_model.h"
#include "models/simu61850_filter_proxy.h"
#include "iec104/iec104client.h"
#include "iec61850/iec61850server.h"

struct OsInfo {
    QString id;
    QString versionId;
    QString name;
};

class MainWindow : public QWidget
{
    Q_OBJECT
public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    static MainWindow *getMainWindow(){ return mainwindow_pointer; }
    void initUI();
    void initPage1();
    void initPage2();
    void initPage3();
    void initPage4();
    void loadProjectContext(const QString &projectDir);
    void startScdImport(const QString &filePath);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refreshDataVerifyTable();
    void refreshDataVerifyTable(const QVector<MasterPointRecord> &masterPts,
                                const QVector<RcdPointRecord> &rcdPts,
                                const QVector<ScdPointRecord> &scdPts);

private slots:
    void slot_dataverify();
    void slot_verifyCoherence();
    void slot_104_netcard_changed(const QString &netcard);
    void refreshNetworkStatusWidget(const QString &netcard, const QString &remoteIp);
    void slot_test_104_connection();
    void onTestConnectionConnected();
    void onTestConnectionError(QAbstractSocket::SocketError error);
    void onTestConnectionTimeout();
    void slot_set_104_net();
    void slot_set_backend_net();
    void slot_backend_netcard_changed(const QString &netcard);
    void slot_test_backend_connection();
    void onBackendTestConnected();
    void onBackendTestError(QAbstractSocket::SocketError error);
    void onBackendTestTimeout();
    void updateConnStatusBackend(const QString &status);
    void slot_openUserManager();
    void slot_openProjectManager();
    void closeCurrentProject();
    void refreshRecentProjectsMenu();
    void updateConnStatus104(const QString &status);

    // 通道配置 存储/加载 辅助函数
    void saveCurrentChannel104Config(int projectId, int channelIndex);
    void loadChannel104ConfigToUI(int projectId, int channelIndex);
    void saveCurrentChannelBackendConfig(int projectId, int channelIndex);
    void loadChannelBackendConfigToUI(int projectId, int channelIndex);
    void loadProtocol61850ConfigToUI(int projectId);

    // 独立保存函数（返回空=成功，非空=错误信息）
    QString saveSection104(int projectId);
    QString saveSection61850(int projectId);
    QString saveSectionBackend(int projectId);
    bool validateNotEmpty(QLineEdit *le, const QString &label);

private:
    Ui::MainWindow *ui;
    static MainWindow *mainwindow_pointer;
    QString m_selected_SCDFile;
    QString m_selected_CIMEFile;
    QString m_selected_ExcelFile;
    QString m_selected_RCDFile;

    int m_currentChannelIndex = 0;
    int m_current61850ChannelIndex = 0;
    int m_currentBackendChannelIndex = 0;
    QTimer *m_timer;
    QTcpSocket *m_testSocket = nullptr;
    QTimer *m_testTimeoutTimer = nullptr;
    bool m_104Connected = false;
    bool m_104TestPassed = false;
    QTcpSocket *m_backendTestSocket = nullptr;
    QTimer *m_backendTestTimer = nullptr;
    bool m_backendConnected = false;
    bool m_backendTestPassed = false;
    QList<QStandardItem*> m_importedIedItems;
    QVector<IEDInfo> m_parsedIedData;
    QString m_currentProjectDir;
    int m_currentProjectId = 0;
    QString m_importedSubstationDesc;
    QStringList m_importedManufacturers;
    QVector<ScdValidationItem> m_importedValidationItems;
    bool m_scdImportInProgress = false;
    QMenu *m_recentMenu = nullptr;
    void onScdImportFinished(bool ok, const QString &err,
                             const QString &filePath,
                             QProgressDialog *progress, QThread *thread);
    void cleanupScdImport();
    QVector<IEDInfo> loadIedList();
    void updateOverviewUI();
    void updateOverviewTop();
    void onFileTypeChanged();
    void slot_vertifyfile();
    void applyFilter();
    void updateCoherenceStats();

    // 缓存最新校核结果
    ValidateResult m_lastValidateResult;
    // 缓存按分类整理的结果
    QMap<QString, QVector<ValidateItem>> m_categorizedResults;
    QSet<QString> m_validatedCategories;
    // 一致性校验统计缓存
    int m_coherencePassCount = 0;
    int m_coherenceFailCount = 0;
    int m_coherenceSuspectCount = 0;
    int m_coherenceDiffCount = 0;

    // ===== A网模拟 (104主站) =====
    Iec104Client *m_104Client = nullptr;
    Simu104Model *m_simu104Model = nullptr;
    Simu104FilterProxy *m_simu104Proxy = nullptr;
    QTimer *m_104OnlineTimer = nullptr;

    void updateSimu104IpLabels();
    void updateSimu104StatsBar();
    void updateSimu104ConnStatus(Iec104Client::ConnState state);
    void loadSimu104Events(const QString &event);

private slots:
    // A网模拟 slots
    void onSimu104Connect();
    void onSimu104Disconnect();
    void onSimu104Reconnect();
    void onSimu104GI();
    void onSimu104TimeSync();
    void onSimu104TestFrame();
    void onSimu104LinkReset();
    void onSimu104TableDoubleClicked(const QModelIndex &index);
    void onSimu104ClientEvent(const QString &event);
    void onSimu104ClientStateChanged(Iec104Client::ConnState state);
    void onSimu104YXReceived(quint16 ioa, bool value, quint8 quality);
    void onSimu104YCReceived(quint16 ioa, float value, quint8 quality);
    void onSimu104FilterChanged();
    void onSimu104ClearEvents();
    void onSimu104RCPreset();
    void onSimu104RCExec();
    void onSimu104RCCancel();

private:
    // ===== B网模拟 (61850 Server) =====
    Iec61850Server *m_61850Server = nullptr;
    Simu61850Model *m_simu61850Model = nullptr;
    Simu61850FilterProxy *m_simu61850Proxy = nullptr;
    QTimer *m_61850AutoTimer = nullptr;
    int m_61850AutoRow = -1;
    int m_61850AutoTick = 0;
    double m_61850AutoStep = 1.0;
    double m_61850AutoMin = 0.0;
    double m_61850AutoMax = 300.0;

    // 61850 UI 组件（模型由代码创建，视图在 UI 文件中）
    QStandardItemModel *m_61850IedModel = nullptr;

    void connectSimu61850Signals();
    void updateSimu61850StatusBar();
    void updateSimu61850StatsBar();
    void loadSimu61850Events(const QString &event);
    void populateIedTree();

private slots:
    // B网模拟 slots
    void onSimu61850Start();
    void onSimu61850Stop();
    void onSimu61850ReloadSCD();
    void onSimu61850TableDoubleClicked(const QModelIndex &index);
    void onSimu61850TableContextMenu(const QPoint &pos);
    void onSimu61850FilterChanged();
    void onSimu61850ClearEvents();
    void onSimu61850IedClicked(const QModelIndex &index);
    void onSimu61850ServerStateChanged(Iec61850Server::ServerState state);
    void onSimu61850ClientConnected(const QString &ip);
    void onSimu61850ClientDisconnected(const QString &ip);
    void onSimu61850ReportSent(const QString &ied, const QString &ref);
    void onSimu61850PointChanged(const QString &ied, const QString &ref,
                                  const QVariant &value, quint8 quality);
    // 自动模拟
    void onSimu61850AutoStart();
    void onSimu61850AutoStop();
    void onSimu61850AutoTick();
    // 批量操作
    void onSimu61850ResetAllYX();
    void onSimu61850ResetAllValues();
};
