#pragma once

#include <QAbstractItemModel>
#include <QObject>
#include <QStringList>
#include <QVariantList>

// Generic Quick clipboard adapter; only consumes already displayed value models.
class TableClipboard : public QObject
{
    Q_OBJECT
public:
    explicit TableClipboard(QObject *parent = nullptr);
    Q_INVOKABLE QStringList rowTexts(QAbstractItemModel *model, int row,
                                    const QVariantList &excludedColumns = {}) const;
    Q_INVOKABLE void copyCell(const QString &text) const;
    Q_INVOKABLE void copyRow(const QStringList &cells) const;
};
