#pragma once

#include "Tool.h"

#include <QHash>
#include <QJsonObject>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include <optional>

enum class ApprovalMode { Smart, Strict, Off };

enum class ApprovalKind { AllowOnce, AllowTurn, AllowChat, AlwaysAllow, Deny };

struct ApprovalPreview {
    QString kind;   // "summary" | "text"
    QString title;
    QString text;
    bool truncated = false;
};

struct ApprovalRequest {
    QString callId;
    QString toolName;
    QJsonObject arguments;
    ToolRisk risk = ToolRisk::Safe;
    QString intent;   // e.g. "wants to READ YOUR CLIPBOARD"
    QString target;   // path / url / host / command; may be empty
    QString reason;   // one sentence explaining the risk
    QString grantKey; // stable key for turn/chat/always grants
    bool persistentAllowed = true;
    ApprovalPreview preview;
    int remainingInBatch = 0; // calls that come AFTER this one in the batch
};

Q_DECLARE_METATYPE(ApprovalRequest)
Q_DECLARE_METATYPE(ApprovalKind)

// Grant state for the approval gate. Memory-only except for the always list,
// which the app loads from and saves to Settings.
class ApprovalStore {
public:
    void setThreadId(const QString &threadId);
    QString threadId() const;

    // Clears turn-scoped grants. Chat grants survive.
    void beginTurn();

    // Drops every chat-scoped grant.
    void clearChat();

    bool isGranted(const QString &grantKey) const;

    // AllowOnce grants nothing; AllowTurn/AllowChat/AlwaysAllow add the key at
    // their scope. Deny is ignored.
    void grant(const QString &grantKey, ApprovalKind kind);

    // Replaces the always-scoped list (keys are de-duplicated, order preserved).
    void loadAlways(const QStringList &keys);
    QStringList alwaysKeys() const;
    void revokeAlways(const QString &key);

private:
    QString m_threadId;
    QStringList m_turnGrants;
    QHash<QString, QStringList> m_chatGrants; // threadId -> grant keys
    QStringList m_alwaysGrants;
};

class ToolPolicy {
public:
    // Returns the approval request for this call, or std::nullopt when the call
    // may run without asking.
    static std::optional<ApprovalRequest> evaluate(
        const QString &toolName, ToolRisk floorRisk, const QJsonObject &arguments,
        const QString &callId, ApprovalMode mode, const ApprovalStore &store,
        bool askClipboard, int remainingInBatch);

    // True for tools that Strict mode runs without asking.
    static bool isSafeInStrictMode(const QString &toolName, const QJsonObject &arguments);
};
