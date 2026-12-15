#include "TomlQueryTool.h"

#include "FsPath.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QSharedPointer>
#include <QString>
#include <QStringList>
#include <QVector>

#include <limits>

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

struct TomlTable {
    QMap<QString, QJsonValue> values;
    QMap<QString, QSharedPointer<TomlTable>> tables;
    QMap<QString, QVector<QSharedPointer<TomlTable>>> arrays;
};

QJsonValue toJsonValue(const TomlTable &table)
{
    QJsonObject object;
    for (auto it = table.values.constBegin(); it != table.values.constEnd(); ++it)
        object.insert(it.key(), it.value());
    for (auto it = table.tables.constBegin(); it != table.tables.constEnd(); ++it)
        object.insert(it.key(), toJsonValue(*it.value()));
    for (auto it = table.arrays.constBegin(); it != table.arrays.constEnd(); ++it) {
        QJsonArray array;
        for (const QSharedPointer<TomlTable> &entry : it.value())
            array.append(toJsonValue(*entry));
        object.insert(it.key(), array);
    }
    return object;
}

bool matchesFull(const QString &pattern, const QString &text)
{
    const QRegularExpression expression(pattern);
    const QRegularExpressionMatch match = expression.match(
        text, 0, QRegularExpression::NormalMatch,
        QRegularExpression::AnchorAtOffsetMatchOption);
    return match.hasMatch() && match.capturedLength() == text.size();
}

bool isValueDelimiter(QChar character)
{
    return character.isSpace() || character == QLatin1Char(',')
        || character == QLatin1Char(']') || character == QLatin1Char('}')
        || character == QLatin1Char('#');
}

class TomlParser {
public:
    explicit TomlParser(const QString &text) : m_text(text) {}

