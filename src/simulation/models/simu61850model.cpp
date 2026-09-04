#include "simu61850model.h"
#include "projectdata/pointtypes.h"

#include <QSet>
#include <QColor>
#include <QtMath>
#include <QStringList>
#include <algorithm>

namespace {

/// 表头由模型拥有，避免把展示常量暴露成跨层全局定义。
const QStringList kHeaders = {
    QStringLiteral("点名称"), QStringLiteral("IED"), QStringLiteral("LN"),
    QStringLiteral("FC"), QStringLiteral("Reference"), QStringLiteral("类型"),
    QStringLiteral("当前值"), QStringLiteral("模拟值"), QStringLiteral("品质"),
    QStringLiteral("更新时间")
};

} // namespace

Simu61850Model::Simu61850Model(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int Simu61850Model::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_points.size();
}

int Simu61850Model::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return ColCount;
}

QVariant Simu61850Model::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_points.size())
        return {};

    const auto &pt = m_points[index.row()];
    int col = index.column();

    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        switch (col) {
        case ColName:
            // 点名称：优先描述（FCDA desc），其次 DO 名（VRtg/PPV.phsAB），
            // 最后才回退完整引用——FCDA 通常无 desc，若直接回退引用会
            // 与 ColRef 列重复
            return !pt.desc.isEmpty() ? pt.desc
                 : !pt.doName.isEmpty() ? pt.doName
                                        : pt.reference;
        case ColIED:     return pt.iedName;
        case ColLN:      return pt.lnClass + pt.lnInst;
        case ColFC:      return pt.fc;
        case ColRef:     return pt.reference;
        case ColType:    return pointTypeName(pt.pointType);
        case ColValue:
            if (pt.pointType == PointType::YX || pt.pointType == PointType::YK)
                return pt.currentValue.toBool() ? "合" : "分";
            else
                return pt.currentValue.toDouble();
        case ColSimValue:
            if (pt.pointType == PointType::YX || pt.pointType == PointType::YK)
                return pt.simValue.toBool() ? "合" : "分";
            else
                return pt.simValue.toDouble();
        case ColQuality: return (pt.quality & 0x20) ? "BAD" : "GOOD";   // 内部约定 bit5=BAD（非 IEC 104 QDS 位序）
        case ColTime:    return pt.updateTime.isValid()
                               ? pt.updateTime.toString("HH:mm:ss") : "";
        }
    }

    // 当前值列居中对齐
    if (role == Qt::TextAlignmentRole && (col == ColValue || col == ColSimValue))
        return Qt::AlignCenter;

    // 未运行的 IED 行灰色
    if (role == Qt::ForegroundRole && !pt.running)
        return QColor(Qt::gray);

    return {};
}

bool Simu61850Model::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || role != Qt::EditRole || index.row() >= m_points.size())
        return false;

    int row = index.row();
    int col = index.column();

    if (col == ColSimValue) {
        // 编辑模拟值 = 设置并发送：复用 setYCSimValue（同步 currentValue 并触发 Report）
        setYCSimValue(row, value.toDouble());
        return true;
    }

    return false;
}

Qt::ItemFlags Simu61850Model::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;

    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    // 模拟值列可编辑，但遥信点(pointType==YX)禁止编辑模拟值
    if (index.column() == ColSimValue) {
        int row = index.row();
        // 仅遥测（YC）允许直接编辑模拟值；遥控/遥调走 MMS Write 落地
        if (row >= 0 && row < m_points.size() && m_points[row].pointType == PointType::YC)
            f |= Qt::ItemIsEditable;
    }
    return f;
}

QVariant Simu61850Model::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return {};
    if (orientation == Qt::Horizontal && section >= 0 && section < kHeaders.size())
        return kHeaders.at(section);
    if (orientation == Qt::Vertical)
        return section + 1;
    return {};
}

