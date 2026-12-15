#include "YamlQueryTool.h"

#include "FsPath.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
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
    if (value.isString())
        return value.toString();
    if (value.isDouble()) {
        QString text = QString::number(value.toDouble(), 'g', 15);
        if (text.endsWith(QStringLiteral(".0")))
            text.chop(2);
        return text;
    }
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (value.isNull())
        return QStringLiteral("null");
    return QString();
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

bool matchesFull(const QString &pattern, const QString &text)
{
    const QRegularExpression expression(pattern);
    const QRegularExpressionMatch match = expression.match(
        text, 0, QRegularExpression::NormalMatch,
        QRegularExpression::AnchorAtOffsetMatchOption);
    return match.hasMatch() && match.capturedLength() == text.size();
}

QJsonValue typedScalar(const QString &text)
{
    if (text == QStringLiteral("null") || text == QStringLiteral("~")
        || text == QStringLiteral("NULL") || text == QStringLiteral("Null")) {
        return QJsonValue(QJsonValue::Null);
    }
    const QString lower = text.toLower();
    if (lower == QStringLiteral("true"))
        return QJsonValue(true);
    if (lower == QStringLiteral("false"))
        return QJsonValue(false);
    if (matchesFull(QStringLiteral("[+-]?\\d+"), text)) {
        bool ok = false;
        const qlonglong value = text.toLongLong(&ok);
        if (ok)
            return QJsonValue(double(value));
    }
    if (matchesFull(QStringLiteral("[+-]?(\\d+\\.\\d*|\\.\\d+|\\d+)"
                                   "([eE][+-]?\\d+)?"),
                    text)) {
        bool ok = false;
        const double value = text.toDouble(&ok);
        if (ok)
            return QJsonValue(value);
    }
    return QJsonValue(text);
}

bool decodeSingleQuoted(const QString &text, QString *value, QString *reason)
{
    if (text.size() < 2 || !text.startsWith(QLatin1Char('\''))
        || !text.endsWith(QLatin1Char('\''))) {
        *reason = QStringLiteral("unterminated string");
        return false;
    }
    QString result;
    for (int i = 1; i < text.size() - 1; ++i) {
        const QChar character = text.at(i);
        if (character == QLatin1Char('\'')) {
            if (i + 1 < text.size() - 1 && text.at(i + 1) == QLatin1Char('\'')) {
                result.append(QLatin1Char('\''));
                ++i;
            } else {
                *reason = QStringLiteral("unexpected quote in single-quoted scalar");
                return false;
            }
        } else {
            result.append(character);
        }
    }
    *value = result;
    return true;
}

bool decodeDoubleQuoted(const QString &text, QString *value, QString *reason)
{
    if (text.size() < 2 || !text.startsWith(QLatin1Char('"'))
        || !text.endsWith(QLatin1Char('"'))) {
        *reason = QStringLiteral("unterminated string");
        return false;
    }
    QString result;
    for (int i = 1; i < text.size() - 1; ++i) {
        const QChar character = text.at(i);
        if (character == QLatin1Char('"')) {
            *reason = QStringLiteral("unexpected quote in double-quoted scalar");
            return false;
        }
        if (character == QLatin1Char('\\')) {
            if (i + 1 >= text.size() - 1) {
                *reason = QStringLiteral("unterminated string");
                return false;
            }
            const QChar escaped = text.at(++i);
            switch (escaped.unicode()) {
            case '\\':
                result.append(QLatin1Char('\\'));
                break;
            case '"':
                result.append(QLatin1Char('"'));
                break;
            case 'n':
                result.append(QLatin1Char('\n'));
                break;
            case 't':
                result.append(QLatin1Char('\t'));
                break;
            case 'r':
                result.append(QLatin1Char('\r'));
                break;
            case '0':
                result.append(QChar(0));
                break;
            case 'u': {
                if (i + 4 >= text.size() - 1) {
                    *reason = QStringLiteral("invalid unicode escape");
                    return false;
                }
                const QString hex = text.mid(i + 1, 4);
                bool ok = false;
                const uint code = hex.toUInt(&ok, 16);
                if (!ok) {
                    *reason = QStringLiteral("invalid unicode escape");
                    return false;
                }
                result.append(QChar(static_cast<ushort>(code)));
                i += 4;
                break;
            }
            default:
                *reason = QStringLiteral("invalid escape sequence");
                return false;
            }
            continue;
        }
        result.append(character);
    }
    *value = result;
    return true;
}

