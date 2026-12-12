#include "ToolRunner.h"

#include <QJsonDocument>
#include <QJsonValue>
#include <QTimer>

#include <utility>

ToolRunner::ToolRunner(QObject *parent)
    : QObject(parent)
    , m_timeout(new QTimer(this))
{
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this]() {
        if (m_nextIndex <= 0 || m_nextIndex > m_calls.size())
            return;
        const QJsonObject call = m_calls.at(m_nextIndex - 1);
        const QString name = call.value(QStringLiteral("function")).toObject()
                                 .value(QStringLiteral("name")).toString();
        Tool *tool = findTool(name);
        const int seconds = tool ? tool->timeoutMs() / 1000 : 0;
        finishCurrent(ToolResult{false, {},
                                 QStringLiteral("%1 timed out after %2s").arg(name).arg(seconds)});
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

    for (const QJsonValue &value : toolCalls) {
        if (value.isObject())
            m_calls.append(value.toObject());
    }

    m_running = true;

    // Unknown tools and tools that declare themselves non-concurrent-safe force
    // the whole batch onto the sequential path.
    bool parallel = !m_calls.isEmpty();
    for (const QJsonObject &call : std::as_const(m_calls)) {
        const QString name = call.value(QStringLiteral("function")).toObject()
                                 .value(QStringLiteral("name")).toString();
        Tool *tool = findTool(name);
        if (!tool || !tool->isConcurrentSafe()) {
            parallel = false;
            break;
        }
    }

    if (parallel) {
        m_parallel.clear();
        m_parallel.reserve(m_calls.size());
        for (const QJsonObject &call : std::as_const(m_calls)) {
            ParallelCall state;
            state.call = call;
            state.callId = call.value(QStringLiteral("id")).toString();
            state.name = call.value(QStringLiteral("function")).toObject()
                             .value(QStringLiteral("name")).toString();
            m_parallel.append(state);
        }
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

    if (!m_parallel.isEmpty()) {
        for (ParallelCall &state : m_parallel) {
            state.finished = true;
            if (state.timer) {
                state.timer->stop();
                state.timer->deleteLater();
                state.timer = nullptr;
            }
            Tool *tool = findTool(state.name);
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

    const QJsonObject call = m_calls.at(m_nextIndex++);
    const QJsonObject function = call.value(QStringLiteral("function")).toObject();
    const QString name = function.value(QStringLiteral("name")).toString();

    // A new call is now in flight; finishCurrent must be able to report it even
    // when it fails before the tool is actually started.
    m_currentFinished = false;

    Tool *tool = findTool(name);
    if (!tool) {
        finishCurrent(ToolResult{false, {}, QStringLiteral("Unknown tool: ") + name});
        return;
    }

    QString error;
    const QJsonObject arguments =
        parseArguments(function.value(QStringLiteral("arguments")).toString(), &error);
    if (!error.isEmpty()) {
        finishCurrent(ToolResult{false, {},
                                 QStringLiteral("Invalid arguments for %1 (%2)").arg(name, error)});
        return;
    }

    const QString callId = call.value(QStringLiteral("id")).toString();
    emit toolStarted(callId, name, arguments);
    m_timeout->start(tool->timeoutMs());
    tool->run(arguments, [this](const ToolResult &result) { finishCurrent(result); });
}

void ToolRunner::finishCurrent(const ToolResult &result)
{
    if (m_currentFinished)
        return;

    m_currentFinished = true;
    m_timeout->stop();

    const QJsonObject call = m_calls.at(m_nextIndex - 1);
    const QString callId = call.value(QStringLiteral("id")).toString();
    const QString name = call.value(QStringLiteral("function")).toObject()
                             .value(QStringLiteral("name")).toString();
    emit toolFinished(callId, name, result);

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
        const int index = m_parallelNext++;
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
    const QJsonObject call = m_parallel.at(index).call;
    const QString callId = m_parallel.at(index).callId;
    const QString name = m_parallel.at(index).name;

    Tool *tool = findTool(name);
    if (!tool) {
        finishParallelCall(index, ToolResult{false, {}, QStringLiteral("Unknown tool: ") + name});
        return;
    }

    QString error;
    const QJsonObject arguments =
        parseArguments(call.value(QStringLiteral("function")).toObject()
                           .value(QStringLiteral("arguments"))
                           .toString(),
                       &error);
    if (!error.isEmpty()) {
        finishParallelCall(
            index,
            ToolResult{false, {},
                       QStringLiteral("Invalid arguments for %1 (%2)").arg(name, error)});
        return;
    }

    emit toolStarted(callId, name, arguments);

    QTimer *timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, index, tool, name]() {
        if (index < 0 || index >= m_parallel.size())
            return;
        m_parallel[index].finished = true;
        tool->cancel();
        completeParallelCall(index,
                             ToolResult{false, {},
                                        name + QStringLiteral(" timed out after ")
                                            + QString::number(tool->timeoutMs() / 1000)
                                            + QStringLiteral("s")});
    });
    m_parallel[index].timer = timer;
    timer->start(tool->timeoutMs());

    tool->run(arguments, [this, index](const ToolResult &result) {
        finishParallelCall(index, result);
    });
}

void ToolRunner::finishParallelCall(int index, const ToolResult &result)
{
    if (index < 0 || index >= m_parallel.size())
        return;
    if (m_parallel[index].finished)
        return;
    completeParallelCall(index, result);
}

void ToolRunner::completeParallelCall(int index, const ToolResult &result)
{
    m_parallel[index].finished = true;
    if (m_parallel[index].timer) {
        m_parallel[index].timer->stop();
        m_parallel[index].timer->deleteLater();
        m_parallel[index].timer = nullptr;
    }

    if (m_parallelActive > 0)
        --m_parallelActive;

    emit toolFinished(m_parallel[index].callId, m_parallel[index].name, result);

    startNextParallel();
}

void ToolRunner::resetParallel()
{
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
