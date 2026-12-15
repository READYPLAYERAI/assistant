#include "ColorConvertTool.h"
#include "SemverCompareTool.h"
#include "TextStatsTool.h"
#include "TokenCountTool.h"
#include "UrlParseTool.h"

#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QTemporaryDir>

namespace {

void runUrlParse(UrlParseTool &tool, const QJsonObject &arguments, ToolResult &result)
{
    int calls = 0;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QCOMPARE(calls, 1);
}

void runColorConvert(ColorConvertTool &tool, const QJsonObject &arguments, ToolResult &result)
{
    int calls = 0;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QCOMPARE(calls, 1);
}

void runSemverCompare(SemverCompareTool &tool, const QJsonObject &arguments, ToolResult &result)
{
    int calls = 0;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QCOMPARE(calls, 1);
}

void runTextStats(TextStatsTool &tool, const QJsonObject &arguments, ToolResult &result)
{
    int calls = 0;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QCOMPARE(calls, 1);
}

void runTokenCount(TokenCountTool &tool, const QJsonObject &arguments, ToolResult &result)
{
    int calls = 0;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QCOMPARE(calls, 1);
}

} // namespace

class DevUtilToolsTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void urlMetadata();
    void urlPartsFull();
    void urlPartsDefaults();
    void urlQueryDecoded();
    void urlRelative();
    void urlInvalid();
    void urlNormalize();
    void urlUnknownOperation();

    void colorMetadata();
    void colorShortHex();
    void colorLongHex();
    void colorRgb();
    void colorRgba();
    void colorHsl();
    void colorName();
    void colorBadInput();
    void colorOutOfRange();

    void semverMetadata();
    void semverGreater();
    void semverLess();
    void semverEqual();
    void semverBuildIgnored();
    void semverPrecedenceChain();
    void semverNumericVsAlpha();
    void semverRejectsLeadingZero();
    void semverRejectsShort();
    void semverRejectsPrefix();

    void textStatsMetadata();
    void tokenCountMetadata();
    void textStatsEmpty();
    void textStatsSingleLine();
    void textStatsMultiLine();
    void textStatsTrailingNewline();
    void textStatsUtf8Bytes();
    void textStatsWhitespaceOnly();
    void textStatsReadsFile();
    void textStatsRejectsBothInputs();
    void textStatsRejectsNeitherInput();
    void textStatsRejectsBinaryFile();
    void textStatsRejectsOutsideRoot();
    void tokenCountBasic();
    void tokenCountWordsDominate();
    void tokenCountModelEcho();
    void tokenCountReadsFile();
    void tokenCountRejectsBothInputs();
};

void DevUtilToolsTest::urlMetadata()
{
    UrlParseTool tool;
    QCOMPARE(tool.name(), QStringLiteral("url_parse"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("url")));
    QVERIFY(properties.contains(QStringLiteral("operation")));

    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("url")));

    const QJsonObject operation = properties.value(QStringLiteral("operation")).toObject();
    const QJsonArray enumValues = operation.value(QStringLiteral("enum")).toArray();
    QCOMPARE(enumValues.size(), 3);
    QVERIFY(enumValues.contains(QStringLiteral("parts")));
    QVERIFY(enumValues.contains(QStringLiteral("query")));
    QVERIFY(enumValues.contains(QStringLiteral("normalize")));
    QCOMPARE(operation.value(QStringLiteral("default")).toString(), QStringLiteral("parts"));
}

void DevUtilToolsTest::urlPartsFull()
{
    UrlParseTool tool;
    ToolResult result;
    runUrlParse(tool,
                QJsonObject{{QStringLiteral("url"),
                             QStringLiteral("https://user:pass@example.com:8443/a/b?x=1&y=2#frag")}},
                result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("scheme: https")));
    QVERIFY(result.output.contains(QStringLiteral("host: example.com")));
    QVERIFY(result.output.contains(QStringLiteral("port: 8443")));
    QVERIFY(result.output.contains(QStringLiteral("path: /a/b")));
    QVERIFY(result.output.contains(QStringLiteral("query: x=1&y=2")));
    QVERIFY(result.output.contains(QStringLiteral("fragment: frag")));
    QVERIFY(result.output.contains(QStringLiteral("userinfo: user:(redacted)")));
    QVERIFY(!result.output.contains(QStringLiteral("pass")));
}

