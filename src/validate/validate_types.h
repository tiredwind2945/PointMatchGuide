#pragma once

#include <QString>
#include <QVector>
#include <QVariantMap>

struct ValidateItem
{
    QString category;    // 所属模块: SCD / RCD / Mapping / PointTable / Comm / TestResult
    QString level;       // Info / Warning / Error
    QString code;        // 规则编号，如 SCD001 / MAP001
    QString title;       // 标题
    QString description; // 详细描述
    QString objectName;  // 对象名称（IED名/Reference/IOA等）
    QString suggestion;  // 修复建议
};

struct ValidateResult
{
    int totalRuleCount = 0;
    int passCount = 0;
    int warningCount = 0;
    int errorCount = 0;
    QVector<ValidateItem> items;

    void addItem(const ValidateItem &item) {
        items.append(item);
        totalRuleCount++;
        if (item.level == "Error")   errorCount++;
        else if (item.level == "Warning") warningCount++;
        else passCount++;
    }

    void addError(const QString &cat, const QString &code,
                  const QString &title, const QString &desc,
                  const QString &obj = {}, const QString &sug = {}) {
        addItem({cat, "Error", code, title, desc, obj, sug});
    }

    void addWarning(const QString &cat, const QString &code,
                    const QString &title, const QString &desc,
                    const QString &obj = {}, const QString &sug = {}) {
        addItem({cat, "Warning", code, title, desc, obj, sug});
    }

    void addInfo(const QString &cat, const QString &code,
                 const QString &title, const QString &desc,
                 const QString &obj = {}, const QString &sug = {}) {
        addItem({cat, "Info", code, title, desc, obj, sug});
    }

    void clear() {
        items.clear();
        totalRuleCount = passCount = warningCount = errorCount = 0;
    }
};