// Removes a trailing comment from a structural line: a '#' at index 0 or
// preceded by whitespace that is not inside a quoted string.
QString stripComment(const QString &text)
{
    bool inSingle = false;
    bool inDouble = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar character = text.at(i);
        if (inDouble) {
            if (character == QLatin1Char('\\')) {
                ++i;
                continue;
            }
            if (character == QLatin1Char('"'))
                inDouble = false;
            continue;
        }
        if (inSingle) {
            if (character == QLatin1Char('\'')) {
                if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\'')) {
                    ++i;
                    continue;
                }
                inSingle = false;
            }
            continue;
        }
        if (character == QLatin1Char('"')) {
            inDouble = true;
            continue;
        }
        if (character == QLatin1Char('\'')) {
            inSingle = true;
            continue;
        }
        if (character == QLatin1Char('#')) {
            if (i == 0 || text.at(i - 1).isSpace())
                return text.left(i).trimmed();
        }
    }
    return text.trimmed();
}

// Returns the index of the mapping colon on a structural line, or -1 when the
// line is not a mapping entry.
int findColon(const QString &text)
{
    bool inSingle = false;
    bool inDouble = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar character = text.at(i);
        if (inDouble) {
            if (character == QLatin1Char('\\')) {
                ++i;
                continue;
            }
            if (character == QLatin1Char('"'))
                inDouble = false;
            continue;
        }
        if (inSingle) {
            if (character == QLatin1Char('\'')) {
                if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\'')) {
                    ++i;
                    continue;
                }
                inSingle = false;
            }
            continue;
        }
        if (character == QLatin1Char('"')) {
            inDouble = true;
            continue;
        }
        if (character == QLatin1Char('\'')) {
            inSingle = true;
            continue;
        }
        if (character == QLatin1Char(':')) {
            if (i + 1 >= text.size())
                return i;
            if (text.at(i + 1).isSpace())
                return i;
        }
    }
    return -1;
}

bool isSequenceLine(const QString &content)
{
    return content == QStringLiteral("-") || content.startsWith(QStringLiteral("- "));
}

bool startsWithSpecial(const QString &text)
{
    if (text.isEmpty())
        return false;
    const QChar c = text.at(0);
    return c == QLatin1Char('&') || c == QLatin1Char('*')
        || c == QLatin1Char('!');
}

bool isBlockScalarIndicator(const QString &text, QChar *style, QChar *chomp)
{
    if (text.isEmpty())
        return false;
    const QChar first = text.at(0);
    if (first != QLatin1Char('|') && first != QLatin1Char('>'))
        return false;
    for (int i = 1; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('-') || c == QLatin1Char('+'))
            *chomp = c;
        else if (!c.isDigit())
            return false;
    }
    *style = first;
    return true;
}

// True when every '['/'{' opened on the line is closed on the same line.
bool flowClosed(const QString &text)
{
    int depth = 0;
    bool inSingle = false;
    bool inDouble = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (inDouble) {
            if (c == QLatin1Char('\\')) {
                ++i;
                continue;
            }
            if (c == QLatin1Char('"'))
                inDouble = false;
            continue;
        }
        if (inSingle) {
            if (c == QLatin1Char('\'')) {
                if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\'')) {
                    ++i;
                    continue;
                }
                inSingle = false;
            }
            continue;
        }
        if (c == QLatin1Char('"')) {
            inDouble = true;
        } else if (c == QLatin1Char('\'')) {
            inSingle = true;
        } else if (c == QLatin1Char('[') || c == QLatin1Char('{')) {
            ++depth;
        } else if (c == QLatin1Char(']') || c == QLatin1Char('}')) {
            --depth;
            if (depth < 0)
                return false;
        }
    }
    return depth == 0 && !inSingle && !inDouble;
}

// Single-line flow collection parser for "[...]" and "{...}".
class FlowParser {
public:
    FlowParser(const QString &text, int line) : m_text(text), m_line(line) {}

