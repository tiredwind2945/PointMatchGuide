#include "projectdata/report/staticreportexport.h"
#include "validationpagestate.h"
#include "importpagestate.h"
#include "report/tablereportwriter.h"
#include <QtConcurrentRun>
#include <QDateTime>
#include <QDir>
#include <QSettings>

namespace {
QString categoryTitle(const QString &category)
{
    if (category == "PointTable") return QStringLiteral("主站点表");
    if (category == "Mapping") return QStringLiteral("引用关联");
    return category;
}
bool isIssue(CoherenceRowResult::Status status)
{
    return status == CoherenceRowResult::Status::Different || status == CoherenceRowResult::Status::Suspect
        || status == CoherenceRowResult::Status::Unchecked;
}
QVariantMap row(const QString &title, const QString &source, const QString &result,
               const QString &description, const QString &detail, bool issue, bool warning = false)
{
    return {{"title", title}, {"source", source}, {"result", result}, {"description", description},
            {"detail", detail}, {"issue", issue}, {"warning", warning}};
}
}

ValidationPageState::ValidationPageState(ImportPageState *imports)
    : QObject(imports), m_imports(imports)
{
    connect(&m_exporter,&QFutureWatcher<QString>::finished,this,[this]{m_exporting=false;m_status=m_exporter.result().isEmpty()?QStringLiteral("校验结果已导出。"):m_exporter.result();emit changed();emit m_imports->busyChanged();});
    connect(imports, &ImportPageState::projectChanged, this, &ValidationPageState::invalidate);
    connect(imports, &ImportPageState::busyChanged, this, [this] {
        if (m_imports->busy()) invalidate();
        else emit changed();
    });
    connect(&m_watcher, &QFutureWatcher<ValidationBatch>::finished, this, [this] {
        m_running = false;
        if (!m_session.accepts(m_ticket, m_imports->projectDirectory())) { emit changed(); return; }
        m_batch = m_watcher.result();
        m_status = m_batch.error;
        if (m_batch.completed) {
            m_status = QStringLiteral("校验完成；更换工程文件后需重新校验。");
            m_checkedAt = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
            QSettings info(QDir(m_imports->projectDirectory()).filePath("project_info.ini"), QSettings::IniFormat);
            info.setValue("Validation/lastCheckTime", m_checkedAt);
            info.sync();
            if (info.status() != QSettings::NoError) m_status += QStringLiteral(" 最近校验时间保存失败。");
        }
        emit changed();
    });
}
ValidationPageState::~ValidationPageState() { m_watcher.waitForFinished();m_exporter.waitForFinished(); }
void ValidationPageState::invalidate()
{
    m_imports->accounts()->invalidate(this);
    m_session.invalidate();
    m_batch = {}; m_checkedAt.clear();
    m_status = QStringLiteral("尚未执行校验；本轮检查当前已导入文件及跨文件关联。");
    emit changed();
}
bool ValidationPageState::canStart() const
{
    if (!m_imports->accounts()->canOperate() || !m_imports->hasProject() || m_imports->busy() || m_imports->pointMatchBusy() || running()) return false;
    for (const auto &f : m_imports->files()) if (f.toMap().value("loaded").toBool()) return true;
    return false;
}
void ValidationPageState::start()
{
    if (!m_imports->accounts()->check()) return;
    if (!canStart()) return;
    m_session.invalidate();
    m_ticket = m_session.ticket(m_imports->projectDirectory());
    const auto ticket = m_ticket;
    m_batch = {}; m_checkedAt.clear(); m_status = QStringLiteral("正在准备校验…");
    m_running = true;
    m_watcher.setFuture(QtConcurrent::run([this, ticket] {
        return ValidationTask::run(ticket.project, [this, ticket](const QString &text) {
            QMetaObject::invokeMethod(this, [this, ticket, text] {
                if (m_session.accepts(ticket, m_imports->projectDirectory())) { m_status = text; emit changed(); }
            }, Qt::QueuedConnection);
        });
    }));
    emit changed();
}
void ValidationPageState::setTab(int tab)
{ if (tab >= 0 && tab <= 2 && tab != m_tab) { m_tab = tab; emit changed(); } }
void ValidationPageState::setOnlyIssues(bool enabled)
{ if (enabled != m_onlyIssues) { m_onlyIssues = enabled; emit changed(); } }
void ValidationPageState::setSearch(const QString &text)
{ if (text != m_search) { m_search = text; emit changed(); } }
void ValidationPageState::locateIssues()
{ m_tab = 0; m_onlyIssues = true; m_search.clear(); emit changed(); }

