#include "masterstationmonitor.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include "masterstationcommandstate.h"
#include "masterstationdiagnostics.h"
#include <QtConcurrentRun>
#include <QFileInfo>

MasterStationMonitor::MasterStationMonitor(ImportPageState *imports)
    : QObject(imports), m_commands(new MasterStationCommandState(imports, this)), m_diagnostics(new MasterStationDiagnostics(imports, this)), m_imports(imports), m_network(qobject_cast<NetworkPageState *>(imports->network()))
{
    m_filter.setSourceModel(&m_model);
    m_filter.setFilterRole(Qt::UserRole + 7);
    m_filter.setFilterCaseSensitivity(Qt::CaseInsensitive);
    connect(&m_loader, &QFutureWatcher<MasterStationPointImportResult>::finished, this, [this] {
        const auto result = m_loader.result();
        m_loading = false;
        if (m_loadGeneration == m_generation) {
            if (m_network->active104()) m_message = QStringLiteral("104 通道已启动，未替换点表；请断开后重新加载。");
            else if (!result.error.isEmpty()) m_message = result.error;
            else {
                m_model.replace(result.points); m_source = m_projectLoad ? result.source : m_pendingSource;
                m_message = m_projectLoad
                    ? QStringLiteral("已加载工程点表 %1 点（含已保存的偏移）。接收值仅在本次会话使用。").arg(result.points.size())
                    : QStringLiteral("已加载 %1 点，等待接收；双击遥控/遥调点可填入命令面板。点表仅在本次会话使用。").arg(result.points.size());
            }
        }
        tryLoadProject();
        emit changed();
    });
    connect(imports, &ImportPageState::projectChanged, this, [this] {
        ++m_generation;
        m_reloadProject = true;
        synchronize();
    });
    connect(imports, &ImportPageState::busyChanged, this, &MasterStationMonitor::tryLoadProject);
    connect(m_network, &NetworkPageState::changed, this, &MasterStationMonitor::synchronize);
    connect(m_network, &NetworkPageState::currentYx, this, [this](quint32 ioa, bool value, quint8 quality, const QDateTime &time) {
        receive(1, ioa, value ? QStringLiteral("1") : QStringLiteral("0"), quality, time);
    });
    connect(m_network, &NetworkPageState::currentYc, this, [this](quint32 ioa, float value, quint8 quality, const QDateTime &time) {
        receive(2, ioa, QString::number(value, 'g', 9), quality, time);
    });
}
MasterStationMonitor::~MasterStationMonitor() { m_loader.waitForFinished(); }

QObject *MasterStationMonitor::diagnostics() const { return m_diagnostics; }

QObject *MasterStationMonitor::commands() const { return m_commands; }

