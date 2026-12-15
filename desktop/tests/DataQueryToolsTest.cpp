#include "CsvQueryTool.h"
#include "JsonQueryTool.h"
#include "SqliteQueryTool.h"
#include "Tool.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStringList>
#include <QTemporaryDir>
#include <QtTest>

#include <initializer_list>
#include <utility>

namespace {

ToolResult runTool(Tool &tool, const QJsonObject &arguments)
{
    int calls = 0;
    ToolResult result;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

QJsonObject args(std::initializer_list<std::pair<const char *, QJsonValue>> values)
{
    QJsonObject object;
    for (const auto &entry : values)
        object.insert(QString::fromUtf8(entry.first), entry.second);
    return object;
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(data) == data.size();
}

QByteArray fileHash(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

QString makeFixtureDatabase(const QString &filePath)
{
    static int counter = 0;
    const QString name = QStringLiteral("fixture_%1").arg(++counter);
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(filePath);
        if (!db.open())
            return QString();
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral(
                "CREATE TABLE people (id INTEGER PRIMARY KEY, name TEXT, note TEXT)"))
            || !q.exec(QStringLiteral("INSERT INTO people (id, name, note) VALUES "
                                      "(1, 'Ada', NULL), (2, 'Grace', 'navy'), "
                                      "(3, 'Alan', 'math')")))
            return QString();
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return filePath;
}

} // namespace

class DataQueryToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void metadata();
    void selectRows();
    void selectNullRendering();
    void maxRowsTruncation();
    void noRows();
    void pragmaAllowed();
    void trailingSemicolonAllowed();
    void writeStatementsRejected();
    void multiStatementRejected();
    void fileUnchangedAfterRejectedWrite();
    void missingFile();
    void notADatabase();
    void outsideRoot();
    void emptySql();
    void commentPrefixRejected();
    void maxRowsValidation();

    void jsonMetadata();
    void jsonWholeDocument();
    void jsonNestedSelection();
    void jsonFileInput();
    void jsonBothAndNeither();
    void jsonInvalidDocument();
    void jsonUnknownKey();
    void jsonIndexOutOfRange();
    void jsonWrongContainer();
    void jsonWhitespaceQueryRejected();
    void jsonMalformedQuery();
    void jsonScalarTypes();
    void jsonOutputTruncation();

    void csvMetadata();
    void csvQuotedFields();
    void csvColumnSelectionByName();
    void csvColumnSelectionByIndex();
    void csvFilterOperators();
    void csvSortAscDesc();
    void csvLimitTruncation();
    void csvNoMatches();
    void csvBothAndNeither();
    void csvBadFilter();
    void csvUnknownColumn();
    void csvColumnIndexOutOfRange();
    void csvBadDelimiter();
    void csvHeaderOnly();
    void csvRecordFieldCountMismatch();
    void csvOutputTruncation();
};

void DataQueryToolsTest::metadata()
{
    SqliteQueryTool tool;
    QCOMPARE(tool.name(), QStringLiteral("sqlite_query"));
    QCOMPARE(tool.timeoutMs(), 10000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("path")));
    QVERIFY(required.contains(QStringLiteral("sql")));

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("path")));
    QVERIFY(properties.contains(QStringLiteral("sql")));
    QVERIFY(properties.contains(QStringLiteral("max_rows")));
}

void DataQueryToolsTest::selectRows()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    SqliteQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", path}, {"sql", "select id, name from people order by id"}}));

    QVERIFY(result.ok);
    QCOMPARE(result.output,
             QStringLiteral("id | name\n1 | Ada\n2 | Grace\n3 | Alan\n(3 rows)"));
}

void DataQueryToolsTest::selectNullRendering()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    SqliteQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", path}, {"sql", "select name, note from people where id = 1"}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("Ada | NULL")));
    QVERIFY(result.output.endsWith(QStringLiteral("(1 row)")));
}

void DataQueryToolsTest::maxRowsTruncation()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    SqliteQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", path}, {"sql", "select id from people order by id"},
                    {"max_rows", 2}}));

    QVERIFY(result.ok);
    const QStringList lines = result.output.split(QLatin1Char('\n'));
    QCOMPARE(lines.last(), QStringLiteral("(showing first 2 of 3 rows)"));
}

void DataQueryToolsTest::noRows()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    SqliteQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", path}, {"sql", "select id from people where id > 99"}}));

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("(query returned no rows)"));
}

