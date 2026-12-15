#include "DiffTool.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QTemporaryDir>
#include <QtTest>

namespace {

ToolResult runTool(DiffTool &tool, const QJsonObject &arguments)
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

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(data) == data.size();
}

bool hasPrefixedLine(const QString &out, QChar prefix, const QString &header)
{
    const QStringList lines = out.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.startsWith(prefix) && line != header)
            return true;
    }
    return false;
}

} // namespace

class DiffToolTest : public QObject
{
    Q_OBJECT

private slots:
    void metadata();
    void identicalInline();
    void identicalTrailingNewline();
    void singleLineChange();
    void pureAddition();
    void pureDeletion();
    void pathMode();
    void validation();
};

void DiffToolTest::metadata()
{
    DiffTool tool;
    QCOMPARE(tool.name(), QStringLiteral("diff"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("a")));
    QVERIFY(properties.contains(QStringLiteral("b")));
    QVERIFY(properties.contains(QStringLiteral("a_path")));
    QVERIFY(properties.contains(QStringLiteral("b_path")));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
}

void DiffToolTest::identicalInline()
{
    DiffTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"a", QStringLiteral("x\ny")},
                                  {"b", QStringLiteral("x\ny")}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("No differences."));
}

void DiffToolTest::identicalTrailingNewline()
{
    DiffTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"a", QStringLiteral("x\ny")},
                                  {"b", QStringLiteral("x\ny\n")}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("No differences."));
}

void DiffToolTest::singleLineChange()
{
    DiffTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"a", QStringLiteral("one\ntwo\nthree")},
                                  {"b", QStringLiteral("one\nTWO\nthree")}});
    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("--- a")));
    QVERIFY(result.output.contains(QStringLiteral("+++ b")));
    QVERIFY(result.output.contains(QStringLiteral("@@")));
    QVERIFY(result.output.contains(QStringLiteral("-two")));
    QVERIFY(result.output.contains(QStringLiteral("+TWO")));
    QVERIFY(result.output.contains(QStringLiteral(" one")));
    QVERIFY(result.output.contains(QStringLiteral(" three")));
}

void DiffToolTest::pureAddition()
{
    DiffTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"a", QStringLiteral("one")},
                                  {"b", QStringLiteral("one\ntwo")}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("+two")));
    QVERIFY(hasPrefixedLine(result.output, QLatin1Char('+'), QStringLiteral("+++ b")));
    QVERIFY(!hasPrefixedLine(result.output, QLatin1Char('-'), QStringLiteral("--- a")));
}

void DiffToolTest::pureDeletion()
{
    DiffTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{"a", QStringLiteral("one\ntwo")},
                                  {"b", QStringLiteral("one")}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("-two")));
    QVERIFY(hasPrefixedLine(result.output, QLatin1Char('-'), QStringLiteral("--- a")));
    QVERIFY(!hasPrefixedLine(result.output, QLatin1Char('+'), QStringLiteral("+++ b")));
}

void DiffToolTest::pathMode()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-diff-XXXXXX"));
    QVERIFY(dir.isValid());
    const QString pathA = dir.filePath(QStringLiteral("a.txt"));
    const QString pathB = dir.filePath(QStringLiteral("b.txt"));
    QVERIFY(writeFile(pathA, QByteArray("old\nkeep\n")));
    QVERIFY(writeFile(pathB, QByteArray("new\nkeep\n")));

    DiffTool tool;
    const ToolResult result = runTool(
        tool, QJsonObject{{"a_path", pathA}, {"b_path", pathB}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("-old")));
    QVERIFY(result.output.contains(QStringLiteral("+new")));
}

void DiffToolTest::validation()
{
    DiffTool tool;

    // Both a and a_path supplied.
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"a", QStringLiteral("x")},
                                      {"a_path", QStringLiteral("/tmp/x")},
                                      {"b", QStringLiteral("y")}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("either")));
    }

    // Neither a nor a_path.
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"b", QStringLiteral("y")}});
        QVERIFY(!result.ok);
    }

    // Neither b nor b_path.
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"a", QStringLiteral("x")}});
        QVERIFY(!result.ok);
    }

    // Path outside the allowed roots.
    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"a", QStringLiteral("x")},
                                      {"b_path", QStringLiteral("/etc/passwd")}});
        QVERIFY(!result.ok);
    }

    // Nonexistent file inside /tmp.
    {
        QTemporaryDir dir(QStringLiteral("/tmp/assistant-diff-XXXXXX"));
        QVERIFY(dir.isValid());
        const ToolResult result =
            runTool(tool, QJsonObject{{"a", QStringLiteral("x")},
                                      {"b_path", dir.filePath(QStringLiteral("missing.txt"))}});
        QVERIFY(!result.ok);
    }

    // More than 2000 lines on one side.
    {
        QString many;
        for (int line = 0; line <= 2000; ++line)
            many += QStringLiteral("line\n");
        const ToolResult result =
            runTool(tool, QJsonObject{{"a", many}, {"b", QStringLiteral("x")}});
        QVERIFY(!result.ok);
    }

    // Binary file containing a NUL byte.
    {
        QTemporaryDir dir(QStringLiteral("/tmp/assistant-diff-XXXXXX"));
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("bin.dat"));
        QVERIFY(writeFile(path, QByteArray("text\0binary", 11)));
        const ToolResult result =
            runTool(tool, QJsonObject{{"a", QStringLiteral("x")}, {"b_path", path}});
        QVERIFY(!result.ok);
    }
}

QTEST_GUILESS_MAIN(DiffToolTest)

#include "DiffToolTest.moc"
