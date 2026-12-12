#include "ChatStore.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSqlError>
#include <QSqlQuery>

#include <utility>

namespace {

const char *kThreadColumns =
    "id, title, model, archived, message_count, last_message_at, created, updated, rev, "
    "(SELECT text FROM messages WHERE messages.thread_id = threads.id "
    "AND messages.role != 'tool' AND messages.text != '' "
    "ORDER BY messages.sent_at DESC, messages.rowid DESC LIMIT 1)";
const char *kMessageColumns =
    "id, thread_id, parent, role, status, text, model, error, sent_at, created, updated, rev, "
    "tool_calls, tool_call_id";

ThreadRecord threadFromQuery(const QSqlQuery &query)
{
    ThreadRecord record;
    record.id = query.value(0).toString();
    record.title = query.value(1).toString();
    record.model = query.value(2).toString();
    record.archived = query.value(3).toInt() != 0;
    record.messageCount = query.value(4).toInt();
    record.lastMessageAt = query.value(5).toString();
    record.createdAt = query.value(6).toString();
    record.updatedAt = query.value(7).toString();
    record.rev = query.value(8).toInt();
    record.preview = query.value(9).toString();
    return record;
}

MessageRecord messageFromQuery(const QSqlQuery &query)
{
    MessageRecord record;
    record.id = query.value(0).toString();
    record.threadId = query.value(1).toString();
    record.parentId = query.value(2).toString();
    record.role = query.value(3).toString();
    record.status = query.value(4).toString();
    record.text = query.value(5).toString();
    record.model = query.value(6).toString();
    record.error = query.value(7).toString();
    record.sentAt = query.value(8).toString();
    record.createdAt = query.value(9).toString();
    record.updatedAt = query.value(10).toString();
    record.rev = query.value(11).toInt();
    record.toolCalls = query.value(12).toString();
    record.toolCallId = query.value(13).toString();
    return record;
}

// SQLite's driver binds a null QString as SQL NULL, which the schema's NOT NULL
// columns reject. Normalise null text inputs to a non-null empty string.
QString nonNull(const QString &value)
{
    return value.isNull() ? QStringLiteral("") : value;
}

} // namespace

ChatStore::ChatStore(QString connectionName)
    : m_connectionName(std::move(connectionName))
{
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
}

ChatStore::~ChatStore()
{
    if (m_db.isValid())
        m_db.close();
    m_db = QSqlDatabase();
    if (QSqlDatabase::contains(m_connectionName))
        QSqlDatabase::removeDatabase(m_connectionName);
}

void ChatStore::setError(const QString &message) const
{
    m_lastError = message;
}

bool ChatStore::exec(const QString &sql)
{
    QSqlQuery query(m_db);
    if (!query.exec(sql)) {
        setError(query.lastError().text());
        return false;
    }
    return true;
}

QString ChatStore::newId()
{
    static const char alphabet[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    QString id;
    id.reserve(15);
    for (int i = 0; i < 15; ++i)
        id.append(QLatin1Char(alphabet[QRandomGenerator::global()->bounded(36)]));
    return id;
}

QString ChatStore::nowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
        + QStringLiteral("Z");
}