// ================= 数据加载 =================
void Simu61850Model::loadPoints(QVector<Simu61850Point> points)
{
    // 重载前按 (IED, reference) 缓存运行值，数据来源切换时也不静默清零。
    QHash<QString, Simu61850Point> running;
    running.reserve(m_points.size() * 2);
    for (const auto &point : qAsConst(m_points))
        running.insert(point.iedName + '\n' + point.reference, point);

    const QDateTime now = QDateTime::currentDateTime();
    for (Simu61850Point &point : points) {
        point.quality = 0;
        point.updateTime = now;
        if (point.pointType == PointType::YX || point.pointType == PointType::YK) {
            point.currentValue = false;
            point.simValue = false;
        } else {
            point.currentValue = 0.0;
            point.simValue = 0.0;
        }

        const auto oldIt = running.constFind(point.iedName + '\n' + point.reference);
        if (oldIt != running.constEnd()) {
            point.currentValue = oldIt->currentValue;
            point.simValue = oldIt->simValue;
            point.quality = oldIt->quality;
            point.updateTime = oldIt->updateTime;
            point.running = oldIt->running;
        }
    }

    beginResetModel();
    m_points = std::move(points);

    // 按 IED + reference 排序
    std::sort(m_points.begin(), m_points.end(),
              [](const Simu61850Point &a, const Simu61850Point &b) {
                  if (a.iedName != b.iedName) return a.iedName < b.iedName;
                  return a.reference < b.reference;
              });

    rebuildRefIndex();
    endResetModel();
}

// ================= 值操作 =================
PointAction Simu61850Model::pointAction(int row) const
{
    if (row < 0 || row >= m_points.size())
        return PointAction::Toggle;
    const Simu61850Point &pt = m_points[row];

    // 遥测/遥调：double 赋值/设置
    if (pt.pointType == PointType::YC || pt.pointType == PointType::YT)
        return PointAction::SetValue;
    // 遥控：合闸/分闸（bool 切换）
    if (pt.pointType == PointType::YK)
        return PointAction::Toggle;

    // 遥信：保护功能 LN（P 开头：PTOC/PDIS/PTRC...）或保护动作 DO → 触发
    if (pt.lnClass.startsWith('P', Qt::CaseInsensitive)
        || pt.doName.compare("Op", Qt::CaseInsensitive) == 0
        || pt.doName.compare("Tr", Qt::CaseInsensitive) == 0
        || pt.doName.compare("Str", Qt::CaseInsensitive) == 0)
        return PointAction::Trigger;

    // 其余遥信（断路器位置 Pos 等）默认变位
    return PointAction::Toggle;
}

void Simu61850Model::triggerYX(int row)
{
    if (row < 0 || row >= m_points.size()) return;
    // 已在动作状态：先复位再触发，产生一次完整 0→1 变位（setYXValue 值变化才发 Report）
    if (m_points[row].currentValue.toBool())
        setYXValue(row, false);
    setYXValue(row, true);
}

void Simu61850Model::toggleYX(int row)
{
    if (row < 0 || row >= m_points.size()) return;
    Simu61850Point &pt = m_points[row];
    if (pt.pointType != PointType::YX && pt.pointType != PointType::YK) return;   // 遥信/遥控 bool 落地

    bool oldVal = pt.currentValue.toBool();
    bool newVal = !oldVal;

    pt.currentValue = newVal;
    pt.simValue = newVal;      // 与 setYCSimValue 一致：运行值同步模拟值
    pt.quality = 0;
    pt.updateTime = QDateTime::currentDateTime();

    QModelIndex idx = index(row, ColValue);
    emit dataChanged(idx, idx, {Qt::DisplayRole});

    QModelIndex simIdx = index(row, ColSimValue);
    emit dataChanged(simIdx, simIdx, {Qt::DisplayRole});

    QModelIndex qualityIdx = index(row, ColQuality);
    emit dataChanged(qualityIdx, qualityIdx, {Qt::DisplayRole});

    QModelIndex timeIdx = index(row, ColTime);
    emit dataChanged(timeIdx, timeIdx, {Qt::DisplayRole});

    emit pointChanged(pt.iedName, pt.reference, newVal, 0, pt.updateTime);
}

