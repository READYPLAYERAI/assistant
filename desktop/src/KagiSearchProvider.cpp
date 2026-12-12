#include "KagiSearchProvider.h"

#include "BrowserEngine.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <utility>

namespace {

constexpr int kMaxPages = 10;
constexpr int kLoadTimeoutMs = 45000;
constexpr int kPollBudgetMs = 10000;
constexpr int kPollIntervalMs = 500;
constexpr int kContentTimeoutMs = 30000;
constexpr int kMaxContentChars = 5000;

QString readResource(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

const QString &kagiExtractScript()
{
    static const QString script = readResource(QStringLiteral(":/tools/kagi_extract.js"));
    return script;
}

const QString &contentScript()
{
    static const QString script = []() {
        QString combined;
        combined += readResource(QStringLiteral(":/tools/readability.js"));
        combined += QLatin1Char('\n');
        combined += readResource(QStringLiteral(":/tools/turndown.js"));
        combined += QLatin1Char('\n');
        combined += readResource(QStringLiteral(":/tools/turndown-plugin-gfm.js"));
        combined += QLatin1Char('\n');
        combined += QStringLiteral(R"JS((function () {
    try {
        var doc = document.cloneNode(true);
        var article = new Readability(doc).parse();
        if (article && article.content) {
            var td = new TurndownService({ headingStyle: "atx", codeBlockStyle: "fenced" });
            turndownPluginGfm.gfm(td);
            td.addRule("removeEmptyLinks", {
                filter: function (node) {
                    return node.nodeName === "A" && !node.textContent.trim();
                },
                replacement: function () { return ""; }
            });
            return JSON.stringify({ markdown: td.turndown(article.content) });
        }
        var body = document.body ? document.body.cloneNode(true) : null;
        if (!body) return JSON.stringify({ markdown: "" });
        body.querySelectorAll("script,style,noscript,nav,header,footer,aside")
            .forEach(function (el) { el.remove(); });
        var main = body.querySelector("main, article, [role='main'], .content, #content") || body;
        var text = main.innerText || main.textContent || "";
        return JSON.stringify({ markdown: text.trim().length > 100 ? text : "" });
    } catch (e) {
        return JSON.stringify({ error: String(e) });
    }
})())JS");
        return combined;
    }();
    return script;
}

QString postProcessMarkdown(QString text)
{
    text.replace(QRegularExpression(QStringLiteral("\\[\\\\?\\[\\s*\\\\?\\]\\]\\([^)]*\\)")),
                 QString());
    text.replace(QRegularExpression(QStringLiteral(" +")), QStringLiteral(" "));
    text.replace(QRegularExpression(QStringLiteral("\\s+,")), QStringLiteral(","));
    text.replace(QRegularExpression(QStringLiteral("\\s+\\.")), QStringLiteral("."));
    text.replace(QRegularExpression(QStringLiteral("\\n{3,}")), QStringLiteral("\n\n"));
    return text.trimmed();
}

bool isAuthUrl(const QUrl &url)
{
    static const QRegularExpression re(QStringLiteral("signin|login|signup|turnstile"));
    return re.match(url.toString()).hasMatch();
}

QUrl searchUrl(const QString &query, int page)
{
    QUrl url(QStringLiteral("https://kagi.com/search"));
    QUrlQuery queryItems;
    queryItems.addQueryItem(QStringLiteral("q"), query);
    queryItems.addQueryItem(QStringLiteral("page"), QString::number(page));
    url.setQuery(queryItems);
    return url;
}

} // namespace

KagiSearchProvider::KagiSearchProvider(BrowserEngine *engine,
                                       std::function<void(std::function<void(bool)>)> ensureLogin,
                                       QObject *parent)
    : SearchProvider(QStringLiteral("kagi"), QStringLiteral("Kagi"), true, parent)
    , m_engine(engine)
    , m_ensureLogin(std::move(ensureLogin))
{
}

bool KagiSearchProvider::isReady(QString *reason) const
{
    if (m_engine && m_engine->hasCookie(QStringLiteral("kagi_session")))
        return true;
    if (reason)
        *reason = QStringLiteral("Not signed in to Kagi");
    return false;
}

