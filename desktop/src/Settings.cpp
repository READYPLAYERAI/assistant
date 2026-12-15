#include "Settings.h"
#include "SecretStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QStandardPaths>
#include <QStringList>

#include <algorithm>

namespace {

QString defaultModel()
{
    return QStringLiteral("~deepseek/deepseek-flash-latest");
}

QStringList normalizedKeys(const QStringList &keys)
{
    QStringList result;
    for (const QString &key : keys) {
        if (key.isEmpty())
            continue;
        if (result.contains(key))
            continue;
        result.append(key);
    }
    return result;
}

QString configDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir;
}

void migrateLegacyConfig(const QString &targetPath)
{
    if (QFileInfo::exists(targetPath))
        return;

    // Older builds were called "llmchat"; keep their saved key and model.
    const QString legacyRoot =
        QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QStringList candidates{
        legacyRoot + QStringLiteral("/llmchat/llmchat/config.ini"),
        legacyRoot + QStringLiteral("/llmchat/config.ini"),
    };

    for (const QString &candidate : candidates) {
        if (!QFileInfo::exists(candidate))
            continue;
        if (QFile::copy(candidate, targetPath))
            QFile::setPermissions(targetPath, QFile::ReadOwner | QFile::WriteOwner);
        break;
    }
}

QString configFilePath()
{
    const QString path = configDir() + QStringLiteral("/config.ini");
    migrateLegacyConfig(path);
    return path;
}

const QString kApiKeyEntry = QStringLiteral("openrouter-api-key");

QString plaintextWarning(const QString &configPath)
{
    return QStringLiteral("The API key is stored unencrypted in %1 because no KWallet wallet is available.")
        .arg(configPath);
}

} // namespace

Settings &Settings::instance()
{
    static Settings s;
    return s;
}

Settings::Settings()
    : m_settings(configFilePath(), QSettings::IniFormat)
{
    migratePlaintextKey();
}

void Settings::migratePlaintextKey()
{
    const QString stored = m_settings.value(QStringLiteral("api/key")).toString();
    if (stored.isEmpty())
        return;

    if (!SecretStore::isAvailable()) {
        m_keyStorageWarning = plaintextWarning(m_settings.fileName());
        return;
    }

    QString error;
    if (!SecretStore::write(kApiKeyEntry, stored, &error)) {
        m_keyStorageWarning = plaintextWarning(m_settings.fileName());
        return;
    }

    m_settings.remove(QStringLiteral("api/key"));
    m_settings.sync();
    m_keyInKeyring = true;
    m_cachedKey = stored;
    m_keyCacheValid = true;
}

QString Settings::apiKey() const
{
    if (!m_sessionKey.isEmpty() || !rememberKey())
        return m_sessionKey;

    if (!SecretStore::isAvailable())
        return m_settings.value(QStringLiteral("api/key")).toString();

    if (!m_keyCacheValid) {
        m_cachedKey = SecretStore::read(kApiKeyEntry);
        if (m_cachedKey.isEmpty())
            m_cachedKey = m_settings.value(QStringLiteral("api/key")).toString();
        m_keyCacheValid = true;
    }
    return m_cachedKey;
}

void Settings::setApiKey(const QString &key)
{
    m_sessionKey = key;
    m_cachedKey.clear();
    m_keyCacheValid = false;
}

QString Settings::model() const
{
    const QString v = m_settings.value(QStringLiteral("api/model")).toString().trimmed();
    return v.isEmpty() ? defaultModel() : v;
}

void Settings::setModel(const QString &model)
{
    m_settings.setValue(QStringLiteral("api/model"), model.trimmed());
}

bool Settings::rememberKey() const
{
    return m_settings.value(QStringLiteral("api/rememberKey"), false).toBool();
}

void Settings::setRememberKey(bool remember)
{
    m_settings.setValue(QStringLiteral("api/rememberKey"), remember);
}

bool Settings::searchEnabled() const
{
    return m_settings.value(QStringLiteral("search/enabled"), true).toBool();
}

void Settings::setSearchEnabled(bool enabled)
{
    m_settings.setValue(QStringLiteral("search/enabled"), enabled);
}

bool Settings::fsToolsEnabled() const
{
    return m_settings.value(QStringLiteral("tools/filesystemEnabled"), true).toBool();
}

void Settings::setFsToolsEnabled(bool enabled)
{
    m_settings.setValue(QStringLiteral("tools/filesystemEnabled"), enabled);
}

QString Settings::approvalMode() const
{
    const QString v =
        m_settings.value(QStringLiteral("tools/approvalMode")).toString().trimmed().toLower();
    if (v == QStringLiteral("off"))
        return QStringLiteral("off");
    if (v == QStringLiteral("strict"))
        return QStringLiteral("strict");
    return QStringLiteral("smart");
}