QVariantList ValidationPageState::coherenceRows() const
{
    QVariantList result;
    QHash<QString, QString> ieds;
    for (const auto &entry : m_batch.snapshot.coherence.scdEntries) {
        const auto reference = RefMatcher::canonicalReference(entry.reference);
        if (!ieds.contains(reference)) ieds.insert(reference, entry.iedName);
        else if (ieds.value(reference) != entry.iedName) ieds[reference].clear();
    }
    for (const auto &r : m_batch.coherence) {
        const auto &p = m_batch.snapshot.coherence.coherenceRows.at(r.rowIndex);
        const QString source = m_batch.snapshot.coherence.coherenceScope == CoherenceCheckScope::MasterToRcd
            ? QStringLiteral("主站点表 → 可选 RCD") : m_batch.snapshot.coherence.coherenceScope == CoherenceCheckScope::RcdToScd
            ? QStringLiteral("RCD → SCD") : QStringLiteral("RCD → SCD → 主站点表");
        QString detail = QStringLiteral("类型：%1\nRCD 点号：%2\nRCD 名称：%3\nRCD Reference：%4\nSCD Reference：%5")
            .arg(p.type, p.rcdPointNo, p.rcdName, p.rcdRef, m_batch.snapshot.coherence.coherenceScope==CoherenceCheckScope::MasterToRcd?QStringLiteral("不适用"):p.scdRef.isEmpty() ? QStringLiteral("未关联") : p.scdRef);
        if (m_batch.snapshot.coherence.coherenceScope != CoherenceCheckScope::RcdToScd)
            detail += QStringLiteral("\n主站点号：%1\n主站名称：%2\nIOA：%3").arg(p.masterPointNo, p.masterName, p.ioa);
        detail += QStringLiteral("\n\n结果：%1\n%2").arg(r.statusText, r.reason.split('|').join('\n'));
        if (isIssue(r.role)) detail += QStringLiteral("\n\n处理建议：核对文件版本、IED 名称、数据引用与关联关系，修正后重新导入并校验。");
        auto item = row(p.type + " " + p.rcdPointNo + " · " + p.rcdName, source,
                       r.statusText, r.reason.isEmpty() ? p.rcdRef : r.reason, detail, isIssue(r.role));
        item["role"] = coherenceStatusName(r.role);
        // Publish the frozen inputs, not values re-read from a potentially changed project.
        item["point"] = p.rcdPointNo;
        item["name"] = p.rcdName;
        item["type"] = p.type;
        item["rcd"] = p.rcdRef;
        item["scd"] = m_batch.snapshot.coherence.coherenceScope==CoherenceCheckScope::MasterToRcd?QStringLiteral("不适用"):p.scdRef;
        item["masterPoint"] = p.masterPointNo;
        item["masterName"] = p.masterName;
        item["ioa"] = p.ioa;
        item["masterApplicable"] = m_batch.snapshot.coherence.coherenceScope != CoherenceCheckScope::RcdToScd;
        item["ied"] = ieds.value(RefMatcher::canonicalReference(p.scdRef));
        item["reasons"] = r.reason.split('|', Qt::SkipEmptyParts);
        item["reason"] = r.reason.isEmpty() ? r.statusText : r.reason.split('|').join(QStringLiteral("；"));

        result.append(item);
    }
    return result;
}
QVariantList ValidationPageState::fileChecks() const
{
    QVariantList result;
    for (const auto &item : m_batch.files.items) {
        // Only suppress the workers' explicit start messages, not actual Info findings.
        if (item.severity == ValidationSeverity::Info
            && (item.title == QStringLiteral("开始校核") || item.title == QStringLiteral("开始 RCD → SCD 一致性校核"))) continue;
        const QString severity = item.severity == ValidationSeverity::Error ? QStringLiteral("错误")
            : item.severity == ValidationSeverity::Warning ? QStringLiteral("警告") : QStringLiteral("信息");
        const QString source = categoryTitle(validationCategoryName(item.category));
        const QString location = item.lineNumber > 0 ? QString::number(item.lineNumber) : QStringLiteral("—");
        const QString object = item.pointType.isEmpty() ? item.objectName
            : item.pointType + QStringLiteral(" · ") + item.objectName;
        const QString detail = QStringLiteral("[%1] %2 · %3\n来源：%4\n对象：%5\n行号 / 记录：%6\n\n%7\n\n处理建议：%8")
            .arg(severity, item.code, item.title, source, object, location, item.description,
                 item.suggestion.isEmpty() ? QStringLiteral("未提供") : item.suggestion);
        result.append(QVariantMap{{"level", severity}, {"rank", 2 - static_cast<int>(item.severity)},
            {"source", source}, {"code", item.code}, {"title", item.title}, {"object", object},
            {"location", location}, {"description", item.description}, {"suggestion", item.suggestion}, {"detail", detail}});
    }
    return result;
}

