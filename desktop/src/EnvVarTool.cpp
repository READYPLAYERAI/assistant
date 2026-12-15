#include "EnvVarTool.h"

#include <QJsonObject>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStringList>

QString EnvVarTool::name() const
{
    return QStringLiteral("env_var");
}

QString EnvVarTool::description() const
{
    return QStringLiteral(
        "Read an environment variable, or list variable names. Values are never printed "
        "for secret-looking names (KEY, TOKEN, SECRET, PASS, CREDENTIAL, AUTH, SESSION, "
        "COOKIE, PRIVATE, SALT, SEED). Provide `name` to read one variable; omit it to list "
        "names only.");
}

QJsonObject EnvVarTool::parameterSchema() const
{
    QJsonObject properties;

    properties.insert(
        QStringLiteral("name"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Variable name, e.g. `HOME`. Omit to list names only.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int EnvVarTool::timeoutMs() const
{
    return 5000;
}

ToolRisk EnvVarTool::riskLevel() const
{
    return ToolRisk::Privacy;
}

void EnvVarTool::run(const QJsonObject &arguments,
                     std::function<void(const ToolResult &)> done)
{
    const QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    const QString name = arguments.value(QStringLiteral("name")).toString().trimmed();

    if (name.isEmpty()) {
        QStringList keys = environment.keys();
        keys.sort(Qt::CaseSensitive);

        const int total = keys.size();
        QStringList lines;
        lines.append(QStringLiteral("%1 variables").arg(total));

        const int shown = qMin(total, 500);
        for (int i = 0; i < shown; ++i)
            lines.append(keys.at(i));
        if (total > 500)
            lines.append(QStringLiteral("[truncated at 500 names]"));

        done(ToolResult{true, lines.join(QLatin1Char('\n')), {}});
        return;
    }

    if (!environment.contains(name)) {
        done(ToolResult{false, {},
                        QStringLiteral("environment variable %1 is not set").arg(name)});
        return;
    }

    static const QRegularExpression secretPattern(
        QStringLiteral("(?i)(key|token|secret|pass|credential|auth|session|cookie|private|"
                       "salt|seed)"));
    if (secretPattern.match(name).hasMatch()) {
        done(ToolResult{true, QStringLiteral("%1=(redacted)").arg(name), {}});
        return;
    }

    QString value = environment.value(name);
    constexpr int kMaxValueBytes = 50 * 1024;
    if (value.size() > kMaxValueBytes)
        value = value.left(kMaxValueBytes) + QStringLiteral("[truncated at 50 KiB]");

    done(ToolResult{true, QStringLiteral("%1=%2").arg(name, value), {}});
}

void EnvVarTool::cancel()
{
}
