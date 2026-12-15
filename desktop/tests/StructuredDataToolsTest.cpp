#include "TomlQueryTool.h"
#include "Tool.h"
#include "XmlQueryTool.h"
#include "YamlQueryTool.h"

#include <QByteArray>
#include <QFile>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>
#include <QtTest>

#include <initializer_list>
#include <utility>

namespace {

ToolResult runTool(XmlQueryTool &tool, const QJsonObject &arguments, int line)
{
    int calls = 0;
    ToolResult result;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, line);
    return result;
}

ToolResult runTool(TomlQueryTool &tool, const QJsonObject &arguments, int line)
{
    int calls = 0;
    ToolResult result;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, line);
    return result;
}

ToolResult runTool(YamlQueryTool &tool, const QJsonObject &arguments, int line)
{
    int calls = 0;
    ToolResult result;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, line);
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

QString fixturePath(const QTemporaryDir &dir, const QString &relative)
{
    return dir.path() + QLatin1Char('/') + relative;
}

QString bookstoreXml()
{
    return QStringLiteral(
        "<bookstore>"
        "<book id=\"1\"><title>A</title><price>10</price></book>"
        "<book id=\"2\"><title>B</title></book>"
        "</bookstore>");
}

} // namespace

class StructuredDataToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void xmlMetadata();
    void xmlSelectsElements();
    void xmlAppliesIndex();
    void xmlSelectsAttribute();
    void xmlSelectsText();
    void xmlLeadingSlashAccepted();
    void xmlNoMatches();
    void xmlMaxCaps();
    void xmlMalformedDocument();
    void xmlRejectsDoubleSlash();
    void xmlRejectsBothInputs();
    void xmlRejectsNeitherInput();
    void xmlReadsFile();
    void xmlRejectsOutsideRoot();
    void xmlRejectsBinaryFile();

    void tomlMetadata();
    void tomlScalar();
    void tomlNestedTable();
    void tomlDottedKey();
    void tomlArrayIndex();
    void tomlArrayOfTables();
    void tomlInlineTable();
    void tomlMultiLineString();
    void tomlLiteralString();
    void tomlScalarTypes();
    void tomlWholeDocument();
    void tomlMissingKey();
    void tomlDuplicateKey();
    void tomlUnterminatedString();
    void tomlInvalidQuery();
    void tomlRejectsBothInputs();
    void tomlRejectsNeitherInput();
    void tomlReadsFile();

    void yamlMetadata();
    void yamlNestedMappings();
    void yamlSequenceOfScalars();
    void yamlSequenceOfMappings();
    void yamlNestedSequences();
    void yamlFlowSequence();
    void yamlFlowMapping();
    void yamlQuotedScalars();
    void yamlLiteralBlock();
    void yamlFoldedBlock();
    void yamlChomping();
    void yamlTypedScalars();
    void yamlComments();
    void yamlQueryIndex();
    void yamlWholeDocument();
    void yamlDuplicateKey();
    void yamlAnchorsRejected();
    void yamlTagsRejected();
    void yamlTabsRejected();
    void yamlMultipleDocumentsRejected();
    void yamlMultiLinePlainRejected();
    void yamlInvalidIndentation();
    void yamlRejectsBothInputs();
    void yamlRejectsNeitherInput();
    void yamlReadsFile();
};

void StructuredDataToolsTest::xmlMetadata()
{
    XmlQueryTool tool;
    QCOMPARE(tool.name(), QStringLiteral("xml_query"));
    QCOMPARE(tool.timeoutMs(), 10000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("xml")));
    QVERIFY(properties.contains(QStringLiteral("path")));
    QVERIFY(properties.contains(QStringLiteral("query")));
    QVERIFY(properties.contains(QStringLiteral("max")));
    QCOMPARE(properties.value(QStringLiteral("max"))
                 .toObject()
                 .value(QStringLiteral("default"))
                 .toInt(),
             20);
}

void StructuredDataToolsTest::xmlSelectsElements()
{
    XmlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"xml", bookstoreXml()}, {"query", "bookstore/book"}}), __LINE__);

    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("2 match(es)\n")));
    QVERIFY(result.output.contains(
        QStringLiteral("<book id=\"1\"><title>A</title><price>10</price></book>")));
    QVERIFY(result.output.contains(
        QStringLiteral("<book id=\"2\"><title>B</title></book>")));
}

