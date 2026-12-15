#include "RegexTool.h"

#include <QtTest>
#include <QJsonArray>
#include <QJsonObject>

class RegexToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void basic();
    void noMatch();
    void ignoreCase();
    void multiline();
    void dotall();
    void captureGroups();
    void maxTruncation();
    void invalidRegex();
    void errors();
    void replaceSingleBackReference();
    void replaceMultipleGroups();
    void replaceFirstOnly();
    void replaceDeletion();
    void replaceNoMatch();
    void replaceLiteralBackslash();
    void replaceUnknownGroupExpandsEmpty();
    void replaceAllMustBeBoolean();
    void replaceAllIgnoredWithoutReplacement();
    void replaceTruncation();
};

static ToolResult runTool(RegexTool &tool, const QJsonObject &arguments)
{
    int calls = 0;
    ToolResult result;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

void RegexToolTest::metadata()
{
    RegexTool tool;
    QCOMPARE(tool.name(), QStringLiteral("regex"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("pattern")));
    QVERIFY(properties.contains(QStringLiteral("text")));
    QVERIFY(properties.contains(QStringLiteral("ignore_case")));
    QVERIFY(properties.contains(QStringLiteral("multiline")));
    QVERIFY(properties.contains(QStringLiteral("dotall")));
    QVERIFY(properties.contains(QStringLiteral("max")));
    QVERIFY(properties.contains(QStringLiteral("replacement")));
    QVERIFY(properties.contains(QStringLiteral("replace_all")));
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("pattern")));
    QVERIFY(required.contains(QStringLiteral("text")));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
}

void RegexToolTest::basic()
{
    RegexTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"pattern", "a+"}, {"text", "baaac"}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("1 match")));
    QVERIFY(result.output.contains(QStringLiteral("\"aaa\"")));
    QVERIFY(result.output.contains(QStringLiteral("line 1, col 2")));
}

void RegexToolTest::noMatch()
{
    RegexTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"pattern", "zzz"}, {"text", "abc"}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("No matches."));
}

void RegexToolTest::ignoreCase()
{
    RegexTool tool;

    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"pattern", "abc"}, {"text", "ABC"}});
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("No matches."));
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"pattern", "abc"}, {"text", "ABC"}, {"ignore_case", true}});
        QVERIFY(result.ok);
        QVERIFY(result.output.contains(QStringLiteral("\"ABC\"")));
    }
}

void RegexToolTest::multiline()
{
    RegexTool tool;

    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"pattern", "^b"}, {"text", "a\nb"}});
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("No matches."));
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"pattern", "^b"}, {"text", "a\nb"}, {"multiline", true}});
        QVERIFY(result.ok);
        QVERIFY(result.output.contains(QStringLiteral("line 2")));
    }
}

void RegexToolTest::dotall()
{
    RegexTool tool;

    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"pattern", "a.b"}, {"text", "a\nb"}});
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("No matches."));
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"pattern", "a.b"}, {"text", "a\nb"}, {"dotall", true}});
        QVERIFY(result.ok);
        QVERIFY(result.output.contains(QStringLiteral("\"a\\nb\"")));
    }
}

void RegexToolTest::captureGroups()
{
    RegexTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"pattern", "(\\w+)=(\\d+)"}, {"text", "x=42"}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("group 1: \"x\"")));
    QVERIFY(result.output.contains(QStringLiteral("group 2: \"42\"")));
}

void RegexToolTest::maxTruncation()
{
    RegexTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"pattern", "a"}, {"text", "aaaaa"}, {"max", 2}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("2 matches")));
    QVERIFY(result.output.contains(QStringLiteral("[truncated: showing first 2 matches]")));
}

void RegexToolTest::invalidRegex()
{
    RegexTool tool;
    const ToolResult result = runTool(tool, QJsonObject{{"pattern", "("}, {"text", "abc"}});
    QVERIFY(!result.ok);
    QVERIFY(!result.error.isEmpty());
}

