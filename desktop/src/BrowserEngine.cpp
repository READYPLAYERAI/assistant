#include "BrowserEngine.h"

#include <QDir>
#include <QJsonValue>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QWebEngineCookieStore>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QtGlobal>

#include <utility>

namespace {

QString profileDirectory()
{
    const QString override = qEnvironmentVariable("ASSISTANT_PROFILE_DIR").trimmed();
    if (!override.isEmpty())
        return override;
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/web-profile");
}

QString chromeUserAgent(const QString &source)
{
    if (source.isEmpty())
        return QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 "
                              "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");

    static const QRegularExpression re(QStringLiteral("QtWebEngine/[0-9.]+"));
    QString result = source;
    result.replace(re, QStringLiteral("Chrome/131.0.0.0"));
    return result;
}

} // namespace

BrowserEngine::BrowserEngine(QObject *parent)
    : QObject(parent)
{
    m_profile = new QWebEngineProfile(QStringLiteral("assistant-web"), this);

    const QString dir = profileDirectory();
    QDir().mkpath(dir);
    QDir().mkpath(dir + QStringLiteral("/cache"));

    m_profile->setPersistentStoragePath(dir);
    m_profile->setCachePath(dir + QStringLiteral("/cache"));
    m_profile->setPersistentCookiesPolicy(QWebEngineProfile::ForcePersistentCookies);
    m_profile->setHttpCacheType(QWebEngineProfile::DiskHttpCache);
    m_profile->setHttpUserAgent(chromeUserAgent(m_profile->httpUserAgent()));

    m_page = new QWebEnginePage(m_profile, this);
    connect(m_page, &QWebEnginePage::loadFinished, this, &BrowserEngine::handleLoadFinished);
    connect(m_profile->cookieStore(), &QWebEngineCookieStore::cookieAdded,
            this, &BrowserEngine::handleCookieAdded);
    m_profile->cookieStore()->loadAllCookies();

    m_loadTimer = new QTimer(this);
    m_loadTimer->setSingleShot(true);
    connect(m_loadTimer, &QTimer::timeout, this, [this]() {
        finishLoad(LoadStatus::Timeout,
                   QStringLiteral("Timed out loading %1").arg(m_requestedUrl.toString()),
                   true);
    });
}

BrowserEngine::~BrowserEngine() = default;

QWebEngineProfile *BrowserEngine::profile() const
{
    return m_profile;
}

QWebEnginePage *BrowserEngine::page() const
{
    return m_page;
}

void BrowserEngine::load(const QUrl &url, int timeoutMs,
                         std::function<void(LoadStatus, const QString &)> done)
{
    if (m_loadInFlight) {
        if (done)
            done(LoadStatus::Failed, QStringLiteral("browser busy"));
        return;
    }

    m_loadInFlight = true;
    m_requestedUrl = url;
    m_pendingLoad = std::move(done);
    m_loadTimer->start(timeoutMs);
    m_page->setUrl(url);
}

void BrowserEngine::runJavaScript(const QString &script, std::function<void(const QJsonValue &)> done)
{
    m_page->runJavaScript(script, [done = std::move(done)](const QVariant &value) {
        if (done)
            done(QJsonValue::fromVariant(value));
    });
}

QUrl BrowserEngine::currentUrl() const
{
    return m_page->url();
}

bool BrowserEngine::isLoading() const
{
    return m_loadInFlight;
}

bool BrowserEngine::hasCookie(const QString &name, const QString &domainSuffix) const
{
    const auto it = m_cookies.constFind(name);
    if (it == m_cookies.cend())
        return false;
    const QString domain = it.value().domain().toLower();
    const QString suffix = domainSuffix.toLower();
    return domain == suffix || domain.endsWith(QLatin1Char('.') + suffix);
}

void BrowserEngine::reloadCookies(std::function<void()> done)
{
    m_profile->cookieStore()->loadAllCookies();
    QTimer::singleShot(300, this, [done = std::move(done)]() {
        if (done)
            done();
    });
}

void BrowserEngine::cancelLoad()
{
    finishLoad(LoadStatus::Failed, QStringLiteral("Cancelled"), true);
}

void BrowserEngine::handleLoadFinished(bool ok)
{
    if (!m_loadInFlight)
        return;
    finishLoad(ok ? LoadStatus::Ok : LoadStatus::Failed,
               ok ? QString() : QStringLiteral("Failed to load %1").arg(m_requestedUrl.toString()));
}

void BrowserEngine::handleCookieAdded(const QNetworkCookie &cookie)
{
    m_cookies.insert(cookie.name(), cookie);
}

void BrowserEngine::finishLoad(LoadStatus status, const QString &error, bool abortNavigation)
{
    if (!m_loadInFlight)
        return;
    m_loadInFlight = false;
    m_loadTimer->stop();
    auto pending = std::move(m_pendingLoad);
    m_pendingLoad = nullptr;
    if (abortNavigation)
        m_page->triggerAction(QWebEnginePage::Stop);
    if (pending)
        pending(status, error);
}
