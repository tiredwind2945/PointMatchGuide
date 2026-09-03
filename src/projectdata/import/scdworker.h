#pragma once

#include <QObject>
#include <QSet>
#include <QStandardItem>
#include <QDebug>
#include "integration/powercomm/dataparsers.h"

class ScdWorker : public QObject
{
    Q_OBJECT
public:
    explicit ScdWorker(const QString& filePath)
        : m_filePath(filePath) {}

signals:
    void finished(bool ok, QString errorMsg);
    void progressText(const QString& text);

    void appendIED(QStandardItem *tree_item);
    void sendSubstationName(const QString &name);
    void validationResult(QVector<ScdValidationItem> items);

    // ---- 解析后的完整 IED 数据（用于写入数据库 ied / point 表）----
    void iedDataParsed(const QVector<IEDInfo> &iedList);

    // ---- SCD 版本信息（用于回填数据库 project_file 表）----
    void scdVersionInfo(const ScdVersionInfo &info);

    // ---- 工程元数据（用于写入数据库 project 表）----
    void substationReady(const QString &name, const QString &desc);
    void iedManufacturers(const QStringList &manufacturers);

public slots:
    void process() {
        qDebug() << "=== ScdWorker::process started, file:" << m_filePath;
        ScdParser parser;

        emit progressText("正在解析 SCD 文件...");

        const bool ok = parser.parse(m_filePath).isSuccess();
        qDebug() << "=== ScdWorker::process parse result:" << ok;
        if (!ok) {
            emit finished(false, "SCD解析失败");
            return;
        }

        // SCD 版本/谱系信息（命名空间/Edition/Header 版本），供写库回填
        emit scdVersionInfo(parser.scdVersionInfo());

        // 获取Substation信息（如果有的话）
        QVector<SubstationInfo> ls_substation = parser.getSubstations();
        if(!ls_substation.isEmpty()) {
            SubstationInfo sub = ls_substation.first();
            emit sendSubstationName(sub.name);
            emit substationReady(sub.name, sub.desc);   // 用于写入数据库
        }

        // 获取IED列表并填充树模型
        QVector<IEDInfo> ls_ied = parser.getIED();
        if(ls_ied.isEmpty()) {
            emit progressText("SCD文件解析成功，但未找到IED数据！");
        }
        for (const auto &ied : ls_ied) {
            QStringList ls_ip;
            for (const auto& ap : ied.accessPoints) {
                ls_ip.append(ap.ip);
            }
            
            auto tree_item = new QStandardItem(ied.name);
            tree_item->setToolTip(QString("制造商: %1\n描述: %2").arg(ied.manufacturer, ied.desc));

            QVariantMap data_map;
            data_map["name"] = ied.name;
            data_map["ip"] = ls_ip;
            data_map["manufacturer"] = ied.manufacturer;
            data_map["desc"] = ied.desc;

            QVariantList pointList;
            for (const Point &p : ied.points) {
                QVariantMap pointMap;
                pointMap["ldInst"] = p.ldInst;
                pointMap["lnClass"] = p.lnClass;
                pointMap["lnInst"] = p.lnInst;
                pointMap["doName"] = p.doName;
                pointMap["daName"] = p.daName;
                pointMap["fc"] = p.fc;
                pointMap["ref"] = p.reference;
                pointList.append(pointMap);
            }
            data_map["point"] = pointList;
            tree_item->setData(data_map);
            emit appendIED(tree_item);
        }

        // 收集去重后的厂商列表（用于写入数据库 project.manufacturer）
        {
            QSet<QString> uniqueManufacturers;
            for (const auto &ied : ls_ied) {
                if (!ied.manufacturer.isEmpty())
                    uniqueManufacturers.insert(ied.manufacturer);
            }
            if (!uniqueManufacturers.isEmpty())
                emit iedManufacturers(uniqueManufacturers.values());
        }

        // 发出完整 IED 数据（用于写入数据库 ied / point 表）
        qDebug() << "=== ScdWorker: emitting iedDataParsed, IED count:" << ls_ied.size();
        emit iedDataParsed(ls_ied);

        // 详细校验
        emit progressText("正在校验 SCD 内容...");
        auto validationItems = parser.validate();
        qDebug() << "=== ScdWorker: validation items:" << validationItems.size();
        emit validationResult(validationItems);

        emit progressText("解析完成");
        qDebug() << "=== ScdWorker: emitting finished(true)";
        emit finished(true, "");
    }

private:
    QString m_filePath;
};
