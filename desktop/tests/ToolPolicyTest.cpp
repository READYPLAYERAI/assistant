#include "ToolPolicy.h"

#include <QtTest>

#include <QDir>
#include <QJsonObject>
#include <QJsonValue>
#include <QStringList>

#include <initializer_list>
#include <optional>
#include <utility>

namespace {

QJsonObject args(std::initializer_list<std::pair<QString, QJsonValue>> pairs)
{
    QJsonObject object;
    for (const auto &pair : pairs)
        object.insert(pair.first, pair.second);
    return object;
}

std::optional<ApprovalRequest> smart(const QString &toolName, const QJsonObject &arguments,
                                     ToolRisk floorRisk = ToolRisk::Safe,
                                     const ApprovalStore &store = ApprovalStore(),
                                     bool askClipboard = false, int remainingInBatch = 0)
{
    return ToolPolicy::evaluate(toolName, floorRisk, arguments, QStringLiteral("call-1"),
                                ApprovalMode::Smart, store, askClipboard, remainingInBatch);
}

std::optional<ApprovalRequest> strict(const QString &toolName, const QJsonObject &arguments,
                                      const ApprovalStore &store = ApprovalStore(),
                                      int remainingInBatch = 0)
{
    return ToolPolicy::evaluate(toolName, ToolRisk::Safe, arguments, QStringLiteral("call-1"),
                                ApprovalMode::Strict, store, false, remainingInBatch);
}

} // namespace

class ToolPolicyTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void offNeverRequests();
    void smartSilentForSafeTools();
    void smartAsksForClipboard();
    void smartClipboardToggle();
    void smartAsksForSensitivePath();
    void smartSilentForNormalPath();
    void smartAsksForLocalReadTools();
    void smartSilentAfterLocalReadGrant();
    void localReadNeverPersistent();
    void smartAsksForNetDiag();
    void smartSilentAfterNetDiagGrant();
    void gitAsksInSmartMode();
    void gitChatGrantSuppressesAsk();
    void gitAsksInStrictMode();
    void gitSilentWhenOff();
    void gitWithoutPathUsesHomeGrantKey();
    void envVarAsksInSmartMode();
    void envVarChatGrantSuppressesAsk();
    void envVarNeverPersistentInStrict();
    void whichAndSunTimesExemptInStrict();
    void mutatingRiskAlwaysAsks();
    void strictAsksForOrdinaryRead();
    void strictSkipsSafeTools();
    void grantScopes();
    void revokeAlways();
    void remainingInBatchPassthrough();
    void previewSummary();
    void wikiSummaryExemptInSmart();
    void wikiSummaryExemptInStrict();
};

void ToolPolicyTest::offNeverRequests()
{
    const auto request =
        ToolPolicy::evaluate(QStringLiteral("read_file"), ToolRisk::Safe,
                             args({{QStringLiteral("path"), QStringLiteral("/tmp/a.txt")}}),
                             QStringLiteral("call-1"), ApprovalMode::Off, ApprovalStore(), true, 0);
    QVERIFY(!request.has_value());
}

void ToolPolicyTest::smartSilentForSafeTools()
{
    QVERIFY(!smart(QStringLiteral("calculate"),
                   args({{QStringLiteral("expression"), QStringLiteral("1+1")}}))
                 .has_value());
    QVERIFY(!smart(QStringLiteral("web_search"),
                   args({{QStringLiteral("query"), QStringLiteral("cats")}}))
                 .has_value());
    QVERIFY(!smart(QStringLiteral("fetch_page"),
                   args({{QStringLiteral("url"), QStringLiteral("https://example.com")}}))
                 .has_value());
    QVERIFY(!smart(QStringLiteral("weather"),
                   args({{QStringLiteral("location"), QStringLiteral("Berlin")}}))
                 .has_value());
    QVERIFY(!smart(QStringLiteral("dictionary"),
                   args({{QStringLiteral("word"), QStringLiteral("cat")}}))
                 .has_value());
    QVERIFY(!smart(QStringLiteral("convert_currency"),
                   args({{QStringLiteral("amount"), 10}}))
                 .has_value());
    QVERIFY(!smart(QStringLiteral("now"), QJsonObject()).has_value());
    QVERIFY(!smart(QStringLiteral("text_codec"),
                   args({{QStringLiteral("text"), QStringLiteral("abc")}}))
                 .has_value());
    QVERIFY(!smart(QStringLiteral("regex"),
                   args({{QStringLiteral("pattern"), QStringLiteral("a+")}}))
                 .has_value());
    QVERIFY(!smart(QStringLiteral("diff"),
                   args({{QStringLiteral("a"), QStringLiteral("x")}}))
                 .has_value());
    QVERIFY(!smart(QStringLiteral("sys_info"),
                   args({{QStringLiteral("section"), QStringLiteral("processes")}}))
                 .has_value());
}