void DataQueryToolsTest::pragmaAllowed()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    SqliteQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", path}, {"sql", "pragma table_info(people)"}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("name")));
}

void DataQueryToolsTest::trailingSemicolonAllowed()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    SqliteQueryTool tool;
    const ToolResult result = runTool(tool, args({{"path", path}, {"sql", "select 1;"}}));

    QVERIFY(result.ok);
}

void DataQueryToolsTest::writeStatementsRejected()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    SqliteQueryTool tool;
    const QStringList statements{
        QStringLiteral("insert into people (id, name) values (4, 'X')"),
        QStringLiteral("update people set name = 'X'"),
        QStringLiteral("delete from people"),
        QStringLiteral("drop table people"),
        QStringLiteral("create table t (a)"),
        QStringLiteral("alter table people add column z"),
        QStringLiteral("replace into people (id, name) values (9, 'X')"),
    };

    for (const QString &statement : statements) {
        const ToolResult result = runTool(tool, args({{"path", path}, {"sql", statement}}));
        QVERIFY2(!result.ok, qPrintable(statement));
        QVERIFY2(result.error.contains(
                     QStringLiteral("only SELECT, WITH, EXPLAIN and PRAGMA")),
                 qPrintable(statement + QStringLiteral(": ") + result.error));
    }
}

void DataQueryToolsTest::multiStatementRejected()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    SqliteQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", path}, {"sql", "select 1; delete from people"}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("only one statement is allowed")));
}

void DataQueryToolsTest::fileUnchangedAfterRejectedWrite()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    const QByteArray before = fileHash(path);

    SqliteQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", path}, {"sql", "delete from people"}}));
    QVERIFY(!result.ok);

    QCOMPARE(fileHash(path), before);
}

void DataQueryToolsTest::missingFile()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());

    SqliteQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", dir.path() + QStringLiteral("/missing.db")}, {"sql", "select 1"}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("cannot open")));
}

void DataQueryToolsTest::notADatabase()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());

    const QString path = dir.path() + QStringLiteral("/notadb.db");
    QVERIFY(writeFile(path, QByteArray("this is not sqlite")));

    SqliteQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", path}, {"sql", "select name from sqlite_master"}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("cannot open"))
            || result.error.contains(QStringLiteral("query failed")));
}

void DataQueryToolsTest::outsideRoot()
{
    SqliteQueryTool tool;
    for (const QString &path : {QStringLiteral("/etc/passwd"),
                                QStringLiteral("../../etc/passwd")}) {
        const ToolResult result = runTool(tool, args({{"path", path}, {"sql", "select 1"}}));
        QVERIFY2(!result.ok, qPrintable(path));
    }
}

void DataQueryToolsTest::emptySql()
{
    SqliteQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", "/tmp/whatever.db"}, {"sql", "   "}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("sql is required")));
}

void DataQueryToolsTest::commentPrefixRejected()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = makeFixtureDatabase(dir.path() + QStringLiteral("/data.db"));
    QVERIFY(!path.isEmpty());

    SqliteQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", path}, {"sql", "-- hi\nselect 1"}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("only SELECT, WITH, EXPLAIN and PRAGMA")));
}

void DataQueryToolsTest::maxRowsValidation()
{
    SqliteQueryTool tool;
    for (double maxRows : {0.0, 1001.0, 1.5}) {
        const ToolResult result =
            runTool(tool, args({{"path", "/tmp/whatever.db"},
                                {"sql", "select 1"},
                                {"max_rows", maxRows}}));
        QVERIFY2(!result.ok, qPrintable(QString::number(maxRows)));
        QVERIFY(result.error.contains(
            QStringLiteral("max_rows must be an integer between 1 and 1000")));
    }
}

void DataQueryToolsTest::jsonMetadata()
{
    JsonQueryTool tool;
    QCOMPARE(tool.name(), QStringLiteral("json_query"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject properties =
        tool.parameterSchema().value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("json")));
    QVERIFY(properties.contains(QStringLiteral("path")));
    QVERIFY(properties.contains(QStringLiteral("query")));
}

void DataQueryToolsTest::jsonWholeDocument()
{
    JsonQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"json", "{\"b\": 1, \"a\": [true, null]}"}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("\"b\": 1")));
    QVERIFY(result.output.contains(QStringLiteral("\"a\"")));
}

