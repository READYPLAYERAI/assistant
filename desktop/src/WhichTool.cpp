#include "WhichTool.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>

QString WhichTool::name() const
{
    return QStringLiteral("which");
}

QString WhichTool::description() const
{
    return QStringLiteral(
        "Locate a program on the PATH without running it. `command` must be a bare program "
        "name, not a path.");
}

QJsonObject WhichTool::parameterSchema() const
{
    QJsonObject properties;

    properties.insert(
        QStringLiteral("command"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Program name such as `git` or `cmake`. No slashes.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("command")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int WhichTool::timeoutMs() const
{
    return 5000;
}

void WhichTool::run(const QJsonObject &arguments,
                    std::function<void(const ToolResult &)> done)
{
    const QString command = arguments.value(QStringLiteral("command")).toString().trimmed();

    static const QRegularExpression whitespace(QStringLiteral("\\s"));
    if (command.isEmpty() || command.contains(QLatin1Char('/'))
        || command.contains(whitespace) || command.startsWith(QLatin1Char('-'))) {
        done(ToolResult{false, {}, QStringLiteral("command must be a bare program name")});
        return;
    }

    const QString path = QStandardPaths::findExecutable(command);
    if (path.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("not found on PATH: %1").arg(command)});
        return;
    }

    done(ToolResult{true,
                    QStringLiteral("command: %1\npath: %2").arg(command, path),
                    {}});
}

void WhichTool::cancel()
{
}
