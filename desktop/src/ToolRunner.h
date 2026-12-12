#pragma once

#include "Tool.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QVector>

#include <memory>
#include <vector>

class QTimer;

class ToolRunner : public QObject {
    Q_OBJECT
public:
    explicit ToolRunner(QObject *parent = nullptr);
    ~ToolRunner() override;

    void addTool(std::unique_ptr<Tool> tool);

    void clearTools();

    QJsonArray definitions() const;

    // Executes the given OpenAI-style tool_calls array. Calls run in parallel
    // when every tool in the batch is concurrency-safe (see Tool.h); otherwise
    // they run strictly sequentially in array order. Safe to call when idle;
    // ignores the call when busy.
    void execute(const QJsonArray &toolCalls);

    bool isRunning() const;
    void cancel();

signals:
    void toolStarted(const QString &callId, const QString &name, const QJsonObject &arguments);
    void toolFinished(const QString &callId, const QString &name, const ToolResult &result);
    // Emitted exactly once after the last call, including for an empty batch,
    // a cancellation, and a timeout.
    void batchFinished();

private:
    static constexpr int kMaxParallel = 8;

    struct ParallelCall {
        QJsonObject call;
        QString callId;
        QString name;
        QTimer *timer = nullptr;
        bool finished = false;
    };

    void runNext();
    void finishCurrent(const ToolResult &result);
    void executeSequential();
    void startNextParallel();
    void startParallelCall(int index);
    void finishParallelCall(int index, const ToolResult &result);
    void completeParallelCall(int index, const ToolResult &result);
    void resetParallel();
    Tool *findTool(const QString &name) const;
    static QJsonObject parseArguments(const QString &raw, QString *error);

    std::vector<std::unique_ptr<Tool>> m_tools;
    QVector<QJsonObject> m_calls;
    QVector<ParallelCall> m_parallel;
    int m_nextIndex = 0;
    int m_parallelNext = 0;
    int m_parallelActive = 0;
    bool m_running = false;
    bool m_currentFinished = true;
    QTimer *m_timeout = nullptr;
};
