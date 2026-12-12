#include "WebSearchTool.h"

#include "SearchProvider.h"
#include "Settings.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QStringList>

namespace {

QString truncateText(const QString &text, int maxChars)
{
    if (text.size() <= maxChars)
        return text;
    return text.left(maxChars) + QStringLiteral("\n[… truncated …]");
}

} // namespace

WebSearchTool::WebSearchTool(SearchProvider *provider)
    : m_provider(provider)
{
}

QString WebSearchTool::name() const
{
    return QStringLiteral("web_search");
}

QString WebSearchTool::description() const
{
    return QStringLiteral(
        "Search the web with Kagi and return ranked results (title, URL, snippet). Use it for "
        "current events, facts past your training cutoff, or anything you are not sure about. "
        "Prefer short, specific queries. Set fetch_content=true to also fetch the readable text "
        "of each result, which is slower but gives you the full page.");
}

QJsonObject WebSearchTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("query"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"), QStringLiteral("The search query.")}});
    properties.insert(QStringLiteral("num_results"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("description"), QStringLiteral("How many results to return (1-10).")}});
    properties.insert(QStringLiteral("fetch_content"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("boolean")},
        {QStringLiteral("description"), QStringLiteral("Also fetch readable page content for every result.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("query")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int WebSearchTool::timeoutMs() const
{
    return 180000;
}

void WebSearchTool::run(const QJsonObject &arguments,
                        std::function<void(const ToolResult &)> done)
{
    const QString query = arguments.value(QStringLiteral("query")).toString().trimmed();
    if (query.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("web_search requires a non-empty 'query'")});
        return;
    }

    int count = Settings::instance().searchNumResults();
    const QJsonValue countValue = arguments.value(QStringLiteral("num_results"));
    if (countValue.isDouble()) {
        count = countValue.toInt();
    } else if (countValue.isString()) {
        bool ok = false;
        const int parsed = countValue.toString().toInt(&ok);
        if (ok)
            count = parsed;
    }
    count = qBound(1, count, 10);

    bool fetchContent = Settings::instance().searchFetchContent();
    const QJsonValue fetchValue = arguments.value(QStringLiteral("fetch_content"));
    if (fetchValue.isBool()) {
        fetchContent = fetchValue.toBool();
    } else if (fetchValue.isString()) {
        const QString text = fetchValue.toString().trimmed().toLower();
        if (text == QStringLiteral("true"))
            fetchContent = true;
        else if (text == QStringLiteral("false"))
            fetchContent = false;
    }

    m_provider->search(query, count, fetchContent,
                       [done, query](const SearchOutcome &outcome) {
                           if (!outcome.error.isEmpty()) {
                               done(ToolResult{false, {}, outcome.error});
                               return;
                           }
                           if (outcome.results.isEmpty()) {
                               done(ToolResult{true, QStringLiteral("No results found for: ") + query, {}});
                               return;
                           }

                           QStringList lines;
                           for (int i = 0; i < outcome.results.size(); i++) {
                               const SearchResult &result = outcome.results.at(i);
                               lines.append(QStringLiteral("--- Result %1 ---").arg(i + 1));
                               lines.append(QStringLiteral("Title: ") + result.title);
                               lines.append(QStringLiteral("Link: ") + result.link);
                               lines.append(QStringLiteral("Snippet: ") + result.snippet);
                               if (!result.content.isEmpty()) {
                                   lines.append(QStringLiteral("Content:"));
                                   lines.append(truncateText(result.content, 5000));
                               }
                               lines.append(QString());
                           }

                           const QString text = truncateText(lines.join(QStringLiteral("\n")), 20000);
                           done(ToolResult{true, text, {}});
                       });
}

void WebSearchTool::cancel()
{
    m_provider->cancel();
}
