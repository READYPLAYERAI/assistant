#include "ToolRunner.h"

#include <QJsonDocument>
#include <QJsonValue>
#include <QTimer>

#include <utility>

namespace {

QString unknownToolError(const QString &name)
{
    return QStringLiteral("Unknown tool: ") + name;
}

QString invalidArgumentsError(const QString &name, const QString &error)
{
    return QStringLiteral("Invalid arguments for %1 (%2)").arg(name, error);
}

} // namespace

ToolRunner::ToolRunner(QObject *parent)
    : QObject(parent)
    , m_timeout(new QTimer(this))
{
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this]() {
        if (m_currentIndex < 0 || m_currentIndex >= m_calls.size())
            return;
        const Call &call = m_calls.at(m_currentIndex);
        Tool *tool = findTool(call.name);
        const int seconds = tool ? tool->timeoutMs() / 1000 : 0;
        finishCurrent(ToolResult{false, {},
                                 QStringLiteral("%1 timed out after %2s")
                                     .arg(call.name)
                                     .arg(seconds)});
    });
}

ToolRunner::~ToolRunner()
{
    resetParallel();
}

void ToolRunner::addTool(std::unique_ptr<Tool> tool)
{
    m_tools.push_back(std::move(tool));
}

void ToolRunner::clearTools()
{
    if (m_running)
        return;
    m_tools.clear();
}

QJsonArray ToolRunner::definitions() const
{
    QJsonArray result;
    for (const std::unique_ptr<Tool> &tool : m_tools) {
        if (!tool)
            continue;
        QJsonObject function;
        function.insert(QStringLiteral("name"), tool->name());
        function.insert(QStringLiteral("description"), tool->description());
        function.insert(QStringLiteral("parameters"), tool->parameterSchema());
        QJsonObject entry;
        entry.insert(QStringLiteral("type"), QStringLiteral("function"));
        entry.insert(QStringLiteral("function"), function);
        result.append(entry);
    }
    return result;
}

void ToolRunner::execute(const QJsonArray &toolCalls)
{
    if (m_running)
        return;

    m_calls.clear();
    m_nextIndex = 0;
    m_currentFinished = true;
    m_awaitingApproval = false;
    m_currentIndex = -1;
    m_pendingRequest = ApprovalRequest();

    for (const QJsonValue &value : toolCalls) {
        if (!value.isObject())
            continue;
        const QJsonObject raw = value.toObject();
        const QJsonObject function = raw.value(QStringLiteral("function")).toObject();
        Call call;
        call.raw = raw;
        call.callId = raw.value(QStringLiteral("id")).toString();
        call.name = function.value(QStringLiteral("name")).toString();
        call.argumentsRaw = function.value(QStringLiteral("arguments")).toString();
        m_calls.append(call);
    }

    for (int i = 0; i < m_calls.size(); ++i) {
        Call &call = m_calls[i];
        Tool *tool = findTool(call.name);
        if (!tool)
            continue; // unknown tool: sequential path reports it
        parseCallArguments(call);
        if (!call.argumentsValid)
            continue; // runNext/startParallelCall report the parse error
        call.approval = ToolPolicy::evaluate(
            call.name, tool->riskLevel(), call.arguments, call.callId, m_approvalMode,
            m_approvals, m_askClipboard, m_calls.size() - 1 - i);
    }

    bool anyApproval = false;
    for (const Call &call : std::as_const(m_calls)) {
        if (call.approval) {
            anyApproval = true;
            break;
        }
    }

    m_running = true;

    // Unknown tools and tools that declare themselves non-concurrent-safe force
    // the whole batch onto the sequential path.
    bool parallel = !m_calls.isEmpty() && !anyApproval;
    for (const Call &call : std::as_const(m_calls)) {
        Tool *tool = findTool(call.name);
        if (!tool || !tool->isConcurrentSafe()) {
            parallel = false;
            break;
        }
    }

    if (parallel) {
        m_parallel.clear();
        m_parallel.resize(m_calls.size());
        for (int i = 0; i < m_parallel.size(); ++i)
            m_parallel[i] = i;
        QTimer::singleShot(0, this, &ToolRunner::startNextParallel);
    } else {
        executeSequential();
    }
}

void ToolRunner::executeSequential()
{
    // Defer so callers can safely start a new turn from inside toolFinished.
    QTimer::singleShot(0, this, &ToolRunner::runNext);
}

