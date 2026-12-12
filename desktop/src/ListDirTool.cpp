#include "ListDirTool.h"

#include "FsPath.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>

namespace {

constexpr int kMaxEntries = 1000;

void collectEntries(const QString &dirPath, const QString &rootPath, int level, int maxDepth,
                    QStringList *lines, int *count, bool *truncated)
{
    if (*truncated)
        return;

    const QDir dir(dirPath);
    const QFileInfoList entries = dir.entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo &info : entries) {
        if (*count >= kMaxEntries) {
            *truncated = true;
            return;
        }

        QString line = QDir(rootPath).relativeFilePath(info.absoluteFilePath());
        if (info.isDir())
            line += QLatin1Char('/');
        else if (info.isFile())
            line += QStringLiteral(" (") + QString::number(info.size()) + QStringLiteral(" B)");
        lines->append(line);
        ++(*count);

        if (level < maxDepth && info.isDir() && !info.isSymLink()
            && !FsPath::pruneDirNames().contains(info.fileName())) {
            collectEntries(info.absoluteFilePath(), rootPath, level + 1, maxDepth, lines, count,
                           truncated);
        }
    }
}

} // namespace

QString ListDirTool::name() const
{
    return QStringLiteral("list_dir");
}

QString ListDirTool::description() const
{
    return QStringLiteral(
        "List a directory's contents (non-recursive by default), including hidden entries. "
        "Files show their size in bytes. Paths must be inside $HOME or /tmp.");
}

QJsonObject ListDirTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("path"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Directory to list. Absolute, ~-relative, or relative to $HOME.")}});
    properties.insert(QStringLiteral("depth"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 3},
        {QStringLiteral("default"), 1},
        {QStringLiteral("description"), QStringLiteral("How many directory levels to list.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("path")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int ListDirTool::timeoutMs() const
{
    return 5000;
}

void ListDirTool::run(const QJsonObject &arguments,
                      std::function<void(const ToolResult &)> done)
{
    const QString input = arguments.value(QStringLiteral("path")).toString().trimmed();
    QString error;
    const QString abs = FsPath::resolve(input, &error);
    if (!error.isEmpty()) {
        done(ToolResult{false, {}, error});
        return;
    }

    const QFileInfo info(abs);
    if (!info.exists()) {
        done(ToolResult{false, {}, QStringLiteral("no such directory: ") + input});
        return;
    }
    if (!info.isDir()) {
        done(ToolResult{false, {},
                        QStringLiteral("not a directory: ") + input + QStringLiteral(", use read_file")});
        return;
    }

    int depth = arguments.value(QStringLiteral("depth")).toInt(1);
    if (depth < 1 || depth > 3) {
        done(ToolResult{false, {}, QStringLiteral("depth must be between 1 and 3")});
        return;
    }

    QStringList lines;
    int count = 0;
    bool truncated = false;
    collectEntries(abs, abs, 1, depth, &lines, &count, &truncated);

    lines.sort(Qt::CaseSensitive);

    QString output = abs + QLatin1Char('/');
    if (lines.isEmpty()) {
        output += QStringLiteral("\n(empty directory)");
    } else {
        output += QLatin1Char('\n') + lines.join(QLatin1Char('\n'));
    }
    if (truncated)
        output += QStringLiteral("\n[… truncated at 1000 entries …]");

    done(ToolResult{true, output, {}});
}

void ListDirTool::cancel()
{
}
