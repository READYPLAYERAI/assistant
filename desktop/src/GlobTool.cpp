#include "GlobTool.h"

#include "FsPath.h"
#include "ProcessCapture.h"

#include <QFileInfo>
#include <QJsonArray>

QString GlobTool::name() const
{
    return QStringLiteral("glob");
}

QString GlobTool::description() const
{
    return QStringLiteral(
        "Find files by name under a directory. `pattern` is a find(1) -name glob such as "
        "`*.cpp`. Skips .git, node_modules, .cache, build, __pycache__, .venv, target and "
        "dist. Paths must be inside $HOME or /tmp.");
}

QJsonObject GlobTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("pattern"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Shell glob matched against file names, e.g. *.cpp or Makefile.")}});
    properties.insert(QStringLiteral("path"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("default"), QStringLiteral("~")},
        {QStringLiteral("description"),
         QStringLiteral("Directory to search. Absolute, ~-relative, or relative to $HOME.")}});
    properties.insert(QStringLiteral("max"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 2000},
        {QStringLiteral("default"), 500}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("pattern")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int GlobTool::timeoutMs() const
{
    return 15000;
}

void GlobTool::run(const QJsonObject &arguments,
                   std::function<void(const ToolResult &)> done)
{
    const QString input =
        arguments.value(QStringLiteral("path")).toString(QStringLiteral("~")).trimmed();
    QString error;
    const QString abs = FsPath::resolve(input, &error);
    if (!error.isEmpty()) {
        done(ToolResult{false, {}, error});
        return;
    }

    const QFileInfo info(abs);
    if (!info.exists() || !info.isDir()) {
        done(ToolResult{false, {}, QStringLiteral("no such directory: ") + input});
        return;
    }

    const QString pattern = arguments.value(QStringLiteral("pattern")).toString();
    if (pattern.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("pattern must not be empty")});
        return;
    }

    const int max = qBound(1, arguments.value(QStringLiteral("max")).toInt(500), 2000);

    QStringList argv;
    argv << abs << QStringLiteral("(");
    const QStringList pruned = FsPath::pruneDirNames();
    for (int i = 0; i < pruned.size(); ++i) {
        if (i > 0)
            argv << QStringLiteral("-o");
        argv << QStringLiteral("-name") << pruned.at(i);
    }
    argv << QStringLiteral(")") << QStringLiteral("-prune") << QStringLiteral("-o")
         << QStringLiteral("-type") << QStringLiteral("f") << QStringLiteral("-name")
         << pattern << QStringLiteral("-print");

    ProcessCapture *capture = new ProcessCapture(
        QStringLiteral("find"), argv, timeoutMs(), 256 * 1024,
        [done, abs, pattern, max](ProcessCapture *self, const QString &out, const QString &err,
                                  bool) {
            Q_UNUSED(self);
            if (out.trimmed().isEmpty()) {
                if (!err.isEmpty()) {
                    done(ToolResult{false, {}, err});
                } else {
                    done(ToolResult{true,
                                    QStringLiteral("No files matching '") + pattern
                                        + QStringLiteral("' under ") + abs,
                                    {}});
                }
                return;
            }

            QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            const QString prefix = abs + QLatin1Char('/');
            for (QString &line : lines) {
                if (line.startsWith(prefix))
                    line.remove(0, prefix.size());
            }
            lines.sort(Qt::CaseSensitive);

            const bool capped = lines.size() > max;
            if (capped)
                lines = lines.mid(0, max);

            QString output = lines.join(QLatin1Char('\n'));
            if (capped)
                output += QStringLiteral("\n[… truncated at ") + QString::number(max)
                    + QStringLiteral(" results …]");
            done(ToolResult{true, output, {}});
        },
        this);
    m_running.insert(capture);
    connect(capture, &ProcessCapture::finished, this, [this](ProcessCapture *self) {
        m_running.remove(self);
        self->deleteLater();
    });
    if (capture->isDone()) {
        m_running.remove(capture);
        capture->deleteLater();
    }
}

void GlobTool::cancel()
{
    const auto captures = m_running;
    for (ProcessCapture *capture : captures)
        capture->cancel();
}