    bool parse(QJsonValue *out)
    {
        m_current = &m_root;
        while (true) {
            skipWhitespaceComments();
            if (atEnd())
                break;
            const bool ok = peek() == QLatin1Char('[') ? parseTableHeader()
                                                       : parseAssignment();
            if (!ok)
                return false;
            if (!expectLineEnd())
                return false;
        }
        *out = toJsonValue(m_root);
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

    void advance()
    {
        if (atEnd())
            return;
        const QChar character = m_text.at(m_pos++);
        if (character == QLatin1Char('\n'))
            ++m_line;
    }

    void advanceBy(int count)
    {
        for (int i = 0; i < count; ++i)
            advance();
    }

    void skipHorizontal()
    {
        while (!atEnd()) {
            const QChar character = peek();
            if (character == QLatin1Char(' ') || character == QLatin1Char('\t')
                || character == QLatin1Char('\r')) {
                advance();
            } else {
                break;
            }
        }
    }

    void skipComment()
    {
        while (!atEnd() && peek() != QLatin1Char('\n'))
            advance();
    }

    void skipWhitespaceComments()
    {
        while (!atEnd()) {
            const QChar character = peek();
            if (character == QLatin1Char(' ') || character == QLatin1Char('\t')
                || character == QLatin1Char('\r') || character == QLatin1Char('\n')) {
                advance();
            } else if (character == QLatin1Char('#')) {
                skipComment();
            } else {
                break;
            }
        }
    }

    bool expectLineEnd()
    {
        skipHorizontal();
        if (atEnd())
            return true;
        if (peek() == QLatin1Char('#'))
            skipComment();
        if (atEnd())
            return true;
        if (peek() == QLatin1Char('\r')) {
            advance();
            if (peek() == QLatin1Char('\n'))
                advance();
            return true;
        }
        if (peek() == QLatin1Char('\n')) {
            advance();
            return true;
        }
        setError(QStringLiteral("expected end of line"));
        return false;
    }

    void setError(const QString &reason)
    {
        if (m_error.isEmpty()) {
            m_error = QStringLiteral("invalid TOML at line %1: %2")
                          .arg(m_line)
                          .arg(reason);
        }
    }

    bool isBareKeyCharacter(QChar character) const
    {
        return (character >= QLatin1Char('A') && character <= QLatin1Char('Z'))
            || (character >= QLatin1Char('a') && character <= QLatin1Char('z'))
            || (character >= QLatin1Char('0') && character <= QLatin1Char('9'))
            || character == QLatin1Char('_') || character == QLatin1Char('-');
    }

    TomlTable *resolveTable(const QStringList &segments, bool create)
    {
        TomlTable *table = &m_root;
        for (const QString &segment : segments) {
            if (table->tables.contains(segment)) {
                table = table->tables.value(segment).data();
                continue;
            }
            if (table->values.contains(segment) || table->arrays.contains(segment)) {
                setError(QStringLiteral("duplicate key ") + segment);
                return nullptr;
            }
            if (!create)
                return nullptr;
            QSharedPointer<TomlTable> child = QSharedPointer<TomlTable>::create();
            table->tables.insert(segment, child);
            table = child.data();
        }
        return table;
    }

    bool parseTableHeader()
    {
        advance();
        bool isArray = false;
        if (peek() == QLatin1Char('[')) {
            isArray = true;
            advance();
        }

        QStringList segments;
        if (!parseKeyPath(&segments))
            return false;

        skipHorizontal();
        if (peek() != QLatin1Char(']')) {
            setError(QStringLiteral("expected ']' in table header"));
            return false;
        }
        advance();
        if (isArray) {
            if (peek() != QLatin1Char(']')) {
                setError(QStringLiteral("expected ']]' in table header"));
                return false;
            }
            advance();
        }

        if (isArray) {
            const QStringList parentSegments = segments.mid(0, segments.size() - 1);
            TomlTable *parent = resolveTable(parentSegments, true);
            if (!parent)
                return false;
            const QString key = segments.last();
            if (parent->values.contains(key) || parent->tables.contains(key)) {
                setError(QStringLiteral("duplicate key ")
                         + segments.join(QLatin1Char('.')));
                return false;
            }
            QSharedPointer<TomlTable> table = QSharedPointer<TomlTable>::create();
            parent->arrays[key].append(table);
            m_current = table.data();
        } else {
            TomlTable *table = resolveTable(segments, true);
            if (!table)
                return false;
            const QString dotted = segments.join(QLatin1Char('.'));
            if (m_declared.contains(dotted)) {
                setError(QStringLiteral("duplicate key ") + dotted);
                return false;
            }
            m_declared.insert(dotted);
            m_current = table;
        }
        return true;
    }

    bool parseAssignment()
    {
        QStringList segments;
        if (!parseKeyPath(&segments))
            return false;
        skipHorizontal();
        if (peek() != QLatin1Char('=')) {
            setError(QStringLiteral("expected '=' after key"));
            return false;
        }
        advance();

        QJsonValue value;
        if (!parseValue(&value))
            return false;
        return assignValue(m_current, segments, value);
    }

    bool assignValue(TomlTable *table, const QStringList &segments,
                     const QJsonValue &value)
    {
        TomlTable *target = table;
        for (int i = 0; i + 1 < segments.size(); ++i) {
            const QString &segment = segments.at(i);
            if (target->tables.contains(segment)) {
                target = target->tables.value(segment).data();
            } else if (target->values.contains(segment)
                       || target->arrays.contains(segment)) {
                setError(QStringLiteral("duplicate key ")
                         + segments.join(QLatin1Char('.')));
                return false;
            } else {
                QSharedPointer<TomlTable> child = QSharedPointer<TomlTable>::create();
                target->tables.insert(segment, child);
                target = child.data();
            }
        }

        const QString last = segments.last();
        if (target->values.contains(last) || target->tables.contains(last)
            || target->arrays.contains(last)) {
            setError(QStringLiteral("duplicate key ")
                     + segments.join(QLatin1Char('.')));
            return false;
        }
        target->values.insert(last, value);
        return true;
    }

    bool parseKeyPath(QStringList *segments)
    {
        skipHorizontal();
        while (true) {
            QString segment;
            if (!parseKeySegment(&segment))
                return false;
            segments->append(segment);
            skipHorizontal();
            if (peek() == QLatin1Char('.')) {
                advance();
                skipHorizontal();
                continue;
            }
            break;
        }
        return true;
    }

    bool parseKeySegment(QString *out)
    {
        if (peek() == QLatin1Char('"')) {
            QJsonValue value;
            if (!parseBasicString(&value))
                return false;
            *out = value.toString();
            return true;
        }
        if (peek() == QLatin1Char('\'')) {
            QJsonValue value;
            if (!parseLiteralString(&value))
                return false;
            *out = value.toString();
            return true;
        }

        QString segment;
        while (!atEnd() && isBareKeyCharacter(peek())) {
            segment.append(peek());
            advance();
        }
        if (segment.isEmpty()) {
            setError(QStringLiteral("expected a key"));
            return false;
        }
        *out = segment;
        return true;
    }

    bool parseValue(QJsonValue *out)
    {
        skipWhitespaceComments();
        if (atEnd()) {
            setError(QStringLiteral("expected a value"));
            return false;
        }
        const QChar character = peek();
        if (character == QLatin1Char('"')) {
            if (peek(1) == QLatin1Char('"') && peek(2) == QLatin1Char('"'))
                return parseMultilineBasic(out);
            return parseBasicString(out);
        }
        if (character == QLatin1Char('\'')) {
            if (peek(1) == QLatin1Char('\'') && peek(2) == QLatin1Char('\''))
                return parseMultilineLiteral(out);
            return parseLiteralString(out);
        }
        if (character == QLatin1Char('['))
            return parseArray(out);
        if (character == QLatin1Char('{'))
            return parseInlineTable(out);
        return parseBareValue(out);
    }

    bool tryToken(const QString &pattern, QString *token)
    {
        const QRegularExpression expression(pattern);
        const QRegularExpressionMatch match = expression.match(
            m_text, m_pos, QRegularExpression::NormalMatch,
            QRegularExpression::AnchorAtOffsetMatchOption);
        if (!match.hasMatch())
            return false;
        const QString captured = match.captured(0);
        const int after = m_pos + captured.size();
        if (after < m_text.size() && !isValueDelimiter(m_text.at(after)))
            return false;
        advanceBy(captured.size());
        *token = captured;
        return true;
    }

    QString readBareToken()
    {
        QString token;
        while (!atEnd() && !isValueDelimiter(peek())) {
            token.append(peek());
            advance();
        }
        return token;
    }

    bool parseBareValue(QJsonValue *out)
    {
        QString token;
        if (tryToken(QStringLiteral("\\d{4}-\\d{2}-\\d{2}([Tt ]\\d{2}:\\d{2}:\\d{2}"
                                    "(\\.\\d+)?([Zz]|[+-]\\d{2}:\\d{2})?)?"
                                    "|\\d{2}:\\d{2}:\\d{2}(\\.\\d+)?"),
                     &token)) {
            *out = token;
            return true;
        }

        token = readBareToken();
        if (token.isEmpty()) {
            setError(QStringLiteral("expected a value"));
            return false;
        }
        if (token == QStringLiteral("true")) {
            *out = true;
            return true;
        }
        if (token == QStringLiteral("false")) {
            *out = false;
            return true;
        }
        if (parseNumberToken(token, out))
            return true;

        setError(QStringLiteral("unexpected value ") + token);
        return false;
    }

    bool parseNumberToken(const QString &token, QJsonValue *out)
    {
        if (matchesFull(QStringLiteral("[+-]?(inf|nan)"), token)) {
            const bool negative = token.startsWith(QLatin1Char('-'));
            if (token.contains(QStringLiteral("nan"))) {
                *out = std::numeric_limits<double>::quiet_NaN();
            } else {
                const double infinity = std::numeric_limits<double>::infinity();
                *out = negative ? -infinity : infinity;
            }
            return true;
        }

        if (matchesFull(QStringLiteral("[+-]?(0x[0-9A-Fa-f_]+|0o[0-7_]+|0b[01_]+"
                                       "|[0-9][0-9_]*)"),
                        token)) {
            QString digits = token;
            digits.remove(QLatin1Char('_'));
            bool negative = false;
            if (digits.startsWith(QLatin1Char('+'))
                || digits.startsWith(QLatin1Char('-'))) {
                negative = digits.startsWith(QLatin1Char('-'));
                digits = digits.mid(1);
            }
            int base = 10;
            if (digits.startsWith(QStringLiteral("0x"))
                || digits.startsWith(QStringLiteral("0X"))) {
                base = 16;
                digits = digits.mid(2);
            } else if (digits.startsWith(QStringLiteral("0o"))
                       || digits.startsWith(QStringLiteral("0O"))) {
                base = 8;
                digits = digits.mid(2);
            } else if (digits.startsWith(QStringLiteral("0b"))
                       || digits.startsWith(QStringLiteral("0B"))) {
                base = 2;
                digits = digits.mid(2);
            }
            bool ok = false;
            const qlonglong value = digits.toLongLong(&ok, base);
            if (!ok)
                return false;
            *out = double(negative ? -value : value);
            return true;
        }

        if (matchesFull(QStringLiteral("[+-]?(([0-9][0-9_]*)?\\.[0-9][0-9_]*"
                                       "([eE][+-]?[0-9]+)?"
                                       "|[0-9][0-9_]*[eE][+-]?[0-9]+)"),
                        token)) {
            QString digits = token;
            digits.remove(QLatin1Char('_'));
            bool ok = false;
            const double value = digits.toDouble(&ok);
            if (!ok)
                return false;
            *out = value;
            return true;
        }

        return false;
    }

    bool parseEscape(QString *out)
    {
        advance();
        if (atEnd()) {
            setError(QStringLiteral("unterminated string"));
            return false;
        }
        const QChar character = peek();
        advance();
        switch (character.unicode()) {
        case 'b':
            out->append(QLatin1Char('\b'));
            return true;
        case 't':
            out->append(QLatin1Char('\t'));
            return true;
        case 'n':
            out->append(QLatin1Char('\n'));
            return true;
        case 'f':
            out->append(QLatin1Char('\f'));
            return true;
        case 'r':
            out->append(QLatin1Char('\r'));
            return true;
        case '"':
            out->append(QLatin1Char('"'));
            return true;
        case '\\':
            out->append(QLatin1Char('\\'));
            return true;
        case 'u':
            return parseUnicodeEscape(4, out);
        case 'U':
            return parseUnicodeEscape(8, out);
        default:
            setError(QStringLiteral("invalid escape sequence"));
            return false;
        }
    }

    bool parseUnicodeEscape(int count, QString *out)
    {
        uint code = 0;
        for (int i = 0; i < count; ++i) {
            if (atEnd()) {
                setError(QStringLiteral("unterminated string"));
                return false;
            }
            const int digit = hexDigit(peek());
            if (digit < 0) {
                setError(QStringLiteral("invalid unicode escape"));
                return false;
            }
            code = code * 16 + static_cast<uint>(digit);
            advance();
        }
        if (code > 0x10FFFF) {
            setError(QStringLiteral("invalid unicode escape"));
            return false;
        }
        if (code <= 0xFFFF) {
            out->append(QChar(static_cast<ushort>(code)));
        } else {
            const uint value = code - 0x10000;
            out->append(QChar(static_cast<ushort>(0xD800 + (value >> 10))));
            out->append(QChar(static_cast<ushort>(0xDC00 + (value & 0x3FF))));
        }
        return true;
    }

    int hexDigit(QChar character) const
    {
        if (character >= QLatin1Char('0') && character <= QLatin1Char('9'))
            return character.unicode() - '0';
        if (character >= QLatin1Char('a') && character <= QLatin1Char('f'))
            return character.unicode() - 'a' + 10;
        if (character >= QLatin1Char('A') && character <= QLatin1Char('F'))
            return character.unicode() - 'A' + 10;
        return -1;
    }

    bool parseBasicString(QJsonValue *out)
    {
        advance();
        QString text;
        while (true) {
            if (atEnd()) {
                setError(QStringLiteral("unterminated string"));
                return false;
            }
            const QChar character = peek();
            if (character == QLatin1Char('"')) {
                advance();
                break;
            }
            if (character == QLatin1Char('\n') || character == QLatin1Char('\r')) {
                setError(QStringLiteral("unterminated string"));
                return false;
            }
            if (character == QLatin1Char('\\')) {
                if (!parseEscape(&text))
                    return false;
                continue;
            }
            text.append(character);
            advance();
        }
        *out = text;
        return true;
    }

    bool parseLiteralString(QJsonValue *out)
    {
        advance();
        QString text;
        while (true) {
            if (atEnd()) {
                setError(QStringLiteral("unterminated string"));
                return false;
            }
            const QChar character = peek();
            if (character == QLatin1Char('\'')) {
                advance();
                break;
            }
            if (character == QLatin1Char('\n') || character == QLatin1Char('\r')) {
                setError(QStringLiteral("unterminated string"));
                return false;
            }
            text.append(character);
            advance();
        }
        *out = text;
        return true;
    }

    void stripLeadingNewline()
    {
        if (peek() == QLatin1Char('\r')) {
            advance();
            if (peek() == QLatin1Char('\n'))
                advance();
        } else if (peek() == QLatin1Char('\n')) {
            advance();
        }
    }

    bool parseMultilineBasic(QJsonValue *out)
    {
        advance();
        advance();
        advance();
        stripLeadingNewline();
        QString text;
        while (true) {
            if (atEnd()) {
                setError(QStringLiteral("unterminated string"));
                return false;
            }
            if (peek() == QLatin1Char('"') && peek(1) == QLatin1Char('"')
                && peek(2) == QLatin1Char('"')) {
                advance();
                advance();
                advance();
                break;
            }
            if (peek() == QLatin1Char('\\')) {
                const int savedPos = m_pos;
                const int savedLine = m_line;
                advance();
                while (!atEnd()
                       && (peek() == QLatin1Char(' ') || peek() == QLatin1Char('\t'))) {
                    advance();
                }
                if (peek() == QLatin1Char('\r') || peek() == QLatin1Char('\n')) {
                    if (peek() == QLatin1Char('\r'))
                        advance();
                    if (peek() == QLatin1Char('\n'))
                        advance();
                    while (!atEnd()) {
                        const QChar character = peek();
                        if (character == QLatin1Char(' ')
                            || character == QLatin1Char('\t')
                            || character == QLatin1Char('\r')
                            || character == QLatin1Char('\n')) {
                            advance();
                        } else {
                            break;
                        }
                    }
                    continue;
                }
                m_pos = savedPos;
                m_line = savedLine;
                if (!parseEscape(&text))
                    return false;
                continue;
            }
            text.append(peek());
            advance();
        }
        *out = text;
        return true;
    }

    bool parseMultilineLiteral(QJsonValue *out)
    {
        advance();
        advance();
        advance();
        stripLeadingNewline();
        QString text;
        while (true) {
            if (atEnd()) {
                setError(QStringLiteral("unterminated string"));
                return false;
            }
            if (peek() == QLatin1Char('\'') && peek(1) == QLatin1Char('\'')
                && peek(2) == QLatin1Char('\'')) {
                advance();
                advance();
                advance();
                break;
            }
            text.append(peek());
            advance();
        }
        *out = text;
        return true;
    }

    bool parseArray(QJsonValue *out)
    {
        advance();
        QJsonArray array;
        skipWhitespaceComments();
        if (peek() == QLatin1Char(']')) {
            advance();
            *out = array;
            return true;
        }
        while (true) {
            QJsonValue value;
            if (!parseValue(&value))
                return false;
            array.append(value);
            skipWhitespaceComments();
            if (peek() == QLatin1Char(',')) {
                advance();
                skipWhitespaceComments();
                if (peek() == QLatin1Char(']')) {
                    advance();
                    break;
                }
                continue;
            }
            if (peek() == QLatin1Char(']')) {
                advance();
                break;
            }
            setError(QStringLiteral("expected ',' or ']' in array"));
            return false;
        }
        *out = array;
        return true;
    }

    bool parseInlineTable(QJsonValue *out)
    {
        advance();
        TomlTable table;
        skipWhitespaceComments();
        if (peek() == QLatin1Char('}')) {
            advance();
            *out = toJsonValue(table);
            return true;
        }
        while (true) {
            QStringList segments;
            if (!parseKeyPath(&segments))
                return false;
            skipHorizontal();
            if (peek() != QLatin1Char('=')) {
                setError(QStringLiteral("expected '=' after key"));
                return false;
            }
            advance();
            QJsonValue value;
            if (!parseValue(&value))
                return false;
            if (!assignValue(&table, segments, value))
                return false;
            skipWhitespaceComments();
            if (peek() == QLatin1Char(',')) {
                advance();
                skipWhitespaceComments();
                if (peek() == QLatin1Char('}')) {
                    advance();
                    break;
                }
                continue;
            }
            if (peek() == QLatin1Char('}')) {
                advance();
                break;
            }
            setError(QStringLiteral("expected ',' or '}' in inline table"));
            return false;
        }
        *out = toJsonValue(table);
        return true;
    }

    QString m_text;
    int m_pos = 0;
    int m_line = 1;
    QString m_error;
    TomlTable m_root;
    TomlTable *m_current = nullptr;
    QSet<QString> m_declared;
};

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

} // namespace

