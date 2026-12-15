#include "CsvQueryTool.h"

#include "FsPath.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonValue>
#include <QList>
#include <QRegularExpression>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr qint64 kMaxFileSize = 5 * 1024 * 1024;
constexpr qint64 kMaxBinaryProbe = 8192;
constexpr int kMaxOutputBytes = 50 * 1024;
constexpr int kMaxDataRows = 100000;
constexpr int kDefaultLimit = 50;
constexpr int kMaxLimit = 1000;

QList<QStringList> parseCsv(const QString &text, QChar delimiter)
{
    QList<QStringList> records;
    QStringList fields;
    QString field;
    bool inQuotes = false;
    bool fieldStarted = false;

    const int n = text.size();
    int i = 0;
    while (i < n) {
        const QChar c = text.at(i);
        if (inQuotes) {
            if (c == QLatin1Char('"')) {
                if (i + 1 < n && text.at(i + 1) == QLatin1Char('"')) {
                    field.append(QLatin1Char('"'));
                    i += 2;
                    continue;
                }
                inQuotes = false;
                ++i;
                continue;
            }
            field.append(c);
            ++i;
            continue;
        }

        if (c == QLatin1Char('"') && !fieldStarted) {
            inQuotes = true;
            fieldStarted = true;
            ++i;
            continue;
        }
        if (c == delimiter) {
            fields.append(field);
            field.clear();
            fieldStarted = false;
            ++i;
            continue;
        }
        if (c == QLatin1Char('\n') || c == QLatin1Char('\r')) {
            fields.append(field);
            field.clear();
            fieldStarted = false;
            records.append(fields);
            fields.clear();
            if (c == QLatin1Char('\r') && i + 1 < n && text.at(i + 1) == QLatin1Char('\n'))
                i += 2;
            else
                ++i;
            continue;
        }
        field.append(c);
        fieldStarted = true;
        ++i;
    }

    if (fieldStarted || !fields.isEmpty() || !field.isEmpty() || inQuotes) {
        fields.append(field);
        records.append(fields);
    }
    return records;
}

QString formatCell(const QString &cell)
{
    if (cell.contains(QStringLiteral(" | ")) || cell.contains(QLatin1Char('\n'))
        || cell.contains(QLatin1Char('\r')) || cell.contains(QLatin1Char('"'))) {
        QString escaped = cell;
        escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QStringLiteral("\"") + escaped + QStringLiteral("\"");
    }
    return cell;
}

QString truncateOutput(const QString &text)
{
    QByteArray bytes = text.toUtf8();
    if (bytes.size() <= kMaxOutputBytes)
        return text;
    const QByteArray marker = QStringLiteral("\n[truncated at 50 KiB]").toUtf8();
    int limit = kMaxOutputBytes - marker.size();
    if (limit < 0)
        limit = 0;
    QByteArray cut = bytes.left(limit);
    while (!cut.isEmpty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80)
        cut.chop(1);
    return QString::fromUtf8(cut) + QStringLiteral("\n[truncated at 50 KiB]");
}

bool resolveColumn(const QString &entry, const QStringList &header, int *index,
                   QString *error)
{
    for (int i = 0; i < header.size(); ++i) {
        if (header.at(i).compare(entry, Qt::CaseInsensitive) == 0) {
            *index = i;
            return true;
        }
    }

    bool ok = false;
    const int parsed = entry.toInt(&ok);
    if (ok) {
        if (parsed < 1 || parsed > header.size()) {
            *error = QStringLiteral("column index %1 is out of range").arg(parsed);
            return false;
        }
        *index = parsed - 1;
        return true;
    }

    *error = QStringLiteral("unknown column \"%1\"").arg(entry);
    return false;
}

enum class FilterOp { Eq, Ne, Regex, Lt, Le, Gt, Ge };

struct Filter {
    int column = 0;
    FilterOp op = FilterOp::Eq;
    QString value;
    QRegularExpression regex;
};

