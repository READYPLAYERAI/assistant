#include "ToolPresentation.h"

#include <QtTest>

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

QJsonObject makeCall(const QString &name, const QJsonObject &arguments)
{
    QJsonObject function;
    function.insert(QStringLiteral("name"), name);
    function.insert(QStringLiteral("arguments"),
                    QString::fromUtf8(QJsonDocument(arguments).toJson(QJsonDocument::Compact)));
    QJsonObject call;
    call.insert(QStringLiteral("function"), function);
    return call;
}

} // namespace

class ToolPresentationTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void actionLabelWebSearch();
    void actionLabelFetchPage();
    void actionLabelGeneric();
    void actionLabelNoStringArgs();
    void primaryTargetPrecedence();
    void summarizeArgumentsElides();
    void sensitivePaths_data();
    void sensitivePaths();
    void expandUserTilde();
};

void ToolPresentationTest::actionLabelWebSearch()
{
    const QJsonObject call =
        makeCall(QStringLiteral("web_search"), {{QStringLiteral("query"), QStringLiteral("  cats  and dogs ")}});
    QCOMPARE(toolpres::actionLabel(call), QStringLiteral("searching for \"cats and dogs\""));
}

void ToolPresentationTest::actionLabelFetchPage()
{
    const QJsonObject call =
        makeCall(QStringLiteral("fetch_page"), {{QStringLiteral("url"), QStringLiteral("https://example.com")}});
    QCOMPARE(toolpres::actionLabel(call), QStringLiteral("reading https://example.com"));
}

void ToolPresentationTest::actionLabelGeneric()
{
    const QJsonObject call =
        makeCall(QStringLiteral("read_file"), {{QStringLiteral("path"), QStringLiteral("/tmp/a")}});
    QCOMPARE(toolpres::actionLabel(call), QStringLiteral("using read_file \"/tmp/a\""));
}

void ToolPresentationTest::actionLabelNoStringArgs()
{
    const QJsonObject call = makeCall(QStringLiteral("calculate"), QJsonObject());
    QCOMPARE(toolpres::actionLabel(call), QStringLiteral("using calculate"));
}

void ToolPresentationTest::primaryTargetPrecedence()
{
    const QJsonObject both =
        makeCall(QStringLiteral("x"), {{QStringLiteral("url"), QStringLiteral("u")},
                                       {QStringLiteral("path"), QStringLiteral("p")}});
    QCOMPARE(toolpres::primaryTarget(both), QStringLiteral("p"));

    const QJsonObject fallback =
        makeCall(QStringLiteral("x"), {{QStringLiteral("alpha"), QStringLiteral("first")},
                                       {QStringLiteral("beta"), QStringLiteral("second")}});
    QCOMPARE(toolpres::primaryTarget(fallback), QStringLiteral("first"));

    QCOMPARE(toolpres::primaryTarget(makeCall(QStringLiteral("x"), QJsonObject())), QString());
}

void ToolPresentationTest::summarizeArgumentsElides()
{
    const QJsonObject shortArgs = {{QStringLiteral("a"), QStringLiteral("b")}};
    QCOMPARE(toolpres::summarizeArguments(shortArgs, 200), QStringLiteral("a=b"));

    const QJsonObject longArgs = {{QStringLiteral("a"), QStringLiteral("0123456789")}};
    const QString elided = toolpres::summarizeArguments(longArgs, 5);
    QVERIFY(elided.size() <= 5);
    QVERIFY(elided.endsWith(QStringLiteral("…")));
}

void ToolPresentationTest::sensitivePaths_data()
{
    QTest::addColumn<QString>("path");
    QTest::addColumn<bool>("sensitive");

    QTest::newRow("ssh key") << QStringLiteral("~/.ssh/id_rsa") << true;
    QTest::newRow("aws credentials") << QStringLiteral("~/.aws/credentials") << true;
    QTest::newRow("kwalletrc") << QStringLiteral("~/.config/kwalletrc") << true;
    QTest::newRow("firefox profile") << QStringLiteral("~/.mozilla/firefox/x/prefs.js") << true;
    QTest::newRow("chromium login") << QStringLiteral("~/.config/chromium/Default/Login Data")
                                    << true;
    QTest::newRow("keepass") << QStringLiteral("/home/u/notes.kdbx") << true;
    QTest::newRow("pem ancestor") << QStringLiteral("/tmp/secrets/cert.pem/inner.txt") << true;

    QTest::newRow("plain tmp") << QStringLiteral("/tmp/notes.txt") << false;
    QTest::newRow("relative source") << QStringLiteral("src/main.cpp") << false;
    QTest::newRow("ssh-public") << QStringLiteral("~/.ssh-public/notes.txt") << false;
    QTest::newRow("assistant config") << QStringLiteral("~/.config/assistant/config.ini") << false;
}

void ToolPresentationTest::sensitivePaths()
{
    QFETCH(QString, path);
    QFETCH(bool, sensitive);
    QCOMPARE(toolpres::isSensitivePath(path), sensitive);
}

void ToolPresentationTest::expandUserTilde()
{
    QCOMPARE(toolpres::expandUser(QStringLiteral("~")), QDir::homePath());
    QCOMPARE(toolpres::expandUser(QStringLiteral("~/foo")), QDir::homePath() + QStringLiteral("/foo"));
    QCOMPARE(toolpres::expandUser(QStringLiteral("/abs/path")), QStringLiteral("/abs/path"));
}

QTEST_GUILESS_MAIN(ToolPresentationTest)

#include "ToolPresentationTest.moc"