void StructuredDataToolsTest::xmlAppliesIndex()
{
    XmlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"xml", bookstoreXml()}, {"query", "bookstore/book[2]/title"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("1 match(es)\n<title>B</title>"));
}

void StructuredDataToolsTest::xmlSelectsAttribute()
{
    XmlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"xml", bookstoreXml()}, {"query", "bookstore/book/@id"}}), __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("2 match(es)\n1\n2"));
}

void StructuredDataToolsTest::xmlSelectsText()
{
    XmlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"xml", bookstoreXml()}, {"query", "bookstore/book/title/text()"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("2 match(es)\nA\nB"));
}

void StructuredDataToolsTest::xmlLeadingSlashAccepted()
{
    XmlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"xml", bookstoreXml()}, {"query", "/bookstore/book[1]/title"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("1 match(es)\n<title>A</title>"));
}

void StructuredDataToolsTest::xmlNoMatches()
{
    XmlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"xml", bookstoreXml()}, {"query", "bookstore/magazine"}}), __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("no matches"));
}

void StructuredDataToolsTest::xmlMaxCaps()
{
    XmlQueryTool tool;
    const QString xml =
        QStringLiteral("<r><a>1</a><a>2</a><a>3</a></r>");
    const ToolResult result =
        runTool(tool, args({{"xml", xml}, {"query", "r/a"}, {"max", 2}}), __LINE__);

    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("3 match(es)\n")));
    QVERIFY(result.output.contains(QStringLiteral("<a>1</a>")));
    QVERIFY(result.output.contains(QStringLiteral("<a>2</a>")));
    QVERIFY(!result.output.contains(QStringLiteral("<a>3</a>")));
    QVERIFY(result.output.contains(QStringLiteral("(showing first 2 of 3 matches)")));
}

void StructuredDataToolsTest::xmlMalformedDocument()
{
    XmlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"xml", "<a><b></a>"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("invalid XML at line")));
}

void StructuredDataToolsTest::xmlRejectsDoubleSlash()
{
    XmlQueryTool tool;
    const QStringList queries{
        QStringLiteral("bookstore//book"),
        QStringLiteral("//book"),
        QStringLiteral("bookstore/"),
        QStringLiteral("bookstore/*"),
        QStringLiteral("bookstore/book/title/text()[1]"),
    };
    for (const QString &query : queries) {
        const ToolResult result =
            runTool(tool, args({{"xml", bookstoreXml()}, {"query", query}}), __LINE__);
        QVERIFY2(!result.ok, qPrintable(query));
        QCOMPARE(result.error, QStringLiteral("invalid query: ") + query);
    }
}

void StructuredDataToolsTest::xmlRejectsBothInputs()
{
    XmlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"xml", "<a/>"}, {"path", "/tmp/x.xml"}}), __LINE__);

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("provide exactly one of xml or path"));
}

void StructuredDataToolsTest::xmlRejectsNeitherInput()
{
    XmlQueryTool tool;
    const ToolResult result = runTool(tool, args({}), __LINE__);

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("provide one of xml or path"));
}

void StructuredDataToolsTest::xmlReadsFile()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-structureddata-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = fixturePath(dir, QStringLiteral("data.xml"));
    QVERIFY(writeFile(path, bookstoreXml().toUtf8()));

    XmlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", path}, {"query", "bookstore/book[1]/title/text()"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("1 match(es)\nA"));
}

void StructuredDataToolsTest::xmlRejectsOutsideRoot()
{
    XmlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"path", "/etc/hosts"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("outside the allowed roots")));
}

void StructuredDataToolsTest::xmlRejectsBinaryFile()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-structureddata-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = fixturePath(dir, QStringLiteral("binary.xml"));
    QByteArray bytes("<a>");
    bytes.append('\0');
    bytes.append("</a>");
    QVERIFY(writeFile(path, bytes));

    XmlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"path", path}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("binary file")));
}

void StructuredDataToolsTest::tomlMetadata()
{
    TomlQueryTool tool;
    QCOMPARE(tool.name(), QStringLiteral("toml_query"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("toml")));
    QVERIFY(properties.contains(QStringLiteral("path")));
    QVERIFY(properties.contains(QStringLiteral("query")));
}

void StructuredDataToolsTest::tomlScalar()
{
    TomlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"toml", "answer = 42"}, {"query", "answer"}}), __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("42"));
}

