#include "themestyle.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {
void fail(QString *error, const QString &message)
{
    if (error) *error = message;
}
}

std::optional<ThemeStyle> composeThemeStyle(const QString &standardStyle,
    const QByteArray &paletteJson, const QString &overrides, QString *error)
{
    if (error) error->clear();
    if (standardStyle.trimmed().isEmpty()) {
        fail(error,QStringLiteral("标准样式为空"));
        return std::nullopt;
    }
    QJsonObject colors;
    if (!paletteJson.isEmpty()) {
        QJsonParseError parseError;
        const auto document = QJsonDocument::fromJson(paletteJson,&parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()
            || !document.object().value("colors").isObject()) {
            fail(error,QStringLiteral("主题色板格式错误"));
            return std::nullopt;
        }
        colors = document.object().value("colors").toObject();
        const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
        for (auto it = colors.begin(); it != colors.end(); ++it) {
            if (!hex.match(it.key()).hasMatch() || it.key() != it.key().toLower()
                || !it.value().isString() || !hex.match(it.value().toString()).hasMatch()) {
                fail(error,QStringLiteral("无效主题颜色：%1").arg(it.key()));
                return std::nullopt;
            }
        }
    }
    const auto color = [&colors](const char *standard) {
        const auto key = QString::fromLatin1(standard);
        return QColor(colors.value(key).toString(key));
    };
    ThemeStyle result;
    if (paletteJson.isEmpty()) {
        result.styleSheet = standardStyle;
    } else {
        // Replace original tokens once, never replace already converted colors again.
        const QRegularExpression token(QStringLiteral("#[0-9a-fA-F]{6}\\b"));
        auto matches = token.globalMatch(standardStyle);
        int position = 0;
        while (matches.hasNext()) {
            const auto match = matches.next();
            const auto key = match.captured().toLower();
            if (!colors.contains(key)) {
                fail(error,QStringLiteral("主题色板缺少颜色：%1").arg(key));
                return std::nullopt;
            }
            result.styleSheet += standardStyle.mid(position,match.capturedStart()-position);
            result.styleSheet += colors.value(key).toString();
            position = match.capturedEnd();
        }
        result.styleSheet += standardStyle.mid(position);
    }
    if (!overrides.trimmed().isEmpty()) result.styleSheet += "\n" + overrides;
    const QList<QPair<QPalette::ColorRole,const char *>> roles{
        {QPalette::Window,"#222d5a"}, {QPalette::WindowText,"#f0fcff"},
        {QPalette::Base,"#0d2b63"}, {QPalette::AlternateBase,"#0a235c"},
        {QPalette::Text,"#f0fcff"}, {QPalette::Button,"#2e78bd"},
        {QPalette::ButtonText,"#ffffff"}, {QPalette::Highlight,"#0d59b0"},
        {QPalette::HighlightedText,"#ffffff"}, {QPalette::Link,"#40beff"},
        {QPalette::LinkVisited,"#7950e8"}, {QPalette::ToolTipBase,"#123d7a"},
        {QPalette::ToolTipText,"#f0fcff"}, {QPalette::PlaceholderText,"#9fc4ff"}};
    for (const auto &role : roles) result.palette.setColor(role.first,color(role.second));
    for (const auto role : {QPalette::WindowText,QPalette::Text,QPalette::ButtonText,
                           QPalette::PlaceholderText})
        result.palette.setColor(QPalette::Disabled,role,color("#718bb0"));
    result.palette.setColor(QPalette::Disabled,QPalette::Base,color("#1a315f"));
    result.palette.setColor(QPalette::Disabled,QPalette::Button,color("#1a315f"));
    return result;
}

std::optional<ThemeStyle> loadThemeStyle(AppTheme theme, QString *error)
{
    const QString id = appThemeId(theme);
    if (id.isEmpty()) {
        fail(error,QStringLiteral("未知主题"));
        return std::nullopt;
    }
    QFile standard(QStringLiteral(":/resources/qss/qss.qss"));
    if (!standard.open(QIODevice::ReadOnly)) {
        fail(error,QStringLiteral("无法读取标准主题"));
        return std::nullopt;
    }
    QByteArray colors;
    QString overrides;
    if (theme != AppTheme::Standard) {
        QFile palette(QStringLiteral(":/theme/%1.json").arg(id));
        QFile extra(QStringLiteral(":/theme/%1.qss").arg(id));
        if (!palette.open(QIODevice::ReadOnly) || !extra.open(QIODevice::ReadOnly)) {
            fail(error,QStringLiteral("无法读取主题：%1").arg(id));
            return std::nullopt;
        }
        colors = palette.readAll();
        if (colors.trimmed().isEmpty()) {
            fail(error,QStringLiteral("主题色板为空：%1").arg(id));
            return std::nullopt;
        }
        overrides = QString::fromUtf8(extra.readAll());
    }
    return composeThemeStyle(QString::fromUtf8(standard.readAll()),colors,overrides,error);
}
