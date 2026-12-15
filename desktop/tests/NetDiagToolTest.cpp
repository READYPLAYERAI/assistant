#include "NetDiagTool.h"

#include <QtTest>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QUrl>

static ToolResult runTool(NetDiagTool &tool, const QJsonObject &args)
{
    int calls = 0;
    ToolResult result;
    tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

class NetDiagToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void dnsSuccess();
    void dnsDuplicatesCollapsed();
    void dnsFailure();
    void dnsNoAddresses();
    void portOpen();
    void portClosed();
    void portTransportFailure();
    void httpSuccess();
    void httpNotFound();
    void httpEmptyReason();
    void httpTransportFailure();
    void validationErrors();
    void cancelSuppressesCallback();
};

void NetDiagToolTest::metadata()
{
    NetDiagTool tool;
    QCOMPARE(tool.name(), QStringLiteral("net_diag"));
    QCOMPARE(tool.timeoutMs(), 15000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("operation")));
    QVERIFY(properties.contains(QStringLiteral("host")));
    QVERIFY(properties.contains(QStringLiteral("port")));
    QVERIFY(properties.contains(QStringLiteral("url")));

    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("operation")));

    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);

    const QJsonArray operationEnum = properties.value(QStringLiteral("operation"))
                                         .toObject()
                                         .value(QStringLiteral("enum"))
                                         .toArray();
    QVERIFY(operationEnum.contains(QStringLiteral("dns")));
    QVERIFY(operationEnum.contains(QStringLiteral("port")));
    QVERIFY(operationEnum.contains(QStringLiteral("http")));
}

void NetDiagToolTest::dnsSuccess()
{
    NetDiagTool tool([](const QString &, auto done) {
        done(true, QStringList{QStringLiteral("127.0.0.1"), QStringLiteral("::1")}, {});
    });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "dns"}, {"host", "example.com"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("resolves to:")));
    QVERIFY(result.output.contains(QStringLiteral("127.0.0.1")));
    QVERIFY(result.output.contains(QStringLiteral("::1")));
}

void NetDiagToolTest::dnsDuplicatesCollapsed()
{
    NetDiagTool tool([](const QString &, auto done) {
        done(true, QStringList{QStringLiteral("1.2.3.4"), QStringLiteral("1.2.3.4")}, {});
    });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "dns"}, {"host", "example.com"}});

    QVERIFY(result.ok);
    QCOMPARE(result.output.count(QStringLiteral("1.2.3.4")), 1);
}

void NetDiagToolTest::dnsFailure()
{
    NetDiagTool tool([](const QString &, auto done) { done(false, {}, QStringLiteral("boom")); });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "dns"}, {"host", "example.com"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("DNS lookup failed")));
    QVERIFY(result.error.contains(QStringLiteral("boom")));
}

void NetDiagToolTest::dnsNoAddresses()
{
    NetDiagTool tool([](const QString &, auto done) { done(true, QStringList{}, {}); });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "dns"}, {"host", "example.com"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("no addresses found")));
}

void NetDiagToolTest::portOpen()
{
    NetDiagTool tool({}, [](const QString &, quint16, auto done) { done(true, true, {}); });
    const ToolResult result = runTool(
        tool, QJsonObject{{"operation", "port"}, {"host", "example.com"}, {"port", 443}});

    QVERIFY(result.ok);
    QVERIFY(result.output.endsWith(QStringLiteral("is open")));
}

void NetDiagToolTest::portClosed()
{
    NetDiagTool tool({}, [](const QString &, quint16, auto done) { done(true, false, {}); });
    const ToolResult result = runTool(
        tool, QJsonObject{{"operation", "port"}, {"host", "example.com"}, {"port", 81}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("is closed")));
}

void NetDiagToolTest::portTransportFailure()
{
    NetDiagTool tool({}, [](const QString &, quint16, auto done) {
        done(false, false, QStringLiteral("nope"));
    });
    const ToolResult result = runTool(
        tool, QJsonObject{{"operation", "port"}, {"host", "example.com"}, {"port", 80}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("port check failed")));
    QVERIFY(result.error.contains(QStringLiteral("nope")));
}

