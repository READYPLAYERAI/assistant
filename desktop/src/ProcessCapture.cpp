#include "ProcessCapture.h"

#include <QTimer>

#include <utility>

namespace {

constexpr qsizetype kMaxErrorBytes = 4096;

} // namespace

ProcessCapture::ProcessCapture(const QString &program, const QStringList &args, int timeoutMs,
                               qint64 maxBytes, Callback done, QObject *parent)
    : QObject(parent)
    , m_maxBytes(maxBytes)
    , m_timeoutMs(timeoutMs)
    , m_program(program)
    , m_done(std::move(done))
{
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);

    connect(m_proc, &QProcess::readyReadStandardOutput, this, &ProcessCapture::readOutput);
    connect(m_proc, &QProcess::readyReadStandardError, this, &ProcessCapture::readError);
    connect(m_proc, &QProcess::finished, this, &ProcessCapture::onFinished);
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false, m_program + QStringLiteral(" could not be started"));
    });

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this]() {
        m_timedOut = true;
        m_proc->kill();
    });

    m_proc->start(m_program, QStringList(args));
    m_timer->start(m_timeoutMs);
}

ProcessCapture::~ProcessCapture()
{
    if (m_timer)
        m_timer->stop();
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
        m_proc->waitForFinished(100);
    }
}

void ProcessCapture::cancel()
{
    if (m_doneCalled)
        return;
    m_doneCalled = true;

    if (m_timer)
        m_timer->stop();
    if (m_proc)
        m_proc->kill();

    emit finished(this);
}

bool ProcessCapture::isDone() const
{
    return m_doneCalled;
}

int ProcessCapture::exitCode() const
{
    return m_exitCode;
}

void ProcessCapture::readOutput()
{
    m_out.append(m_proc->readAllStandardOutput());
    if (m_out.size() > m_maxBytes) {
        m_out.truncate(static_cast<qsizetype>(m_maxBytes));
        m_truncated = true;
        m_proc->kill();
    }
}

void ProcessCapture::readError()
{
    m_err.append(m_proc->readAllStandardError());
    if (m_err.size() > kMaxErrorBytes)
        m_err.truncate(kMaxErrorBytes);
}

void ProcessCapture::onFinished(int exitCode, QProcess::ExitStatus status)
{
    m_exitCode = exitCode;
    if (m_doneCalled)
        return;

    QString error;
    if (status == QProcess::NormalExit && exitCode == 0) {
        error.clear();
    } else if (m_timedOut) {
        error = m_program + QStringLiteral(" timed out after ")
            + QString::number(m_timeoutMs / 1000) + QStringLiteral("s");
    } else {
        error = m_program + QStringLiteral(" exited with code ") + QString::number(exitCode);
    }

    // The kill that capped the output was ours, not a process failure.
    if (m_truncated)
        error.clear();

    const QString trimmedStderr = QString::fromLocal8Bit(m_err).trimmed();
    if (!error.isEmpty() && !trimmedStderr.isEmpty())
        error += QStringLiteral(": ") + trimmedStderr;

    finish(m_truncated, error);
}

void ProcessCapture::finish(bool truncated, const QString &error)
{
    if (m_doneCalled)
        return;
    m_doneCalled = true;

    if (m_timer)
        m_timer->stop();

    const QString out = QString::fromLocal8Bit(m_out);
    const QString err = error.isEmpty() ? QString::fromLocal8Bit(m_err) : error;

    if (m_done)
        m_done(this, out, err, truncated);

    emit finished(this);
}
