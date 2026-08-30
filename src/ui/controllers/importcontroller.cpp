#include "importcontroller.h"
#include "logging/logcategories.h"
#include "filecontentdialog.h"
#include "ui/dialogs/masteroffsetdialog.h"

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "importscddialog.h"
#include "dbmanager.h"
#include "projectmanager.h"
#include "include/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 3, "RcdParser ABI mismatch");
#include "import/scdworker.h"
#include "import/excelimportworker.h"
#include "import/rcdimportworker.h"
#include "import/scdwriteworker.h"
#include "ui/asyncutil.h"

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
#include <QCryptographicHash>
#include <QDebug>

namespace {

/// 主站点表底层使用 QXlsx，只接受 Office Open XML 工作簿。
bool isSupportedMasterPointTable(const QString &filePath)
{
    return QFileInfo(filePath).suffix().compare(QStringLiteral("xlsx"), Qt::CaseInsensitive) == 0;
}

}  // namespace

ImportController::ImportController(Ui::MainWindow *ui, MainWindow *window)
    : ui(ui)
    , m_window(window)
{
}
void ImportController::init()
{
    connect(ui->btn_importExcel, &QPushButton::clicked, this, [=](){
        if (m_window->scdFile().isEmpty()) {
            QMessageBox::warning(m_window, "提示", "请先导入SCD文件！");
            return;
        }
        if (!m_window->excelFile().isEmpty()) {
            auto ret = QMessageBox::question(m_window, "替换文件",
                "主站点表已导入，是否替换？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;
        }
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString selectedFile = QFileDialog::getOpenFileName(
            m_window, tr("选择主站点表文件"), lastDir, tr("Excel 工作簿 (*.xlsx)"));
        if(!QFileInfo(selectedFile).isFile()) {
            // QMessageBox::warning(m_window, "提示", "请选择有效的EXCEL文件！");
            ui->lbl_isimport_excel->setText("未导入EXCEL文件");
            ui->lbl_isimport_excel->setToolTip("");
            return;
        }
        if (!isSupportedMasterPointTable(selectedFile)) {
            QMessageBox::warning(m_window, tr("主站点表导入"),
                                 tr("仅支持 .xlsx 格式；请将 .xls 文件另存为 .xlsx 后再导入。"));
            return;
        }

        // 弹出点号偏移设置小界面
        MasterOffsetDialog offsetDlg(m_window);
        if (offsetDlg.exec() != QDialog::Accepted)
            return;
        const int yxOffset = offsetDlg.yxOffset();
        const int ycOffset = offsetDlg.ycOffset();
        const int ykOffset = offsetDlg.ykOffset();

        // 复制文件到工程目录
        QString copiedFile = selectedFile;
        if (!m_window->projectDir().isEmpty()) {
            ProjectManager &pm = ProjectManager::instance();
            // Project info from ini file
            pm.setProjectDir(m_window->projectDir());
            pm.ensureSubDir("files/point");

            QString destPath;
            int fid = pm.importFile(selectedFile, ProjectManager::FT_POINT,
                                    &destPath);
            if (fid > 0 && !destPath.isEmpty())
                copiedFile = destPath;
        }
        m_window->setExcelFile(copiedFile);
        ui->lbl_isimport_excel->setText("当前已导入");
        ui->lbl_isimport_excel->setToolTip(copiedFile);
        // 解析 Excel 写入 master_point 表，并建立与 RCD 的映射（异步工作线程，避免界面卡顿）
        if (!m_window->projectDir().isEmpty()) {
            if (m_window->projectId() <= 0) {
                QSettings info(m_window->projectDir() + "/project_info.ini", QSettings::IniFormat);
                m_window->setProjectId(DBManager::instance().ensureProject(
                    info.value("Info/name").toString(),
                    info.value("Info/stationName").toString()));
            }
            // 标签在导入结束后由 onExcelImportFinished 按结果更新
            startExcelImport(copiedFile, yxOffset, ycOffset, ykOffset);
        }
        QFileInfo info(selectedFile);
        QSettings().setValue("LastOpenDir", info.absolutePath());
    });
    connect(ui->btn_importCIME, &QPushButton::clicked, this, [=](){
        if (m_window->scdFile().isEmpty()) {
            QMessageBox::warning(m_window, "提示", "请先导入SCD文件！");
            return;
        }
        if (!m_window->cimeFile().isEmpty()) {
            auto ret = QMessageBox::question(m_window, "替换文件",
                "CIME点表已导入，是否替换？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;
        }
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString selectedFile = QFileDialog::getOpenFileName(m_window, tr("选择CIME文件"), lastDir, "CIME点表(*.cime *.CIME)");
        if(!QFileInfo(selectedFile).isFile()){
            // QMessageBox::warning(m_window, "提示", "请选择有效的CIME文件！");
            ui->lbl_isimport_cime->setText("未导入CIME文件");
            ui->lbl_isimport_cime->setToolTip("");
            return;
        }

        // 复制文件到工程目录
        QString copiedFile = selectedFile;
        if (!m_window->projectDir().isEmpty()) {
            ProjectManager &pm = ProjectManager::instance();
            // Project info from ini file
            pm.setProjectDir(m_window->projectDir());
            pm.ensureSubDir("files/cime");

            QString destPath;
            int fid = pm.importFile(selectedFile, ProjectManager::FT_CIME,
                                    &destPath);
            if (fid > 0 && !destPath.isEmpty())
                copiedFile = destPath;
        }
        m_window->setCimeFile(copiedFile);
        ui->lbl_isimport_cime->setText("当前已导入");
        ui->lbl_isimport_cime->setToolTip(copiedFile);

        // 解析 CIME 文件并逐点写入 cime_records（遥信/遥测按类型入库）
        bool parsed = true;
        if (!m_window->projectDir().isEmpty()) {
            QString fileMd5;
            {
                QFile f(copiedFile);
                if (f.open(QIODevice::ReadOnly)) {
                    QCryptographicHash hash(QCryptographicHash::Md5);
                    while (!f.atEnd())
                        hash.addData(f.read(64 * 1024));
                    fileMd5 = hash.result().toHex().toLower();
                }
            }

            CIMEParser cimeParser;
            const PowerComm::Status parseStatus = cimeParser.parseFile(copiedFile);
            if (parseStatus) {
                // 替换导入：先清空旧记录，避免新文件缺失的点残留
                DBManager::instance().deleteCimeRecords();

                const auto &subs = cimeParser.substations();
                int saved = 0;
                for (auto it = subs.constBegin(); it != subs.constEnd(); ++it) {
                    const Substation &sub = it.value();
                    const auto saveList = [&](const QList<FesPoint> &pts, const QString &type) {
                        for (const auto &pt : pts) {
                            int id = DBManager::instance().saveCimeRecord(
                                type, pt.mRID, pt.name, sub.pathName, sub.mRID,
                                QString(), QString(), fileMd5);
                            if (id > 0) saved++;
                        }
                    };
                    saveList(sub.yxPoints, "YX");
                    saveList(sub.ycPoints, "YC");
                }
                qDebug() << "CIME records saved:" << saved << "fileMd5:" << fileMd5;
            } else {
                parsed = false;
                qWarning() << "CIME parse failed:" << parseStatus.error().message;
            }
        }

        if (parsed) {
            QMessageBox::information(m_window, "提示", "CIME文件导入成功！");
            emit dataImported();
        } else {
            QMessageBox::warning(m_window, "CIME导入",
                "CIME文件已复制到工程目录，但解析失败，数据未入库。\n可到「静态校验」页查看详细错误。");
        }
        QFileInfo info(selectedFile);
        QSettings().setValue("LastOpenDir", info.absolutePath());
    });

    connect(ui->btn_importSCD, &QPushButton::clicked, this, [=](){
        // 必须已打开工程才能导入SCD
        if (m_window->projectDir().isEmpty()) {
            QMessageBox::information(m_window, "提示", "请先通过「项目管理」新建或打开一个工程。");
            return;
        }
        if (!m_window->scdFile().isEmpty()) {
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

        // 此处不做任何提交（不复制、不写库、不更新界面状态）。
        // 文件复制、版本化入库、IED 数据重建全部推迟到「解析成功且用户确认选择IED」之后
        // （见 onScdImportFinished 提交阶段），保证解析失败或用户中途取消时不产生任何残留，
        // 旧数据与旧版本状态原样保留。
        startScdImport(scdFileToParse);
    });

    connect(ui->btn_importRCD, &QPushButton::clicked, this, [=](){
        if (m_window->scdFile().isEmpty()) {
            QMessageBox::warning(m_window, "提示", "请先导入SCD文件！");
            return;
        }
        if (!m_window->rcdFile().isEmpty()) {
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
            QMessageBox::warning(m_window, "提示", "选择的文件不是规范的RCD文件！");
            return;
        }

        QSettings().setValue("LastOpenDir", QFileInfo(selectedFile).absolutePath());

        // 不做任何提交（不复制、不登记、不改状态）：文件复制、版本化入库、
        // 标签更新全部推迟到解析成功（见 onRcdImportFinished 提交阶段），
        // 解析失败时旧数据与旧版本状态原样保留
        if (!m_window->projectDir().isEmpty()) {
            if (m_window->projectId() <= 0) {
                QSettings info(m_window->projectDir() + "/project_info.ini", QSettings::IniFormat);
                m_window->setProjectId(DBManager::instance().ensureProject(
                    info.value("Info/name").toString(),
                    info.value("Info/stationName").toString()));
            }
            if (m_window->projectId() <= 0) {
                QMessageBox::warning(m_window, "RCD导入", "工程ID无效，无法导入。");
                return;
            }
            m_rcdImportLastFile = selectedFile;
            startRcdImport(selectedFile);
        } else {
            ui->lbl_isimport_rcd->setText("未导入RCD文件");
            ui->lbl_isimport_rcd->setToolTip("");
        }
    });

    // 查看解析结果弹窗（替代外部打开原始文件）
    const auto openContent = [this](FileContentMode mode) {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::information(m_window, "查看文件内容", "请先打开工程！");
            return;
        }
        FileContentDialog dlg(mode, m_window);
        dlg.exec();
    };
    connect(ui->btn_viewSCD,  &QPushButton::clicked, this,
            [openContent]() { openContent(FileContentMode::Scd); });
    connect(ui->btn_viewRCD,  &QPushButton::clicked, this,
            [openContent]() { openContent(FileContentMode::Rcd); });
    connect(ui->btn_viewExcel, &QPushButton::clicked, this,
            [openContent]() { openContent(FileContentMode::Master); });
    connect(ui->btn_viewCIME, &QPushButton::clicked, this,
            [openContent]() { openContent(FileContentMode::Cime); });
}

void ImportController::startScdImport(const QString &filePath)
{
    qDebug() << "=== startScdImport called, filePath:" << filePath
             << "projectDir=" << m_window->projectDir();

    // 并发保护：已有导入进行中，跳过
    if (m_scdImportInProgress) {
        qDebug() << "=== SCD import already in progress, skip:" << filePath;
        return;
    }

    // 检查文件是否存在
    if (!QFile::exists(filePath)) {
        qWarning() << "SCD file does not exist:" << filePath;
        QMessageBox::warning(m_window, "SCD导入", "SCD文件不存在：" + filePath);
        return;
    }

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
    ScdWorker *worker = new ScdWorker(filePath);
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
        onScdImportFinished(ok, err, filePath, progress, thread);
    });

    // 自动释放
    connect(worker, &ScdWorker::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);

    m_scdImportInProgress = true;
    thread->start();
    qDebug() << "=== startScdImport: thread started";
}

