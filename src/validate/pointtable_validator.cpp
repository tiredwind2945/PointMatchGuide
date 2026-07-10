#include "pointtable_validator.h"
#include "parser/xlsxparser.h"
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QDebug>

PointTableValidator::PointTableValidator(const QString &filePath)
    : m_filePath(filePath)
{
}

void PointTableValidator::validate(ValidateResult &result)
{
    result.addInfo("PointTable", "PT000", "开始校核",
                   QString("文件: %1").arg(QFileInfo(m_filePath).fileName()));

    checkFileExists(result);
    checkSheetExists(result, true);   // 遥信表
    checkSheetExists(result, false);  // 遥测表
    checkColumnMapping(result, true);
    checkColumnMapping(result, false);
    checkPointDuplicate(result, true);
    checkPointDuplicate(result, false);
    checkEmptySignal(result, true);
    checkEmptySignal(result, false);
    checkPointRange(result, true);
    checkPointRange(result, false);
}

void PointTableValidator::checkFileExists(ValidateResult &result)
{
    if (!QFile::exists(m_filePath)) {
        result.addError("PointTable", "PT001", "文件不存在",
                        QString("文件 \"%1\" 不存在").arg(m_filePath),
                        m_filePath, "请检查文件路径是否正确");
        return;
    }
    result.addInfo("PointTable", "PT001", "文件存在",
                   QString("文件 \"%1\" 存在").arg(QFileInfo(m_filePath).fileName()));
}

void PointTableValidator::checkSheetExists(ValidateResult &result, bool isYX)
{
    QString type = isYX ? "遥信" : "遥测";
    QStringList candidates = isYX
        ? QStringList{"遥信表", "遥信"}
        : QStringList{"遥测表", "遥测"};

    XlsxParser parser;
    // 尝试所有候选 Sheet 名
    bool found = false;
    for (const auto &sheet : candidates) {
        if (XlsxParser::isValidFile(m_filePath, sheet)) {
            found = true;
            break;
        }
    }

    if (!found) {
        result.addError("PointTable", "PT002", QString("%1表 Sheet 缺失").arg(type),
                        QString("文件中未找到 %1 相关的工作表（%2）")
                            .arg(type, candidates.join(" / ")),
                        QFileInfo(m_filePath).fileName(),
                        "请检查 Excel 文件是否包含遥信/遥测工作表");
        return;
    }
    result.addInfo("PointTable", "PT002", QString("%1表 Sheet 存在").arg(type),
                   QString("已找到 %1 工作表").arg(type));
}

void PointTableValidator::checkColumnMapping(ValidateResult &result, bool isYX)
{
    QString type = isYX ? "遥信" : "遥测";

    XlsxParser parser;
    auto points = parser.parseFlexible(m_filePath, isYX);

    if (points.isEmpty()) {
        result.addWarning("PointTable", "PT003",
                          QString("%1表列映射检测").arg(type),
                          QString("未从 %1 工作表中解析到有效数据，可能是列标题格式不匹配")
                              .arg(type),
                          QFileInfo(m_filePath).fileName(),
                          "请确认表头包含「序号」/「点号」和「信号名称」列");
        return;
    }
    result.addInfo("PointTable", "PT003",
                   QString("%1表列映射检测").arg(type),
                   QString("成功解析 %1 个点，列映射正常").arg(points.size()));
}

void PointTableValidator::checkPointDuplicate(ValidateResult &result, bool isYX)
{
    QString type = isYX ? "遥信" : "遥测";

    XlsxParser parser;
    auto points = parser.parseFlexible(m_filePath, isYX);

    QSet<int> ids;
    int dupCount = 0;
    for (const auto &p : points) {
        if (ids.contains(p.id)) {
            result.addError("PointTable", "PT004",
                            QString("%1点号重复").arg(type),
                            QString("点号 %1 重复出现").arg(p.id),
                            QString::number(p.id),
                            "请检查 Excel 文件，确保点号唯一");
            dupCount++;
        } else {
            ids.insert(p.id);
        }
    }
    if (dupCount == 0 && !points.isEmpty())
        result.addInfo("PointTable", "PT004",
                       QString("%1点号唯一").arg(type),
                       QString("共 %1 个点，点号均无重复").arg(points.size()));
}

void PointTableValidator::checkEmptySignal(ValidateResult &result, bool isYX)
{
    QString type = isYX ? "遥信" : "遥测";

    XlsxParser parser;
    auto points = parser.parseFlexible(m_filePath, isYX);

    int emptyCount = 0;
    for (const auto &p : points) {
        // "备用" 是有意留空，不算异常
        if (p.signalName.isEmpty() ||
            p.signalName == "备用" ||
            p.signalName == "Blank") {
            continue;
        }
        if (p.signalName.trimmed().isEmpty()) {
            result.addWarning("PointTable", "PT005",
                              QString("%1信号名为空").arg(type),
                              QString("点号 %1 信号描述为空").arg(p.id),
                              QString::number(p.id),
                              "请补充信号描述或标记为「备用」");
            emptyCount++;
        }
    }
    if (emptyCount == 0 && !points.isEmpty())
        result.addInfo("PointTable", "PT005",
                       QString("%1信号名检查").arg(type),
                       "所有信号描述均非空");
}

void PointTableValidator::checkPointRange(ValidateResult &result, bool isYX)
{
    QString type = isYX ? "遥信" : "遥测";

    XlsxParser parser;
    auto points = parser.parseFlexible(m_filePath, isYX);

    if (points.isEmpty()) return;

    int minId = points.first().id;
    int maxId = points.first().id;
    for (const auto &p : points) {
        if (p.id < minId) minId = p.id;
        if (p.id > maxId) maxId = p.id;
        // 点号必须为正数
        if (p.id < 1) {
            result.addWarning("PointTable", "PT006",
                              QString("%1点号越界").arg(type),
                              QString("点号 %1 小于 1").arg(p.id),
                              QString::number(p.id),
                              "点号应从 1 开始");
        }
    }
    result.addInfo("PointTable", "PT006",
                   QString("%1点号范围").arg(type),
                   QString("点号范围: %1 ~ %2，共 %3 个")
                       .arg(minId).arg(maxId).arg(points.size()));
}
