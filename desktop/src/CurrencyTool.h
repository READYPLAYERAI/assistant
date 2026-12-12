#pragma once

#include "Tool.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QSet>

#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

class CurrencyTool : public Tool {
public:
    // Test seam: fetches the frankfurter payload for `base` (e.g. "USD").
    using RateFetcher = std::function<void(
        const QString &base,
        std::function<void(bool ok, const QJsonObject &payload, const QString &error)> done)>;

    explicit CurrencyTool(RateFetcher fetcher = {});
    ~CurrencyTool() override;

    QString name() const override;
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;

private:
    struct CacheEntry {
        QDateTime fetchedAt;
        QString date;
        QJsonObject rates;
    };

    void fetchDefault(const QString &base,
                      std::function<void(bool, const QJsonObject &, const QString &)> done);
    void complete(const QString &from, const QString &to, double amount,
                  const QJsonObject &payload,
                  std::function<void(const ToolResult &)> done);

    RateFetcher m_fetcher;
    // ToolRunner may invoke this instance concurrently, so each call owns its
    // reply and callback. cancel() aborts all replies and bumps the generation
    // counter so late callbacks are ignored.
    std::unique_ptr<QNetworkAccessManager> m_network;
    QSet<QNetworkReply *> m_replies;
    quint64 m_generation = 0;
    QHash<QString, CacheEntry> m_cache; // key: uppercase base currency
};
