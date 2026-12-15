#include "XmlQueryTool.h"

#include "FsPath.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QXmlStreamReader>

#include <cmath>

namespace {

constexpr qint64 kMaxFileSize = 5 * 1024 * 1024;
constexpr qint64 kMaxBinaryProbe = 8192;
constexpr int kMaxRenderChars = 300;

struct XmlNode {
    QString name;
    QString text;
    QVector<QPair<QString, QString>> attributes;
    QVector<XmlNode> children;
};

struct Step {
    enum Kind { Element, Attribute, Text };
    Kind kind = Element;
    QString name;
    QString attribute;
    int index = -1;
};

bool isValidName(const QString &name)
{
    static const QRegularExpression expression(
        QStringLiteral("^[A-Za-z_][A-Za-z0-9_.-]*$"));
    return expression.match(name).hasMatch();
}

bool parseStep(const QString &segment, bool isLast, Step *step)
{
    if (isLast && segment.startsWith(QLatin1Char('@'))) {
        const QString name = segment.mid(1);
        if (!isValidName(name))
            return false;
        step->kind = Step::Attribute;
        step->attribute = name;
        return true;
    }
    if (isLast && segment == QStringLiteral("text()")) {
        step->kind = Step::Text;
        return true;
    }

    QString name = segment;
    int index = -1;
    const int bracket = segment.lastIndexOf(QLatin1Char('['));
    if (bracket >= 0) {
        if (!segment.endsWith(QLatin1Char(']')))
            return false;
        const QString inner = segment.mid(bracket + 1, segment.size() - bracket - 2);
        if (inner.isEmpty())
            return false;
        for (const QChar character : inner) {
            if (!character.isDigit())
                return false;
        }
        bool ok = false;
        index = inner.toInt(&ok);
        if (!ok || index < 1)
            return false;
        name = segment.left(bracket);
    }

    if (!isValidName(name))
        return false;
    step->kind = Step::Element;
    step->name = name;
    step->index = index;
    return true;
}

bool parseQuery(const QString &query, QVector<Step> *steps)
{
    QString remaining = query;
    if (remaining.startsWith(QLatin1Char('/')))
        remaining = remaining.mid(1);
    if (remaining.isEmpty())
        return true;

    const QStringList segments = remaining.split(QLatin1Char('/'));
    for (const QString &segment : segments) {
        if (segment.isEmpty())
            return false;
    }
    for (int i = 0; i < segments.size(); ++i) {
        Step step;
        if (!parseStep(segments.at(i), i == segments.size() - 1, &step))
            return false;
        steps->append(step);
    }
    return true;
}

XmlNode parseElement(QXmlStreamReader &reader)
{
    XmlNode node;
    node.name = reader.name().toString();
    const auto attributes = reader.attributes();
    for (const QXmlStreamAttribute &attribute : attributes) {
        node.attributes.append(
            {attribute.name().toString(), attribute.value().toString()});
    }

    while (!reader.atEnd()) {
        const QXmlStreamReader::TokenType token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            node.children.append(parseElement(reader));
        } else if (token == QXmlStreamReader::Characters) {
            node.text += reader.text().toString();
        } else if (token == QXmlStreamReader::EndElement
                   || token == QXmlStreamReader::Invalid) {
            break;
        }
    }
    return node;
}

QString normalizeText(const QString &text)
{
    QString out;
    bool pendingSpace = false;
    for (const QChar character : text) {
        if (character.isSpace()) {
            pendingSpace = true;
            continue;
        }
        if (pendingSpace && !out.isEmpty())
            out.append(QLatin1Char(' '));
        pendingSpace = false;
        out.append(character);
    }
    return out;
}

QString escapeXml(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar character : text) {
        switch (character.unicode()) {
        case '&':
            out += QStringLiteral("&amp;");
            break;
        case '<':
            out += QStringLiteral("&lt;");
            break;
        case '>':
            out += QStringLiteral("&gt;");
            break;
        case '"':
            out += QStringLiteral("&quot;");
            break;
        default:
            out += character;
            break;
        }
    }
    return out;
}

QString renderElementRaw(const XmlNode &node)
{
    QString out = QLatin1Char('<') + node.name;
    for (const QPair<QString, QString> &attribute : node.attributes) {
        out += QLatin1Char(' ') + attribute.first + QStringLiteral("=\"")
            + escapeXml(attribute.second) + QLatin1Char('"');
    }

    const QString text = normalizeText(node.text);
    if (node.children.isEmpty() && text.isEmpty()) {
        out += QStringLiteral("/>");
        return out;
    }

    out += QLatin1Char('>');
    out += escapeXml(text);
    for (const XmlNode &child : node.children)
        out += renderElementRaw(child);
    out += QStringLiteral("</") + node.name + QLatin1Char('>');
    return out;
}

QString renderElement(const XmlNode &node)
{
    const QString rendered = renderElementRaw(node);
    if (rendered.size() <= kMaxRenderChars)
        return rendered;
    return rendered.left(kMaxRenderChars) + QStringLiteral("…");
}

int parseMax(const QJsonObject &arguments, bool *ok)
{
    *ok = true;
    const QJsonValue value = arguments.value(QStringLiteral("max"));
    if (value.isUndefined())
        return 20;
    const double number = value.toDouble();
    if (!value.isDouble() || std::floor(number) != number || number < 1
        || number > 200) {
        *ok = false;
        return 0;
    }
    return static_cast<int>(number);
}

} // namespace