bool ChatStore::ensureSchema()
{
    const QStringList statements{
        QStringLiteral("CREATE TABLE threads (\n"
                       "  id              TEXT PRIMARY KEY,\n"
                       "  owner           TEXT NOT NULL DEFAULT 'local',\n"
                       "  title           TEXT NOT NULL DEFAULT '',\n"
                       "  model           TEXT NOT NULL DEFAULT '',\n"
                       "  archived        INTEGER NOT NULL DEFAULT 0,\n"
                       "  message_count   INTEGER NOT NULL DEFAULT 0,\n"
                       "  last_message_at TEXT NOT NULL,\n"
                       "  created         TEXT NOT NULL,\n"
                       "  updated         TEXT NOT NULL,\n"
                       "  rev             INTEGER NOT NULL DEFAULT 0\n"
                       ")"),
        QStringLiteral("CREATE INDEX idx_threads_list ON threads(archived, last_message_at DESC)"),
        QStringLiteral("CREATE INDEX idx_threads_updated ON threads(updated)"),
        QStringLiteral("CREATE TABLE messages (\n"
                       "  id         TEXT PRIMARY KEY,\n"
                       "  owner      TEXT NOT NULL DEFAULT 'local',\n"
                       "  thread_id  TEXT NOT NULL REFERENCES threads(id) ON DELETE CASCADE,\n"
                       "  parent     TEXT REFERENCES messages(id) ON DELETE CASCADE,\n"
                       "  role       TEXT NOT NULL,\n"
                       "  status     TEXT NOT NULL,\n"
                       "  text       TEXT NOT NULL DEFAULT '',\n"
                       "  model      TEXT NOT NULL DEFAULT '',\n"
                       "  error      TEXT NOT NULL DEFAULT '',\n"
                       "  sent_at    TEXT NOT NULL,\n"
                       "  created    TEXT NOT NULL,\n"
                       "  updated    TEXT NOT NULL,\n"
                       "  rev        INTEGER NOT NULL DEFAULT 0,\n"
                       "  tool_calls    TEXT NOT NULL DEFAULT '',\n"
                       "  tool_call_id  TEXT NOT NULL DEFAULT ''\n"
                       ")"),
        QStringLiteral("CREATE INDEX idx_messages_thread ON messages(thread_id, sent_at)"),
        QStringLiteral("CREATE INDEX idx_messages_updated ON messages(updated)"),
    };

    for (const QString &statement : statements) {
        if (!exec(statement))
            return false;
    }
    return true;
}

bool ChatStore::migrateToV2()
{
    // Existing databases predate the tool columns. PRAGMA table_info tells us
    // which columns are missing so the migration is safe to run more than once
    // and is a no-op on a database created by ensureSchema().
    QStringList columns;
    {
        QSqlQuery query(m_db);
        if (!query.exec(QStringLiteral("PRAGMA table_info(messages)"))) {
            setError(query.lastError().text());
            return false;
        }
        while (query.next())
            columns.append(query.value(1).toString());
    }

    const QVector<QPair<QString, QString>> wanted{
        {QStringLiteral("tool_calls"), QStringLiteral("TEXT NOT NULL DEFAULT ''")},
        {QStringLiteral("tool_call_id"), QStringLiteral("TEXT NOT NULL DEFAULT ''")},
    };

    for (const auto &column : wanted) {
        if (columns.contains(column.first))
            continue;
        if (!exec(QStringLiteral("ALTER TABLE messages ADD COLUMN %1 %2")
                      .arg(column.first, column.second))) {
            return false;
        }
    }

    return true;
}

bool ChatStore::open(const QString &databasePath, QString *error)
{
    m_lastError.clear();
    m_databasePath = databasePath;

    const auto fail = [this, error](const QString &message) {
        setError(message);
        if (error)
            *error = message;
        return false;
    };

    if (!m_db.isValid())
        return fail(QStringLiteral("SQLite driver is not available"));

    const QString parentDir = QFileInfo(databasePath).absolutePath();
    if (!QDir().mkpath(parentDir))
        return fail(QStringLiteral("Cannot create directory: %1").arg(parentDir));

    m_db.setDatabaseName(databasePath);
    if (!m_db.open())
        return fail(QStringLiteral("Cannot open database: %1").arg(m_db.lastError().text()));

    const QStringList pragmas{
        QStringLiteral("PRAGMA foreign_keys = ON"),
        QStringLiteral("PRAGMA journal_mode = WAL"),
        QStringLiteral("PRAGMA busy_timeout = 5000"),
    };
    for (const QString &pragma : pragmas) {
        if (!exec(pragma))
            return fail(m_lastError);
    }

    int userVersion = 0;
    {
        QSqlQuery query(m_db);
        if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next())
            return fail(QStringLiteral("Cannot read schema version: %1").arg(query.lastError().text()));
        userVersion = query.value(0).toInt();
    }

    if (userVersion < 1) {
        if (!ensureSchema())
            return fail(m_lastError);
    }

    if (userVersion < 2) {
        if (!migrateToV2())
            return fail(m_lastError);
        if (!exec(QStringLiteral("PRAGMA user_version = 2")))
            return fail(m_lastError);
    }

    return true;
}

