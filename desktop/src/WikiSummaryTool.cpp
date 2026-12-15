#include "WikiSummaryTool.h"

#include <QJsonArray>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <QVariant>

#include <utility>

WikiSummaryTool::WikiSummaryTool(JsonFetcher fetcher)
    : m_fetcher(std::move(fetcher))
{
}

WikiSummaryTool::~WikiSummaryTool()
{
    cancel();
}

QString WikiSummaryTool::name() const
{
    return QStringLiteral("wiki_summary");
}

QString WikiSummaryTool::description() const
{
    return QStringLiteral(
        "Look up a Wikipedia article summary: title, short description, plain-text "
        "extract and the article URL, via the Wikipedia REST API. language is a two- or "
        "three-letter code such as \"en\" (default) or \"de\". Requires internet access; "
        "no API key is needed.");
}

QJsonObject WikiSummaryTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("title"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Article title, for example \"Ada Lovelace\".")}});
    properties.insert(QStringLiteral("language"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("default"), QStringLiteral("en")},
        {QStringLiteral("description"),
         QStringLiteral("Two- or three-letter language code, default \"en\".")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("title")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int WikiSummaryTool::timeoutMs() const
{
    return 15000;
}

void WikiSummaryTool::run(const QJsonObject &arguments,
                          std::function<void(const ToolResult &)> done)
{
    const QString title = arguments.value(QStringLiteral("title")).toString().trimmed();
    if (title.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("title is required")});
        return;
    }

    QString language = QStringLiteral("en");
    const QJsonValue rawLanguage = arguments.value(QStringLiteral("language"));
    if (!rawLanguage.isUndefined() && !rawLanguage.isNull()) {
        language = rawLanguage.toString().trimmed().toLower();
        static const QRegularExpression languagePattern(QStringLiteral("^[a-z]{2,3}$"));
        if (!languagePattern.match(language).hasMatch()) {
            done(ToolResult{false, {},
                            QStringLiteral("language must be a two- or three-letter code "
                                           "such as \"en\"")});
            return;
        }
    }

    const QString titleWithUnderscores = title.split(QLatin1Char(' ')).join(QLatin1Char('_'));
    const QUrl url(QStringLiteral("https://") + language
                   + QStringLiteral(".wikipedia.org/api/rest_v1/page/summary/")
                   + QString::fromLatin1(QUrl::toPercentEncoding(titleWithUnderscores)));

    const quint64 generation = m_generation;
    auto callback = [this, title, language, done, generation](bool ok, const QJsonDocument &doc,
                                                             const QString &error) {
        if (generation != m_generation)
            return;
        if (!ok) {
            done(ToolResult{false, {}, error});
            return;
        }
        complete(doc, title, language, done);
    };

    if (m_fetcher) {
        m_fetcher(url, callback);
    } else {
        fetchDefault(url, callback);
    }
}

void WikiSummaryTool::complete(const QJsonDocument &doc, const QString &title,
                               const QString &language,
                               std::function<void(const ToolResult &)> done)
{
    Q_UNUSED(language);
    const QJsonObject root = doc.object();

    const QString pageTitle = root.value(QStringLiteral("title")).toString();
    if (pageTitle.isEmpty()) {
        done(ToolResult{false, {},
                        QStringLiteral("Wikipedia returned no article for \"%1\"").arg(title)});
        return;
    }

    const QString description = root.value(QStringLiteral("description")).toString();
    const QString extract = root.value(QStringLiteral("extract")).toString();
    const QString type = root.value(QStringLiteral("type")).toString();
    const QString pageUrl =
        root.value(QStringLiteral("content_urls"))
            .toObject()
            .value(QStringLiteral("desktop"))
            .toObject()
            .value(QStringLiteral("page"))
            .toString();

    QStringList lines;
    if (description.isEmpty())
        lines << pageTitle;
    else
        lines << QStringLiteral("%1 (%2)").arg(pageTitle, description);
    if (!extract.isEmpty())
        lines << extract;
    if (type == QStringLiteral("disambiguation"))
        lines << QStringLiteral("(disambiguation page; see one of the linked articles)");
    if (!pageUrl.isEmpty())
        lines << pageUrl;

    done(ToolResult{true, lines.join(QStringLiteral("\n")), {}});
}

void WikiSummaryTool::fetchDefault(
    const QUrl &url,
    std::function<void(bool, const QJsonDocument &, const QString &)> done)
{
    if (!m_network)
        m_network = std::make_unique<QNetworkAccessManager>();

    QNetworkRequest request(url);
    request.setTransferTimeout(10000);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("assistant/0.1"));

    QNetworkReply *reply = m_network->get(request);
    if (!reply) {
        done(false, {}, QStringLiteral("could not start Wikipedia request"));
        return;
    }
    m_replies.insert(reply);

    QObject::connect(reply, &QNetworkReply::finished, reply, [this, reply, done, url]() {
        m_replies.remove(reply);
        const QVariant statusVar = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const int status = statusVar.isValid() ? statusVar.toInt() : 0;
        const QString networkError =
            reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (status == 200) {
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
            if (parseError.error != QJsonParseError::NoError) {
                done(false, {}, QStringLiteral("could not parse Wikipedia response"));
                return;
            }
            done(true, doc, {});
            return;
        }

        if (status == 404) {
            const QString host = url.host();
            const QString language = host.left(host.indexOf(QLatin1Char('.')));
            const QString title = QUrl::fromPercentEncoding(url.fileName().toUtf8());
            done(false, {},
                 QStringLiteral("no Wikipedia article titled \"%1\" in %2")
                     .arg(title, language));
            return;
        }

        if (status > 0) {
            done(false, {},
                 QStringLiteral("Wikipedia request failed (HTTP %1)").arg(status));
            return;
        }

        done(false, {}, QStringLiteral("Wikipedia request failed: %1").arg(networkError));
    });
}

void WikiSummaryTool::cancel()
{
    ++m_generation;
    const QSet<QNetworkReply *> replies = m_replies;
    m_replies.clear();
    for (QNetworkReply *reply : replies) {
        QObject::disconnect(reply, nullptr, nullptr, nullptr);
        reply->abort();
        reply->deleteLater();
    }
}
