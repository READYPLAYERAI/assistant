#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <functional>

class QTimer;

// Runs one external program asynchronously and captures its output.
//
// `done` is invoked exactly once with (stdout, stderr, truncated) unless
// cancel() is called first, in which case it is never invoked. `finished` is
// always emitted exactly once — after `done`, or from cancel() — so the owner
// can drop its pointer and deleteLater().
class ProcessCapture : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(ProcessCapture *self, const QString &out,
                                        const QString &err, bool truncated)>;

    ProcessCapture(const QString &program, const QStringList &args, int timeoutMs,
                   qint64 maxBytes, Callback done, QObject *parent = nullptr);
    ~ProcessCapture() override;

    void cancel();
    bool isDone() const;
    int exitCode() const;

signals:
    void finished(ProcessCapture *self);

private:
    void readOutput();
    void readError();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void finish(bool truncated, const QString &error);

    QProcess *m_proc = nullptr;
    QTimer *m_timer = nullptr;
    QByteArray m_out;
    QByteArray m_err;
    qint64 m_maxBytes = 0;
    int m_timeoutMs = 0;
    QString m_program;
    Callback m_done;
    bool m_doneCalled = false;
    bool m_truncated = false;
    bool m_timedOut = false;
    int m_exitCode = -1;
};
