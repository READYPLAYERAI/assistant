#include "ChatStore.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

namespace {

QString uniqueConnectionName()
{
    static int counter = 0;
    return QStringLiteral("test_chatstore_%1").arg(++counter);
}

QString databasePath(const QTemporaryDir &dir)
{
    return dir.path() + QStringLiteral("/assistant.db");
}

bool isLowerAlnum(const QString &value)
{
    for (const QChar c : value) {
        const bool lower = c >= QLatin1Char('a') && c <= QLatin1Char('z');
        const bool digit = c >= QLatin1Char('0') && c <= QLatin1Char('9');
        if (!lower && !digit)
            return false;
    }
    return true;
}

} // namespace

class ChatStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void schemaCreationAndReopen();
    void createThreadIdAndRev();
    void listThreadsNewestFirst();
    void archiveAndUnarchive();
    void renameThreadPersistsTitleAndBumpsRev();
    void messagesOrderAndParent();
    void messagesSameMillisecondInsertionOrder();
    void updateMessageTextPersistsAndCounters();
    void deleteThreadCascades();
    void hardDeleteLeavesNoRow();
    void listThreadsPreviewIsLatestMessage();
    void toolColumnsRoundTrip();
    void setMessageToolCallsPersists();
    void previewSkipsToolMessages();
    void migratesLegacySchema();
};

void ChatStoreTest::schemaCreationAndReopen()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = databasePath(dir);

    QString threadId;
    {
        ChatStore store(uniqueConnectionName());
        QVERIFY2(store.open(path), qPrintable(store.lastError()));
        threadId = store.createThread(QStringLiteral("model-a"));
        QVERIFY(!threadId.isEmpty());
    }

    {
        ChatStore store(uniqueConnectionName());
        QVERIFY2(store.open(path), qPrintable(store.lastError()));
        const std::optional<ThreadRecord> record = store.thread(threadId);
        QVERIFY(record.has_value());
        QCOMPARE(record->id, threadId);
        QCOMPARE(record->model, QStringLiteral("model-a"));
        QVERIFY(!record->archived);
        QCOMPARE(record->rev, 0);
        QCOMPARE(record->messageCount, 0);
    }
}

void ChatStoreTest::createThreadIdAndRev()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString id = store.createThread(QStringLiteral("model-a"));
    QCOMPARE(id.size(), 15);
    QVERIFY(isLowerAlnum(id));

    const std::optional<ThreadRecord> record = store.thread(id);
    QVERIFY(record.has_value());
    QCOMPARE(record->rev, 0);
}

void ChatStoreTest::listThreadsNewestFirst()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString first = store.createThread(QStringLiteral("model-a"));
    const QString second = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());

    QThread::msleep(10);
    QVERIFY(!store.createMessage(first, QStringLiteral("user"), QStringLiteral("complete"),
                                 QStringLiteral("first"), QStringLiteral("model-a"))
                 .isEmpty());
    QThread::msleep(10);
    QVERIFY(!store.createMessage(second, QStringLiteral("user"), QStringLiteral("complete"),
                                 QStringLiteral("second"), QStringLiteral("model-a"))
                 .isEmpty());

    const QVector<ThreadRecord> threads = store.listThreads(false);
    QCOMPARE(threads.size(), 2);
    QCOMPARE(threads.at(0).id, second);
    QCOMPARE(threads.at(1).id, first);
}

void ChatStoreTest::archiveAndUnarchive()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString id = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!id.isEmpty());

    QVERIFY(store.setThreadArchived(id, true));
    QCOMPARE(store.listThreads(false).size(), 0);
    const QVector<ThreadRecord> all = store.listThreads(true);
    QCOMPARE(all.size(), 1);
    QVERIFY(all.at(0).archived);

    QVERIFY(store.setThreadArchived(id, false));
    QCOMPARE(store.listThreads(false).size(), 1);
}

void ChatStoreTest::renameThreadPersistsTitleAndBumpsRev()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString id = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!id.isEmpty());
    const int revBefore = store.thread(id)->rev;

    QVERIFY(store.renameThread(id, QStringLiteral("Renamed chat")));

    const std::optional<ThreadRecord> record = store.thread(id);
    QVERIFY(record.has_value());
    QCOMPARE(record->title, QStringLiteral("Renamed chat"));
    QCOMPARE(record->rev, revBefore + 1);
}

