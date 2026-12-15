#include "NetDiagTool.h"

#include <QtTest>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSslCertificate>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QUrl>

// A self-signed certificate used to exercise the TLS output formatting without
// touching the network. Its validity window and SANs are fixed.
static const char kTestCertificatePem[] = R"(-----BEGIN CERTIFICATE-----
MIIDVjCCAj6gAwIBAgIUfONq3JsoVP3prw6DiTrvsk+mwm8wDQYJKoZIhvcNAQEL
BQAwNDEZMBcGA1UEAwwQdGVzdC5leGFtcGxlLmNvbTEXMBUGA1UECgwOQXNzaXN0
YW50IFRlc3QwHhcNMjYxMjE1MDIyNDMxWhcNMzYxMjEyMDIyNDMxWjA0MRkwFwYD
VQQDDBB0ZXN0LmV4YW1wbGUuY29tMRcwFQYDVQQKDA5Bc3Npc3RhbnQgVGVzdDCC
ASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBAOrZezXANl9okWrLEuE1oEOu
q1A3ia58WOQHGZcGduqlSpbxIrJDZ3GPT/TGvr/7tXCkR9OHGAl8KTl6IER9QID/
VxlNqD9X0TWKTndYHegs/8udgsh1OuE6m24QDKUtssWsmWBsgfUdHbbCCONgamfG
jwcAaBUrsRlqh5FlQJdQg5py+2VZMZSRI+FMjtHghshBrXT9tW3X8M1MvNhZY9ZM
1joGSaq+aQsr7d/BDHGM/oU+ZAElN33n4fJVIQSkdL6uoOqUpEMMGhOWrs2wW1T1
fcRU1+sQr/vn+DirBG+ukd+uS2bmcAAWgVPuFHXRH9oOMywNvbldyP6TnWv0t6EC
AwEAAaNgMF4wHQYDVR0OBBYEFD5hlqOx84dZgpSmKtIKlwiAtw2GMA8GA1UdEwEB
/wQFMAMBAf8wLAYDVR0RBCUwI4IQdGVzdC5leGFtcGxlLmNvbYIPYWx0LmV4YW1w
bGUuY29tMA0GCSqGSIb3DQEBCwUAA4IBAQAEdaWOchKubdgtiJLyAvOvN7/yd7pC
Nrya1sbRDp/IPnnBCvvUnn9nfqFrMKkfdU70v6P1wfGgG1QyreleP+om7sWu+w1L
lhpna4bRo7yyZ54rfhNT7E4VZewVwmt5nudPX1N2caO1H8paYRAoeU2fDAY5vKRN
YVz/xc+xKCbtcc7As7Uksnz9ZUfAbUZr5rfis41ofyzhqIDyZiKurP2hPEm7/c1p
Sp5efqOIdBzoN4IWy0Ru3GHDKMcOHjVaRj0zQHPSipM/B3hzmaxRMeiJm6BK91lK
V0Ev02kYSG4bsCVvZWhwd/zLM6cX/176zwZGFWs9nQ0BaNYZ4lLpfXLG
-----END CERTIFICATE-----
)";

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
    void hostValidation();
    void pingCommand();
    void pingCount();
    void pingFailure();
    void whoisCommand();
    void traceCommand();
    void tlsOutput();
    void tlsNoCertificate();
    void tlsFailure();
    void tlsPortDefault();
    void publicIpJson();
    void publicIpPlainText();
    void publicIpInvalid();
    void publicIpFailure();
    void cancelSuppressesCommandCallback();
    void cancelSuppressesTlsCallback();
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
    QVERIFY(properties.contains(QStringLiteral("count")));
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
    QVERIFY(operationEnum.contains(QStringLiteral("tls")));
    QVERIFY(operationEnum.contains(QStringLiteral("ping")));
    QVERIFY(operationEnum.contains(QStringLiteral("public_ip")));
    QVERIFY(operationEnum.contains(QStringLiteral("whois")));
    QVERIFY(operationEnum.contains(QStringLiteral("trace")));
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