void ImportController::onScdImportFinished(bool ok, const QString &err,
                                      const QString &filePath,
                                      QProgressDialog *progress, QThread *thread)
{
    m_scdImportInProgress = false;
    qDebug() << "=== onScdImportFinished called, ok:" << ok << "err:" << err;

    if (!ok) {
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
    // 本函数尚未做任何提交（无复制、无库表变更、无界面状态改动），
    // 旧数据与旧版本状态原样保留，退出即可
    if (selectedIedNames.isEmpty()) {
        m_parsedIedData.clear();
        AsyncUtil::finishWorker(progress, thread);
        cleanupScdImport();
        qCInfo(logImport, "SCD导入取消：未选择任何IED");
        return;
    }

    // ===== 提交阶段：解析成功且用户已确认选择，开始落地 =====

    // 确保 project ID 已初始化（写库前置条件）
    if (m_window->projectId() <= 0 && !m_window->projectDir().isEmpty()) {
        QSettings projInfo(m_window->projectDir() + "/project_info.ini", QSettings::IniFormat);
        m_window->setProjectId(DBManager::instance().ensureProject(
            projInfo.value("Info/name").toString(),
            projInfo.value("Info/stationName").toString()));
    }
    if (m_window->projectId() <= 0) {
        qWarning() << "Cannot import SCD: no valid project ID";
        QMessageBox::warning(m_window, "SCD导入", "工程ID无效，SCD导入中止，工程数据未变更。");
        m_parsedIedData.clear();
        AsyncUtil::finishWorker(progress, thread);
        cleanupScdImport();
        return;
    }

    // 版本化入库：经 ProjectManager 复制到 files/scd/N 并登记 project_file 新版本。
    // 新行 is_current=1，旧版本行保留，供「文件比对」页跨版本对比。
    // 特例：源文件已是当前登记的 SCD（如工程打开时的自动补导/同文件重导）时
    // 不再复制建新版本，直接复用现有行，避免同一文件每次打开都新增版本目录
    QString destPath;
    // 记录补偿信息：本次提交前登记的 SCD 版本（写库失败时恢复 UI 用）
    m_scdImportPreviousFile = m_window->scdFile();
    if (filePath != m_window->scdFile()) {
        ProjectManager &pm = ProjectManager::instance();
        pm.setProjectDir(m_window->projectDir());
        const int fileId = pm.importFile(filePath, ProjectManager::FT_SCD, &destPath);
        if (fileId <= 0 || destPath.isEmpty()) {
            QMessageBox::warning(m_window, "SCD导入", "SCD文件入库失败，工程数据未变更。");
            m_parsedIedData.clear();
            AsyncUtil::finishWorker(progress, thread);
            cleanupScdImport();
            return;
        }
        // 新登记了版本：写库失败时需要撤销该版本登记与磁盘副本
        m_scdImportRegisteredFile = destPath;
    } else {
        destPath = filePath;
        // 同文件复用既有版本：写库失败无需撤销登记（版本行未变）
        m_scdImportRegisteredFile.clear();
    }

    // 回填 SCD 版本/谱系信息（Edition/Header 版本/生成工具）到新版本行
    DBManager::instance().updateProjectFileScdVersion(
        destPath, m_importedScdEdition, m_importedScdHeaderVersion,
        m_importedScdHeaderRevision, m_importedScdToolId);

    // 更新界面与内存状态（此时才提交，失败/取消路径不会产生残留）
    m_window->setScdFile(destPath);
    ui->lbl_isimport_scd->setText("当前已导入");
    ui->lbl_isimport_scd->setToolTip(destPath);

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
    // 写库失败补偿信息在写库线程结束后自行清理；此处兜底
    m_scdImportPreviousFile.clear();
    m_scdImportRegisteredFile.clear();
}

// ====================================================================
// SCD 写库 / 重建映射（异步工作线程，参照 Excel 导入模式）
// ====================================================================

void ImportController::startScdWriteBack(const QVector<IEDInfo> &selectedIeds)
{
    const int projectId = m_window->projectId();
    const QString projectDir = m_window->projectDir();
    if (projectId <= 0 || projectDir.isEmpty()) {
        QMessageBox::warning(m_window, "SCD导入", "工程未打开或工程 ID 无效，无法写库。");
        emit scdImportFinished(false);
        return;
    }

    // 写库 + 重建映射在工作线程执行（参照 ExcelImportWorker 模式）
    auto h = AsyncUtil::spawnWorker<ScdWriteWorker>(m_window, "正在写入 IED 数据...",
                                                    projectDir, projectId, selectedIeds);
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
        // 写库失败：撤销本次提交（新版本行 + 磁盘副本），恢复上一登记版本与界面状态。
        // 旧 IED/点位/映射数据已被写库事务回滚保留，与上一版本状态一致
        compensateScdVersionRegistration();
        m_scdImportRegisteredFile.clear();
        m_scdImportPreviousFile.clear();
        QMessageBox::warning(m_window, "SCD导入",
            err.isEmpty() ? "SCD 数据写库失败，已撤销本次导入，工程数据保持不变。"
                          : err);
        emit scdImportFinished(false);
        return;
    }

    // 写库成功：本次登记的版本即为当前版本，无需补偿，清理暂存的补偿信息
    m_scdImportRegisteredFile.clear();
    m_scdImportPreviousFile.clear();

    // 通知主窗口刷新 61850 模拟点表与第三页 61850 通道配置
    qCInfo(logImport, "SCD导入完成 写库IED=%d", saved);
    emit scdImportFinished(true);
    emit dataImported();
}

