#include "tableclipboard.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QMimeData>
#include <QSet>
#include <qqml.h>
#include <memory>

namespace {
void registerTableClipboard()
{
    qmlRegisterType<TableClipboard>("PointMatch.Clipboard", 1, 0, "TableClipboard");
}

QString tsvField(QString text)
{
    if (!text.contains('\t') && !text.contains('\r') && !text.contains('\n') && !text.contains('"'))
        return text;
    text.replace('"', QStringLiteral("\"\""));
    return '"' + text + '"';
}
}
Q_COREAPP_STARTUP_FUNCTION(registerTableClipboard)

TableClipboard::TableClipboard(QObject *parent) : QObject(parent) {}

QStringList TableClipboard::rowTexts(QAbstractItemModel *model, int row,
                                     const QVariantList &excludedColumns) const
{
    if (!model || row < 0 || row >= model->rowCount()) return {};
    QSet<int> excluded;
    for (const auto &column : excludedColumns) excluded.insert(column.toInt());
    QStringList cells;
    for (int column = 0; column < model->columnCount(); ++column)
        if (!excluded.contains(column))
            cells.append(model->data(model->index(row, column), Qt::DisplayRole).toString());
    return cells;
}

void TableClipboard::copyCell(const QString &text) const
{
    QGuiApplication::clipboard()->setText(text);
}

void TableClipboard::copyRow(const QStringList &cells) const
{
    if (cells.isEmpty()) return;
    QStringList fields;
    QString html = QStringLiteral("<table><tr>");
    for (const auto &cell : cells) {
        fields.append(tsvField(cell));
        QString escaped = cell.toHtmlEscaped();
        escaped.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        escaped.replace('\r', '\n');
        escaped.replace('\n', QStringLiteral("<br>"));
        html += QStringLiteral("<td style=\"white-space:pre-wrap\">") + escaped + QStringLiteral("</td>");
    }
    html += QStringLiteral("</tr></table>");
    auto data = std::make_unique<QMimeData>();
    data->setText(fields.join('\t'));
    data->setHtml(html);
    QGuiApplication::clipboard()->setMimeData(data.release());
}
