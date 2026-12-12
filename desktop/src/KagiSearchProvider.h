#pragma once

#include "SearchProvider.h"

#include <QElapsedTimer>
#include <QString>
#include <QVector>

#include <functional>

class BrowserEngine;

// Kagi search through the embedded Chromium profile. Requires a signed-in
// session (cookie `kagi_session` on kagi.com); `ensureLogin` is invoked to
// obtain one and must call back with true once a session exists.
class KagiSearchProvider : public SearchProvider {
    Q_OBJECT
public:
    explicit KagiSearchProvider(BrowserEngine *engine,
                                std::function<void(std::function<void(bool)>)> ensureLogin,
                                QObject *parent = nullptr);

    bool isReady(QString *reason) const override;

    void search(const QString &query, int maxResults, bool fetchContent,
                std::function<void(const SearchOutcome &)> done) override;

    void fetchPage(const QString &url,
                   std::function<void(const QString &markdown, const QString &error)> done) override;

    void cancel() override;

private:
    void loadSearchPage();
    void pollResults();
    void collectResults(const QVector<SearchResult> &pageResults);
    void completeResults();
    void advancePage();
    void handleAuth();
    void fetchContents();
    void fetchNextContent();

    void fetchPageInternal(const QString &url,
                           std::function<void(const QString &, const QString &)> done);
    void finishSearch(const QString &error);
    void finishPage(const QString &markdown, const QString &error);

    BrowserEngine *m_engine = nullptr;
    std::function<void(std::function<void(bool)>)> m_ensureLogin;
    std::function<void(const SearchOutcome &)> m_searchDone;
    std::function<void(const QString &, const QString &)> m_pageDone;

    bool m_busy = false;
    bool m_cancelled = false;
    bool m_authAttempted = false;

    QString m_query;
    int m_maxResults = 5;
    bool m_fetchContent = false;
    QVector<SearchResult> m_results;
    int m_pageNumber = 1;
    int m_contentIndex = 0;
    QElapsedTimer m_pollTimer;
};
