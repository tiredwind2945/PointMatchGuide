#pragma once

#include "netbridge_const.h"
#include <QWidget>
#include <QPointer>
#include <QMenu>
#include <QTcpSocket>

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class Page_61850;
class QStandardItemModel;
class QStandardItem;
class netbridge_client;
struct ProjectInfo;
class QProgressDialog;
class QThread;
#include "parser/scdparser.h"

struct OsInfo {
    QString id;          // debian / ubuntu / kylin
    QString versionId;   // 8 / 20.04 / V3.4
    QString name;        // Debian GNU/Linux / Ubuntu / Kylin OS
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
    void initPage1();       // 导入页面
    void initPage2();       // 数据校验页面   
    void initPage3();       // ip设置页面
    void initPage4();       // 数据模拟页面
    void loadProjectContext(const ProjectInfo &proj);  // 加载工程上下文

    // 启动 SCD 解析与导入
    void startScdImport(const QString &filePath);

    netbridge_client *getNetBridge(){
        return m_client;
    };

private:
    // 104模拟界面数据添加
    void addRowYX(int row,
                int point,
                const QString &name,
                qlonglong quality,
                int value,
                const QString &recvTime);
    void addRowYC(int row,
                int point,
                const QString &name,
                qlonglong quality,
                float value,
                const QString &recvTime);

    // 模拟界面刷新函数 
    void refreshSimuTable();                             // 根据选择的 RCD 文件路径，重新读一遍再刷新遥信和遥测模拟表格
    void refreshSimuTableYX(const QVariantList &ls_yx);  // 从netbridge获取当前遥信数据，刷新遥信模拟表格
    void refreshSimuTableYC(const QVariantList &ls_yc);  // 从netbridge获取当前遥测数据，刷新遥测模拟表格
    // 校验界面刷新函数
    void refreshDataVerifyTable();                       // 重新刷新数据校验表格
    void refreshDataVerifyTableExcel();                  // 根据选择的 XLSX 文件路径，重新读一遍再刷新数据校验表格
    void refreshDataVerifyTableRcd();                    // 根据选择的 RCD 文件路径，重新读一遍再刷新数据校验表格
    void refreshDataVerifyTableCime();                   // 根据选择的 CIME 文件路径，重新读一遍再刷新数据校验表格   

    // 辅助性函数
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
    void switchChannel(int channelIndex); // 0~3
    void switchChannel_61850(int channelIndex); // 0~1
    void slot_dataverify();     // 数据校验页面的按钮点击槽
    void onSimuYXClicked();     // 104手动模拟遥信按钮点击槽
    void onSimuYCClicked();     // 104手动模拟遥测按钮点击槽
    void slot_104_netcard_changed(const QString &netcard);          // 104网卡改变时，刷新界面上的IP/MASK/GATE信息
    void slot_61850_netcard_changed(const QString &netcard);        // 61850网卡改变时，刷新界面上的IP/MASK/GATE信息
    void slot_messageReceived(MessageNano msgna);                   // netbridge 消息接收槽
    void slot_test_104_connection();                                // 测试104连接
    void slot_test_61850_connection();                              // 测试61850连接
    void slot_set_104_net();                                        // 设置104网络
    void slot_set_61850_net();                                      // 设置61850网络
    void slot_openUserManager();                                    // 打开用户管理
    void slot_openProjectManager();                                 // 打开项目管理
    void closeCurrentProject();                                      // 关闭当前工程
    void refreshRecentProjectsMenu();                                // 刷新最近工程菜单

private:
    Ui::MainWindow *ui;
    static MainWindow *mainwindow_pointer;

    // 全局变量 ------------------------------
    // 导入的文件路径
    QString m_selected_SCDFile;
    QString m_selected_CIMEFile;
    QString m_selected_ExcelFile;
    QString m_selected_RCDFile;

    // 界面
    Page_61850 *m_page61850 = nullptr;

    // netbridge接口
    netbridge_client *m_client=nullptr;
    int m_currentChannelIndex = 0;
    int m_current61850ChannelIndex = 0;

    // 定时器
    QTimer *m_timer;
    // end 全局变量 --------------------------

    // SCD 导入过程中临时保存的 IED 列表（用于导入选择界面）
    QList<QStandardItem*> m_importedIedItems;

    // SCD 解析后的完整 IED 数据（用于写入数据库 ied / point 表）
    QVector<IEDInfo> m_parsedIedData;

    // 当前工程 ID
    int m_currentProjectId = 0;

    // SCD 导入过程中收集的工程元数据（用于写入数据库 project 表）
    QString m_importedSubstationDesc;
    QStringList m_importedManufacturers;

    // SCD 校验结果
    QVector<ScdValidationItem> m_importedValidationItems;

    // SCD 导入并发保护
    bool m_scdImportInProgress = false;

    // 最近工程菜单
    QMenu *m_recentMenu = nullptr;

    // SCD 导入内部流程
    void onScdImportFinished(bool ok, const QString &err,
                             const QString &filePath,
                             QProgressDialog *progress, QThread *thread);
    void cleanupScdImport();
};
