#include "GitInfoTool.h"

#include "FsPath.h"
#include "ProcessCapture.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace {

const QRegularExpression &refPattern()
{
    static const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_./^~@{}-]*$"));
    return pattern;
}

const QRegularExpression &filePattern()
{
    static const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z0-9_.][A-Za-z0-9_./-]*$"));
    return pattern;
}

bool isValidFile(const QString &file)
{
    if (file.startsWith(QLatin1Char('/')))
        return false;
    if (!filePattern().match(file).hasMatch())
        return false;
    const QStringList segments = file.split(QLatin1Char('/'));
    for (const QString &segment : segments) {
        if (segment == QStringLiteral(".."))
            return false;
    }
    return true;
}

} // namespace

GitInfoTool::~GitInfoTool()
{
    const QSet<ProcessCapture *> processes = m_processes;
    m_processes.clear();
    for (ProcessCapture *capture : processes) {
        QObject::disconnect(capture, nullptr, nullptr, nullptr);
        capture->cancel();
        delete capture;
    }
}

QString GitInfoTool::name() const
{
    return QStringLiteral("git_info");
}

QString GitInfoTool::description() const
{
    return QStringLiteral(
        "Inspect a git repository with read-only commands. `operation` is log (recent "
        "commits), diff (working-tree or ref changes), show (one commit), blame (per-line "
        "authors) or status (short status). Runs only the fixed read-only git subcommands, "
        "never a shell. The path must be inside $HOME or /tmp.");
}

