#include "ColorConvertTool.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

#include <cmath>

namespace {

enum class ParseStatus { Ok, OutOfRange, Unrecognized };

bool isHexDigit(QChar c)
{
    return (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
        || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))
        || (c >= QLatin1Char('A') && c <= QLatin1Char('F'));
}

bool parseHexColor(const QString &input, QColor &color)
{
    QString hex = input;
    if (hex.startsWith(QLatin1Char('#')))
        hex.remove(0, 1);

    if (hex.size() != 3 && hex.size() != 4 && hex.size() != 6 && hex.size() != 8)
        return false;
    for (const QChar c : hex) {
        if (!isHexDigit(c))
            return false;
    }

    if (hex.size() == 3 || hex.size() == 4) {
        QString expanded;
        for (const QChar c : hex) {
            expanded.append(c);
            expanded.append(c);
        }
        hex = expanded;
    }

    const int r = hex.mid(0, 2).toInt(nullptr, 16);
    const int g = hex.mid(2, 2).toInt(nullptr, 16);
    const int b = hex.mid(4, 2).toInt(nullptr, 16);
    const int a = hex.size() == 8 ? hex.mid(6, 2).toInt(nullptr, 16) : 255;
    color = QColor(r, g, b, a);
    return true;
}

ParseStatus parseChannel(const QString &raw, int &value)
{
    bool ok = false;
    const int v = raw.trimmed().toInt(&ok);
    if (!ok)
        return ParseStatus::Unrecognized;
    if (v < 0 || v > 255)
        return ParseStatus::OutOfRange;
    value = v;
    return ParseStatus::Ok;
}

ParseStatus parseHue(const QString &raw, double &value)
{
    bool ok = false;
    const double v = raw.trimmed().toDouble(&ok);
    if (!ok)
        return ParseStatus::Unrecognized;
    if (v < 0.0 || v > 360.0)
        return ParseStatus::OutOfRange;
    value = v;
    return ParseStatus::Ok;
}

ParseStatus parsePercent(const QString &raw, double &value)
{
    QString s = raw.trimmed();
    if (s.endsWith(QLatin1Char('%')))
        s.chop(1);
    bool ok = false;
    const double v = s.toDouble(&ok);
    if (!ok)
        return ParseStatus::Unrecognized;
    if (v < 0.0 || v > 100.0)
        return ParseStatus::OutOfRange;
    value = v;
    return ParseStatus::Ok;
}

ParseStatus parseAlpha(const QString &raw, double &alpha)
{
    QString s = raw.trimmed();
    const bool percent = s.endsWith(QLatin1Char('%'));
    if (percent)
        s.chop(1);

    bool ok = false;
    const double value = s.toDouble(&ok);
    if (!ok)
        return ParseStatus::Unrecognized;

    if (percent) {
        if (value < 0.0 || value > 100.0)
            return ParseStatus::OutOfRange;
        alpha = value / 100.0;
        return ParseStatus::Ok;
    }
    if (value < 0.0)
        return ParseStatus::OutOfRange;
    if (value <= 1.0) {
        alpha = value;
        return ParseStatus::Ok;
    }
    if (value > 255.0)
        return ParseStatus::OutOfRange;
    alpha = value / 255.0;
    return ParseStatus::Ok;
}