    bool parse(QJsonValue *out)
    {
        skipSpaces();
        if (!parseValue(out))
            return false;
        skipSpaces();
        if (!atEnd()) {
            setError(QStringLiteral("unexpected trailing characters in flow collection"));
            return false;
        }
        return true;
    }

    QString error() const { return m_error; }

private:
    bool atEnd() const { return m_pos >= m_text.size(); }

    QChar peek(int offset = 0) const
    {
        const int index = m_pos + offset;
        if (index < 0 || index >= m_text.size())
            return QChar();
        return m_text.at(index);
    }

    void skipSpaces()
    {
        while (!atEnd() && (peek() == QLatin1Char(' ') || peek() == QLatin1Char('\t')))
            ++m_pos;
    }

    void setError(const QString &reason)
    {
        if (m_error.isEmpty()) {
            m_error = QStringLiteral("invalid YAML at line %1: %2")
                          .arg(m_line)
                          .arg(reason);
        }
    }

    bool parseValue(QJsonValue *out)
    {
        skipSpaces();
        if (atEnd()) {
            setError(QStringLiteral("expected a value"));
            return false;
        }
        const QChar c = peek();
        if (c == QLatin1Char('['))
            return parseSequence(out);
        if (c == QLatin1Char('{'))
            return parseMapping(out);
        if (c == QLatin1Char('"') || c == QLatin1Char('\''))
            return parseQuoted(out);
        if (startsWithSpecial(m_text.mid(m_pos))) {
            setError(QStringLiteral("anchors, aliases and tags are not supported"));
            return false;
        }
        return parsePlain(out);
    }

    bool parseSequence(QJsonValue *out)
    {
        ++m_pos;
        QJsonArray array;
        skipSpaces();
        if (peek() == QLatin1Char(']')) {
            ++m_pos;
            *out = array;
            return true;
        }
        while (true) {
            QJsonValue value;
            if (!parseValue(&value))
                return false;
            array.append(value);
            skipSpaces();
            if (peek() == QLatin1Char(',')) {
                ++m_pos;
                skipSpaces();
                if (peek() == QLatin1Char(']')) {
                    ++m_pos;
                    break;
                }
                continue;
            }
            if (peek() == QLatin1Char(']')) {
                ++m_pos;
                break;
            }
            setError(QStringLiteral("expected ',' or ']' in flow sequence"));
            return false;
        }
        *out = array;
        return true;
    }

    bool parseMapping(QJsonValue *out)
    {
        ++m_pos;
        QJsonObject object;
        skipSpaces();
        if (peek() == QLatin1Char('}')) {
            ++m_pos;
            *out = object;
            return true;
        }
        while (true) {
            skipSpaces();
            QString key;
            if (peek() == QLatin1Char('"') || peek() == QLatin1Char('\'')) {
                QJsonValue keyValue;
                if (!parseQuoted(&keyValue))
                    return false;
                key = keyValue.toString();
            } else {
                const int start = m_pos;
                while (!atEnd() && peek() != QLatin1Char(':')
                       && peek() != QLatin1Char(',') && peek() != QLatin1Char('}')) {
                    ++m_pos;
                }
                key = m_text.mid(start, m_pos - start).trimmed();
                if (key.isEmpty()) {
                    setError(QStringLiteral("expected a key"));
                    return false;
                }
                if (startsWithSpecial(key)) {
                    setError(QStringLiteral(
                        "anchors, aliases and tags are not supported"));
                    return false;
                }
            }
            skipSpaces();
            if (peek() != QLatin1Char(':')) {
                setError(QStringLiteral("expected ':' in flow mapping"));
                return false;
            }
            ++m_pos;
            QJsonValue value;
            if (!parseValue(&value))
                return false;
            object.insert(key, value);
            skipSpaces();
            if (peek() == QLatin1Char(',')) {
                ++m_pos;
                skipSpaces();
                if (peek() == QLatin1Char('}')) {
                    ++m_pos;
                    break;
                }
                continue;
            }
            if (peek() == QLatin1Char('}')) {
                ++m_pos;
                break;
            }
            setError(QStringLiteral("expected ',' or '}' in flow mapping"));
            return false;
        }
        *out = object;
        return true;
    }

