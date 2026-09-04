#include "scdvalidator.h"
#include "projectdata/matching/refmatcher.h"
#include <QSet>
#include <QDebug>

ScdValidator::ScdValidator(const QVector<IEDInfo> &ieds)
    : m_ieds(ieds)
{
}

void ScdValidator::validate(ValidateResult &result)
{
    result.addInfo("SCD", "SCD000", "开始校核",
                   QString("共 %1 个 IED").arg(m_ieds.size()));

    checkIedNameDuplicate(result);
    checkIedIpDuplicate(result);
    checkAccessPoint(result);
    checkReferenceDuplicate(result);
    checkFcValid(result);
}

void ScdValidator::checkIedNameDuplicate(ValidateResult &result)
{
    QSet<QString> names;
    for (const auto &ied : m_ieds) {
        if (names.contains(ied.name)) {
            result.addError("SCD", "SCD001", "IED 名称重复",
                            QString("IED \"%1\" 名称重复").arg(ied.name),
                            ied.name, "请检查 SCD 文件，确保 IED name 唯一");
        } else {
            names.insert(ied.name);
        }
    }
    if (names.size() == m_ieds.size())
        result.addInfo("SCD", "SCD001", "IED 名称唯一",
                       QString("共 %1 个 IED，名称均唯一").arg(m_ieds.size()));
}

void ScdValidator::checkIedIpDuplicate(ValidateResult &result)
{
    QSet<QString> ips[2]; // A/B网分别检查，隔离网络允许复用同一地址。
    int dupCount = 0;
    for (const auto &ied : m_ieds) {
        for (const auto &ap : ied.accessPoints) {
            const QStringList addresses = {ap.ip.trimmed(), ap.ipB.trimmed()};
            for (int network = 0; network < addresses.size(); ++network) {
                const QString &ip = addresses[network];
                if (ip.isEmpty()) continue;
                if (ips[network].contains(ip)) {
                    result.addWarning("SCD", "SCD002", "IED IP 重复",
                                      QString("IED \"%1\" %2网 IP %3 重复")
                                          .arg(ied.name, network == 0 ? "A" : "B", ip),
                                      ied.name, "请检查通信配置");
                    dupCount++;
                } else {
                    ips[network].insert(ip);
                }
            }
        }
    }
    if (dupCount == 0)
        result.addInfo("SCD", "SCD002", "IED IP 唯一", "所有 IED IP 均无重复");
}

void ScdValidator::checkAccessPoint(ValidateResult &result)
{
    for (const auto &ied : m_ieds) {
        if (ied.accessPoints.isEmpty()) {
            result.addError("SCD", "SCD003", "AccessPoint 缺失",
                            QString("IED \"%1\" 没有 AccessPoint，无法通信")
                                .arg(ied.name),
                            ied.name, "SCD 中该 IED 必须包含至少一个 AccessPoint");
        }
    }
}

void ScdValidator::checkReferenceDuplicate(ValidateResult &result)
{
    QSet<QString> refs;
    int dupCount = 0;
    for (const auto &ied : m_ieds) {
        for (const auto &pt : ied.points) {
            if (refs.contains(pt.reference)) {
                result.addWarning("SCD", "SCD004", "Reference 重复",
                                  QString("Reference \"%1\" 重复").arg(pt.reference),
                                  pt.reference, "请检查 SCD 数据模型");
                dupCount++;
            } else {
                refs.insert(pt.reference);
            }
        }
    }
    if (dupCount == 0)
        result.addInfo("SCD", "SCD004", "Reference 唯一", "所有 Reference 均无重复");
}

void ScdValidator::checkFcValid(ValidateResult &result)
{
    for (const auto &ied : m_ieds) {
        for (const auto &pt : ied.points) {
            const QString fc = pt.fc.trimmed();
            if (fc.isEmpty() || !RefMatcher::isKnownFc(fc)) {
                result.addWarning("SCD", "SCD005", "FC 不合法",
                                  QString("IED \"%1\" Reference \"%2\" FC=\"%3\" 不是标准 FC")
                                      .arg(ied.name, pt.reference, pt.fc),
                                  pt.reference, "请检查 SCD 数据模型");
            }
        }
    }
}
