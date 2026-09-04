#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QList>
#include <QVector>
#include <memory>
#include <vector>

#include "integration/powercomm/dataparsers.h"
#include "ui/pages/import/importfilestatus.h"
#include "projectdata/import/pendingfileimport.h"

class QProgressDialog;
class QStandardItem;
class QThread;
class QWidget;
class ProjectUiContext;
class ExcelImportWorker;
class ImportPageWidget;
struct RcdPointTableData;

/// 数据导入控制器所需的页面绑定。
struct ImportView
{
    ImportPageWidget *page_data_import = nullptr;
};

/// 数据导入控制器（数据导入页）
///
/// 职责：管理 SCD/RCD/CIME/主站点表的导入流程与 SCD 后台解析线程，
///       文件复制入库、IED 选择与写库由本类统一编排。
///       通过 ProjectUiContext 交换工程状态，不依赖 App 层窗口类型。
class ImportController : public QObject
{
    Q_OBJECT
public:
    explicit ImportController(const ImportView &view,
                              QWidget *window,
                              ProjectUiContext *projectContext);

    /// 绑定数据导入页 的导入按钮（initImportPage 调用）
    void init();
    /// 工程打开/关闭及导入完成时统一刷新卡片；换工程时清除上次尝试状态。
    void refreshFileCards(bool resetAttempts = false);

    /// 异步解析 SCD 文件并写入 IED/Point 表；外部调用会先创建稳定快照。
    void startScdImport(const QString &filePath);

    /// 清空本次 SCD 导入的暂存数据
    void cleanupScdImport();

signals:
    /// SCD 导入流程结束（成功或失败），主窗口据此刷新 61850 模拟与通道配置
    void scdImportFinished(bool ok);
    /// 任一文件导入成功（SCD/RCD/主站点表/CIME），主窗口据此刷新导入页引导横幅
    void dataImported();

private:
    void updateFileStatus(int fileType, bool importing, const QString &error = QString());
    /// SCD 解析线程结束后的收尾：选择 IED、写库、刷新界面
    void onScdImportFinished(bool ok, const QString &err,
                             QProgressDialog *progress, QThread *thread);

    /// 后台解析当前选择的 RCD，再展示四遥起始点号与偏移设置窗口。
    void prepareRcdOffsetSelection(const QString &selectedFile);

    /// RCD 导入（异步，工作线程中执行写库 + 重建映射，参照 Excel 导入模式）
    /// @param filePath 工程目录中的稳定 RCD 快照
    void startRcdImport(const QString &filePath, int yxOffset = 0,
                        int ycOffset = 0, int ykOffset = 0, int ytOffset = 0,
                        std::shared_ptr<const RcdPointTableData> parsedPointTable = {});

    /// RCD 导入线程结束后的收尾：关闭进度框、更新标签、提示结果
    void onRcdImportFinished(bool ok, const QString &err, int saved,
                             QProgressDialog *progress, QThread *thread);

    /// SCD 解析后选中的 IED 数据写库（异步，工作线程中执行写库 + 重建映射）
    void startScdWriteBack(const QVector<IEDInfo> &selectedIeds);

    /// SCD 写库线程结束后的收尾：关闭进度框、退出线程、通知主窗口刷新
    void onScdWriteFinished(bool ok, const QString &err, int saved,
                            QProgressDialog *progress, QThread *thread);

    void startCimeImport(const QString &sourceFile);
    void onCimeImportFinished(bool ok, const QString &err, int saved,
                              QProgressDialog *progress, QThread *thread);

    /// 后台解析当前选择的主站点表，再展示带起始点号的偏移设置窗口。
    void prepareExcelOffsetSelection(const QString &selectedFile);

    /// 主站点表导入（异步，工作线程中执行解析 + 写库 + 重建映射，参照 SCD 导入模式）
    void startExcelImport(const QString &copiedFile, int yxOffset = 0,
                          int ycOffset = 0, int ykOffset = 0,
                          std::shared_ptr<const XlsxPointTable> parsedPointTable = {});

    /// 主站点表导入线程结束后的收尾：关闭进度框、更新标签、提示结果
    void onExcelImportFinished(bool ok, const QString &err, int saved,
                               QProgressDialog *progress, QThread *thread);

    ImportView m_view;
    QWidget *m_window;
    ProjectUiContext *m_projectContext;
    QMap<int, ImportFileStatus> m_fileStatuses;
    std::unique_ptr<PendingFileImport> m_pendingExcelImport;
    std::unique_ptr<PendingFileImport> m_pendingRcdImport;
    std::unique_ptr<PendingFileImport> m_pendingScdImport;
    std::unique_ptr<PendingFileImport> m_pendingCimeImport;

    // ---- SCD 导入暂存 ----
    // IED 树节点由 unique_ptr 独占持有，随列表析构自动释放（消除手动 delete）
    std::vector<std::unique_ptr<QStandardItem>> m_importedIedItems;
    QVector<IEDInfo> m_parsedIedData;
    QVector<ScdValidationItem> m_importedValidationItems;
    // SCD 版本/谱系信息：解析线程暂存，待版本化入库成功后回填 project_file 表
    // （入库点在 onScdImportFinished 提交阶段，故不能在解析线程直接写库）
    QString m_importedScdEdition;
    QString m_importedScdHeaderVersion;
    QString m_importedScdHeaderRevision;
    QString m_importedScdToolId;
    bool m_scdImportInProgress = false;
    bool m_rcdImportInProgress = false;
    bool m_excelImportInProgress = false;
    bool m_cimeImportInProgress = false;
    /// 最近一次主站点表导入路径（导入结束后据此更新标签）
    QString m_excelImportLastFile;
    /// 最近一次 RCD 导入路径（导入结束后据此更新标签）
    QString m_rcdImportLastFile;
};
