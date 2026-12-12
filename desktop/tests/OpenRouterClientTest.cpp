#include "OpenRouterClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

namespace {

class StubServer : public QTcpServer
{
public:
    explicit StubServer(QObject *parent = nullptr)
        : QTcpServer(parent)
    {
    }

    void setBody(const QByteArray &body)
    {
        m_body = body;
    }

    void setChunked(bool chunked)
    {
        m_chunked = chunked;
    }

    QByteArray requestBody() const
    {
        return m_requestBody;
    }

protected:
    void incomingConnection(qintptr socketDescriptor) override
    {
        auto *socket = new QTcpSocket(this);
        if (!socket->setSocketDescriptor(socketDescriptor)) {
            delete socket;
            return;
        }

        m_request.clear();
        m_requestBody.clear();
        m_responded = false;

        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
            m_request += socket->readAll();

            const int headerEnd = m_request.indexOf("\r\n\r\n");
            if (headerEnd < 0 || m_responded)
                return;

            int contentLength = 0;
            const QByteArray header = m_request.left(headerEnd);
            for (const QByteArray &line : header.split('\n')) {
                const QByteArray trimmed = line.trimmed();
                if (trimmed.toLower().startsWith("content-length:"))
                    contentLength = trimmed.mid(15).trimmed().toInt();
            }

            if (m_request.size() < headerEnd + 4 + contentLength)
                return;

            m_responded = true;
            m_requestBody = m_request.mid(headerEnd + 4, contentLength);
            // Reply from a queued slot so the chunked write (and its qWait()
            // event pumping) does not run inside the socket notification.
            const QByteArray body = m_body;
            const bool chunked = m_chunked;
            QMetaObject::invokeMethod(this, [this, socket, body, chunked]() {
                respond(socket, body, chunked);
            }, Qt::QueuedConnection);
        });

        // Sockets live as children of this server for the whole test; deleting
        // one from inside a nested event loop races Qt's notifier delivery.
    }

private:
    void respond(QTcpSocket *socket, const QByteArray &body, bool chunked)
    {
        QPointer<QTcpSocket> guard(socket);

        guard->write("HTTP/1.1 200 OK\r\n"
                     "Content-Type: text/event-stream\r\n"
                     "Connection: close\r\n"
                     "Content-Length: "
                     + QByteArray::number(body.size()) + "\r\n\r\n");

        if (chunked) {
            for (int offset = 0; offset < body.size(); offset += 7) {
                if (!guard)
                    return;
                guard->write(body.mid(offset, 7));
                guard->flush();
                QTest::qWait(1);
            }
        } else {
            guard->write(body);
            guard->flush();
        }

        if (guard)
            guard->disconnectFromHost();
    }

    QByteArray m_body;
    QByteArray m_request;
    QByteArray m_requestBody;
    bool m_chunked = true;
    bool m_responded = false;
};

QByteArray toolCallChunks()
{
    QByteArray body;
    // First fragment of index 0: name plus the beginning of the arguments.
    body += R"JSON(data: {"choices":[{"delta":{"tool_calls":[{"index":0,"id":"call_1","type":"function","function":{"name":"web_search","arguments":"{\"que"}}]}}]})JSON";
    body += "\n\n";
    // Second fragment of index 0: the rest of the arguments.
    body += R"JSON(data: {"choices":[{"delta":{"tool_calls":[{"index":0,"function":{"arguments":"ry\":\"kagi\"}"}}]}}]})JSON";
    body += "\n\n";
    // A parallel call.
    body += R"JSON(data: {"choices":[{"delta":{"tool_calls":[{"index":1,"id":"call_2","type":"function","function":{"name":"fetch_page","arguments":"{\"url\":\"https://example.com\"}"}}]}}]})JSON";
    body += "\n\n";
    body += "data: [DONE]\n\n";
    return body;
}

QJsonArray messageHistory()
{
    QJsonObject message;
    message.insert(QStringLiteral("role"), QStringLiteral("user"));
    message.insert(QStringLiteral("content"), QStringLiteral("hi"));
    return QJsonArray{message};
}

void pointClientAt(const StubServer &server)
{
    qputenv("ASSISTANT_OPENROUTER_URL",
            QStringLiteral("http://127.0.0.1:%1/v1/chat/completions")
                .arg(server.serverPort())
                .toUtf8());
}

QJsonObject parseArguments(const QJsonObject &call)
{
    const QJsonObject function = call.value(QStringLiteral("function")).toObject();
    const QString arguments = function.value(QStringLiteral("arguments")).toString();
    return QJsonDocument::fromJson(arguments.toUtf8()).object();
}

} // namespace

class OpenRouterClientTest : public QObject
{
    Q_OBJECT

private slots:
    void streamsToolCallFragments();
    void streamsPlainContent();
    void toolCallsWithoutDoneSentinel();
    void toolPayloadOnlyWhenSupplied();
};

void OpenRouterClientTest::streamsToolCallFragments()
{
    StubServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.setBody(toolCallChunks());
    server.setChunked(true);
    pointClientAt(server);

    OpenRouterClient client;
    QSignalSpy toolCallsSpy(&client, &OpenRouterClient::toolCallsReady);
    QSignalSpy finishedSpy(&client, &OpenRouterClient::streamFinished);

    client.sendChat(QStringLiteral("key"), QStringLiteral("model"), messageHistory());

    QTRY_COMPARE(toolCallsSpy.count(), 1);
    QCOMPARE(finishedSpy.count(), 0);

    const QList<QVariant> emission = toolCallsSpy.takeFirst();
    QCOMPARE(emission.at(0).toString(), QString());
    const QJsonArray calls = qvariant_cast<QJsonArray>(emission.at(1));
    QCOMPARE(calls.size(), 2);

    const QJsonObject first = calls.at(0).toObject();
    QCOMPARE(first.value(QStringLiteral("id")).toString(), QStringLiteral("call_1"));
    QCOMPARE(first.value(QStringLiteral("type")).toString(), QStringLiteral("function"));
    QCOMPARE(first.value(QStringLiteral("function")).toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("web_search"));
    QCOMPARE(parseArguments(first).value(QStringLiteral("query")).toString(), QStringLiteral("kagi"));

    const QJsonObject second = calls.at(1).toObject();
    QCOMPARE(second.value(QStringLiteral("id")).toString(), QStringLiteral("call_2"));
    QCOMPARE(second.value(QStringLiteral("function")).toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("fetch_page"));
    QCOMPARE(parseArguments(second).value(QStringLiteral("url")).toString(),
             QStringLiteral("https://example.com"));
}