void NetDiagToolTest::hostValidation()
{
    const QStringList operations{QStringLiteral("tls"), QStringLiteral("ping"),
                                 QStringLiteral("whois"), QStringLiteral("trace")};
    const QStringList hosts{QStringLiteral("-n"), QStringLiteral("a b"), QString()};
    for (const QString &operation : operations) {
        for (const QString &host : hosts) {
            NetDiagTool tool;
            const ToolResult result = runTool(
                tool, QJsonObject{{"operation", operation}, {"host", host}});
            QVERIFY(!result.ok);
            if (host.isEmpty())
                QVERIFY(result.error.contains(QStringLiteral("host is required")));
            else
                QVERIFY(result.error.contains(QStringLiteral("invalid host")));
        }
    }
}

void NetDiagToolTest::pingCommand()
{
    QString program;
    QStringList args;
    int timeoutMs = 0;
    int maxBytes = 0;
    NetDiagTool tool({}, {}, {},
                     [&](const QString &p, const QStringList &a, int t, int m,
                         std::function<void(bool, const QString &, const QString &,
                                            const QString &)> done) {
                         program = p;
                         args = a;
                         timeoutMs = t;
                         maxBytes = m;
                         done(true, QStringLiteral("PING localhost ..."), {}, {});
                     });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "ping"}, {"host", "localhost"}});

    QVERIFY(result.ok);
    QCOMPARE(program, QStringLiteral("ping"));
    QCOMPARE(args, QStringList({"-c", "4", "-W", "2", "localhost"}));
    QCOMPARE(timeoutMs, 10000);
    QCOMPARE(maxBytes, 8192);
    QCOMPARE(result.output, QStringLiteral("PING localhost ..."));
}

void NetDiagToolTest::pingCount()
{
    QStringList captured;
    NetDiagTool tool({}, {}, {},
                     [&](const QString &, const QStringList &a, int, int,
                         std::function<void(bool, const QString &, const QString &,
                                            const QString &)> done) {
                         captured = a;
                         done(true, QStringLiteral("out"), {}, {});
                     });
    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"operation", "ping"}, {"host", "localhost"}, {"count", 2}});
        QVERIFY(result.ok);
        QVERIFY(captured.contains(QStringLiteral("-c")));
        QVERIFY(captured.contains(QStringLiteral("2")));
    }
    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"operation", "ping"}, {"host", "localhost"}, {"count", 0}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("count must be an integer between 1 and 5")));
    }
    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"operation", "ping"}, {"host", "localhost"}, {"count", 6}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("count must be an integer between 1 and 5")));
    }
}

void NetDiagToolTest::pingFailure()
{
    NetDiagTool tool({}, {}, {},
                     [](const QString &, const QStringList &, int, int,
                        std::function<void(bool, const QString &, const QString &,
                                           const QString &)> done) {
                         done(false, {}, {}, QStringLiteral("ping: permission denied"));
                     });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "ping"}, {"host", "localhost"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("ping")));
    QVERIFY(result.error.contains(QStringLiteral("permission denied")));
}

void NetDiagToolTest::whoisCommand()
{
    QString program;
    QStringList args;
    NetDiagTool tool({}, {}, {},
                     [&](const QString &p, const QStringList &a, int, int,
                         std::function<void(bool, const QString &, const QString &,
                                            const QString &)> done) {
                         program = p;
                         args = a;
                         done(true, QStringLiteral("whois output"), {}, {});
                     });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "whois"}, {"host", "example.com"}});

    QVERIFY(result.ok);
    QCOMPARE(program, QStringLiteral("whois"));
    QCOMPARE(args, QStringList(QStringLiteral("example.com")));
}

void NetDiagToolTest::traceCommand()
{
    const bool haveTracepath =
        !QStandardPaths::findExecutable(QStringLiteral("tracepath")).isEmpty();
    const bool haveTraceroute =
        !QStandardPaths::findExecutable(QStringLiteral("traceroute")).isEmpty();
    if (!haveTracepath && !haveTraceroute)
        QSKIP("neither tracepath nor traceroute is installed");

    QString program;
    QStringList args;
    NetDiagTool tool({}, {}, {},
                     [&](const QString &p, const QStringList &a, int, int,
                         std::function<void(bool, const QString &, const QString &,
                                            const QString &)> done) {
                         program = p;
                         args = a;
                         done(true, QStringLiteral("trace output"), {}, {});
                     });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "trace"}, {"host", "example.com"}});

    QVERIFY(result.ok);
    if (haveTracepath) {
        QCOMPARE(program, QStringLiteral("tracepath"));
        QCOMPARE(args, QStringList({"-n", "-m", "10", "example.com"}));
    } else {
        QCOMPARE(program, QStringLiteral("traceroute"));
        QCOMPARE(args, QStringList({"-n", "-m", "10", "-w", "2", "example.com"}));
    }
}