    bool parseQuoted(QJsonValue *out)
    {
        const QChar quote = peek();
        const int start = m_pos;
        int i = m_pos + 1;
        while (i < m_text.size()) {
            const QChar c = m_text.at(i);
            if (quote == QLatin1Char('"') && c == QLatin1Char('\\')) {
                i += 2;
                continue;
            }
            if (quote == QLatin1Char('\'') && c == QLatin1Char('\'')) {
                if (i + 1 < m_text.size() && m_text.at(i + 1) == QLatin1Char('\'')) {
                    i += 2;
                    continue;
                }
                break;
            }
            if (quote == QLatin1Char('"') && c == QLatin1Char('"'))
                break;
            ++i;
        }
        if (i >= m_text.size()) {
            setError(QStringLiteral("unterminated string"));
            return false;
        }
        const QString token = m_text.mid(start, i - start + 1);
        m_pos = i + 1;
        QString value;
        QString reason;
        const bool ok = quote == QLatin1Char('"')
            ? decodeDoubleQuoted(token, &value, &reason)
            : decodeSingleQuoted(token, &value, &reason);
        if (!ok) {
            setError(reason);
            return false;
        }
        *out = value;
        return true;
    }

    bool parsePlain(QJsonValue *out)
    {
        const int start = m_pos;
        while (!atEnd()) {
            const QChar c = peek();
            if (c == QLatin1Char(',') || c == QLatin1Char(']')
                || c == QLatin1Char('}')) {
                break;
            }
            ++m_pos;
        }
        const QString token = m_text.mid(start, m_pos - start).trimmed();
        if (token.isEmpty()) {
            setError(QStringLiteral("expected a value"));
            return false;
        }
        if (startsWithSpecial(token)) {
            setError(QStringLiteral("anchors, aliases and tags are not supported"));
            return false;
        }
        *out = typedScalar(token);
        return true;
    }

    QString m_text;
    int m_line = 0;
    int m_pos = 0;
    QString m_error;
};

struct RawLine {
    int number = 0;   // 1-based source line
    int indent = 0;   // number of leading spaces
    QString content;  // text after the indentation, comments removed
    QString raw;      // original text (for block scalars)
    bool blank = false;
};

class YamlParser {
public:
    explicit YamlParser(const QString &text) : m_text(text) {}

    bool parse(QJsonValue *out)
    {
        if (!preprocess())
            return false;
        int index = 0;
        skipBlanks(&index);
        if (index >= m_lines.size()) {
            *out = QJsonObject();
            return true;
        }
        if (!parseBlock(m_lines.at(index).indent, &index, out))
            return false;
        skipBlanks(&index);
        if (index < m_lines.size()) {
            setError(m_lines.at(index).number,
                     QStringLiteral("inconsistent indentation"));
            return false;
        }
        return true;
    }

    QString error() const { return m_error; }

private:
    void setError(int line, const QString &reason)
    {
        if (m_error.isEmpty()) {
            m_error = QStringLiteral("invalid YAML at line %1: %2")
                          .arg(line)
                          .arg(reason);
        }
    }

    bool preprocess()
    {
        const QStringList rawLines = m_text.split(QLatin1Char('\n'));
        bool sawContent = false;
        bool ended = false;
        for (int i = 0; i < rawLines.size() && !ended; ++i) {
            QString raw = rawLines.at(i);
            if (raw.endsWith(QLatin1Char('\r')))
                raw.chop(1);
            const int number = i + 1;

            int indent = 0;
            bool tabInLead = false;
            while (indent < raw.size()) {
                const QChar c = raw.at(indent);
                if (c == QLatin1Char(' ')) {
                    ++indent;
                } else if (c == QLatin1Char('\t')) {
                    tabInLead = true;
                    ++indent;
                } else {
                    break;
                }
            }

            RawLine line;
            line.number = number;
            line.raw = raw;
            line.indent = indent;

            if (tabInLead && !raw.trimmed().isEmpty()) {
                setError(number,
                         QStringLiteral("tabs are not allowed for indentation"));
                return false;
            }

            line.content = stripComment(raw.mid(indent));
            line.blank = line.content.isEmpty();
            if (line.blank) {
                m_lines.append(line);
                continue;
            }

            if (line.content == QStringLiteral("---")
                || line.content.startsWith(QStringLiteral("--- "))) {
                if (sawContent) {
                    setError(number,
                             QStringLiteral("multiple documents are not supported"));
                    return false;
                }
                sawContent = true;
                continue;
            }
            if (line.content == QStringLiteral("...")) {
                ended = true;
                continue;
            }

            sawContent = true;
            m_lines.append(line);
        }
        return true;
    }

