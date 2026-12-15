#pragma once

#include "Tool.h"

#include <QHostAddress>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSet>
#include <QSslCertificate>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>

class ProcessCapture;
class QNetworkAccessManager;
class QNetworkReply;
class QSslSocket;
class QTcpSocket;

class NetDiagTool : public Tool {
public:
    // Test seams: all optional. An empty seam means the real Qt implementation
    // is used.
    using DnsLookup = std::function<void(
        const QString &host,
        std::function<void(bool ok, const QStringList &addresses,
                           const QString &error)> done)>;
    using PortCheck = std::function<void(
        const QString &host, quint16 port,
        std::function<void(bool ok, bool open, const QString &error)> done)>;
    using HttpHead = std::function<void(
        const QUrl &url,
        std::function<void(bool ok, int status, const QString &statusText,
                           const QList<QPair<QString, QString>> &headers,
                           const QString &error)> done)>;
    using CommandRunner = std::function<void(
        const QString &program, const QStringList &args, int timeoutMs, int maxBytes,
        std::function<void(bool ok, const QString &out, const QString &err,
                           const QString &error)> done)>;
    using HttpGetter = std::function<void(
        const QUrl &url,
        std::function<void(bool ok, int status, const QString &body,
                           const QString &error)> done)>;
    using TlsProbe = std::function<void(
        const QString &host, quint16 port,
        std::function<void(bool ok, const QHostAddress &peer,
                           const QSslCertificate &certificate, const QString &protocol,
                           const QString &cipher, const QStringList &notes,
                           const QString &error)> done)>;

    explicit NetDiagTool(DnsLookup dns = {}, PortCheck port = {}, HttpHead http = {},
                         CommandRunner command = {}, HttpGetter getter = {},
                         TlsProbe tls = {});
    ~NetDiagTool() override;

    QString name() const override;            // "net_diag"
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;           // 15000
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;

private:
    void lookupDns(const QString &host,
                   std::function<void(bool, const QStringList &, const QString &)> done);
    void checkPort(const QString &host, quint16 port,
                   std::function<void(bool, bool, const QString &)> done);
    void probeHttp(const QUrl &url,
                   std::function<void(bool, int, const QString &,
                                      const QList<QPair<QString, QString>> &,
                                      const QString &)> done);
    void runCommand(const QString &program, const QStringList &args, int timeoutMs,
                    int maxBytes,
                    std::function<void(bool, const QString &, const QString &,
                                       const QString &)> done);
    void getUrl(const QUrl &url,
                std::function<void(bool, int, const QString &, const QString &)> done);
    void probeTls(const QString &host, quint16 port,
                  std::function<void(bool, const QHostAddress &, const QSslCertificate &,
                                     const QString &, const QString &, const QStringList &,
                                     const QString &)> done);

    DnsLookup m_dns;
    PortCheck m_port;
    HttpHead m_http;
    CommandRunner m_command;
    HttpGetter m_getter;
    TlsProbe m_tls;
    std::unique_ptr<QNetworkAccessManager> m_network;
    QSet<QNetworkReply *> m_replies;
    QSet<QTcpSocket *> m_sockets;
    QSet<ProcessCapture *> m_processes;
    QSet<QSslSocket *> m_tlsSockets;
    quint64 m_generation = 0;
};
