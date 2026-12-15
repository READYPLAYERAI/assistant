#include "NetDiagTool.h"

#include <QAbstractSocket>
#include <QCoreApplication>
#include <QHostAddress>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <QVariant>

#include <cmath>
#include <utility>

namespace {

bool containsWhitespace(const QString &value)
{
    for (const QChar &character : value) {
        if (character.isSpace())
            return true;
    }
    return false;
}

} // namespace

NetDiagTool::NetDiagTool(DnsLookup dns, PortCheck port, HttpHead http)
    : m_dns(std::move(dns))
    , m_port(std::move(port))
    , m_http(std::move(http))
{
}

NetDiagTool::~NetDiagTool()
{
    const QSet<QTcpSocket *> sockets = m_sockets;
    m_sockets.clear();
    for (QTcpSocket *socket : sockets) {
        QObject::disconnect(socket, nullptr, nullptr, nullptr);
        socket->abort();
        delete socket;
    }
    m_replies.clear();
}

QString NetDiagTool::name() const
{
    return QStringLiteral("net_diag");
}

QString NetDiagTool::description() const
{
    return QStringLiteral(
        "Run read-only network diagnostics: resolve a host with DNS (\"dns\"), check whether "
        "a TCP port is open (\"port\"), or probe a URL with an HTTP HEAD request (\"http\"). "
        "Provide host for dns/port, port for port, and url for http. Requires network access; "
        "writes nothing.");
}

