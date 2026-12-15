#pragma once

#include <QSettings>
#include <QString>
#include <QStringList>

class Settings {
public:
    static Settings &instance();

    QString apiKey() const;
    void setApiKey(const QString &key);

    QString model() const;
    void setModel(const QString &model);

    bool rememberKey() const;
    void setRememberKey(bool remember);

    // True when the remembered API key lives in KWallet.
    bool keyInKeyring() const;
    // Empty unless the key had to fall back to plaintext config storage.
    QString keyStorageWarning() const;

    bool searchEnabled() const;
    void setSearchEnabled(bool enabled);

    bool fsToolsEnabled() const;
    void setFsToolsEnabled(bool enabled);

    // Approval gate. Values: "smart" (default) | "strict" | "off".
    QString approvalMode() const;
    void setApprovalMode(const QString &mode);

    // Ask before the model reads the clipboard; default true.
    bool askClipboard() const;
    void setAskClipboard(bool ask);

    // Persisted always-grants (grant keys from ToolPolicy).
    QStringList alwaysAllowed() const;
    void setAlwaysAllowed(const QStringList &keys);

    QString searchProvider() const;
    void setSearchProvider(const QString &provider);

    int searchNumResults() const;
    void setSearchNumResults(int results);

    bool searchFetchContent() const;
    void setSearchFetchContent(bool fetchContent);

    void save();

private:
    Settings();
    Settings(const Settings &) = delete;
    Settings &operator=(const Settings &) = delete;

    void migratePlaintextKey();

    QSettings m_settings;
    QString m_sessionKey;
    mutable QString m_cachedKey;
    mutable bool m_keyCacheValid = false;
    bool m_keyInKeyring = false;
    QString m_keyStorageWarning;
};
