#include "cimeparser.h"

#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QDebug>

CIMEParser::CIMEParser(QObject *parent)
    : QObject(parent)
{
}

const QMap<QString, Substation>& CIMEParser::substations() const
{
    return m_substations;
}

bool CIMEParser::isValidFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    auto checkEnc = [&](const QString &enc) -> bool {
        if (!file.seek(0)) return false;
        QTextStream in(&file);
        in.setCodec(enc.toUtf8().constData());
        int lineCount = 0;
        while (!in.atEnd() && lineCount < 500) {
            QString line = in.readLine().trimmed();
            if (line.contains("<Substation::SB>") ||
                line.contains("<FesYC::SB>") ||
                line.contains("<FesYX::SB>")) {
                return true;
            }
            lineCount++;
        }
        return false;
    };

    if (checkEnc("UTF-8")) return true;
    if (checkEnc("GBK"))   return true;
    if (checkEnc("GB18030")) return true;
    return false;
}

bool CIMEParser::parseFile(const QString &filePath, QString *errorOut)
{
    m_substations.clear();

    // 先试 UTF-8
    if (tryParse(filePath, "UTF-8"))
        return true;

    // UTF-8 失败，尝试 GBK/GB18030 编码
    qDebug() << "CIME UTF-8 parse gave no data, trying GBK:" << filePath;
    if (tryParse(filePath, "GBK"))
        return true;

    if (tryParse(filePath, "GB18030"))
        return true;

    if (errorOut)
        *errorOut = "无法解析文件（UTF-8/GBK/GB18030 均失败）";
    return false;
}

bool CIMEParser::tryParse(const QString &filePath, const QString &encoding)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }

    QTextStream in(&file);
    in.setCodec(encoding.toUtf8().constData());

    QString currentBlock;
    bool inBlock = false;
    int parsedCount = 0;

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty())
            continue;

        // 区块头（匹配包含关键字即可，不拘泥于完全相等）
        if (line.contains("<Substation::SB>")) {
            currentBlock = "Substation::SB";
            inBlock = true;
            continue;
        }
        if (line.contains("<FesYC::SB>")) {
            currentBlock = "FesYC::SB";
            inBlock = true;
            continue;
        }
        if (line.contains("<FesYX::SB>")) {
            currentBlock = "FesYX::SB";
            inBlock = true;
            continue;
        }

        // 区块尾
        if (inBlock && line.contains("</" + currentBlock + ">")) {
            currentBlock.clear();
            inBlock = false;
            continue;
        }

        if (!inBlock || line.startsWith("@") || line.startsWith("//"))
            continue;

        if (!line.startsWith("#"))
            continue;

        line.remove(0, 1);
        QStringList f = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);

        if (currentBlock == "Substation::SB") {
            if (f.size() < 4)
                continue;

            Substation sub;
            sub.mRID = f.value(1).trimmed();
            sub.name = f.value(2).trimmed();
            sub.pathName = f.value(3).trimmed();
            if (sub.pathName == "NULL")
                sub.pathName.clear();

            m_substations.insert(sub.mRID, sub);
            parsedCount++;
        }
        else if (currentBlock == "FesYC::SB") {
            if (f.size() < 8)
                continue;

            QString subMRID = f.value(3).trimmed();
            if (!m_substations.contains(subMRID))
                continue;

            FesPoint p;
            p.mRID = f.value(1).trimmed();
            p.name = f.value(5).trimmed();
            p.factor1 = f.value(6).toDouble();
            p.base = f.value(7).toDouble();

            m_substations[subMRID].ycPoints.append(p);
            parsedCount++;
        }
        else if (currentBlock == "FesYX::SB") {
            if (f.size() < 8)
                continue;

            QString subMRID = f.value(3).trimmed();
            if (!m_substations.contains(subMRID))
                continue;

            FesPoint p;
            p.mRID = f.value(1).trimmed();
            p.name = f.value(5).trimmed();
            p.factor1 = f.value(6).toDouble();
            p.base = f.value(7).toDouble();

            m_substations[subMRID].yxPoints.append(p);
            parsedCount++;
        }
    }

    file.close();
    return parsedCount > 0;
}