void KagiSearchProvider::search(const QString &query, int maxResults, bool fetchContent,
                                std::function<void(const SearchOutcome &)> done)
{
    if (m_busy) {
        done(SearchOutcome{{}, QStringLiteral("A browser operation is already running")});
        return;
    }

    m_busy = true;
    m_cancelled = false;
    m_authAttempted = false;
    m_query = query;
    m_maxResults = qBound(1, maxResults, 10);
    m_fetchContent = fetchContent;
    m_results.clear();
    m_pageNumber = 1;
    m_contentIndex = 0;
    m_searchDone = std::move(done);

    m_engine->reloadCookies([this]() {
        if (m_cancelled || !m_searchDone)
            return;
        if (m_engine->hasCookie(QStringLiteral("kagi_session")))
            loadSearchPage();
        else
            handleAuth();
    });
}

void KagiSearchProvider::loadSearchPage()
{
    if (m_cancelled || !m_searchDone)
        return;

    m_engine->load(searchUrl(m_query, m_pageNumber), kLoadTimeoutMs,
                   [this](BrowserEngine::LoadStatus status, const QString &error) {
                       if (m_cancelled || !m_searchDone)
                           return;
                       if (status != BrowserEngine::LoadStatus::Ok) {
                           finishSearch(error.isEmpty() ? QStringLiteral("Failed to load Kagi")
                                                        : error);
                           return;
                       }
                       if (isAuthUrl(m_engine->currentUrl())) {
                           handleAuth();
                           return;
                       }
                       m_authAttempted = false;
                       m_pollTimer.start();
                       pollResults();
                   });
}

void KagiSearchProvider::pollResults()
{
    if (m_cancelled || !m_searchDone)
        return;

    if (m_pollTimer.elapsed() > kPollBudgetMs) {
        // No results rendered on this page: stop paginating and return whatever
        // has been collected so far (pi does the same).
        completeResults();
        return;
    }

    m_engine->runJavaScript(kagiExtractScript(), [this](const QJsonValue &value) {
        if (m_cancelled || !m_searchDone)
            return;

        QVector<SearchResult> pageResults;
        const QJsonDocument doc = QJsonDocument::fromJson(value.toString().toUtf8());
        if (doc.isArray()) {
            const QJsonArray array = doc.array();
            for (const QJsonValue &entry : array) {
                const QJsonObject object = entry.toObject();
                const QString title = object.value(QStringLiteral("title")).toString().trimmed();
                const QString link = object.value(QStringLiteral("link")).toString();
                const QString snippet = object.value(QStringLiteral("snippet")).toString();
                if (link.isEmpty() || title.size() < 3)
                    continue;
                pageResults.append(SearchResult{title, link, snippet, QString()});
            }
        }

        if (!pageResults.isEmpty())
            collectResults(pageResults);
        else if (isAuthUrl(m_engine->currentUrl()))
            handleAuth();
        else
            QTimer::singleShot(kPollIntervalMs, this, &KagiSearchProvider::pollResults);
    });
}

