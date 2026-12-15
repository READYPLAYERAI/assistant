#include "FileStatTool.h"

#include "FsPath.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QMimeDatabase>
#include <QStringList>

#include <utility>

namespace {

QString permissionString(QFile::Permissions permissions)
{
    QString out;
    const std::pair<QFileDevice::Permission, char> bits[] = {
        {QFileDevice::ReadUser, 'r'},    {QFileDevice::WriteUser, 'w'},
        {QFileDevice::ExeUser, 'x'},     {QFileDevice::ReadGroup, 'r'},
        {QFileDevice::WriteGroup, 'w'},  {QFileDevice::ExeGroup, 'x'},
        {QFileDevice::ReadOther, 'r'},   {QFileDevice::WriteOther, 'w'},
        {QFileDevice::ExeOther, 'x'},
    };
    for (const auto &bit : bits)
        out.append((permissions & bit.first) ? QLatin1Char(bit.second) : QLatin1Char('-'));
    return out;
}

} // namespace

QString FileStatTool::name() const
{
    return QStringLiteral("file_stat");
}

QString FileStatTool::description() const
{
    return QStringLiteral(
        "Report metadata for a file or directory: type, size, timestamps, permissions, "
        "owner, group and MIME type. Paths must be inside $HOME or /tmp.");
}

QJsonObject FileStatTool::parameterSchema() const
{
    QJsonObject properties;

    properties.insert(
        QStringLiteral("path"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("File or directory to inspect. Absolute, ~-relative, or "
                            "relative to $HOME.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("path")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int FileStatTool::timeoutMs() const
{
    return 5000;
}

void FileStatTool::run(const QJsonObject &arguments,
                       std::function<void(const ToolResult &)> done)
{
    const QString path = arguments.value(QStringLiteral("path")).toString();
    if (path.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("path is required")});
        return;
    }

    QString error;
    const QString abs = FsPath::resolve(path, &error);
    if (abs.isEmpty()) {
        done(ToolResult{false, {}, error});
        return;
    }

    QFileInfo info(abs);
    if (!info.exists() && !info.isSymLink()) {
        done(ToolResult{false, {},
                        FsPath::displayPath(abs) + QStringLiteral(" does not exist")});
        return;
    }

    QStringList lines;
    lines.append(QStringLiteral("path: ") + FsPath::displayPath(abs));

    if (info.isFile())
        lines.append(QStringLiteral("type: file"));
    else if (info.isDir())
        lines.append(QStringLiteral("type: directory"));
    else if (info.isSymLink())
        lines.append(QStringLiteral("type: symlink"));
    else
        lines.append(QStringLiteral("type: other"));

    if (info.isFile())
        lines.append(QStringLiteral("size: %1 bytes").arg(info.size()));

    const QString mimeName =
        QMimeDatabase().mimeTypeForFile(abs, QMimeDatabase::MatchExtension).name();
    lines.append(QStringLiteral("mime: ") + mimeName);

    if (info.lastModified().isValid())
        lines.append(QStringLiteral("modified: ")
                     + info.lastModified().toString(Qt::ISODate));
    if (info.lastRead().isValid())
        lines.append(QStringLiteral("accessed: ") + info.lastRead().toString(Qt::ISODate));

    lines.append(QStringLiteral("permissions: ") + permissionString(info.permissions()));

    const QString owner = info.owner().isEmpty() ? QString::number(info.ownerId())
                                                 : info.owner();
    const QString group = info.group().isEmpty() ? QString::number(info.groupId())
                                                 : info.group();
    lines.append(QStringLiteral("owner: %1 (%2), group: %3 (%4)")
                     .arg(owner)
                     .arg(info.ownerId())
                     .arg(group)
                     .arg(info.groupId()));

    if (info.isSymLink())
        lines.append(QStringLiteral("symlink target: ") + info.symLinkTarget());

    done(ToolResult{true, lines.join(QLatin1Char('\n')), {}});
}

void FileStatTool::cancel()
{
}