void ChatStoreTest::messagesOrderAndParent()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString threadId = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!threadId.isEmpty());

    const QString user = store.createMessage(threadId, QStringLiteral("user"),
                                             QStringLiteral("complete"), QStringLiteral("hello"),
                                             QStringLiteral("model-a"));
    QVERIFY(!user.isEmpty());
    QThread::msleep(10);
    const QString assistant = store.createMessage(
        threadId, QStringLiteral("assistant"), QStringLiteral("complete"), QStringLiteral("hi"),
        QStringLiteral("model-a"), user);
    QVERIFY(!assistant.isEmpty());

    const QVector<MessageRecord> records = store.messages(threadId);
    QCOMPARE(records.size(), 2);
    QCOMPARE(records.at(0).id, user);
    QCOMPARE(records.at(1).id, assistant);
    QVERIFY(records.at(0).parentId.isEmpty());
    QCOMPARE(records.at(1).parentId, user);
    QCOMPARE(records.at(0).role, QStringLiteral("user"));
    QCOMPARE(records.at(1).role, QStringLiteral("assistant"));
}

void ChatStoreTest::messagesSameMillisecondInsertionOrder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    for (int i = 0; i < 20; ++i) {
        const QString threadId = store.createThread(QStringLiteral("model-a"));
        QVERIFY(!threadId.isEmpty());

        const QString user = store.createMessage(threadId, QStringLiteral("user"),
                                                 QStringLiteral("complete"), QStringLiteral("q"),
                                                 QStringLiteral("model-a"));
        QVERIFY(!user.isEmpty());
        const QString assistant = store.createMessage(
            threadId, QStringLiteral("assistant"), QStringLiteral("pending"),
            QStringLiteral("a"), QStringLiteral("model-a"), user);
        QVERIFY(!assistant.isEmpty());

        const QVector<MessageRecord> records = store.messages(threadId);
        QCOMPARE(records.size(), 2);
        QCOMPARE(records.at(0).role, QStringLiteral("user"));
        QCOMPARE(records.at(0).text, QStringLiteral("q"));
        QCOMPARE(records.at(1).role, QStringLiteral("assistant"));
        QCOMPARE(records.at(0).id, records.at(1).parentId);
    }
}

void ChatStoreTest::updateMessageTextPersistsAndCounters()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString threadId = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!threadId.isEmpty());
    const QString messageId = store.createMessage(
        threadId, QStringLiteral("user"), QStringLiteral("complete"), QStringLiteral("hello"),
        QStringLiteral("model-a"));
    QVERIFY(!messageId.isEmpty());

    const int revBefore = store.message(messageId)->rev;
    QVERIFY(store.updateMessageText(messageId, QStringLiteral("hello world")));

    const std::optional<MessageRecord> record = store.message(messageId);
    QVERIFY(record.has_value());
    QCOMPARE(record->text, QStringLiteral("hello world"));
    QCOMPARE(record->rev, revBefore + 1);

    const std::optional<ThreadRecord> threadRecord = store.thread(threadId);
    QVERIFY(threadRecord.has_value());
    QCOMPARE(threadRecord->messageCount, 1);

    QVERIFY(!store.createMessage(threadId, QStringLiteral("assistant"),
                                 QStringLiteral("pending"), QString(), QStringLiteral("model-a"),
                                 messageId)
                 .isEmpty());
    QCOMPARE(store.thread(threadId)->messageCount, 2);
}

void ChatStoreTest::deleteThreadCascades()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString threadId = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!threadId.isEmpty());
    const QString first = store.createMessage(threadId, QStringLiteral("user"),
                                              QStringLiteral("complete"), QStringLiteral("one"),
                                              QStringLiteral("model-a"));
    const QString second = store.createMessage(threadId, QStringLiteral("assistant"),
                                               QStringLiteral("complete"), QStringLiteral("two"),
                                               QStringLiteral("model-a"), first);
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());

    QVERIFY(store.deleteThread(threadId));

    QVERIFY(!store.thread(threadId).has_value());
    QVERIFY(store.messages(threadId).isEmpty());
    QVERIFY(!store.message(first).has_value());
    QVERIFY(!store.message(second).has_value());
}

