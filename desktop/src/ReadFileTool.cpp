#include "ReadFileTool.h"

#include "FsPath.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QStringConverter>
#include <QTextStream>

namespace {

constexpr qint64 kMaxFileSize = 5 * 1024 * 1024;
constexpr qint64 kMaxBinaryProbe = 8192;
constexpr int kMaxChars = 50 * 1024;

} // namespace

QString ReadFileTool::name() const
{
    return QStringLiteral("read_file");
}

QString ReadFileTool::description() const
{
    return QStringLiteral(
        "Read a UTF-8 text file by line, with offset/limit for long files. Refuses binary and "
        "very large files. Paths must be inside $HOME or /tmp.");
}

QJsonObject ReadFileTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("path"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("File to read. Absolute, ~-relative, or relative to $HOME.")}});
    properties.insert(QStringLiteral("offset"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 0},
        {QStringLiteral("default"), 0},
        {QStringLiteral("description"), QStringLiteral("0-based line offset to start reading from.")}});
    properties.insert(QStringLiteral("limit"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 2000},
        {QStringLiteral("default"), 2000},
        {QStringLiteral("description"), QStringLiteral("Maximum number of lines to return.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("path")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int ReadFileTool::timeoutMs() const
{
    return 5000;
}

void ReadFileTool::run(const QJsonObject &arguments,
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
        done(ToolResult{false, {}, QStringLiteral("no such file: ") + input});
        return;
    }
    if (info.isDir()) {
        done(ToolResult{false, {}, input + QStringLiteral(" is a directory, use list_dir")});
        return;
    }
    if (info.size() > kMaxFileSize) {
        done(ToolResult{false, {},
                        input + QStringLiteral(" is larger than 5 MiB; use grep to search it")});
        return;
    }

    QFile file(abs);
    if (!file.open(QIODevice::ReadOnly)) {
        done(ToolResult{false, {},
                        QStringLiteral("cannot open ") + input + QStringLiteral(": ")
                            + file.errorString()});
        return;
    }

    const QByteArray probe = file.read(kMaxBinaryProbe);
    if (probe.contains('\0')) {
        done(ToolResult{false, {}, input + QStringLiteral(" looks like a binary file")});
        return;
    }
    file.seek(0);

    int offset = arguments.value(QStringLiteral("offset")).toInt(0);
    if (offset < 0)
        offset = 0;
    const int limit = qBound(1, arguments.value(QStringLiteral("limit")).toInt(2000), 2000);

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);

    QStringList collected;
    int totalLines = 0;
    int charCount = 0;
    bool collectingDone = false;

    while (!stream.atEnd()) {
        const QString line = stream.readLine();
        if (totalLines >= offset && !collectingDone) {
            if (collected.size() >= limit || charCount >= kMaxChars) {
                collectingDone = true;
            } else {
                collected.append(line);
                charCount += line.size() + 1;
            }
        }
        ++totalLines;
    }

    const bool truncated = collectingDone;

    if (collected.isEmpty()) {
        done(ToolResult{true,
                        input + QStringLiteral(" has ") + QString::number(totalLines)
                            + QStringLiteral(" lines; offset ") + QString::number(offset)
                            + QStringLiteral(" is past the end"),
                        {}});
        return;
    }

    QString output = collected.join(QLatin1Char('\n'));
    if (truncated) {
        output += QStringLiteral("\n[… truncated; showing lines ")
            + QString::number(offset + 1) + QStringLiteral("-")
            + QString::number(offset + collected.size()) + QStringLiteral(" of ")
            + QString::number(totalLines) + QStringLiteral(" …]");
    }

    done(ToolResult{true, output, {}});
}

void ReadFileTool::cancel()
{
}