void StructuredDataToolsTest::tomlNestedTable()
{
    TomlQueryTool tool;
    const ToolResult result = runTool(
        tool,
        args({{"toml", "[package]\nname = \"demo\"\nversion = \"1.0\"\n"},
              {"query", "package.name"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("demo"));
}

void StructuredDataToolsTest::tomlDottedKey()
{
    TomlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"toml", "a.b.c = 1"}, {"query", "a.b.c"}}), __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("1"));
}

void StructuredDataToolsTest::tomlArrayIndex()
{
    TomlQueryTool tool;
    const ToolResult result = runTool(
        tool,
        args({{"toml", "servers = [\"alpha\", \"beta\"]"}, {"query", "servers[1]"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("beta"));
}

void StructuredDataToolsTest::tomlArrayOfTables()
{
    TomlQueryTool tool;
    const ToolResult result = runTool(
        tool,
        args({{"toml", "[[servers]]\nhost = \"a\"\n[[servers]]\nhost = \"b\"\n"},
              {"query", "servers[1].host"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("b"));
}

void StructuredDataToolsTest::tomlInlineTable()
{
    TomlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"toml", "point = {x = 1, y = 2}"}, {"query", "point.y"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("2"));
}

void StructuredDataToolsTest::tomlMultiLineString()
{
    TomlQueryTool tool;
    const ToolResult result = runTool(
        tool,
        args({{"toml", "text = \"\"\"\nline1\nline2\"\"\"\n"}, {"query", "text"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("line1\nline2"));
}

void StructuredDataToolsTest::tomlLiteralString()
{
    TomlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"toml", "path = 'C:\\Users\\node'\n"}, {"query", "path"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("C:\\Users\\node"));
}

void StructuredDataToolsTest::tomlScalarTypes()
{
    const QString document =
        QStringLiteral("count = 7\nratio = 1.5\nenabled = true\n"
                       "when = 1979-05-27T07:32:00Z\n");
    TomlQueryTool tool;

    QCOMPARE(runTool(tool, args({{"toml", document}, {"query", "count"}}), __LINE__).output,
             QStringLiteral("7"));
    QCOMPARE(runTool(tool, args({{"toml", document}, {"query", "ratio"}}), __LINE__).output,
             QStringLiteral("1.5"));
    QCOMPARE(runTool(tool, args({{"toml", document}, {"query", "enabled"}}), __LINE__).output,
             QStringLiteral("true"));
    QCOMPARE(runTool(tool, args({{"toml", document}, {"query", "when"}}), __LINE__).output,
             QStringLiteral("1979-05-27T07:32:00Z"));
}

void StructuredDataToolsTest::tomlWholeDocument()
{
    TomlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"toml", "a = 1\nb = 2\n"}}), __LINE__);

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("\"a\": 1")));
    QVERIFY(result.output.contains(QStringLiteral("\"b\": 2")));
}

void StructuredDataToolsTest::tomlMissingKey()
{
    TomlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"toml", "a = 1"}, {"query", "b"}}), __LINE__);

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("b does not exist in the document"));
}

void StructuredDataToolsTest::tomlDuplicateKey()
{
    TomlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"toml", "a = 1\na = 2\n"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("invalid TOML at line")));
    QVERIFY(result.error.contains(QStringLiteral("duplicate key a")));
}

void StructuredDataToolsTest::tomlUnterminatedString()
{
    TomlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"toml", "a = \"abc\n"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("invalid TOML at line")));
    QVERIFY(result.error.contains(QStringLiteral("unterminated string")));
}

void StructuredDataToolsTest::tomlInvalidQuery()
{
    TomlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"toml", "a = 1"}, {"query", "a..b"}}), __LINE__);

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("invalid query: a..b"));
}

void StructuredDataToolsTest::tomlRejectsBothInputs()
{
    TomlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"toml", "a = 1"}, {"path", "/tmp/x.toml"}}), __LINE__);

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("provide exactly one of toml or path"));
}

void StructuredDataToolsTest::tomlRejectsNeitherInput()
{
    TomlQueryTool tool;
    const ToolResult result = runTool(tool, args({}), __LINE__);

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("provide one of toml or path"));
}

void StructuredDataToolsTest::tomlReadsFile()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-structureddata-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = fixturePath(dir, QStringLiteral("data.toml"));
    QVERIFY(writeFile(path, QByteArray("[package]\nname = \"demo\"\n")));

    TomlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", path}, {"query", "package.name"}}), __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("demo"));
}