void ImportController::compensateScdVersionRegistration()
{
    const QString registered = m_scdImportRegisteredFile;
    const QString previous   = m_scdImportPreviousFile;
    if (registered.isEmpty())
        return;

    // 1. 撤销本次登记：删除 project_file 版本行与磁盘副本
    auto &db = DBManager::instance();
    if (!db.deleteProjectFile(ProjectManager::FT_SCD, registered))
        qWarning() << "Failed to remove SCD version row:" << registered;
    if (!QFile::remove(registered))
        qWarning() << "Failed to remove SCD file copy:" << registered;

    // 2. 恢复上一登记版本为 current（首次导入无上一版本时仅清除 current）
    if (!previous.isEmpty()) {
        bool restored = false;
        const auto files = db.getProjectFiles(ProjectManager::FT_SCD);
        for (const auto &f : files) {
            if (f["file_path"].toString() == previous) {
                restored = db.setProjectFileCurrent(ProjectManager::FT_SCD, f["id"].toInt());
                break;
            }
        }
        if (!restored)
            db.setProjectFileCurrent(ProjectManager::FT_SCD, 0);
    } else {
        db.setProjectFileCurrent(ProjectManager::FT_SCD, 0);
    }

    // 3. 恢复界面状态：上一版本路径与标签
    m_window->setScdFile(previous);
    if (previous.isEmpty()) {
        ui->lbl_isimport_scd->setText("未导入");
        ui->lbl_isimport_scd->setToolTip("");
    } else {
        ui->lbl_isimport_scd->setText("当前已导入");
        ui->lbl_isimport_scd->setToolTip(previous);
    }
}

