#include "bayassignmentstate.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include "validationpagestate.h"
#include "reportpagestate.h"
#include "projectdata/pointtypes.h"
#include <QtConcurrentRun>
#include <algorithm>

BayAssignmentState::BayAssignmentState(ImportPageState* imports)
    : QObject(imports), m_imports(imports), m_model(this), m_filter(this)
{
    m_filter.setSourceModel(&m_model);
    connect(imports, &ImportPageState::projectChanged, this, &BayAssignmentState::reload);
    connect(this, &BayAssignmentState::changed, this, &BayAssignmentState::availabilityChanged);
    connect(imports, &ImportPageState::busyChanged, this, &BayAssignmentState::availabilityChanged);
    connect(imports->accounts(), &AccountState::changed, this, &BayAssignmentState::availabilityChanged);
    connect(qobject_cast<NetworkPageState*>(imports->network()), &NetworkPageState::changed,
        this, &BayAssignmentState::availabilityChanged);
    connect(qobject_cast<ValidationPageState*>(imports->validation()), &ValidationPageState::changed,
        this, &BayAssignmentState::availabilityChanged);
    connect(qobject_cast<ReportPageState*>(imports->report()), &ReportPageState::changed,
        this, &BayAssignmentState::availabilityChanged);
    connect(&m_reader, &QFutureWatcher<BaySnapshot>::finished, this, [this] {
        m_loading = false;
        if (m_generation != m_readGeneration) { reload(); return; }
        m_snapshot = m_reader.result();
        m_ready = m_snapshot.error.isEmpty();
        m_message = m_snapshot.error;
        populate(); emit changed();
    });
    connect(&m_writer, &QFutureWatcher<BayWriteResult>::finished, this, [this] {
        m_writing = false;
        m_message = m_writer.result().error;
        if (m_message.isEmpty()) {
            m_message = QStringLiteral("间隔归属已保存，请重新执行静态校验。已冻结的历史验收依据保留。");
            emit baysChanged();
        }
        emit changed();
    });
}
BayAssignmentState::~BayAssignmentState()
{
    m_reader.waitForFinished(); m_writer.waitForFinished();
}
bool BayAssignmentState::editable() const
{
    return m_ready && !busy() && m_imports->hasProject() && !m_imports->busy()
        && !m_imports->pointMatchBusy() && m_imports->accounts()->canOperate()
        && !m_imports->accounts()->locked()
        && !qobject_cast<NetworkPageState*>(m_imports->network())->protectsProject()
        && !qobject_cast<ValidationPageState*>(m_imports->validation())->running()
        && !qobject_cast<ReportPageState*>(m_imports->report())->exporting();
}
QVariantList BayAssignmentState::bays() const
{
    QVariantList result{QVariantMap{{"id",0},{"name",QStringLiteral("清除显式归属")}}};
    for (const auto& bay : m_snapshot.bays)
        result.append(QVariantMap{{"id",bay.id},{"name",bay.name}});
    return result;
}
void BayAssignmentState::reload()
{
    if (m_writing) return;
    ++m_generation; m_ready = false; m_selected.clear(); m_model.load({},{});
    if (m_loading) return;
    if (!m_imports->hasProject()) { m_snapshot = {}; emit changed(); return; }
    m_loading = true; m_readGeneration = m_generation;
    const auto path = m_imports->projectDirectory(); const auto source = m_source;
    m_reader.setFuture(QtConcurrent::run([path,source] { return BayRepository::read(path,source); }));
    emit changed();
}
void BayAssignmentState::setSource(int source)
{
    if (busy() || (source != 1 && source != 2) || source == int(m_source)) return;
    m_source = BayPointSource(source); reload();
}
void BayAssignmentState::populate()
{
    QVector<PointMatchTableRow> rows;
    for (const auto& point : m_snapshot.points) {
        PointMatchTableRow row; row.key = QString::number(point.pointId); row.type = point.pointType;
        row.bayId = point.bayId; row.bayName = point.bayName;
        row.cells = {QStringLiteral("□"),pointTypeName(point.pointType),QString::number(point.pointNo),
            QString::number(point.ioa),point.name,point.bayName.isEmpty()?QStringLiteral("未归属"):point.bayName,
            point.baySource};
        rows.append(row);
    }
    m_model.load({"选择","类型","点号","IOA","点名","间隔","归属来源"},std::move(rows));
}
void BayAssignmentState::filter(const QString& text)
{
    m_filter.filter(0,text,false); emit changed();
}
void BayAssignmentState::setSelected(const QString& key, bool selected)
{
    auto row = m_model.row(key); if (row.key.isEmpty()) return;
    if (selected) m_selected.insert(key.toInt()); else m_selected.remove(key.toInt());
    row.cells[0] = selected?QStringLiteral("☑"):QStringLiteral("□"); m_model.apply(row);
}
void BayAssignmentState::toggle(int row)
{
    if (!editable()) return;
    const auto key = m_filter.keyAt(row); setSelected(key,!m_selected.contains(key.toInt())); emit changed();
}
void BayAssignmentState::selectVisible(bool selected)
{
    if (!editable()) return;
    QStringList keys; for (int row=0;row<m_filter.rowCount();++row) keys.append(m_filter.keyAt(row));
    for (const auto& key : keys) setSelected(key,selected);
    emit changed();
}
void BayAssignmentState::clearSelection()
{
    if (!editable()) return;
    const auto ids = m_selected; for (int id : ids) setSelected(QString::number(id),false); emit changed();
}
void BayAssignmentState::create(const QString& fullName)
{
    if (!m_imports->accounts()->check()) return;
    if (!editable()) { m_message = QStringLiteral("请先结束通信、验收、导出及工程数据任务，再维护间隔。"); emit changed(); return; }
    if (fullName.trimmed().isEmpty()) { m_message = QStringLiteral("请填写完整间隔名称。"); emit changed(); return; }
    const auto path = m_imports->projectDirectory();
    m_writing = true;
    m_writer.setFuture(QtConcurrent::run([path,fullName] { return BayRepository::create(path,fullName); }));
    emit changed();
}
void BayAssignmentState::assign(int bayId)
{
    if (!m_imports->accounts()->check()) return;
    if (!editable()) { m_message = QStringLiteral("请先结束通信、验收、导出及工程数据任务，再维护间隔。"); emit changed(); return; }
    bool valid = false; for (const auto& bay : bays()) valid |= bay.toMap().value("id").toInt()==bayId;
    if (!valid || m_selected.isEmpty()) { m_message = QStringLiteral("请选择点位和有效间隔。"); emit changed(); return; }
    QVector<int> ids(m_selected.cbegin(),m_selected.cend()); std::sort(ids.begin(),ids.end());
    const auto path = m_imports->projectDirectory(); const auto source = m_source;
    m_writing = true;
    m_writer.setFuture(QtConcurrent::run([path,source,ids,bayId] {
        return BayWriteResult{bayId,BayRepository::assign(path,source,ids,bayId)};
    })); emit changed();
}
