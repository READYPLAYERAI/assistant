#pragma once

#include "Tool.h"

#include <QJsonObject>
#include <QSet>
#include <QUrl>

#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

class WeatherTool : public Tool {
public:
    // Test seam: fetches a URL and returns a parsed JSON object.
    using JsonFetcher = std::function<void(
        const QUrl &url,
        std::function<void(bool ok, const QJsonObject &json, const QString &error)> done)>;

    explicit WeatherTool(JsonFetcher fetcher = {});
    ~WeatherTool() override;

    QString name() const override;            // "weather"
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;           // 20000
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;

private:
    void fetchDefault(const QUrl &url,
                      std::function<void(bool, const QJsonObject &, const QString &)> done);
    void geocode(const QString &location,
                 std::function<void(bool, const QJsonObject &, const QString &)> done);
    void complete(const QJsonObject &geo, const QJsonObject &forecast, int days,
                  std::function<void(const ToolResult &)> done);

    JsonFetcher m_fetcher;
    std::unique_ptr<QNetworkAccessManager> m_network;
    QSet<QNetworkReply *> m_replies;
    quint64 m_generation = 0;
};