bool ChatStore::isOpen() const
{
    return m_db.isValid() && m_db.isOpen();
}

QString ChatStore::lastError() const
{
    return m_lastError;
}

QString ChatStore::databasePath() const
{
    return m_databasePath;
}

QVector<ThreadRecord> ChatStore::listThreads(bool includeArchived) const
{
    QVector<ThreadRecord> result;

    QString sql = QStringLiteral("SELECT %1 FROM threads").arg(QLatin1String(kThreadColumns));
    if (!includeArchived)
        sql += QStringLiteral(" WHERE archived = 0");
    sql += QStringLiteral(" ORDER BY last_message_at DESC, id ASC");

    QSqlQuery query(m_db);
    if (!query.exec(sql)) {
        setError(query.lastError().text());
        return result;
    }
    while (query.next())
        result.append(threadFromQuery(query));
    return result;
}

std::optional<ThreadRecord> ChatStore::thread(const QString &id) const
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT %1 FROM threads WHERE id = :id")
                      .arg(QLatin1String(kThreadColumns)));
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return std::nullopt;
    }
    if (!query.next())
        return std::nullopt;
    return threadFromQuery(query);
}

QString ChatStore::createThread(const QString &model)
{
    const QString id = newId();
    const QString now = nowUtc();

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT INTO threads (id, owner, title, model, archived, message_count, "
        "last_message_at, created, updated, rev) "
        "VALUES (:id, 'local', '', :model, 0, 0, :now, :now, :now, 0)"));
    query.bindValue(QStringLiteral(":id"), id);
    query.bindValue(QStringLiteral(":model"), nonNull(model));
    query.bindValue(QStringLiteral(":now"), now);
    if (!query.exec()) {
        setError(query.lastError().text());
        return QString();
    }
    return id;
}

bool ChatStore::renameThread(const QString &id, const QString &title)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE threads SET title = :title, updated = :now, rev = rev + 1 WHERE id = :id"));
    query.bindValue(QStringLiteral(":title"), nonNull(title));
    query.bindValue(QStringLiteral(":now"), nowUtc());
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    return true;
}

bool ChatStore::setThreadModel(const QString &id, const QString &model)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE threads SET model = :model, updated = :now, rev = rev + 1 WHERE id = :id"));
    query.bindValue(QStringLiteral(":model"), nonNull(model));
    query.bindValue(QStringLiteral(":now"), nowUtc());
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    return true;
}

bool ChatStore::setThreadArchived(const QString &id, bool archived)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE threads SET archived = :archived, updated = :now, rev = rev + 1 WHERE id = :id"));
    query.bindValue(QStringLiteral(":archived"), archived ? 1 : 0);
    query.bindValue(QStringLiteral(":now"), nowUtc());
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    return true;
}

bool ChatStore::deleteThread(const QString &id)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM threads WHERE id = :id"));
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    return true;
}

bool ChatStore::touchThread(const QString &id)
{
    return updateThreadCounters(id);
}

QVector<MessageRecord> ChatStore::messages(const QString &threadId) const
{
    QVector<MessageRecord> result;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT %1 FROM messages WHERE thread_id = :thread "
                                 "ORDER BY sent_at ASC, rowid ASC")
                      .arg(QLatin1String(kMessageColumns)));
    query.bindValue(QStringLiteral(":thread"), threadId);
    if (!query.exec()) {
        setError(query.lastError().text());
        return result;
    }
    while (query.next())
        result.append(messageFromQuery(query));
    return result;
}

std::optional<MessageRecord> ChatStore::message(const QString &id) const
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT %1 FROM messages WHERE id = :id")
                      .arg(QLatin1String(kMessageColumns)));
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return std::nullopt;
    }
    if (!query.next())
        return std::nullopt;
    return messageFromQuery(query);
}

