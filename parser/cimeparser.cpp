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

bool CIMEParser::parseFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qCritical() << "open failed:" << file.errorString();
        return false;
    }

    QTextStream in(&file);
    QString currentBlock;
    bool inBlock = false;

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty())
            continue;

        if (line == "<Substation::SB>" ||
            line == "<FesYC::SB>" ||
            line == "<FesYX::SB>") {
            currentBlock = line.mid(1, line.length() - 2);
            inBlock = true;
            continue;
        }

        if (inBlock && line == "</" + currentBlock + ">") {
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
            sub.mRID = f[1].trimmed();
            sub.name = f[2].trimmed();
            sub.pathName = f[3].trimmed();
            if (sub.pathName == "NULL")
                sub.pathName.clear();

            m_substations.insert(sub.mRID, sub);
        }
        else if (currentBlock == "FesYC::SB") {
            if (f.size() < 8)
                continue;

            QString subMRID = f[3].trimmed();
            if (!m_substations.contains(subMRID))
                continue;

            FesPoint p;
            p.mRID = f[1].trimmed();
            p.name = f[5].trimmed();
            p.factor1 = f[6].toDouble();
            p.base = f[7].toDouble();

            m_substations[subMRID].ycPoints.append(p);
        }
        else if (currentBlock == "FesYX::SB") {
            if (f.size() < 8)
                continue;

            QString subMRID = f[3].trimmed();
            if (!m_substations.contains(subMRID))
                continue;

            FesPoint p;
            p.mRID = f[1].trimmed();
            p.name = f[5].trimmed();
            p.factor1 = f[6].toDouble();
            p.base = f[7].toDouble();

            m_substations[subMRID].yxPoints.append(p);
        }
    }

    return true;
}