QJsonObject NetDiagTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("operation"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("enum"), QJsonArray{QStringLiteral("dns"), QStringLiteral("port"),
                                            QStringLiteral("http")}},
        {QStringLiteral("description"),
         QStringLiteral("Diagnostic to run: \"dns\", \"port\" or \"http\".")}});
    properties.insert(QStringLiteral("host"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Hostname or IP address to resolve or connect to (dns/port).")}});
    properties.insert(QStringLiteral("port"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 65535},
        {QStringLiteral("description"),
         QStringLiteral("TCP port to check, 1-65535 (port).")}});
    properties.insert(QStringLiteral("url"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Absolute http:// or https:// URL to probe (http).")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("operation")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int NetDiagTool::timeoutMs() const
{
    return 15000;
}

void NetDiagTool::run(const QJsonObject &arguments,
                      std::function<void(const ToolResult &)> done)
{
    const QJsonValue operationValue = arguments.value(QStringLiteral("operation"));
    if (!operationValue.isString()) {
        if (operationValue.isUndefined() || operationValue.isNull())
            done(ToolResult{false, {}, QStringLiteral("operation is required")});
        else
            done(ToolResult{false, {},
                            QStringLiteral("unknown operation: %1")
                                .arg(operationValue.toVariant().toString())});
        return;
    }

    const QString operation = operationValue.toString().trimmed();
    if (operation.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("operation is required")});
        return;
    }
    if (operation != QStringLiteral("dns") && operation != QStringLiteral("port")
        && operation != QStringLiteral("http")) {
        done(ToolResult{false, {},
                        QStringLiteral("unknown operation: %1").arg(operation)});
        return;
    }

    const quint64 generation = m_generation;

    if (operation == QStringLiteral("dns") || operation == QStringLiteral("port")) {
        const QString host = arguments.value(QStringLiteral("host")).toString().trimmed();
        if (host.isEmpty()) {
            done(ToolResult{false, {}, QStringLiteral("host is required")});
            return;
        }
        if (containsWhitespace(host)) {
            done(ToolResult{false, {}, QStringLiteral("host must not contain whitespace")});
            return;
        }

        if (operation == QStringLiteral("dns")) {
            auto dnsDone = [this, host, done, generation](
                               bool ok, const QStringList &addresses,
                               const QString &error) {
                if (generation != m_generation)
                    return;
                if (!ok) {
                    done(ToolResult{false, {},
                                    QStringLiteral("DNS lookup failed: %1").arg(error)});
                    return;
                }

                QStringList unique;
                for (const QString &address : addresses) {
                    if (!unique.contains(address))
                        unique << address;
                }
                if (unique.isEmpty()) {
                    done(ToolResult{false, {},
                                    QStringLiteral("no addresses found for %1").arg(host)});
                    return;
                }

                QStringList lines;
                lines << QStringLiteral("%1 resolves to:").arg(host);
                for (const QString &address : unique)
                    lines << QStringLiteral("  %1").arg(address);
                done(ToolResult{true, lines.join(QStringLiteral("\n")), {}});
            };

            if (m_dns)
                m_dns(host, dnsDone);
            else
                lookupDns(host, dnsDone);
            return;
        }

        const QJsonValue portValue = arguments.value(QStringLiteral("port"));
        if (!portValue.isDouble()) {
            done(ToolResult{false, {},
                            QStringLiteral("port must be an integer between 1 and 65535")});
            return;
        }
        const double portNumber = portValue.toDouble();
        if (portNumber < 1.0 || portNumber > 65535.0
            || portNumber != std::floor(portNumber)) {
            done(ToolResult{false, {},
                            QStringLiteral("port must be an integer between 1 and 65535")});
            return;
        }
        const quint16 port = static_cast<quint16>(portNumber);

        auto portDone = [this, host, port, done, generation](
                            bool ok, bool open, const QString &error) {
            if (generation != m_generation)
                return;
            if (!ok) {
                done(ToolResult{false, {},
                                QStringLiteral("port check failed: %1").arg(error)});
                return;
            }
            if (open) {
                done(ToolResult{true, QStringLiteral("%1:%2 is open").arg(host).arg(port),
                                {}});
            } else {
                done(ToolResult{true,
                                QStringLiteral("%1:%2 is closed (connection refused)")
                                    .arg(host)
                                    .arg(port),
                                {}});
            }
        };

        if (m_port)
            m_port(host, port, portDone);
        else
            checkPort(host, port, portDone);
        return;
    }

    // operation == "http"
    const QString urlText = arguments.value(QStringLiteral("url")).toString().trimmed();
    if (urlText.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("url is required")});
        return;
    }
    const QUrl url(urlText);
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || url.host().isEmpty()
        || (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))) {
        done(ToolResult{false, {},
                        QStringLiteral("url must be an absolute http or https URL")});
        return;
    }

    auto httpDone = [this, done, generation](
                        bool ok, int status, const QString &statusText,
                        const QList<QPair<QString, QString>> &headers,
                        const QString &error) {
        if (generation != m_generation)
            return;
        if (!ok) {
            done(ToolResult{false, {},
                            QStringLiteral("HTTP request failed: %1").arg(error)});
            return;
        }

        QString first = QStringLiteral("HTTP %1").arg(status);
        if (!statusText.isEmpty())
            first += QStringLiteral(" ") + statusText;

        QStringList lines;
        lines << first;
        for (const QPair<QString, QString> &header : headers)
            lines << QStringLiteral("%1: %2").arg(header.first, header.second);
        done(ToolResult{true, lines.join(QStringLiteral("\n")), {}});
    };

    if (m_http)
        m_http(url, httpDone);
    else
        probeHttp(url, httpDone);
}

void NetDiagTool::lookupDns(
    const QString &host,
    std::function<void(bool, const QStringList &, const QString &)> done)
{
    QHostInfo::lookupHost(host, QCoreApplication::instance(),
                          [done](const QHostInfo &info) {
                              if (info.error() != QHostInfo::NoError) {
                                  done(false, {}, info.errorString());
                                  return;
                              }
                              QStringList addresses;
                              const QList<QHostAddress> resolved = info.addresses();
                              for (const QHostAddress &address : resolved)
                                  addresses << address.toString();
                              done(true, addresses, {});
                          });
}