void ChatStoreTest::hardDeleteLeavesNoRow()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = databasePath(dir);
    const QString connectionName = uniqueConnectionName();

    QString threadId;
    {
        ChatStore store(uniqueConnectionName());
        QVERIFY2(store.open(path), qPrintable(store.lastError()));
        threadId = store.createThread(QStringLiteral("model-a"));
        QVERIFY(!threadId.isEmpty());
        QVERIFY(store.deleteThread(threadId));
    }

    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(path);
        QVERIFY(db.open());
        {
            QSqlQuery query(db);
            query.prepare(QStringLiteral("SELECT COUNT(*) FROM threads WHERE id = :id"));
            query.bindValue(QStringLiteral(":id"), threadId);
            QVERIFY(query.exec());
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), 0);
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
}

void ChatStoreTest::listThreadsPreviewIsLatestMessage()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString emptyThread = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!emptyThread.isEmpty());
    QVERIFY(store.thread(emptyThread)->preview.isEmpty());

    const QString secondThread = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!secondThread.isEmpty());

    const QString first = store.createMessage(secondThread, QStringLiteral("user"),
                                              QStringLiteral("complete"),
                                              QStringLiteral("first"), QStringLiteral("model-a"));
    QVERIFY(!first.isEmpty());
    QThread::msleep(10);
    const QString second = store.createMessage(secondThread, QStringLiteral("assistant"),
                                               QStringLiteral("complete"),
                                               QStringLiteral("second"),
                                               QStringLiteral("model-a"), first);
    QVERIFY(!second.isEmpty());

    QCOMPARE(store.thread(secondThread)->preview, QStringLiteral("second"));

    bool found = false;
    const QVector<ThreadRecord> threads = store.listThreads(false);
    for (const ThreadRecord &t : threads) {
        if (t.id == secondThread) {
            QCOMPARE(t.preview, QStringLiteral("second"));
            found = true;
        }
    }
    QVERIFY(found);
}

void ChatStoreTest::toolColumnsRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString threadId = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!threadId.isEmpty());

    const QString json = QStringLiteral(
        R"([{"id":"call_1","type":"function","function":{"name":"web_search","arguments":"{}"}}])");
    const QString id = store.createMessage(threadId, QStringLiteral("assistant"),
                                           QStringLiteral("complete"), QString(),
                                           QStringLiteral("model-a"), QString(), json, QString());
    QVERIFY(!id.isEmpty());

    const std::optional<MessageRecord> record = store.message(id);
    QVERIFY(record.has_value());
    QCOMPARE(record->toolCalls, json);
    QVERIFY(record->toolCallId.isEmpty());
}

void ChatStoreTest::setMessageToolCallsPersists()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString threadId = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!threadId.isEmpty());
    const QString id = store.createMessage(
        threadId, QStringLiteral("assistant"), QStringLiteral("complete"), QString(),
        QStringLiteral("model-a"));
    QVERIFY(!id.isEmpty());

    const int revBefore = store.message(id)->rev;
    const QString json = QStringLiteral(
        R"([{"id":"call_2","type":"function","function":{"name":"web_search","arguments":"{}"}}])");
    QVERIFY(store.setMessageToolCalls(id, json));

    const std::optional<MessageRecord> record = store.message(id);
    QVERIFY(record.has_value());
    QCOMPARE(record->toolCalls, json);
    QCOMPARE(record->rev, revBefore + 1);
}

void ChatStoreTest::previewSkipsToolMessages()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    ChatStore store(uniqueConnectionName());
    QVERIFY2(store.open(databasePath(dir)), qPrintable(store.lastError()));

    const QString threadId = store.createThread(QStringLiteral("model-a"));
    QVERIFY(!threadId.isEmpty());

    const QString user = store.createMessage(
        threadId, QStringLiteral("user"), QStringLiteral("complete"), QStringLiteral("hello"),
        QStringLiteral("model-a"));
    QVERIFY(!user.isEmpty());
    QThread::msleep(10);
    const QString assistant = store.createMessage(threadId, QStringLiteral("assistant"),
                                                  QStringLiteral("complete"), QString(),
                                                  QStringLiteral("model-a"), user);
    QVERIFY(!assistant.isEmpty());
    QThread::msleep(10);
    const QString tool = store.createMessage(threadId, QStringLiteral("tool"),
                                             QStringLiteral("complete"),
                                             QStringLiteral("--- Result 1 ---"),
                                             QStringLiteral("model-a"), assistant, QString(),
                                             QStringLiteral("call_1"));
    QVERIFY(!tool.isEmpty());

    QCOMPARE(store.thread(threadId)->preview, QStringLiteral("hello"));

    bool found = false;
    const QVector<ThreadRecord> threads = store.listThreads(false);
    for (const ThreadRecord &t : threads) {
        if (t.id == threadId) {
            QCOMPARE(t.preview, QStringLiteral("hello"));
            found = true;
        }
    }
    QVERIFY(found);
}

