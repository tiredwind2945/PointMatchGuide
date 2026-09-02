#pragma once

#include <QString>
#include <QVector>
#include <QVariantMap>
#include <QMetaType>

struct ValidateItem
{
    QString category;    // 所属模块: SCD / RCD / Mapping / PointTable / Comm / TestResult
    QString level;       // Info / Warning / Error
    QString code;        // 规则编号，如 SCD001 / MAP001
    QString title;       // 标题
    QString description; // 详细描述
    QString objectName;  // 对象名称（IED名/Reference/IOA等）
    QString suggestion;  // 修复建议
    int lineNumber = 0;  // 文件中的行号/记录序号
    QString pointType;   // 数据类型：遥信 / 遥测
};

struct ValidateResult
{
    int totalRuleCount = 0;
    int passCount = 0;
    int warningCount = 0;
    int errorCount = 0;
    int infoCount = 0;   // Info 级条目单独计数，不再混入 passCount
    QVector<ValidateItem> items;

    void addItem(const ValidateItem &item) {
        items.append(item);
        totalRuleCount++;
        if (item.level == "Error")     errorCount++;
        else if (item.level == "Warning") warningCount++;
        else if (item.level == "Info") infoCount++;
        else passCount++;
    }

    void addError(const QString &cat, const QString &code,
                  const QString &title, const QString &desc,
                  const QString &obj = {}, const QString &sug = {},
                  int line = 0, const QString &pt = {}) {
        addItem({cat, "Error", code, title, desc, obj, sug, line, pt});
    }

    void addWarning(const QString &cat, const QString &code,
                    const QString &title, const QString &desc,
                    const QString &obj = {}, const QString &sug = {},
                    int line = 0, const QString &pt = {}) {
        addItem({cat, "Warning", code, title, desc, obj, sug, line, pt});
    }

    void addInfo(const QString &cat, const QString &code,
                 const QString &title, const QString &desc,
                 const QString &obj = {}, const QString &sug = {},
                 int line = 0, const QString &pt = {}) {
        addItem({cat, "Info", code, title, desc, obj, sug, line, pt});
    }

    void clear() {
        items.clear();
        totalRuleCount = passCount = warningCount = errorCount = infoCount = 0;
    }
};

Q_DECLARE_METATYPE(ValidateItem)
Q_DECLARE_METATYPE(ValidateResult)
