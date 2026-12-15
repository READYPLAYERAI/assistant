#include "TextCodecTool.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QStringList>
#include <QUrl>
#include <QUuid>

namespace {

bool isHexDigit(QChar c)
{
    return (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
        || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))
        || (c >= QLatin1Char('A') && c <= QLatin1Char('F'));
}

bool isBase64Char(QChar c)
{
    return (c >= QLatin1Char('A') && c <= QLatin1Char('Z'))
        || (c >= QLatin1Char('a') && c <= QLatin1Char('z'))
        || (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
        || c == QLatin1Char('+') || c == QLatin1Char('/');
}

// Validates strictly standard base64 and writes a padded form suitable for
// QByteArray::fromBase64 into `paddedOut`.
bool isValidBase64(const QString &input, QString *paddedOut)
{
    QString s = input;
    bool seenPadding = false;
    for (const QChar c : s) {
        if (c == QLatin1Char('=')) {
            seenPadding = true;
        } else if (isBase64Char(c)) {
            if (seenPadding)
                return false;
        } else {
            return false;
        }
    }

    if (s.size() % 4 == 1)
        return false;

    if (seenPadding) {
        if (s.size() % 4 != 0)
            return false;
        int pad = 0;
        while (pad < s.size() && s.at(s.size() - 1 - pad) == QLatin1Char('='))
            ++pad;
        if (pad < 1 || pad > 2)
            return false;
    } else {
        while (s.size() % 4 != 0)
            s.append(QLatin1Char('='));
    }

    *paddedOut = s;
    return true;
}

bool isValidPercentEncoding(const QString &s)
{
    for (int i = 0; i < s.size(); ++i) {
        if (s.at(i) == QLatin1Char('%')) {
            if (i + 2 >= s.size())
                return false;
            if (!isHexDigit(s.at(i + 1)) || !isHexDigit(s.at(i + 2)))
                return false;
            i += 2;
        }
    }
    return true;
}

} // namespace

QString TextCodecTool::name() const
{
    return QStringLiteral("text_codec");
}

QString TextCodecTool::description() const
{
    return QStringLiteral(
        "Encode, decode and hash text. Operations: base64_encode, base64_decode, "
        "url_encode, url_decode, hex_encode, hex_decode, sha256, sha1, sha512, md5, "
        "uuid. For every operation except uuid, `text` is required (it may be empty "
        "for hashing/encoding). Decoding operations return UTF-8 text.");
}

QJsonObject TextCodecTool::parameterSchema() const
{
    QJsonObject properties;

    properties.insert(
        QStringLiteral("operation"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Operation to perform, for example \"base64_encode\" or "
                            "\"sha256\".")},
            {QStringLiteral("enum"),
             QJsonArray{QStringLiteral("base64_encode"), QStringLiteral("base64_decode"),
                        QStringLiteral("url_encode"), QStringLiteral("url_decode"),
                        QStringLiteral("hex_encode"), QStringLiteral("hex_decode"),
                        QStringLiteral("sha256"), QStringLiteral("sha1"),
                        QStringLiteral("sha512"), QStringLiteral("md5"),
                        QStringLiteral("uuid")}}});

    properties.insert(
        QStringLiteral("text"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Text to process. Required for every operation except "
                            "\"uuid\"; may be empty for hashing/encoding.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("operation")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int TextCodecTool::timeoutMs() const
{
    return 5000;
}

void TextCodecTool::run(const QJsonObject &arguments,
                        std::function<void(const ToolResult &)> done)
{
    static const QStringList kOperations{
        QStringLiteral("base64_encode"), QStringLiteral("base64_decode"),
        QStringLiteral("url_encode"),    QStringLiteral("url_decode"),
        QStringLiteral("hex_encode"),    QStringLiteral("hex_decode"),
        QStringLiteral("sha256"),        QStringLiteral("sha1"),
        QStringLiteral("sha512"),        QStringLiteral("md5"),
        QStringLiteral("uuid")};

    const QString operation = arguments.value(QStringLiteral("operation")).toString();
    if (operation.isEmpty() || !kOperations.contains(operation)) {
        done(ToolResult{false, {},
                        QStringLiteral("unknown operation \"%1\"").arg(operation)});
        return;
    }

    if (operation != QStringLiteral("uuid")) {
        const QJsonValue textValue = arguments.value(QStringLiteral("text"));
        if (textValue.isUndefined() || textValue.isNull()) {
            done(ToolResult{false, {}, QStringLiteral("text is required")});
            return;
        }
    }

    const QString text = arguments.value(QStringLiteral("text")).toString();

    if (operation == QStringLiteral("base64_encode")) {
        done(ToolResult{true, QString::fromLatin1(text.toUtf8().toBase64()), {}});
        return;
    }

    if (operation == QStringLiteral("base64_decode")) {
        QString padded;
        if (!isValidBase64(text.trimmed(), &padded)) {
            done(ToolResult{false, {}, QStringLiteral("invalid base64 input")});
            return;
        }
        const QByteArray bytes = QByteArray::fromBase64(padded.toLatin1());
        done(ToolResult{true, QString::fromUtf8(bytes), {}});
        return;
    }

    if (operation == QStringLiteral("url_encode")) {
        done(ToolResult{true, QString::fromLatin1(QUrl::toPercentEncoding(text)), {}});
        return;
    }

    if (operation == QStringLiteral("url_decode")) {
        QString s = text;
        s.replace(QLatin1Char('+'), QLatin1Char(' '));
        if (!isValidPercentEncoding(s)) {
            done(ToolResult{false, {}, QStringLiteral("invalid percent-encoding")});
            return;
        }
        done(ToolResult{true, QUrl::fromPercentEncoding(s.toUtf8()), {}});
        return;
    }

    if (operation == QStringLiteral("hex_encode")) {
        done(ToolResult{true, QString::fromLatin1(text.toUtf8().toHex()), {}});
        return;
    }

    if (operation == QStringLiteral("hex_decode")) {
        const QString s = text.trimmed();
        bool valid = s.size() % 2 == 0;
        if (valid) {
            for (const QChar c : s) {
                if (!isHexDigit(c)) {
                    valid = false;
                    break;
                }
            }
        }
        if (!valid) {
            done(ToolResult{false, {}, QStringLiteral("invalid hex input")});
            return;
        }
        done(ToolResult{true, QString::fromUtf8(QByteArray::fromHex(s.toLatin1())), {}});
        return;
    }

    if (operation == QStringLiteral("uuid")) {
        done(ToolResult{true, QUuid::createUuid().toString(QUuid::WithoutBraces), {}});
        return;
    }

    QCryptographicHash::Algorithm algorithm = QCryptographicHash::Sha256;
    if (operation == QStringLiteral("sha1"))
        algorithm = QCryptographicHash::Sha1;
    else if (operation == QStringLiteral("sha512"))
        algorithm = QCryptographicHash::Sha512;
    else if (operation == QStringLiteral("md5"))
        algorithm = QCryptographicHash::Md5;

    const QByteArray digest = QCryptographicHash::hash(text.toUtf8(), algorithm);
    done(ToolResult{true, QString::fromLatin1(digest.toHex()), {}});
}

void TextCodecTool::cancel()
{
}