void ChatStoreTest::migratesLegacySchema()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = databasePath(dir);

    const QString legacyConnection = uniqueConnectionName();
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), legacyConnection);
        db.setDatabaseName(path);
        QVERIFY(db.open());
        {
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral(
                "CREATE TABLE threads ("
                "id TEXT PRIMARY KEY, owner TEXT NOT NULL DEFAULT 'local', "
                "title TEXT NOT NULL DEFAULT '', model TEXT NOT NULL DEFAULT '', "
                "archived INTEGER NOT NULL DEFAULT 0, message_count INTEGER NOT NULL DEFAULT 0, "
                "last_message_at TEXT NOT NULL, created TEXT NOT NULL, updated TEXT NOT NULL, "
                "rev INTEGER NOT NULL DEFAULT 0)")));
            QVERIFY(query.exec(QStringLiteral(
                "CREATE TABLE messages ("
                "id TEXT PRIMARY KEY, owner TEXT NOT NULL DEFAULT 'local', "
                "thread_id TEXT NOT NULL, parent TEXT, role TEXT NOT NULL, status TEXT NOT NULL, "
                "text TEXT NOT NULL DEFAULT '', model TEXT NOT NULL DEFAULT '', "
                "error TEXT NOT NULL DEFAULT '', sent_at TEXT NOT NULL, created TEXT NOT NULL, "
                "updated TEXT NOT NULL, rev INTEGER NOT NULL DEFAULT 0)")));
            QVERIFY(query.exec(QStringLiteral(
                "INSERT INTO threads (id, last_message_at, created, updated) "
                "VALUES ('legacy-thread', '2020-01-01 00:00:00.000Z', "
                "'2020-01-01 00:00:00.000Z', '2020-01-01 00:00:00.000Z')")));
            QVERIFY(query.exec(QStringLiteral(
                "INSERT INTO messages (id, thread_id, role, status, text, sent_at, created, updated) "
                "VALUES ('legacy-message', 'legacy-thread', 'user', 'complete', 'old text', "
                "'2020-01-01 00:00:00.000Z', '2020-01-01 00:00:00.000Z', "
                "'2020-01-01 00:00:00.000Z')")));
            QVERIFY(query.exec(QStringLiteral("PRAGMA user_version = 1")));
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(legacyConnection);

    {
        ChatStore store(uniqueConnectionName());
        QVERIFY2(store.open(path), qPrintable(store.lastError()));

        const std::optional<MessageRecord> legacy = store.message(QStringLiteral("legacy-message"));
        QVERIFY(legacy.has_value());
        QCOMPARE(legacy->text, QStringLiteral("old text"));
        QVERIFY(legacy->toolCalls.isEmpty());
        QVERIFY(legacy->toolCallId.isEmpty());

        const QString json = QStringLiteral(
            R"([{"id":"call_3","type":"function","function":{"name":"web_search","arguments":"{}"}}])");
        const QString id = store.createMessage(
            QStringLiteral("legacy-thread"), QStringLiteral("assistant"),
            QStringLiteral("complete"), QString(), QStringLiteral("model-a"), QString(), json,
            QStringLiteral("call_3"));
        QVERIFY(!id.isEmpty());
        const std::optional<MessageRecord> record = store.message(id);
        QVERIFY(record.has_value());
        QCOMPARE(record->toolCalls, json);
        QCOMPARE(record->toolCallId, QStringLiteral("call_3"));
    }

    {
        ChatStore store(uniqueConnectionName());
        QVERIFY2(store.open(path), qPrintable(store.lastError()));
    }
}

QTEST_GUILESS_MAIN(ChatStoreTest)

#include "ChatStoreTest.moc"