    void skipBlanks(int *index)
    {
        while (*index < m_lines.size() && m_lines.at(*index).blank)
            ++*index;
    }

    int nextNonBlank(int index) const
    {
        while (index < m_lines.size() && m_lines.at(index).blank)
            ++index;
        return index;
    }

    bool parseBlock(int indent, int *index, QJsonValue *out)
    {
        const RawLine &line = m_lines.at(*index);
        if (isSequenceLine(line.content)) {
            QJsonArray array;
            if (!parseSequence(indent, index, &array, false, QString(), 0, 0))
                return false;
            *out = array;
            return true;
        }
        if (findColon(line.content) >= 0) {
            QJsonObject object;
            if (!parseMapping(indent, index, &object, false, QString(), 0))
                return false;
            *out = object;
            return true;
        }

        const QString content = line.content;
        const int number = line.number;
        ++*index;
        if (startsWithSpecial(content)) {
            setError(number,
                     QStringLiteral("anchors, aliases and tags are not supported"));
            return false;
        }
        QChar style;
        QChar chomp;
        if (isBlockScalarIndicator(content, &style, &chomp))
            return parseBlockScalar(indent, index, content, out);
        if (content.startsWith(QLatin1Char('['))
            || content.startsWith(QLatin1Char('{'))) {
            return parseFlowLine(content, number, out);
        }
        if (!parseScalarText(content, number, out))
            return false;
        const int probe = nextNonBlank(*index);
        if (probe < m_lines.size() && m_lines.at(probe).indent > indent) {
            const QString &next = m_lines.at(probe).content;
            if (!isSequenceLine(next) && findColon(next) < 0) {
                setError(m_lines.at(probe).number,
                         QStringLiteral("multi-line plain scalars are not supported"));
                return false;
            }
        }
        return true;
    }

    bool parseSequence(int indent, int *index, QJsonArray *out, bool hasFirst,
                       const QString &firstDash, int firstColumn, int firstLine)
    {
        while (true) {
            QString dashContent;
            int dashColumn = 0;
            int lineNumber = 0;
            if (hasFirst) {
                dashContent = firstDash;
                dashColumn = firstColumn;
                lineNumber = firstLine;
                hasFirst = false;
            } else {
                skipBlanks(index);
                if (*index >= m_lines.size())
                    break;
                const RawLine &line = m_lines.at(*index);
                if (line.indent < indent)
                    break;
                if (line.indent > indent) {
                    setError(line.number, QStringLiteral("inconsistent indentation"));
                    return false;
                }
                if (!isSequenceLine(line.content))
                    break;
                dashContent = line.content;
                dashColumn = indent;
                lineNumber = line.number;
                ++*index;
            }

            QJsonValue item;
            if (!parseSequenceItem(dashContent, dashColumn, index, lineNumber, &item))
                return false;
            out->append(item);
        }
        return true;
    }

    bool parseSequenceItem(const QString &dashContent, int dashColumn, int *index,
                           int lineNumber, QJsonValue *out)
    {
        const QString rest = dashContent.mid(1);
        int spaces = 0;
        while (spaces < rest.size() && rest.at(spaces) == QLatin1Char(' '))
            ++spaces;
        const QString itemContent = rest.mid(spaces);
        const int itemIndent = dashColumn + 1 + spaces;

        if (itemContent.isEmpty()) {
            const int probe = nextNonBlank(*index);
            if (probe < m_lines.size() && m_lines.at(probe).indent > dashColumn) {
                skipBlanks(index);
                return parseBlock(m_lines.at(*index).indent, index, out);
            }
            *out = QJsonValue(QJsonValue::Null);
            return true;
        }

        if (startsWithSpecial(itemContent)) {
            setError(lineNumber,
                     QStringLiteral("anchors, aliases and tags are not supported"));
            return false;
        }
        QChar style;
        QChar chomp;
        if (isBlockScalarIndicator(itemContent, &style, &chomp))
            return parseBlockScalar(dashColumn, index, itemContent, out);
        if (itemContent.startsWith(QLatin1Char('['))
            || itemContent.startsWith(QLatin1Char('{'))) {
            return parseFlowLine(itemContent, lineNumber, out);
        }
        if (isSequenceLine(itemContent)) {
            QJsonArray array;
            if (!parseSequence(itemIndent, index, &array, true, itemContent, itemIndent,
                               lineNumber)) {
                return false;
            }
            *out = array;
            return true;
        }
        if (findColon(itemContent) >= 0) {
            QJsonObject object;
            if (!parseMapping(itemIndent, index, &object, true, itemContent, lineNumber))
                return false;
            *out = object;
            return true;
        }

        if (!parseScalarText(itemContent, lineNumber, out))
            return false;
        while (*index < m_lines.size() && !m_lines.at(*index).blank
               && m_lines.at(*index).indent > dashColumn) {
            ++*index;
        }
        return true;
    }

