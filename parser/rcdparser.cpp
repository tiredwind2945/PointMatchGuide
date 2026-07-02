#include "rcdparser.h"
#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QSet>
#include <QRegularExpression>

bool RcdParser::isValidFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }

    QTextStream in(&file);
    // Qt5 默认 UTF-8，Qt6 已移除 setCodec
    // in.setCodec("UTF-8");

    int lineCount = 0;
    while (!in.atEnd() && lineCount < 1000) {
        QString line = in.readLine().trimmed();
        if (line.startsWith("<!Entity=RCD", Qt::CaseInsensitive)) {
            return true;
        }
        if (line == "<遥信转发信息>" || line == "<遥测转发信息>") {
            return true;
        }
        lineCount++;
    }
    
    return false;
}

bool RcdParser::parse(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Open failed:" << filePath;
        return false;
    }

    QTextStream in(&file);
    // Qt5 默认 UTF-8，Qt6 已移除 setCodec
    // in.setCodec("UTF-8");

    m_yxList.clear();
    m_ycList.clear();
    m_generateMap.clear();
    m_participateMap.clear();

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();

        if (line.isEmpty())
            continue;

        if (line == "<遥信转发信息>") {
            m_currentSection = YX;
            m_headers.clear();
            continue;
        }
        if (line == "<遥测转发信息>") {
            m_currentSection = YC;
            m_headers.clear();
            continue;
        }
        if (line == "<合并计算生成量>") {
            m_currentSection = Generate;
            m_headers.clear();
            continue;
        }
        if (line == "<合并计算参与量信息>") {
            m_currentSection = Participate;
            m_headers.clear();
            continue;
        }

        if (line.startsWith("</")) {
            m_currentSection = None;
            continue;
        }

        if (line.startsWith("@")) {
            parseHeader(line);
            continue;
        }

        if (line.startsWith("#")) {
            parseData(line);
            continue;
        }
    }

    file.close();

    expandAllMergedReferences();

    return true;
}

void RcdParser::parseHeader(const QString& line)
{
    QString headerLine = line.mid(1).trimmed();
    m_headers = headerLine.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
}

void RcdParser::parseData(const QString& line)
{
    QString _line = line.mid(1).trimmed();
    QStringList cols = _line.split("\t");

    if (cols.size() < m_headers.size())
        return;

    if (m_currentSection == YX) {
        YXInfo info;
        info.sn = cols[0].toInt();
        info.yxNo = cols[1].toInt();
        info.reference = cols[2].trimmed();
        info.des = cols[3];
        info.alias = cols[4];
        info.type = cols[5];
        info.negative = cols[6];
        info.timeTag = (cols[7] == "true");
        info.priv = cols[8];
        m_yxList.append(info);
        return;
    }

    if (m_currentSection == YC) {
        YCInfo info;
        info.sn = cols[0].toInt();
        info.ycNo = cols[1].toInt();
        info.reference = cols[2].trimmed();
        info.des = cols[3];
        info.alias = cols[4];
        info.type = cols[5];
        info.timeTag = (cols[6] == "true");
        info.factor = cols[7].toDouble();
        info.offset = cols[8].toDouble();
        info.threshold = cols[9].toDouble();
        info.priv = cols[10];
        m_ycList.append(info);
        return;
    }

    if (m_currentSection == Generate) {
        if (cols.size() >= 7) {
            QString alias = cols[3].trimmed();
            QString expression = cols[4].trimmed();
            if (!alias.isEmpty())
                m_generateMap.insert(alias, expression);
        }
        return;
    }

    if (m_currentSection == Participate) {
        if (cols.size() >= 4) {
            QString alias = cols[3].trimmed();
            QString reference = cols[1].trimmed();
            if (!alias.isEmpty() && !reference.isEmpty())
                m_participateMap.insert(alias, reference);
        }
        return;
    }
}

void RcdParser::expandAllMergedReferences()
{
    for (auto &yx : m_yxList) {
        QSet<QString> visited;
        resolveAlias(yx.reference, yx.mergedReferences, visited);
    }

    for (auto &yc : m_ycList) {
        QSet<QString> visited;
        resolveAlias(yc.reference, yc.mergedReferences, visited);
    }
}

void RcdParser::resolveAlias(const QString &alias, QStringList &result, QSet<QString> &visited)
{
    if (visited.contains(alias))
        return;

    visited.insert(alias);

    if (!m_generateMap.contains(alias))
        return;

    QString expression = m_generateMap.value(alias);
    if (expression.isEmpty())
        return;

    auto ls_expression = expression.split("|", Qt::SkipEmptyParts);
    for (const QString &part : ls_expression) {
        QString token = part.trimmed().toUpper();
        if (token.isEmpty())
            continue;
        
        // 先查参与量
        if (m_participateMap.contains(token))
        {
            QList<QString> refs = m_participateMap.values(token);
            for (const QString &ref : refs)
                result.append(ref);

            continue;
        }

        // 再查生成量（递归）
        if (m_generateMap.contains(token))
            resolveAlias(token, result, visited);
    }

    // 给result去重
    if(result.size() > 0){
        QSet<QString> uniqueSet = result.toSet();
        result = uniqueSet.toList();
    }
}