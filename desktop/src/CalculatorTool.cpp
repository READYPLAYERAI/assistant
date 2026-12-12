#include "CalculatorTool.h"

#include "ExpressionParser.h"
#include "FormatNumber.h"

#include <QJsonArray>

QString CalculatorTool::name() const
{
    return QStringLiteral("calculate");
}

QString CalculatorTool::description() const
{
    return QStringLiteral(
        "Evaluate a mathematical expression and return the numeric result. Supports "
        "+ - * / % ^, parentheses, factorial (!), percent (e.g. 50% of 200), constants "
        "pi/e/tau, hex (0x1F) and binary (0b1010) literals, and functions sqrt, cbrt, "
        "abs, ln, log, log2, exp, sin, cos, tan, asin, acos, atan, sinh, cosh, tanh, "
        "round, floor, ceil, mod, pow, min, max. Trigonometry uses radians.");
}

QJsonObject CalculatorTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("expression"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Arithmetic expression to evaluate, for example \"2 + 3 * 4\" or "
                        "\"sqrt(2) * pi\".")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("expression")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int CalculatorTool::timeoutMs() const
{
    return 5000;
}

void CalculatorTool::run(const QJsonObject &arguments,
                         std::function<void(const ToolResult &)> done)
{
    const QString expression = arguments.value(QStringLiteral("expression")).toString().trimmed();
    if (expression.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("expression is required")});
        return;
    }
    const CalcResult result = ExpressionParser::evaluate(expression);
    if (!result.ok) {
        done(ToolResult{false, {}, result.error});
        return;
    }
    done(ToolResult{true, formatNumber(result.value), {}});
}

void CalculatorTool::cancel()
{
}