void NetDiagToolTest::tlsOutput()
{
    const QSslCertificate certificate = QSslCertificate(QByteArray(kTestCertificatePem));
    if (certificate.isNull())
        QSKIP("test certificate could not be loaded in this environment");

    NetDiagTool tool({}, {}, {}, {}, {},
                     [&](const QString &, quint16,
                         std::function<void(bool, const QHostAddress &, const QSslCertificate &,
                                            const QString &, const QString &,
                                            const QStringList &, const QString &)> done) {
                         done(true, QHostAddress(QStringLiteral("203.0.113.9")), certificate,
                              QStringLiteral("TLSv1.3"),
                              QStringLiteral("TLS_AES_128_GCM_SHA256"), QStringList{}, {});
                     });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "tls"}, {"host", "test.example.com"}});

    QVERIFY(result.ok);
    QCOMPARE(result.output.section(QChar('\n'), 0, 0),
             QStringLiteral("test.example.com:443 (203.0.113.9)"));
    QVERIFY(result.output.contains(QStringLiteral("subject:")));
    QVERIFY(result.output.contains(QStringLiteral("issuer:")));
    QVERIFY(result.output.contains(QStringLiteral("valid:")));
    QVERIFY(result.output.contains(QStringLiteral("protocol: TLSv1.3")));
    QVERIFY(result.output.contains(QStringLiteral("cipher: TLS_AES_128_GCM_SHA256")));
    QVERIFY(result.output.contains(QStringLiteral("SANs:")));
    QVERIFY(result.output.contains(QStringLiteral("days left"))
            || result.output.contains(QStringLiteral("expired")));
}

void NetDiagToolTest::tlsNoCertificate()
{
    NetDiagTool tool({}, {}, {}, {}, {},
                     [](const QString &, quint16,
                        std::function<void(bool, const QHostAddress &, const QSslCertificate &,
                                           const QString &, const QString &,
                                           const QStringList &, const QString &)> done) {
                         done(true, QHostAddress(QStringLiteral("203.0.113.9")),
                              QSslCertificate{}, QString(), QString(), QStringList{}, {});
                     });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "tls"}, {"host", "test.example.com"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("TLS handshake returned no certificate")));
}

void NetDiagToolTest::tlsFailure()
{
    NetDiagTool tool({}, {}, {}, {}, {},
                     [](const QString &, quint16,
                        std::function<void(bool, const QHostAddress &, const QSslCertificate &,
                                           const QString &, const QString &,
                                           const QStringList &, const QString &)> done) {
                         done(false, {}, QSslCertificate(), {}, {}, {},
                              QStringLiteral("TLS handshake failed: boom"));
                     });
    const ToolResult result =
        runTool(tool, QJsonObject{{"operation", "tls"}, {"host", "test.example.com"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("TLS handshake failed")));
    QVERIFY(result.error.contains(QStringLiteral("boom")));
}

void NetDiagToolTest::tlsPortDefault()
{
    const QSslCertificate certificate = QSslCertificate(QByteArray(kTestCertificatePem));
    if (certificate.isNull())
        QSKIP("test certificate could not be loaded in this environment");

    quint16 captured = 0;
    auto probe = [&](const QString &, quint16 port,
                     std::function<void(bool, const QHostAddress &, const QSslCertificate &,
                                        const QString &, const QString &, const QStringList &,
                                        const QString &)> done) {
        captured = port;
        done(true, QHostAddress(QStringLiteral("203.0.113.9")), certificate,
             QStringLiteral("TLSv1.2"), QStringLiteral("cipher"), QStringList{}, {});
    };
    NetDiagTool tool({}, {}, {}, {}, {}, probe);
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"operation", "tls"}, {"host", "test.example.com"}});
        QVERIFY(result.ok);
        QCOMPARE(captured, quint16(443));
    }
    {
        const ToolResult result = runTool(
            tool,
            QJsonObject{{"operation", "tls"}, {"host", "test.example.com"}, {"port", 8443}});
        QVERIFY(result.ok);
        QCOMPARE(captured, quint16(8443));
    }
    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"operation", "tls"}, {"host", "test.example.com"}, {"port", 0}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(
            QStringLiteral("port must be an integer between 1 and 65535")));
    }
    {
        const ToolResult result = runTool(
            tool,
            QJsonObject{{"operation", "tls"}, {"host", "test.example.com"}, {"port", 70000}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(
            QStringLiteral("port must be an integer between 1 and 65535")));
    }
}

