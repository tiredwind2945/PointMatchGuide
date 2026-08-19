#include "rcdparser.h"
#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QSet>
#include <QRegularExpression>

static const QStringList KNOWN_SECTIONS = {
    "遥信转发信息", "遥测转发信息", "遥控转发信息", "遥调转发信息",
    "合并计算生成量", "合并计算参与量信息"
};

bool RcdParser::isValidFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    // RCD 实体标识为 ASCII，与文件采用 UTF-8、GBK 或 GB18030 无关。
    // UI 线程只读取文件头并做字节判断；完整内容和编码识别交给后台解析线程，
    // 避免点击导入时在主线程构造整文件 QString/QStringList。
    constexpr qint64 HEADER_BYTES = 64 * 1024;
    return file.read(HEADER_BYTES).contains("<!Entity=RCD");
}

bool RcdParser::parse(const QString& filePath)
{
    // 递归尝试编码
    auto tryParse = [&](const QString &enc) -> bool {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return false;

        QTextStream in(&file);
        in.setCodec(enc.toUtf8().constData());

        m_yxList.clear();
        m_ycList.clear();
        m_ykList.clear();
        m_ytList.clear();
        m_generateMap.clear();
        m_participateMap.clear();
        m_currentSection = None;
        int parsedCount = 0;

        while (!in.atEnd()) {
            QString line = in.readLine().trimmed();
            if (line.isEmpty())
                continue;

            // 区块头（排除闭合标签，避免 </xxx> 被误匹配为开标签）
            if (line.contains("遥信转发信息") && !line.contains("</")) {
                m_currentSection = YX; m_headers.clear(); continue;
            }
            if (line.contains("遥测转发信息") && !line.contains("</")) {
                m_currentSection = YC; m_headers.clear(); continue;
            }
            if (line.contains("遥控转发信息") && !line.contains("</")) {
                m_currentSection = YK; m_headers.clear(); continue;
            }
            if (line.contains("遥调转发信息") && !line.contains("</")) {
                m_currentSection = YT; m_headers.clear(); continue;
            }
            if (line.contains("合并计算生成量") && !line.contains("</")) {
                m_currentSection = Generate; m_headers.clear(); continue;
            }
            if (line.contains("合并计算参与量信息") && !line.contains("</")) {
                m_currentSection = Participate; m_headers.clear(); continue;
            }

            // 区块尾（匹配已知节名）
            if (line.contains("</")) {
                bool knownClose = false;
                for (const QString &sec : KNOWN_SECTIONS) {
                    if (line.contains("</" + sec + ">")) {
                        knownClose = true;
                        break;
                    }
                }
                if (knownClose) {
                    m_currentSection = None;
                    continue;
                }
            }

            if (line.startsWith("@")) {
                parseHeader(line);
                continue;
            }
            if (line.startsWith("#")) {
                if (parseData(line))
                    parsedCount++;
                continue;
            }
        }

        file.close();
        return parsedCount > 0;
    };

    if (tryParse("UTF-8"))    { expandAllMergedReferences(); return true; }
    if (tryParse("GBK"))      { expandAllMergedReferences(); return true; }
    if (tryParse("GB18030"))  { expandAllMergedReferences(); return true; }

    qWarning() << "RCD parse failed for all encodings:" << filePath;
    return false;
}

void RcdParser::parseHeader(const QString& line)
{
    QString headerLine = line.mid(1).trimmed();
    m_headers = headerLine.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
}

bool RcdParser::parseData(const QString& line)
{
    QString _line = line.mid(1).trimmed();

    // 优先 Tab 分隔；若 Tab 列数不足，尝试空白分隔
    QStringList cols = _line.split("\t");
    if (cols.size() < m_headers.size())
        cols = _line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    if (cols.size() < m_headers.size())
        return false;

    if (m_currentSection == YX) {
        YXInfo info;
        info.sn = cols.value(0).toInt();
        info.yxNo = cols.value(1).toInt();
        info.reference = cols.value(2).trimmed();
        info.des = cols.value(3);
        info.alias = cols.value(4);
        info.type = cols.value(5);
        info.negative = cols.value(6);
        info.timeTag = (cols.value(7) == "true");
        info.priv = cols.value(8);
        m_yxList.append(info);
        return true;
    }

    if (m_currentSection == YC) {
        YCInfo info;
        info.sn = cols.value(0).toInt();
        info.ycNo = cols.value(1).toInt();
        info.reference = cols.value(2).trimmed();
        info.des = cols.value(3);
        info.alias = cols.value(4);
        info.type = cols.value(5);
        info.timeTag = (cols.value(6) == "true");
        info.factor = cols.value(7).toDouble();
        info.offset = cols.value(8).toDouble();
        info.threshold = cols.value(9).toDouble();
        info.priv = cols.value(10);
        m_ycList.append(info);
        return true;
    }

    if (m_currentSection == YK) {
        YKInfo info;
        info.sn = cols.value(0).toInt();
        info.ykNo = cols.value(1).toInt();
        info.reference = cols.value(2).trimmed();
        info.des = cols.value(3);
        info.type = cols.value(4);
        info.overtime = cols.value(5).toInt();
        info.controlMode = cols.value(6);
        info.associatedLockPoint = cols.value(7);
        info.associatedLockState = cols.value(8);
        info.priv = cols.value(9);
        m_ykList.append(info);
        return true;
    }

    if (m_currentSection == YT) {
        YTInfo info;
        info.sn = cols.value(0).toInt();
        info.ytNo = cols.value(1).toInt();
        info.reference = cols.value(2).trimmed();
        info.des = cols.value(3);
        info.type = cols.value(4);
        info.factor = cols.value(5).toDouble();
        info.offset = cols.value(6).toDouble();
        info.overtime = cols.value(7).toInt();
        info.controlMode = cols.value(8);
        info.associatedPoint = cols.value(9);
        info.priv = cols.value(10);
        m_ytList.append(info);
        return true;
    }

    if (m_currentSection == Generate) {
        if (cols.size() >= 7) {
            QString alias = cols.value(3).trimmed();
            QString expression = cols.value(4).trimmed();
            if (!alias.isEmpty())
                m_generateMap.insert(alias, expression);
        }
        return true;
    }

    if (m_currentSection == Participate) {
        if (cols.size() >= 4) {
            QString alias = cols.value(3).trimmed();
            QString reference = cols.value(1).trimmed();
            if (!alias.isEmpty() && !reference.isEmpty())
                m_participateMap.insert(alias, reference);
        }
        return true;
    }

    return false;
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
    if (visited.contains(alias)) {
        qWarning() << "RCD merge reference cycle detected:" << alias;
        return;
    }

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

        if (m_participateMap.contains(token)) {
            QList<QString> refs = m_participateMap.values(token);
            for (const QString &ref : refs)
                result.append(ref);
            continue;
        }

        if (m_generateMap.contains(token))
            resolveAlias(token, result, visited);
    }

    if (!result.isEmpty()) {
        result = QSet<QString>(result.begin(), result.end()).values();
    }
}