// ====================================================================
// RCD / 主站点表导入（异步工作线程，参照 Excel 导入模式）
// ====================================================================

void ImportController::startRcdImport(const QString &filePath)
{
    if (m_rcdImportInProgress)
        return;
    m_rcdImportInProgress = true;

    const int projectId = m_window->projectId();
    const QString projectDir = m_window->projectDir();
    if (projectId <= 0 || projectDir.isEmpty()) {
        m_rcdImportInProgress = false;
        m_rcdImportLastFile.clear();
        ui->lbl_isimport_rcd->setText("未导入RCD文件");
        ui->lbl_isimport_rcd->setToolTip("");
        QMessageBox::warning(m_window, "RCD导入", "工程未打开或工程 ID 无效，无法导入。");
        return;
    }

    // 解析 + 写库 + 重建映射在工作线程执行（参照 ExcelImportWorker 模式）
    auto h = AsyncUtil::spawnWorker<RcdImportWorker>(m_window, "正在解析 RCD 文件...",
                                                     projectDir, projectId, filePath);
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
        // 未做任何提交（无复制、无文件登记、无状态改动），旧数据原样保留。
        // 已登记的 RCD 文件状态不变，按现有登记内容恢复标签
        if (m_window->rcdFile().isEmpty()) {
            ui->lbl_isimport_rcd->setText("未导入RCD文件");
            ui->lbl_isimport_rcd->setToolTip("");
        }
        QMessageBox::warning(m_window, "RCD导入",
            err.isEmpty() ? "RCD 导入失败。" : err);
        return;
    }

    // ===== 提交阶段：解析成功，版本化登记 RCD 文件 =====
    // 经 ProjectManager 复制到 files/rcd/N 并登记 project_file 新版本。
    // 源文件已是当前登记的 RCD（同文件重导）时直接复用，不再新增版本
    QString destPath;
    if (m_rcdImportLastFile != m_window->rcdFile()) {
        ProjectManager &pm = ProjectManager::instance();
        pm.setProjectDir(m_window->projectDir());
        const int fileId = pm.importFile(m_rcdImportLastFile, ProjectManager::FT_RCD, &destPath);
        if (fileId <= 0 || destPath.isEmpty()) {
            // 登记失败：数据已由工作线程写入并提交，此处清除本次写入，
            // 避免"有数据无版本行"的残留（与 SCD 写库失败撤销登记的保证一致）。
            // 上一版本行仍为 current（importFile 失败不会改动），无需恢复
            auto &db = DBManager::instance();
            db.deleteRcdPoints(m_window->projectId());
            db.deletePointMappings(m_window->projectId());
            m_rcdImportLastFile.clear();
            if (m_window->rcdFile().isEmpty()) {
                ui->lbl_isimport_rcd->setText("未导入RCD文件");
                ui->lbl_isimport_rcd->setToolTip("");
            }
            QMessageBox::warning(m_window, "RCD导入",
                "RCD文件入库失败，本次导入的数据已清除，请重新导入。");
            return;
        }
    } else {
        destPath = m_rcdImportLastFile;
    }

    // 更新界面与内存状态（此时才提交，失败路径不会产生残留）
    m_window->setRcdFile(destPath);
    m_rcdImportLastFile = destPath;
    ui->lbl_isimport_rcd->setText("当前已导入");
    ui->lbl_isimport_rcd->setToolTip(destPath);

    qCInfo(logImport, "RCD导入完成 saved=%d", saved);
    emit dataImported();
    QMessageBox::information(m_window, "提示", "RCD文件导入成功！");
}

