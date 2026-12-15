#pragma once

#include "Tool.h"
#include "ToolPolicy.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QVector>

#include <memory>
#include <optional>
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

    // Approval gate. Off never asks; Smart asks per ToolPolicy; Strict asks for
    // nearly every call. The UI answers asynchronously via resolveApproval().
    void setApprovalMode(ApprovalMode mode);
    ApprovalMode approvalMode() const;
    void setAskClipboard(bool ask);
    void setThreadId(const QString &threadId);
    ApprovalStore &approvals();
    const ApprovalStore &approvals() const;
    bool isAwaitingApproval() const;
    void resolveApproval(ApprovalKind kind);

signals:
    void toolStarted(const QString &callId, const QString &name, const QJsonObject &arguments);
    void toolFinished(const QString &callId, const QString &name, const ToolResult &result);
    // Emitted exactly once after the last call, including for an empty batch,
    // a cancellation, and a timeout.
    void batchFinished();
    void approvalRequired(const ApprovalRequest &request);
    void approvalResolved(const ApprovalRequest &request, ApprovalKind kind);

private:
    static constexpr int kMaxParallel = 8;

    // One parsed tool call, shared by the sequential and parallel paths.
    // `arguments` is filled by parseCallArguments before the tool runs.
    struct Call {
        QJsonObject raw;
        QString callId;
        QString name;
        QString argumentsRaw;
        QJsonObject arguments;
        bool argumentsValid = true;
        QString argumentsError;
        bool started = false;
        bool finished = false;
        QTimer *timer = nullptr;
        std::optional<ApprovalRequest> approval;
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
    void parseCallArguments(Call &call) const;
    static QJsonObject parseArguments(const QString &raw, QString *error);

    std::vector<std::unique_ptr<Tool>> m_tools;
    QVector<Call> m_calls;   // every call in the current batch
    QVector<int> m_parallel; // indexes into m_calls, parallel path only
    int m_nextIndex = 0;
    int m_parallelNext = 0;
    int m_parallelActive = 0;
    bool m_running = false;
    bool m_currentFinished = true;
    QTimer *m_timeout = nullptr;

    ApprovalStore m_approvals;
    ApprovalMode m_approvalMode = ApprovalMode::Smart;
    bool m_askClipboard = true;
    bool m_awaitingApproval = false;
    int m_currentIndex = -1;
    ApprovalRequest m_pendingRequest;
};
