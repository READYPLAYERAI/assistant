#pragma once

#include <QHash>
#include <QJsonValue>
#include <QNetworkCookie>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

class QTimer;
class QWebEnginePage;
class QWebEngineProfile;

// Owns one persistent, off-screen Chromium profile shared by every search
// operation. Nothing is ever shown except the sign-in dialog.
class BrowserEngine : public QObject {
    Q_OBJECT
public:
    enum class LoadStatus { Ok, Timeout, Failed };

    explicit BrowserEngine(QObject *parent = nullptr);
    ~BrowserEngine() override;

    QWebEngineProfile *profile() const;
    QWebEnginePage *page() const;

    // Single-flight navigation. `done` is called exactly once.
    void load(const QUrl &url, int timeoutMs,
              std::function<void(LoadStatus, const QString &error)> done);

    void runJavaScript(const QString &script, std::function<void(const QJsonValue &)> done);

    QUrl currentUrl() const;
    bool isLoading() const;

    // True when a cookie with this name exists for a host ending in
    // `domainSuffix` (default "kagi.com").
    bool hasCookie(const QString &name,
                   const QString &domainSuffix = QStringLiteral("kagi.com")) const;

    // Asks Chromium to re-read the profile's cookie database and invokes `done`
    // once the cookies have settled (bounded wait, never blocking).
    void reloadCookies(std::function<void()> done);

    void cancelLoad();

private:
    void handleLoadFinished(bool ok);
    void handleCookieAdded(const QNetworkCookie &cookie);
    void finishLoad(LoadStatus status, const QString &error, bool abortNavigation = false);

    QWebEngineProfile *m_profile = nullptr;
    QWebEnginePage *m_page = nullptr;
    QTimer *m_loadTimer = nullptr;
    std::function<void(LoadStatus, const QString &)> m_pendingLoad;
    QUrl m_requestedUrl;
    bool m_loadInFlight = false;
    QHash<QString, QNetworkCookie> m_cookies;
};