void Settings::setApprovalMode(const QString &mode)
{
    const QString v = mode.trimmed().toLower();
    const bool known = v == QStringLiteral("smart") || v == QStringLiteral("strict")
        || v == QStringLiteral("off");
    m_settings.setValue(QStringLiteral("tools/approvalMode"),
                        known ? v : QStringLiteral("smart"));
}

bool Settings::askClipboard() const
{
    return m_settings.value(QStringLiteral("approvals/askClipboard"), true).toBool();
}

void Settings::setAskClipboard(bool ask)
{
    m_settings.setValue(QStringLiteral("approvals/askClipboard"), ask);
}

QStringList Settings::alwaysAllowed() const
{
    const QVariant raw = m_settings.value(QStringLiteral("approvals/alwaysAllowed"));
    // Defensive: accept a pre-existing QStringList variant as well as the
    // canonical JSON-array-in-a-string form.
    if (raw.typeId() == QMetaType::QStringList)
        return normalizedKeys(raw.toStringList());

    const QJsonDocument doc = QJsonDocument::fromJson(raw.toString().toUtf8());
    if (!doc.isArray())
        return {};

    QStringList keys;
    for (const QJsonValue &value : doc.array()) {
        if (value.isString())
            keys.append(value.toString());
    }
    return normalizedKeys(keys);
}

void Settings::setAlwaysAllowed(const QStringList &keys)
{
    QStringList normalized;
    for (const QString &key : keys) {
        const QString trimmed = key.trimmed();
        if (trimmed.isEmpty())
            continue;
        if (normalized.contains(trimmed))
            continue;
        normalized.append(trimmed);
    }
    std::sort(normalized.begin(), normalized.end());

    m_settings.setValue(QStringLiteral("approvals/alwaysAllowed"),
                        QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(normalized))
                                              .toJson(QJsonDocument::Compact)));
}

QString Settings::searchProvider() const
{
    const QString v = m_settings.value(QStringLiteral("search/provider")).toString().trimmed();
    return v.isEmpty() ? QStringLiteral("kagi") : v;
}

void Settings::setSearchProvider(const QString &provider)
{
    m_settings.setValue(QStringLiteral("search/provider"), provider.trimmed());
}

int Settings::searchNumResults() const
{
    return qBound(1, m_settings.value(QStringLiteral("search/numResults"), 5).toInt(), 10);
}

void Settings::setSearchNumResults(int results)
{
    m_settings.setValue(QStringLiteral("search/numResults"), qBound(1, results, 10));
}

bool Settings::searchFetchContent() const
{
    return m_settings.value(QStringLiteral("search/fetchContent"), false).toBool();
}

void Settings::setSearchFetchContent(bool fetchContent)
{
    m_settings.setValue(QStringLiteral("search/fetchContent"), fetchContent);
}

bool Settings::keyInKeyring() const
{
    return m_keyInKeyring;
}

QString Settings::keyStorageWarning() const
{
    return m_keyStorageWarning;
}

void Settings::save()
{
    m_settings.setValue(QStringLiteral("api/model"), model());
    m_settings.setValue(QStringLiteral("api/rememberKey"), rememberKey());

    if (rememberKey()) {
        if (!m_sessionKey.isEmpty()) {
            QString error;
            if (SecretStore::isAvailable()
                && SecretStore::write(kApiKeyEntry, m_sessionKey, &error)) {
                m_settings.remove(QStringLiteral("api/key"));
                m_keyInKeyring = true;
                m_keyStorageWarning.clear();
            } else {
                m_settings.setValue(QStringLiteral("api/key"), m_sessionKey);
                m_keyInKeyring = false;
                m_keyStorageWarning = plaintextWarning(m_settings.fileName());
            }
        }
    } else {
        m_settings.remove(QStringLiteral("api/key"));
        if (SecretStore::isAvailable())
            SecretStore::remove(kApiKeyEntry);
        m_keyInKeyring = false;
        m_keyStorageWarning.clear();
    }

    m_settings.setValue(QStringLiteral("tools/approvalMode"), approvalMode());
    m_settings.setValue(QStringLiteral("approvals/askClipboard"), askClipboard());
    m_settings.setValue(QStringLiteral("approvals/alwaysAllowed"),
                        QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(alwaysAllowed()))
                                              .toJson(QJsonDocument::Compact)));

    m_settings.sync();

    const QString path = m_settings.fileName();
    if (QFileInfo::exists(path)) {
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    }
}
