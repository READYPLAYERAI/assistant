#include "ToolPresentation.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonValue>
#include <QStringList>
#include <QVariant>

namespace toolpres {

QJsonObject argumentsOf(const QJsonObject &toolCall)
{
    const QJsonObject function = toolCall.value(QStringLiteral("function")).toObject();
    const QJsonValue raw = function.value(QStringLiteral("arguments"));
    if (raw.isObject())
        return raw.toObject();
    if (!raw.isString())
        return QJsonObject();
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toString().toUtf8());
    return doc.isObject() ? doc.object() : QJsonObject();
}

QString toolNameOf(const QJsonObject &toolCall)
{
    const QJsonObject function = toolCall.value(QStringLiteral("function")).toObject();
    return function.value(QStringLiteral("name")).toString();
}

QString actionLabel(const QJsonObject &toolCall)
{
    const QString name = toolNameOf(toolCall);
    const QJsonObject arguments = argumentsOf(toolCall);

    if (name == QStringLiteral("web_search")) {
        const QString query = arguments.value(QStringLiteral("query")).toString().simplified();
        return QStringLiteral("searching for \"%1\"").arg(query);
    }
    if (name == QStringLiteral("fetch_page")) {
        const QString url = arguments.value(QStringLiteral("url")).toString().simplified();
        return QStringLiteral("reading %1").arg(url);
    }

    QString value;
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        if (it.value().isString() && !it.value().toString().isEmpty()) {
            value = it.value().toString().simplified();
            break;
        }
    }
    if (value.isEmpty())
        return QStringLiteral("using %1").arg(name);
    return QStringLiteral("using %1 \"%2\"").arg(name, value);
}

QString primaryTarget(const QJsonObject &toolCall)
{
    const QJsonObject arguments = argumentsOf(toolCall);
    const QStringList preferred = {
        QStringLiteral("path"),  QStringLiteral("url"),       QStringLiteral("host"),
        QStringLiteral("query"), QStringLiteral("word"),      QStringLiteral("title"),
        QStringLiteral("expression"), QStringLiteral("pattern"),
        QStringLiteral("operation"), QStringLiteral("name"),
    };
    for (const QString &key : preferred) {
        const QString value = arguments.value(key).toString().trimmed();
        if (!value.isEmpty())
            return value;
    }
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        if (it.value().isString() && !it.value().toString().isEmpty())
            return it.value().toString();
    }
    return QString();
}

QString summarizeArguments(const QJsonObject &arguments, int maxChars)
{
    if (maxChars <= 0)
        return QString();

    QStringList parts;
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        QString value;
        if (it.value().isString())
            value = it.value().toString().simplified();
        else if (it.value().isDouble() || it.value().isBool())
            value = it.value().toVariant().toString();
        else
            continue;
        parts.append(it.key() + QLatin1Char('=') + value);
    }

    const QString joined = parts.join(QStringLiteral("; "));
    if (joined.size() <= maxChars)
        return joined;
    if (maxChars == 1)
        return QStringLiteral("…");
    return joined.left(maxChars - 1) + QStringLiteral("…");
}

QString expandUser(const QString &path)
{
    if (path == QStringLiteral("~"))
        return QDir::homePath();
    if (path.startsWith(QStringLiteral("~/")))
        return QDir::homePath() + path.mid(1);
    return path;
}

bool isSensitivePath(const QString &path)
{
    const QString p = QDir::cleanPath(expandUser(path));
    const QString home = QDir::homePath();
    const QString lower = p.toLower();

    const QStringList dirs = {
        home + QStringLiteral("/.ssh"),
        home + QStringLiteral("/.gnupg"),
        home + QStringLiteral("/.aws"),
        home + QStringLiteral("/.local/share/keyrings"),
        home + QStringLiteral("/.config/kwalletd"),
        home + QStringLiteral("/.mozilla"),
        home + QStringLiteral("/.thunderbird"),
    };
    for (const QString &dir : dirs) {
        if (p == dir || p.startsWith(dir + QLatin1Char('/')))
            return true;
    }
    if (p == home + QStringLiteral("/.config/kwalletrc"))
        return true;

    const QString homeLower = home.toLower();
    if (lower.startsWith(homeLower + QStringLiteral("/.config/"))
        && (lower.contains(QStringLiteral("keyring")) || lower.contains(QStringLiteral("wallet"))
            || lower.contains(QStringLiteral("chrom"))))
        return true;
    if (lower.startsWith(homeLower + QStringLiteral("/.local/share/"))
        && (lower.contains(QStringLiteral("keyring")) || lower.contains(QStringLiteral("chrom"))))
        return true;

    const QStringList suffixes = {
        QStringLiteral(".kdbx"), QStringLiteral(".kdb"), QStringLiteral(".pem"),
        QStringLiteral(".key"), QStringLiteral(".p12"), QStringLiteral(".pfx"),
    };
    const QStringList segments = p.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &segment : segments) {
        for (const QString &suffix : suffixes) {
            if (segment.endsWith(suffix, Qt::CaseInsensitive))
                return true;
        }
    }

    return false;
}

} // namespace toolpres
