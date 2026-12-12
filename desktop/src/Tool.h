#pragma once

#include <QJsonObject>
#include <QMetaType>
#include <QString>

#include <functional>

// ── CONCURRENCY CONTRACT — READ BEFORE ADDING A TOOL ──────────────────────────
// Every tool registered today is read-only, so ToolRunner runs a whole batch of
// tool calls in parallel (see ToolRunner.cpp). "Read-only" means the tool only
// reads data and has no side effects on files, remote state, settings or the UI.
//
// If you add a tool that mutates anything — writes/renames/deletes files, runs a
// shell command, sends a request that changes remote state, edits settings,
// moves windows, injects input — you MUST:
//   1. override isConcurrentSafe() to return false;
//   2. add an explicit user-approval gate before the tool runs;
//   3. guarantee the call never overlaps another call, including a reader that
//      could observe half-written state;
//   4. add tests that interleave the mutating call with a read-only one and
//      assert serialisation (see tests/ToolRunnerTest.cpp).
// Until (3) and (4) exist the parallel path is unsafe for that tool.
// ──────────────────────────────────────────────────────────────────────────────

struct ToolResult {
    bool ok = true;
    QString output;
    QString error;
};

Q_DECLARE_METATYPE(ToolResult)

// A single callable tool exposed to the model. `run` must invoke `done`
// exactly once; the runner enforces the timeout and guards double calls.
class Tool {
public:
    virtual ~Tool() = default;

    virtual QString name() const = 0;
    virtual QString description() const = 0;
    virtual QJsonObject parameterSchema() const = 0;
    virtual int timeoutMs() const = 0;

    // True when the runner may execute this tool concurrently with other
    // calls. Only read-only, side-effect-free tools may return true.
    virtual bool isConcurrentSafe() const { return true; }

    virtual void run(const QJsonObject &arguments,
                     std::function<void(const ToolResult &)> done) = 0;

    virtual void cancel() = 0;
};