void DataQueryToolsTest::jsonNestedSelection()
{
    const QString json =
        QStringLiteral("{\"results\": [{\"title\": \"first\"}, "
                       "{\"title\": \"second\"}]}");
    JsonQueryTool tool;

    const ToolResult first =
        runTool(tool, args({{"json", json}, {"query", "results[0].title"}}));
    QVERIFY(first.ok);
    QCOMPARE(first.output, QStringLiteral("\"first\""));

    const ToolResult second =
        runTool(tool, args({{"json", json}, {"query", "results[1]"}}));
    QVERIFY(second.ok);
    QVERIFY(second.output.contains(QStringLiteral("\"title\": \"second\"")));
}

void DataQueryToolsTest::jsonFileInput()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-dataquery-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = dir.path() + QStringLiteral("/data.json");
    QVERIFY(writeFile(
        path, QByteArray("{\"data\": [{\"name\": \"one\"}, {\"name\": \"two\"}]}")));

    JsonQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", path}, {"query", "data[1].name"}}));

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("\"two\""));
}

void DataQueryToolsTest::jsonBothAndNeither()
{
    JsonQueryTool tool;
    const QList<QJsonObject> cases{
        args({{"json", "{}"}, {"path", "/tmp/x.json"}}),
        args({}),
    };
    for (const QJsonObject &object : cases) {
        const ToolResult result = runTool(tool, object);
        QVERIFY(!result.ok);
        QCOMPARE(result.error, QStringLiteral("provide exactly one of json or path"));
    }
}

void DataQueryToolsTest::jsonInvalidDocument()
{
    JsonQueryTool tool;
    const ToolResult result = runTool(tool, args({{"json", "{\"a\": "}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("invalid JSON:")));
    QVERIFY(result.error.contains(QStringLiteral("at offset")));
}

void DataQueryToolsTest::jsonUnknownKey()
{
    JsonQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"json", "{\"a\": 1}"}, {"query", "b"}}));

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("no key \"b\" in $"));
}

void DataQueryToolsTest::jsonIndexOutOfRange()
{
    JsonQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"json", "{\"a\": [1, 2]}"}, {"query", "a[5]"}}));

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("index 5 out of range at $.a"));
}

void DataQueryToolsTest::jsonWrongContainer()
{
    JsonQueryTool tool;
    const ToolResult keyOnArray =
        runTool(tool, args({{"json", "{\"a\": [1, 2]}"}, {"query", "a.b"}}));
    QVERIFY(!keyOnArray.ok);
    QCOMPARE(keyOnArray.error, QStringLiteral("$.a is not an object"));

    const ToolResult indexOnObject =
        runTool(tool, args({{"json", "{\"a\": {\"b\": 1}}"}, {"query", "a[0]"}}));
    QVERIFY(!indexOnObject.ok);
    QCOMPARE(indexOnObject.error, QStringLiteral("$.a is not an array"));
}

void DataQueryToolsTest::jsonWhitespaceQueryRejected()
{
    JsonQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"json", "{\"a\": {\"b\": 1}}"}, {"query", "a . b"}}));

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("query must not contain whitespace"));
}

void DataQueryToolsTest::jsonMalformedQuery()
{
    JsonQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"json", "{\"a\": 1}"}, {"query", "a["}}));

    QVERIFY(!result.ok);
    QCOMPARE(result.error,
             QStringLiteral("invalid query \"a[\"; use dotted keys and [n] indices"));
}

void DataQueryToolsTest::jsonScalarTypes()
{
    const QString json =
        QStringLiteral("{\"n\": 42, \"s\": \"hi\", \"t\": true, \"z\": null}");
    JsonQueryTool tool;

    QCOMPARE(runTool(tool, args({{"json", json}, {"query", "n"}})).output,
             QStringLiteral("42"));
    QCOMPARE(runTool(tool, args({{"json", json}, {"query", "s"}})).output,
             QStringLiteral("\"hi\""));
    QCOMPARE(runTool(tool, args({{"json", json}, {"query", "t"}})).output,
             QStringLiteral("true"));
    QCOMPARE(runTool(tool, args({{"json", json}, {"query", "z"}})).output,
             QStringLiteral("null"));
}