void ToolPolicyTest::smartAsksForClipboard()
{
    const auto request = smart(QStringLiteral("clipboard_read"), QJsonObject(), ToolRisk::Safe,
                               ApprovalStore(), true);
    QVERIFY(request.has_value());
    QVERIFY(request->risk == ToolRisk::Privacy);
    QVERIFY(request->intent.contains(QStringLiteral("CLIPBOARD")));
    QVERIFY(request->target.isEmpty());
    QCOMPARE(request->reason,
             QStringLiteral("the clipboard can contain passwords, codes and private text"));
    QCOMPARE(request->grantKey, QStringLiteral("clipboard_read"));
    QVERIFY(request->persistentAllowed == true);
}

void ToolPolicyTest::smartClipboardToggle()
{
    const auto request = smart(QStringLiteral("clipboard_read"), QJsonObject(), ToolRisk::Safe,
                               ApprovalStore(), false);
    QVERIFY(!request.has_value());
}

void ToolPolicyTest::smartAsksForSensitivePath()
{
    const QString path = QDir::homePath() + QStringLiteral("/.ssh/id_rsa");
    const auto request = smart(QStringLiteral("read_file"),
                               args({{QStringLiteral("path"), path}}));
    QVERIFY(request.has_value());
    QCOMPARE(request->toolName, QStringLiteral("read_file"));
    QVERIFY(request->risk == ToolRisk::Privacy);
    QVERIFY(request->grantKey.startsWith(QStringLiteral("read_file:")));
    QVERIFY(request->grantKey.contains(QStringLiteral(".ssh/id_rsa")));
    QVERIFY(request->intent.contains(QStringLiteral("SENSITIVE")));
}

void ToolPolicyTest::smartSilentForNormalPath()
{
    const auto request = smart(QStringLiteral("read_file"),
                               args({{QStringLiteral("path"), QStringLiteral("/tmp/a.txt")}}));
    QVERIFY(!request.has_value());
}

void ToolPolicyTest::smartAsksForLocalReadTools()
{
    const QStringList names{
        QStringLiteral("file_stat"),   QStringLiteral("hash_file"),
        QStringLiteral("sqlite_query"), QStringLiteral("json_query"),
        QStringLiteral("csv_query"),
    };
    const QString suffix =
        QStringLiteral(":") + QDir::cleanPath(QStringLiteral("/tmp/a.txt"));

    for (const QString &name : names) {
        const auto request =
            smart(name, args({{QStringLiteral("path"), QStringLiteral("/tmp/a.txt")}}));
        QVERIFY2(request.has_value(), qPrintable(name));
        QCOMPARE(request->toolName, name);
        QVERIFY(request->risk == ToolRisk::Privacy);
        QCOMPARE(request->persistentAllowed, false);
        QCOMPARE(request->grantKey, name + suffix);
        QVERIFY(request->reason.contains(QStringLiteral("local files")));
    }
}

void ToolPolicyTest::smartSilentAfterLocalReadGrant()
{
    ApprovalStore store;
    store.setThreadId(QStringLiteral("t1"));
    store.grant(QStringLiteral("file_stat:/tmp/a.txt"), ApprovalKind::AllowChat);

    const auto request =
        smart(QStringLiteral("file_stat"),
              args({{QStringLiteral("path"), QStringLiteral("/tmp/a.txt")}}),
              ToolRisk::Safe, store);
    QVERIFY(!request.has_value());
}

void ToolPolicyTest::localReadNeverPersistent()
{
    const auto smartRequest =
        smart(QStringLiteral("file_stat"),
              args({{QStringLiteral("path"), QStringLiteral("/tmp/a.txt")}}));
    QVERIFY(smartRequest.has_value());
    QCOMPARE(smartRequest->persistentAllowed, false);

    const auto strictRequest =
        strict(QStringLiteral("file_stat"),
               args({{QStringLiteral("path"), QStringLiteral("/tmp/a.txt")}}));
    QVERIFY(strictRequest.has_value());
    QCOMPARE(strictRequest->persistentAllowed, false);
}

void ToolPolicyTest::smartAsksForNetDiag()
{
    const auto request =
        smart(QStringLiteral("net_diag"), args({{QStringLiteral("host"), QStringLiteral("example.com")}}),
              ToolRisk::Network);
    QVERIFY(request.has_value());
    QCOMPARE(request->grantKey, QStringLiteral("net_diag:example.com"));
    QVERIFY(request->risk == ToolRisk::Network);
    QVERIFY(request->intent.contains(QStringLiteral("example.com")));
}