bool parseFilter(const QString &filter, const QStringList &header, Filter *out,
                 QString *error)
{
    const QString trimmed = filter.trimmed();
    const int n = trimmed.size();
    int i = 0;
    const auto skipSpaces = [&]() {
        while (i < n && trimmed.at(i).isSpace())
            ++i;
    };

    skipSpaces();
    const int columnStart = i;
    while (i < n && !trimmed.at(i).isSpace())
        ++i;
    const QString column = trimmed.mid(columnStart, i - columnStart);

    skipSpaces();
    const int opStart = i;
    while (i < n && !trimmed.at(i).isSpace())
        ++i;
    const QString op = trimmed.mid(opStart, i - opStart);

    const QString value = trimmed.mid(i).trimmed();
    if (column.isEmpty() || op.isEmpty() || value.isEmpty()) {
        *error = QStringLiteral("invalid filter \"%1\"; expected column op value")
                     .arg(filter);
        return false;
    }

    int columnIndex = 0;
    if (!resolveColumn(column, header, &columnIndex, error))
        return false;

    QString raw = value;
    if (raw.size() >= 2 && raw.startsWith(QLatin1Char('"'))
        && raw.endsWith(QLatin1Char('"')))
        raw = raw.mid(1, raw.size() - 2);

    Filter result;
    result.column = columnIndex;
    result.value = raw;
    if (op == QStringLiteral("=")) {
        result.op = FilterOp::Eq;
    } else if (op == QStringLiteral("!=")) {
        result.op = FilterOp::Ne;
    } else if (op == QStringLiteral("~")) {
        result.op = FilterOp::Regex;
        result.regex =
            QRegularExpression(raw, QRegularExpression::CaseInsensitiveOption);
        if (!result.regex.isValid()) {
            *error = QStringLiteral("invalid filter regular expression: %1")
                         .arg(result.regex.errorString());
            return false;
        }
    } else if (op == QStringLiteral("<")) {
        result.op = FilterOp::Lt;
    } else if (op == QStringLiteral("<=")) {
        result.op = FilterOp::Le;
    } else if (op == QStringLiteral(">")) {
        result.op = FilterOp::Gt;
    } else if (op == QStringLiteral(">=")) {
        result.op = FilterOp::Ge;
    } else {
        *error = QStringLiteral("invalid filter \"%1\"; expected column op value")
                     .arg(filter);
        return false;
    }

    *out = result;
    return true;
}

bool matchesFilter(const QStringList &row, const Filter &filter)
{
    const QString cell = row.value(filter.column);
    switch (filter.op) {
    case FilterOp::Eq:
        return cell == filter.value;
    case FilterOp::Ne:
        return cell != filter.value;
    case FilterOp::Regex:
        return filter.regex.match(cell).hasMatch();
    case FilterOp::Lt:
    case FilterOp::Le:
    case FilterOp::Gt:
    case FilterOp::Ge:
        break;
    }

    bool okCell = false;
    bool okValue = false;
    const double cellNumber = cell.trimmed().toDouble(&okCell);
    const double valueNumber = filter.value.trimmed().toDouble(&okValue);
    int comparison = 0;
    if (okCell && okValue)
        comparison = cellNumber < valueNumber ? -1 : (cellNumber > valueNumber ? 1 : 0);
    else
        comparison = QString::compare(cell, filter.value, Qt::CaseInsensitive);

    switch (filter.op) {
    case FilterOp::Lt:
        return comparison < 0;
    case FilterOp::Le:
        return comparison <= 0;
    case FilterOp::Gt:
        return comparison > 0;
    case FilterOp::Ge:
        return comparison >= 0;
    default:
        return false;
    }
}

bool parseSort(const QString &sort, const QStringList &header, int *column,
               bool *ascending, QString *error)
{
    const QString trimmed = sort.trimmed();
    if (trimmed.isEmpty()) {
        *error = QStringLiteral("invalid sort \"%1\"; expected column [asc|desc]")
                     .arg(sort);
        return false;
    }

    QString columnName = trimmed;
    *ascending = true;
    int lastSpace = -1;
    for (int i = trimmed.size() - 1; i >= 0; --i) {
        if (trimmed.at(i).isSpace()) {
            lastSpace = i;
            break;
        }
    }
    if (lastSpace >= 0) {
        const QString suffix = trimmed.mid(lastSpace + 1).toLower();
        if (suffix == QStringLiteral("asc") || suffix == QStringLiteral("desc")) {
            *ascending = suffix == QStringLiteral("asc");
            columnName = trimmed.left(lastSpace).trimmed();
        }
    }

    if (columnName.isEmpty()) {
        *error = QStringLiteral("invalid sort \"%1\"; expected column [asc|desc]")
                     .arg(sort);
        return false;
    }

    int index = 0;
    if (!resolveColumn(columnName, header, &index, error))
        return false;
    *column = index;
    return true;
}

} // namespace