QJsonObject GitInfoTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("operation"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("enum"), QJsonArray{QStringLiteral("log"), QStringLiteral("diff"),
                                            QStringLiteral("show"), QStringLiteral("blame"),
                                            QStringLiteral("status")}},
        {QStringLiteral("description"), QStringLiteral("Operation to perform.")}});
    properties.insert(QStringLiteral("path"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("default"), QStringLiteral("~")},
        {QStringLiteral("description"),
         QStringLiteral("Repository or any directory inside it. Absolute, ~-relative, or "
                        "relative to $HOME.")}});
    properties.insert(QStringLiteral("ref"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Revision for log, show or blame, or the base for diff. Defaults to "
                        "HEAD (empty for diff).")}});
    properties.insert(QStringLiteral("file"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Repository-relative file path. Required for blame; optional for "
                        "show and diff to limit the output.")}});
    properties.insert(QStringLiteral("pattern"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Only commits whose message matches this grep pattern (log only).")}});
    properties.insert(QStringLiteral("max"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 200},
        {QStringLiteral("default"), 20},
        {QStringLiteral("description"),
         QStringLiteral("Maximum commits (log) or lines (blame); ignored otherwise.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("operation")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int GitInfoTool::timeoutMs() const
{
    return 15000;
}

bool GitInfoTool::isConcurrentSafe() const
{
    return false;
}

ToolRisk GitInfoTool::riskLevel() const
{
    return ToolRisk::Execute;
}

void GitInfoTool::run(const QJsonObject &arguments,
                      std::function<void(const ToolResult &)> done)
{
    const QString operation =
        arguments.value(QStringLiteral("operation")).toString().trimmed();
    if (operation != QStringLiteral("log") && operation != QStringLiteral("diff")
        && operation != QStringLiteral("show") && operation != QStringLiteral("blame")
        && operation != QStringLiteral("status")) {
        done(ToolResult{false, {},
                        QStringLiteral(
                            "operation must be one of log, diff, show, blame, status")});
        return;
    }

    const QString input =
        arguments.value(QStringLiteral("path")).toString(QStringLiteral("~")).trimmed();
    QString error;
    const QString repo = FsPath::resolve(input, &error);
    if (!error.isEmpty()) {
        done(ToolResult{false, {}, error});
        return;
    }

    const QFileInfo info(repo);
    if (!info.exists() || !info.isDir()) {
        done(ToolResult{false, {}, input + QStringLiteral(" is not a directory")});
        return;
    }

    const QString ref = arguments.value(QStringLiteral("ref")).toString().trimmed();
    if (!ref.isEmpty() && !refPattern().match(ref).hasMatch()) {
        done(ToolResult{false, {}, QStringLiteral("invalid ref: ") + ref});
        return;
    }

    const QString file = arguments.value(QStringLiteral("file")).toString().trimmed();
    if (!file.isEmpty() && !isValidFile(file)) {
        done(ToolResult{false, {}, QStringLiteral("invalid file: ") + file});
        return;
    }

    if (operation == QStringLiteral("blame") && file.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("file is required for blame")});
        return;
    }

    const QString pattern = arguments.value(QStringLiteral("pattern")).toString();
    const int max = qBound(1, arguments.value(QStringLiteral("max")).toInt(20), 200);

    QStringList argv;
    argv << QStringLiteral("--no-pager") << QStringLiteral("-C") << repo;

    if (operation == QStringLiteral("log")) {
        argv << QStringLiteral("log")
             << QStringLiteral("--max-count=") + QString::number(max)
             << QStringLiteral("--date=short")
             << QStringLiteral("--format=%h %ad %an: %s");
        if (!pattern.isEmpty())
            argv << QStringLiteral("--grep=") + pattern;
        argv << (ref.isEmpty() ? QStringLiteral("HEAD") : ref);
    } else if (operation == QStringLiteral("status")) {
        argv << QStringLiteral("status") << QStringLiteral("--short")
             << QStringLiteral("--branch");
    } else if (operation == QStringLiteral("diff")) {
        argv << QStringLiteral("diff") << QStringLiteral("--no-color")
             << QStringLiteral("--no-ext-diff");
        if (!ref.isEmpty())
            argv << ref;
        if (!file.isEmpty())
            argv << QStringLiteral("--") << file;
    } else if (operation == QStringLiteral("show")) {
        argv << QStringLiteral("show") << QStringLiteral("--no-color")
             << QStringLiteral("--no-ext-diff")
             << QStringLiteral("--format=%h %ad %an%n%s%n")
             << (ref.isEmpty() ? QStringLiteral("HEAD") : ref);
        if (!file.isEmpty())
            argv << QStringLiteral("--") << file;
    } else {
        argv << QStringLiteral("blame") << QStringLiteral("--date=short")
             << QStringLiteral("--no-textconv")
             << QStringLiteral("-L 1,") + QString::number(max)
             << (ref.isEmpty() ? QStringLiteral("HEAD") : ref)
             << QStringLiteral("--") << file;
    }

    const quint64 generation = m_generation;
    const QString displayPath = FsPath::displayPath(repo);

    ProcessCapture *capture = new ProcessCapture(
        QStringLiteral("git"), argv, timeoutMs(), 256 * 1024,
        [this, generation, done, repo, operation, displayPath](
            ProcessCapture *self, const QString &out, const QString &err, bool) {
            Q_UNUSED(self);
            Q_UNUSED(repo);
            if (generation != m_generation)
                return;
            if (out.trimmed().isEmpty()) {
                if (err.isEmpty())
                    done(ToolResult{true, QStringLiteral("(no output)"), {}});
                else
                    done(ToolResult{false, {}, err.trimmed()});
                return;
            }
            QString output = operation + QStringLiteral(" in ") + displayPath;
            output += QLatin1Char('\n');
            output += out;
            done(ToolResult{true, output, {}});
        });
    m_processes.insert(capture);
    QObject::connect(capture, &ProcessCapture::finished, capture, [this, capture]() {
        m_processes.remove(capture);
        capture->deleteLater();
    });
}

void GitInfoTool::cancel()
{
    ++m_generation;

    const QSet<ProcessCapture *> processes = m_processes;
    m_processes.clear();
    for (ProcessCapture *capture : processes) {
        QObject::disconnect(capture, nullptr, nullptr, nullptr);
        capture->cancel();
        capture->deleteLater();
    }
}
