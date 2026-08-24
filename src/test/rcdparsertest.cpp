#include "include/dataparsers.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryFile>
#include <QTextStream>

#include <iostream>

namespace {
int g_failed = 0;

void check(bool condition, const char *message)
{
    if (condition) {
        std::cout << "[PASS] " << message << '\n';
    } else {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failed;
    }
}

bool writeUtf8(QTemporaryFile *file, const QString &content)
{
    if (!file->open())
        return false;
    const QByteArray bytes = content.toUtf8();
    return file->write(bytes) == bytes.size() && file->flush();
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    // 正常与边界：同时覆盖完整遥控字段、遥调小数和空遥调区段。
    QTemporaryFile sample;
    const QString content = QStringLiteral(
        "<!Entity=RCD>\n"
        "<遥控转发信息>\n"
        "@\tsn\tyk_no\treference\tdes\ttype\tovertime\tcontrolMode\tassociatedlockpoint\tassociatedlocksate\tprivate\n"
        "#\t1\t2\tIEDCTRL/CSWI1$CO$Pos\t'断路器 遥控'\tDoublePoint\t30000\tSelectBeforeOperateControl\tNULL\tNone\tNULL\n"
        "</遥控转发信息>\n"
        "<遥调转发信息>\n"
        "@\tsn\tyt_no\treference\tdes\ttype\tfactor\toffset\tovertime\tcontrolMode\tassociatedPoint\tprivate\n"
        "#\t3\t4\tIEDCTRL/GGIO1$SP$SetMag$f\t'有载调压'\tFloatValue\t1.5\t-2.25\t5000\tDirectControl\t12\tNULL\n"
        "</遥调转发信息>\n");
    check(writeUtf8(&sample, content), "创建 UTF-8 RCD 测试文件");

    RcdParser parser;
    check(parser.parse(sample.fileName()).isSuccess(), "解析含遥控和遥调的 RCD");
    check(parser.ykList().size() == 1, "解析 1 个遥控点");
    check(parser.ykList().value(0).ykNo == 2
              && parser.ykList().value(0).overtime == 30000
              && parser.ykList().value(0).des == QStringLiteral("'断路器 遥控'"),
          "遥控字段保持完整");
    check(parser.ytList().size() == 1, "解析 1 个遥调点");
    check(parser.ytList().value(0).ytNo == 4
              && parser.ytList().value(0).factor == 1.5
              && parser.ytList().value(0).offset == -2.25,
          "遥调数值字段正确");

    // 异常：只有未知区段的数据不能被误判为解析成功。
    QTemporaryFile invalid;
    check(writeUtf8(&invalid, QStringLiteral(
              "<!Entity=RCD>\n<未知区段>\n@ sn value\n# 1 bad\n</未知区段>\n")),
          "创建异常 RCD 测试文件");
    check(!parser.parse(invalid.fileName()).isSuccess(), "未知区段数据不计入有效解析结果");

    // 对用户提供的现场文件做回归，遥调区段为空属于文件本身的真实状态。
    if (argc > 1) {
        check(RcdParser::isValidFile(QString::fromLocal8Bit(argv[1])),
              "现场 001.rcd 通过格式预检");
        RcdParser fieldParser;
        check(fieldParser.parse(QString::fromLocal8Bit(argv[1])).isSuccess(), "解析现场 001.rcd");
        check(fieldParser.ykList().size() == 254, "现场文件解析出 254 个遥控点");
        check(fieldParser.ytList().isEmpty(), "现场文件空遥调区段解析为 0 点");
    }

    return g_failed == 0 ? 0 : 1;
}
