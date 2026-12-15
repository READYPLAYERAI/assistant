#include "HashFileTool.h"

#include "FsPath.h"

#include <QByteArrayView>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>

QString HashFileTool::name() const
{
    return QStringLiteral("hash_file");
}

QString HashFileTool::description() const
{
    return QStringLiteral(
        "Compute a cryptographic hash of a file's contents. algorithm is sha256 (the "
        "default), sha1, sha512 or md5. Paths must be inside $HOME or /tmp.");
}

QJsonObject HashFileTool::parameterSchema() const
{
    QJsonObject properties;

    properties.insert(
        QStringLiteral("path"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("File to hash. Absolute, ~-relative, or relative to $HOME.")}});

    properties.insert(
        QStringLiteral("algorithm"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Hash algorithm: sha256 (default), sha1, sha512 or md5.")},
            {QStringLiteral("enum"),
             QJsonArray{QStringLiteral("sha256"), QStringLiteral("sha1"),
                        QStringLiteral("sha512"), QStringLiteral("md5")}},
            {QStringLiteral("default"), QStringLiteral("sha256")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("path")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int HashFileTool::timeoutMs() const
{
    return 20000;
}

void HashFileTool::run(const QJsonObject &arguments,
                       std::function<void(const ToolResult &)> done)
{
    const QString path = arguments.value(QStringLiteral("path")).toString();
    if (path.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("path is required")});
        return;
    }

    QString algorithmName = arguments.value(QStringLiteral("algorithm")).toString();
    if (algorithmName.isEmpty())
        algorithmName = QStringLiteral("sha256");

    QCryptographicHash::Algorithm algorithm = QCryptographicHash::Sha256;
    if (algorithmName == QStringLiteral("sha256"))
        algorithm = QCryptographicHash::Sha256;
    else if (algorithmName == QStringLiteral("sha1"))
        algorithm = QCryptographicHash::Sha1;
    else if (algorithmName == QStringLiteral("sha512"))
        algorithm = QCryptographicHash::Sha512;
    else if (algorithmName == QStringLiteral("md5"))
        algorithm = QCryptographicHash::Md5;
    else {
        done(ToolResult{false, {},
                        QStringLiteral("unknown algorithm \"%1\"; use sha256, sha1, "
                                       "sha512 or md5")
                            .arg(algorithmName)});
        return;
    }

    QString error;
    const QString abs = FsPath::resolve(path, &error);
    if (abs.isEmpty()) {
        done(ToolResult{false, {}, error});
        return;
    }

    QFileInfo info(abs);
    if (info.isDir()) {
        done(ToolResult{false, {},
                        FsPath::displayPath(abs) + QStringLiteral(" is a directory")});
        return;
    }
    if (!info.exists()) {
        done(ToolResult{false, {},
                        FsPath::displayPath(abs) + QStringLiteral(" does not exist")});
        return;
    }
    if (info.size() > qint64(2) * 1024 * 1024 * 1024) {
        done(ToolResult{false, {},
                        FsPath::displayPath(abs) + QStringLiteral(" is larger than 2 GiB")});
        return;
    }

    QFile file(abs);
    if (!file.open(QIODevice::ReadOnly)) {
        done(ToolResult{false,
                        {},
                        QStringLiteral("cannot open ") + FsPath::displayPath(abs)
                            + QStringLiteral(": ") + file.errorString()});
        return;
    }

    QCryptographicHash hash(algorithm);
    QByteArray buffer(1024 * 1024, Qt::Uninitialized);
    hash.reset();
    while (true) {
        const qint64 read = file.read(buffer.data(), buffer.size());
        if (read < 0) {
            done(ToolResult{false,
                            {},
                            QStringLiteral("cannot read ") + FsPath::displayPath(abs)
                                + QStringLiteral(": ") + file.errorString()});
            return;
        }
        if (read == 0)
            break;
        hash.addData(QByteArrayView(buffer.constData(), static_cast<qsizetype>(read)));
    }

    const QString output = QString::fromLatin1(hash.result().toHex()) + QStringLiteral("  ")
        + FsPath::displayPath(abs);
    done(ToolResult{true, output, {}});
}

void HashFileTool::cancel()
{
}
