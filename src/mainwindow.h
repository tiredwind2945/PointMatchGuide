#pragma once

#include "netbridge_const.h"
#include <QWidget>
#include <QPointer>
#include <QSet>
#include <QMenu>
#include <QTcpSocket>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class Page_61850;
class QEvent;
class QGraphicsScene;
class QGraphicsSvgItem;
class QLineEdit;
class QStandardItemModel;
class QStandardItem;
class netbridge_client;
class QProgressDialog;
class QThread;
class QTreeWidgetItem;
#include "parser/scdparser.h"
#include "dbmanager.h"
#include "validate/validate_types.h"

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
    void initNetbridge();
    void initPage1();
    void initPage2();
    void initPage3();
    void initPage4();
    void loadProjectContext(const QString &projectDir);
    void startScdImport(const QString &filePath);
    netbridge_client *getNetBridge(){ return m_client; };

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void addRowYX(int row, int point, const QString &name, qlonglong quality, int value, const QString &recvTime);
    void addRowYC(int row, int point, const QString &name, qlonglong quality, float value, const QString &recvTime);
    void refreshSimuTable();
    void refreshDataVerifyTable();
    void refreshDataVerifyTable(const QVector<MasterPointRecord> &masterPts,
                                const QVector<RcdPointRecord> &rcdPts,
                                const QVector<ScdPointRecord> &scdPts);

private slots:
    void slot_dataverify();
    void slot_verifyCoherence();
    void onSimuYXClicked();
    void onSimuYCClicked();
    void slot_104_netcard_changed(const QString &netcard);
    void refreshNetworkStatusWidget(const QString &netcard, const QString &remoteIp);
    void slot_messageReceived(MessageNano msgna);
    void slot_test_104_connection();
    void onTestConnectionConnected();
    void onTestConnectionError(QAbstractSocket::SocketError error);
    void onTestConnectionTimeout();
    void slot_set_104_net();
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
    Page_61850 *m_page61850 = nullptr;
    netbridge_client *m_client=nullptr;
    int m_currentChannelIndex = 0;
    int m_current61850ChannelIndex = 0;
    int m_currentBackendChannelIndex = 0;
    QTimer *m_timer;
    QTcpSocket *m_testSocket = nullptr;
    QTimer *m_testTimeoutTimer = nullptr;
    bool m_104Connected = false;
    QTcpSocket *m_backendTestSocket = nullptr;
    QTimer *m_backendTestTimer = nullptr;
    bool m_backendConnected = false;
    bool m_batchTesting = false;
    QString m_batchTestReport;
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
    void syncMasterInfoFromExcel();
    void updateOverviewUI();
    void updateOverviewTop();
    void onFileTypeChanged();
    void slot_vertifyfile();
    void onValidateCategorySelected(QTreeWidgetItem *current, QTreeWidgetItem *prev);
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
};