QVariantList ValidationPageState::summaryRows() const
{
    QVariantList result;
    QStringList categories;
    for (const auto &file : m_imports->files()) {
        const auto f = file.toMap();
        if (!f.value("loaded").toBool()) continue;
        if(m_imports->projectModeId()=="master_station_simulation" && f.value("fileType").toInt()!=2 && f.value("fileType").toInt()!=4)continue;
        const int type = f.value("fileType").toInt();
        categories << (type == 1 ? "SCD" : type == 2 ? "RCD" : type == 3 ? "CIME" : "PointTable");
    }
    if (categories.contains("SCD") && categories.contains("RCD")) categories << "Mapping";
    for (const auto &category : categories) {
        int errors = 0, warnings = 0;
        QStringList details;
        for (const auto &i : m_batch.files.items) {
            if (validationCategoryName(i.category) != category) continue;
            errors += i.severity == ValidationSeverity::Error;
            warnings += i.severity == ValidationSeverity::Warning;
            details << QStringLiteral("[%1] %2 · %3\n%4\n对象：%5%6%7")
                .arg(validationSeverityName(i.severity), i.code, i.title, i.description, i.objectName,
                     i.lineNumber > 0 ? QStringLiteral(" · 行/记录 %1").arg(i.lineNumber) : QString(),
                     i.suggestion.isEmpty() ? QString() : "\n建议：" + i.suggestion);
        }
        result.append(row(categoryTitle(category) + "校验", category == "Mapping" ? "SCD / RCD" : categoryTitle(category),
            !completed() ? "待校验" : errors ? "需处理" : warnings ? "有警告" : "未发现问题",
            !completed() ? "尚未完成此项检查" : QStringLiteral("%1 个错误 · %2 个警告 · %3 条检查信息").arg(errors).arg(warnings).arg(details.size()),
            details.join("\n\n"), errors || warnings, !errors && warnings));
    }
    if (categories.contains("RCD") && m_tab != 1) {
        const auto points = coherenceRows();
        int issues = 0;
        for (const auto &p : points) issues += p.toMap().value("issue").toBool();
        auto item = row("点表一致性校验", m_imports->projectModeId()=="master_station_simulation"?"主站点表 → 可选 RCD":categories.contains("PointTable") ? "RCD → SCD → 主站点表" : "RCD → SCD",
            !completed() ? "待校验" : issues ? "需处理" : points.isEmpty() ? "不适用" : "已完成",
            !completed() ? "按 RCD 遥信、遥测逐点核对关联" : QStringLiteral("%1 个 RCD 点 · %2 个问题点；人工确认、合成点和网关监视分别标记").arg(points.size()).arg(issues),
            {}, issues);
        item["coherence"] = true;
        result.append(item);
    }
    if(m_imports->projectModeId()=="master_station_simulation" && !categories.contains("RCD"))
        result.append(row("可选 RCD 一致性比对", "主站点表 → 可选 RCD", completed()?"已跳过":"可跳过", "未导入 RCD，可继续主站模拟人工预验收", {}, false, true));
    return result;
}
QVariantList ValidationPageState::rows() const
{
    QVariantList filtered;
    const auto source = m_tab == 2 ? coherenceRows() : summaryRows();
    for (const auto &value : source) {
        const auto item = value.toMap();
        if (m_onlyIssues && !item.value("issue").toBool()) continue;
        const QString haystack = item.value("title").toString() + item.value("source").toString()
            + item.value("description").toString() + item.value("detail").toString();
        if (!haystack.contains(m_search.trimmed(), Qt::CaseInsensitive)) continue;
        filtered.append(value);
    }
    return filtered;
}
int ValidationPageState::totalRows() const { return m_tab == 2 ? m_batch.coherence.size() : summaryRows().size(); }
QVariantMap ValidationPageState::stats() const
{
    int problemPoints = 0;
    for (const auto &r : m_batch.coherence) problemPoints += isIssue(r.role);
    const int issues = m_batch.files.errorCount + problemPoints;
    const int warnings = m_batch.files.warningCount;
    return {{"files", m_batch.snapshot.categories.size()}, {"errors", issues}, {"warnings", warnings},
            {"points", m_batch.coherence.size()}, {"fileErrors", m_batch.files.errorCount},
            {"problemPoints", problemPoints}};
}
QString ValidationPageState::conclusion() const
{
    ValidationGateInput input;
    for (const auto &category : m_batch.snapshot.categories) input.requiredCategories.insert(category);
    if (completed()) input.completedCategories = input.requiredCategories;
    input.running = running();
    input.coherenceRequired = input.requiredCategories.contains("RCD");
    input.coherenceComplete = completed();
    input.errors = stats().value("errors").toInt(); input.warnings = stats().value("warnings").toInt();
    if (!m_batch.error.isEmpty()) return QStringLiteral("校验未完成");
    return validationGateText(input);
}