void DataQueryToolsTest::jsonOutputTruncation()
{
    QJsonArray array;
    for (int i = 0; i < 5000; ++i)
        array.append(QStringLiteral("item-%1-padding-padding-padding").arg(i));
    const QString json =
        QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));

    JsonQueryTool tool;
    const ToolResult result = runTool(tool, args({{"json", json}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.endsWith(QStringLiteral("[truncated at 50 KiB]")));
}

void DataQueryToolsTest::csvMetadata()
{
    CsvQueryTool tool;
    QCOMPARE(tool.name(), QStringLiteral("csv_query"));
    QCOMPARE(tool.timeoutMs(), 10000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject properties =
        tool.parameterSchema().value(QStringLiteral("properties")).toObject();
    for (const char *name : {"path", "text", "delimiter", "columns", "filter", "sort",
                             "limit"}) {
        QVERIFY2(properties.contains(QString::fromUtf8(name)), name);
    }
}

void DataQueryToolsTest::csvQuotedFields()
{
    const QString text = QStringLiteral("name,note\n"
                                        "\"a,b\",\"he said \"\"hi\"\"\"\n"
                                        "\"x\ny\",z\n");
    CsvQueryTool tool;
    const ToolResult result = runTool(tool, args({{"text", text}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("a,b | \"he said \"\"hi\"\"\"")));
    QVERIFY(result.output.contains(QStringLiteral("\"x\ny\" | z")));
    QVERIFY(result.output.endsWith(QStringLiteral("(showing 2 of 2 rows)")));
}

void DataQueryToolsTest::csvColumnSelectionByName()
{
    const QString text =
        QStringLiteral("name,age,city\nAda,36,London\nGrace,85,NYC\n");
    CsvQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"text", text},
                    {"columns", QJsonArray{QStringLiteral("city"), QStringLiteral("name")}}}));

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("city | name\nLondon | Ada\nNYC | Grace\n"
                                           "(showing 2 of 2 rows)"));
}

void DataQueryToolsTest::csvColumnSelectionByIndex()
{
    const QString text =
        QStringLiteral("name,age,city\nAda,36,London\nGrace,85,NYC\n");
    CsvQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"text", text},
                    {"columns", QJsonArray{QStringLiteral("2"), QStringLiteral("1")}}}));

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("age | name\n36 | Ada\n85 | Grace\n"
                                           "(showing 2 of 2 rows)"));
}

void DataQueryToolsTest::csvFilterOperators()
{
    const QString text =
        QStringLiteral("name,score\nAda,10\nGrace,20\nAlan,30\n");
    CsvQueryTool tool;

    struct Case {
        const char *filter;
        const char *expected;
    };
    const Case cases[] = {
        {"name = Grace", "Grace | 20"},
        {"name != Grace", "Ada | 10"},
        {"name ~ ^A", "Ada | 10"},
        {"score < 20", "Ada | 10"},
        {"score <= 20", "Grace | 20"},
        {"score > 20", "Alan | 30"},
        {"score >= 20", "Grace | 20"},
    };
    for (const Case &testCase : cases) {
        const ToolResult result =
            runTool(tool, args({{"text", text}, {"filter", testCase.filter}}));
        QVERIFY2(result.ok, testCase.filter);
        QVERIFY2(result.output.contains(QString::fromUtf8(testCase.expected)),
                 testCase.filter);
    }
}

void DataQueryToolsTest::csvSortAscDesc()
{
    const QString text =
        QStringLiteral("name,score\nAda,30\nGrace,10\nAlan,20\n");
    CsvQueryTool tool;

    const ToolResult numericAsc =
        runTool(tool, args({{"text", text}, {"sort", "score asc"}}));
    QVERIFY(numericAsc.ok);
    QCOMPARE(numericAsc.output,
             QStringLiteral("name | score\nGrace | 10\nAlan | 20\nAda | 30\n"
                            "(showing 3 of 3 rows)"));

    const ToolResult numericDesc =
        runTool(tool, args({{"text", text}, {"sort", "score desc"}}));
    QVERIFY(numericDesc.ok);
    QCOMPARE(numericDesc.output,
             QStringLiteral("name | score\nAda | 30\nAlan | 20\nGrace | 10\n"
                            "(showing 3 of 3 rows)"));

    const ToolResult textAsc =
        runTool(tool, args({{"text", text}, {"sort", "name"}}));
    QVERIFY(textAsc.ok);
    QCOMPARE(textAsc.output, QStringLiteral("name | score\nAda | 30\nAlan | 20\n"
                                            "Grace | 10\n(showing 3 of 3 rows)"));

    const ToolResult textDesc =
        runTool(tool, args({{"text", text}, {"sort", "name desc"}}));
    QVERIFY(textDesc.ok);
    QCOMPARE(textDesc.output, QStringLiteral("name | score\nGrace | 10\nAlan | 20\n"
                                             "Ada | 30\n(showing 3 of 3 rows)"));
}