void NetDiagToolTest::publicIpJson()
{
    NetDiagTool tool({}, {}, {}, {},
                     [](const QUrl &,
                        std::function<void(bool, int, const QString &, const QString &)> done) {
                         done(true, 200, QStringLiteral("{\"ip\":\"203.0.113.7\"}"), {});
                     });
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "public_ip"}});

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("Public IP: 203.0.113.7"));
}

void NetDiagToolTest::publicIpPlainText()
{
    NetDiagTool tool({}, {}, {}, {},
                     [](const QUrl &,
                        std::function<void(bool, int, const QString &, const QString &)> done) {
                         done(true, 200, QStringLiteral("203.0.113.7\n"), {});
                     });
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "public_ip"}});

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("Public IP: 203.0.113.7"));
}

void NetDiagToolTest::publicIpInvalid()
{
    NetDiagTool tool({}, {}, {}, {},
                     [](const QUrl &,
                        std::function<void(bool, int, const QString &, const QString &)> done) {
                         done(true, 200, QStringLiteral("{\"ip\":\"not-an-ip\"}"), {});
                     });
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "public_ip"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("unexpected response")));
}

void NetDiagToolTest::publicIpFailure()
{
    NetDiagTool tool({}, {}, {}, {},
                     [](const QUrl &,
                        std::function<void(bool, int, const QString &, const QString &)> done) {
                         done(false, 0, {}, QStringLiteral("offline"));
                     });
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "public_ip"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("public IP lookup failed")));
    QVERIFY(result.error.contains(QStringLiteral("offline")));
}

void NetDiagToolTest::cancelSuppressesCommandCallback()
{
    std::function<void(bool, const QString &, const QString &, const QString &)> saved;
    NetDiagTool tool({}, {}, {},
                     [&](const QString &, const QStringList &, int, int,
                         std::function<void(bool, const QString &, const QString &,
                                            const QString &)> done) { saved = done; });

    int calls = 0;
    tool.run(QJsonObject{{"operation", "ping"}, {"host", "localhost"}},
             [&](const ToolResult &) { ++calls; });
    QVERIFY(saved != nullptr);

    tool.cancel();
    saved(true, QStringLiteral("out"), {}, {});

    QCOMPARE(calls, 0);
}

void NetDiagToolTest::cancelSuppressesTlsCallback()
{
    std::function<void(bool, const QHostAddress &, const QSslCertificate &, const QString &,
                       const QString &, const QStringList &, const QString &)>
        saved;
    NetDiagTool tool({}, {}, {}, {}, {},
                     [&](const QString &, quint16,
                         std::function<void(bool, const QHostAddress &, const QSslCertificate &,
                                            const QString &, const QString &,
                                            const QStringList &, const QString &)> done) {
                         saved = done;
                     });

    int calls = 0;
    tool.run(QJsonObject{{"operation", "tls"}, {"host", "test.example.com"}},
             [&](const ToolResult &) { ++calls; });
    QVERIFY(saved != nullptr);

    tool.cancel();
    saved(true, QHostAddress(QStringLiteral("203.0.113.9")), QSslCertificate{}, QString(),
          QString(), QStringList{}, {});

    QCOMPARE(calls, 0);
}

QTEST_GUILESS_MAIN(NetDiagToolTest)

#include "NetDiagToolTest.moc"