int MasterStationValues::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_rows.size(); }
QHash<int, QByteArray> MasterStationValues::roleNames() const
{
    return {{Qt::UserRole+1,"pointType"},{Qt::UserRole+2,"ioa"},{Qt::UserRole+3,"pointValue"},
            {Qt::UserRole+4,"quality"},{Qt::UserRole+5,"timestamp"},{Qt::UserRole+6,"updates"},{Qt::UserRole+7,"searchText"},{Qt::UserRole+8,"pointName"}};
}
QVariant MasterStationValues::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row()<0 || index.row()>=m_rows.size()) return {};
    const auto &r = m_rows.at(index.row());
    const QString type = QStringList{QStringLiteral("遥信"), QStringLiteral("遥测"), QStringLiteral("遥控"), QStringLiteral("遥调")}.value(r.type-1);
    switch (role) {
    case Qt::UserRole+1: return type;
    case Qt::UserRole+2: return r.ioa;
    case Qt::UserRole+3: return r.updates ? r.value : (r.type <= 2 ? QStringLiteral("待接收") : QStringLiteral("命令点"));
    case Qt::UserRole+4: if (!r.updates) return QStringLiteral("—"); return QStringLiteral("0x%1").arg(r.quality, 2, 16, QLatin1Char('0')).toUpper();
    case Qt::UserRole+5: if (!r.updates) return QStringLiteral("—"); return r.timestamp.isValid() ? r.timestamp.toString(Qt::ISODateWithMs) : QStringLiteral("无协议时标");
    case Qt::UserRole+6: return QVariant::fromValue(r.updates);
    case Qt::UserRole+7: return type + QLatin1Char(' ') + QString::number(r.ioa) + QLatin1Char(' ') + r.name;
    case Qt::UserRole+8: return r.name.isEmpty() ? QStringLiteral("未关联点名") : r.name;
    default: return {};
    }
}
bool MasterStationMonitor::connected() const
{
    auto *client = m_network->currentClient();
    return m_imports->hasProject() && m_imports->projectModeId() == QStringLiteral("master_station_simulation") && client && client->isConnected();
}
void MasterStationMonitor::synchronize()
{
    if (!connected()) m_imports->accounts()->invalidate(this);
    const int channel = m_network->fields().value("activeChannel").toInt();
    const auto fields = m_network->fields();
    const QString endpoint = QStringLiteral("%1:%2/%3").arg(m_network->channels().value(channel).toMap().value("ip").toString(),
        fields.value("port104").toString(), fields.value("asdu").toString());
    if (m_directory != m_imports->projectDirectory() || m_channel != channel || m_endpoint != endpoint || m_mode != m_imports->projectModeId()) {
        if (m_directory != m_imports->projectDirectory() || m_mode != m_imports->projectModeId()) m_projectType = 0;
        m_directory = m_imports->projectDirectory(); m_channel = channel; m_endpoint = endpoint;
        m_mode = m_imports->projectModeId();
        m_reloadProject = true;
        ++m_generation; m_source.clear(); m_model.replace({});
        clear();
    }
    tryLoadProject();
    emit changed();
}
void MasterStationMonitor::receive(int type, quint32 ioa, const QString &value, quint8 quality, const QDateTime &timestamp)
{
    if (!connected() || ioa > 0xffffff) return;
    if (!m_model.receive(type, ioa, value, quality, timestamp))
        m_message = QStringLiteral("已达 10000 点上限；仍更新已收录点，清空后可重新接收。");
    emit changed();
}
bool MasterStationValues::receive(int type, quint32 ioa, const QString &value, quint8 quality, const QDateTime &timestamp)
{
    const quint64 key = (quint64(type) << 32) | ioa;
    auto it = m_indexes.constFind(key);
    if (it != m_indexes.cend()) {
        auto &r = m_rows[*it]; r.value = value; r.quality = quality; r.timestamp = timestamp; ++r.updates;
        emit dataChanged(index(*it), index(*it));
    } else {
        if (m_rows.size() >= 10000) return false;
        const int row = m_rows.size(); beginInsertRows({}, row, row);
        m_rows.append({type, ioa, value, quality, timestamp, 1, {}}); m_indexes.insert(key, row); endInsertRows();
    }
    return true;
}
void MasterStationValues::clear()
{
    beginResetModel(); m_rows.clear(); m_indexes.clear();
    for (const auto &p : m_definitions) {
        m_indexes.insert((quint64(p.type) << 32) | p.ioa, m_rows.size());
        m_rows.append({p.type, p.ioa, {}, 0, {}, 0, p.name});
    }
    endResetModel();
}
void MasterStationMonitor::clear()
{
    m_model.clear();
    m_message = QStringLiteral("仅显示本次会话接收的最新值，不作为验收结论；关闭工程后清空。"); emit changed();
}
void MasterStationMonitor::search(const QString &text) { m_filter.setFilterFixedString(text.trimmed()); }
void MasterStationMonitor::interrogate()
{
    if (!connected()) { m_message = QStringLiteral("请先连接当前 104 通道。"); emit changed(); return; }
    if (!m_imports->accounts()->authorize(this,"INTERROGATE_104",QStringLiteral("发送当前通道总召"),[this]{interrogate();})) return;
    const auto request = m_network->currentClient()->requestGeneralInterrogation();
    m_message = request ? QStringLiteral("总召请求已提交，等待远动机返回数据。") : QStringLiteral("总召未提交：已有总召在进行或通道暂不可用。"); emit changed();
}