void ToolPolicyTest::smartSilentAfterNetDiagGrant()
{
    ApprovalStore store;
    store.setThreadId(QStringLiteral("t1"));
    store.grant(QStringLiteral("net_diag:example.com"), ApprovalKind::AllowChat);

    const auto request =
        smart(QStringLiteral("net_diag"), args({{QStringLiteral("host"), QStringLiteral("example.com")}}),
              ToolRisk::Network, store);
    QVERIFY(!request.has_value());
}

void ToolPolicyTest::gitAsksInSmartMode()
{
    const QString repo = QDir::tempPath() + QStringLiteral("/assistant-git-test");
    const auto request =
        smart(QStringLiteral("git_info"), args({{QStringLiteral("path"), repo}}),
              ToolRisk::Execute);
    QVERIFY(request.has_value());
    QVERIFY(request->risk == ToolRisk::Execute);
    QCOMPARE(request->grantKey,
             QStringLiteral("git:") + QDir::cleanPath(repo));
    QCOMPARE(request->persistentAllowed, false);
}

void ToolPolicyTest::gitChatGrantSuppressesAsk()
{
    const QString repo = QDir::tempPath() + QStringLiteral("/assistant-git-test");
    ApprovalStore store;
    store.setThreadId(QStringLiteral("t1"));
    store.grant(QStringLiteral("git:") + QDir::cleanPath(repo), ApprovalKind::AllowChat);

    const auto request =
        smart(QStringLiteral("git_info"), args({{QStringLiteral("path"), repo}}),
              ToolRisk::Execute, store);
    QVERIFY(!request.has_value());
}

void ToolPolicyTest::gitAsksInStrictMode()
{
    const QString repo = QDir::tempPath() + QStringLiteral("/assistant-git-test");
    const auto request =
        strict(QStringLiteral("git_info"), args({{QStringLiteral("path"), repo}}));
    QVERIFY(request.has_value());
}

void ToolPolicyTest::gitSilentWhenOff()
{
    const QString repo = QDir::tempPath() + QStringLiteral("/assistant-git-test");
    const auto request =
        ToolPolicy::evaluate(QStringLiteral("git_info"), ToolRisk::Execute,
                             args({{QStringLiteral("path"), repo}}), QStringLiteral("c1"),
                             ApprovalMode::Off, ApprovalStore(), false, 0);
    QVERIFY(!request.has_value());
}

void ToolPolicyTest::gitWithoutPathUsesHomeGrantKey()
{
    const auto request = smart(QStringLiteral("git_info"),
                               args({{QStringLiteral("operation"), QStringLiteral("log")}}),
                               ToolRisk::Execute);
    QVERIFY(request.has_value());
    QCOMPARE(request->grantKey, QStringLiteral("git_info"));
    QVERIFY(request->intent.contains(QStringLiteral("$HOME")));
    QVERIFY(!request->intent.contains(QStringLiteral("$HOMElog")));
    QCOMPARE(request->persistentAllowed, false);
}

void ToolPolicyTest::envVarAsksInSmartMode()
{
    const auto request =
        smart(QStringLiteral("env_var"),
              args({{QStringLiteral("name"), QStringLiteral("HOME")}}), ToolRisk::Privacy);
    QVERIFY(request.has_value());
    QVERIFY(request->risk == ToolRisk::Privacy);
    QCOMPARE(request->grantKey, QStringLiteral("env_var"));
    QCOMPARE(request->persistentAllowed, false);
}

void ToolPolicyTest::envVarChatGrantSuppressesAsk()
{
    ApprovalStore store;
    store.setThreadId(QStringLiteral("t1"));
    store.grant(QStringLiteral("env_var"), ApprovalKind::AllowChat);

    const auto request =
        smart(QStringLiteral("env_var"),
              args({{QStringLiteral("name"), QStringLiteral("HOME")}}), ToolRisk::Privacy,
              store);
    QVERIFY(!request.has_value());
}

void ToolPolicyTest::envVarNeverPersistentInStrict()
{
    const auto request = strict(QStringLiteral("env_var"),
                                args({{QStringLiteral("name"), QStringLiteral("HOME")}}));
    QVERIFY(request.has_value());
    QCOMPARE(request->persistentAllowed, false);
}

void ToolPolicyTest::whichAndSunTimesExemptInStrict()
{
    QVERIFY(!strict(QStringLiteral("which"),
                    args({{QStringLiteral("command"), QStringLiteral("git")}}))
                 .has_value());
    QVERIFY(!strict(QStringLiteral("sun_times"),
                    args({{QStringLiteral("latitude"), 52.52},
                          {QStringLiteral("longitude"), 13.405}}))
                 .has_value());
}

