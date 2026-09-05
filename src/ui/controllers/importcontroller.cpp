#include "importcontroller.h"
#include "logging/logcategories.h"
#include "ui/pages/import/filecontentdialog.h"
#include "ui/pages/import/masteroffsetdialog.h"
#include "ui/pages/import/importpagewidget.h"

#include "ui/context/projectuicontext.h"
#include "ui/pages/import/importscddialog.h"
#include "store/facade/dbmanager.h"
#include "projectdata/import/projectmanager.h"
#include "integration/powercomm/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 4, "RcdParser ABI mismatch");
#include "projectdata/import/scdworker.h"
#include "projectdata/import/excelimportworker.h"
#include "projectdata/import/masterpointtablepreview.h"
#include "projectdata/import/rcdpointtablepreview.h"
#include "projectdata/import/rcdimportworker.h"
#include "projectdata/import/scdwriteworker.h"
#include "projectdata/import/cimeimportworker.h"
#include "ui/helpers/asyncutil.h"

#include <QMessageBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QProcess>
#include <QProgressDialog>
#include <QThread>
#include <QStandardItem>
#include <QApplication>
#include <QSettings>
#include <QDir>
#include <QFile>
#include <QSet>
#include <QSqlDatabase>
#include <QDebug>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <utility>

namespace {

/// 主站点表支持 Office Open XML 与 Excel 97-2003 二进制工作簿。
bool isSupportedMasterPointTable(const QString &filePath)
{
    const QString suffix = QFileInfo(filePath).suffix();
    return suffix.compare(QStringLiteral("xlsx"), Qt::CaseInsensitive) == 0
        || suffix.compare(QStringLiteral("xls"), Qt::CaseInsensitive) == 0;
}

}  // namespace

