#include "RegexTool.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QStringList>

#include <cmath>

namespace {

constexpr int kDefaultMax = 100;
constexpr int kMaxTextBytes = 1024 * 1024;
constexpr int kMaxOutputBytes = 50 * 1024;

QString quote(const QString &text)
{
    QString escaped = text;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    escaped.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    escaped.replace(QLatin1Char('\r'), QStringLiteral("\\r"));
    escaped.replace(QLatin1Char('\t'), QStringLiteral("\\t"));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

bool readBool(const QJsonObject &arguments, const QString &key, bool defaultValue, bool *out,
              QString *error)
{
    const QJsonValue value = arguments.value(key);
    if (value.isUndefined()) {
        *out = defaultValue;
        return true;
    }
    if (!value.isBool()) {
        *error = key + QStringLiteral(" must be a boolean");
        return false;
    }
    *out = value.toBool();
    return true;
}

} // namespace

QString RegexTool::name() const
{
    return QStringLiteral("regex");
}

QString RegexTool::description() const
{
    return QStringLiteral(
        "Test a regular expression against text and return the matches with their 1-based "
        "line/column positions and capture groups. Supports case-insensitive, multiline and "
        "dot-matches-newline options.");
}

QJsonObject RegexTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("pattern"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"), QStringLiteral("Regular expression to test.")}});
    properties.insert(QStringLiteral("text"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"), QStringLiteral("Text to search.")}});
    properties.insert(QStringLiteral("ignore_case"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("boolean")},
        {QStringLiteral("default"), false},
        {QStringLiteral("description"), QStringLiteral("Match case-insensitively.")}});
    properties.insert(QStringLiteral("multiline"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("boolean")},
        {QStringLiteral("default"), false},
        {QStringLiteral("description"),
         QStringLiteral("Make ^ and $ match line boundaries.")}});
    properties.insert(QStringLiteral("dotall"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("boolean")},
        {QStringLiteral("default"), false},
        {QStringLiteral("description"), QStringLiteral("Make . match newlines.")}});
    properties.insert(QStringLiteral("max"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 1000},
        {QStringLiteral("default"), kDefaultMax},
        {QStringLiteral("description"), QStringLiteral("Maximum number of matches to return.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"),
                  QJsonArray{QStringLiteral("pattern"), QStringLiteral("text")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int RegexTool::timeoutMs() const
{
    return 5000;
}

void RegexTool::run(const QJsonObject &arguments,
                    std::function<void(const ToolResult &)> done)
{
    if (arguments.value(QStringLiteral("pattern")).isUndefined()) {
        done(ToolResult{false, {}, QStringLiteral("pattern is required")});
        return;
    }
    if (arguments.value(QStringLiteral("text")).isUndefined()) {
        done(ToolResult{false, {}, QStringLiteral("text is required")});
        return;
    }

    const QString pattern = arguments.value(QStringLiteral("pattern")).toString();
    const QString text = arguments.value(QStringLiteral("text")).toString();

    if (text.toUtf8().size() > kMaxTextBytes) {
        done(ToolResult{false, {}, QStringLiteral("text is larger than 1 MiB")});
        return;
    }

    int max = kDefaultMax;
    const QJsonValue maxValue = arguments.value(QStringLiteral("max"));
    if (!maxValue.isUndefined()) {
        const double value = maxValue.toDouble();
        if (!maxValue.isDouble() || std::floor(value) != value || value < 1 || value > 1000) {
            done(ToolResult{false, {},
                            QStringLiteral("max must be an integer between 1 and 1000")});
            return;
        }
        max = static_cast<int>(value);
    }

    bool ignoreCase = false;
    bool multiline = false;
    bool dotall = false;
    QString error;
    if (!readBool(arguments, QStringLiteral("ignore_case"), false, &ignoreCase, &error)
        || !readBool(arguments, QStringLiteral("multiline"), false, &multiline, &error)
        || !readBool(arguments, QStringLiteral("dotall"), false, &dotall, &error)) {
        done(ToolResult{false, {}, error});
        return;
    }

    QRegularExpression::PatternOptions options;
    if (ignoreCase)
        options |= QRegularExpression::CaseInsensitiveOption;
    if (multiline)
        options |= QRegularExpression::MultilineOption;
    if (dotall)
        options |= QRegularExpression::DotMatchesEverythingOption;

    const QRegularExpression re(pattern, options);
    if (!re.isValid()) {
        done(ToolResult{false, {},
                        QStringLiteral("invalid regex: %1 (offset %2)")
                            .arg(re.errorString())
                            .arg(re.patternErrorOffset())});
        return;
    }

    QRegularExpressionMatchIterator it = re.globalMatch(text);
    QStringList lines;
    int shown = 0;
    bool truncated = false;
    while (it.hasNext()) {
        if (shown >= max) {
            truncated = true;
            break;
        }
        const QRegularExpressionMatch match = it.next();

        const int start = match.capturedStart(0);
        const QString prefix = text.left(start);
        const int line = 1 + prefix.count(QLatin1Char('\n'));
        const int lastNewline = prefix.lastIndexOf(QLatin1Char('\n'));
        const int column = prefix.length() - lastNewline;

        lines.append(QStringLiteral("%1: %2 at line %3, col %4")
                         .arg(shown + 1)
                         .arg(quote(match.captured(0)))
                         .arg(line)
                         .arg(column));

        for (int group = 1; group <= match.lastCapturedIndex(); ++group) {
            if (match.capturedStart(group) == -1)
                continue;
            lines.append(QStringLiteral("  group %1: %2")
                             .arg(group)
                             .arg(quote(match.captured(group))));
        }
        ++shown;
    }

    if (shown == 0) {
        done(ToolResult{true, QStringLiteral("No matches."), {}});
        return;
    }

    QStringList output;
    output.append(shown == 1 ? QStringLiteral("1 match")
                             : QStringLiteral("%1 matches").arg(shown));
    output.append(lines);
    if (truncated)
        output.append(QStringLiteral("[truncated: showing first %1 matches]").arg(max));

    QString result = output.join(QLatin1Char('\n'));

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

    done(ToolResult{true, result, {}});
}

void RegexTool::cancel()
{
}