void RegexToolTest::errors()
{
    RegexTool tool;

    {
        const ToolResult result = runTool(tool, QJsonObject{{"pattern", "a"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("text is required")));
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"text", "a"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("pattern is required")));
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"pattern", "a"}, {"text", "a"}, {"max", 0}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"pattern", "a"}, {"text", "a"}, {"max", 1001}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"pattern", "a"}, {"text", "a"}, {"max", 2.5}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"pattern", "a"}, {"text", "a"}, {"max", "5"}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"pattern", "a"}, {"text", "a"}, {"ignore_case", "true"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("ignore_case must be a boolean")));
    }

    {
        const QString big(1024 * 1024 + 1, QLatin1Char('a'));
        const ToolResult result =
            runTool(tool, QJsonObject{{"pattern", "a"}, {"text", big}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("text is larger than 1 MiB")));
    }
}

void RegexToolTest::replaceSingleBackReference()
{
    RegexTool tool;
    const ToolResult result = runTool(
        tool,
        QJsonObject{{"pattern", "a(b+)c"}, {"text", "abbbc abc"}, {"replacement", "X\\1Y"}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("XbbbY XbY"));
}

void RegexToolTest::replaceMultipleGroups()
{
    RegexTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"pattern", "(\\w+)\\s+(\\w+)"},
                                  {"text", "hello world"},
                                  {"replacement", "\\2 \\1"}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("world hello"));
}

void RegexToolTest::replaceFirstOnly()
{
    RegexTool tool;
    const ToolResult result = runTool(tool, QJsonObject{{"pattern", "a(b+)c"},
                                                        {"text", "abbbc abc"},
                                                        {"replacement", "X\\1Y"},
                                                        {"replace_all", false}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("XbbbY abc"));
}

void RegexToolTest::replaceDeletion()
{
    RegexTool tool;
    const ToolResult result = runTool(
        tool, QJsonObject{{"pattern", "[0-9]+"}, {"text", "a1b22c"}, {"replacement", ""}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("abc"));
}

void RegexToolTest::replaceNoMatch()
{
    RegexTool tool;
    const ToolResult result = runTool(
        tool, QJsonObject{{"pattern", "zzz"}, {"text", "abc"}, {"replacement", "x"}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("No matches."));
}

void RegexToolTest::replaceLiteralBackslash()
{
    RegexTool tool;
    const ToolResult result = runTool(
        tool, QJsonObject{{"pattern", "a"}, {"text", "a"}, {"replacement", "\\\\n"}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("\\n"));
}

void RegexToolTest::replaceUnknownGroupExpandsEmpty()
{
    RegexTool tool;
    const ToolResult result = runTool(
        tool, QJsonObject{{"pattern", "(a)"}, {"text", "a"}, {"replacement", "\\1\\5"}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("a"));
}

void RegexToolTest::replaceAllMustBeBoolean()
{
    RegexTool tool;
    const ToolResult result = runTool(tool, QJsonObject{{"pattern", "a"},
                                                        {"text", "a"},
                                                        {"replacement", "b"},
                                                        {"replace_all", "yes"}});
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("replace_all must be a boolean"));
}

void RegexToolTest::replaceAllIgnoredWithoutReplacement()
{
    RegexTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"pattern", "a"}, {"text", "a"}, {"replace_all", false}});
    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("1 match")));
}

void RegexToolTest::replaceTruncation()
{
    RegexTool tool;
    const QString text(60000, QLatin1Char('a'));
    const ToolResult result = runTool(
        tool, QJsonObject{{"pattern", "a"}, {"text", text}, {"replacement", "bbbb"}});
    QVERIFY(result.ok);
    QVERIFY(result.output.endsWith(QStringLiteral("[truncated at 50 KiB]")));
}

QTEST_GUILESS_MAIN(RegexToolTest)

#include "RegexToolTest.moc"