    bool parseMapping(int indent, int *index, QJsonObject *out, bool hasFirst,
                      const QString &firstContent, int firstLine)
    {
        while (true) {
            QString content;
            int lineNumber = 0;
            if (hasFirst) {
                content = firstContent;
                lineNumber = firstLine;
                hasFirst = false;
            } else {
                skipBlanks(index);
                if (*index >= m_lines.size())
                    break;
                const RawLine &line = m_lines.at(*index);
                if (line.indent < indent)
                    break;
                if (line.indent > indent) {
                    setError(line.number, QStringLiteral("inconsistent indentation"));
                    return false;
                }
                if (findColon(line.content) < 0)
                    break;
                content = line.content;
                lineNumber = line.number;
                ++*index;
            }

            const int colon = findColon(content);
            if (colon < 0) {
                setError(lineNumber, QStringLiteral("inconsistent indentation"));
                return false;
            }
            const QString keyText = content.left(colon).trimmed();
            const QString valueText = content.mid(colon + 1).trimmed();
            if (keyText.isEmpty()) {
                setError(lineNumber, QStringLiteral("expected a key"));
                return false;
            }
            if (startsWithSpecial(keyText)) {
                setError(lineNumber,
                         QStringLiteral("anchors, aliases and tags are not supported"));
                return false;
            }
            QString key;
            if (!unquoteKey(keyText, lineNumber, &key))
                return false;
            if (out->contains(key)) {
                setError(lineNumber, QStringLiteral("duplicate key ") + key);
                return false;
            }
            QJsonValue value;
            if (!parseMappingValue(indent, index, valueText, lineNumber, &value))
                return false;
            out->insert(key, value);
        }
        return true;
    }

    bool unquoteKey(const QString &keyText, int lineNumber, QString *key)
    {
        if (keyText.startsWith(QLatin1Char('\''))
            || keyText.startsWith(QLatin1Char('"'))) {
            QString reason;
            const bool ok = keyText.startsWith(QLatin1Char('"'))
                ? decodeDoubleQuoted(keyText, key, &reason)
                : decodeSingleQuoted(keyText, key, &reason);
            if (!ok) {
                setError(lineNumber, reason);
                return false;
            }
            return true;
        }
        *key = keyText;
        return true;
    }

    bool parseMappingValue(int mapIndent, int *index, const QString &valueText,
                           int lineNumber, QJsonValue *out)
    {
        if (valueText.isEmpty()) {
            const int probe = nextNonBlank(*index);
            if (probe < m_lines.size() && m_lines.at(probe).indent > mapIndent) {
                const QString &next = m_lines.at(probe).content;
                if (isSequenceLine(next) || findColon(next) >= 0) {
                    skipBlanks(index);
                    return parseBlock(m_lines.at(*index).indent, index, out);
                }
                setError(m_lines.at(probe).number,
                         QStringLiteral("multi-line plain scalars are not supported"));
                return false;
            }
            *out = QJsonValue(QJsonValue::Null);
            return true;
        }

        if (startsWithSpecial(valueText)) {
            setError(lineNumber,
                     QStringLiteral("anchors, aliases and tags are not supported"));
            return false;
        }
        QChar style;
        QChar chomp;
        if (isBlockScalarIndicator(valueText, &style, &chomp))
            return parseBlockScalar(mapIndent, index, valueText, out);
        if (valueText.startsWith(QLatin1Char('['))
            || valueText.startsWith(QLatin1Char('{'))) {
            return parseFlowLine(valueText, lineNumber, out);
        }

        const bool plain = !valueText.startsWith(QLatin1Char('\''))
            && !valueText.startsWith(QLatin1Char('"'));
        if (!parseScalarText(valueText, lineNumber, out))
            return false;
        if (plain) {
            const int probe = nextNonBlank(*index);
            if (probe < m_lines.size() && m_lines.at(probe).indent > mapIndent) {
                const QString &next = m_lines.at(probe).content;
                if (!isSequenceLine(next) && findColon(next) < 0) {
                    setError(m_lines.at(probe).number,
                             QStringLiteral(
                                 "multi-line plain scalars are not supported"));
                    return false;
                }
            }
        }
        return true;
    }

