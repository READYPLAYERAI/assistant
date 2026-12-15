#include "ClipboardReadTool.h"

#include <QtTest>
#include <QJsonObject>

namespace {

ToolResult runTool(ClipboardReadTool &tool, int &calls)
{
    ToolResult result;
    calls = 0;
    tool.run(QJsonObject{}, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    return result;
}

} // namespace

class ClipboardReadToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void readsInjectedText();
    void handlesEmptyClipboard();
    void truncatesLargeText();
    void truncatesUtf8Safely();
    void defaultConstructorWorks();
};

void ClipboardReadToolTest::metadata()
{
    ClipboardReadTool tool([] { return QStringLiteral("ignored"); });

    QCOMPARE(tool.name(), QStringLiteral("clipboard_read"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
    QVERIFY(schema.value(QStringLiteral("properties")).toObject().isEmpty());
    QVERIFY(!schema.contains(QStringLiteral("required")));
}

void ClipboardReadToolTest::readsInjectedText()
{
    ClipboardReadTool tool([] { return QStringLiteral("hello"); });

    int calls = 0;
    const ToolResult result = runTool(tool, calls);
    QCOMPARE(calls, 1);
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("hello"));
    QVERIFY(result.error.isEmpty());
}

void ClipboardReadToolTest::handlesEmptyClipboard()
{
    ClipboardReadTool tool([] { return QString(); });

    int calls = 0;
    const ToolResult result = runTool(tool, calls);
    QCOMPARE(calls, 1);
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("(clipboard is empty)"));
}

void ClipboardReadToolTest::truncatesLargeText()
{
    ClipboardReadTool tool([] { return QString(150000, QLatin1Char('a')); });

    int calls = 0;
    const ToolResult result = runTool(tool, calls);
    QCOMPARE(calls, 1);
    QVERIFY(result.ok);
    QCOMPARE(result.output.left(102400), QString(102400, QLatin1Char('a')));
    QVERIFY(result.output.endsWith(QStringLiteral("\n[truncated at 100 KiB]")));
}

void ClipboardReadToolTest::truncatesUtf8Safely()
{
    {
        ClipboardReadTool tool([] {
            return QString(102397, QLatin1Char('a')) + QStringLiteral("€")
                   + QString(100, QLatin1Char('b'));
        });

        int calls = 0;
        const ToolResult result = runTool(tool, calls);
        QCOMPARE(calls, 1);
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QString(102397, QLatin1Char('a'))
                                        + QStringLiteral("€")));
        QVERIFY(result.output.endsWith(QStringLiteral("\n[truncated at 100 KiB]")));
        QVERIFY(!result.output.contains(QChar(0xFFFD)));
    }

    {
        ClipboardReadTool tool([] {
            return QString(102399, QLatin1Char('a')) + QStringLiteral("€")
                   + QString(100, QLatin1Char('b'));
        });

        int calls = 0;
        const ToolResult result = runTool(tool, calls);
        QCOMPARE(calls, 1);
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QString(102399, QLatin1Char('a'))
                                        + QStringLiteral("\n[truncated at 100 KiB]")));
        QVERIFY(!result.output.contains(QChar(0xFFFD)));
        QVERIFY(!result.output.contains(QStringLiteral("€")));
    }
}

void ClipboardReadToolTest::defaultConstructorWorks()
{
    ClipboardReadTool tool;

    int calls = 0;
    const ToolResult result = runTool(tool, calls);
    QCOMPARE(calls, 1);
    QVERIFY(result.ok);
    QVERIFY(!result.output.isEmpty());
}

QTEST_MAIN(ClipboardReadToolTest)

#include "ClipboardReadToolTest.moc"
