#include "SecretStore.h"

#include <KWallet>

#include <QStringList>
#include <QtGlobal>

namespace {

const char *kFolder = "assistant";
const char *kWalletDisabledEnv = "ASSISTANT_KEYRING";

// Returns an open wallet positioned on the "assistant" folder, or nullptr.
// The caller owns the returned wallet and must delete it.
KWallet::Wallet *openWallet()
{
    KWallet::Wallet *wallet = KWallet::Wallet::openWallet(
        KWallet::Wallet::NetworkWallet(), 0, KWallet::Wallet::Synchronous);
    if (!wallet)
        return nullptr;

    const QString folder = QString::fromLatin1(kFolder);
    if (!wallet->hasFolder(folder) && !wallet->createFolder(folder)) {
        delete wallet;
        return nullptr;
    }
    if (!wallet->setFolder(folder)) {
        delete wallet;
        return nullptr;
    }
    return wallet;
}

} // namespace

bool SecretStore::isAvailable()
{
    const QString disabled = qEnvironmentVariable(kWalletDisabledEnv).trimmed();
    if (disabled.compare(QStringLiteral("off"), Qt::CaseInsensitive) == 0)
        return false;

    static const bool available = [] {
        KWallet::Wallet *wallet = openWallet();
        if (!wallet)
            return false;
        delete wallet;
        return true;
    }();
    return available;
}

QString SecretStore::read(const QString &key, QString *error)
{
    if (!isAvailable()) {
        if (error)
            *error = QStringLiteral("No KWallet wallet is available");
        return QString();
    }

    KWallet::Wallet *wallet = openWallet();
    if (!wallet) {
        if (error)
            *error = QStringLiteral("No KWallet wallet is available");
        return QString();
    }

    if (!wallet->hasEntry(key)) {
        delete wallet;
        return QString();
    }

    QString value;
    const int result = wallet->readPassword(key, value);
    delete wallet;
    if (result != 0) {
        if (error)
            *error = QStringLiteral("KWallet read failed for entry %1").arg(key);
        return QString();
    }
    return value;
}

bool SecretStore::write(const QString &key, const QString &value, QString *error)
{
    if (!isAvailable()) {
        if (error)
            *error = QStringLiteral("No KWallet wallet is available");
        return false;
    }

    KWallet::Wallet *wallet = openWallet();
    if (!wallet) {
        if (error)
            *error = QStringLiteral("No KWallet wallet is available");
        return false;
    }

    const int result = wallet->writePassword(key, value);
    delete wallet;
    if (result != 0) {
        if (error)
            *error = QStringLiteral("KWallet write failed for entry %1").arg(key);
        return false;
    }
    return true;
}

bool SecretStore::remove(const QString &key, QString *error)
{
    if (!isAvailable()) {
        if (error)
            *error = QStringLiteral("No KWallet wallet is available");
        return false;
    }

    KWallet::Wallet *wallet = openWallet();
    if (!wallet) {
        if (error)
            *error = QStringLiteral("No KWallet wallet is available");
        return false;
    }

    if (!wallet->hasEntry(key)) {
        delete wallet;
        return true;
    }

    const int result = wallet->removeEntry(key);
    delete wallet;
    if (result != 0) {
        if (error)
            *error = QStringLiteral("KWallet remove failed for entry %1").arg(key);
        return false;
    }
    return true;
}
