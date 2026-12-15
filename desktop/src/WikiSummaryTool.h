#pragma once

#include "Tool.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUrl>

#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

class WikiSummaryTool : public Tool {
public:
    // Test seam: fetches a URL and returns a parsed JSON document.
    using JsonFetcher = std::function<void(
        const QUrl &url,
        std::function<void(bool ok, const QJsonDocument &doc,
                           const QString &error)> done)>;

    explicit WikiSummaryTool(JsonFetcher fetcher = {});
    ~WikiSummaryTool() override;

    QString name() const override;            // "wiki_summary"
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;           // 15000
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;

private:
    void fetchDefault(const QUrl &url,
                      std::function<void(bool, const QJsonDocument &, const QString &)> done);
    void complete(const QJsonDocument &doc, const QString &title, const QString &language,
                  std::function<void(const ToolResult &)> done);

    JsonFetcher m_fetcher;
    std::unique_ptr<QNetworkAccessManager> m_network;
    QSet<QNetworkReply *> m_replies;
    quint64 m_generation = 0;
};
