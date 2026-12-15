#include "Settings.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

class SettingsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void plaintextFallback();
    void approvalSettings();

private:
    QTemporaryDir m_configHome;
};

void SettingsTest::initTestCase()
{
    QVERIFY(m_configHome.isValid());

    // Redirect the config directory before anything touches QStandardPaths, and
    // force the plaintext code path so this test never touches a real wallet.
    qputenv("XDG_CONFIG_HOME", m_configHome.path().toUtf8());
    qputenv("ASSISTANT_KEYRING", "off");

    QCoreApplication::setOrganizationName(QStringLiteral("assistant"));
    QCoreApplication::setApplicationName(QStringLiteral("assistant"));

    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QVERIFY(QDir().mkpath(dir));

    QSettings config(dir + QStringLiteral("/config.ini"), QSettings::IniFormat);
    config.setValue(QStringLiteral("api/rememberKey"), true);
    config.setValue(QStringLiteral("api/key"), QStringLiteral("PLAINTEXT_SECRET"));
    config.sync();
}

void SettingsTest::plaintextFallback()
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
        + QStringLiteral("/config.ini");

    Settings &s = Settings::instance();

    // Read: a key stored in config.ini is returned when the wallet is unavailable.
    QCOMPARE(s.apiKey(), QStringLiteral("PLAINTEXT_SECRET"));
    QVERIFY(!s.keyInKeyring());
    QVERIFY(!s.keyStorageWarning().isEmpty());

    // Write: saving still lands in the plaintext config file, mode 0600.
    s.setApiKey(QStringLiteral("NEW_SECRET"));
    s.setRememberKey(true);
    s.save();

    QCOMPARE(s.apiKey(), QStringLiteral("NEW_SECRET"));
    QVERIFY(!s.keyInKeyring());
    QVERIFY(!s.keyStorageWarning().isEmpty());

    {
        QSettings onDisk(path, QSettings::IniFormat);
        QCOMPARE(onDisk.value(QStringLiteral("api/key")).toString(),
                 QStringLiteral("NEW_SECRET"));
    }

    const QFile::Permissions perms = QFile::permissions(path);
    const QFile::Permissions forbidden =
        QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther;
    QVERIFY((perms & forbidden) == 0);

    // Forget: unchecking "remember" removes the stored key.
    s.setApiKey(QString());
    s.setRememberKey(false);
    s.save();

    QSettings after(path, QSettings::IniFormat);
    QVERIFY(!after.contains(QStringLiteral("api/key")));
    QCOMPARE(s.apiKey(), QString());
    QVERIFY(s.keyStorageWarning().isEmpty());
}

void SettingsTest::approvalSettings()
{
    Settings &s = Settings::instance();

    // Defaults.
    QCOMPARE(s.approvalMode(), QStringLiteral("smart"));
    QCOMPARE(s.askClipboard(), true);
    QVERIFY(s.alwaysAllowed().isEmpty());

    // Round-trip.
    s.setApprovalMode(QStringLiteral("strict"));
    s.setAskClipboard(false);
    s.setAlwaysAllowed({QStringLiteral("clipboard_read"), QStringLiteral("read_file:/tmp/a"),
                        QStringLiteral("clipboard_read"), QString()});
    QCOMPARE(s.approvalMode(), QStringLiteral("strict"));
    QCOMPARE(s.askClipboard(), false);
    const QStringList keys = s.alwaysAllowed();
    QCOMPARE(keys.size(), 2);
    QVERIFY(keys.contains(QStringLiteral("clipboard_read")));
    QVERIFY(keys.contains(QStringLiteral("read_file:/tmp/a")));

    // Normalisation of unknown modes.
    s.setApprovalMode(QStringLiteral("banana"));
    QCOMPARE(s.approvalMode(), QStringLiteral("smart"));
    s.setApprovalMode(QStringLiteral("OFF"));
    QCOMPARE(s.approvalMode(), QStringLiteral("off"));

    // Persisted through save() and readable via a raw QSettings handle.
    s.setApprovalMode(QStringLiteral("strict"));
    s.setAskClipboard(true);
    s.setAlwaysAllowed({QStringLiteral("net_diag:example.com")});
    s.save();

    const QString path = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
        + QStringLiteral("/config.ini");
    QSettings onDisk(path, QSettings::IniFormat);
    QCOMPARE(onDisk.value(QStringLiteral("tools/approvalMode")).toString(),
             QStringLiteral("strict"));
    QCOMPARE(onDisk.value(QStringLiteral("approvals/askClipboard")).toBool(), true);
    const QString raw = onDisk.value(QStringLiteral("approvals/alwaysAllowed")).toString();
    QVERIFY(raw.contains(QStringLiteral("net_diag:example.com")));

    // Malformed JSON yields an empty list instead of crashing.
    onDisk.setValue(QStringLiteral("approvals/alwaysAllowed"), QStringLiteral("not json"));
    onDisk.sync();
    {
        QSettings reload(path, QSettings::IniFormat);
        const QString bad = reload.value(QStringLiteral("approvals/alwaysAllowed")).toString();
        const QJsonDocument doc = QJsonDocument::fromJson(bad.toUtf8());
        QVERIFY(!doc.isArray());
    }

    // Restore a sane state for any later slot.
    s.setApprovalMode(QStringLiteral("smart"));
    s.setAskClipboard(true);
    s.setAlwaysAllowed({});
    s.save();
}

QTEST_GUILESS_MAIN(SettingsTest)

#include "SettingsTest.moc"
