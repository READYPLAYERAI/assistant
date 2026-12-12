#include "FsPath.h"

#include <QDir>
#include <QFileInfo>

namespace {

QString canonicalOrClean(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    if (!canonical.isEmpty())
        return canonical;
    return QDir::cleanPath(info.absoluteFilePath());
}

} // namespace

namespace FsPath {

QStringList allowedRoots()
{
    QStringList roots;
    const QString home = canonicalOrClean(QDir::homePath());
    const QString tmp = canonicalOrClean(QStringLiteral("/tmp"));
    if (!home.isEmpty())
        roots.append(home);
    if (!tmp.isEmpty() && tmp != home)
        roots.append(tmp);
    return roots;
}

QString resolve(const QString &input, QString *error)
{
    if (error)
        error->clear();

    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) {
        if (error)
            *error = QStringLiteral("path must not be empty");
        return {};
    }

    QString path = trimmed;
    if (path == QStringLiteral("~")) {
        path = QDir::homePath();
    } else if (path.startsWith(QStringLiteral("~/"))) {
        path = QDir::homePath() + path.mid(1);
    } else if (path.startsWith(QLatin1Char('~'))) {
        if (error)
            *error = QStringLiteral("only ~ and ~/… are supported");
        return {};
    } else if (!QDir::isAbsolutePath(path)) {
        path = QDir::homePath() + QStringLiteral("/") + path;
    }

    const QString resolved = canonicalOrClean(path);
    const QStringList roots = allowedRoots();
    for (const QString &root : roots) {
        if (resolved == root || resolved.startsWith(root + QLatin1Char('/')))
            return resolved;
    }

    if (error)
        *error = input + QStringLiteral(" is outside the allowed roots ($HOME, /tmp)");
    return {};
}

QString displayPath(const QString &absolutePath)
{
    const QStringList roots = allowedRoots();
    for (const QString &root : roots) {
        if (absolutePath == root)
            return root;
        if (absolutePath.startsWith(root + QLatin1Char('/')))
            return absolutePath.mid(root.size() + 1);
    }
    return absolutePath;
}

const QStringList &pruneDirNames()
{
    static const QStringList names{
        QStringLiteral(".git"),
        QStringLiteral("node_modules"),
        QStringLiteral(".cache"),
        QStringLiteral("build"),
        QStringLiteral("__pycache__"),
        QStringLiteral(".venv"),
        QStringLiteral("target"),
        QStringLiteral("dist"),
    };
    return names;
}

} // namespace FsPath
