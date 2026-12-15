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
//   2. declare riskLevel() >= ToolRisk::Mutating; ToolRunner's approval gate (see ToolPolicy) then asks the user before the call runs;
//   3. guarantee the call never overlaps another call, including a reader that
//      could observe half-written state;
//   4. add tests that interleave the mutating call with a read-only one and
//      assert serialisation (see tests/ToolRunnerTest.cpp).
// Until (3) and (4) exist the parallel path is unsafe for that tool.
// ──────────────────────────────────────────────────────────────────────────────

// Risk floor declared by a tool implementation. Ordered from least to most
// dangerous. ToolRunner treats this as a floor: ToolPolicy may escalate a
// specific call (e.g. a read of a credential file) but never lowers it.
enum class ToolRisk { Safe, Network, Privacy, Mutating, Destructive, Execute };

struct ToolResult {
    bool ok = true;
    QString output;
    QString error;
    bool denied = false; // true when the user refused the call; error holds the reason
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

    // Risk floor for this tool; defaults to Safe. See ToolPolicy for the
    // per-call escalation rules and the approval gate in ToolRunner.
    virtual ToolRisk riskLevel() const { return ToolRisk::Safe; }

    virtual void run(const QJsonObject &arguments,
                     std::function<void(const ToolResult &)> done) = 0;

    virtual void cancel() = 0;
};