void ImportController::startExcelImport(const QString &copiedFile, int yxOffset, int ycOffset, int ykOffset)
{
    if (m_excelImportInProgress)
        return;
    // 即使调用方绕过文件对话框，也不允许把旧版 .xls 交给 QXlsx 解析器。
    if (!isSupportedMasterPointTable(copiedFile)) {
        QMessageBox::warning(m_window, tr("主站点表导入"),
                             tr("仅支持 .xlsx 格式；请将 .xls 文件另存为 .xlsx 后再导入。"));
        return;
    }
    m_excelImportInProgress = true;
    m_excelImportLastFile = copiedFile;

    const int projectId = m_window->projectId();
    const QString projectDir = m_window->projectDir();
    if (projectId <= 0 || projectDir.isEmpty()) {
        m_excelImportInProgress = false;
        m_excelImportLastFile.clear();
        ui->lbl_isimport_excel->setText("未导入EXCEL文件");
        ui->lbl_isimport_excel->setToolTip("");
        QMessageBox::warning(m_window, "主站点表导入", "工程未打开或工程 ID 无效，无法导入。");
        return;
    }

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
    auto *worker = new ExcelImportWorker(projectDir, projectId, copiedFile, yxOffset, ycOffset, ykOffset);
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
        ui->lbl_isimport_excel->setText("未导入EXCEL文件");
        ui->lbl_isimport_excel->setToolTip("");
        AsyncUtil::finishWorker(progress, thread);
        QMessageBox::warning(m_window, "主站点表导入",
            err.isEmpty() ? "导入失败。" : err);
        return;
    }

    // 导入成功：更新标签，通知主窗口刷新
    ui->lbl_isimport_excel->setText("当前已导入");
    ui->lbl_isimport_excel->setToolTip(m_excelImportLastFile);
    AsyncUtil::finishWorker(progress, thread);

    qCInfo(logImport, "主站点表导入完成 saved=%d", saved);
    emit dataImported();
    QMessageBox::information(m_window, "提示", "主站点表导入成功！");
}
