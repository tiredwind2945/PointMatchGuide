#pragma once

#include "netbridge_const.h"
#include <QWidget>
#include <QPointer>
#include <QMenu>
#include <QTcpSocket>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class Page_61850;
class QStandardItemModel;
class QStandardItem;
class netbridge_client;
class QProgressDialog;
class QThread;
class QLabel;
class QTextBrowser;
class QTableWidget;
class QComboBox;
class QPushButton;
class QGroupBox;
class QProgressBar;
class QTreeWidget;
class QTreeWidgetItem;
#include "parser/scdparser.h"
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

private:
    void addRowYX(int row, int point, const QString &name, qlonglong quality, int value, const QString &recvTime);
    void addRowYC(int row, int point, const QString &name, qlonglong quality, float value, const QString &recvTime);
    void refreshSimuTable();
    void refreshSimuTableYX(const QVariantList &ls_yx);
    void refreshSimuTableYC(const QVariantList &ls_yc);
    void refreshDataVerifyTable();
    void refreshDataVerifyTableExcel();
    void refreshDataVerifyTableRcd();
    void refreshDataVerifyTableCime();
    QString ipConfigFilePath104() const;
    QString ipConfigFilePath61850() const;
    QJsonObject readIpConfigFile104(QString *errorOut = nullptr) const;
    QJsonObject readIpConfigFile61850(QString *errorOut = nullptr) const;
    bool writeIpConfigFile104(const QJsonObject &root, QString *errorOut = nullptr) const;
    bool writeIpConfigFile61850(const QJsonObject &root, QString *errorOut = nullptr) const;
    QJsonObject uiToChannelJson() const;
    void channelJsonToUi(const QJsonObject &channelObj);

private slots:
    void saveNetConfig104();
    void saveNetConfig61850();
    void switchChannel(int channelIndex);
    void switchChannel_61850(int channelIndex);
    void slot_dataverify();
    void onSimuYXClicked();
    void onSimuYCClicked();
    void slot_104_netcard_changed(const QString &netcard);
    void slot_61850_netcard_changed(const QString &netcard);
    void slot_messageReceived(MessageNano msgna);
    void slot_test_104_connection();
    void slot_test_61850_connection();
    void slot_set_104_net();
    void slot_set_61850_net();
    void slot_openUserManager();
    void slot_openProjectManager();
    void closeCurrentProject();
    void refreshRecentProjectsMenu();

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
    QTimer *m_timer;
    QList<QStandardItem*> m_importedIedItems;
    QVector<IEDInfo> m_parsedIedData;
    QString m_currentProjectDir;
    QString m_importedSubstationDesc;
    QStringList m_importedManufacturers;
    QVector<ScdValidationItem> m_importedValidationItems;
    bool m_scdImportInProgress = false;
    QMenu *m_recentMenu = nullptr;
    void onScdImportFinished(bool ok, const QString &err,
                             const QString &filePath,
                             QProgressDialog *progress, QThread *thread);
    void cleanupScdImport();
    void runValidateCheck();
    void filterFileValidateTable();
    void onFileTypeChanged(int index);
    void onValidateFile();
    void onExportValidateReport();
    void onValidateCategorySelected(QTreeWidgetItem *current, QTreeWidgetItem *prev);

    // 校验界面控件（程序化创建）
    // 校验总览页
    QLabel       *m_lblOverviewProject   = nullptr;
    QLabel       *m_lblOverviewTime      = nullptr;
    QLabel       *m_lblOverviewScdVer    = nullptr;
    QLabel       *m_lblOverviewRcdVer    = nullptr;
    QLabel       *m_lblOverviewPointVer  = nullptr;
    QLabel       *m_lblOverviewRate      = nullptr;
    QProgressBar *m_progressOverview     = nullptr;
    QLabel       *m_lblOverviewErr       = nullptr;
    QLabel       *m_lblOverviewWarn      = nullptr;
    QLabel       *m_lblOverviewPass      = nullptr;
    QLabel       *m_lblModuleFile        = nullptr;
    QLabel       *m_lblModuleMapping     = nullptr;
    QLabel       *m_lblModuleComm        = nullptr;
    QLabel       *m_lblModuleTest        = nullptr;
    QLabel       *m_lblStatScdPoints     = nullptr;
    QLabel       *m_lblStatRcdPoints     = nullptr;
    QLabel       *m_lblStatPointPoints   = nullptr;
    QLabel       *m_lblStatMapped        = nullptr;
    QLabel       *m_lblStatUnmapped      = nullptr;
    QLabel       *m_lblStatDuplicate     = nullptr;
    QTableWidget *m_tbwRecentIssues      = nullptr;
    // 文件校验页控件
    QComboBox    *m_cmbFileType           = nullptr;
    QPushButton  *m_btnValidateStart      = nullptr;
    QPushButton  *m_btnValidateRerun      = nullptr;
    QPushButton  *m_btnValidateExport     = nullptr;
    QGroupBox    *m_groupFileInfo         = nullptr;
    QLabel       *m_lblFilePath           = nullptr;
    QLabel       *m_lblFileStatus         = nullptr;
    QLabel       *m_lblFileError          = nullptr;
    QLabel       *m_lblFileWarning        = nullptr;
    QLabel       *m_lblFileInfo           = nullptr;
    QProgressBar *m_progressBar           = nullptr;
    QTreeWidget  *m_treeCategories        = nullptr;
    QTextBrowser *m_txtCategoryDetail     = nullptr;
    QTableWidget *m_tbwProblemList        = nullptr;

    // 缓存最新校核结果
    ValidateResult m_lastValidateResult;
    // 缓存按分类整理的结果
    QMap<QString, QVector<ValidateItem>> m_categorizedResults;
};