void NetDiagToolTest::httpSuccess()
{
    NetDiagTool tool({}, {}, [](const QUrl &, auto done) {
        done(true, 200, QStringLiteral("OK"),
             QList<QPair<QString, QString>>{
                 {QStringLiteral("content-type"), QStringLiteral("text/html")},
                 {QStringLiteral("server"), QStringLiteral("test")}},
             {});
    });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "http"}, {"url", "https://example.com/"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("HTTP 200 OK")));
    QVERIFY(result.output.contains(QStringLiteral("content-type: text/html")));
    QVERIFY(result.output.contains(QStringLiteral("server: test")));
}

void NetDiagToolTest::httpNotFound()
{
    NetDiagTool tool({}, {}, [](const QUrl &, auto done) {
        done(true, 404, QStringLiteral("Not Found"),
             QList<QPair<QString, QString>>{}, {});
    });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "http"}, {"url", "https://example.com/missing"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("HTTP 404 Not Found")));
}

void NetDiagToolTest::httpEmptyReason()
{
    NetDiagTool tool({}, {}, [](const QUrl &, auto done) {
        done(true, 204, QString(), QList<QPair<QString, QString>>{}, {});
    });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "http"}, {"url", "https://example.com/"}});

    QVERIFY(result.ok);
    QCOMPARE(result.output.section(QChar('\n'), 0, 0), QStringLiteral("HTTP 204"));
}

void NetDiagToolTest::httpTransportFailure()
{
    NetDiagTool tool({}, {}, [](const QUrl &, auto done) {
        done(false, 0, {}, QList<QPair<QString, QString>>{}, QStringLiteral("offline"));
    });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "http"}, {"url", "https://example.com/"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("HTTP request failed")));
    QVERIFY(result.error.contains(QStringLiteral("offline")));
}

void NetDiagToolTest::validationErrors()
{
    NetDiagTool tool;

    {
        const ToolResult result = runTool(tool, QJsonObject{});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }
    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "sideways"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("sideways")));
    }
    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "dns"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("host is required")));
    }
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"operation", "dns"}, {"host", "bad host"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("whitespace")));
    }
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"operation", "port"}, {"port", 80}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("host is required")));
    }
    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"operation", "port"}, {"host", "example.com"}, {"port", 0}});
        QVERIFY(!result.ok);
    }
    {
        const ToolResult result = runTool(
            tool,
            QJsonObject{{"operation", "port"}, {"host", "example.com"}, {"port", 65536}});
        QVERIFY(!result.ok);
    }
    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"operation", "port"}, {"host", "example.com"}, {"port", "80"}});
        QVERIFY(!result.ok);
    }
    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"operation", "port"}, {"host", "example.com"}, {"port", 2.5}});
        QVERIFY(!result.ok);
    }
    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "http"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("url is required")));
    }
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"operation", "http"}, {"url", "not-a-url"}});
        QVERIFY(!result.ok);
    }
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"operation", "http"}, {"url", "ftp://example.com"}});
        QVERIFY(!result.ok);
    }
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"operation", "http"}, {"url", "https://"}});
        QVERIFY(!result.ok);
    }
}

void NetDiagToolTest::cancelSuppressesCallback()
{
    std::function<void(bool, const QStringList &, const QString &)> saved;
    NetDiagTool tool([&](const QString &, auto done) { saved = done; });

    int calls = 0;
    tool.run(QJsonObject{{"operation", "dns"}, {"host", "example.com"}},
             [&](const ToolResult &) { ++calls; });
    QVERIFY(saved != nullptr);

    tool.cancel();
    saved(true, QStringList{QStringLiteral("1.2.3.4")}, QString());

    QCOMPARE(calls, 0);
}

QTEST_GUILESS_MAIN(NetDiagToolTest)

#include "NetDiagToolTest.moc"
