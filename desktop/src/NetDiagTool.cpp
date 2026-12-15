#include "NetDiagTool.h"

#include "ProcessCapture.h"

#include <QAbstractSocket>
#include <QCoreApplication>
#include <QDateTime>
#include <QHostAddress>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QRegularExpression>
#include <QSslCipher>
#include <QSslError>
#include <QSslSocket>
#include <QStandardPaths>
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

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
QString tlsProtocolName(QSsl::SslProtocol protocol)
{
    switch (protocol) {
    case QSsl::TlsV1_3:
        return QStringLiteral("TLSv1.3");
    case QSsl::TlsV1_2:
        return QStringLiteral("TLSv1.2");
    case QSsl::TlsV1_1:
        return QStringLiteral("TLSv1.1");
    case QSsl::TlsV1_0:
        return QStringLiteral("TLSv1.0");
    case QSsl::DtlsV1_2:
        return QStringLiteral("DTLSv1.2");
    case QSsl::DtlsV1_0:
        return QStringLiteral("DTLSv1.0");
    default:
        return QStringLiteral("unknown");
    }
}
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

bool isValidCommandHost(const QString &host)
{
    if (host.isEmpty() || containsWhitespace(host))
        return false;
    static const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z0-9:_][A-Za-z0-9._:-]*$"));
    return pattern.match(host).hasMatch();
}

} // namespace

NetDiagTool::NetDiagTool(DnsLookup dns, PortCheck port, HttpHead http, CommandRunner command,
                         HttpGetter getter, TlsProbe tls)
    : m_dns(std::move(dns))
    , m_port(std::move(port))
    , m_http(std::move(http))
    , m_command(std::move(command))
    , m_getter(std::move(getter))
    , m_tls(std::move(tls))
{
}

NetDiagTool::~NetDiagTool()
{
    const QSet<ProcessCapture *> processes = m_processes;
    m_processes.clear();
    for (ProcessCapture *capture : processes) {
        QObject::disconnect(capture, nullptr, nullptr, nullptr);
        capture->cancel();
        delete capture;
    }

    const QSet<QSslSocket *> tlsSockets = m_tlsSockets;
    m_tlsSockets.clear();
    for (QSslSocket *socket : tlsSockets) {
        QObject::disconnect(socket, nullptr, nullptr, nullptr);
        socket->abort();
        delete socket;
    }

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
        "a TCP port is open (\"port\"), probe a URL with an HTTP HEAD request (\"http\"), "
        "inspect a TLS certificate (\"tls\"), ping a host (\"ping\"), report this machine's "
        "public IP (\"public_ip\"), look a host up in whois (\"whois\"), or trace the route to "
        "a host (\"trace\"). Hosts are required for dns, port, tls, ping, whois and trace; url "
        "is required for http. Requires network access; writes nothing.");
}

