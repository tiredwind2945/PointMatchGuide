#pragma once

#include <QObject>
#include <QStandardItem>
#include "scdparser.h"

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

public slots:
    void process() {
        ScdParser parser;

        emit progressText("正在解析 SCD 文件...");

        if (parser.parse(m_filePath)) {
            // 获取Substation信息（如果有的话）
            QVector<SubstationInfo> ls_substation = parser.getSubstations();
            if(!ls_substation.isEmpty()) {
                SubstationInfo sub = ls_substation.first();
                emit sendSubstationName(sub.name);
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
                
                // auto tree_item = new QStandardItem(ied.name + " - " + ls_ip.join(","));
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
                    // pointMap["desc"] = p.desc;
                    pointMap["ref"] = p.reference;
                    pointList.append(pointMap);
                }
                data_map["point"] = pointList;
                tree_item->setData(data_map);
                emit appendIED(tree_item);
            }
        }

        bool ok = parser.parse(m_filePath);
        if (!ok) {
            emit finished(false, "SCD解析失败");
            return;
        }

        emit progressText("解析完成");
        emit finished(true, "");
    }

private:
    QString m_filePath;
};