bool Simu61850Model::setYXValue(int row, bool value, quint8 quality,
                               const QDateTime &timestamp)
{
    if (row < 0 || row >= m_points.size()) return false;
    Simu61850Point &pt = m_points[row];
    if (pt.pointType != PointType::YX && pt.pointType != PointType::YK) return false;

    // 主厂站自动对点要求重复报文也形成一次明确的 Report 触发尝试；即使值、
    // 品质和源时标完全相同，也不能只返回成功却不发 pointChanged。
    const QDateTime effectiveTime = timestamp.isValid() ? timestamp : QDateTime::currentDateTime();

    pt.currentValue = value;
    pt.simValue = value;       // 运行值同步模拟值，保证界面模拟值列一致
    pt.quality = quality;
    pt.updateTime = effectiveTime;

    QModelIndex idx = index(row, ColValue);
    emit dataChanged(idx, idx, {Qt::DisplayRole});

    QModelIndex simIdx = index(row, ColSimValue);
    emit dataChanged(simIdx, simIdx, {Qt::DisplayRole});

    QModelIndex qualityIdx = index(row, ColQuality);
    emit dataChanged(qualityIdx, qualityIdx, {Qt::DisplayRole});

    QModelIndex timeIdx = index(row, ColTime);
    emit dataChanged(timeIdx, timeIdx, {Qt::DisplayRole});

    emit pointChanged(pt.iedName, pt.reference, value, quality, pt.updateTime);
    return true;
}

bool Simu61850Model::setYCSimValue(int row, double value, quint8 quality,
                                  const QDateTime &timestamp)
{
    if (row < 0 || row >= m_points.size()) return false;
    Simu61850Point &pt = m_points[row];
    if (pt.pointType != PointType::YC && pt.pointType != PointType::YT) return false;

    pt.simValue = value;
    pt.currentValue = value;
    pt.quality = quality;
    pt.updateTime = timestamp.isValid() ? timestamp : QDateTime::currentDateTime();

    QModelIndex valIdx = index(row, ColValue);
    emit dataChanged(valIdx, valIdx, {Qt::DisplayRole});

    QModelIndex simIdx = index(row, ColSimValue);
    emit dataChanged(simIdx, simIdx, {Qt::DisplayRole});

    QModelIndex qualityIdx = index(row, ColQuality);
    emit dataChanged(qualityIdx, qualityIdx, {Qt::DisplayRole});

    QModelIndex timeIdx = index(row, ColTime);
    emit dataChanged(timeIdx, timeIdx, {Qt::DisplayRole});

    emit pointChanged(pt.iedName, pt.reference, value, quality, pt.updateTime);
    return true;
}

void Simu61850Model::setCurrentValue(int row, const QVariant &value)
{
    if (row < 0 || row >= m_points.size()) return;
    Simu61850Point &pt = m_points[row];

    QVariant oldVal = pt.currentValue;
    pt.currentValue = value;
    pt.quality = 0;
    pt.updateTime = QDateTime::currentDateTime();

    QModelIndex idx = index(row, ColValue);
    emit dataChanged(idx, idx, {Qt::DisplayRole});

    QModelIndex qualityIdx = index(row, ColQuality);
    emit dataChanged(qualityIdx, qualityIdx, {Qt::DisplayRole});

    QModelIndex timeIdx = index(row, ColTime);
    emit dataChanged(timeIdx, timeIdx, {Qt::DisplayRole});

    if (oldVal != value)
        emit pointChanged(pt.iedName, pt.reference, value, 0, pt.updateTime);
}

void Simu61850Model::setPointQuality(int row, bool bad)
{
    if (row < 0 || row >= m_points.size()) return;
    Simu61850Point &pt = m_points[row];

    const quint8 newQuality = bad ? (pt.quality | 0x20) : (pt.quality & ~0x20);
    if (newQuality == pt.quality) return;

    pt.quality = newQuality;
    pt.updateTime = QDateTime::currentDateTime();

    QModelIndex qIdx = index(row, ColQuality);
    emit dataChanged(qIdx, qIdx, {Qt::DisplayRole});

    QModelIndex timeIdx = index(row, ColTime);
    emit dataChanged(timeIdx, timeIdx, {Qt::DisplayRole});

    emit pointChanged(pt.iedName, pt.reference, pt.currentValue, pt.quality, pt.updateTime);
}

void Simu61850Model::autoStep(int row, double step, double minVal, double maxVal)
{
    if (row < 0 || row >= m_points.size()) return;
    Simu61850Point &pt = m_points[row];
    if (pt.pointType != PointType::YC) return;

    double cur = pt.currentValue.toDouble();
    double next = cur + step;

    // 边界回绕
    if (next > maxVal) next = minVal;
    if (next < minVal) next = maxVal;

    setYCSimValue(row, next);
}

