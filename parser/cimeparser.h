#pragma once

#include <QObject>
#include <QString>
#include <QMap>
#include <QList>

/**
 * CIMEParser
 * 解析 CIME 文本文件中的：
 *   <Substation::SB>
 *   <FesYC::SB>
 *   <FesYX::SB>
 *
 * 生成结构：
 *   Substation
 *      ├─ FesYC points
 *      └─ FesYX points
 */

// 一个量测点（YC / YX 共用）
struct FesPoint
{
    QString mRID;
    QString name;
    double factor1 = 0.0;
    double base = 0.0;
};

// 一个厂站，下面挂 YC / YX
struct Substation
{
    QString mRID;
    QString name;
    QString pathName;

    QList<FesPoint> ycPoints;
    QList<FesPoint> yxPoints;
};


class CIMEParser : public QObject
{
    Q_OBJECT
public:
    explicit CIMEParser(QObject *parent = nullptr);

    bool parseFile(const QString &filePath);

    const QMap<QString, Substation>& substations() const;

private:
    QMap<QString, Substation> m_substations;   // key = Substation mRID
};