bool ToolRunner::isRunning() const
{
    return m_running;
}

void ToolRunner::cancel()
{
    if (!m_running)
        return;

    if (m_awaitingApproval) {
        m_awaitingApproval = false;
        m_currentFinished = true;
        if (m_timeout)
            m_timeout->stop();
        m_running = false;
        m_calls.clear();
        emit batchFinished();
        return;
    }

    if (!m_parallel.isEmpty()) {
        for (int index : std::as_const(m_parallel)) {
            Call &call = m_calls[index];
            call.finished = true;
            if (call.timer) {
                call.timer->stop();
                call.timer->deleteLater();
                call.timer = nullptr;
            }
            Tool *tool = findTool(call.name);
            if (tool)
                tool->cancel();
        }
        m_parallelActive = 0;
        m_parallelNext = m_parallel.size();
        m_running = false;
        resetParallel();
        emit batchFinished();
        return;
    }

    m_running = false;
    m_currentFinished = true;
    if (m_timeout)
        m_timeout->stop();
    m_calls.clear();

    for (const std::unique_ptr<Tool> &tool : m_tools) {
        if (tool)
            tool->cancel();
    }

    emit batchFinished();
}

void ToolRunner::runNext()
{
    if (!m_running)
        return;

    if (m_nextIndex >= m_calls.size()) {
        m_running = false;
        emit batchFinished();
        return;
    }

    const int index = m_nextIndex++;
    Call &call = m_calls[index];
    m_currentIndex = index;
    m_currentFinished = false;

    Tool *tool = findTool(call.name);
    if (!tool) {
        finishCurrent(ToolResult{false, {}, unknownToolError(call.name)});
        return;
    }

    parseCallArguments(call);
    if (!call.argumentsValid) {
        finishCurrent(ToolResult{false, {}, invalidArgumentsError(call.name, call.argumentsError)});
        return;
    }

    if (call.approval && !m_approvals.isGranted(call.approval->grantKey)) {
        m_pendingRequest = *call.approval;
        m_awaitingApproval = true;
        emit approvalRequired(m_pendingRequest);
        return; // no toolStarted, no timeout
    }

    emit toolStarted(call.callId, call.name, call.arguments);
    m_timeout->start(tool->timeoutMs());
    tool->run(call.arguments, [this](const ToolResult &result) { finishCurrent(result); });
}

void ToolRunner::finishCurrent(const ToolResult &result)
{
    if (m_currentFinished)
        return;

    m_currentFinished = true;
    m_timeout->stop();

    if (m_currentIndex < 0 || m_currentIndex >= m_calls.size())
        return;
    const Call &call = m_calls.at(m_currentIndex);
    emit toolFinished(call.callId, call.name, result);

    runNext();
}

// CONCURRENCY CONTRACT — see the block at the top of Tool.h before changing
// this file. All tools registered today are read-only, so a batch is dispatched
// in parallel (max 8 in flight) and results arrive in completion order, not
// call order. If a batch contains ANY tool whose isConcurrentSafe() is false
// (or an unknown tool name) the whole batch falls back to the sequential path.
// When you add a mutating tool you must ALSO test the parallel path against it:
// tests/ToolRunnerTest.cpp must gain an interleaving test before the tool may
// be registered.
void ToolRunner::startNextParallel()
{
    if (!m_running)
        return;

    while (m_parallelActive < kMaxParallel && m_parallelNext < m_parallel.size()) {
        const int index = m_parallel.at(m_parallelNext++);
        ++m_parallelActive;
        startParallelCall(index);
    }

    if (m_running && m_parallelActive == 0 && m_parallelNext >= m_parallel.size()) {
        m_running = false;
        resetParallel();
        emit batchFinished();
    }
}

void ToolRunner::startParallelCall(int index)
{
    Call &call = m_calls[index];

    Tool *tool = findTool(call.name);
    if (!tool) {
        finishParallelCall(index, ToolResult{false, {}, unknownToolError(call.name)});
        return;
    }

    parseCallArguments(call);
    if (!call.argumentsValid) {
        finishParallelCall(index,
                           ToolResult{false, {},
                                      invalidArgumentsError(call.name, call.argumentsError)});
        return;
    }

    emit toolStarted(call.callId, call.name, call.arguments);

    QTimer *timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, index, tool, name = call.name]() {
        if (index < 0 || index >= m_calls.size())
            return;
        m_calls[index].finished = true;
        tool->cancel();
        completeParallelCall(index,
                             ToolResult{false, {},
                                        name + QStringLiteral(" timed out after ")
                                            + QString::number(tool->timeoutMs() / 1000)
                                            + QStringLiteral("s")});
    });
    call.timer = timer;
    timer->start(tool->timeoutMs());

    tool->run(call.arguments, [this, index](const ToolResult &result) {
        finishParallelCall(index, result);
    });
}