int Simu61850Model::findRowByRef(const QString &ref) const
{
    const auto it = m_refIndex.constFind(ref);
    return (it != m_refIndex.constEnd()) ? it.value() : -1;
}

int Simu61850Model::findRowByP6Ref(const QString &p6Ref) const
{
    if (p6Ref.isEmpty())
        return -1;

    // 归一引用：遥控/遥调落地（ControlOper）携带的 P6 引用是 DO 层
    // （LD/LN$CO$DO），而点表行引用为 LD/LN$CO$DO$（FCDA 无 daName）或
    // LD/LN$CO$DO$stVal，直接比较会漏配导致点表不更新。先剥掉控制叶子
    // （$Oper/$SBOw/$Cancel，普通 MMS Write 可能落到这些节点），再补
    // DO 级尾缀与 stVal 变体统一匹配。
    QString base = p6Ref;
    for (const QString &leaf : {"$Oper", "$SBOw", "$Cancel"}) {
        if (base.endsWith(leaf)) {
            base = base.left(base.size() - leaf.size());
            break;
        }
    }

    // P6 遥测值叶子是 mag.f / cVal.mag.f，点表常写 stVal，两种写法都匹配；
    // 遥调设定值叶子是 setMag.f，点表 FCDA 的 daName 可能只写 setMag（无子属性），
    // 或为空（DO 级引用，如 ...$VRtg），逐级生成候选
    QStringList candidates;
    candidates.append(base);
    if (!base.endsWith('$'))
        candidates.append(base + "$");          // DO 级点表行（FCDA 无 daName）
    candidates.append(base + "$stVal");         // FCDA 带 stVal
    if (base.endsWith("$cVal$mag$f"))
        candidates.append(base.left(base.size() - 11) + "$stVal"); // "$cVal$mag$f" 长 11
    else if (base.endsWith("$mag$f"))
        candidates.append(base.left(base.size() - 6) + "$stVal");   // "$mag$f" 长 6
    else if (base.endsWith("$setMag$f")) {
        const QString doLevel = base.left(base.size() - 8);   // 剥掉 "$setMag$f"
        candidates.append(doLevel + "$setMag");               // daName="setMag"（无 .f）
        candidates.append(doLevel);                           // DO 级（FCDA 无 daName）
        candidates.append(doLevel + "$");                     // DO 级带尾 $
    }

    for (const QString &cand : candidates) {
        // 点表行可能用点号写 SDO 结构（PPV.phsAB），与候选的 $ 分隔归一比较
        const QString candDotted = QString(cand).replace('.', '$');
        const auto exactIt = m_p6RefIndex.constFind(cand);
        if (candDotted != cand) {
            const auto normalizedIt = m_p6RefIndex.constFind(candDotted);
            if (exactIt != m_p6RefIndex.constEnd()
                && normalizedIt != m_p6RefIndex.constEnd()) {
                // 旧实现逐行同时比较两种写法；两者都存在时也必须返回先出现的行。
                return qMin(exactIt.value(), normalizedIt.value());
            }
            if (normalizedIt != m_p6RefIndex.constEnd())
                return normalizedIt.value();
        }
        if (exactIt != m_p6RefIndex.constEnd())
            return exactIt.value();
    }
    return -1;
}

int Simu61850Model::findRowByIedRef(const QString &ied, const QString &ref) const
{
    const auto it = m_iedRefIndex.constFind(ied + '\n' + ref);
    return it != m_iedRefIndex.constEnd() ? it.value() : -1;
}