    bool parseFlowLine(const QString &text, int lineNumber, QJsonValue *out)
    {
        if (!flowClosed(text)) {
            setError(lineNumber,
                     QStringLiteral("multi-line flow collections are not supported"));
            return false;
        }
        FlowParser parser(text, lineNumber);
        if (!parser.parse(out)) {
            if (m_error.isEmpty())
                m_error = parser.error();
            return false;
        }
        return true;
    }

    bool parseScalarText(const QString &text, int lineNumber, QJsonValue *out)
    {
        if (text.startsWith(QLatin1Char('\''))) {
            QString value;
            QString reason;
            if (!decodeSingleQuoted(text, &value, &reason)) {
                setError(lineNumber, reason);
                return false;
            }
            *out = value;
            return true;
        }
        if (text.startsWith(QLatin1Char('"'))) {
            QString value;
            QString reason;
            if (!decodeDoubleQuoted(text, &value, &reason)) {
                setError(lineNumber, reason);
                return false;
            }
            *out = value;
            return true;
        }
        *out = typedScalar(text);
        return true;
    }

    bool parseBlockScalar(int mapIndent, int *index, const QString &indicator,
                          QJsonValue *out)
    {
        const QChar style = indicator.at(0);
        QChar chomp;
        for (int i = 1; i < indicator.size(); ++i) {
            const QChar c = indicator.at(i);
            if (c == QLatin1Char('-') || c == QLatin1Char('+'))
                chomp = c;
        }

        // Block scalar content must not be comment-stripped, so blankness is
        // decided from the raw text rather than the structural content.
        const auto rawBlank = [this](const RawLine &line) {
            return line.raw.trimmed().isEmpty();
        };

        QVector<int> consumed;
        int contentIndent = -1;
        while (*index < m_lines.size()) {
            const RawLine &line = m_lines.at(*index);
            if (!rawBlank(line) && line.indent <= mapIndent)
                break;
            if (!rawBlank(line) && contentIndent < 0)
                contentIndent = line.indent;
            consumed.append(*index);
            ++*index;
        }

        QVector<QString> texts;
        for (int lineIndex : consumed) {
            const RawLine &line = m_lines.at(lineIndex);
            if (rawBlank(line)) {
                texts.append(QString());
                continue;
            }
            const int strip = contentIndent < 0 ? line.indent : contentIndent;
            const QString &raw = line.raw;
            int k = 0;
            while (k < raw.size() && k < strip && raw.at(k) == QLatin1Char(' '))
                ++k;
            texts.append(raw.mid(k));
        }

        QString base;
        if (!texts.isEmpty()) {
            if (style == QLatin1Char('|')) {
                base = texts.join(QLatin1Char('\n')) + QLatin1Char('\n');
            } else {
                QString folded;
                for (int i = 0; i < texts.size(); ++i) {
                    if (i == 0) {
                        folded = texts.at(i);
                    } else if (texts.at(i).isEmpty()) {
                        folded.append(QLatin1Char('\n'));
                    } else if (texts.at(i - 1).isEmpty()) {
                        folded.append(texts.at(i));
                    } else {
                        folded.append(QLatin1Char(' '));
                        folded.append(texts.at(i));
                    }
                }
                base = folded + QLatin1Char('\n');
            }
        }

        if (chomp == QLatin1Char('-')) {
            while (base.endsWith(QLatin1Char('\n')))
                base.chop(1);
        } else if (chomp == QLatin1Char('+')) {
            // keep all trailing newlines
        } else {
            while (base.endsWith(QLatin1Char('\n')))
                base.chop(1);
            if (!base.isEmpty())
                base.append(QLatin1Char('\n'));
        }

        *out = base;
        return true;
    }

