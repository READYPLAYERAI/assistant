#include "CurrencyTool.h"

#include "FormatNumber.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

bool isCurrencyCode(const QString &code)
{
    if (code.length() != 3)
        return false;
    for (const QChar ch : code) {
        if (ch < QLatin1Char('A') || ch > QLatin1Char('Z'))
            return false;
    }
    return true;
}

} // namespace

CurrencyTool::CurrencyTool(RateFetcher fetcher)
    : m_fetcher(std::move(fetcher))
{
}

CurrencyTool::~CurrencyTool() = default;

QString CurrencyTool::name() const
{
    return QStringLiteral("convert_currency");
}

QString CurrencyTool::description() const
{
    return QStringLiteral(
        "Convert an amount between currencies using daily ECB reference rates "
        "(via frankfurter.dev). Supports the major currencies published by the "
        "European Central Bank, e.g. USD, EUR, GBP, JPY, AUD, CAD, CHF, CNY, INR. "
        "Returns the rate and its reference date. Requires internet access; no API "
        "key is needed.");
}

QJsonObject CurrencyTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("amount"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("number")},
        {QStringLiteral("description"), QStringLiteral("Amount to convert.")}});
    properties.insert(QStringLiteral("from"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"), QStringLiteral("Source currency code, e.g. USD.")}});
    properties.insert(QStringLiteral("to"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"), QStringLiteral("Target currency code, e.g. EUR.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"),
                  QJsonArray{QStringLiteral("amount"), QStringLiteral("from"), QStringLiteral("to")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int CurrencyTool::timeoutMs() const
{
    return 15000;
}

void CurrencyTool::run(const QJsonObject &arguments,
                       std::function<void(const ToolResult &)> done)
{
    const QJsonValue rawAmount = arguments.value(QStringLiteral("amount"));
    double amount = 0.0;
    if (rawAmount.isDouble()) {
        amount = rawAmount.toDouble();
    } else if (rawAmount.isString()) {
        bool ok = false;
        amount = rawAmount.toString().trimmed().toDouble(&ok);
        if (!ok) {
            done(ToolResult{false, {}, QStringLiteral("amount must be a number")});
            return;
        }
    } else {
        done(ToolResult{false, {}, QStringLiteral("amount must be a number")});
        return;
    }
    if (!std::isfinite(amount)) {
        done(ToolResult{false, {}, QStringLiteral("amount must be a finite number")});
        return;
    }

    const QString from = arguments.value(QStringLiteral("from")).toString().trimmed().toUpper();
    const QString to = arguments.value(QStringLiteral("to")).toString().trimmed().toUpper();
    if (!isCurrencyCode(from) || !isCurrencyCode(to)) {
        done(ToolResult{false, {},
                        QStringLiteral("currency codes must be three letters (e.g. USD)")});
        return;
    }

    if (from == to) {
        done(ToolResult{true,
                        QStringLiteral("%1 %2 = %1 %2").arg(formatNumber(amount), from),
                        {}});
        return;
    }

    const QDateTime now = QDateTime::currentDateTimeUtc();
    const auto it = m_cache.constFind(from);
    if (it != m_cache.constEnd() && it->fetchedAt.secsTo(now) < 6 * 3600) {
        QJsonObject payload;
        payload.insert(QStringLiteral("date"), it->date);
        payload.insert(QStringLiteral("rates"), it->rates);
        complete(from, to, amount, payload, done);
        return;
    }

    const quint64 generation = m_generation;
    auto callback = [this, from, to, amount, done, generation](
                        bool ok, const QJsonObject &payload, const QString &error) {
        if (generation != m_generation)
            return;
        if (!ok) {
            done(ToolResult{false, {}, error});
            return;
        }
        complete(from, to, amount, payload, done);
    };

    if (m_fetcher) {
        m_fetcher(from, callback);
    } else {
        fetchDefault(from, callback);
    }
}

void CurrencyTool::complete(const QString &from, const QString &to, double amount,
                            const QJsonObject &payload,
                            std::function<void(const ToolResult &)> done)
{
    const QJsonObject rates = payload.value(QStringLiteral("rates")).toObject();
    if (rates.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("could not parse exchange rates")});
        return;
    }

    if (!rates.contains(to)) {
        QStringList supported = rates.keys();
        supported.sort();
        done(ToolResult{false, {},
                        QStringLiteral("currency %1 is not supported by the ECB reference rates; "
                                       "supported: %2")
                            .arg(to, supported.join(QStringLiteral(", ")))});
        return;
    }

    const double rate = rates.value(to).toDouble();
    if (!std::isfinite(rate) || rate <= 0.0) {
        done(ToolResult{false, {}, QStringLiteral("invalid exchange rate")});
        return;
    }

    const double converted = amount * rate;
    if (!std::isfinite(converted)) {
        done(ToolResult{false, {}, QStringLiteral("result is not a finite number")});
        return;
    }

    QString date = payload.value(QStringLiteral("date")).toString();
    if (date.isEmpty())
        date = QStringLiteral("unknown date");

    CacheEntry entry;
    entry.fetchedAt = QDateTime::currentDateTimeUtc();
    entry.date = date;
    entry.rates = rates;
    m_cache.insert(from, entry);

    const QString output = QStringLiteral("%1 %2 = %3 %4 (1 %2 = %5 %4; ECB reference, %6)")
                               .arg(formatNumber(amount))
                               .arg(from)
                               .arg(formatNumber(converted))
                               .arg(to)
                               .arg(QString::number(rate, 'g', 8))
                               .arg(date);
    done(ToolResult{true, output, {}});
}

void CurrencyTool::fetchDefault(const QString &base,
                                std::function<void(bool, const QJsonObject &, const QString &)> done)
{
    if (!m_network)
        m_network = std::make_unique<QNetworkAccessManager>();

    QUrl url(QStringLiteral("https://api.frankfurter.dev/v1/latest"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("base"), base);
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setTransferTimeout(10000);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("assistant/0.1"));

    QNetworkReply *reply = m_network->get(request);
    if (!reply) {
        done(false, {}, QStringLiteral("could not start exchange-rate request"));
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

        if (reply->error() != QNetworkReply::NoError) {
            done(false, {}, networkError.isEmpty()
                             ? QStringLiteral("exchange-rate request failed")
                             : networkError);
            return;
        }
        if (status < 200 || status >= 300) {
            done(false, {}, QStringLiteral("exchange-rate request failed (HTTP %1)").arg(status));
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            done(false, {}, QStringLiteral("could not parse exchange-rate response"));
            return;
        }
        done(true, doc.object(), {});
    });
}

void CurrencyTool::cancel()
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