void OpenRouterClientTest::streamsPlainContent()
{
    QByteArray body;
    body += R"JSON(data: {"choices":[{"delta":{"content":"Hello"}}]})JSON";
    body += "\n\n";
    body += R"JSON(data: {"choices":[{"delta":{"content":", world"}}]})JSON";
    body += "\n\n";
    body += "data: [DONE]\n\n";

    StubServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.setBody(body);
    server.setChunked(true);
    pointClientAt(server);

    OpenRouterClient client;
    QSignalSpy toolCallsSpy(&client, &OpenRouterClient::toolCallsReady);
    QSignalSpy finishedSpy(&client, &OpenRouterClient::streamFinished);

    client.sendChat(QStringLiteral("key"), QStringLiteral("model"), messageHistory());

    QTRY_COMPARE(finishedSpy.count(), 1);
    QCOMPARE(toolCallsSpy.count(), 0);
    QCOMPARE(finishedSpy.takeFirst().at(0).toString(), QStringLiteral("Hello, world"));
}

void OpenRouterClientTest::toolCallsWithoutDoneSentinel()
{
    // A single tool call split over two fragments, with no [DONE] sentinel.
    QByteArray body;
    body += R"JSON(data: {"choices":[{"delta":{"tool_calls":[{"index":0,"id":"call_1","type":"function","function":{"name":"web_search","arguments":"{\"que"}}]}}]})JSON";
    body += "\n\n";
    body += R"JSON(data: {"choices":[{"delta":{"tool_calls":[{"index":0,"function":{"arguments":"ry\":\"kagi\"}"}}]}}]})JSON";
    body += "\n\n";

    StubServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.setBody(body);
    server.setChunked(true);
    pointClientAt(server);

    OpenRouterClient client;
    QSignalSpy toolCallsSpy(&client, &OpenRouterClient::toolCallsReady);
    QSignalSpy failedSpy(&client, &OpenRouterClient::streamFailed);

    client.sendChat(QStringLiteral("key"), QStringLiteral("model"), messageHistory());

    QTRY_COMPARE(toolCallsSpy.count(), 1);
    QCOMPARE(failedSpy.count(), 0);
    const QJsonArray calls = qvariant_cast<QJsonArray>(toolCallsSpy.takeFirst().at(1));
    QCOMPARE(calls.size(), 1);
    QCOMPARE(calls.at(0).toObject().value(QStringLiteral("function")).toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("web_search"));
    QCOMPARE(parseArguments(calls.at(0).toObject()).value(QStringLiteral("query")).toString(),
             QStringLiteral("kagi"));
}

void OpenRouterClientTest::toolPayloadOnlyWhenSupplied()
{
    const QByteArray body = "data: [DONE]\n\n";

    StubServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.setBody(body);
    server.setChunked(false);
    pointClientAt(server);

    OpenRouterClient client;
    QSignalSpy finishedSpy(&client, &OpenRouterClient::streamFinished);

    client.sendChat(QStringLiteral("key"), QStringLiteral("model"), messageHistory());
    QTRY_COMPARE(finishedSpy.count(), 1);

    const QJsonObject withoutTools = QJsonDocument::fromJson(server.requestBody()).object();
    QVERIFY(!withoutTools.contains(QStringLiteral("tools")));
    QVERIFY(!withoutTools.contains(QStringLiteral("tool_choice")));
    QVERIFY(withoutTools.contains(QStringLiteral("model")));
    QVERIFY(withoutTools.contains(QStringLiteral("messages")));
    QVERIFY(withoutTools.contains(QStringLiteral("stream")));

    QJsonObject function;
    function.insert(QStringLiteral("name"), QStringLiteral("web_search"));
    function.insert(QStringLiteral("description"), QStringLiteral("Search the web"));
    QJsonObject parameters;
    parameters.insert(QStringLiteral("type"), QStringLiteral("object"));
    function.insert(QStringLiteral("parameters"), parameters);
    QJsonObject tool;
    tool.insert(QStringLiteral("type"), QStringLiteral("function"));
    tool.insert(QStringLiteral("function"), function);
    const QJsonArray tools{tool};

    finishedSpy.clear();
    client.sendChat(QStringLiteral("key"), QStringLiteral("model"), messageHistory(), tools);
    QTRY_COMPARE(finishedSpy.count(), 1);

    const QJsonObject withTools = QJsonDocument::fromJson(server.requestBody()).object();
    QCOMPARE(withTools.value(QStringLiteral("tool_choice")).toString(), QStringLiteral("auto"));
    const QJsonArray sentTools = withTools.value(QStringLiteral("tools")).toArray();
    QCOMPARE(sentTools.size(), 1);
    QCOMPARE(sentTools.at(0).toObject().value(QStringLiteral("function")).toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("web_search"));
}

QTEST_GUILESS_MAIN(OpenRouterClientTest)

#include "OpenRouterClientTest.moc"