// 重建 reference → 行号索引；重复引用保留首次出现的行（与旧线性查找语义一致）
void Simu61850Model::rebuildRefIndex()
{
    m_refIndex.clear();
    m_p6RefIndex.clear();
    m_iedRefIndex.clear();
    m_refIndex.reserve(m_points.size() * 2);
    m_p6RefIndex.reserve(m_points.size() * 4);
    m_iedRefIndex.reserve(m_points.size() * 2);
    for (int i = 0; i < m_points.size(); ++i) {
        const Simu61850Point &point = m_points.at(i);
        const QString &ref = point.reference;
        if (!ref.isEmpty() && !m_refIndex.contains(ref))
            m_refIndex.insert(ref, i);
        if (!ref.isEmpty() && !m_p6RefIndex.contains(ref))
            m_p6RefIndex.insert(ref, i);
        const QString stripped = ref.startsWith(point.iedName)
            ? ref.mid(point.iedName.size()) : ref;
        if (!stripped.isEmpty() && !m_p6RefIndex.contains(stripped))
            m_p6RefIndex.insert(stripped, i);
        const QString iedRef = point.iedName + '\n' + ref;
        if (!ref.isEmpty() && !m_iedRefIndex.contains(iedRef))
            m_iedRefIndex.insert(iedRef, i);
    }
}

int Simu61850Model::yxCount() const
{
    int cnt = 0;
    for (const auto &pt : m_points)
        if (pt.pointType == PointType::YX) cnt++;
    return cnt;
}

int Simu61850Model::ycCount() const
{
    int cnt = 0;
    for (const auto &pt : m_points)
        if (pt.pointType == PointType::YC) cnt++;
    return cnt;
}

void Simu61850Model::applyP6Descs(const QMap<QString, QString> &p6Descs)
{
    // P6 DO 引用（$ 分隔）经 findRowByP6Ref 匹配点表行，覆盖描述并刷新名称列
    for (auto it = p6Descs.cbegin(); it != p6Descs.cend(); ++it) {
        const int row = findRowByP6Ref(it.key());
        if (row < 0)
            continue;
        Simu61850Point &pt = m_points[row];
        if (pt.desc == it.value())
            continue;
        pt.desc = it.value();
        emit dataChanged(index(row, ColName), index(row, ColName));
    }
}

void Simu61850Model::applyDoiDescs(const QMap<QString, QString> &doiDescs)
{
    if (doiDescs.isEmpty())
        return;
    // 点表引用 = IEDLD/LN$FC$DO$DA，使用完整域隔离不同 IED 的同名 DO。
    for (int i = 0; i < m_points.size(); ++i) {
        Simu61850Point &pt = m_points[i];
        const QString &ref = pt.reference;
        const int slash = ref.indexOf('/');
        if (slash < 0)
            continue;
        const QString ldFull = ref.left(slash);              // IED+LDInst
        const int dollar = ref.indexOf('$', slash);
        if (dollar < 0)
            continue;
        const QString lnName = ref.mid(slash + 1, dollar - slash - 1);   // LN（含 prefix）
        const QString afterFc = ref.mid(dollar + 1);         // FC$DO$DA
        const int dollar2 = afterFc.indexOf('$');
        if (dollar2 < 0)
            continue;
        const QString topDo = afterFc.mid(dollar2 + 1).section('$', 0, 0);  // 顶级 DO
        const QString key = ldFull + "/" + lnName + "." + topDo;
        auto it = doiDescs.constFind(key);
        if (it == doiDescs.constEnd() || pt.desc == it.value())
            continue;
        pt.desc = it.value();
        emit dataChanged(index(i, ColName), index(i, ColName));
    }
}

QStringList Simu61850Model::uniqueIEDNames() const
{
    QSet<QString> names;
    for (const auto &pt : m_points)
        if (!pt.iedName.isEmpty()) names.insert(pt.iedName);
    QStringList list = names.values();
    list.sort();
    return list;
}

QStringList Simu61850Model::uniqueFCs() const
{
    QSet<QString> fcs;
    for (const auto &pt : m_points)
        if (!pt.fc.isEmpty()) fcs.insert(pt.fc);
    QStringList list = fcs.values();
    list.sort();
    return list;
}

void Simu61850Model::setIedRunningStates(bool serverRunning,
                                         const QSet<QString> &connectedIeds)
{
    int changedRangeStart = -1;
    int changedRangeEnd = -1;
    const auto notifyChangedRange = [this, &changedRangeStart, &changedRangeEnd]() {
        if (changedRangeStart < 0)
            return;
        // 连接只改变灰显，不改变显示值/排序/筛选条件。
        emit dataChanged(index(changedRangeStart, 0), index(changedRangeEnd, ColCount - 1),
                         {Qt::ForegroundRole});
        changedRangeStart = -1;
        changedRangeEnd = -1;
    };

    for (int i = 0; i < m_points.size(); ++i) {
        Simu61850Point &pt = m_points[i];
        const bool running = serverRunning && connectedIeds.contains(pt.iedName);
        if (pt.running == running)
            continue;

        pt.running = running;
        if (changedRangeStart < 0) {
            changedRangeStart = i;
            changedRangeEnd = i;
        } else if (i == changedRangeEnd + 1) {
            changedRangeEnd = i;
        } else {
            notifyChangedRange();
            changedRangeStart = i;
            changedRangeEnd = i;
        }
    }
    notifyChangedRange();
}