void DevUtilToolsTest::urlPartsDefaults()
{
    UrlParseTool tool;
    ToolResult result;
    runUrlParse(tool,
                QJsonObject{{QStringLiteral("url"), QStringLiteral("https://example.com")}},
                result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("port: (default)")));
    QVERIFY(result.output.contains(QStringLiteral("query: (none)")));
    QVERIFY(result.output.contains(QStringLiteral("fragment: (none)")));
    QVERIFY(!result.output.contains(QStringLiteral("userinfo")));
}

void DevUtilToolsTest::urlQueryDecoded()
{
    UrlParseTool tool;
    ToolResult result;
    runUrlParse(tool,
                QJsonObject{
                    {QStringLiteral("url"),
                     QStringLiteral("https://example.com/?x=1&x=2&q=a%20b&plus=a+b")},
                    {QStringLiteral("operation"), QStringLiteral("query")}},
                result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("x = 1")));
    QVERIFY(result.output.contains(QStringLiteral("x = 2")));
    QVERIFY(result.output.contains(QStringLiteral("q = a b")));
    QVERIFY(result.output.contains(QStringLiteral("plus = a b")));
}

void DevUtilToolsTest::urlRelative()
{
    UrlParseTool tool;
    ToolResult result;
    runUrlParse(tool, QJsonObject{{QStringLiteral("url"), QStringLiteral("../a/b")}}, result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("scheme: (none)")));
    QVERIFY(result.output.contains(QStringLiteral("host: (none)")));
}

void DevUtilToolsTest::urlInvalid()
{
    UrlParseTool tool;
    ToolResult result;
    runUrlParse(tool,
                QJsonObject{{QStringLiteral("url"), QStringLiteral("http://exa mple.com")}},
                result);
    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid URL:")));
}

void DevUtilToolsTest::urlNormalize()
{
    UrlParseTool tool;
    ToolResult result;
    runUrlParse(tool,
                QJsonObject{
                    {QStringLiteral("url"),
                     QStringLiteral("https://example.com:443/a//b/../c#f")},
                    {QStringLiteral("operation"), QStringLiteral("normalize")}},
                result);
    QVERIFY(result.ok);
    const QStringList lines = result.output.split(QLatin1Char('\n'));
    QString normalizedLine;
    for (const QString &line : lines) {
        if (line.startsWith(QStringLiteral("normalized: ")))
            normalizedLine = line;
    }
    QVERIFY(!normalizedLine.isEmpty());
    QVERIFY(normalizedLine.contains(QStringLiteral("/a/c")));
    QVERIFY(!normalizedLine.contains(QStringLiteral("#f")));
    QVERIFY(result.output.contains(QStringLiteral("encoded: ")));
}

void DevUtilToolsTest::urlUnknownOperation()
{
    UrlParseTool tool;
    ToolResult result;
    runUrlParse(tool,
                QJsonObject{{QStringLiteral("url"), QStringLiteral("https://a")},
                            {QStringLiteral("operation"), QStringLiteral("frobnicate")}},
                result);
    QVERIFY(!result.ok);
}

void DevUtilToolsTest::colorMetadata()
{
    ColorConvertTool tool;
    QCOMPARE(tool.name(), QStringLiteral("color_convert"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("value")));
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("value")));
}

void DevUtilToolsTest::colorShortHex()
{
    ColorConvertTool tool;
    ToolResult result;
    runColorConvert(tool, QJsonObject{{QStringLiteral("value"), QStringLiteral("#abc")}}, result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("hex: #aabbcc")));
    QVERIFY(result.output.contains(QStringLiteral("rgb: rgb(170, 187, 204)")));
    QVERIFY(result.output.contains(QStringLiteral("alpha: 255 (1.000)")));
}

void DevUtilToolsTest::colorLongHex()
{
    ColorConvertTool tool;
    ToolResult result;
    runColorConvert(tool, QJsonObject{{QStringLiteral("value"), QStringLiteral("#11223380")}},
                    result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("hex: #112233")));
    QVERIFY(result.output.contains(QStringLiteral("alpha: 128 (0.502)")));
}

void DevUtilToolsTest::colorRgb()
{
    ColorConvertTool tool;
    ToolResult result;
    runColorConvert(tool, QJsonObject{{QStringLiteral("value"), QStringLiteral("rgb(17, 34, 51)")}},
                    result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("hex: #112233")));
    QVERIFY(result.output.contains(QStringLiteral("rgb: rgb(17, 34, 51)")));
}