bool ValidationPageState::canExport()const{return m_batch.completed&&!running()&&!exporting()&&!m_imports->busy()&&!m_imports->pointMatchBusy()&&m_imports->accounts()->canOperate()&&!m_imports->accounts()->locked();}
void ValidationPageState::exportReport(int kind,const QUrl &url){
    if(!canExport()||!url.isLocalFile()||(kind!=0&&kind!=1)||!m_imports->accounts()->check())return;
    if (!m_imports->accounts()->authorize(this, "STATIC_REPORT", "签署静态校验记录", [this,kind,url]{exportReport(kind,url);})) return;
    const auto configPath = m_imports->accounts()->configPath();
    const auto user = m_imports->accounts()->identity();
    TableReport r;r.title=kind?QStringLiteral("工程一致性校验结果"):QStringLiteral("工程文件校验结果");
    r.metadata={m_imports->projectName(),QStringLiteral("校验时间：")+m_checkedAt,QStringLiteral("校验范围：")+m_batch.snapshot.categories.join("、"),QStringLiteral("导出完整校验快照，不受页面筛选影响")};
    if(!kind){r.headers={"来源","等级","规则","对象","类型","标题","说明","建议","行号"};for(const auto &i:m_batch.files.items)r.rows.append({validationCategoryName(i.category),validationSeverityName(i.severity),i.code,i.objectName,i.pointType,i.title,i.description,i.suggestion,QString::number(i.lineNumber)});}
    else{r.headers={"RCD点号","类型","RCD点名","RCD引用","SCD引用","主站点号","主站点名","IOA","结论","说明"};for(const auto &i:m_batch.coherence){const auto &p=m_batch.snapshot.coherence.coherenceRows.value(i.rowIndex);r.rows.append({p.rcdPointNo,p.type,p.rcdName,p.rcdRef,p.scdRef,p.masterPointNo,p.masterName,p.ioa,i.statusText,i.reason});}}
    const auto path=url.toLocalFile();m_exporting=true;m_exporter.setFuture(QtConcurrent::run([r,path,configPath,user]{return StaticReportExport::write(r,path,configPath,user);}));emit changed();emit m_imports->busyChanged();
}

QStringList ValidationPageState::acceptanceSummary() const
{
    if (!completed()) return {QStringLiteral("静态校验尚未执行或已失效；开始时仅完成数据库主站点表基础检查。")};
    QStringList out{QStringLiteral("静态校验 %1 · %2").arg(m_checkedAt, conclusion())};
    if (m_batch.snapshot.mode == "master_station_simulation" && !m_batch.snapshot.categories.contains("RCD"))
        out.append(QStringLiteral("未导入可选 RCD，一致性比对已跳过。"));
    for (const auto &v : fileChecks()) { const auto r=v.toMap();out.append(QStringLiteral("%1 %2 · %3 · %4").arg(r.value("level").toString(),r.value("code").toString(),r.value("title").toString(),r.value("description").toString())); }
    for (const auto &v : coherenceRows()) { const auto r=v.toMap();out.append(r.value("title").toString()+" · "+r.value("result").toString()+" · "+r.value("reason").toString()); }
    return out;
}