void MasterStationValues::replace(const QVector<MasterStationPointDefinition> &points)
{
    m_definitions = points;
    clear();
}
void MasterStationMonitor::loadPointTable(const QUrl &file)
{
    if (!m_imports->accounts()->check(true)) return;
    if (loading()) return;
    if (!m_imports->hasProject() || m_imports->projectModeId() != QStringLiteral("master_station_simulation") || m_imports->busy()) {
        m_message = QStringLiteral("请先打开主站模拟工程并等待工程操作完成。"); emit changed(); return;
    }
    if (m_network->active104() || m_network->busy()) {
        m_message = QStringLiteral("请先断开 104 通道后加载点表。"); emit changed(); return;
    }
    if (!file.isLocalFile()) { m_message = QStringLiteral("请选择本地点表文件。"); emit changed(); return; }
    const QString path = file.toLocalFile();
    m_reloadProject = false; m_projectLoad = false;
    m_pendingSource = QFileInfo(path).fileName(); m_loadGeneration = m_generation;
    m_message = QStringLiteral("正在加载点表…");
    m_loading = true;
    m_loader.setFuture(QtConcurrent::run([path] { return MasterStationPointImport::read(path); }));
    emit changed();
}

void MasterStationMonitor::operate(const QString &operation)
{
    if (!connected()) { m_message = QStringLiteral("请先连接当前 104 通道。"); emit changed(); return; }
    auto *client = m_network->currentClient();
    if (client->isCommandBusy() || m_commands->busy() || m_commands->prepared() || m_commands->awaitingConfirmation()) {
        m_message = QStringLiteral("请先完成或撤销当前遥控/遥调预置，再进行链路操作。"); emit changed(); return;
    }
    if (!QStringList{"clock","test","reset"}.contains(operation)) { m_message=QStringLiteral("不支持的链路操作。"); emit changed(); return; }
    if (!m_imports->accounts()->authorize(this,"LINK_104_"+operation,QStringLiteral("当前 104 通道链路操作：")+operation,[this,operation]{operate(operation);})) return;
    if (operation == "clock") {
        client->sendClockSync();
        m_message = QStringLiteral("已提交 104 对时请求，使用本机时间；请通过报文和事件核对响应。");
    } else if (operation == "test") {
        client->sendTestFrame();
        m_message = QStringLiteral("已提交 TESTFR 请求；请通过报文和事件核对响应。");
    } else if (operation == "reset") {
        client->sendLinkReset();
        m_message = QStringLiteral("已提交链路复位请求，等待 STOPDT / STARTDT 握手；请查看实际通道状态。");
    } else m_message = QStringLiteral("不支持的链路操作。");
    emit changed();
}

void MasterStationMonitor::loadProjectPointTable(int fileType)
{
    if (!m_imports->accounts()->check(true)) return;
    if (loading() || m_imports->busy() || m_network->busy() || m_network->active104()) {
        m_message = QStringLiteral("请先断开 104 通道并等待当前任务完成，再切换点表。"); emit changed(); return;
    }
    if (fileType != 0 && fileType != 2 && fileType != 4) {
        m_message = QStringLiteral("不支持的工程点表类型。"); emit changed(); return;
    }
    m_projectType = fileType; m_reloadProject = true;
    tryLoadProject();
}

void MasterStationMonitor::tryLoadProject()
{
    if (!m_reloadProject || loading() || m_imports->busy() || m_network->busy() || m_network->active104()) return;
    m_reloadProject = false;
    if (!m_imports->hasProject() || m_imports->projectModeId() != QStringLiteral("master_station_simulation")) return;
    if (!m_projectType) {
        bool hasPoints = false;
        for (const auto &value : m_imports->files()) {
            const auto file = value.toMap();
            const int type = file.value("fileType").toInt();
            hasPoints |= (type == 2 || type == 4) && file.value("loaded").toBool();
        }
        if (!hasPoints) return;
    }
    m_loading = true; m_projectLoad = true; m_loadGeneration = m_generation;
    m_message = QStringLiteral("正在读取工程点表…");
    const QString directory = m_imports->projectDirectory();
    const int type = m_projectType;
    m_loader.setFuture(QtConcurrent::run([directory, type] { return MasterStationPointImport::readProject(directory, type); }));
    emit changed();
}