void StructuredDataToolsTest::yamlMetadata()
{
    YamlQueryTool tool;
    QCOMPARE(tool.name(), QStringLiteral("yaml_query"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("yaml")));
    QVERIFY(properties.contains(QStringLiteral("path")));
    QVERIFY(properties.contains(QStringLiteral("query")));
}

void StructuredDataToolsTest::yamlNestedMappings()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"yaml", "a:\n  b: 1\n  c: two\n"}, {"query", "a.b"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("1"));
}

void StructuredDataToolsTest::yamlSequenceOfScalars()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"yaml", "items:\n  - 1\n  - 2\n"}, {"query", "items"}}),
        __LINE__);

    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("[")));
    QVERIFY(result.output.contains(QStringLiteral("1")));
    QVERIFY(result.output.contains(QStringLiteral("2")));
}

void StructuredDataToolsTest::yamlSequenceOfMappings()
{
    const QString document =
        QStringLiteral("servers:\n  - name: a\n    port: 1\n"
                       "  - name: b\n    port: 2\n");
    YamlQueryTool tool;

    const ToolResult name = runTool(
        tool, args({{"yaml", document}, {"query", "servers[1].name"}}), __LINE__);
    QVERIFY(name.ok);
    QCOMPARE(name.output, QStringLiteral("b"));

    const ToolResult port = runTool(
        tool, args({{"yaml", document}, {"query", "servers[0].port"}}), __LINE__);
    QVERIFY(port.ok);
    QCOMPARE(port.output, QStringLiteral("1"));
}

void StructuredDataToolsTest::yamlNestedSequences()
{
    YamlQueryTool tool;
    const QString document = QStringLiteral("- - a\n  - b\n- - c\n");

    const ToolResult first = runTool(
        tool, args({{"yaml", document}, {"query", "[0][1]"}}), __LINE__);
    QVERIFY(first.ok);
    QCOMPARE(first.output, QStringLiteral("b"));

    const ToolResult second = runTool(
        tool, args({{"yaml", document}, {"query", "[1][0]"}}), __LINE__);
    QVERIFY(second.ok);
    QCOMPARE(second.output, QStringLiteral("c"));
}

void StructuredDataToolsTest::yamlFlowSequence()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(
        tool,
        args({{"yaml", "list: [1, two, \"three\"]\n"}, {"query", "list[1]"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("two"));
}

void StructuredDataToolsTest::yamlFlowMapping()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"yaml", "map: {a: 1, b: [2, 3]}\n"}, {"query", "map.b[1]"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("3"));
}

void StructuredDataToolsTest::yamlQuotedScalars()
{
    YamlQueryTool tool;
    const QString document =
        QStringLiteral("\"a b\": 'x y'\nesc: \"line\\nbreak\"\n");

    const ToolResult keyed = runTool(
        tool, args({{"yaml", document}, {"query", "a b"}}), __LINE__);
    QVERIFY(keyed.ok);
    QCOMPARE(keyed.output, QStringLiteral("x y"));

    const ToolResult escaped = runTool(
        tool, args({{"yaml", document}, {"query", "esc"}}), __LINE__);
    QVERIFY(escaped.ok);
    QCOMPARE(escaped.output, QStringLiteral("line\nbreak"));
}

void StructuredDataToolsTest::yamlLiteralBlock()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"yaml", "text: |\n  one\n  two\n"}, {"query", "text"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("one\ntwo\n"));
}