ImportController::ImportController(const ImportView &view,
                                   QWidget *window,
                                   ProjectUiContext *projectContext)
    : m_view(view)
    , m_window(window)
    , m_projectContext(projectContext)
{
    Q_ASSERT(m_projectContext);
}
void ImportController::init()
{
    refreshFileCards(true);
    connect(m_view.page_data_import->importButton(4), &QPushButton::clicked, this, [=](){
        if (m_projectContext->scdFile().isEmpty()) {
            QMessageBox::warning(m_window, "提示", "请先导入SCD文件！");
            return;
        }
        if (!m_projectContext->excelFile().isEmpty()) {
            auto ret = QMessageBox::question(m_window, "替换文件",
                "主站点表已导入，是否替换？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;
        }
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString selectedFile = QFileDialog::getOpenFileName(
            m_window, tr("选择主站点表文件"), lastDir,
            tr("Excel 工作簿 (*.xlsx *.XLSX *.xls *.XLS)"));
        if(!QFileInfo(selectedFile).isFile()) {
            return;
        }
        if (!isSupportedMasterPointTable(selectedFile)) {
            updateFileStatus(ProjectManager::FT_POINT, false, tr("仅支持 .xlsx 或 .xls 格式"));
            QMessageBox::warning(m_window, tr("主站点表导入"),
                                 tr("仅支持 .xlsx 或 .xls 格式的 Excel 工作簿。"));
            return;
        }

        prepareExcelOffsetSelection(selectedFile);
    });
    connect(m_view.page_data_import->importButton(3), &QPushButton::clicked, this, [=](){
        if (m_projectContext->scdFile().isEmpty()) {
            QMessageBox::warning(m_window, "提示", "请先导入SCD文件！");
            return;
        }
        if (!m_projectContext->cimeFile().isEmpty()
            && QMessageBox::question(m_window, "替换文件", "CIME点表已导入，是否替换？",
                                     QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
            return;
        const QString selectedFile = QFileDialog::getOpenFileName(
            m_window, tr("选择CIME文件"),
            QSettings().value("LastOpenDir", QDir::homePath()).toString(), "CIME点表(*.cime *.CIME)");
        // 取消选择不改标签、路径或当前版本。
        if (!QFileInfo(selectedFile).isFile()) return;
        QSettings().setValue("LastOpenDir", QFileInfo(selectedFile).absolutePath());
        startCimeImport(selectedFile);
    });

    connect(m_view.page_data_import->importButton(1), &QPushButton::clicked, this, [=](){
        if (m_scdImportInProgress)
            return;
        // 必须已打开工程才能导入SCD
        if (m_projectContext->projectDir().isEmpty()) {
            QMessageBox::information(m_window, "提示", "请先通过「项目管理」新建或打开一个工程。");
            return;
        }
        if (!m_projectContext->scdFile().isEmpty()) {
            auto ret = QMessageBox::question(m_window, "替换SCD",
                "SCD文件已导入，重新导入将新增一个SCD版本，"
                "并清除旧 IED/点位/映射数据后重建。\n是否继续？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;
        }

        QString scdFileToParse;
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        scdFileToParse = QFileDialog::getOpenFileName(m_window, tr("选择SCD文件"), lastDir, "SCD文件(*.scd *.SCD)");
        if (!QFileInfo(scdFileToParse).isFile())
            return;

        // 最近导入目录只记录用户实际选择的源文件目录。后续即使解析工程内副本，
        // 也不能用 files/scd 目录覆盖它，否则 RCD/主站点表选择框会跳到工程目录。
        QSettings().setValue("LastOpenDir", QFileInfo(scdFileToParse).absolutePath());

        ProjectManager::instance().setProjectDir(m_projectContext->projectDir());
        m_pendingScdImport = std::make_unique<PendingFileImport>();
        if (!m_pendingScdImport->begin(scdFileToParse, ProjectManager::FT_SCD)) {
            m_pendingScdImport.reset();
            updateFileStatus(ProjectManager::FT_SCD, false, tr("SCD 文件暂存失败"));
            QMessageBox::warning(m_window, tr("SCD导入"), tr("SCD 文件暂存失败，工程数据未变更。"));
            return;
        }
        // 从工程内稳定快照解析，确保后续写库内容与最终登记文件完全一致。
        startScdImport(m_pendingScdImport->filePath());
    });

    connect(m_view.page_data_import->importButton(2), &QPushButton::clicked, this, [=](){
        if (m_projectContext->scdFile().isEmpty()) {
            QMessageBox::warning(m_window, "提示", "请先导入SCD文件！");
            return;
        }
        if (!m_projectContext->rcdFile().isEmpty()) {
            auto ret = QMessageBox::question(m_window, "替换文件",
                "RCD文件已导入，是否替换？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;
        }
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString selectedFile = QFileDialog::getOpenFileName(m_window, tr("选择RCD文件"), lastDir, "RCD文件(*.rcd *.RCD)");
        if (!QFileInfo(selectedFile).isFile())
            return;

        if (!RcdParser::isValidFile(selectedFile)) {
            updateFileStatus(ProjectManager::FT_RCD, false, tr("选择的文件不是规范的RCD文件"));
            QMessageBox::warning(m_window, "提示", "选择的文件不是规范的RCD文件！");
            return;
        }

        QSettings().setValue("LastOpenDir", QFileInfo(selectedFile).absolutePath());

        // 先创建稳定快照，业务数据与文件版本在 Worker 事务内一起提交。
        if (!m_projectContext->projectDir().isEmpty()) {
            if (m_projectContext->projectId() <= 0) {
                updateFileStatus(ProjectManager::FT_RCD, false, tr("工程ID无效"));
                QSettings info(m_projectContext->projectDir() + "/project_info.ini", QSettings::IniFormat);
                m_projectContext->setProjectId(DBManager::instance().ensureProject(
                    info.value("Info/name").toString(),
                    info.value("Info/stationName").toString()));
            }
            if (m_projectContext->projectId() <= 0) {
                QMessageBox::warning(m_window, "RCD导入", "工程ID无效，无法导入。");
                return;
            }
            prepareRcdOffsetSelection(selectedFile);
        } else {
            refreshFileCards();
        }
    });

    // 查看解析结果弹窗（替代外部打开原始文件）
    const auto openContent = [this](FileContentMode mode) {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::information(m_window, "查看文件内容", "请先打开工程！");
            return;
        }
        const QString path = mode == FileContentMode::Scd ? m_projectContext->scdFile()
                           : mode == FileContentMode::Rcd ? m_projectContext->rcdFile()
                           : mode == FileContentMode::Master ? m_projectContext->excelFile()
                                                             : m_projectContext->cimeFile();
        FileContentDialog dlg(mode, m_window, path);
        dlg.exec();
    };
    connect(m_view.page_data_import->viewButton(1),  &QPushButton::clicked, this,
            [openContent]() { openContent(FileContentMode::Scd); });
    connect(m_view.page_data_import->viewButton(2),  &QPushButton::clicked, this,
            [openContent]() { openContent(FileContentMode::Rcd); });
    connect(m_view.page_data_import->viewButton(4), &QPushButton::clicked, this,
            [openContent]() { openContent(FileContentMode::Master); });
    connect(m_view.page_data_import->viewButton(3), &QPushButton::clicked, this,
            [openContent]() { openContent(FileContentMode::Cime); });
}

void ImportController::startScdImport(const QString &filePath)
{
    qDebug() << "=== startScdImport called, filePath:" << filePath
             << "projectDir=" << m_projectContext->projectDir();

    // 并发保护：已有导入进行中，跳过
    if (m_scdImportInProgress) {
        qDebug() << "=== SCD import already in progress, skip:" << filePath;
        return;
    }

    if (!m_pendingScdImport) {
        ProjectManager::instance().setProjectDir(m_projectContext->projectDir());
        m_pendingScdImport = std::make_unique<PendingFileImport>();
        if (!m_pendingScdImport->begin(filePath, ProjectManager::FT_SCD)) {
            m_pendingScdImport.reset();
            updateFileStatus(ProjectManager::FT_SCD, false, tr("SCD 文件暂存失败"));
            QMessageBox::warning(m_window, tr("SCD导入"),
                                 tr("SCD 文件暂存失败，工程数据未变更。"));
            return;
        }
    }
    const QString stableFilePath = m_pendingScdImport->filePath();

    // 检查文件是否存在
    if (!QFile::exists(stableFilePath)) {
        updateFileStatus(ProjectManager::FT_SCD, false, tr("SCD文件不存在"));
        qWarning() << "SCD file does not exist:" << stableFilePath;
        QMessageBox::warning(m_window, "SCD导入", "SCD文件不存在：" + stableFilePath);
        cleanupScdImport();
        return;
    }

    updateFileStatus(ProjectManager::FT_SCD, true);
    // 注册跨线程信号需要的元类型
    static bool registered = false;
    if (!registered) {
        qRegisterMetaType<QVector<IEDInfo>>("QVector<IEDInfo>");
        qRegisterMetaType<QVector<ScdValidationItem>>("QVector<ScdValidationItem>");
        qRegisterMetaType<ScdVersionInfo>("ScdVersionInfo");
        registered = true;
    }

    // 清空上一次导入过程中暂存的数据
    m_importedIedItems.clear();
    m_parsedIedData.clear();
    m_importedValidationItems.clear();
    m_importedScdEdition.clear();
    m_importedScdHeaderVersion.clear();
    m_importedScdHeaderRevision.clear();
    m_importedScdToolId.clear();

    // 进度框
    QProgressDialog *progress = new QProgressDialog("正在加载SCD文件...", QString(), 0, 0, m_window);
    // 解析/写库期间完全模态：禁止操作主窗口其他部分，进度框不可关闭
    progress->setWindowFlags(progress->windowFlags() & ~Qt::WindowCloseButtonHint);
    progress->setWindowModality(Qt::ApplicationModal);
    progress->setCancelButton(nullptr);
    progress->setMinimumDuration(0);
    progress->show();

    // 创建工作线程
    QThread *thread = new QThread(this);
    ScdWorker *worker = new ScdWorker(stableFilePath);
    worker->moveToThread(thread);

    connect(thread, &QThread::started, worker, &ScdWorker::process);
    connect(worker, &ScdWorker::progressText, progress, &QProgressDialog::setLabelText);

    // 暂存 IED 树节点（节点所有权移交本控制器，由 unique_ptr 托管）
    connect(worker, &ScdWorker::appendIED, this, [=](QStandardItem *item) {
        m_importedIedItems.emplace_back(item);
    });
    // 完整 IED 数据（用于写 ied / point 表）
    connect(worker, &ScdWorker::iedDataParsed, this, [=](const QVector<IEDInfo> &iedList) {
        m_parsedIedData = iedList;
        qDebug() << "=== iedDataParsed received, count:" << iedList.size()
                 << "first IED:" << (iedList.isEmpty() ? "NONE" : iedList.first().name);
    });
    // 校验结果
    connect(worker, &ScdWorker::validationResult, this, [=](const QVector<ScdValidationItem> &items) {
        m_importedValidationItems = items;
    });
    // SCD 版本信息：解析线程只暂存，等版本化入库成功后才回填 project_file 表
    // （入库点在 onScdImportFinished 提交阶段，此处若直接写库会因行不存在而落空）
    connect(worker, &ScdWorker::scdVersionInfo, this, [=](const ScdVersionInfo &info) {
        m_importedScdEdition = info.edition;
        m_importedScdHeaderVersion = info.headerVersion;
        m_importedScdHeaderRevision = info.headerRevision;
        m_importedScdToolId = info.toolId;
    });

    // 解析完成
    connect(worker, &ScdWorker::finished, this, [=](bool ok, const QString &err) {
        onScdImportFinished(ok, err, progress, thread);
    });

    // 自动释放
    connect(worker, &ScdWorker::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);

    m_scdImportInProgress = true;
    thread->start();
    qDebug() << "=== startScdImport: thread started";
}

void ImportController::onScdImportFinished(bool ok, const QString &err,
                                           QProgressDialog *progress, QThread *thread)
{
    m_scdImportInProgress = false;
    qDebug() << "=== onScdImportFinished called, ok:" << ok << "err:" << err;

    if (!ok) {
        updateFileStatus(ProjectManager::FT_SCD, false, err.isEmpty() ? tr("SCD解析失败") : err);
        AsyncUtil::finishWorker(progress, thread);
        QMessageBox::warning(m_window, "SCD导入失败", err.isEmpty() ? "SCD解析失败，请检查文件格式" : err);
        cleanupScdImport();
        return;
    }

    // 导入页不用弹窗打断用户处理 SCD 告警；告警仍保留在校验结果中并写入日志。
    // 解析成功时如果存在 Error，仍显式提示，避免隐藏严重数据问题。
    if (!m_importedValidationItems.isEmpty()) {
        int errors = 0, warnings = 0;
        for (const auto &v : qAsConst(m_importedValidationItems)) {
            if (v.severity == ScdValidationItem::Error)   errors++;
            else if (v.severity == ScdValidationItem::Warning) warnings++;
        }
        if (warnings > 0)
            qCWarning(logImport, "SCD校验发现告警 count=%d，导入页不弹窗", warnings);
        if (errors > 0)
            QMessageBox::information(m_window, "SCD 校验结果",
                                     QString("❌ %1 个错误\n").arg(errors));
    }

    // 弹出 IED 选择界面
    QSet<QString> selectedIedNames;
    if (!m_importedIedItems.empty()) {
        // 构造供选择对话框读取的原始指针列表（节点所有权仍归本控制器）
        QList<QStandardItem*> rawItems;
        rawItems.reserve(int(m_importedIedItems.size()));
        for (auto &p : m_importedIedItems)
            rawItems.append(p.get());

        ImportScdDialog dlg(rawItems, m_window);
        if (dlg.exec() == QDialog::Accepted) {
            const QList<QStandardItem*> selected = dlg.selectedItems();
            for (QStandardItem *item : selected) {
                if (item)
                    selectedIedNames.insert(item->text());
            }
        }
        // 对话框关闭后统一释放全部 IED 节点（含未选中的，unique_ptr 自动析构）
        m_importedIedItems.clear();
    }

    // 未选择任何 IED（用户取消或 SCD 中无 IED）：放弃本次导入。
    // 稳定快照尚未登记，取消后删除副本；旧数据与旧版本状态原样保留。
    if (selectedIedNames.isEmpty()) {
        updateFileStatus(ProjectManager::FT_SCD, false);
        m_parsedIedData.clear();
        AsyncUtil::finishWorker(progress, thread);
        cleanupScdImport();
        qCInfo(logImport, "SCD导入取消：未选择任何IED");
        return;
    }

    // ===== 提交阶段：解析成功且用户已确认选择，开始原子写库 =====

    // 确保 project ID 已初始化（写库前置条件）
    if (m_projectContext->projectId() <= 0 && !m_projectContext->projectDir().isEmpty()) {
        QSettings projInfo(m_projectContext->projectDir() + "/project_info.ini", QSettings::IniFormat);
        m_projectContext->setProjectId(DBManager::instance().ensureProject(
            projInfo.value("Info/name").toString(),
            projInfo.value("Info/stationName").toString()));
    }
    if (m_projectContext->projectId() <= 0) {
        qWarning() << "Cannot import SCD: no valid project ID";
        updateFileStatus(ProjectManager::FT_SCD, false, tr("工程ID无效"));
        QMessageBox::warning(m_window, "SCD导入", "工程ID无效，SCD导入中止，工程数据未变更。");
        m_parsedIedData.clear();
        AsyncUtil::finishWorker(progress, thread);
        cleanupScdImport();
        return;
    }

    if (!m_pendingScdImport || !m_pendingScdImport->registration().isValid()) {
        updateFileStatus(ProjectManager::FT_SCD, false, tr("SCD 文件快照无效"));
        QMessageBox::warning(m_window, "SCD导入", "SCD 文件快照无效，工程数据未变更。");
        AsyncUtil::finishWorker(progress, thread);
        cleanupScdImport();
        return;
    }

    // 旧 IED/点位/映射数据不在此清除：改由 ScdWriteWorker 在写库事务内先清后写，
    // 清库与写库原子生效，写库失败时回滚、旧数据不丢失
    // 从解析结果中收集选中的 IED 完整数据（含点位），交给写库线程
    qDebug() << "=== DB write: selectedIedNames.size=" << selectedIedNames.size();
    QVector<IEDInfo> selectedIeds;
    for (const IEDInfo &ied : qAsConst(m_parsedIedData)) {
        if (selectedIedNames.contains(ied.name))
            selectedIeds.append(ied);
    }
    m_parsedIedData.clear();

    // 解析线程已结束，退出并释放；写库 + 重建映射另起工作线程执行
    AsyncUtil::finishWorker(progress, thread);
    startScdWriteBack(selectedIeds);
    qDebug() << "=== SCD import finished, ok:" << ok;
}

void ImportController::cleanupScdImport()
{
    // IED 节点由 unique_ptr 持有，clear 时自动释放
    m_importedIedItems.clear();
    m_parsedIedData.clear();
    m_importedValidationItems.clear();
    m_importedScdEdition.clear();
    m_importedScdHeaderVersion.clear();
    m_importedScdHeaderRevision.clear();
    m_importedScdToolId.clear();
    m_pendingScdImport.reset();
}

// ====================================================================
// SCD 写库 / 重建映射（异步工作线程，参照 Excel 导入模式）
// ====================================================================

void ImportController::startScdWriteBack(const QVector<IEDInfo> &selectedIeds)
{
    const int projectId = m_projectContext->projectId();
    const QString projectDir = m_projectContext->projectDir();
    if (projectId <= 0 || projectDir.isEmpty()) {
        m_pendingScdImport.reset();
        updateFileStatus(ProjectManager::FT_SCD, false, tr("工程未打开或工程 ID 无效"));
        QMessageBox::warning(m_window, "SCD导入", "工程未打开或工程 ID 无效，无法写库。");
        emit scdImportFinished(false);
        return;
    }

    // 写库 + 重建映射在工作线程执行（参照 ExcelImportWorker 模式）
    const ProjectFileRegistration registration = m_pendingScdImport
        ? m_pendingScdImport->registration() : ProjectFileRegistration{};
    auto h = AsyncUtil::spawnWorker<ScdWriteWorker>(
        m_window, "正在写入 IED 数据...", projectDir, projectId, selectedIeds,
        registration, m_importedScdEdition, m_importedScdHeaderVersion,
        m_importedScdHeaderRevision, m_importedScdToolId);
    connect(h.worker, &ScdWriteWorker::finished, this,
            [this, h](bool ok, const QString &err, int saved) {
        onScdWriteFinished(ok, err, saved, h.progress, h.thread);
    });

    h.thread->start();
}

void ImportController::onScdWriteFinished(bool ok, const QString &err, int saved,
                                          QProgressDialog *progress, QThread *thread)
{
    AsyncUtil::finishWorker(progress, thread);

    if (!ok) {
        // 业务数据与版本登记已在工作线程事务中回滚；这里只清理未登记副本。
        m_pendingScdImport.reset();
        updateFileStatus(ProjectManager::FT_SCD, false, err.isEmpty() ? tr("SCD写库失败") : err);
        QMessageBox::warning(m_window, "SCD导入",
            err.isEmpty() ? "SCD 数据写库失败，已撤销本次导入，工程数据保持不变。"
                          : err);
        emit scdImportFinished(false);
        return;
    }

    const QString importedFile = m_pendingScdImport ? m_pendingScdImport->filePath() : QString();
    if (m_pendingScdImport) {
        m_pendingScdImport->commit();
        m_pendingScdImport.reset();
    }
    m_projectContext->setScdFile(importedFile);

    // 通知主窗口刷新 61850 模拟点表与第三页 61850 通道配置
    qCInfo(logImport, "SCD导入完成 写库IED=%d", saved);
    updateFileStatus(ProjectManager::FT_SCD, false);
    emit scdImportFinished(true);
    emit dataImported();
    // 与 RCD、主站点表和 CIME 保持一致：完整写库并重建映射成功后再提示。
    QMessageBox::information(m_window, tr("提示"), tr("SCD文件导入成功！"));
}

// ====================================================================
// CIME / RCD / 主站点表导入
// ====================================================================

void ImportController::startCimeImport(const QString &sourceFile)
{
    if (m_cimeImportInProgress)
        return;
    const int projectId = m_projectContext->projectId();
    const QString projectDir = m_projectContext->projectDir();
    if (projectId <= 0 || projectDir.isEmpty()) {
        updateFileStatus(ProjectManager::FT_CIME, false, tr("工程未打开或工程 ID 无效"));
        QMessageBox::warning(m_window, tr("CIME导入"), tr("工程未打开或工程 ID 无效。"));
        return;
    }

    ProjectManager::instance().setProjectDir(projectDir);
    m_pendingCimeImport = std::make_unique<PendingFileImport>();
    if (!m_pendingCimeImport->begin(sourceFile, ProjectManager::FT_CIME)) {
        m_pendingCimeImport.reset();
        updateFileStatus(ProjectManager::FT_CIME, false, tr("CIME 文件暂存失败"));
        QMessageBox::warning(m_window, tr("CIME导入"), tr("CIME 文件暂存失败，原数据保持不变。"));
        return;
    }

    m_cimeImportInProgress = true;
    updateFileStatus(ProjectManager::FT_CIME, true);
    auto h = AsyncUtil::spawnWorker<CimeImportWorker>(
        m_window, tr("正在解析 CIME 文件..."), projectDir, projectId,
        m_pendingCimeImport->filePath(), m_pendingCimeImport->registration());
    connect(h.worker, &CimeImportWorker::finished, this,
            [this, h](bool ok, const QString &err, int saved) {
        onCimeImportFinished(ok, err, saved, h.progress, h.thread);
    });
    h.thread->start();
}

void ImportController::onCimeImportFinished(bool ok, const QString &err, int saved,
                                            QProgressDialog *progress, QThread *thread)
{
    m_cimeImportInProgress = false;
    AsyncUtil::finishWorker(progress, thread);
    if (!ok) {
        m_pendingCimeImport.reset();
        updateFileStatus(ProjectManager::FT_CIME, false,
                         err.isEmpty() ? tr("CIME 导入失败") : err);
        QMessageBox::warning(m_window, tr("CIME导入"),
                             err.isEmpty() ? tr("CIME 导入失败。") : err);
        return;
    }

    const QString importedFile = m_pendingCimeImport->filePath();
    m_pendingCimeImport->commit();
    m_pendingCimeImport.reset();
    m_projectContext->setCimeFile(importedFile);
    updateFileStatus(ProjectManager::FT_CIME, false);
    qCInfo(logImport, "CIME导入完成 saved=%d", saved);
    emit dataImported();
    QMessageBox::information(m_window, tr("提示"), tr("CIME文件导入成功！"));
}

void ImportController::prepareRcdOffsetSelection(const QString &selectedFile)
{
    const int projectId = m_projectContext->projectId();
    const QString projectDir = m_projectContext->projectDir();
    if (projectId <= 0 || projectDir.isEmpty()) {
        updateFileStatus(ProjectManager::FT_RCD, false, tr("工程未打开或工程 ID 无效"));
        return;
    }
    ProjectManager::instance().setProjectDir(projectDir);
    m_pendingRcdImport = std::make_unique<PendingFileImport>();
    if (!m_pendingRcdImport->begin(selectedFile, ProjectManager::FT_RCD)) {
        m_pendingRcdImport.reset();
        updateFileStatus(ProjectManager::FT_RCD, false, tr("RCD 文件暂存失败"));
        QMessageBox::warning(m_window, tr("RCD导入"), tr("RCD 文件暂存失败，工程数据未变更。"));
        return;
    }
    const QString stableFile = m_pendingRcdImport->filePath();
    // RCD 解析与合成量递归展开可能较慢，在后台一次完成并交给正式导入复用。
    auto *progress = AsyncUtil::createBusyDialog(
        tr("正在读取 RCD 起始点号..."), m_window);
    auto *watcher = new QFutureWatcher<RcdPointTablePreview>(this);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, stableFile, progress, watcher]() {
        progress->close();
        progress->deleteLater();
        const RcdPointTablePreview preview = watcher->result();
        watcher->deleteLater();

        if (!preview.isValid()) {
            const QString error = preview.error.isEmpty()
                ? tr("RCD 文件解析失败。")
                : preview.error;
            updateFileStatus(ProjectManager::FT_RCD, false, error);
            m_pendingRcdImport.reset();
            QMessageBox::warning(m_window, tr("RCD导入"), error);
            return;
        }

        MasterOffsetDialog offsetDialog(m_window);
        offsetDialog.setRcdMode();
        offsetDialog.setPointSummaries(preview.yx, preview.yc, preview.yk, preview.yt);
        const auto savedOffsets = DBManager::instance().loadPointTableImportConfig(
            m_projectContext->projectId(), ProjectManager::FT_RCD);
        offsetDialog.setOffsets(savedOffsets.yxOffset, savedOffsets.ycOffset,
                                savedOffsets.ykOffset, savedOffsets.ytOffset);
        if (offsetDialog.exec() != QDialog::Accepted) {
            m_pendingRcdImport.reset();
            return;
        }

        startRcdImport(stableFile,
                       offsetDialog.yxOffset(),
                       offsetDialog.ycOffset(),
                       offsetDialog.ykOffset(),
                       offsetDialog.ytOffset(),
                       preview.pointTable);
    });
    watcher->setFuture(QtConcurrent::run([stableFile]() {
        return loadRcdPointTablePreview(stableFile);
    }));
}

void ImportController::startRcdImport(
    const QString &filePath, int yxOffset, int ycOffset, int ykOffset, int ytOffset,
    std::shared_ptr<const RcdPointTableData> parsedPointTable)
{
    if (m_rcdImportInProgress)
        return;
    m_rcdImportInProgress = true;

    const int projectId = m_projectContext->projectId();
    const QString projectDir = m_projectContext->projectDir();
    if (projectId <= 0 || projectDir.isEmpty()) {
        m_rcdImportInProgress = false;
        m_rcdImportLastFile.clear();
        updateFileStatus(ProjectManager::FT_RCD, false, tr("工程未打开或工程 ID 无效"));
        QMessageBox::warning(m_window, "RCD导入", "工程未打开或工程 ID 无效，无法导入。");
        return;
    }

    if (!m_pendingRcdImport || !m_pendingRcdImport->registration().isValid()) {
        m_rcdImportInProgress = false;
        m_pendingRcdImport.reset();
        updateFileStatus(ProjectManager::FT_RCD, false, tr("RCD 文件快照无效"));
        QMessageBox::warning(m_window, tr("RCD导入"), tr("RCD 文件快照无效，原数据保持不变。"));
        return;
    }
    m_rcdImportLastFile = m_pendingRcdImport->filePath();
    updateFileStatus(ProjectManager::FT_RCD, true);
    // 使用受管理的文件副本登记；失败撤销登记，预解析快照直接交给 Worker 写库。
    auto h = AsyncUtil::spawnWorker<RcdImportWorker>(m_window, "正在解析 RCD 文件...",
                                                     projectDir, projectId, m_rcdImportLastFile,
                                                     yxOffset, ycOffset, ykOffset, ytOffset,
                                                     std::move(parsedPointTable),
                                                     m_pendingRcdImport->registration());
    connect(h.worker, &RcdImportWorker::finished, this,
            [this, h](bool ok, const QString &err, int saved) {
        onRcdImportFinished(ok, err, saved, h.progress, h.thread);
    });

    h.thread->start();
}

void ImportController::onRcdImportFinished(bool ok, const QString &err, int saved,
                                           QProgressDialog *progress, QThread *thread)
{
    m_rcdImportInProgress = false;
    AsyncUtil::finishWorker(progress, thread);

    if (!ok) {
        m_pendingRcdImport.reset();
        updateFileStatus(ProjectManager::FT_RCD, false, err.isEmpty() ? tr("RCD导入失败") : err);
        QMessageBox::warning(m_window, "RCD导入", err.isEmpty() ? "RCD 导入失败。" : err);
        return;
    }

    m_pendingRcdImport->commit();
    m_projectContext->setRcdFile(m_rcdImportLastFile);
    m_pendingRcdImport.reset();
    updateFileStatus(ProjectManager::FT_RCD, false);

    qCInfo(logImport, "RCD导入完成 saved=%d", saved);
    emit dataImported();
    QMessageBox::information(m_window, "提示", "RCD文件导入成功！");
}

void ImportController::prepareExcelOffsetSelection(const QString &selectedFile)
{
    const int projectId = m_projectContext->projectId();
    const QString projectDir = m_projectContext->projectDir();
    if (projectId <= 0 || projectDir.isEmpty()) {
        updateFileStatus(ProjectManager::FT_POINT, false, tr("工程未打开或工程 ID 无效"));
        return;
    }
    ProjectManager::instance().setProjectDir(projectDir);
    m_pendingExcelImport = std::make_unique<PendingFileImport>();
    if (!m_pendingExcelImport->begin(selectedFile, ProjectManager::FT_POINT)) {
        m_pendingExcelImport.reset();
        updateFileStatus(ProjectManager::FT_POINT, false, tr("主站点表暂存失败"));
        QMessageBox::warning(m_window, tr("主站点表导入"), tr("主站点表暂存失败，工程数据未变更。"));
        return;
    }
    const QString stableFile = m_pendingExcelImport->filePath();
    // Excel 解析可能较慢，先在后台生成起始点号预览，避免阻塞主窗口。
    auto *progress = AsyncUtil::createBusyDialog(
        tr("正在读取主站点表起始点号..."), m_window);
    auto *watcher = new QFutureWatcher<MasterPointTablePreview>(this);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, selectedFile, stableFile, progress, watcher]() {
        progress->close();
        progress->deleteLater();
        const MasterPointTablePreview preview = watcher->result();
        watcher->deleteLater();

        if (!preview.isValid()) {
            const QString error = preview.error.isEmpty()
                ? tr("主站点表解析失败。")
                : preview.error;
            updateFileStatus(ProjectManager::FT_POINT, false, error);
            m_pendingExcelImport.reset();
            QMessageBox::warning(m_window, tr("主站点表导入"), error);
            return;
        }

        MasterOffsetDialog offsetDialog(m_window);
        offsetDialog.setPointSummaries(preview.yx, preview.yc, preview.yk);
        offsetDialog.setImportDetails(preview.recognitionSummary);
        const auto savedOffsets = DBManager::instance().loadPointTableImportConfig(
            m_projectContext->projectId(), ProjectManager::FT_POINT);
        offsetDialog.setOffsets(
            savedOffsets.yxOffset, savedOffsets.ycOffset, savedOffsets.ykOffset);
        if (offsetDialog.exec() != QDialog::Accepted) {
            m_pendingExcelImport.reset();
            return;
        }

        // 路径与卡片只在异步写库成功后提交；解析结果直接交给 Worker 复用。
        startExcelImport(stableFile,
                         offsetDialog.yxOffset(),
                         offsetDialog.ycOffset(),
                         offsetDialog.ykOffset(),
                         preview.pointTable);
        QSettings().setValue(
            QStringLiteral("LastOpenDir"), QFileInfo(selectedFile).absolutePath());
    });
    watcher->setFuture(QtConcurrent::run([stableFile]() {
        return loadMasterPointTablePreview(stableFile);
    }));
}

