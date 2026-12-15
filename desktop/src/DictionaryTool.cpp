#include "DictionaryTool.h"

#include <QJsonArray>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariant>

#include <utility>

namespace {

int countRenderableDefinitions(const QJsonArray &entries)
{
    int count = 0;
    for (const QJsonValue &entryValue : entries) {
        if (!entryValue.isObject())
            continue;
        for (const QJsonValue &meaningValue :
             entryValue.toObject().value(QStringLiteral("meanings")).toArray()) {
            if (!meaningValue.isObject())
                continue;
            for (const QJsonValue &defValue :
                 meaningValue.toObject().value(QStringLiteral("definitions")).toArray()) {
                if (defValue.isObject()
                    && !defValue.toObject()
                            .value(QStringLiteral("definition"))
                            .toString()
                            .trimmed()
                            .isEmpty()) {
                    ++count;
                }
            }
        }
    }
    return count;
}

// Returns the largest prefix of `bytes` no longer than `maxBytes` that ends on a
// complete UTF-8 sequence boundary.
QByteArray utf8Prefix(const QByteArray &bytes, int maxBytes)
{
    if (bytes.size() <= maxBytes)
        return bytes;
    int end = maxBytes;
    if (end < bytes.size()
        && (static_cast<unsigned char>(bytes.at(end)) & 0xC0) == 0x80) {
        while (end > 0
               && (static_cast<unsigned char>(bytes.at(end - 1)) & 0xC0) == 0x80) {
            --end;
        }
        if (end > 0)
            --end;
    }
    return bytes.left(end);
}

} // namespace

DictionaryTool::DictionaryTool(JsonFetcher fetcher)
    : m_fetcher(std::move(fetcher))
{
}

DictionaryTool::~DictionaryTool()
{
    cancel();
}

QString DictionaryTool::name() const
{
    return QStringLiteral("dictionary");
}

QString DictionaryTool::description() const
{
    return QStringLiteral(
        "Look up the definition of a word using dictionaryapi.dev. word is the word to "
        "look up. language is an optional two- or three-letter lowercase code such as "
        "\"en\" (default), \"fr\" or \"es\". Returns the phonetics, parts of speech and "
        "definitions. Requires internet access; no API key is needed.");
}

QJsonObject DictionaryTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("word"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("The word to look up, e.g. \"serendipity\".")}});
    properties.insert(QStringLiteral("language"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Two- or three-letter lowercase language code such as \"en\" "
                        "(default), \"fr\" or \"es\".")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("word")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int DictionaryTool::timeoutMs() const
{
    return 15000;
}

void DictionaryTool::run(const QJsonObject &arguments,
                         std::function<void(const ToolResult &)> done)
{
    const QString word = arguments.value(QStringLiteral("word")).toString().trimmed();
    if (word.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("word is required")});
        return;
    }
    if (word.length() > 100) {
        done(ToolResult{false, {},
                        QStringLiteral("word is too long (maximum 100 characters)")});
        return;
    }

    QString language = QStringLiteral("en");
    const QJsonValue rawLanguage = arguments.value(QStringLiteral("language"));
    if (!rawLanguage.isUndefined() && !rawLanguage.isNull()) {
        if (!rawLanguage.isString()) {
            done(ToolResult{false, {},
                            QStringLiteral("language must be a 2-3 letter lowercase code "
                                           "such as en")});
            return;
        }
        language = rawLanguage.toString();
        bool valid = language.size() >= 2 && language.size() <= 3;
        for (const QChar ch : language) {
            if (ch < QLatin1Char('a') || ch > QLatin1Char('z')) {
                valid = false;
                break;
            }
        }
        if (!valid) {
            done(ToolResult{false, {},
                            QStringLiteral("language must be a 2-3 letter lowercase code "
                                           "such as en")});
            return;
        }
    }

    const QString encodedWord = QString::fromLatin1(QUrl::toPercentEncoding(word));
    const QUrl url(QStringLiteral("https://api.dictionaryapi.dev/api/v2/entries/") + language
                   + QLatin1Char('/') + encodedWord);

    const quint64 generation = m_generation;
    auto callback = [this, word, done, generation](bool ok, const QJsonDocument &doc,
                                                   const QString &error) {
        if (generation != m_generation)
            return;
        if (!ok) {
            done(ToolResult{false, {}, error});
            return;
        }
        complete(doc, word, done);
    };

    if (m_fetcher) {
        m_fetcher(url, callback);
    } else {
        fetchDefault(url, callback);
    }
}

