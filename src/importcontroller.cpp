#include "importcontroller.h"
#include "logging/logcategories.h"
#include "filecontentdialog.h"

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "page_importscd.h"
#include "dbmanager.h"
#include "projectmanager.h"
#include "xlsxparser.h"
#include "rcdparser.h"
#include "cimeparser.h"
#include "scdworker.h"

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
        QString selectedFile = QFileDialog::getOpenFileName(m_window, tr("选择EXCEL文件"), lastDir, "EXCEL文件(*.xlsx *.XLSX *.xls *.XLS)");
        if(!QFileInfo(selectedFile).isFile()) {
            // QMessageBox::warning(m_window, "提示", "请选择有效的EXCEL文件！");
            ui->lbl_isimport_excel->setText("未导入EXCEL文件");
            ui->lbl_isimport_excel->setToolTip("");
            return;
        }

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
        // 解析 Excel 写入 master_point 表，并建立与 RCD 的映射（带进度框，避免界面卡顿）
        if (!m_window->projectDir().isEmpty()) {
            if (m_window->projectId() <= 0) {
                QSettings info(m_window->projectDir() + "/project_info.ini", QSettings::IniFormat);
                m_window->setProjectId(DBManager::instance().ensureProject(
                    info.value("Info/name").toString(),
                    info.value("Info/stationName").toString()));
            }
            const bool ok = runExcelImport(copiedFile);
            ui->lbl_isimport_excel->setText(ok ? "当前已导入" : "未导入EXCEL文件");
            ui->lbl_isimport_excel->setToolTip(ok ? copiedFile : "");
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
            QString parseErr;
            if (cimeParser.parseFile(copiedFile, &parseErr)) {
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
                qWarning() << "CIME parse failed:" << parseErr;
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
                "SCD文件已导入，重新导入将清除已有IED数据。\n是否继续？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;
        }

        QString scdFileToParse;
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        scdFileToParse = QFileDialog::getOpenFileName(m_window, tr("选择SCD文件"), lastDir, "SCD文件(*.scd *.SCD)");
        if (!QFileInfo(scdFileToParse).isFile())
            return;

        // 复制 SCD 文件到工程目录
        QString destDir = m_window->projectDir() + "/files/scd/1";
        QDir().mkpath(destDir);
        QString destFile = destDir + "/" + QFileInfo(scdFileToParse).fileName();
        if (QFile::exists(destFile))
            QFile::remove(destFile);
        if (!QFile::copy(scdFileToParse, destFile)) {
            QMessageBox::warning(m_window, "错误", "无法复制SCD文件到工程目录");
            return;
        }

        // 清除旧 IED/Point 数据
        if (DBManager::instance().hasIEDs()) {
            auto ret = QMessageBox::question(m_window, "替换SCD",
                "将替换当前工程的SCD文件并重新导入，已有IED数据将被清除。\n是否继续？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;
            DBManager::instance().clearAllProjectData();
        }

        // 记录到 project_file 表
        DBManager::instance().saveProjectFile(
            1 /* SCD */, "1.0",
            QFileInfo(destFile).fileName(), destFile);

        m_window->setScdFile(destFile);
        QSettings().setValue("LastOpenDir", QFileInfo(scdFileToParse).absolutePath());

        // 触发解析
        startScdImport(destFile);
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
        if(!QFileInfo(selectedFile).isFile()){
            // QMessageBox::warning(m_window, "提示", "请选择有效的RCD文件！");
            ui->lbl_isimport_rcd->setText("未导入RCD文件");
            ui->lbl_isimport_rcd->setToolTip("");
            return;
        }

        if (!RcdParser::isValidFile(selectedFile)) {
            QMessageBox::warning(m_window, "提示", "选择的文件不是规范的RCD文件！");
            return;
        }

        // 复制文件到工程目录
        QString copiedFile = selectedFile;
        if (!m_window->projectDir().isEmpty()) {
            ProjectManager &pm = ProjectManager::instance();
            // Project info from ini file
            pm.setProjectDir(m_window->projectDir());
            pm.ensureSubDir("files/rcd");

            QString destPath;
            int fid = pm.importFile(selectedFile, ProjectManager::FT_RCD,
                                    &destPath);
            if (fid > 0 && !destPath.isEmpty())
                copiedFile = destPath;
        }
        m_window->setRcdFile(copiedFile);

        // 解析 RCD 文件，写入 rcd_point 表（带进度框，避免界面卡顿）
        bool importOk = true;
        if (!m_window->projectDir().isEmpty()) {
            if (m_window->projectId() <= 0) {
                QSettings info(m_window->projectDir() + "/project_info.ini", QSettings::IniFormat);
                m_window->setProjectId(DBManager::instance().ensureProject(
                    info.value("Info/name").toString(),
                    info.value("Info/stationName").toString()));
            }
            importOk = runRcdImport(copiedFile);
        }

        ui->lbl_isimport_rcd->setText(importOk ? "当前已导入" : "未导入RCD文件");
        ui->lbl_isimport_rcd->setToolTip(importOk ? copiedFile : "");
        QFileInfo info(selectedFile);
        QSettings().setValue("LastOpenDir", info.absolutePath());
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
        registered = true;
    }

    // 清空上一次导入过程中暂存的数据
    m_importedIedItems.clear();
    m_importedSubstationDesc.clear();
    m_importedManufacturers.clear();
    m_parsedIedData.clear();
    m_importedValidationItems.clear();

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

    // 暂存 IED 树节点
    connect(worker, &ScdWorker::appendIED, this, [=](QStandardItem *item) {
        m_importedIedItems.append(item);
    });
    // 厂站名（仅新建工程时使用 SCD 中的站名，已有工程保持项目名不变）
    connect(worker, &ScdWorker::sendSubstationName, this, [=](const QString &name) {
        if (m_window->projectDir().isEmpty()) {
            ui->lbl_substation->setText(name);
        }
    });
    // 工程元数据
    connect(worker, &ScdWorker::substationReady, this, [=](const QString &name, const QString &desc) {
        Q_UNUSED(name);
        m_importedSubstationDesc = desc;
    });
    connect(worker, &ScdWorker::iedManufacturers, this, [=](const QStringList &manufacturers) {
        m_importedManufacturers = manufacturers;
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
        progress->close();
        QMessageBox::warning(m_window, "SCD导入失败", err.isEmpty() ? "SCD解析失败，请检查文件格式" : err);
        cleanupScdImport();
        thread->quit();
        return;
    }

    // 更新进度：正在保存数据
    progress->setLabelText("正在保存工程元数据...");
    QApplication::processEvents();

    ui->lbl_isimport_scd->setText("当前已导入");
    ui->lbl_isimport_scd->setToolTip(filePath);

    // 显示校验结果（只弹错误/警告，不阻塞流程）
    if (!m_importedValidationItems.isEmpty()) {
        int errors = 0, warnings = 0;
        for (const auto &v : qAsConst(m_importedValidationItems)) {
            if (v.severity == ScdValidationItem::Error)   errors++;
            else if (v.severity == ScdValidationItem::Warning) warnings++;
        }
        if (errors > 0 || warnings > 0) {
            QString msg;
            if (errors > 0) msg += QString("❌ %1 个错误\n").arg(errors);
            if (warnings > 0) msg += QString("⚠️ %1 个警告\n").arg(warnings);
            QMessageBox::information(m_window, "SCD 校验结果", msg);
        }
    }

    QFileInfo info(filePath);
    QSettings().setValue("LastOpenDir", info.absolutePath());

    // 弹出 IED 选择界面
    QSet<QString> selectedIedNames;
    if (!m_importedIedItems.isEmpty()) {
        Page_ImportSCD dlg(m_importedIedItems, m_window);
        if (dlg.exec() == QDialog::Accepted) {
            QList<QStandardItem*> selected = dlg.selectedItems();
            QSet<QStandardItem*> selectedSet(selected.begin(), selected.end());

            for (QStandardItem *item : selected) {
                if (item) {
                    selectedIedNames.insert(item->text());
                }
            }
            for (QStandardItem *item : qAsConst(m_importedIedItems)) {
                if (item && !selectedSet.contains(item))
                    delete item;
            }
        } else {
            for (QStandardItem *item : qAsConst(m_importedIedItems))
                delete item;
        }
        m_importedIedItems.clear();
    }

    // 将选中的 IED 及点位写入数据库（无 projectId，因为每个 DB 属于单一工程）
    if (!selectedIedNames.isEmpty()) {
        qDebug() << "=== DB write: selectedIedNames.size=" << selectedIedNames.size()
                 << "m_parsedIedData.size=" << m_parsedIedData.size();

        // 确保 project ID 已初始化
        if (m_window->projectId() <= 0 && !m_window->projectDir().isEmpty()) {
            QSettings info(m_window->projectDir() + "/project_info.ini", QSettings::IniFormat);
            m_window->setProjectId(DBManager::instance().ensureProject(
                info.value("Info/name").toString(),
                info.value("Info/stationName").toString()));
        }
        if (m_window->projectId() <= 0) {
            qWarning() << "Cannot save SCD points: no valid project ID";
            progress->close();
            thread->quit();
            return;
        }

        progress->setLabelText(QString("正在写入 IED 数据（共 %1 个 IED）...")
                               .arg(selectedIedNames.size()));
        progress->setMaximum(selectedIedNames.size());
        progress->setValue(0);
        QApplication::processEvents();

        int iedIndex = 0;
        int savedCount = 0;

        // 批量写入，用显式事务加速
        QSqlDatabase::database("project_conn").transaction();

        for (const IEDInfo &ied : qAsConst(m_parsedIedData)) {
            if (!selectedIedNames.contains(ied.name))
                continue;

            progress->setLabelText(QString("正在写入 %1 ...").arg(ied.name));
            progress->setValue(++iedIndex);
            QApplication::processEvents();

            QString apName, apIp, apSubnet, apGateway, apIpB, apSubnetB, apGatewayB;
            if (!ied.accessPoints.isEmpty()) {
                const AccessPointInfo &ap = ied.accessPoints.first();
                apName     = ap.name;
                apIp       = ap.ip;
                apSubnet   = ap.subnet;
                apGateway  = ap.gateway;
                apIpB      = ap.ipB;
                apSubnetB  = ap.subnetB;
                apGatewayB = ap.gatewayB;
            }

            int iedId = DBManager::instance().saveIED(
                ied.name, ied.manufacturer,
                ied.desc, apName, apIp,
                apSubnet, apGateway, apIpB, apSubnetB, apGatewayB);
            if (iedId < 0) {
                qWarning() << "Failed to save IED:" << ied.name;
                continue;
            }

            for (const Point &pt : ied.points) {
                int pointType = 0;
                if (pt.fc == "ST")       pointType = 1;
                else if (pt.fc == "MX")  pointType = 2;
                else if (pt.fc == "CO")  pointType = 3;
                else if (pt.fc == "SP")  pointType = 4;

                DBManager::instance().saveScdPoint(
                    m_window->projectId(), iedId,
                    pt.doName, pt.desc, pointType, pt.fc,
                    pt.ldInst, pt.lnClass, pt.lnInst,
                    pt.doName, pt.daName, pt.reference,
                    ied.name);
            }
            qDebug() << "Saved IED:" << ied.name
                     << "points:" << ied.points.size();
            savedCount++;
        }

        QSqlDatabase::database("project_conn").commit();

        qDebug() << "=== DB write finished: savedCount=" << savedCount;
        m_parsedIedData.clear();
    }

    // 重建点映射：重导 SCD 时 clearAllProjectData 已清空 point_mapping，
    // 必须在会话内立即重建，否则 104 点表 IED 列与映射表为空直到重开工程
    if (!selectedIedNames.isEmpty() && m_window->projectId() > 0) {
        const auto scdPoints  = DBManager::instance().loadAllScdPoints();
        const auto rcdPoints  = DBManager::instance().loadAllRcdPoints();
        const auto masterAll  = DBManager::instance().loadAllMasterPoints();

        if (!rcdPoints.isEmpty())
            DBManager::instance().buildRcdToScdMapping(m_window->projectId(), scdPoints, rcdPoints);

        QVector<MasterPointRecord> projectMaster;
        for (const auto &mp : masterAll) {
            if (mp.projectId == m_window->projectId())
                projectMaster.append(mp);
        }
        if (!projectMaster.isEmpty() && !rcdPoints.isEmpty())
            DBManager::instance().buildMasterToRcdMapping(m_window->projectId(), projectMaster, rcdPoints);

        qDebug() << "=== SCD import: point mappings rebuilt";
    }

    progress->setLabelText("更新界面...");
    QApplication::processEvents();

    qDebug() << "=== onScdImportFinished: selectedIeds=" << selectedIedNames.size()
             << "parsedIeds=" << m_parsedIedData.size();

    progress->close();
    thread->quit();

    // 通知主窗口刷新 61850 模拟点表与第三页 61850 通道配置
    qCInfo(logImport, "SCD导入完成 IED=%d", m_parsedIedData.size());
    emit scdImportFinished(true);
    emit dataImported();
    qDebug() << "=== SCD import finished, ok:" << ok;
}

void ImportController::cleanupScdImport()
{
    if (!m_importedIedItems.isEmpty()) {
        for (QStandardItem *item : qAsConst(m_importedIedItems))
            delete item;
        m_importedIedItems.clear();
    }
    m_importedSubstationDesc.clear();
    m_importedManufacturers.clear();
    m_parsedIedData.clear();
    m_importedValidationItems.clear();
}

// ====================================================================
// RCD / 主站点表导入（带进度框，分阶段刷新界面，避免导入期间整个工具卡顿）
// ====================================================================

bool ImportController::runRcdImport(const QString &copiedFile)
{
    if (m_rcdImportInProgress)
        return false;
    m_rcdImportInProgress = true;

    const int projectId = m_window->projectId();
    if (projectId <= 0) {
        m_rcdImportInProgress = false;
        QMessageBox::warning(m_window, "RCD导入", "工程未打开或工程 ID 无效，无法导入。");
        return false;
    }

    // 进度框（无取消按钮；主窗口被模态遮挡，事件循环由 processEvents 手动刷新）
    QProgressDialog progress("正在解析 RCD 文件...", QString(), 0, 0, m_window);
    // 解析/写库期间完全模态：禁止操作主窗口其他部分，进度框不可关闭
    progress.setWindowFlags(progress.windowFlags() & ~Qt::WindowCloseButtonHint);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setCancelButton(nullptr);
    progress.setMinimumDuration(0);
    progress.show();
    QApplication::processEvents();

    auto &db = DBManager::instance();

    // 1. 解析
    RcdParser rcdParser;
    if (!rcdParser.parse(copiedFile)) {
        progress.close();
        m_rcdImportInProgress = false;
        QMessageBox::warning(m_window, "RCD导入",
            "RCD 文件解析失败，数据未入库。\n可到「静态校验」页查看详细错误。");
        return false;
    }

    // 2. 写库：清空旧数据 + 批量插入（显式事务，避免逐条提交导致卡顿）
    const int totalPoints = rcdParser.yxList().size() + rcdParser.ycList().size();
    progress.setMaximum(qMax(totalPoints, 1));
    progress.setValue(0);
    progress.setLabelText(QString("正在保存 RCD 点表（共 %1 点）...").arg(totalPoints));
    QApplication::processEvents();

    int saved = 0;
    const auto tick = [&]() {
        if ((++saved % 200) == 0 || saved == totalPoints) {
            progress.setValue(saved);
            QApplication::processEvents();
        }
    };

    QSqlDatabase::database("project_conn").transaction();
    db.deletePointMappings(projectId);
    db.deleteRcdPoints(projectId);
    for (const YXInfo &yx : rcdParser.yxList()) {
        db.saveRcdPoint(projectId, yx.yxNo, 1, yx.des, yx.des, yx.alias,
                        yx.reference, yx.negative.toInt(), yx.timeTag, yx.priv);
        tick();
    }
    for (const YCInfo &yc : rcdParser.ycList()) {
        db.saveRcdPoint(projectId, yc.ycNo, 2, yc.des, yc.des, yc.alias,
                        yc.reference, 0, yc.timeTag, yc.priv);
        tick();
    }
    QSqlDatabase::database("project_conn").commit();

    // 3. 重建映射（带进度回调，名称匹配等重活也能刷新界面）
    const auto progressCb = [&](int done, int total) {
        if (total <= 0) return;
        progress.setValue(done);
        if ((done % 200) == 0 || done == total)
            QApplication::processEvents();
    };

    const auto scdPoints = db.loadAllScdPoints();
    const auto rcdSaved  = db.loadAllRcdPoints();
    int mapped = 0;
    if (!rcdSaved.isEmpty() && !scdPoints.isEmpty()) {
        progress.setLabelText("正在重建 RCD→SCD 映射...");
        progress.setMaximum(rcdSaved.size());
        progress.setValue(0);
        QApplication::processEvents();
        QSqlDatabase::database("project_conn").transaction();
        mapped = db.buildRcdToScdMapping(projectId, scdPoints, rcdSaved, progressCb);
        QSqlDatabase::database("project_conn").commit();
    }

    // 重建 Master→RCD：deletePointMappings 已清掉 Excel 导入建立的映射，
    // 必须在会话内立即重建，否则主站↔RCD 关联丢失直到重开工程
    const auto masterAll = db.loadAllMasterPoints();
    QVector<MasterPointRecord> projectMaster;
    for (const auto &mp : masterAll)
        if (mp.projectId == projectId)
            projectMaster.append(mp);
    if (!projectMaster.isEmpty() && !rcdSaved.isEmpty()) {
        progress.setLabelText("正在重建 主站→RCD 映射...");
        progress.setMaximum(projectMaster.size());
        progress.setValue(0);
        QApplication::processEvents();
        QSqlDatabase::database("project_conn").transaction();
        db.buildMasterToRcdMapping(projectId, projectMaster, rcdSaved, progressCb);
        QSqlDatabase::database("project_conn").commit();
    }

    // 遥控/遥调直连映射：deletePointMappings 同样清掉了主站↔SCD 遥控点映射，须一并重建
    const auto scdAll = db.loadAllScdPoints();
    if (!projectMaster.isEmpty() && !scdAll.isEmpty()) {
        progress.setLabelText("正在匹配遥控/遥调点（名称相似度）...");
        progress.setMaximum(projectMaster.size());
        progress.setValue(0);
        QApplication::processEvents();
        QSqlDatabase::database("project_conn").transaction();
        db.buildControlMappings(projectId, projectMaster, scdAll, progressCb);
        QSqlDatabase::database("project_conn").commit();
    }

    qDebug() << "RCD import done: saved=" << saved << "mapped=" << mapped;
    progress.close();
    m_rcdImportInProgress = false;

    QMessageBox::information(m_window, "提示", "RCD文件导入成功！");
    emit dataImported();
    return true;
}

bool ImportController::runExcelImport(const QString &copiedFile)
{
    if (m_excelImportInProgress)
        return false;
    m_excelImportInProgress = true;

    const int projectId = m_window->projectId();
    if (projectId <= 0) {
        m_excelImportInProgress = false;
        QMessageBox::warning(m_window, "主站点表导入", "工程未打开或工程 ID 无效，无法导入。");
        return false;
    }

    QProgressDialog progress("正在解析主站点表...", QString(), 0, 0, m_window);
    // 解析/写库期间完全模态：禁止操作主窗口其他部分，进度框不可关闭
    progress.setWindowFlags(progress.windowFlags() & ~Qt::WindowCloseButtonHint);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setCancelButton(nullptr);
    progress.setMinimumDuration(0);
    progress.show();
    QApplication::processEvents();

    auto &db = DBManager::instance();

    // 1. 解析（一次打开工作簿，依次解析遥信/遥测/遥控三张表，避免重复解压）
    QList<XlsxPointEx> yxList, ycList, ykList;
    progress.setLabelText("正在解析遥信/遥测/遥控表...");
    QApplication::processEvents();
    // 解析期间按表回调刷新界面：进度条持续前进，避免大表解析时界面卡死
    const auto parseTick = [&](int done, int total) {
        if (total > 0) {
            progress.setMaximum(total);
            progress.setValue(done);
        }
        QApplication::processEvents();
    };
    if (!XlsxParser::parseAll(copiedFile, &yxList, &ycList, &ykList, parseTick)) {
        progress.close();
        m_excelImportInProgress = false;
        QMessageBox::warning(m_window, "主站点表导入",
            "文件无法打开或不是有效的 Excel 文件。");
        return false;
    }
    if (yxList.isEmpty() && ycList.isEmpty() && ykList.isEmpty()) {
        progress.close();
        m_excelImportInProgress = false;
        QMessageBox::warning(m_window, "主站点表导入",
            "未从文件中解析到有效的遥信/遥测/遥控数据。\n请检查 Sheet 名称与表头格式。");
        return false;
    }

    // 2. 写库：先清空旧主站点数据（保留 RCD→SCD 映射），批量插入用事务
    const int totalPoints = yxList.size() + ycList.size() + ykList.size();
    progress.setMaximum(qMax(totalPoints, 1));
    progress.setValue(0);
    progress.setLabelText(QString("正在保存主站点表（共 %1 点）...").arg(totalPoints));
    QApplication::processEvents();

    int saved = 0;
    const auto tick = [&]() {
        if ((++saved % 200) == 0 || saved == totalPoints) {
            progress.setValue(saved);
            QApplication::processEvents();
        }
    };

    QSqlDatabase::database("project_conn").transaction();
    db.deleteMasterPoints(projectId);
    for (const auto &p : yxList) {
        db.saveMasterPoint(projectId, p.id, p.signalName, p.signalName, 1, p.id, 0);
        tick();
    }
    for (const auto &p : ycList) {
        db.saveMasterPoint(projectId, p.id, p.signalName, p.signalName, 2, p.id, 0, p.ratio);
        tick();
    }
    for (const auto &p : ykList) {
        db.saveMasterPoint(projectId, p.id, p.signalName, p.signalName, 3, p.id, 0);
        tick();
    }
    QSqlDatabase::database("project_conn").commit();

    // 3. 重建映射（带进度回调）
    const auto progressCb = [&](int done, int total) {
        if (total <= 0) return;
        progress.setValue(done);
        if ((done % 200) == 0 || done == total)
            QApplication::processEvents();
    };

    const auto rcdAll    = db.loadAllRcdPoints();
    const auto masterAll = db.loadMasterPoints(projectId);
    if (!masterAll.isEmpty() && !rcdAll.isEmpty()) {
        progress.setLabelText("正在重建 主站→RCD 映射...");
        progress.setMaximum(masterAll.size());
        progress.setValue(0);
        QApplication::processEvents();
        QSqlDatabase::database("project_conn").transaction();
        db.buildMasterToRcdMapping(projectId, masterAll, rcdAll, progressCb);
        QSqlDatabase::database("project_conn").commit();
    }

    // 遥控/遥调点没有 RCD 环节，按名称与 SCD 遥控点建立直连映射
    const auto scdAll = db.loadAllScdPoints();
    if (!masterAll.isEmpty() && !scdAll.isEmpty()) {
        progress.setLabelText("正在匹配遥控/遥调点（名称相似度）...");
        progress.setMaximum(masterAll.size());
        progress.setValue(0);
        QApplication::processEvents();
        QSqlDatabase::database("project_conn").transaction();
        db.buildControlMappings(projectId, masterAll, scdAll, progressCb);
        QSqlDatabase::database("project_conn").commit();
    }

    qDebug() << "Excel import done: saved=" << saved;
    progress.close();
    m_excelImportInProgress = false;

    QMessageBox::information(m_window, "提示", "EXCEL文件导入成功！");
    emit dataImported();
    return true;
}