void ImportController::startExcelImport(
    const QString &copiedFile, int yxOffset, int ycOffset, int ykOffset,
    std::shared_ptr<const XlsxPointTable> parsedPointTable)
{
    if (m_excelImportInProgress)
        return;
    // 即使调用方绕过文件对话框，也只允许受支持的 Excel 工作簿格式。
    if (!isSupportedMasterPointTable(copiedFile)) {
        updateFileStatus(ProjectManager::FT_POINT, false, tr("仅支持 .xlsx 或 .xls 格式"));
        QMessageBox::warning(m_window, tr("主站点表导入"),
                             tr("仅支持 .xlsx 或 .xls 格式的 Excel 工作簿。"));
        return;
    }
    m_excelImportInProgress = true;
    m_excelImportLastFile = copiedFile;

    const int projectId = m_projectContext->projectId();
    const QString projectDir = m_projectContext->projectDir();
    if (projectId <= 0 || projectDir.isEmpty()) {
        m_excelImportInProgress = false;
        m_excelImportLastFile.clear();
        updateFileStatus(ProjectManager::FT_POINT, false, tr("工程未打开或工程 ID 无效"));
        QMessageBox::warning(m_window, "主站点表导入", "工程未打开或工程 ID 无效，无法导入。");
        return;
    }

    if (!m_pendingExcelImport || !m_pendingExcelImport->registration().isValid()) {
        m_excelImportInProgress = false;
        m_pendingExcelImport.reset();
        updateFileStatus(ProjectManager::FT_POINT, false, tr("主站点表文件快照无效"));
        QMessageBox::warning(m_window, tr("主站点表导入"), tr("主站点表文件快照无效，原数据保持不变。"));
        return;
    }
    m_excelImportLastFile = m_pendingExcelImport->filePath();
    updateFileStatus(ProjectManager::FT_POINT, true);

    // 进度框（0~0 忙态，无百分比）；主线程事件循环保持空闲，由工作线程解析/写库
    auto *progress = new QProgressDialog("正在解析主站点表...", QString(), 0, 0, m_window);
    // 解析/写库期间完全模态：禁止操作主窗口其他部分，进度框不可关闭
    progress->setWindowFlags(progress->windowFlags() & ~Qt::WindowCloseButtonHint);
    progress->setWindowModality(Qt::ApplicationModal);
    progress->setCancelButton(nullptr);
    progress->setMinimumDuration(0);
    progress->show();

    // 参照 SCD 导入模式：解析 + 写库 + 重建映射在工作线程执行
    QThread *thread = new QThread(this);
    auto *worker = new ExcelImportWorker(
        projectDir, projectId, m_excelImportLastFile,
        yxOffset, ycOffset, ykOffset, std::move(parsedPointTable),
        m_pendingExcelImport->registration());
    worker->moveToThread(thread);

    connect(thread, &QThread::started, worker, &ExcelImportWorker::process);
    connect(worker, &ExcelImportWorker::progressText, progress, &QProgressDialog::setLabelText);
    connect(worker, &ExcelImportWorker::finished, this,
            [this, progress, thread](bool ok, const QString &err, int saved) {
        onExcelImportFinished(ok, err, saved, progress, thread);
    });

    // 自动释放
    connect(worker, &ExcelImportWorker::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);

    thread->start();
}

void ImportController::onExcelImportFinished(bool ok, const QString &err, int saved,
                                             QProgressDialog *progress, QThread *thread)
{
    m_excelImportInProgress = false;

    if (!ok) {
        m_excelImportLastFile.clear();
        m_pendingExcelImport.reset();
        updateFileStatus(ProjectManager::FT_POINT, false, err.isEmpty() ? tr("主站点表导入失败") : err);
        AsyncUtil::finishWorker(progress, thread);
        QMessageBox::warning(m_window, "主站点表导入",
            err.isEmpty() ? "导入失败。" : err);
        return;
    }

    // 导入成功才更新当前文件，失败或取消时保持旧文件和统计摘要。
    m_pendingExcelImport->commit();
    m_projectContext->setExcelFile(m_excelImportLastFile);
    m_pendingExcelImport.reset();
    updateFileStatus(ProjectManager::FT_POINT, false);
    AsyncUtil::finishWorker(progress, thread);

    qCInfo(logImport, "主站点表导入完成 saved=%d", saved);
    emit dataImported();
    QMessageBox::information(m_window, "提示", "主站点表导入成功！");
}
