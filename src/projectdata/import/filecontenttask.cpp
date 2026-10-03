#include "filecontenttask.h"
#include <powercomm/data/parser/rcdparser.h>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QRegularExpression>

namespace {
QMap<QString, QString> readExpressions(const QString &directory, const QVariantMap &registered,
                                     QString *status, bool *loaded)
{
    const QString source = registered.value("file_path").toString();
    const QFileInfo file(QDir::isRelativePath(source) ? QDir(directory).filePath(source) : source);
    if (source.isEmpty() || !file.isFile()) {
        *status = QStringLiteral("原始合成表达式未加载：当前登记的 RCD 副本不存在；点表和子信号仍显示已导入数据。");
        return {};
    }
    const QString expected = registered.value("md5").toString().trimmed();
    if (!QRegularExpression(QStringLiteral("^[0-9a-fA-F]{32}$")).match(expected).hasMatch()) {
        *status = QStringLiteral("原始合成表达式未加载：当前文件登记缺少有效摘要，无法确认与已导入点表一致。");
        return {};
    }
    if (file.size() > 256 * 1024 * 1024) {
        *status = QStringLiteral("原始合成表达式未加载：RCD 副本超过 256 MiB。");
        return {};
    }
    QTemporaryDir staging;
    const QString copy = staging.filePath("current.rcd");
    if (!staging.isValid() || !QFile::copy(file.absoluteFilePath(), copy)) {
        *status = QStringLiteral("原始合成表达式未加载：无法复制当前登记的 RCD 副本。");
        return {};
    }
    QFile input(copy);
    QCryptographicHash hash(QCryptographicHash::Md5);
    if (!input.open(QIODevice::ReadOnly) || !hash.addData(&input)) {
        *status = QStringLiteral("原始合成表达式未加载：无法读取 RCD 副本。");
        return {};
    }
    if (input.size() != registered.value("file_size").toLongLong()
        || QString::fromLatin1(hash.result().toHex()).compare(expected, Qt::CaseInsensitive) != 0) {
        *status = QStringLiteral("原始合成表达式未加载：RCD 副本已变化，与当前登记的摘要或大小不一致；请重新导入确认。");
        return {};
    }
    input.close();
    PowerComm::Data::RcdParser parser;
    const auto parsed = parser.parse(copy);
    if (!parsed) {
        *status = QStringLiteral("原始合成表达式加载失败：") + parsed.error().message;
        return {};
    }
    const auto expressions = parser.mergedExpressions();
    *loaded = true;
    *status = expressions.isEmpty()
        ? QStringLiteral("已读取当前登记的 RCD 副本；文件未提供合成表达式。")
        : QStringLiteral("已从当前登记的 RCD 副本加载原始合成表达式。");
    return expressions;
}
}

FileContentSnapshot FileContentTask::read(const QString &directory, int fileType)
{
    auto snapshot = FileContentReader::read(directory, fileType);
    if (!snapshot.error.isEmpty() || fileType != 2) return snapshot;
    const auto expressions = readExpressions(directory, snapshot.file, &snapshot.expressionStatus, &snapshot.expressionsLoaded);
    snapshot.headers.append(QStringLiteral("原始合成表达式"));
    for (auto &row : snapshot.rows) {
        const QString expression = expressions.value(row.reference.trimmed().toUpper());
        row.cells.append(expression);
        const QString formula = !expression.isEmpty() ? expression
            : snapshot.expressionsLoaded
                ? QStringLiteral("源文件未提供该 Reference 对应的生成量公式。") : snapshot.expressionStatus;
        row.details = QStringLiteral("原始合成表达式：%1\n%2").arg(formula,
            row.details.isEmpty() ? QStringLiteral("未记录合成子信号。")
                                 : QStringLiteral("合成子信号（按公式顺序）：\n") + row.details);
    }
    return snapshot;
}
