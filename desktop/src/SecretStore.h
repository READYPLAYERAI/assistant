#pragma once

#include <QString>

// Thin wrapper around KWallet for app secrets. Every call opens the
// "kdewallet" network wallet, uses the "assistant" folder and closes it again.
// When no wallet is available (no D-Bus session, wallet disabled, or
// ASSISTANT_KEYRING=off) the calls fail cleanly and callers fall back to
// plaintext storage.
class SecretStore {
public:
    static bool isAvailable();

    // Returns an empty string when the entry is missing; sets *error only for a
    // real failure (not for a missing entry).
    static QString read(const QString &key, QString *error = nullptr);

    static bool write(const QString &key, const QString &value, QString *error = nullptr);

    static bool remove(const QString &key, QString *error = nullptr);
};
