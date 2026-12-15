#include "TextStatsTool.h"

#include "FsPath.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <cmath>

namespace {

constexpr qint64 kMaxFileSize = 5 * 1024 * 1024;
constexpr qint64 kMaxBinaryProbe = 8192;

// Reads the shared text input: exactly one of `text` (inline) or `path` (a
// UTF-8 file inside $HOME or /tmp). Returns false and fills *error on rejection.
bool readInput(const QJsonObject &arguments, QString *text, QString *error)
{
    const bool hasText =
        arguments.contains(QStringLiteral("text"))
        && arguments.value(QStringLiteral("text")).isString();
    const bool hasPath =
        !arguments.value(QStringLiteral("path")).toString().trimmed().isEmpty();

    if (hasText && hasPath) {
        *error = QStringLiteral("provide exactly one of text or path");
        return false;
    }
    if (!hasText && !hasPath) {
        *error = QStringLiteral("provide one of text or path");
        return false;
    }

    if (hasText) {
        *text = arguments.value(QStringLiteral("text")).toString();
        return true;
    }

    const QString input = arguments.value(QStringLiteral("path")).toString();
    QString resolveError;
    const QString abs = FsPath::resolve(input, &resolveError);
    if (!resolveError.isEmpty()) {
        *error = resolveError;
        return false;
    }

    const QString display = FsPath::displayPath(abs);
    const QFileInfo info(abs);
    if (!info.exists()) {
        *error = QStringLiteral("cannot read %1: no such file: %2").arg(display, display);
        return false;
    }
    if (info.size() > kMaxFileSize) {
        *error = display + QStringLiteral(" is larger than 5 MiB");
        return false;
    }

    QFile file(abs);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot read %1: %2").arg(display, file.errorString());
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (bytes.left(kMaxBinaryProbe).contains('\0')) {
        *error = QStringLiteral("binary file: %1").arg(display);
        return false;
    }
    *text = QString::fromUtf8(bytes);
    return true;
}

int countWords(const QString &text)
{
    return text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts).size();
}

int countLines(const QString &text)
{
    if (text.isEmpty())
        return 0;
    return text.count(QLatin1Char('\n')) + (text.endsWith(QLatin1Char('\n')) ? 0 : 1);
}

int countParagraphs(const QString &text)
{
    int paragraphs = 0;
    bool inParagraph = false;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.trimmed().isEmpty()) {
            inParagraph = false;
        } else if (!inParagraph) {
            ++paragraphs;
            inParagraph = true;
        }
    }
    return paragraphs;
}

int longestLine(const QString &text)
{
    int longest = 0;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines)
        longest = qMax(longest, static_cast<int>(line.size()));
    return longest;
}

int countTokens(const QString &text)
{
    const int words = countWords(text);
    const double characters = text.size();
    return qMax(static_cast<int>(std::ceil(characters / 4.0)), words);
}

} // namespace

QString TextStatsTool::name() const
{
    return QStringLiteral("text_stats");
}

QString TextStatsTool::description() const
{
    return QStringLiteral(
        "Report character, word, line and byte counts for text, plus an approximate "
        "token count. Provide the text inline as `text` or as a UTF-8 file in `path` "
        "(at most 5 MiB) inside $HOME or /tmp.");
}

QJsonObject TextStatsTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(
        QStringLiteral("text"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Inline text. Provide exactly one of text or path.")}});
    properties.insert(
        QStringLiteral("path"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Path to a UTF-8 text file inside $HOME or /tmp.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray());
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int TextStatsTool::timeoutMs() const
{
    return 5000;
}

void TextStatsTool::run(const QJsonObject &arguments,
                        std::function<void(const ToolResult &)> done)
{
    QString text;
    QString error;
    if (!readInput(arguments, &text, &error)) {
        done(ToolResult{false, {}, error});
        return;
    }

    int noWhitespace = 0;
    for (const QChar &character : text) {
        if (!character.isSpace())
            ++noWhitespace;
    }

    QStringList lines;
    lines.append(QStringLiteral("characters: %1").arg(text.size()));
    lines.append(QStringLiteral("characters (no whitespace): %1").arg(noWhitespace));
    lines.append(QStringLiteral("words: %1").arg(countWords(text)));
    lines.append(QStringLiteral("lines: %1").arg(countLines(text)));
    lines.append(QStringLiteral("paragraphs: %1").arg(countParagraphs(text)));
    lines.append(QStringLiteral("longest line: %1 characters").arg(longestLine(text)));
    lines.append(QStringLiteral("bytes (UTF-8): %1").arg(text.toUtf8().size()));
    lines.append(QStringLiteral("tokens (approx): %1").arg(countTokens(text)));
    done(ToolResult{true, lines.join(QLatin1Char('\n')), {}});
}

void TextStatsTool::cancel()
{
}
