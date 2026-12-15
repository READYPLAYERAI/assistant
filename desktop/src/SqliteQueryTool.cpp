#include "SqliteQueryTool.h"

#include "FsPath.h"

#include <QJsonArray>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStringList>
#include <QVariant>

#include <cmath>

namespace {

constexpr int kDefaultMaxRows = 200;
constexpr int kMaxOutputBytes = 50 * 1024;

void appendRow(QStringList *lines, const QSqlRecord &record, const QSqlQuery &query)
{
    QStringList values;
    for (int i = 0; i < record.count(); ++i) {
        const QVariant value = query.value(i);
        values.append(value.isNull() ? QStringLiteral("NULL") : value.toString());
    }
    lines->append(values.join(QStringLiteral(" | ")));
}

QString renderRows(QSqlQuery &query, int maxRows)
{
    const QSqlRecord record = query.record();
    if (record.count() == 0)
        return QStringLiteral("(query returned no columns)");

    QStringList header;
    for (int i = 0; i < record.count(); ++i)
        header.append(record.fieldName(i));

    QStringList lines;
    lines.append(header.join(QStringLiteral(" | ")));

    int rows = 0;
    qint64 total = 0;
    bool truncated = false;
    while (query.next()) {
        if (rows >= maxRows) {
            truncated = true;
            total = rows;
            do {
                ++total;
            } while (query.next());
            break;
        }
        appendRow(&lines, record, query);
        ++rows;
    }

    if (rows == 0)
        return QStringLiteral("(query returned no rows)");

    if (truncated) {
        lines.append(
            QStringLiteral("(showing first %1 of %2 rows)").arg(maxRows).arg(total));
    } else if (rows == 1) {
        lines.append(QStringLiteral("(1 row)"));
    } else {
        lines.append(QStringLiteral("(%1 rows)").arg(rows));
    }

    QString result = lines.join(QLatin1Char('\n'));

    QByteArray bytes = result.toUtf8();
    if (bytes.size() > kMaxOutputBytes) {
        const QByteArray marker = QStringLiteral("\n[truncated at 50 KiB]").toUtf8();
        int limit = kMaxOutputBytes - marker.size();
        if (limit < 0)
            limit = 0;
        QByteArray cut = bytes.left(limit);
        while (!cut.isEmpty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80)
            cut.chop(1);
        result = QString::fromUtf8(cut) + QStringLiteral("\n[truncated at 50 KiB]");
    }

    return result;
}

} // namespace

QString SqliteQueryTool::name() const
{
    return QStringLiteral("sqlite_query");
}

QString SqliteQueryTool::description() const
{
    return QStringLiteral(
        "Run one read-only SQL query (SELECT, WITH, EXPLAIN or PRAGMA) against a SQLite "
        "database file and return the rows. Multiple statements and any writing statement "
        "are rejected. Paths must be inside $HOME or /tmp.");
}

QJsonObject SqliteQueryTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(
        QStringLiteral("path"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("SQLite database file. Absolute, ~-relative, or relative to "
                            "$HOME.")}});
    properties.insert(
        QStringLiteral("sql"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("One SELECT, WITH, EXPLAIN or PRAGMA statement.")}});
    properties.insert(
        QStringLiteral("max_rows"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("integer")},
            {QStringLiteral("minimum"), 1},
            {QStringLiteral("maximum"), 1000},
            {QStringLiteral("default"), kDefaultMaxRows},
            {QStringLiteral("description"),
             QStringLiteral("Maximum number of rows to return (1-1000, default 200).")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"),
                  QJsonArray{QStringLiteral("path"), QStringLiteral("sql")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int SqliteQueryTool::timeoutMs() const
{
    return 10000;
}

void SqliteQueryTool::run(const QJsonObject &arguments,
                          std::function<void(const ToolResult &)> done)
{
    const QString path = arguments.value(QStringLiteral("path")).toString();
    if (path.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("path is required")});
        return;
    }

    const QString sql = arguments.value(QStringLiteral("sql")).toString();
    if (sql.trimmed().isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("sql is required")});
        return;
    }

    int maxRows = kDefaultMaxRows;
    const QJsonValue maxRowsValue = arguments.value(QStringLiteral("max_rows"));
    if (!maxRowsValue.isUndefined()) {
        const double value = maxRowsValue.toDouble();
        if (!maxRowsValue.isDouble() || std::floor(value) != value || value < 1
            || value > 1000) {
            done(ToolResult{
                false, {},
                QStringLiteral("max_rows must be an integer between 1 and 1000")});
            return;
        }
        maxRows = static_cast<int>(value);
    }

    QString error;
    const QString abs = FsPath::resolve(path, &error);
    if (abs.isEmpty()) {
        done(ToolResult{false, {}, error});
        return;
    }

    QString statement = sql.trimmed();
    while (statement.endsWith(QLatin1Char(';')))
        statement.chop(1);
    statement = statement.trimmed();
    if (statement.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("sql is required")});
        return;
    }
    if (statement.contains(QLatin1Char(';'))) {
        done(ToolResult{false, {}, QStringLiteral("only one statement is allowed")});
        return;
    }

    int index = 0;
    while (index < statement.size() && statement.at(index).isLetter())
        ++index;
    const QString keyword = statement.left(index).toUpper();
    if (keyword != QStringLiteral("SELECT") && keyword != QStringLiteral("WITH")
        && keyword != QStringLiteral("EXPLAIN") && keyword != QStringLiteral("PRAGMA")) {
        done(ToolResult{false, {},
                        QStringLiteral("only SELECT, WITH, EXPLAIN and PRAGMA statements "
                                       "are allowed")});
        return;
    }

    const QString display = FsPath::displayPath(abs);
    const QString connectionName = QStringLiteral("sqlite_query_%1").arg(++m_counter);
    QString failure;
    QString output;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        db.setDatabaseName(abs);
        if (!db.open()) {
            failure =
                QStringLiteral("cannot open %1: %2").arg(display, db.lastError().text());
        } else {
            {
                QSqlQuery guard(db);
                guard.exec(QStringLiteral("PRAGMA query_only = ON"));
            }
            QSqlQuery query(db);
            if (!query.exec(statement)) {
                failure = QStringLiteral("query failed: %1").arg(query.lastError().text());
            } else {
                output = renderRows(query, maxRows);
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);

    if (!failure.isEmpty()) {
        done(ToolResult{false, {}, failure});
        return;
    }
    done(ToolResult{true, output, {}});
}

void SqliteQueryTool::cancel()
{
}