void DictionaryTool::complete(const QJsonDocument &doc, const QString &word,
                              std::function<void(const ToolResult &)> done)
{
    if (doc.isObject()) {
        const QString title = doc.object().value(QStringLiteral("title")).toString();
        if (title.contains(QStringLiteral("No Definitions"), Qt::CaseInsensitive)) {
            done(ToolResult{false, {},
                            QStringLiteral("no definitions found for \"%1\"").arg(word)});
            return;
        }
    }
    if (doc.isArray() && doc.array().isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("no definitions found for \"%1\"").arg(word)});
        return;
    }
    if (!doc.isArray()) {
        done(ToolResult{false, {},
                        QStringLiteral("unexpected response from dictionary service")});
        return;
    }

    const QJsonArray entries = doc.array();
    const int totalDefinitions = countRenderableDefinitions(entries);
    const bool truncatedDefinitions = totalDefinitions > 20;
    const int definitionLimit = qMin(totalDefinitions, 20);

    QStringList lines;
    int rendered = 0;
    bool firstEntry = true;

    for (const QJsonValue &entryValue : entries) {
        if (rendered >= definitionLimit)
            break;
        if (!entryValue.isObject())
            continue;
        const QJsonObject entry = entryValue.toObject();

        bool hasRenderable = false;
        for (const QJsonValue &meaningValue :
             entry.value(QStringLiteral("meanings")).toArray()) {
            if (!meaningValue.isObject())
                continue;
            for (const QJsonValue &defValue :
                 meaningValue.toObject().value(QStringLiteral("definitions")).toArray()) {
                if (defValue.isObject()
                    && !defValue.toObject()
                            .value(QStringLiteral("definition"))
                            .toString()
                            .trimmed()
                            .isEmpty()) {
                    hasRenderable = true;
                    break;
                }
            }
            if (hasRenderable)
                break;
        }
        if (!hasRenderable)
            continue;

        if (!firstEntry)
            lines << QString();
        firstEntry = false;

        const QString entryWord = entry.value(QStringLiteral("word")).toString();
        lines << (entryWord.isEmpty() ? word : entryWord);

        QString phonetic = entry.value(QStringLiteral("phonetic")).toString();
        if (phonetic.isEmpty()) {
            for (const QJsonValue &phoneticValue :
                 entry.value(QStringLiteral("phonetics")).toArray()) {
                if (!phoneticValue.isObject())
                    continue;
                const QString text =
                    phoneticValue.toObject().value(QStringLiteral("text")).toString();
                if (!text.isEmpty()) {
                    phonetic = text;
                    break;
                }
            }
        }
        if (!phonetic.isEmpty())
            lines << QStringLiteral("  phonetic: %1").arg(phonetic);

        for (const QJsonValue &meaningValue : entry.value(QStringLiteral("meanings")).toArray()) {
            if (rendered >= definitionLimit)
                break;
            if (!meaningValue.isObject())
                continue;
            const QJsonObject meaning = meaningValue.toObject();
            const QString partOfSpeech = meaning.value(QStringLiteral("partOfSpeech")).toString();
            const QJsonArray definitions = meaning.value(QStringLiteral("definitions")).toArray();
            const QJsonArray meaningSynonyms =
                meaning.value(QStringLiteral("synonyms")).toArray();

            bool meaningHasRenderable = false;
            for (const QJsonValue &defValue : definitions) {
                if (defValue.isObject()
                    && !defValue.toObject()
                            .value(QStringLiteral("definition"))
                            .toString()
                            .trimmed()
                            .isEmpty()) {
                    meaningHasRenderable = true;
                    break;
                }
            }
            if (!meaningHasRenderable)
                continue;

            if (!partOfSpeech.isEmpty())
                lines << QStringLiteral("  %1").arg(partOfSpeech);

            int number = 1;
            for (const QJsonValue &defValue : definitions) {
                if (rendered >= definitionLimit)
                    break;
                if (!defValue.isObject())
                    continue;
                const QJsonObject definition = defValue.toObject();
                const QString text =
                    definition.value(QStringLiteral("definition")).toString().trimmed();
                if (text.isEmpty())
                    continue;

                lines << QStringLiteral("    %1. %2").arg(number).arg(text);
                ++number;
                ++rendered;

                const QString example =
                    definition.value(QStringLiteral("example")).toString().trimmed();
                if (!example.isEmpty())
                    lines << QStringLiteral("      example: %1").arg(example);

                QStringList synonyms;
                for (const QJsonValue &synonymValue :
                     definition.value(QStringLiteral("synonyms")).toArray()) {
                    if (synonymValue.isString())
                        synonyms << synonymValue.toString();
                }
                if (synonyms.isEmpty()) {
                    for (const QJsonValue &synonymValue : meaningSynonyms) {
                        if (synonymValue.isString())
                            synonyms << synonymValue.toString();
                    }
                }
                if (!synonyms.isEmpty()) {
                    lines << QStringLiteral("      synonyms: %1")
                                 .arg(synonyms.join(QStringLiteral(", ")));
                }
            }
        }
    }

    if (rendered == 0) {
        done(ToolResult{false, {}, QStringLiteral("no definitions found for \"%1\"").arg(word)});
        return;
    }

    if (truncatedDefinitions)
        lines << QStringLiteral("[truncated: more definitions not shown]");

    QString output = lines.join(QStringLiteral("\n"));

    const QByteArray utf8 = output.toUtf8();
    const int maxBytes = 50 * 1024;
    if (utf8.size() > maxBytes) {
        const QByteArray suffix = QStringLiteral("\n[truncated at 50 KiB]").toUtf8();
        const int keep = maxBytes - suffix.size();
        output = QString::fromUtf8(utf8Prefix(utf8, keep)) + QString::fromUtf8(suffix);
    }

    done(ToolResult{true, output, {}});
}