void DevUtilToolsTest::colorRgba()
{
    ColorConvertTool tool;
    ToolResult result;
    runColorConvert(tool,
                    QJsonObject{{QStringLiteral("value"), QStringLiteral("rgba(17,34,51,0.5)")}},
                    result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("rgba: rgba(17, 34, 51, 0.502)")));
}

void DevUtilToolsTest::colorHsl()
{
    ColorConvertTool tool;
    ToolResult result;
    runColorConvert(tool,
                    QJsonObject{{QStringLiteral("value"), QStringLiteral("hsl(210, 50%, 40%)")}},
                    result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("hex: #336699")));
    QVERIFY(result.output.contains(QStringLiteral("hsl: hsl(210, 50.0%, 40.0%)")));
    QVERIFY(result.output.contains(QStringLiteral("hsv: hsv(210, 66.7%, 60.0%)")));
}

void DevUtilToolsTest::colorName()
{
    ColorConvertTool tool;
    ToolResult result;
    runColorConvert(tool, QJsonObject{{QStringLiteral("value"), QStringLiteral("steelblue")}},
                    result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("name: steelblue")));
    QVERIFY(result.output.contains(QStringLiteral("hex: #4682b4")));
}

void DevUtilToolsTest::colorBadInput()
{
    ColorConvertTool tool;
    ToolResult result;
    runColorConvert(tool, QJsonObject{{QStringLiteral("value"), QStringLiteral("nonsense")}},
                    result);
    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("unrecognized color:")));
}

void DevUtilToolsTest::colorOutOfRange()
{
    ColorConvertTool tool;
    ToolResult result;
    runColorConvert(tool, QJsonObject{{QStringLiteral("value"), QStringLiteral("rgb(300,0,0)")}},
                    result);
    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid color:")));
}

void DevUtilToolsTest::semverMetadata()
{
    SemverCompareTool tool;
    QCOMPARE(tool.name(), QStringLiteral("semver_compare"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("a")));
    QVERIFY(properties.contains(QStringLiteral("b")));
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("a")));
    QVERIFY(required.contains(QStringLiteral("b")));
}

void DevUtilToolsTest::semverGreater()
{
    SemverCompareTool tool;
    ToolResult result;
    runSemverCompare(tool,
                     QJsonObject{{QStringLiteral("a"), QStringLiteral("2.0.0")},
                                 {QStringLiteral("b"), QStringLiteral("1.9.9")}},
                     result);
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("2.0.0 > 1.9.9"));
}

void DevUtilToolsTest::semverLess()
{
    SemverCompareTool tool;
    ToolResult result;
    runSemverCompare(tool,
                     QJsonObject{{QStringLiteral("a"), QStringLiteral("1.0.0")},
                                 {QStringLiteral("b"), QStringLiteral("1.0.1")}},
                     result);
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("1.0.0 < 1.0.1"));
}

void DevUtilToolsTest::semverEqual()
{
    SemverCompareTool tool;
    ToolResult result;
    runSemverCompare(tool,
                     QJsonObject{{QStringLiteral("a"), QStringLiteral("1.2.3")},
                                 {QStringLiteral("b"), QStringLiteral("1.2.3")}},
                     result);
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("1.2.3 = 1.2.3"));
}

void DevUtilToolsTest::semverBuildIgnored()
{
    SemverCompareTool tool;
    ToolResult result;
    runSemverCompare(tool,
                     QJsonObject{{QStringLiteral("a"), QStringLiteral("1.0.0+a")},
                                 {QStringLiteral("b"), QStringLiteral("1.0.0")}},
                     result);
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("1.0.0+a = 1.0.0"));
}

void DevUtilToolsTest::semverPrecedenceChain()
{
    const QStringList chain{
        QStringLiteral("1.0.0-alpha"),     QStringLiteral("1.0.0-alpha.1"),
        QStringLiteral("1.0.0-alpha.beta"), QStringLiteral("1.0.0-beta"),
        QStringLiteral("1.0.0-beta.2"),    QStringLiteral("1.0.0-beta.11"),
        QStringLiteral("1.0.0-rc.1"),      QStringLiteral("1.0.0"),
    };

    SemverCompareTool tool;
    for (int i = 0; i + 1 < chain.size(); ++i) {
        ToolResult result;
        runSemverCompare(tool,
                         QJsonObject{{QStringLiteral("a"), chain.at(i)},
                                     {QStringLiteral("b"), chain.at(i + 1)}},
                         result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("%1 < %2").arg(chain.at(i), chain.at(i + 1)));
    }
}