QString ChatStore::createMessage(const QString &threadId, const QString &role,
                                 const QString &status, const QString &text,
                                 const QString &model, const QString &parentId,
                                 const QString &toolCalls, const QString &toolCallId)
{
    const QString id = newId();
    const QString now = nowUtc();

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT INTO messages (id, owner, thread_id, parent, role, status, text, model, "
        "error, sent_at, created, updated, rev, tool_calls, tool_call_id) "
        "VALUES (:id, 'local', :thread, :parent, :role, :status, :text, :model, '', "
        ":now, :now, :now, 0, :tool_calls, :tool_call_id)"));
    query.bindValue(QStringLiteral(":id"), id);
    query.bindValue(QStringLiteral(":thread"), threadId);
    query.bindValue(QStringLiteral(":parent"),
                    parentId.isEmpty() ? QVariant(QMetaType(QMetaType::QString))
                                       : QVariant(parentId));
    query.bindValue(QStringLiteral(":role"), nonNull(role));
    query.bindValue(QStringLiteral(":status"), nonNull(status));
    query.bindValue(QStringLiteral(":text"), nonNull(text));
    query.bindValue(QStringLiteral(":model"), nonNull(model));
    query.bindValue(QStringLiteral(":tool_calls"), nonNull(toolCalls));
    query.bindValue(QStringLiteral(":tool_call_id"), nonNull(toolCallId));
    query.bindValue(QStringLiteral(":now"), now);
    if (!query.exec()) {
        setError(query.lastError().text());
        return QString();
    }
    if (!updateThreadCounters(threadId))
        return QString();
    return id;
}

bool ChatStore::messageThreadId(const QString &id, QString *threadId) const
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT thread_id FROM messages WHERE id = :id"));
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    if (!query.next()) {
        setError(QStringLiteral("Message not found: %1").arg(id));
        return false;
    }
    *threadId = query.value(0).toString();
    return true;
}

bool ChatStore::updateMessageText(const QString &id, const QString &text)
{
    QString threadId;
    if (!messageThreadId(id, &threadId))
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE messages SET text = :text, updated = :now, rev = rev + 1 WHERE id = :id"));
    query.bindValue(QStringLiteral(":text"), nonNull(text));
    query.bindValue(QStringLiteral(":now"), nowUtc());
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    return updateThreadCounters(threadId);
}

bool ChatStore::setMessageToolCalls(const QString &id, const QString &toolCalls)
{
    QString threadId;
    if (!messageThreadId(id, &threadId))
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE messages SET tool_calls = :tool_calls, updated = :now, rev = rev + 1 "
        "WHERE id = :id"));
    query.bindValue(QStringLiteral(":tool_calls"), nonNull(toolCalls));
    query.bindValue(QStringLiteral(":now"), nowUtc());
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    return updateThreadCounters(threadId);
}

bool ChatStore::setMessageStatus(const QString &id, const QString &status,
                                 const QString &error)
{
    QString threadId;
    if (!messageThreadId(id, &threadId))
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE messages SET status = :status, error = :error, updated = :now, "
        "rev = rev + 1 WHERE id = :id"));
    query.bindValue(QStringLiteral(":status"), nonNull(status));
    query.bindValue(QStringLiteral(":error"), nonNull(error));
    query.bindValue(QStringLiteral(":now"), nowUtc());
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    return updateThreadCounters(threadId);
}

bool ChatStore::deleteMessage(const QString &id)
{
    QString threadId;
    if (!messageThreadId(id, &threadId))
        return false;

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM messages WHERE id = :id"));
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    return updateThreadCounters(threadId);
}

bool ChatStore::updateThreadCounters(const QString &threadId)
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE threads SET "
        "message_count = (SELECT COUNT(*) FROM messages WHERE thread_id = :id), "
        "last_message_at = COALESCE((SELECT MAX(sent_at) FROM messages WHERE thread_id = :id), "
        "last_message_at), "
        "updated = :now, "
        "rev = rev + 1 "
        "WHERE id = :id"));
    query.bindValue(QStringLiteral(":id"), threadId);
    query.bindValue(QStringLiteral(":now"), nowUtc());
    if (!query.exec()) {
        setError(query.lastError().text());
        return false;
    }
    return true;
}
