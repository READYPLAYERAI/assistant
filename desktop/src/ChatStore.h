#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QVector>

#include <optional>

struct ThreadRecord {
    QString id, title, model, lastMessageAt, createdAt, updatedAt;
    QString preview;
    bool archived = false;
    int messageCount = 0;
    int rev = 0;
};

struct MessageRecord {
    QString id, threadId, parentId, role, status, text, model, error, sentAt, createdAt, updatedAt;
    int rev = 0;
    QString toolCalls;   // raw OpenAI tool_calls JSON array, empty when unused
    QString toolCallId;  // for role == "tool" messages, empty otherwise
};

class ChatStore {
public:
    explicit ChatStore(QString connectionName = QStringLiteral("assistant_chat_store"));
    ~ChatStore();

    ChatStore(const ChatStore &) = delete;
    ChatStore &operator=(const ChatStore &) = delete;

    bool open(const QString &databasePath, QString *error = nullptr);
    bool isOpen() const;
    QString lastError() const;
    QString databasePath() const;

    QVector<ThreadRecord> listThreads(bool includeArchived) const;
    std::optional<ThreadRecord> thread(const QString &id) const;
    QString createThread(const QString &model);
    bool renameThread(const QString &id, const QString &title);
    bool setThreadModel(const QString &id, const QString &model);
    bool setThreadArchived(const QString &id, bool archived);
    bool deleteThread(const QString &id);
    bool touchThread(const QString &id);

    QVector<MessageRecord> messages(const QString &threadId) const;
    std::optional<MessageRecord> message(const QString &id) const;
    QString createMessage(const QString &threadId, const QString &role,
                          const QString &status, const QString &text,
                          const QString &model, const QString &parentId = {},
                          const QString &toolCalls = {},
                          const QString &toolCallId = {});
    bool updateMessageText(const QString &id, const QString &text);
    bool setMessageToolCalls(const QString &id, const QString &toolCalls);
    bool setMessageStatus(const QString &id, const QString &status,
                          const QString &error = {});
    bool deleteMessage(const QString &id);

private:
    bool ensureSchema();
    bool migrateToV2();
    bool exec(const QString &sql);
    bool messageThreadId(const QString &id, QString *threadId) const;
    bool updateThreadCounters(const QString &threadId);
    void setError(const QString &message) const;
    static QString newId();
    static QString nowUtc();

    QString m_connectionName;
    QString m_databasePath;
    mutable QString m_lastError;
    QSqlDatabase m_db;
};