void Simu61850Model::setIedRunningState(const QString &iedName, bool running)
{
    // loadPoints 保证 IED + reference 排序；二分定位后只遍历当前 IED 的点。
    const auto first = std::lower_bound(m_points.cbegin(), m_points.cend(), iedName,
        [](const Simu61850Point &point, const QString &name) { return point.iedName < name; });
    int changedStart = -1;
    int changedEnd = -1;
    for (int row = int(first - m_points.cbegin()); row < m_points.size(); ++row) {
        auto &point = m_points[row];
        if (point.iedName != iedName)
            break;
        if (point.running == running)
            continue;
        point.running = running;
        if (changedStart < 0)
            changedStart = row;
        changedEnd = row;
    }
    if (changedStart >= 0) {
        emit dataChanged(index(changedStart, 0), index(changedEnd, ColCount - 1),
                         {Qt::ForegroundRole});
    }
}

void Simu61850Model::resetAllYX(bool onlyRunning)
{
    for (int i = 0; i < m_points.size(); ++i) {
        if (onlyRunning && !m_points[i].running) continue;   // 未连接 IED 的点不动
        if (m_points[i].pointType == PointType::YX && m_points[i].currentValue.toBool()) {
            m_points[i].currentValue = false;
            m_points[i].simValue = false;
            m_points[i].quality = 0;
            m_points[i].updateTime = QDateTime::currentDateTime();

            QModelIndex idx = index(i, ColValue);
            emit dataChanged(idx, idx, {Qt::DisplayRole});

            QModelIndex simIdx = index(i, ColSimValue);
            emit dataChanged(simIdx, simIdx, {Qt::DisplayRole});

            QModelIndex qualityIdx = index(i, ColQuality);
            emit dataChanged(qualityIdx, qualityIdx, {Qt::DisplayRole});

            QModelIndex timeIdx = index(i, ColTime);
            emit dataChanged(timeIdx, timeIdx, {Qt::DisplayRole});

            emit pointChanged(m_points[i].iedName, m_points[i].reference, false, 0,
                              m_points[i].updateTime);
        }
    }
}

void Simu61850Model::resetAllValues(bool onlyRunning)
{
    for (int i = 0; i < m_points.size(); ++i) {
        Simu61850Point &pt = m_points[i];
        if (onlyRunning && !pt.running) continue;   // 未连接 IED 的点不动
        QVariant oldVal = pt.currentValue;
        if (pt.pointType == PointType::YX) {
            pt.currentValue = false;
            pt.simValue = false;
        } else {
            pt.currentValue = 0.0;
            pt.simValue = 0.0;
        }
        pt.quality = 0;
        pt.updateTime = QDateTime::currentDateTime();

        QModelIndex idx = index(i, ColValue);
        emit dataChanged(idx, idx, {Qt::DisplayRole});

        QModelIndex simIdx = index(i, ColSimValue);
        emit dataChanged(simIdx, simIdx, {Qt::DisplayRole});

        QModelIndex qualityIdx = index(i, ColQuality);
        emit dataChanged(qualityIdx, qualityIdx, {Qt::DisplayRole});

        QModelIndex timeIdx = index(i, ColTime);
        emit dataChanged(timeIdx, timeIdx, {Qt::DisplayRole});

        if (oldVal != pt.currentValue)
            emit pointChanged(pt.iedName, pt.reference, pt.currentValue, 0, pt.updateTime);
    }
}

void Simu61850Model::clear()
{
    beginResetModel();
    m_points.clear();
    m_refIndex.clear();
    m_p6RefIndex.clear();
    m_iedRefIndex.clear();
    endResetModel();
}
