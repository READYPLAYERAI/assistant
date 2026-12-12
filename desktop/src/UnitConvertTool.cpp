#include "UnitConvertTool.h"

#include "FormatNumber.h"
#include "UnitConverter.h"

#include <QJsonArray>

#include <cmath>

QString UnitConvertTool::name() const
{
    return QStringLiteral("convert_units");
}

QString UnitConvertTool::description() const
{
    return QStringLiteral(
        "Convert a value between units. Categories: length, mass, temperature, volume, "
        "area, speed, pressure, energy, power, time, data and angle. Examples: "
        "value=10 from=km to=mi; value=100 from=c to=f; value=1 from=kg to=lb. "
        "Unit names are case-insensitive; an unknown unit error lists the supported "
        "unit name that was not recognised.");
}

QJsonObject UnitConvertTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("value"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("number")},
        {QStringLiteral("description"), QStringLiteral("Numeric value to convert.")}});
    properties.insert(QStringLiteral("from"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"), QStringLiteral("Source unit, e.g. km, lb, c.")}});
    properties.insert(QStringLiteral("to"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"), QStringLiteral("Target unit, e.g. mi, kg, f.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"),
                  QJsonArray{QStringLiteral("value"), QStringLiteral("from"), QStringLiteral("to")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int UnitConvertTool::timeoutMs() const
{
    return 5000;
}

void UnitConvertTool::run(const QJsonObject &arguments,
                          std::function<void(const ToolResult &)> done)
{
    const QJsonValue rawValue = arguments.value(QStringLiteral("value"));
    double value = 0.0;
    if (rawValue.isDouble()) {
        value = rawValue.toDouble();
    } else if (rawValue.isString()) {
        bool ok = false;
        value = rawValue.toString().trimmed().toDouble(&ok);
        if (!ok) {
            done(ToolResult{false, {}, QStringLiteral("value must be a number")});
            return;
        }
    } else {
        done(ToolResult{false, {}, QStringLiteral("value must be a number")});
        return;
    }
    if (!std::isfinite(value)) {
        done(ToolResult{false, {}, QStringLiteral("value must be a finite number")});
        return;
    }

    const QString from = arguments.value(QStringLiteral("from")).toString().trimmed();
    if (from.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("from unit is required")});
        return;
    }
    const QString to = arguments.value(QStringLiteral("to")).toString().trimmed();
    if (to.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("to unit is required")});
        return;
    }

    const UnitResult result = UnitConverter::convert(value, from, to);
    if (!result.ok) {
        done(ToolResult{false, {}, result.error});
        return;
    }

    const QString output = QStringLiteral("%1 %2 = %3 %4")
                               .arg(formatNumber(value))
                               .arg(result.fromUnit)
                               .arg(formatNumber(result.value))
                               .arg(result.toUnit);
    done(ToolResult{true, output, {}});
}

void UnitConvertTool::cancel()
{
}
