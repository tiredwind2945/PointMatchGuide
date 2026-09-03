// 监控后台历史事件解析器测试：使用临时文件覆盖表头定位、字段清洗、
// 时间格式、脏行跳过以及错误输入，不依赖仓库外部样本。
#include "integration/powercomm/dataparsers.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>
#include "xlsxdocument.h"

#include <cstdio>

namespace {

int g_failures = 0;

#define CHECK(condition, message)                                                    \
    do {                                                                             \
        if (condition)                                                               \
            std::printf("OK:   %s\n", message);                                    \
        else {                                                                       \
            std::printf("FAIL: %s (%s:%d)\n", message, __FILE__, __LINE__);         \
            ++g_failures;                                                            \
        }                                                                            \
    } while (false)

bool writeUtf8(const QString &path, const QString &content)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    QTextStream stream(&file);
    stream.setCodec("UTF-8");
    stream << content;
    return stream.status() == QTextStream::Ok;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    CHECK(directory.isValid(), "创建临时目录");
    if (!directory.isValid())
        return 1;

    const QString validPath = directory.filePath(QStringLiteral("history.csv"));
    const QString content = QStringLiteral(
        "保存时间,2026-08-18\n"
        "序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n"
        "1,变位.,2026-08-18 10:01:02.003.,测试站,1号间隔,测控1,断路器1,SOE 合.\n"
        "2,告知,2026-08-18 10:01:03,测试站,2号间隔,测控2,断路器2,SOE 分\n"
        "3,异常,not-a-time,测试站,3号间隔,测控3,脏数据,忽略\n"
        "4,字段不足,2026-08-18 10:01:04\n");
    CHECK(writeUtf8(validPath, content), "写入 UTF-8 测试文件");

    HistoryEventParser parser;
    CHECK(parser.parseFile(validPath), "有效历史事件文件解析成功");
    CHECK(parser.encoding() == QStringLiteral("UTF-8"), "识别 UTF-8 编码");
    CHECK(parser.events().size() == 2, "无效时间及缺字段行被跳过");
    if (parser.events().size() == 2) {
        CHECK(parser.events()[0].level == QStringLiteral("变位"), "清理字段尾部句点");
        CHECK(parser.events()[0].action == QStringLiteral("SOE 合"), "清理动作尾部句点");
        CHECK(parser.events()[0].time.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
                  == QStringLiteral("2026-08-18 10:01:02.003"),
              "解析毫秒时标");
        CHECK(parser.events()[1].time.isValid(), "兼容无毫秒时标");
    }
    CHECK(HistoryEventParser::isValidFile(validPath), "有效性快捷检查复用解析规则");

    const QString quotedPath = directory.filePath(QStringLiteral("quoted.csv"));
    const QString quotedContent = QStringLiteral(
        "序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n"
        "1,变位,2026-08-18 10:01:02,测试站,1号间隔,测控1,\"断路器,一号\",\"SOE \"\"合\"\"\"\n");
    CHECK(writeUtf8(quotedPath, quotedContent), "写入含引号和逗号的 CSV");
    CHECK(parser.parseFile(quotedPath), "规范 CSV 引号字段解析成功");
    CHECK(parser.events().size() == 1
              && parser.events().first().object == QStringLiteral("断路器,一号")
              && parser.events().first().action == QStringLiteral("SOE \"合\""),
          "CSV 字段内逗号和双引号保持完整");

    const QString xlsxPath = directory.filePath(QStringLiteral("history.xlsx"));
    QXlsx::Document workbook;
    const QStringList headers = {"序号", "等级", "发生时间", "厂站", "间隔", "装置", "告警对象", "告警动作"};
    for (int column = 0; column < headers.size(); ++column)
        workbook.write(1, column + 1, headers.at(column));
    const QStringList xlsxRow = {"1", "变位", "2026-08-18 10:01:02.003", "测试站",
                                 "1号间隔", "测控1", "断路器1", "SOE 合"};
    for (int column = 0; column < xlsxRow.size(); ++column)
        workbook.write(2, column + 1, xlsxRow.at(column));
    CHECK(workbook.saveAs(xlsxPath), "写入 XLSX 测试文件");
    CHECK(parser.parseFile(xlsxPath), "XLSX 历史事件解析成功");
    CHECK(parser.encoding() == QStringLiteral("XLSX"), "XLSX 来源类型标识正确");
    CHECK(parser.events().size() == 1
              && parser.events().first().object == QStringLiteral("断路器1"),
          "XLSX 表头和事件字段解析正确");

    const QString invalidPath = directory.filePath(QStringLiteral("invalid.csv"));
    CHECK(writeUtf8(invalidPath, QStringLiteral("a,b,c\n1,2,3\n")), "写入无效测试文件");
    const auto invalidStatus = parser.parseFile(invalidPath);
    CHECK(!invalidStatus, "缺少历史事件表头时解析失败");
    CHECK(!invalidStatus.error().message.isEmpty(), "解析失败返回可诊断错误");
    CHECK(parser.events().isEmpty(), "失败后不残留上一次解析结果");

    const auto missingStatus = parser.parseFile(
        directory.filePath(QStringLiteral("missing.csv")));
    CHECK(!missingStatus,
          "文件不存在时解析失败");
    CHECK(missingStatus.error().message == QStringLiteral("历史事件文件不存在"),
          "文件不存在错误明确");

    std::printf("\n%s (%d 项失败)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