QString CsvQueryTool::name() const
{
    return QStringLiteral("csv_query");
}

QString CsvQueryTool::description() const
{
    return QStringLiteral(
        "Query a CSV table with a header row: select columns, filter rows, sort and limit "
        "the result. Provide the table inline in text or as a file in path. RFC 4180 "
        "quoting is supported.");
}

QJsonObject CsvQueryTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(
        QStringLiteral("path"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("CSV file. Absolute, ~-relative, or relative to $HOME. "
                            "Provide exactly one of path or text.")}});
    properties.insert(
        QStringLiteral("text"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("CSV content, inline. Provide exactly one of path or text.")}});
    properties.insert(
        QStringLiteral("delimiter"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Single-character field delimiter, default \",\".")}});
    properties.insert(
        QStringLiteral("columns"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("array")},
            {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
            {QStringLiteral("description"),
             QStringLiteral("Columns to output, by header name (case-insensitive) or 1-based "
                            "index. Defaults to all columns.")}});
    properties.insert(
        QStringLiteral("filter"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Keep rows where `column op value`, with op one of = != ~ < <= > "
                            ">= (`~` is a case-insensitive regular expression).")}});
    properties.insert(
        QStringLiteral("sort"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Sort by `column`, optionally followed by ` asc` or ` desc` "
                            "(default asc).")}});
    properties.insert(
        QStringLiteral("limit"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("integer")},
            {QStringLiteral("minimum"), 1},
            {QStringLiteral("maximum"), kMaxLimit},
            {QStringLiteral("default"), kDefaultLimit},
            {QStringLiteral("description"),
             QStringLiteral("Maximum number of rows to return (1-1000, default 50).")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray());
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int CsvQueryTool::timeoutMs() const
{
    return 10000;
}

void CsvQueryTool::run(const QJsonObject &arguments,
                       std::function<void(const ToolResult &)> done)
{
    const bool hasPath = arguments.contains(QStringLiteral("path"));
    const bool hasText = arguments.contains(QStringLiteral("text"));
    if (hasPath == hasText) {
        done(ToolResult{false, {}, QStringLiteral("provide exactly one of path or text")});
        return;
    }

    QChar delimiter = QLatin1Char(',');
    if (arguments.contains(QStringLiteral("delimiter"))) {
        const QString value = arguments.value(QStringLiteral("delimiter")).toString();
        if (value.size() != 1) {
            done(ToolResult{false, {},
                            QStringLiteral("delimiter must be exactly one character")});
            return;
        }
        delimiter = value.at(0);
        if (delimiter == QLatin1Char('"') || delimiter == QLatin1Char('\n')
            || delimiter == QLatin1Char('\r')) {
            done(ToolResult{false, {},
                            QStringLiteral("delimiter must not be a quote or a newline")});
            return;
        }
    }

    int limit = kDefaultLimit;
    const QJsonValue limitValue = arguments.value(QStringLiteral("limit"));
    if (!limitValue.isUndefined()) {
        const double value = limitValue.toDouble();
        if (!limitValue.isDouble() || std::floor(value) != value || value < 1
            || value > kMaxLimit) {
            done(ToolResult{false, {},
                            QStringLiteral("limit must be an integer between 1 and 1000")});
            return;
        }
        limit = static_cast<int>(value);
    }

    QByteArray bytes;
    if (hasPath) {
        const QString input = arguments.value(QStringLiteral("path")).toString();
        QString error;
        const QString abs = FsPath::resolve(input, &error);
        if (abs.isEmpty()) {
            done(ToolResult{false, {}, error});
            return;
        }

        const QString display = FsPath::displayPath(abs);
        const QFileInfo info(abs);
        if (info.isDir()) {
            done(ToolResult{false, {}, display + QStringLiteral(" is a directory")});
            return;
        }
        if (info.size() > kMaxFileSize) {
            done(ToolResult{false, {},
                            display + QStringLiteral(" is larger than 5 MiB")});
            return;
        }

        QFile file(abs);
        if (!file.open(QIODevice::ReadOnly)) {
            done(ToolResult{false, {},
                            QStringLiteral("cannot open %1: %2")
                                .arg(display, file.errorString())});
            return;
        }
        bytes = file.readAll();
        if (bytes.left(kMaxBinaryProbe).contains('\0')) {
            done(ToolResult{false, {},
                            display + QStringLiteral(" looks like a binary file")});
            return;
        }
    } else {
        bytes = arguments.value(QStringLiteral("text")).toString().toUtf8();
    }

    if (bytes.startsWith("\xEF\xBB\xBF"))
        bytes.remove(0, 3);
    const QString text = QString::fromUtf8(bytes);

    const QList<QStringList> records = parseCsv(text, delimiter);
    if (records.size() < 2) {
        done(ToolResult{false, {}, QStringLiteral("the input has no data rows")});
        return;
    }

    const QStringList header = records.first();
    if (records.size() - 1 > kMaxDataRows) {
        done(ToolResult{false, {},
                        QStringLiteral("input has too many rows (maximum 100000)")});
        return;
    }

    QList<QStringList> rows;
    rows.reserve(records.size() - 1);
    for (int r = 1; r < records.size(); ++r) {
        QStringList row = records.at(r);
        if (row.size() > header.size()) {
            done(ToolResult{false,
                            {},
                            QStringLiteral("record %1 has %2 fields but the header has %3")
                                .arg(r)
                                .arg(row.size())
                                .arg(header.size())});
            return;
        }
        while (row.size() < header.size())
            row.append(QString());
        rows.append(row);
    }

    QList<int> selected;
    const QJsonValue columnsValue = arguments.value(QStringLiteral("columns"));
    if (columnsValue.isArray() && !columnsValue.toArray().isEmpty()) {
        const QJsonArray columnsArray = columnsValue.toArray();
        for (const QJsonValue &entry : columnsArray) {
            int index = 0;
            QString error;
            if (!resolveColumn(entry.toString(), header, &index, &error)) {
                done(ToolResult{false, {}, error});
                return;
            }
            selected.append(index);
        }
    } else {
        for (int i = 0; i < header.size(); ++i)
            selected.append(i);
    }

    Filter filter;
    bool hasFilter = false;
    const QJsonValue filterValue = arguments.value(QStringLiteral("filter"));
    if (filterValue.isString() && !filterValue.toString().trimmed().isEmpty()) {
        QString error;
        if (!parseFilter(filterValue.toString(), header, &filter, &error)) {
            done(ToolResult{false, {}, error});
            return;
        }
        hasFilter = true;
    }

    QList<QStringList> filtered;
    for (const QStringList &row : rows) {
        if (!hasFilter || matchesFilter(row, filter))
            filtered.append(row);
    }

    const QJsonValue sortValue = arguments.value(QStringLiteral("sort"));
    if (sortValue.isString() && !sortValue.toString().trimmed().isEmpty()) {
        int sortColumn = 0;
        bool ascending = true;
        QString error;
        if (!parseSort(sortValue.toString(), header, &sortColumn, &ascending, &error)) {
            done(ToolResult{false, {}, error});
            return;
        }
        std::stable_sort(filtered.begin(), filtered.end(),
                         [sortColumn, ascending](const QStringList &a,
                                                 const QStringList &b) {
                             const QString ca = a.value(sortColumn);
                             const QString cb = b.value(sortColumn);
                             bool okA = false;
                             bool okB = false;
                             const double na = ca.trimmed().toDouble(&okA);
                             const double nb = cb.trimmed().toDouble(&okB);
                             int comparison = 0;
                             if (okA && okB)
                                 comparison =
                                     na < nb ? -1 : (na > nb ? 1 : 0);
                             else
                                 comparison =
                                     QString::compare(ca, cb, Qt::CaseInsensitive);
                             return ascending ? comparison < 0 : comparison > 0;
                         });
    }

    const int total = filtered.size();
    if (total == 0) {
        done(ToolResult{true, QStringLiteral("no matching rows"), {}});
        return;
    }

    const int shown = qMin(limit, total);
    QStringList lines;
    QStringList headerCells;
    for (int index : selected)
        headerCells.append(formatCell(header.at(index)));
    lines.append(headerCells.join(QStringLiteral(" | ")));
    for (int r = 0; r < shown; ++r) {
        const QStringList &row = filtered.at(r);
        QStringList cells;
        for (int index : selected)
            cells.append(formatCell(row.value(index)));
        lines.append(cells.join(QStringLiteral(" | ")));
    }
    lines.append(
        QStringLiteral("(showing %1 of %2 rows)").arg(shown).arg(total));

    done(ToolResult{true, truncateOutput(lines.join(QLatin1Char('\n'))), {}});
}

void CsvQueryTool::cancel()
{
}
