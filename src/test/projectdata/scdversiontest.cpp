// SCD 版本/谱系解析单元测试（控制台程序，不依赖 GUI，无需网络）
// 覆盖：
//   1. Edition 1（2003 命名空间，无根 version）：edition / 命名空间 / Header 属性解析正确
//   2. Edition 2（2003 命名空间 + 根 version="2007"）：公共解析器按根版本判为 Ed2，
//      不误报「混合标记」Warning，且 Header 缺 version 产生 Warning
//   3. Edition 2（2007 命名空间）：edition 判定正确
//   4. 缺 <Header>：validate() 产生 Warning，解析不崩溃
//   5. 命名空间缺失：edition 判为「未知」并产生 Warning
#include "integration/powercomm/dataparsers.h"

#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QTextStream>
#include <cstdio>

static int g_failures = 0;

#define CHECK(cond, msg)                                                             \
    do {                                                                             \
        if (cond) std::printf("OK:   %s\n", msg);                                    \
        else { std::printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);           \
               ++g_failures; }                                                       \
    } while (0)

// 写临时 SCD 文件，返回路径
static QString writeScd(const QTemporaryDir &dir, const QString &name, const QString &body)
{
    const QString path = dir.path() + "/" + name;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return QString();
    f.write(body.toUtf8());
    f.close();
    return path;
}

// 校验结果中是否存在指定严重级别的条目
static bool hasSeverity(const QVector<ScdValidationItem> &items,
                        ScdValidationItem::Severity sev,
                        const QString &keyword = QString())
{
    for (const auto &it : items) {
        if (it.severity == sev && (keyword.isEmpty() || it.message.contains(keyword)))
            return true;
    }
    return false;
}

int main()
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        std::printf("FAIL: 无法创建临时目录\n");
        return 1;
    }

    // ---- 1. Edition 1（思源风格：2003 命名空间，Header 带 version）----
    {
        const QString path = writeScd(dir, "ed1.scd",
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<SCL xmlns=\"http://www.iec.ch/61850/2003/SCL\">\n"
            "  <Header id=\"ED1\" version=\"1.1\" revision=\"1.0\" toolID=\"TEST_TOOL\"/>\n"
            "</SCL>\n");
        ScdParser p;
        CHECK(p.parse(path), "Ed1 文件解析成功");
        const ScdVersionInfo &v = p.scdVersionInfo();
        CHECK(v.edition == QStringLiteral("Edition 1"), "Ed1: edition=Edition 1");
        CHECK(v.namespaceUri.contains("2003/SCL"), "Ed1: 命名空间为 2003/SCL");
        CHECK(v.headerVersion == QStringLiteral("1.1"), "Ed1: Header.version=1.1");
        CHECK(v.headerRevision == QStringLiteral("1.0"), "Ed1: Header.revision=1.0");
        CHECK(v.toolId == QStringLiteral("TEST_TOOL"), "Ed1: toolID=TEST_TOOL");
        CHECK(v.rootVersion.isEmpty(), "Ed1: 根元素无 version 属性");
    }

    // ---- 2. Edition 2 沿用 2003 命名空间，根版本区分 Edition ----
    {
        const QString path = writeScd(dir, "hybrid.scd",
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<SCL xmlns=\"http://www.iec.ch/61850/2003/SCL\" version=\"2007\" revision=\"B\" release=\"4\">\n"
            "  <Header id=\"HYB\" version=\"\" revision=\"\" toolID=\"NREC_PCS-SCD_3.8.0 Release\"/>\n"
            "</SCL>\n");
        ScdParser p;
        CHECK(p.parse(path), "2003 命名空间 Edition 2 文件解析成功");
        const ScdVersionInfo &v = p.scdVersionInfo();
        CHECK(v.edition == QStringLiteral("Edition 2"), "根版本 2007 将 2003 命名空间文件判为 Ed2");
        CHECK(v.rootVersion == QStringLiteral("2007"), "混合标记: 根元素 version=2007");
        const auto items = p.validate();
        CHECK(!hasSeverity(items, ScdValidationItem::Warning, QStringLiteral("混合标记")),
              "合法的 Edition 2 命名空间与根版本不误报混合标记");
        CHECK(hasSeverity(items, ScdValidationItem::Warning, QStringLiteral("Header 缺少 version")),
              "混合标记: Header 缺 version 产生 Warning");
    }

    // ---- 3. Edition 2（2007 命名空间）----
    {
        const QString path = writeScd(dir, "ed2.scd",
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<SCL xmlns=\"http://www.iec.ch/61850/2007/SCL\" version=\"2007\" revision=\"B\" release=\"4\">\n"
            "  <Header id=\"ED2\" version=\"2.0\" revision=\"1.0\"/>\n"
            "</SCL>\n");
        ScdParser p;
        CHECK(p.parse(path), "Ed2 文件解析成功");
        const ScdVersionInfo &v = p.scdVersionInfo();
        CHECK(v.edition == QStringLiteral("Edition 2"), "Ed2: edition=Edition 2");
        CHECK(v.namespaceUri.contains("2007/SCL"), "Ed2: 命名空间为 2007/SCL");
        CHECK(v.rootVersion == QStringLiteral("2007"), "Ed2: 根元素 version=2007");
        CHECK(v.headerVersion == QStringLiteral("2.0"), "Ed2: Header.version=2.0");
    }

    // ---- 4. 缺 <Header>：不崩溃，产生 Warning ----
    {
        const QString path = writeScd(dir, "noheader.scd",
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<SCL xmlns=\"http://www.iec.ch/61850/2003/SCL\">\n"
            "</SCL>\n");
        ScdParser p;
        CHECK(p.parse(path), "缺 Header 文件解析成功");
        const auto items = p.validate();
        CHECK(hasSeverity(items, ScdValidationItem::Warning, QStringLiteral("缺少 <Header>")),
              "缺 Header: validate 产生 Warning");
    }

    // ---- 5. 命名空间缺失：edition 判为未知并产生 Warning ----
    {
        const QString path = writeScd(dir, "nons.scd",
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<SCL>\n"
            "  <Header id=\"NONS\" version=\"1.0\"/>\n"
            "</SCL>\n");
        ScdParser p;
        CHECK(p.parse(path), "无命名空间文件解析成功");
        const ScdVersionInfo &v = p.scdVersionInfo();
        CHECK(v.edition == QStringLiteral("未知"), "无命名空间: edition=未知");
        CHECK(hasSeverity(p.validate(), ScdValidationItem::Warning,
                          QStringLiteral("缺少命名空间")), "无命名空间: validate 产生 Warning");
    }

    std::printf("\n%s (%d 项失败)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