void KagiSearchProvider::collectResults(const QVector<SearchResult> &pageResults)
{
    for (const SearchResult &result : pageResults) {
        if (m_results.size() >= m_maxResults)
            break;
        bool duplicate = false;
        for (const SearchResult &existing : m_results) {
            if (existing.link == result.link) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            m_results.append(result);
    }

    if (m_results.size() >= m_maxResults)
        completeResults();
    else
        advancePage();
}

void KagiSearchProvider::completeResults()
{
    if (m_cancelled || !m_searchDone)
        return;

    if (m_fetchContent && !m_results.isEmpty())
        fetchContents();
    else
        finishSearch(QString());
}

void KagiSearchProvider::advancePage()
{
    if (m_cancelled || !m_searchDone)
        return;

    if (m_results.size() >= m_maxResults || m_pageNumber >= kMaxPages) {
        completeResults();
        return;
    }

    ++m_pageNumber;
    loadSearchPage();
}

void KagiSearchProvider::handleAuth()
{
    if (m_cancelled || !m_searchDone)
        return;

    if (m_authAttempted || !m_ensureLogin) {
        finishSearch(QStringLiteral("Kagi requires sign-in"));
        return;
    }

    m_authAttempted = true;
    m_ensureLogin([this](bool ok) {
        if (m_cancelled || !m_searchDone)
            return;
        if (!ok) {
            finishSearch(QStringLiteral("Kagi requires sign-in"));
            return;
        }
        loadSearchPage();
    });
}

void KagiSearchProvider::fetchContents()
{
    m_contentIndex = 0;
    fetchNextContent();
}

void KagiSearchProvider::fetchNextContent()
{
    if (m_cancelled || !m_searchDone)
        return;

    if (m_contentIndex >= m_results.size()) {
        finishSearch(QString());
        return;
    }

    const int index = m_contentIndex;
    fetchPageInternal(m_results.at(index).link,
                      [this, index](const QString &markdown, const QString &error) {
                          if (m_cancelled || !m_searchDone)
                              return;
                          m_results[index].content =
                              error.isEmpty()
                                  ? markdown.left(kMaxContentChars)
                                  : QStringLiteral("(Error fetching: ") + error
                                        + QStringLiteral(")");
                          ++m_contentIndex;
                          fetchNextContent();
                      });
}

void KagiSearchProvider::fetchPageInternal(
    const QString &url, std::function<void(const QString &, const QString &)> done)
{
    m_pageDone = std::move(done);
    m_engine->load(QUrl(url), kContentTimeoutMs,
                   [this](BrowserEngine::LoadStatus status, const QString &error) {
                       if (!m_pageDone)
                           return;
                       if (m_cancelled) {
                           finishPage(QString(), QStringLiteral("Cancelled"));
                           return;
                       }
                       if (status != BrowserEngine::LoadStatus::Ok) {
                           finishPage(QString(), error.isEmpty()
                                                    ? QStringLiteral("Failed to load page")
                                                    : error);
                           return;
                       }
                       if (isAuthUrl(m_engine->currentUrl())) {
                           finishPage(QString(), QStringLiteral("Kagi requires sign-in"));
                           return;
                       }
                       m_engine->runJavaScript(contentScript(), [this](const QJsonValue &value) {
                           if (!m_pageDone)
                               return;
                           if (m_cancelled) {
                               finishPage(QString(), QStringLiteral("Cancelled"));
                               return;
                           }
                           const QJsonObject object =
                               QJsonDocument::fromJson(value.toString().toUtf8()).object();
                           if (object.contains(QStringLiteral("error"))) {
                               finishPage(QString(),
                                          object.value(QStringLiteral("error")).toString());
                               return;
                           }
                           const QString markdown = postProcessMarkdown(
                               object.value(QStringLiteral("markdown")).toString());
                           if (markdown.isEmpty())
                               finishPage(QString(), QStringLiteral("Could not extract content"));
                           else
                               finishPage(markdown, QString());
                       });
                   });
}

void KagiSearchProvider::finishSearch(const QString &error)
{
    if (!m_searchDone)
        return;
    auto done = std::move(m_searchDone);
    m_searchDone = nullptr;
    m_pageDone = nullptr;
    m_busy = false;

    if (error.isEmpty())
        done(SearchOutcome{m_results, QString()});
    else
        done(SearchOutcome{{}, error});
}

void KagiSearchProvider::finishPage(const QString &markdown, const QString &error)
{
    if (!m_pageDone)
        return;
    auto done = std::move(m_pageDone);
    m_pageDone = nullptr;
    done(markdown, error);
}

void KagiSearchProvider::fetchPage(
    const QString &url, std::function<void(const QString &markdown, const QString &error)> done)
{
    if (m_busy) {
        done(QString(), QStringLiteral("A browser operation is already running"));
        return;
    }

    m_busy = true;
    m_cancelled = false;
    m_searchDone = nullptr;
    fetchPageInternal(url, [this, done](const QString &markdown, const QString &error) {
        m_busy = false;
        done(markdown, error);
    });
}

void KagiSearchProvider::cancel()
{
    m_cancelled = true;
    m_engine->cancelLoad();
    if (m_pageDone)
        finishPage(QString(), QStringLiteral("Cancelled"));
    if (m_searchDone)
        finishSearch(QStringLiteral("Cancelled"));
}
