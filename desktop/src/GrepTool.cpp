#include "GrepTool.h"

#include "FsPath.h"
#include "ProcessCapture.h"

#include <QFileInfo>
#include <QJsonArray>

namespace {

constexpr int kMaxLineChars = 300;

} // namespace

QString GrepTool::name() const
{
    return QStringLiteral("grep");
}

QString GrepTool::description() const
{
    return QStringLiteral(
        "Search file contents recursively with grep and return `path:line:text` matches. "
        "Uses fixed-string matching unless `regex` is true. Skips .git, node_modules, "
        ".cache, build, __pycache__, .venv, target and dist. Paths must be inside $HOME or "
        "/tmp.");
}

QJsonObject GrepTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("pattern"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")}});
    properties.insert(QStringLiteral("path"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("default"), QStringLiteral("~")}});
    properties.insert(QStringLiteral("glob"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Only search files whose names match this shell glob, e.g. *.cpp.")}});
    properties.insert(QStringLiteral("max"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 1000},
        {QStringLiteral("default"), 200}});
    properties.insert(QStringLiteral("regex"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("boolean")},
        {QStringLiteral("default"), false},
        {QStringLiteral("description"),
         QStringLiteral("Treat pattern as a POSIX extended regular expression.")}});
    properties.insert(QStringLiteral("ignore_case"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("boolean")},
        {QStringLiteral("default"), false}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("pattern")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int GrepTool::timeoutMs() const
{
    return 15000;
}

void GrepTool::run(const QJsonObject &arguments,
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

    const QString includeGlob = arguments.value(QStringLiteral("glob")).toString();
    const int max = qBound(1, arguments.value(QStringLiteral("max")).toInt(200), 1000);
    const bool regex = arguments.value(QStringLiteral("regex")).toBool(false);
    const bool ignoreCase = arguments.value(QStringLiteral("ignore_case")).toBool(false);

    QStringList argv;
    argv << QStringLiteral("-r") << QStringLiteral("-n") << QStringLiteral("-I")
         << QStringLiteral("--binary-files=without-match") << QStringLiteral("--color=never");
    const QStringList pruned = FsPath::pruneDirNames();
    for (const QString &name : pruned)
        argv << QStringLiteral("--exclude-dir=") + name;
    if (!includeGlob.isEmpty())
        argv << QStringLiteral("--include=") + includeGlob;
    argv << (regex ? QStringLiteral("-E") : QStringLiteral("-F"));
    if (ignoreCase)
        argv << QStringLiteral("-i");
    argv << QStringLiteral("-e") << pattern << abs;

    ProcessCapture *capture = new ProcessCapture(
        QStringLiteral("grep"), argv, timeoutMs(), 400 * 1024,
        [done, abs, pattern, max](ProcessCapture *self, const QString &out, const QString &err,
                                  bool) {
            if (out.trimmed().isEmpty()) {
                if (self->exitCode() == 1) {
                    done(ToolResult{true,
                                    QStringLiteral("No matches for '") + pattern
                                        + QStringLiteral("' under ") + abs,
                                    {}});
                } else {
                    done(ToolResult{false, {},
                                    err.isEmpty() ? QStringLiteral("grep produced no output")
                                                  : err});
                }
                return;
            }

            QStringList matches = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            const QString prefix = abs + QLatin1Char('/');
            for (QString &line : matches) {
                if (line.startsWith(prefix))
                    line.remove(0, prefix.size());
                if (line.size() > kMaxLineChars) {
                    line.truncate(kMaxLineChars);
                    line += QStringLiteral("…");
                }
            }

            const bool capped = matches.size() > max;
            if (capped)
                matches = matches.mid(0, max);

            QString output = matches.join(QLatin1Char('\n'));
            if (capped)
                output += QStringLiteral("\n[… truncated at ") + QString::number(max)
                    + QStringLiteral(" matches …]");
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

void GrepTool::cancel()
{
    const auto captures = m_running;
    for (ProcessCapture *capture : captures)
        capture->cancel();
}
