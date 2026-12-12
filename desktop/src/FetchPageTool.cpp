#include "FetchPageTool.h"

#include "SearchProvider.h"

#include <QJsonArray>
#include <QUrl>

namespace {

QString truncateText(const QString &text, int maxChars)
{
    if (text.size() <= maxChars)
        return text;
    return text.left(maxChars) + QStringLiteral("\n[… truncated …]");
}

} // namespace

FetchPageTool::FetchPageTool(SearchProvider *provider)
    : m_provider(provider)
{
}

QString FetchPageTool::name() const
{
    return QStringLiteral("fetch_page");
}

QString FetchPageTool::description() const
{
    return QStringLiteral(
        "Fetch a single web page and return its readable text as Markdown. Use it when you "
        "already have a URL, for example from web_search results or from the user.");
}

QJsonObject FetchPageTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("url"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"), QStringLiteral("The absolute http(s) URL to fetch.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("url")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int FetchPageTool::timeoutMs() const
{
    return 120000;
}

void FetchPageTool::run(const QJsonObject &arguments,
                        std::function<void(const ToolResult &)> done)
{
    const QString raw = arguments.value(QStringLiteral("url")).toString().trimmed();
    const QUrl url(raw);
    if (!url.isValid() || url.host().isEmpty()
        || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))) {
        done(ToolResult{false, {}, QStringLiteral("fetch_page requires an absolute http(s) URL")});
        return;
    }

    m_provider->fetchPage(raw, [done](const QString &markdown, const QString &error) {
        if (!error.isEmpty()) {
            done(ToolResult{false, {}, error});
            return;
        }
        if (markdown.trimmed().isEmpty()) {
            done(ToolResult{false, {}, QStringLiteral("fetch_page returned no content")});
            return;
        }
        done(ToolResult{true, truncateText(markdown, 20000), {}});
    });
}

void FetchPageTool::cancel()
{
    m_provider->cancel();
}
