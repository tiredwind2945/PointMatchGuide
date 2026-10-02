#include "mappingpagestate.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include "validationpagestate.h"
#include "reportpagestate.h"
#include "projectdata/pointtypes.h"
#include <QDir>
#include <QtConcurrentRun>
MappingPageState::MappingPageState(ImportPageState* imports)
    : QObject(imports)
    , m_imports(imports)
    , m_model(this)
    , m_filter(this)
{
    m_filter.setSourceModel(&m_model);
    connect(imports, &ImportPageState::projectChanged, this, &MappingPageState::reload);
    connect(qobject_cast<NetworkPageState*>(imports->network()), &NetworkPageState::changed, this,
        &MappingPageState::changed);
    connect(imports->accounts(), &AccountState::changed, this, &MappingPageState::changed);
    connect(&m_reader, &QFutureWatcher<MappingMaintenanceSnapshot>::finished, this,
        [this]
        {
            m_loading = false;
            if (m_generation != m_readGeneration)
            {
                reload();
                return;
            }
            m_snapshot = m_reader.result();
            m_ready = m_snapshot.error.isEmpty();
            m_message = m_snapshot.error;
            populate();
            emit changed();
        });
    connect(&m_writer, &QFutureWatcher<QString>::finished, this,
        [this]
        {
            m_writing = false;
            m_lock.reset();
            m_message = m_writer.result();
            if (m_message.isEmpty())
            {
                m_message = QStringLiteral("映射已保存，请重新执行静态校验。");
                emit mappingsChanged();
                reload();
            }
            emit changed();
        });
}
MappingPageState::~MappingPageState()
{
    m_reader.waitForFinished();
    m_writer.waitForFinished();
}
bool MappingPageState::editable() const
{
    return m_ready && !busy() && m_imports->hasProject() && !m_imports->busy() && !m_imports->pointMatchBusy()
        && m_imports->accounts()->canOperate() && !m_imports->accounts()->locked()
        && !qobject_cast<NetworkPageState*>(m_imports->network())->protectsProject()
        && !qobject_cast<ValidationPageState*>(m_imports->validation())->running()
        && !qobject_cast<ReportPageState*>(m_imports->report())->exporting();
}
void MappingPageState::reload()
{
    if (m_writing)
        return;
    ++m_generation;
    m_ready = false;
    m_selected = { };
    m_model.load({ }, { });
    if (m_loading)
        return;
    if (!m_imports->hasProject())
    {
        m_snapshot = { };
        emit changed();
        return;
    }
    m_loading = true;
    m_readGeneration = m_generation;
    const auto path = m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path] { return MappingMaintenance::read(path); }));
    emit changed();
}
void MappingPageState::populate()
{
    QVector<PointMatchTableRow> rows;
    for (const auto& m : m_snapshot.mappings)
    {
        PointMatchTableRow r;
        r.key = QString::number(m.id);
        r.type = m.rcdPointType;
        r.cells = { QString::number(m.id), pointTypeName(m.rcdPointType), QString::number(m.rcdPointNo),
            m.rcdPointName, m.scdReference, m.masterPointName, m.mappingStatus,
            m.manualConfirmed ? QStringLiteral("已确认") : QStringLiteral("未确认"), m.operatorName,
            m.notes };
        rows.append(r);
    }
    m_model.load({ "映射ID", "类型", "RCD点号", "RCD点名", "SCD引用", "主站点名", "关联状态", "人工确认",
                     "确认人", "备注" },
        std::move(rows));
}
QVariantMap MappingPageState::selection() const
{
    return { { "id", m_selected.id }, { "rcdId", m_selected.rcdPointId }, { "scdId", m_selected.scdPointId },
        { "masterId", m_selected.masterPointId }, { "notes", m_selected.notes },
        { "confirmed", m_selected.manualConfirmed } };
}
QVariantList MappingPageState::rcdPoints() const
{
    QVariantList out;
    for (const auto& p : m_snapshot.rcd)
        out.append(QVariantMap { { "id", p.id },
            { "text",
                pointTypeName(p.pointType) + " " + QString::number(p.pointNo) + " · " + p.description } });
    return out;
}
QVariantList MappingPageState::scdPoints() const
{
    QVariantList out { QVariantMap { { "id", 0 }, { "text", "未关联" } } };
    for (const auto& p : m_snapshot.scd)
        out.append(QVariantMap { { "id", p.id },
            { "text", pointTypeName(p.pointType) + " · " + p.iedName + " · " + p.reference } });
    return out;
}
QVariantList MappingPageState::masterPoints() const
{
    QVariantList out { QVariantMap { { "id", 0 }, { "text", "未关联" } } };
    for (const auto& p : m_snapshot.master)
        out.append(QVariantMap { { "id", p.id },
            { "text",
                pointTypeName(p.pointType) + " " + QString::number(p.masterPointNo) + " · " + p.name } });
    return out;
}
void MappingPageState::filter(const QString& text)
{
    m_filter.filter(0, text, false);
}
void MappingPageState::select(int row)
{
    if (busy())
        return;
    const int id = m_filter.keyAt(row).toInt();
    for (const auto& m : m_snapshot.mappings)
        if (m.id == id)
        {
            m_selected = m;
            emit changed();
            return;
        }
}
void MappingPageState::newMapping()
{
    if (busy())
        return;
    m_selected = { };
    emit changed();
}
void MappingPageState::save(int rcdId, int scdId, int masterId, const QString& notes)
{
    MappingMaintenanceWrite r;
    r.rcdId = rcdId;
    r.scdId = scdId;
    r.masterId = masterId;
    r.notes = notes;
    submit(r);
}
void MappingPageState::reset()
{
    if (!m_selected.id)
        return;
    MappingMaintenanceWrite r;
    r.kind = MappingMaintenanceWrite::Reset;
    submit(r);
}
void MappingPageState::confirm(bool value)
{
    if (!m_selected.id)
        return;
    MappingMaintenanceWrite r;
    r.kind = MappingMaintenanceWrite::Confirm;
    r.confirmed = value;
    submit(r);
}
void MappingPageState::submit(MappingMaintenanceWrite r)
{
    if (!editable() || !m_imports->accounts()->check())
        return;
    m_lock = std::make_unique<QLockFile>(QDir(m_imports->projectDirectory()).filePath(".qmlimport.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0))
    {
        m_lock.reset();
        m_message = QStringLiteral("工程正在执行其他任务。");
        emit changed();
        return;
    }
    r.expected = m_selected;
    r.operatorName = m_imports->accounts()->identity().username;
    if (r.operatorName.isEmpty())
        r.operatorName = QStringLiteral("本地操作员");
    m_writing = true;
    const auto path = m_imports->projectDirectory();
    m_writer.setFuture(QtConcurrent::run([path, r] { return MappingMaintenance::write(path, r); }));
    emit changed();
}