void ToolRunner::finishParallelCall(int index, const ToolResult &result)
{
    if (index < 0 || index >= m_calls.size())
        return;
    if (m_calls[index].finished)
        return;
    completeParallelCall(index, result);
}

void ToolRunner::completeParallelCall(int index, const ToolResult &result)
{
    Call &call = m_calls[index];
    call.finished = true;
    if (call.timer) {
        call.timer->stop();
        call.timer->deleteLater();
        call.timer = nullptr;
    }

    if (m_parallelActive > 0)
        --m_parallelActive;

    emit toolFinished(call.callId, call.name, result);

    startNextParallel();
}

void ToolRunner::resetParallel()
{
    for (int index : std::as_const(m_parallel)) {
        if (index < 0 || index >= m_calls.size())
            continue;
        Call &call = m_calls[index];
        if (call.timer) {
            call.timer->stop();
            call.timer->deleteLater();
            call.timer = nullptr;
        }
    }
    m_parallel.clear();
    m_parallelNext = 0;
    m_parallelActive = 0;
}

Tool *ToolRunner::findTool(const QString &name) const
{
    for (const std::unique_ptr<Tool> &tool : m_tools) {
        if (tool && tool->name() == name)
            return tool.get();
    }
    return nullptr;
}

void ToolRunner::parseCallArguments(Call &call) const
{
    QString error;
    call.arguments = parseArguments(call.argumentsRaw, &error);
    call.argumentsValid = error.isEmpty();
    call.argumentsError = error;
}

void ToolRunner::resolveApproval(ApprovalKind kind)
{
    if (!m_running || !m_awaitingApproval)
        return;

    m_awaitingApproval = false;
    if (m_currentIndex < 0 || m_currentIndex >= m_calls.size())
        return;

    Call &call = m_calls[m_currentIndex];
    const ApprovalRequest request = m_pendingRequest;
    Tool *tool = findTool(call.name);

    emit approvalResolved(request, kind);

    if (kind == ApprovalKind::Deny) {
        m_currentFinished = true;
        if (m_timeout)
            m_timeout->stop();
        emit toolStarted(call.callId, call.name, call.arguments);
        emit toolFinished(call.callId, call.name,
                          ToolResult{false, {},
                                     QStringLiteral("Denied by user: ") + call.name
                                         + QStringLiteral(" was not run. Ask the user before retrying."),
                                     true});
        runNext();
        return;
    }

    m_approvals.grant(request.grantKey, kind);

    if (!tool) {
        finishCurrent(ToolResult{false, {}, unknownToolError(call.name)});
        return;
    }

    emit toolStarted(call.callId, call.name, call.arguments);
    m_timeout->start(tool->timeoutMs());
    tool->run(call.arguments, [this](const ToolResult &result) { finishCurrent(result); });
}

void ToolRunner::setApprovalMode(ApprovalMode mode)
{
    m_approvalMode = mode;
}

ApprovalMode ToolRunner::approvalMode() const
{
    return m_approvalMode;
}

void ToolRunner::setAskClipboard(bool ask)
{
    m_askClipboard = ask;
}

void ToolRunner::setThreadId(const QString &threadId)
{
    m_approvals.setThreadId(threadId);
}

ApprovalStore &ToolRunner::approvals()
{
    return m_approvals;
}

const ApprovalStore &ToolRunner::approvals() const
{
    return m_approvals;
}

bool ToolRunner::isAwaitingApproval() const
{
    return m_awaitingApproval;
}

QJsonObject ToolRunner::parseArguments(const QString &raw, QString *error)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return QJsonObject();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("malformed JSON");
        return QJsonObject();
    }
    if (!doc.isObject()) {
        if (error)
            *error = QStringLiteral("expected a JSON object");
        return QJsonObject();
    }
    return doc.object();
}
