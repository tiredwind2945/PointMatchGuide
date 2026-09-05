#include "pointtablevalidator.h"
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QDebug>

PointTableValidator::PointTableValidator(const QString &filePath)
    : m_filePath(filePath)
{
    // 预解析一次并缓存结果
    if (QFile::exists(filePath)) {
        const auto parseResult = XlsxParser::parse(filePath);
        m_parsed = parseResult.isSuccess();
        if (!m_parsed) m_parseError = parseResult.error().message;
        if (!m_parsed) {
            qWarning() << "[PointTableValidator] 解析失败:"
                       << parseResult.error().message << parseResult.error().context;
            return;
        }
        const XlsxPointTable &table = parseResult.value();
        m_yxCache = table.yxPoints;
        m_ycCache = table.ycPoints;
        m_ykCache = table.ykPoints;
        m_yxInfo = table.yxInfo;
        m_ycInfo = table.ycInfo;
        m_ykInfo = table.ykInfo;

        qDebug() << "[PointTableValidator] 解析完成 YX:" << m_yxCache.size()
                 << "YC:" << m_ycCache.size() << "YK:" << m_ykCache.size();
    }
}

void PointTableValidator::validate(ValidateResult &result)
{
    result.addInfo("PointTable", "PT000", "开始校核",
                   QString("文件: %1").arg(QFileInfo(m_filePath).fileName()));

    checkFileExists(result);
    if (!m_parsed) {
        if (QFile::exists(m_filePath))
            result.addError("PointTable", "PT010", "点表解析失败", m_parseError,
                            m_filePath, "检查文件格式、工作表和表头后重新导入");
        return;
    }

    const auto validateType = [this, &result](const QString &type,
                                              const QList<XlsxPoint> &points,
                                              const XlsxSheetImportInfo &info,
                                              bool required) {
        checkSheetExists(result, type, points, required);
        checkParserDiagnostics(result, type, info);
        if (points.isEmpty()) {
            if (required)
                checkColumnMapping(result, type, points);
            return;
        }
        checkColumnMapping(result, type, points);
        checkPointDuplicate(result, type, points);
        checkEmptySignal(result, type, points);
        checkPointRange(result, type, points);
    };
    validateType(QStringLiteral("遥信"), m_yxCache, m_yxInfo, true);
    validateType(QStringLiteral("遥测"), m_ycCache, m_ycInfo, true);
    // 遥控表仍是可选项；一旦存在，就执行与遥信、遥测相同的质量校验。
    validateType(QStringLiteral("遥控"), m_ykCache, m_ykInfo, false);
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

void PointTableValidator::checkSheetExists(ValidateResult &result, const QString &type,
                                           const QList<XlsxPoint> &points, bool required)
{
    if (points.isEmpty()) {
        if (required) {
            result.addError("PointTable", "PT002", QString("%1表数据为空").arg(type),
                            QString("文件中 %1 工作表无有效数据").arg(type),
                            QFileInfo(m_filePath).fileName(),
                            QString("请检查 Excel 文件是否包含%1工作表及有效数据行").arg(type));
        } else {
            result.addInfo("PointTable", "PT002", QString("%1表为可选项").arg(type),
                           QString("文件未提供有效%1数据").arg(type));
        }
        return;
    }
    result.addInfo("PointTable", "PT002", QString("%1表 Sheet 存在").arg(type),
                   QString("已读取 %1 个点").arg(points.size()));
}

void PointTableValidator::checkColumnMapping(ValidateResult &result, const QString &type,
                                             const QList<XlsxPoint> &points)
{
    if (points.isEmpty()) {
        result.addWarning("PointTable", "PT003",
                          QString("%1表列映射检测").arg(type),
                          QString("未从 %1 工作表中解析到有效数据，可能是列标题格式不匹配")
                              .arg(type),
                          QFileInfo(m_filePath).fileName(),
                          "请确认表头包含点号/转发号/序号/顺序列和信号名称列");
        return;
    }
    result.addInfo("PointTable", "PT003",
                   QString("%1表列映射检测").arg(type),
                   QString("成功解析 %1 个点，列映射正常").arg(points.size()));
}

void PointTableValidator::checkPointDuplicate(ValidateResult &result, const QString &type,
                                              const QList<XlsxPoint> &points)
{
    QSet<int> ids;
    int dupCount = 0;
    for (const auto &p : points) {
        if (ids.contains(p.id)) {
            result.addError("PointTable", "PT004",
                            QString("%1点号重复").arg(type),
                            QString("点号 %1 重复出现").arg(p.id),
                            QString::number(p.id),
                            "请检查 Excel 文件，确保点号唯一",
                            p.id);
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

void PointTableValidator::checkEmptySignal(ValidateResult &result, const QString &type,
                                           const QList<XlsxPoint> &points)
{
    int emptyCount = 0;
    for (const auto &p : points) {
        if (p.signalName == "备用" ||
            p.signalName == "Blank") {
            continue;
        }
        if (p.signalName.trimmed().isEmpty()) {
            result.addWarning("PointTable", "PT005",
                              QString("%1信号名为空").arg(type),
                              QString("点号 %1 信号描述为空").arg(p.id),
                              QString::number(p.id),
                              "请补充信号描述或标记为「备用」",
                              p.id);
            emptyCount++;
        }
    }
    if (emptyCount == 0 && !points.isEmpty())
        result.addInfo("PointTable", "PT005",
                       QString("%1信号名检查").arg(type),
                       "所有信号描述均非空");
}

void PointTableValidator::checkPointRange(ValidateResult &result, const QString &type,
                                          const QList<XlsxPoint> &points)
{
    if (points.isEmpty()) return;

    int minId = points.first().id;
    int maxId = points.first().id;
    for (const auto &p : points) {
        if (p.id < minId) minId = p.id;
        if (p.id > maxId) maxId = p.id;
        // 原始主站点号允许从0开始；导入时才应用用户设置的偏移。
        if (p.id < 0) {
            result.addWarning("PointTable", "PT006",
                              QString("%1点号越界").arg(type),
                              QString("点号 %1 小于 0").arg(p.id),
                              QString::number(p.id),
                              "原始点号应为非负整数");
        }
    }
    result.addInfo("PointTable", "PT006",
                   QString("%1点号范围").arg(type),
                   QString("点号范围: %1 ~ %2，共 %3 个")
                       .arg(minId).arg(maxId).arg(points.size()));
}

void PointTableValidator::checkParserDiagnostics(ValidateResult &result, const QString &type,
                                                 const XlsxSheetImportInfo &info)
{
    if (!info.hasSheet())
        return;
    if (info.invalidPointNoRowCount > 0) {
        result.addWarning("PointTable", "PT007",
                          QString("%1无效点号行").arg(type),
                          QString("解析时跳过 %1 行点号为空、非整数或小于 0 的数据")
                              .arg(info.invalidPointNoRowCount),
                          info.sheetName, "请检查被跳过行的点号");
    }
    if (info.emptySignalRowCount > 0) {
        result.addWarning("PointTable", "PT008",
                          QString("%1空信号行").arg(type),
                          QString("解析时跳过 %1 行信号名称为空的数据")
                              .arg(info.emptySignalRowCount),
                          info.sheetName, "请补充信号名称或删除空点");
    }
}