QString TomlQueryTool::name() const
{
    return QStringLiteral("toml_query");
}

QString TomlQueryTool::description() const
{
    return QStringLiteral(
        "Select a value from a TOML document with a dotted path such as `package.name`, "
        "`servers[0].host` or `tool.poetry.dependencies`. Provide the document inline as "
        "`toml` or as a UTF-8 file in `path` (at most 5 MiB) inside $HOME or /tmp. "
        "Supports tables, arrays of tables, dotted and quoted keys, arrays, inline "
        "tables, strings, integers, floats, booleans and date-times; comments are "
        "ignored.");
}

QJsonObject TomlQueryTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(
        QStringLiteral("toml"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Inline TOML document. Provide exactly one of toml or path.")}});
    properties.insert(
        QStringLiteral("path"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Path to a UTF-8 TOML file inside $HOME or /tmp.")}});
    properties.insert(
        QStringLiteral("query"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Dotted path such as `package.name` or `servers[0].host`. "
                            "Empty selects the whole document.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray());
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int TomlQueryTool::timeoutMs() const
{
    return 5000;
}

void TomlQueryTool::run(const QJsonObject &arguments,
                        std::function<void(const ToolResult &)> done)
{
    const QString tomlInput = arguments.value(QStringLiteral("toml")).toString();
    const QString pathInput = arguments.value(QStringLiteral("path")).toString();
    const bool hasToml = !tomlInput.isEmpty();
    const bool hasPath = !pathInput.isEmpty();
    if (hasToml && hasPath) {
        done(ToolResult{false, {},
                        QStringLiteral("provide exactly one of toml or path")});
        return;
    }
    if (!hasToml && !hasPath) {
        done(ToolResult{false, {},
                        QStringLiteral("provide one of toml or path")});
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
        document = tomlInput;
    }

    TomlParser parser(document);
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
            if (!current.isObject()
                || !current.toObject().contains(step.key)) {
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

void TomlQueryTool::cancel()
{
}