ParseStatus parseColor(const QString &input, QColor &color, bool &isName, QString &name)
{
    const QString trimmed = input.trimmed();

    if (parseHexColor(trimmed, color))
        return ParseStatus::Ok;

    static const QRegularExpression functionPattern(
        QStringLiteral("^([A-Za-z]+)\\s*\\((.*)\\)$"),
        QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch match = functionPattern.match(trimmed);
    if (match.hasMatch()) {
        const QString function = match.captured(1).toLower();
        const QStringList parts = match.captured(2).split(QLatin1Char(','));

        if (function == QStringLiteral("rgb") || function == QStringLiteral("rgba")) {
            const bool withAlpha = function == QStringLiteral("rgba");
            if (parts.size() != (withAlpha ? 4 : 3))
                return ParseStatus::Unrecognized;

            int r = 0;
            int g = 0;
            int b = 0;
            double alpha = 1.0;
            const ParseStatus statuses[] = {
                parseChannel(parts.at(0), r),
                parseChannel(parts.at(1), g),
                parseChannel(parts.at(2), b),
                withAlpha ? parseAlpha(parts.at(3), alpha) : ParseStatus::Ok,
            };
            for (const ParseStatus status : statuses) {
                if (status != ParseStatus::Ok)
                    return status;
            }
            color = QColor(r, g, b, qRound(alpha * 255.0));
            return ParseStatus::Ok;
        }

        if (function == QStringLiteral("hsl") || function == QStringLiteral("hsla")) {
            const bool withAlpha = function == QStringLiteral("hsla");
            if (parts.size() != (withAlpha ? 4 : 3))
                return ParseStatus::Unrecognized;

            double h = 0.0;
            double s = 0.0;
            double l = 0.0;
            double alpha = 1.0;
            const ParseStatus statuses[] = {
                parseHue(parts.at(0), h),
                parsePercent(parts.at(1), s),
                parsePercent(parts.at(2), l),
                withAlpha ? parseAlpha(parts.at(3), alpha) : ParseStatus::Ok,
            };
            for (const ParseStatus status : statuses) {
                if (status != ParseStatus::Ok)
                    return status;
            }
            color = QColor::fromHslF(h / 360.0, s / 100.0, l / 100.0, alpha);
            return ParseStatus::Ok;
        }
    }

    if (QColor::isValidColorName(trimmed)) {
        color = QColor::fromString(trimmed);
        isName = true;
        name = trimmed.toLower();
        return ParseStatus::Ok;
    }

    return ParseStatus::Unrecognized;
}

QString hexByte(int value)
{
    return QStringLiteral("%1").arg(value, 2, 16, QLatin1Char('0'));
}

QString formatAlphaShort(double alpha)
{
    QString text = QString::number(alpha, 'f', 3);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

QString formatPercent(double value)
{
    return QString::number(value, 'f', 1);
}

QString colorOutput(const QColor &color, bool isName, const QString &name)
{
    QStringList lines;
    lines.append(QStringLiteral("hex: #%1%2%3")
                     .arg(hexByte(color.red()), hexByte(color.green()), hexByte(color.blue())));
    lines.append(QStringLiteral("rgb: rgb(%1, %2, %3)")
                     .arg(color.red())
                     .arg(color.green())
                     .arg(color.blue()));
    lines.append(QStringLiteral("rgba: rgba(%1, %2, %3, %4)")
                     .arg(color.red())
                     .arg(color.green())
                     .arg(color.blue())
                     .arg(formatAlphaShort(color.alphaF())));

    const float hslHueF = color.hslHueF();
    const int hslHue = hslHueF < 0.0f ? 0 : static_cast<int>(std::lround(hslHueF * 360.0));
    lines.append(QStringLiteral("hsl: hsl(%1, %2%, %3%)")
                     .arg(hslHue > 360 ? 360 : hslHue)
                     .arg(formatPercent(color.hslSaturationF() * 100.0))
                     .arg(formatPercent(color.lightnessF() * 100.0)));

    const float hsvHueF = color.hsvHueF();
    const int hsvHue = hsvHueF < 0.0f ? 0 : static_cast<int>(std::lround(hsvHueF * 360.0));
    lines.append(QStringLiteral("hsv: hsv(%1, %2%, %3%)")
                     .arg(hsvHue > 360 ? 360 : hsvHue)
                     .arg(formatPercent(color.hsvSaturationF() * 100.0))
                     .arg(formatPercent(color.valueF() * 100.0)));

    const int alpha8 = color.alpha();
    lines.append(QStringLiteral("alpha: %1 (%2)")
                     .arg(alpha8)
                     .arg(QString::number(alpha8 / 255.0, 'f', 3)));

    if (isName)
        lines.append(QStringLiteral("name: %1").arg(name));

    return lines.join(QLatin1Char('\n'));
}

} // namespace

QString ColorConvertTool::name() const
{
    return QStringLiteral("color_convert");
}

QString ColorConvertTool::description() const
{
    return QStringLiteral(
        "Convert a colour between hex, rgb/rgba, hsl/hsla and hsv forms. Accepts `#rgb`, "
        "`#rgba`, `#rrggbb`, `#rrggbbaa`, `rgb(r,g,b)`, `rgba(r,g,b,a)`, `hsl(h,s%,l%)`, "
        "`hsla(h,s%,l%,a)` and Qt colour names such as `steelblue`.");
}

QJsonObject ColorConvertTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(
        QStringLiteral("value"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"), QStringLiteral("Colour to convert.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("value")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int ColorConvertTool::timeoutMs() const
{
    return 5000;
}

void ColorConvertTool::run(const QJsonObject &arguments,
                           std::function<void(const ToolResult &)> done)
{
    const QString value = arguments.value(QStringLiteral("value")).toString();
    QColor color;
    bool isName = false;
    QString name;
    const ParseStatus status = parseColor(value, color, isName, name);

    if (status == ParseStatus::Unrecognized) {
        done(ToolResult{false, {}, QStringLiteral("unrecognized color: %1").arg(value)});
        return;
    }
    if (status == ParseStatus::OutOfRange) {
        done(ToolResult{false, {}, QStringLiteral("invalid color: %1").arg(value)});
        return;
    }

    done(ToolResult{true, colorOutput(color, isName, name), {}});
}

void ColorConvertTool::cancel()
{
}