void DevUtilToolsTest::semverNumericVsAlpha()
{
    SemverCompareTool tool;
    ToolResult result;
    runSemverCompare(tool,
                     QJsonObject{{QStringLiteral("a"), QStringLiteral("1.0.0-2")},
                                 {QStringLiteral("b"), QStringLiteral("1.0.0-alpha")}},
                     result);
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("1.0.0-2 < 1.0.0-alpha"));
}

void DevUtilToolsTest::semverRejectsLeadingZero()
{
    SemverCompareTool tool;
    ToolResult result;
    runSemverCompare(tool,
                     QJsonObject{{QStringLiteral("a"), QStringLiteral("01.2.3")},
                                 {QStringLiteral("b"), QStringLiteral("1.0.0")}},
                     result);
    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid version: 01.2.3")));
}

void DevUtilToolsTest::semverRejectsShort()
{
    SemverCompareTool tool;
    ToolResult result;
    runSemverCompare(tool,
                     QJsonObject{{QStringLiteral("a"), QStringLiteral("1.2")},
                                 {QStringLiteral("b"), QStringLiteral("1.0.0")}},
                     result);
    QVERIFY(!result.ok);
}

void DevUtilToolsTest::semverRejectsPrefix()
{
    SemverCompareTool tool;
    ToolResult result;
    runSemverCompare(tool,
                     QJsonObject{{QStringLiteral("a"), QStringLiteral("v1.2.3")},
                                 {QStringLiteral("b"), QStringLiteral("1.0.0")}},
                     result);
    QVERIFY(!result.ok);
}

void DevUtilToolsTest::textStatsMetadata()
{
    TextStatsTool tool;
    QCOMPARE(tool.name(), QStringLiteral("text_stats"));
    QCOMPARE(tool.timeoutMs(), 5000);

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("text")));
    QVERIFY(properties.contains(QStringLiteral("path")));
}

void DevUtilToolsTest::tokenCountMetadata()
{
    TokenCountTool tool;
    QCOMPARE(tool.name(), QStringLiteral("token_count"));
    QCOMPARE(tool.timeoutMs(), 5000);

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("text")));
    QVERIFY(properties.contains(QStringLiteral("path")));
    QVERIFY(properties.contains(QStringLiteral("model")));
}

void DevUtilToolsTest::textStatsEmpty()
{
    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{{QStringLiteral("text"), QString()}}, result);
    QVERIFY(result.ok);
    QCOMPARE(result.output,
             QStringLiteral("characters: 0\n"
                            "characters (no whitespace): 0\n"
                            "words: 0\n"
                            "lines: 0\n"
                            "paragraphs: 0\n"
                            "longest line: 0 characters\n"
                            "bytes (UTF-8): 0\n"
                            "tokens (approx): 0"));
}

void DevUtilToolsTest::textStatsSingleLine()
{
    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{{QStringLiteral("text"), QStringLiteral("Hello world")}},
                 result);
    QVERIFY(result.ok);
    QCOMPARE(result.output,
             QStringLiteral("characters: 11\n"
                            "characters (no whitespace): 10\n"
                            "words: 2\n"
                            "lines: 1\n"
                            "paragraphs: 1\n"
                            "longest line: 11 characters\n"
                            "bytes (UTF-8): 11\n"
                            "tokens (approx): 3"));
}

void DevUtilToolsTest::textStatsMultiLine()
{
    const QString text = QStringLiteral("one two\nthree\n\nfour five six\n");
    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{{QStringLiteral("text"), text}}, result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("lines: 4")));
    QVERIFY(result.output.contains(QStringLiteral("paragraphs: 2")));
    QVERIFY(result.output.contains(QStringLiteral("words: 6")));
    QVERIFY(result.output.contains(QStringLiteral("characters: %1").arg(text.size())));
    QVERIFY(result.output.contains(
        QStringLiteral("bytes (UTF-8): %1").arg(text.toUtf8().size())));
}

