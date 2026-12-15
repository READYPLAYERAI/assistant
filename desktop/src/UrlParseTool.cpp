#include "UrlParseTool.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

namespace {

int defaultPortForScheme(const QString &scheme)
{
    if (scheme == QLatin1String("http") || scheme == QLatin1String("ws"))
        return 80;
    if (scheme == QLatin1String("https") || scheme == QLatin1String("wss"))
        return 443;
    if (scheme == QLatin1String("ftp"))
        return 21;
    if (scheme == QLatin1String("ssh"))
        return 22;
    return -1;
}

QString collapseSlashes(const QString &path)
{
    QString collapsed;
    collapsed.reserve(path.size());
    for (const QChar c : path) {
        if (c == QLatin1Char('/') && !collapsed.isEmpty()
            && collapsed.at(collapsed.size() - 1) == QLatin1Char('/')) {
            continue;
        }
        collapsed.append(c);
    }
    return collapsed;
}

QString partsOutput(const QUrl &url)
{
    QStringList lines;
    lines.append(url.scheme().isEmpty() ? QStringLiteral("scheme: (none)")
                                        : QStringLiteral("scheme: %1").arg(url.scheme()));

    const QString userName = url.userName();
    const QString password = url.password();
    if (!userName.isEmpty() || !password.isEmpty()) {
        if (password.isEmpty())
            lines.append(QStringLiteral("userinfo: %1").arg(userName));
        else
            lines.append(QStringLiteral("userinfo: %1:(redacted)").arg(userName));
    }

    lines.append(url.host().isEmpty() ? QStringLiteral("host: (none)")
                                      : QStringLiteral("host: %1").arg(url.host()));

    if (url.port() >= 0)
        lines.append(QStringLiteral("port: %1").arg(url.port()));
    else
        lines.append(QStringLiteral("port: (default)"));

    lines.append(url.path().isEmpty() ? QStringLiteral("path: /")
                                      : QStringLiteral("path: %1").arg(url.path()));

    lines.append(url.query().isEmpty() ? QStringLiteral("query: (none)")
                                       : QStringLiteral("query: %1").arg(url.query()));

    lines.append(url.fragment().isEmpty() ? QStringLiteral("fragment: (none)")
                                          : QStringLiteral("fragment: %1").arg(url.fragment()));

    return lines.join(QLatin1Char('\n'));
}

} // namespace

QString UrlParseTool::name() const
{
    return QStringLiteral("url_parse");
}

QString UrlParseTool::description() const
{
    return QStringLiteral(
        "Parse a URL. `operation` is parts (scheme, userinfo, host, port, path, query, "
        "fragment), query (decoded query parameters) or normalize (normalised and encoded "
        "forms). Passwords are never printed.");
}

QJsonObject UrlParseTool::parameterSchema() const
{
    QJsonObject properties;

    properties.insert(
        QStringLiteral("url"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Absolute or relative URL to parse.")}});

    properties.insert(
        QStringLiteral("operation"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Operation to perform: parts, query or normalize.")},
            {QStringLiteral("enum"),
             QJsonArray{QStringLiteral("parts"), QStringLiteral("query"),
                        QStringLiteral("normalize")}},
            {QStringLiteral("default"), QStringLiteral("parts")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("url")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int UrlParseTool::timeoutMs() const
{
    return 5000;
}

void UrlParseTool::run(const QJsonObject &arguments,
                       std::function<void(const ToolResult &)> done)
{
    const QString urlString = arguments.value(QStringLiteral("url")).toString();
    QString operation = arguments.value(QStringLiteral("operation")).toString();
    if (operation.isEmpty())
        operation = QStringLiteral("parts");

    const QUrl url(urlString, QUrl::StrictMode);
    if (!url.isValid()) {
        done(ToolResult{false, {}, QStringLiteral("invalid URL: %1").arg(url.errorString())});
        return;
    }

    if (operation == QStringLiteral("parts")) {
        done(ToolResult{true, partsOutput(url), {}});
        return;
    }

    if (operation == QStringLiteral("query")) {
        QString rawQuery = url.query(QUrl::FullyEncoded);
        rawQuery.replace(QLatin1Char('+'), QLatin1Char(' '));
        const QUrlQuery query(rawQuery);
        const QList<QPair<QString, QString>> items = query.queryItems(QUrl::FullyDecoded);
        if (items.isEmpty()) {
            done(ToolResult{true, QStringLiteral("(none)"), {}});
            return;
        }
        QStringList lines;
        for (const QPair<QString, QString> &item : items)
            lines.append(QStringLiteral("%1 = %2").arg(item.first, item.second));
        done(ToolResult{true, lines.join(QLatin1Char('\n')), {}});
        return;
    }

    if (operation == QStringLiteral("normalize")) {
        QUrl normalized = url;
        normalized.setPath(collapseSlashes(normalized.path()));
        normalized = normalized.adjusted(QUrl::NormalizePathSegments | QUrl::RemoveFragment);
        const int defaultPort = defaultPortForScheme(normalized.scheme());
        if (defaultPort >= 0 && normalized.port() == defaultPort)
            normalized.setPort(-1);

        QStringList lines;
        lines.append(QStringLiteral("normalized: %1")
                         .arg(normalized.toString(QUrl::FullyEncoded)));
        lines.append(QStringLiteral("encoded: %1")
                         .arg(QString::fromLatin1(QUrl(urlString).toEncoded())));
        done(ToolResult{true, lines.join(QLatin1Char('\n')), {}});
        return;
    }

    done(ToolResult{false, {},
                    QStringLiteral("operation must be parts, query or normalize")});
}

void UrlParseTool::cancel()
{
}
