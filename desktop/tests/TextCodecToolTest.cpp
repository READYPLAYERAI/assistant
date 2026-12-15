#include "TextCodecTool.h"

#include <QtTest>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

namespace {

void runTool(TextCodecTool &tool, const QJsonObject &arguments, ToolResult &result)
{
    int calls = 0;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QCOMPARE(calls, 1);
}

} // namespace

class TextCodecToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void base64();
    void url();
    void hex();
    void hashes();
    void uuid();
    void errors();
};

void TextCodecToolTest::metadata()
{
    TextCodecTool tool;
    QCOMPARE(tool.name(), QStringLiteral("text_codec"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("operation")));
    QVERIFY(properties.contains(QStringLiteral("text")));

    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("operation")));

    const QJsonArray enumValues = properties.value(QStringLiteral("operation"))
                                      .toObject()
                                      .value(QStringLiteral("enum"))
                                      .toArray();
    QVERIFY(enumValues.contains(QStringLiteral("base64_encode")));
    QVERIFY(enumValues.contains(QStringLiteral("base64_decode")));
    QVERIFY(enumValues.contains(QStringLiteral("url_encode")));
    QVERIFY(enumValues.contains(QStringLiteral("url_decode")));
    QVERIFY(enumValues.contains(QStringLiteral("hex_encode")));
    QVERIFY(enumValues.contains(QStringLiteral("hex_decode")));
    QVERIFY(enumValues.contains(QStringLiteral("sha256")));
    QVERIFY(enumValues.contains(QStringLiteral("sha1")));
    QVERIFY(enumValues.contains(QStringLiteral("sha512")));
    QVERIFY(enumValues.contains(QStringLiteral("md5")));
    QVERIFY(enumValues.contains(QStringLiteral("uuid")));
}

void TextCodecToolTest::base64()
{
    TextCodecTool tool;

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "base64_encode"}, {"text", "hello"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("aGVsbG8="));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "base64_decode"}, {"text", "aGVsbG8="}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("hello"));
    }
}

void TextCodecToolTest::url()
{
    TextCodecTool tool;

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "url_encode"}, {"text", "a b&c"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("a%20b%26c"));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "url_decode"}, {"text", "a%20b%26c"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("a b&c"));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "url_decode"}, {"text", "a+b"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("a b"));
    }
}

void TextCodecToolTest::hex()
{
    TextCodecTool tool;

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "hex_encode"}, {"text", "abc"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("616263"));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "hex_decode"}, {"text", "616263"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("abc"));
    }
}

void TextCodecToolTest::hashes()
{
    TextCodecTool tool;

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "sha256"}, {"text", "abc"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output,
                 QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "sha256"}, {"text", ""}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output,
                 QStringLiteral("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "sha1"}, {"text", "abc"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("a9993e364706816aba3e25717850c26c9cd0d89d"));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "md5"}, {"text", "abc"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("900150983cd24fb0d6963f7d28e17f72"));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "sha512"}, {"text", "abc"}}, result);
        QVERIFY(result.ok);
        QCOMPARE(result.output.size(), 128);
        QVERIFY(QRegularExpression(QStringLiteral("^[0-9a-f]+$"))
                    .match(result.output)
                    .hasMatch());
    }
}

void TextCodecToolTest::uuid()
{
    TextCodecTool tool;

    ToolResult first;
    runTool(tool, QJsonObject{{"operation", "uuid"}}, first);
    QVERIFY(first.ok);
    QVERIFY(!first.output.isEmpty());
    QVERIFY(!first.output.contains(QLatin1Char('{')));
    QVERIFY(!first.output.contains(QLatin1Char('}')));
    QVERIFY(QRegularExpression(
                QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"))
                .match(first.output)
                .hasMatch());

    ToolResult second;
    runTool(tool, QJsonObject{{"operation", "uuid"}}, second);
    QVERIFY(second.ok);
    QVERIFY(first.output != second.output);
}

void TextCodecToolTest::errors()
{
    TextCodecTool tool;

    {
        ToolResult result;
        runTool(tool, QJsonObject{}, result);
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "bogus"}, {"text", "x"}}, result);
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("bogus")));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "sha256"}}, result);
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("text is required")));
    }

    {
        // Empty text is allowed for hashing.
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "sha256"}, {"text", ""}}, result);
        QVERIFY(result.ok);
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "base64_decode"}, {"text", "***"}}, result);
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("invalid base64 input")));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "hex_decode"}, {"text", "zz"}}, result);
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("invalid hex input")));
    }

    {
        ToolResult result;
        runTool(tool, QJsonObject{{"operation", "hex_decode"}, {"text", "abc"}}, result);
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("invalid hex input")));
    }
}

QTEST_GUILESS_MAIN(TextCodecToolTest)

#include "TextCodecToolTest.moc"