void DataQueryToolsTest::csvLimitTruncation()
{
    const QString text = QStringLiteral("n\n1\n2\n3\n4\n5\n");
    CsvQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"text", text}, {"limit", 2}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.endsWith(QStringLiteral("(showing 2 of 5 rows)")));
}

void DataQueryToolsTest::csvNoMatches()
{
    const QString text = QStringLiteral("name,score\nAda,10\nGrace,20\n");
    CsvQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"text", text}, {"filter", "name = Nobody"}}));

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("no matching rows"));
}

void DataQueryToolsTest::csvBothAndNeither()
{
    CsvQueryTool tool;
    const QList<QJsonObject> cases{
        args({{"path", "/tmp/x.csv"}, {"text", "a\n1\n"}}),
        args({}),
    };
    for (const QJsonObject &object : cases) {
        const ToolResult result = runTool(tool, object);
        QVERIFY(!result.ok);
        QCOMPARE(result.error, QStringLiteral("provide exactly one of path or text"));
    }
}

void DataQueryToolsTest::csvBadFilter()
{
    const QString text = QStringLiteral("name,score\nAda,10\n");
    CsvQueryTool tool;
    for (const char *filter : {"name =", "name like Ada"}) {
        const ToolResult result =
            runTool(tool, args({{"text", text}, {"filter", filter}}));
        QVERIFY2(!result.ok, filter);
        QVERIFY2(result.error.startsWith(QStringLiteral("invalid filter \"")), filter);
        QVERIFY2(result.error.endsWith(QStringLiteral("expected column op value")), filter);
    }
}

void DataQueryToolsTest::csvUnknownColumn()
{
    const QString text = QStringLiteral("name,score\nAda,10\n");
    CsvQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"text", text}, {"columns", QJsonArray{QStringLiteral("nope")}}}));

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("unknown column \"nope\""));
}

void DataQueryToolsTest::csvColumnIndexOutOfRange()
{
    const QString text = QStringLiteral("name,score\nAda,10\n");
    CsvQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"text", text}, {"columns", QJsonArray{QStringLiteral("5")}}}));

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("column index 5 is out of range"));
}

void DataQueryToolsTest::csvBadDelimiter()
{
    const QString text = QStringLiteral("name,score\nAda,10\n");
    CsvQueryTool tool;

    const ToolResult tooLong =
        runTool(tool, args({{"text", text}, {"delimiter", ";;"}}));
    QVERIFY(!tooLong.ok);
    QCOMPARE(tooLong.error, QStringLiteral("delimiter must be exactly one character"));

    const ToolResult quote =
        runTool(tool, args({{"text", text}, {"delimiter", "\""}}));
    QVERIFY(!quote.ok);
    QCOMPARE(quote.error, QStringLiteral("delimiter must not be a quote or a newline"));
}

void DataQueryToolsTest::csvHeaderOnly()
{
    CsvQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"text", QStringLiteral("a,b\n")}}));

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("the input has no data rows"));
}

void DataQueryToolsTest::csvRecordFieldCountMismatch()
{
    const QString text = QStringLiteral("a,b\n1,2,3\n");
    CsvQueryTool tool;
    const ToolResult result = runTool(tool, args({{"text", text}}));

    QVERIFY(!result.ok);
    QCOMPARE(result.error,
             QStringLiteral("record 1 has 3 fields but the header has 2"));
}

void DataQueryToolsTest::csvOutputTruncation()
{
    QString text = QStringLiteral("a,b,c,d\n");
    const QString wide = QString(200, QLatin1Char('x'));
    for (int i = 0; i < 400; ++i)
        text += QStringLiteral("%1,%2,%3,%4\n").arg(wide, wide, wide, wide);

    CsvQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"text", text}, {"limit", 1000}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.endsWith(QStringLiteral("[truncated at 50 KiB]")));
}

QTEST_GUILESS_MAIN(DataQueryToolsTest)

#include "DataQueryToolsTest.moc"