QString XmlQueryTool::name() const
{
    return QStringLiteral("xml_query");
}

QString XmlQueryTool::description() const
{
    return QStringLiteral(
        "Select elements, attributes or text from an XML document with a path such as "
        "`bookstore/book[2]/title`, `bookstore/book/@id` or "
        "`bookstore/book/title/text()`. Provide the document inline as `xml` or as a "
        "UTF-8 file in `path` (at most 5 MiB) inside $HOME or /tmp. Absolute paths "
        "(leading `/`), `//`, predicates other than `[n]`, namespaces and wildcards are "
        "not supported.");
}

QJsonObject XmlQueryTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(
        QStringLiteral("xml"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Inline XML document. Provide exactly one of xml or path.")}});
    properties.insert(
        QStringLiteral("path"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Path to a UTF-8 XML file inside $HOME or /tmp.")}});
    properties.insert(
        QStringLiteral("query"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Element path such as `root/child[2]`, optionally ending in "
                            "`@attribute` or `text()`. Empty selects the document "
                            "element.")}});
    properties.insert(
        QStringLiteral("max"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("integer")},
            {QStringLiteral("minimum"), 1},
            {QStringLiteral("maximum"), 200},
            {QStringLiteral("default"), 20},
            {QStringLiteral("description"), QStringLiteral("Maximum matches to return.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray());
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int XmlQueryTool::timeoutMs() const
{
    return 10000;
}

void XmlQueryTool::run(const QJsonObject &arguments,
                       std::function<void(const ToolResult &)> done)
{
    const QString xmlInput = arguments.value(QStringLiteral("xml")).toString();
    const QString pathInput = arguments.value(QStringLiteral("path")).toString();
    const bool hasXml = !xmlInput.isEmpty();
    const bool hasPath = !pathInput.isEmpty();
    if (hasXml && hasPath) {
        done(ToolResult{false, {},
                        QStringLiteral("provide exactly one of xml or path")});
        return;
    }
    if (!hasXml && !hasPath) {
        done(ToolResult{false, {},
                        QStringLiteral("provide one of xml or path")});
        return;
    }

    bool maxOk = false;
    const int max = parseMax(arguments, &maxOk);
    if (!maxOk) {
        done(ToolResult{false, {},
                        QStringLiteral("max must be an integer between 1 and 200")});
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
        document = xmlInput;
    }

    const QString query = arguments.value(QStringLiteral("query")).toString();
    QVector<Step> steps;
    if (!query.isEmpty() && !parseQuery(query, &steps)) {
        done(ToolResult{false, {}, QStringLiteral("invalid query: %1").arg(query)});
        return;
    }

    QXmlStreamReader reader(document);
    XmlNode root;
    bool found = false;
    while (!reader.atEnd()) {
        const QXmlStreamReader::TokenType token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            root = parseElement(reader);
            found = true;
            break;
        }
        if (token == QXmlStreamReader::Invalid)
            break;
    }
    if (reader.hasError()) {
        done(ToolResult{false, {},
                        QStringLiteral("invalid XML at line %1, column %2: %3")
                            .arg(reader.lineNumber())
                            .arg(reader.columnNumber() + 1)
                            .arg(reader.errorString())});
        return;
    }

    QVector<QString> matches;
    if (found && steps.isEmpty()) {
        matches.append(renderElement(root));
    } else if (found) {
        QVector<const XmlNode *> current;
        current.append(&root);
        for (int i = 0; i < steps.size(); ++i) {
            const Step &step = steps.at(i);
            const bool last = i == steps.size() - 1;
            if (last && step.kind == Step::Text) {
                for (const XmlNode *node : current)
                    matches.append(normalizeText(node->text));
                break;
            }
            if (last && step.kind == Step::Attribute) {
                for (const XmlNode *node : current) {
                    for (const QPair<QString, QString> &attribute : node->attributes) {
                        if (attribute.first == step.attribute) {
                            matches.append(attribute.second);
                            break;
                        }
                    }
                }
                break;
            }

            QVector<const XmlNode *> collected;
            if (i == 0) {
                if (root.name == step.name) {
                    if (step.index < 1 || step.index == 1)
                        collected.append(&root);
                }
            } else {
                for (const XmlNode *node : current) {
                    QVector<const XmlNode *> named;
                    for (const XmlNode &child : node->children) {
                        if (child.name == step.name)
                            named.append(&child);
                    }
                    if (step.index >= 1) {
                        if (step.index <= named.size())
                            collected.append(named.at(step.index - 1));
                    } else {
                        collected += named;
                    }
                }
            }
            current = collected;
            if (current.isEmpty())
                break;
            if (last) {
                for (const XmlNode *node : current)
                    matches.append(renderElement(*node));
            }
        }
    }

    if (matches.isEmpty()) {
        done(ToolResult{true, QStringLiteral("no matches"), {}});
        return;
    }

    const int total = matches.size();
    const int shown = qMin(max, total);
    QStringList lines;
    lines.append(QStringLiteral("%1 match(es)").arg(total));
    for (int i = 0; i < shown; ++i)
        lines.append(matches.at(i));
    if (total > max) {
        lines.append(QStringLiteral("(showing first %1 of %2 matches)")
                         .arg(max)
                         .arg(total));
    }
    done(ToolResult{true, lines.join(QLatin1Char('\n')), {}});
}

void XmlQueryTool::cancel()
{
}