QJsonObject NetDiagTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("operation"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("enum"), QJsonArray{QStringLiteral("dns"), QStringLiteral("port"),
                                            QStringLiteral("http"), QStringLiteral("tls"),
                                            QStringLiteral("ping"), QStringLiteral("public_ip"),
                                            QStringLiteral("whois"), QStringLiteral("trace")}},
        {QStringLiteral("description"),
         QStringLiteral("Diagnostic to run: \"dns\", \"port\", \"http\", \"tls\", \"ping\", "
                        "\"public_ip\", \"whois\" or \"trace\".")}});
    properties.insert(QStringLiteral("host"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Hostname or IP address to resolve or connect to (dns/port/tls/ping/"
                        "whois/trace).")}});
    properties.insert(QStringLiteral("port"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 65535},
        {QStringLiteral("description"),
         QStringLiteral("TCP port to check, 1-65535 (port); also selects the TLS port for "
                        "tls (default 443).")}});
    properties.insert(QStringLiteral("count"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 5},
        {QStringLiteral("default"), 4},
        {QStringLiteral("description"),
         QStringLiteral("Number of probes for operation=\"ping\" (1-5, default 4).")}});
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
        && operation != QStringLiteral("http") && operation != QStringLiteral("tls")
        && operation != QStringLiteral("ping") && operation != QStringLiteral("public_ip")
        && operation != QStringLiteral("whois") && operation != QStringLiteral("trace")) {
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

    if (operation == QStringLiteral("http")) {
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
        return;
    }

    if (operation == QStringLiteral("tls")) {
        const QString host = arguments.value(QStringLiteral("host")).toString().trimmed();
        if (host.isEmpty()) {
            done(ToolResult{false, {}, QStringLiteral("host is required")});
            return;
        }
        if (!isValidCommandHost(host)) {
            done(ToolResult{false, {},
                            QStringLiteral("invalid host \"%1\"").arg(host)});
            return;
        }

        quint16 port = 443;
        const QJsonValue portValue = arguments.value(QStringLiteral("port"));
        if (!portValue.isUndefined() && !portValue.isNull()) {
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
            port = static_cast<quint16>(portNumber);
        }

        auto tlsDone = [this, done, generation, host, port](
                           bool ok, const QHostAddress &peer,
                           const QSslCertificate &certificate, const QString &protocol,
                           const QString &cipher, const QStringList &notes,
                           const QString &error) {
            if (generation != m_generation)
                return;
            if (!ok) {
                done(ToolResult{false, {}, error});
                return;
            }
            if (certificate.isNull()) {
                done(ToolResult{false, {},
                                QStringLiteral("TLS handshake returned no certificate")});
                return;
            }

            QStringList lines;
            lines << QStringLiteral("%1:%2 (%3)").arg(host).arg(port).arg(peer.toString());
            lines << QStringLiteral("subject: %1").arg(certificate.subjectDisplayName());
            lines << QStringLiteral("issuer: %1").arg(certificate.issuerDisplayName());

            const QDateTime expiry = certificate.expiryDate();
            const qint64 days =
                QDateTime::currentDateTimeUtc().date().daysTo(expiry.toUTC().date());
            QString validLine =
                QStringLiteral("valid: %1 to %2")
                    .arg(certificate.effectiveDate().toUTC().toString(Qt::ISODate),
                         expiry.toUTC().toString(Qt::ISODate));
            if (days < 0)
                validLine += QStringLiteral(" (expired %1 days ago)").arg(-days);
            else
                validLine += QStringLiteral(" (%1 days left)").arg(days);
            lines << validLine;

            lines << QStringLiteral("protocol: %1").arg(protocol);
            lines << QStringLiteral("cipher: %1").arg(cipher);

            const QMultiMap<QSsl::AlternativeNameEntryType, QString> sans =
                certificate.subjectAlternativeNames();
            QStringList sanValues;
            for (auto it = sans.constBegin(); it != sans.constEnd(); ++it) {
                if (!it.value().isEmpty())
                    sanValues << it.value();
            }
            if (sanValues.isEmpty()) {
                lines << QStringLiteral("SANs: none");
            } else {
                const int shown = qMin(5, sanValues.size());
                QString sanLine =
                    QStringLiteral("SANs: ")
                    + sanValues.mid(0, shown).join(QStringLiteral(", "));
                if (sanValues.size() > 5)
                    sanLine += QStringLiteral(" (+%1 more)").arg(sanValues.size() - 5);
                lines << sanLine;
            }

            for (const QString &note : notes)
                lines << QStringLiteral("note: %1").arg(note);

            done(ToolResult{true, lines.join(QStringLiteral("\n")), {}});
        };

        if (m_tls)
            m_tls(host, port, tlsDone);
        else
            probeTls(host, port, tlsDone);
        return;
    }

    if (operation == QStringLiteral("ping")) {
        const QString host = arguments.value(QStringLiteral("host")).toString().trimmed();
        if (host.isEmpty()) {
            done(ToolResult{false, {}, QStringLiteral("host is required")});
            return;
        }
        if (!isValidCommandHost(host)) {
            done(ToolResult{false, {},
                            QStringLiteral("invalid host \"%1\"").arg(host)});
            return;
        }

        int count = 4;
        const QJsonValue countValue = arguments.value(QStringLiteral("count"));
        if (!countValue.isUndefined() && !countValue.isNull()) {
            if (!countValue.isDouble()) {
                done(ToolResult{false, {},
                                QStringLiteral("count must be an integer between 1 and 5")});
                return;
            }
            const double countNumber = countValue.toDouble();
            if (countNumber < 1.0 || countNumber > 5.0
                || countNumber != std::floor(countNumber)) {
                done(ToolResult{false, {},
                                QStringLiteral("count must be an integer between 1 and 5")});
                return;
            }
            count = static_cast<int>(countNumber);
        }

        auto commandDone = [this, done, generation](
                               bool ok, const QString &out, const QString &,
                               const QString &error) {
            if (generation != m_generation)
                return;
            if (!ok) {
                done(ToolResult{false, {},
                                QStringLiteral("ping: %1").arg(error)});
                return;
            }
            done(ToolResult{true, out, {}});
        };

        const QStringList args{QStringLiteral("-c"), QString::number(count),
                               QStringLiteral("-W"), QStringLiteral("2"), host};
        if (m_command) {
            m_command(QStringLiteral("ping"), args, 10000, 8192, commandDone);
        } else {
            if (QStandardPaths::findExecutable(QStringLiteral("ping")).isEmpty()) {
                done(ToolResult{false, {},
                                QStringLiteral("ping is not available on this system")});
                return;
            }
            runCommand(QStringLiteral("ping"), args, 10000, 8192, commandDone);
        }
        return;
    }

    if (operation == QStringLiteral("public_ip")) {
        auto ipDone = [this, done, generation](bool ok, int, const QString &body,
                                               const QString &error) {
            if (generation != m_generation)
                return;
            if (!ok) {
                done(ToolResult{false, {},
                                QStringLiteral("public IP lookup failed: %1").arg(error)});
                return;
            }

            QString candidate;
            QJsonParseError parseError;
            const QJsonDocument document =
                QJsonDocument::fromJson(body.toUtf8(), &parseError);
            if (document.isObject()) {
                const QJsonValue ip = document.object().value(QStringLiteral("ip"));
                if (ip.isString() && !ip.toString().trimmed().isEmpty())
                    candidate = ip.toString().trimmed();
            }
            if (candidate.isEmpty())
                candidate = body.trimmed();

            QHostAddress address;
            if (!address.setAddress(candidate)) {
                done(ToolResult{false, {},
                                QStringLiteral(
                                    "could not determine the public IP (unexpected response)")});
                return;
            }
            done(ToolResult{true,
                            QStringLiteral("Public IP: %1").arg(candidate), {}});
        };

        const QUrl url(QStringLiteral("https://api.ipify.org?format=json"));
        if (m_getter)
            m_getter(url, ipDone);
        else
            getUrl(url, ipDone);
        return;
    }

    if (operation == QStringLiteral("whois")) {
        const QString host = arguments.value(QStringLiteral("host")).toString().trimmed();
        if (host.isEmpty()) {
            done(ToolResult{false, {}, QStringLiteral("host is required")});
            return;
        }
        if (!isValidCommandHost(host)) {
            done(ToolResult{false, {},
                            QStringLiteral("invalid host \"%1\"").arg(host)});
            return;
        }

        auto commandDone = [this, done, generation](
                               bool ok, const QString &out, const QString &,
                               const QString &error) {
            if (generation != m_generation)
                return;
            if (!ok) {
                done(ToolResult{false, {},
                                QStringLiteral("whois: %1").arg(error)});
                return;
            }
            done(ToolResult{true, out, {}});
        };

        const QStringList args{host};
        if (m_command) {
            m_command(QStringLiteral("whois"), args, 10000, 8192, commandDone);
        } else {
            if (QStandardPaths::findExecutable(QStringLiteral("whois")).isEmpty()) {
                done(ToolResult{false, {},
                                QStringLiteral(
                                    "whois is not installed (install the whois package)")});
                return;
            }
            runCommand(QStringLiteral("whois"), args, 10000, 8192, commandDone);
        }
        return;
    }

    // operation == "trace"
    {
        const QString host = arguments.value(QStringLiteral("host")).toString().trimmed();
        if (host.isEmpty()) {
            done(ToolResult{false, {}, QStringLiteral("host is required")});
            return;
        }
        if (!isValidCommandHost(host)) {
            done(ToolResult{false, {},
                            QStringLiteral("invalid host \"%1\"").arg(host)});
            return;
        }

        auto commandDone = [this, done, generation](
                               bool ok, const QString &out, const QString &,
                               const QString &error) {
            if (generation != m_generation)
                return;
            if (!ok) {
                done(ToolResult{false, {},
                                QStringLiteral("trace: %1").arg(error)});
                return;
            }
            done(ToolResult{true, out, {}});
        };

        QString program;
        QStringList args;
        if (!QStandardPaths::findExecutable(QStringLiteral("tracepath")).isEmpty()) {
            program = QStringLiteral("tracepath");
            args = QStringList{QStringLiteral("-n"), QStringLiteral("-m"),
                               QStringLiteral("10"), host};
        } else if (!QStandardPaths::findExecutable(QStringLiteral("traceroute")).isEmpty()) {
            program = QStringLiteral("traceroute");
            args = QStringList{QStringLiteral("-n"), QStringLiteral("-m"), QStringLiteral("10"),
                               QStringLiteral("-w"), QStringLiteral("2"), host};
        } else {
            done(ToolResult{false, {},
                            QStringLiteral("neither tracepath nor traceroute is installed")});
            return;
        }

        if (m_command)
            m_command(program, args, 20000, 8192, commandDone);
        else
            runCommand(program, args, 20000, 8192, commandDone);
    }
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

void NetDiagTool::runCommand(const QString &program, const QStringList &args, int timeoutMs,
                             int maxBytes,
                             std::function<void(bool, const QString &, const QString &,
                                                const QString &)> done)
{
    auto *capture = new ProcessCapture(
        program, args, timeoutMs, maxBytes,
        [done](ProcessCapture *self, const QString &out, const QString &err, bool truncated) {
            Q_UNUSED(self);
            if (out.trimmed().isEmpty()) {
                done(false, {}, {}, err.trimmed().isEmpty()
                                       ? QStringLiteral("no output")
                                       : err.trimmed());
                return;
            }
            QString text = out.trimmed();
            if (truncated)
                text += QStringLiteral("\n[truncated]");
            done(true, text, err.trimmed(), {});
        },
        nullptr);
    m_processes.insert(capture);
    QObject::connect(capture, &ProcessCapture::finished, capture, [this, capture]() {
        m_processes.remove(capture);
        capture->deleteLater();
    });
}

void NetDiagTool::getUrl(
    const QUrl &url,
    std::function<void(bool, int, const QString &, const QString &)> done)
{
    if (!m_network)
        m_network = std::make_unique<QNetworkAccessManager>();

    QNetworkRequest request(url);
    request.setTransferTimeout(10000);
    request.setRawHeader("User-Agent", "assistant/0.1");

    QNetworkReply *reply = m_network->get(request);
    if (!reply) {
        done(false, 0, {}, QStringLiteral("could not start HTTP request"));
        return;
    }
    m_replies.insert(reply);
    auto finished = std::make_shared<bool>(false);

    auto complete = [this, reply, done, finished](bool ok, int status, const QString &body,
                                                  const QString &error) {
        if (*finished)
            return;
        *finished = true;
        m_replies.remove(reply);
        QObject::disconnect(reply, nullptr, nullptr, nullptr);
        reply->deleteLater();
        done(ok, status, body, error);
    };

    QObject::connect(reply, &QNetworkReply::finished, reply, [complete, reply]() {
        const QVariant statusVar = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const int status = statusVar.isValid() ? statusVar.toInt() : 0;
        const QByteArray body = reply->readAll();
        if (status <= 0) {
            complete(false, 0, {}, reply->errorString());
            return;
        }
        if (status >= 200 && status < 300) {
            complete(true, status, QString::fromUtf8(body), {});
            return;
        }
        complete(false, status, {}, QStringLiteral("HTTP %1").arg(status));
    });
}

void NetDiagTool::probeTls(const QString &host, quint16 port,
                           std::function<void(bool, const QHostAddress &, const QSslCertificate &,
                                              const QString &, const QString &,
                                              const QStringList &, const QString &)> done)
{
    auto *socket = new QSslSocket();
    m_tlsSockets.insert(socket);
    auto completed = std::make_shared<bool>(false);
    auto notes = std::make_shared<QStringList>();

    auto complete = [this, socket, completed, notes, done](
                        bool ok, const QHostAddress &peer, const QSslCertificate &certificate,
                        const QString &protocol, const QString &cipher,
                        const QString &error) {
        if (*completed)
            return;
        *completed = true;
        m_tlsSockets.remove(socket);
        QObject::disconnect(socket, nullptr, nullptr, nullptr);
        socket->abort();
        socket->deleteLater();
        done(ok, peer, certificate, protocol, cipher, *notes, error);
    };

    QObject::connect(socket, &QSslSocket::encrypted, socket, [complete, socket]() {
        complete(true, socket->peerAddress(), socket->peerCertificate(),
                 tlsProtocolName(socket->sessionProtocol()), socket->sessionCipher().name(), {});
    });
    QObject::connect(socket, &QSslSocket::sslErrors, socket,
                     [socket, notes](const QList<QSslError> &errors) {
                         for (const QSslError &error : errors)
                             notes->append(QStringLiteral("certificate verification failed: ")
                                           + error.errorString());
                         socket->ignoreSslErrors();
                     });
    QObject::connect(socket, &QSslSocket::errorOccurred, socket,
                     [complete, socket](QAbstractSocket::SocketError) {
                         complete(false, {}, QSslCertificate(), {}, {},
                                  QStringLiteral("TLS handshake failed: ") + socket->errorString());
                     });

    auto *timer = new QTimer(socket);
    timer->setSingleShot(true);
    QObject::connect(timer, &QTimer::timeout, socket, [complete]() {
        complete(false, {}, QSslCertificate(), {}, {},
                 QStringLiteral("TLS handshake timed out"));
    });
    timer->start(10000);

    socket->connectToHostEncrypted(host, port);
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

    const QSet<ProcessCapture *> processes = m_processes;
    m_processes.clear();
    for (ProcessCapture *capture : processes) {
        QObject::disconnect(capture, nullptr, nullptr, nullptr);
        capture->cancel();
        capture->deleteLater();
    }

    const QSet<QSslSocket *> tlsSockets = m_tlsSockets;
    m_tlsSockets.clear();
    for (QSslSocket *socket : tlsSockets) {
        QObject::disconnect(socket, nullptr, nullptr, nullptr);
        socket->abort();
        delete socket;
    }
}
