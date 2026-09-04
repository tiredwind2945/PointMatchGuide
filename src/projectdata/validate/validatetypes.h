#pragma once

#include <QString>
#include <QVector>
#include <QVariantMap>
#include <QMetaType>

enum class ValidationCategory { Scd, Rcd, Mapping, PointTable, Cime };
enum class ValidationSeverity { Info, Warning, Error };

inline QString validationCategoryName(ValidationCategory category)
{
    switch (category) {
    case ValidationCategory::Scd: return QStringLiteral("SCD");
    case ValidationCategory::Rcd: return QStringLiteral("RCD");
    case ValidationCategory::Mapping: return QStringLiteral("Mapping");
    case ValidationCategory::PointTable: return QStringLiteral("PointTable");
    case ValidationCategory::Cime: return QStringLiteral("CIME");
    }
    return {};
}

inline QString validationSeverityName(ValidationSeverity severity)
{
    switch (severity) {
    case ValidationSeverity::Info: return QStringLiteral("Info");
    case ValidationSeverity::Warning: return QStringLiteral("Warning");
    case ValidationSeverity::Error: return QStringLiteral("Error");
    }
    return {};
}

inline ValidationCategory validationCategoryFromName(const QString &name)
{
    if (name == QStringLiteral("RCD")) return ValidationCategory::Rcd;
    if (name == QStringLiteral("Mapping")) return ValidationCategory::Mapping;
    if (name == QStringLiteral("PointTable")) return ValidationCategory::PointTable;
    if (name == QStringLiteral("CIME")) return ValidationCategory::Cime;
    return ValidationCategory::Scd;
}

struct ValidateItem
{
    ValidationCategory category = ValidationCategory::Scd;
    ValidationSeverity severity = ValidationSeverity::Info;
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
        if (item.severity == ValidationSeverity::Error) errorCount++;
        else if (item.severity == ValidationSeverity::Warning) warningCount++;
        else infoCount++;
    }

    void addError(ValidationCategory cat, const QString &code,
                  const QString &title, const QString &desc,
                  const QString &obj = {}, const QString &sug = {},
                  int line = 0, const QString &pt = {}) {
        addItem({cat, ValidationSeverity::Error, code, title, desc, obj, sug, line, pt});
    }
    void addError(const QString &cat, const QString &code, const QString &title,
                  const QString &desc, const QString &obj = {}, const QString &sug = {},
                  int line = 0, const QString &pt = {}) {
        addError(validationCategoryFromName(cat), code, title, desc, obj, sug, line, pt);
    }

    void addWarning(ValidationCategory cat, const QString &code,
                    const QString &title, const QString &desc,
                    const QString &obj = {}, const QString &sug = {},
                    int line = 0, const QString &pt = {}) {
        addItem({cat, ValidationSeverity::Warning, code, title, desc, obj, sug, line, pt});
    }
    void addWarning(const QString &cat, const QString &code, const QString &title,
                    const QString &desc, const QString &obj = {}, const QString &sug = {},
                    int line = 0, const QString &pt = {}) {
        addWarning(validationCategoryFromName(cat), code, title, desc, obj, sug, line, pt);
    }

    void addInfo(ValidationCategory cat, const QString &code,
                 const QString &title, const QString &desc,
                 const QString &obj = {}, const QString &sug = {},
                 int line = 0, const QString &pt = {}) {
        addItem({cat, ValidationSeverity::Info, code, title, desc, obj, sug, line, pt});
    }
    void addInfo(const QString &cat, const QString &code, const QString &title,
                 const QString &desc, const QString &obj = {}, const QString &sug = {},
                 int line = 0, const QString &pt = {}) {
        addInfo(validationCategoryFromName(cat), code, title, desc, obj, sug, line, pt);
    }

    void clear() {
        items.clear();
        totalRuleCount = passCount = warningCount = errorCount = infoCount = 0;
    }
};

Q_DECLARE_METATYPE(ValidateItem)
Q_DECLARE_METATYPE(ValidateResult)
Q_DECLARE_METATYPE(ValidationCategory)
Q_DECLARE_METATYPE(ValidationSeverity)
