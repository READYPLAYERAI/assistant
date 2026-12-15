#include "JsonQueryTool.h"

#include "FsPath.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QString>
#include <QVector>

namespace {

constexpr qint64 kMaxFileSize = 5 * 1024 * 1024;
constexpr qint64 kMaxBinaryProbe = 8192;
constexpr int kMaxOutputBytes = 50 * 1024;

struct Step {
    bool isIndex = false;
    QString key;
    int index = 0;
};

QString stepText(const Step &step)
{
    return step.isIndex ? QStringLiteral("[%1]").arg(step.index)
                        : QStringLiteral(".%1").arg(step.key);
}

// Parses "results[0].title" style paths. Returns false on any malformed step.
bool parseQuery(const QString &query, QVector<Step> *steps)
{
    const int n = query.size();
    int i = 0;
    while (i < n) {
        Step step;
        const QChar c = query.at(i);
        if (c == QLatin1Char('[')) {
            ++i;
            const int start = i;
            while (i < n && query.at(i).isDigit())
                ++i;
            if (start == i || i >= n || query.at(i) != QLatin1Char(']'))
                return false;
            bool ok = false;
            const int index = query.mid(start, i - start).toInt(&ok);
            if (!ok)
                return false;
            ++i;
            step.isIndex = true;
            step.index = index;
        } else {
            const int start = i;
            while (i < n) {
                const QChar d = query.at(i);
                if (d == QLatin1Char('.') || d == QLatin1Char('[')
                    || d == QLatin1Char(']'))
                    break;
                ++i;
            }
            if (start == i)
                return false;
            step.key = query.mid(start, i - start);
        }
        steps->append(step);
        if (i < n && query.at(i) == QLatin1Char('.')) {
            ++i;
            if (i == n)
                return false;
        } else if (i < n && query.at(i) == QLatin1Char(']')) {
            return false;
        }
    }
    return true;
}

QString renderValue(const QJsonValue &value)
{
    if (value.isObject()) {
        QString text = QString::fromUtf8(
            QJsonDocument(value.toObject()).toJson(QJsonDocument::Indented));
        if (text.endsWith(QLatin1Char('\n')))
            text.chop(1);
        return text;
    }
    if (value.isArray()) {
        QString text = QString::fromUtf8(
            QJsonDocument(value.toArray()).toJson(QJsonDocument::Indented));
        if (text.endsWith(QLatin1Char('\n')))
            text.chop(1);
        return text;
    }
    const QByteArray compact =
        QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(compact.mid(1, compact.size() - 2)).trimmed();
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

} // namespace

QString JsonQueryTool::name() const
{
    return QStringLiteral("json_query");
}

QString JsonQueryTool::description() const
{
    return QStringLiteral(
        "Select a value from a JSON document with a dotted path such as results[0].title. "
        "Provide the document inline in json or as a file in path. With no query the whole "
        "document is returned, pretty-printed.");
}

QJsonObject JsonQueryTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(
        QStringLiteral("json"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("JSON document, inline. Provide exactly one of json or path.")}});
    properties.insert(
        QStringLiteral("path"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("JSON file. Absolute, ~-relative, or relative to $HOME. "
                            "Provide exactly one of json or path.")}});
    properties.insert(
        QStringLiteral("query"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Dotted path of object keys and [n] array indices, for example "
                            "results[0].title. Omit to select the whole document.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray());
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int JsonQueryTool::timeoutMs() const
{
    return 5000;
}

void JsonQueryTool::run(const QJsonObject &arguments,
                        std::function<void(const ToolResult &)> done)
{
    const bool hasJson = arguments.contains(QStringLiteral("json"));
    const bool hasPath = arguments.contains(QStringLiteral("path"));
    if (hasJson == hasPath) {
        done(ToolResult{false, {}, QStringLiteral("provide exactly one of json or path")});
        return;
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
        bytes = arguments.value(QStringLiteral("json")).toString().toUtf8();
    }

    const QString query = arguments.value(QStringLiteral("query")).toString();
    for (const QChar &ch : query) {
        if (ch.isSpace()) {
            done(ToolResult{false, {},
                            QStringLiteral("query must not contain whitespace")});
            return;
        }
    }

    QVector<Step> steps;
    if (!query.isEmpty() && !parseQuery(query, &steps)) {
        done(ToolResult{false, {},
                        QStringLiteral("invalid query \"%1\"; use dotted keys and [n] "
                                       "indices")
                            .arg(query)});
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        done(ToolResult{false, {},
                        QStringLiteral("invalid JSON: %1 at offset %2")
                            .arg(parseError.errorString())
                            .arg(parseError.offset)});
        return;
    }
    if (document.isNull()) {
        done(ToolResult{false, {},
                        QStringLiteral("invalid JSON: the document is empty")});
        return;
    }

    QJsonValue current;
    if (document.isObject())
        current = QJsonValue(document.object());
    else if (document.isArray())
        current = QJsonValue(document.array());

    QString prefix = QStringLiteral("$");
    for (const Step &step : steps) {
        if (step.isIndex) {
            if (!current.isArray()) {
                done(ToolResult{false,
                                {},
                                QStringLiteral("%1 is not an array").arg(prefix)});
                return;
            }
            const QJsonArray array = current.toArray();
            if (step.index < 0 || step.index >= array.size()) {
                done(ToolResult{false, {},
                                QStringLiteral("index %1 out of range at %2")
                                    .arg(step.index)
                                    .arg(prefix)});
                return;
            }
            current = array.at(step.index);
        } else {
            if (!current.isObject()) {
                done(ToolResult{false,
                                {},
                                QStringLiteral("%1 is not an object").arg(prefix)});
                return;
            }
            const QJsonObject object = current.toObject();
            if (!object.contains(step.key)) {
                done(ToolResult{false, {},
                                QStringLiteral("no key \"%1\" in %2")
                                    .arg(step.key, prefix)});
                return;
            }
            current = object.value(step.key);
        }
        prefix += stepText(step);
    }

    done(ToolResult{true, truncateOutput(renderValue(current)), {}});
}

void JsonQueryTool::cancel()
{
}
