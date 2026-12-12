#pragma once

#include "SearchResult.h"

#include <QObject>
#include <QString>

#include <functional>

// A web search backend. All methods are asynchronous and must invoke their
// continuation exactly once, on the main thread. Providers never run more than
// one operation at a time.
class SearchProvider : public QObject {
    Q_OBJECT
public:
    explicit SearchProvider(QString id, QString displayName, bool requiresLogin,
                            QObject *parent = nullptr);

    QString id() const;
    QString displayName() const;
    bool requiresLogin() const;

    // Ready means "can perform a search right now" (e.g. signed in).
    virtual bool isReady(QString *reason) const = 0;

    virtual void search(const QString &query, int maxResults, bool fetchContent,
                        std::function<void(const SearchOutcome &)> done) = 0;

    virtual void fetchPage(const QString &url,
                           std::function<void(const QString &markdown, const QString &error)> done) = 0;

    virtual void cancel() = 0;

private:
    QString m_id;
    QString m_displayName;
    bool m_requiresLogin = false;
};