void DictionaryTool::fetchDefault(
    const QUrl &url,
    std::function<void(bool, const QJsonDocument &, const QString &)> done)
{
    if (!m_network)
        m_network = std::make_unique<QNetworkAccessManager>();

    QNetworkRequest request(url);
    request.setTransferTimeout(15000);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("assistant/0.1"));

    QNetworkReply *reply = m_network->get(request);
    if (!reply) {
        done(false, {}, QStringLiteral("could not start dictionary request"));
        return;
    }
    m_replies.insert(reply);

    QObject::connect(reply, &QNetworkReply::finished, reply, [this, reply, done]() {
        m_replies.remove(reply);
        const QVariant statusVar = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const int status = statusVar.isValid() ? statusVar.toInt() : 0;
        const QString networkError =
            reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (status == 200 || status == 404) {
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
            if (parseError.error != QJsonParseError::NoError) {
                done(false, {},
                     QStringLiteral("invalid JSON response from dictionary service"));
                return;
            }
            done(true, doc, {});
            return;
        }

        QString detail;
        if (status > 0)
            detail = QStringLiteral("HTTP %1").arg(status);
        else if (!networkError.isEmpty())
            detail = networkError;
        else
            detail = QStringLiteral("network error");
        done(false, {}, QStringLiteral("HTTP request failed: %1").arg(detail));
    });
}

void DictionaryTool::cancel()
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