void StructuredDataToolsTest::yamlFoldedBlock()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(
        tool, args({{"yaml", "text: >\n  one\n  two\n"}, {"query", "text"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("one two\n"));
}

void StructuredDataToolsTest::yamlChomping()
{
    const QString document =
        QStringLiteral("strip: |-\n  one\n  two\nkeep: |+\n  a\n\nnext: 1\n");
    YamlQueryTool tool;

    const ToolResult strip = runTool(
        tool, args({{"yaml", document}, {"query", "strip"}}), __LINE__);
    QVERIFY(strip.ok);
    QCOMPARE(strip.output, QStringLiteral("one\ntwo"));

    const ToolResult keep = runTool(
        tool, args({{"yaml", document}, {"query", "keep"}}), __LINE__);
    QVERIFY(keep.ok);
    QCOMPARE(keep.output, QStringLiteral("a\n\n"));
}

void StructuredDataToolsTest::yamlTypedScalars()
{
    const QString document = QStringLiteral(
        "i: 1\nf: 1.5\nt: true\nfa: False\nn: null\nz: ~\nd: 2026-12-15\n");
    YamlQueryTool tool;

    QCOMPARE(runTool(tool, args({{"yaml", document}, {"query", "i"}}), __LINE__).output,
             QStringLiteral("1"));
    QCOMPARE(runTool(tool, args({{"yaml", document}, {"query", "f"}}), __LINE__).output,
             QStringLiteral("1.5"));
    QCOMPARE(runTool(tool, args({{"yaml", document}, {"query", "t"}}), __LINE__).output,
             QStringLiteral("true"));
    QCOMPARE(runTool(tool, args({{"yaml", document}, {"query", "fa"}}), __LINE__).output,
             QStringLiteral("false"));
    QCOMPARE(runTool(tool, args({{"yaml", document}, {"query", "n"}}), __LINE__).output,
             QStringLiteral("null"));
    QCOMPARE(runTool(tool, args({{"yaml", document}, {"query", "z"}}), __LINE__).output,
             QStringLiteral("null"));
    QCOMPARE(runTool(tool, args({{"yaml", document}, {"query", "d"}}), __LINE__).output,
             QStringLiteral("2026-12-15"));
}

void StructuredDataToolsTest::yamlComments()
{
    const QString document =
        QStringLiteral("# top\na: 1 # trailing\nb: two#literal\n");
    YamlQueryTool tool;

    const ToolResult a = runTool(
        tool, args({{"yaml", document}, {"query", "a"}}), __LINE__);
    QVERIFY(a.ok);
    QCOMPARE(a.output, QStringLiteral("1"));

    const ToolResult b = runTool(
        tool, args({{"yaml", document}, {"query", "b"}}), __LINE__);
    QVERIFY(b.ok);
    QCOMPARE(b.output, QStringLiteral("two#literal"));
}

void StructuredDataToolsTest::yamlQueryIndex()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(
        tool,
        args({{"yaml", "items:\n  - name: first\n  - name: second\n"},
              {"query", "items[1].name"}}),
        __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("second"));
}

void StructuredDataToolsTest::yamlWholeDocument()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"yaml", "a: 1\nb: 2\n"}}), __LINE__);

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("\"a\": 1")));
    QVERIFY(result.output.contains(QStringLiteral("\"b\": 2")));
}

void StructuredDataToolsTest::yamlDuplicateKey()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"yaml", "a: 1\na: 2\n"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid YAML at line ")));
    QVERIFY(result.error.contains(QStringLiteral("duplicate key a")));
}

void StructuredDataToolsTest::yamlAnchorsRejected()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"yaml", "a: &x 1\n"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid YAML at line ")));
}

void StructuredDataToolsTest::yamlTagsRejected()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"yaml", "a: !!str 1\n"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid YAML at line ")));
}

void StructuredDataToolsTest::yamlTabsRejected()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"yaml", "\ta: 1\n"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid YAML at line ")));
}

void StructuredDataToolsTest::yamlMultipleDocumentsRejected()
{
    YamlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"yaml", "---\na: 1\n---\nb: 2\n"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid YAML at line ")));
}

void StructuredDataToolsTest::yamlMultiLinePlainRejected()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(tool, args({{"yaml", "a: one\n  two\n"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid YAML at line ")));
}

void StructuredDataToolsTest::yamlInvalidIndentation()
{
    YamlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"yaml", "a:\n    b: 1\n  c: 2\n"}}), __LINE__);

    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid YAML at line ")));
}

void StructuredDataToolsTest::yamlRejectsBothInputs()
{
    YamlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"yaml", "a: 1"}, {"path", "/tmp/x.yaml"}}), __LINE__);

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("provide exactly one of yaml or path"));
}

void StructuredDataToolsTest::yamlRejectsNeitherInput()
{
    YamlQueryTool tool;
    const ToolResult result = runTool(tool, args({}), __LINE__);

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("provide one of yaml or path"));
}

void StructuredDataToolsTest::yamlReadsFile()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-structureddata-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString path = fixturePath(dir, QStringLiteral("data.yaml"));
    QVERIFY(writeFile(path, QByteArray("a:\n  b: demo\n")));

    YamlQueryTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", path}, {"query", "a.b"}}), __LINE__);

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("demo"));
}

QTEST_GUILESS_MAIN(StructuredDataToolsTest)

#include "StructuredDataToolsTest.moc"
