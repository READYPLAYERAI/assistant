#include "SearchProvider.h"

#include <utility>

SearchProvider::SearchProvider(QString id, QString displayName, bool requiresLogin,
                               QObject *parent)
    : QObject(parent)
    , m_id(std::move(id))
    , m_displayName(std::move(displayName))
    , m_requiresLogin(requiresLogin)
{
}

QString SearchProvider::id() const
{
    return m_id;
}

QString SearchProvider::displayName() const
{
    return m_displayName;
}

bool SearchProvider::requiresLogin() const
{
    return m_requiresLogin;
}