    QString m_text;
    QVector<RawLine> m_lines;
    QString m_error;
};

} // namespace

QString YamlQueryTool::name() const
{
    return QStringLiteral("yaml_query");
}

QString YamlQueryTool::description() const
{
    return QStringLiteral(
        "Select a value from a YAML document with a dotted path such as "
        "`services.web.image`, `items[0].name` or `metadata.labels`. Provide the "
        "document inline as `yaml` or as a UTF-8 file in `path` (at most 5 MiB) "
        "inside $HOME or /tmp. Supports block and flow mappings and sequences, "
        "quoted and plain scalars, block scalars (| and >), comments and typed "
        "scalars (numbers, booleans, null). Anchors, aliases, tags, tabs and "
        "multiple documents are not supported.");
}

QJsonObject YamlQueryTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(
        QStringLiteral("yaml"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Inline YAML document. Provide exactly one of yaml or path.")}});
    properties.insert(
        QStringLiteral("path"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Path to a UTF-8 YAML file inside $HOME or /tmp.")}});
    properties.insert(
        QStringLiteral("query"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Dotted path such as `services.web.image` or "
                            "`items[0].name`. Empty selects the whole document.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray());
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int YamlQueryTool::timeoutMs() const
{
    return 5000;
}

void YamlQueryTool::run(const QJsonObject &arguments,
                        std::function<void(const ToolResult &)> done)
{
    const QString yamlInput = arguments.value(QStringLiteral("yaml")).toString();
    const QString pathInput = arguments.value(QStringLiteral("path")).toString();
    const bool hasYaml = !yamlInput.isEmpty();
    const bool hasPath = !pathInput.isEmpty();
    if (hasYaml && hasPath) {
        done(ToolResult{false, {},
                        QStringLiteral("provide exactly one of yaml or path")});
        return;
    }
    if (!hasYaml && !hasPath) {
        done(ToolResult{false, {},
                        QStringLiteral("provide one of yaml or path")});
        return;
    }

    QString document;
    if (hasPath) {
        QString error;
        const QString abs = FsPath::resolve(pathInput, &error);
        if (!error.isEmpty()) {
            done(ToolResult{false, {}, error});
            return;
        }
        const QString display = FsPath::displayPath(abs);
        const QFileInfo info(abs);
        if (!info.exists()) {
            done(ToolResult{false, {},
                            QStringLiteral("cannot read %1: no such file: %2")
                                .arg(display, display)});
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
                            QStringLiteral("cannot read %1: %2")
                                .arg(display, file.errorString())});
            return;
        }
        const QByteArray bytes = file.readAll();
        if (bytes.left(kMaxBinaryProbe).contains('\0')) {
            done(ToolResult{false, {},
                            QStringLiteral("binary file: %1").arg(display)});
            return;
        }
        document = QString::fromUtf8(bytes);
    } else {
        document = yamlInput;
    }

    YamlParser parser(document);
    QJsonValue root;
    if (!parser.parse(&root)) {
        done(ToolResult{false, {}, parser.error()});
        return;
    }

    const QString query = arguments.value(QStringLiteral("query")).toString();
    QVector<Step> steps;
    if (!query.isEmpty() && !parseQuery(query, &steps)) {
        done(ToolResult{false, {}, QStringLiteral("invalid query: %1").arg(query)});
        return;
    }

    QJsonValue current = root;
    for (const Step &step : steps) {
        if (step.isIndex) {
            if (!current.isArray() || step.index < 0
                || step.index >= current.toArray().size()) {
                done(ToolResult{false, {},
                                QStringLiteral("%1 does not exist in the document")
                                    .arg(query)});
                return;
            }
            current = current.toArray().at(step.index);
        } else {
            if (!current.isObject() || !current.toObject().contains(step.key)) {
                done(ToolResult{false, {},
                                QStringLiteral("%1 does not exist in the document")
                                    .arg(query)});
                return;
            }
            current = current.toObject().value(step.key);
        }
    }

    done(ToolResult{true, truncateOutput(renderValue(current)), {}});
}

void YamlQueryTool::cancel()
{
}