void DevUtilToolsTest::textStatsTrailingNewline()
{
    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{{QStringLiteral("text"), QStringLiteral("a\n")}}, result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("lines: 1")));
    QVERIFY(result.output.contains(QStringLiteral("longest line: 1 characters")));
}

void DevUtilToolsTest::textStatsUtf8Bytes()
{
    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{{QStringLiteral("text"), QStringLiteral("\u00e4\u00f6\u00fc")}},
                 result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("characters: 3")));
    QVERIFY(result.output.contains(QStringLiteral("bytes (UTF-8): 6")));
    QVERIFY(result.output.contains(QStringLiteral("words: 1")));
}

void DevUtilToolsTest::textStatsWhitespaceOnly()
{
    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{{QStringLiteral("text"), QStringLiteral("  \n\t\n")}},
                 result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("characters (no whitespace): 0")));
    QVERIFY(result.output.contains(QStringLiteral("words: 0")));
    QVERIFY(result.output.contains(QStringLiteral("paragraphs: 0")));
    QVERIFY(result.output.contains(QStringLiteral("lines: 2")));
}

void DevUtilToolsTest::textStatsReadsFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("sample.txt"));
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("alpha beta\n");
    file.close();

    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{{QStringLiteral("path"), filePath}}, result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("words: 2")));
}

void DevUtilToolsTest::textStatsRejectsBothInputs()
{
    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool,
                 QJsonObject{{QStringLiteral("text"), QStringLiteral("hi")},
                             {QStringLiteral("path"), QStringLiteral("/tmp/x")}},
                 result);
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("provide exactly one of text or path"));
}

void DevUtilToolsTest::textStatsRejectsNeitherInput()
{
    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{}, result);
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("provide one of text or path"));
}

void DevUtilToolsTest::textStatsRejectsBinaryFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("binary.bin"));
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QByteArray data("abc");
    data.append('\0');
    data.append("def");
    file.write(data);
    file.close();

    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{{QStringLiteral("path"), filePath}}, result);
    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("binary file:")));
}

void DevUtilToolsTest::textStatsRejectsOutsideRoot()
{
    TextStatsTool tool;
    ToolResult result;
    runTextStats(tool, QJsonObject{{QStringLiteral("path"), QStringLiteral("/etc/hosts")}},
                 result);
    QVERIFY(!result.ok);
}

void DevUtilToolsTest::tokenCountBasic()
{
    TokenCountTool tool;
    ToolResult result;
    runTokenCount(tool, QJsonObject{{QStringLiteral("text"), QStringLiteral("Hello world")}},
                  result);
    QVERIFY(result.ok);
    QCOMPARE(result.output,
             QStringLiteral("tokens (approximate): 3\n"
                            "characters: 11\n"
                            "words: 2\n"
                            "lines: 1"));
}

void DevUtilToolsTest::tokenCountWordsDominate()
{
    TokenCountTool tool;
    ToolResult result;
    runTokenCount(tool, QJsonObject{{QStringLiteral("text"), QStringLiteral("a b c d")}},
                  result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("tokens (approximate): 4")));
}

void DevUtilToolsTest::tokenCountModelEcho()
{
    TokenCountTool tool;
    ToolResult result;
    runTokenCount(tool,
                  QJsonObject{{QStringLiteral("text"), QStringLiteral("x")},
                              {QStringLiteral("model"), QStringLiteral("gpt-x")}},
                  result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("model: gpt-x")));
    QVERIFY(result.output.contains(
        QStringLiteral("note: heuristic estimate, not the tokenizer for gpt-x")));
}

void DevUtilToolsTest::tokenCountReadsFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("sample.txt"));
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("one two three\n");
    file.close();

    TokenCountTool tool;
    ToolResult result;
    runTokenCount(tool, QJsonObject{{QStringLiteral("path"), filePath}}, result);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("words: 3")));
}

void DevUtilToolsTest::tokenCountRejectsBothInputs()
{
    TokenCountTool tool;
    ToolResult result;
    runTokenCount(tool,
                  QJsonObject{{QStringLiteral("text"), QStringLiteral("hi")},
                              {QStringLiteral("path"), QStringLiteral("/tmp/x")}},
                  result);
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("provide exactly one of text or path"));
}

QTEST_MAIN(DevUtilToolsTest)

#include "DevUtilToolsTest.moc"