void ToolPolicyTest::mutatingRiskAlwaysAsks()
{
    const auto request =
        smart(QStringLiteral("write_file"),
              args({{QStringLiteral("path"), QStringLiteral("/tmp/a.txt")}}), ToolRisk::Mutating);
    QVERIFY(request.has_value());
    QVERIFY(request->persistentAllowed == false);
    QCOMPARE(request->reason, QStringLiteral("it writes to your disk"));
}

void ToolPolicyTest::strictAsksForOrdinaryRead()
{
    const auto request =
        strict(QStringLiteral("read_file"), args({{QStringLiteral("path"), QStringLiteral("/tmp/a.txt")}}));
    QVERIFY(request.has_value());
    QCOMPARE(request->intent, QStringLiteral("wants to use read_file"));
    QVERIFY(request->reason.contains(QStringLiteral("strict mode")));
}

void ToolPolicyTest::strictSkipsSafeTools()
{
    QVERIFY(!strict(QStringLiteral("calculate"),
                    args({{QStringLiteral("expression"), QStringLiteral("1+1")}}))
                 .has_value());
    QVERIFY(!strict(QStringLiteral("sys_info"),
                    args({{QStringLiteral("section"), QStringLiteral("all")}}))
                 .has_value());
}

void ToolPolicyTest::grantScopes()
{
    ApprovalStore store;
    const QString key = QStringLiteral("read_file:/tmp/x");

    store.grant(key, ApprovalKind::AllowOnce);
    QVERIFY(!store.isGranted(key));

    store.beginTurn();
    store.grant(key, ApprovalKind::AllowTurn);
    QVERIFY(store.isGranted(key));
    store.beginTurn();
    QVERIFY(!store.isGranted(key));

    store.setThreadId(QStringLiteral("a"));
    store.grant(key, ApprovalKind::AllowChat);
    QVERIFY(store.isGranted(key));
    store.setThreadId(QStringLiteral("b"));
    QVERIFY(!store.isGranted(key));
    store.setThreadId(QStringLiteral("a"));
    QVERIFY(store.isGranted(key));
    store.beginTurn();
    QVERIFY(store.isGranted(key));

    const QString alwaysKey = QStringLiteral("read_file:/tmp/always");
    store.grant(alwaysKey, ApprovalKind::AlwaysAllow);
    QVERIFY(store.alwaysKeys().contains(alwaysKey));
    store.beginTurn();
    store.setThreadId(QStringLiteral("c"));
    QVERIFY(store.isGranted(alwaysKey));

    store.grant(alwaysKey, ApprovalKind::Deny);
    QCOMPARE(store.alwaysKeys().count(alwaysKey), 1);
}

void ToolPolicyTest::revokeAlways()
{
    ApprovalStore store;
    store.loadAlways({QStringLiteral("a"), QStringLiteral("read_file:/tmp/x"),
                      QStringLiteral("a"), QStringLiteral("b")});
    QCOMPARE(store.alwaysKeys(),
             QStringList({QStringLiteral("a"), QStringLiteral("read_file:/tmp/x"),
                          QStringLiteral("b")}));

    store.revokeAlways(QStringLiteral("read_file:/tmp/x"));
    QCOMPARE(store.alwaysKeys(),
             QStringList({QStringLiteral("a"), QStringLiteral("b")}));
}

void ToolPolicyTest::remainingInBatchPassthrough()
{
    const auto request =
        strict(QStringLiteral("read_file"), args({{QStringLiteral("path"), QStringLiteral("/tmp/x")}}),
               ApprovalStore(), 2);
    QVERIFY(request.has_value());
    QCOMPARE(request->remainingInBatch, 2);
}

void ToolPolicyTest::previewSummary()
{
    const auto request =
        strict(QStringLiteral("read_file"),
               args({{QStringLiteral("path"), QStringLiteral("/tmp/x")}, {QStringLiteral("offset"), 10}}));
    QVERIFY(request.has_value());
    QCOMPARE(request->preview.kind, QStringLiteral("summary"));
    QVERIFY(request->preview.text.contains(QStringLiteral("path=/tmp/x")));
    QVERIFY(request->preview.text.contains(QStringLiteral("offset=10")));
    QCOMPARE(request->preview.title, QStringLiteral("read_file"));
}

void ToolPolicyTest::wikiSummaryExemptInSmart()
{
    QVERIFY(!smart(QStringLiteral("wiki_summary"),
                   args({{QStringLiteral("title"), QStringLiteral("Ada Lovelace")}}))
                 .has_value());
}

void ToolPolicyTest::wikiSummaryExemptInStrict()
{
    QVERIFY(!strict(QStringLiteral("wiki_summary"),
                    args({{QStringLiteral("title"), QStringLiteral("Ada Lovelace")}}))
                 .has_value());
}

QTEST_GUILESS_MAIN(ToolPolicyTest)

#include "ToolPolicyTest.moc"