void NetDiagTool::checkPort(
    const QString &host, quint16 port,
    std::function<void(bool, bool, const QString &)> done)
{
    auto *socket = new QTcpSocket();
    m_sockets.insert(socket);
    auto finished = std::make_shared<bool>(false);

    auto complete = [this, socket, done, finished](bool ok, bool open,
                                                   const QString &error) {
        if (*finished)
            return;
        *finished = true;
        m_sockets.remove(socket);
        QObject::disconnect(socket, nullptr, nullptr, nullptr);
        socket->deleteLater();
        done(ok, open, error);
    };

    QObject::connect(socket, &QTcpSocket::connected, socket,
                     [complete]() { complete(true, true, {}); });
    QObject::connect(socket, &QTcpSocket::errorOccurred, socket,
                     [complete, socket](QAbstractSocket::SocketError error) {
                         if (error == QAbstractSocket::ConnectionRefusedError)
                             complete(true, false, {});
                         else
                             complete(false, false, socket->errorString());
                     });

    auto *timer = new QTimer(socket);
    timer->setSingleShot(true);
    QObject::connect(timer, &QTimer::timeout, socket, [complete, socket]() {
        complete(false, false, QStringLiteral("port check timed out"));
        socket->abort();
    });
    timer->start(5000);

    socket->connectToHost(host, port);
}

void NetDiagTool::probeHttp(
    const QUrl &url,
    std::function<void(bool, int, const QString &,
                       const QList<QPair<QString, QString>> &, const QString &)> done)
{
    if (!m_network)
        m_network = std::make_unique<QNetworkAccessManager>();

    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_network->head(request);
    if (!reply) {
        done(false, 0, {}, {}, QStringLiteral("could not start HTTP request"));
        return;
    }
    m_replies.insert(reply);
    auto finished = std::make_shared<bool>(false);

    auto complete = [this, reply, done, finished](
                        bool ok, int status, const QString &statusText,
                        const QList<QPair<QString, QString>> &headers,
                        const QString &error) {
        if (*finished)
            return;
        *finished = true;
        m_replies.remove(reply);
        QObject::disconnect(reply, nullptr, nullptr, nullptr);
        reply->deleteLater();
        done(ok, status, statusText, headers, error);
    };

    QObject::connect(reply, &QNetworkReply::finished, reply, [complete, reply]() {
        const QVariant statusVar = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const int status = statusVar.isValid() ? statusVar.toInt() : 0;
        if (status <= 0) {
            complete(false, 0, {}, {}, reply->errorString());
            return;
        }

        const QString reason =
            reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
        QList<QPair<QString, QString>> headers;
        const QList<QNetworkReply::RawHeaderPair> raw = reply->rawHeaderPairs();
        for (int i = 0; i < raw.size() && i < 20; ++i) {
            headers.append({QString::fromUtf8(raw.at(i).first),
                            QString::fromUtf8(raw.at(i).second)});
        }
        complete(true, status, reason, headers, {});
    });

    auto *timer = new QTimer(reply);
    timer->setSingleShot(true);
    QObject::connect(timer, &QTimer::timeout, reply, [complete, reply]() {
        complete(false, 0, {}, {}, QStringLiteral("HTTP request timed out"));
        reply->abort();
    });
    timer->start(10000);
}

void NetDiagTool::cancel()
{
    ++m_generation;

    const QSet<QNetworkReply *> replies = m_replies;
    m_replies.clear();
    for (QNetworkReply *reply : replies) {
        QObject::disconnect(reply, nullptr, nullptr, nullptr);
        reply->abort();
        reply->deleteLater();
    }

    const QSet<QTcpSocket *> sockets = m_sockets;
    m_sockets.clear();
    for (QTcpSocket *socket : sockets) {
        QObject::disconnect(socket, nullptr, nullptr, nullptr);
        socket->abort();
        socket->deleteLater();
    }
}
