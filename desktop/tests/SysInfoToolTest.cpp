#include "SysInfoTool.h"

#include <QtTest>
#include <QJsonArray>
#include <QJsonObject>

namespace {

ToolResult runTool(SysInfoTool &tool, const QJsonObject &args, int line)
{
    int calls = 0;
    ToolResult result;
    tool.run(args, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once", __FILE__, line);
    return result;
}

} // namespace

class SysInfoToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void defaults();
    void sectionOs();
    void sectionUptime();
    void sectionCpu();
    void sectionMemory();
    void sectionDisk();
    void sectionBattery();
    void processesLimit();
    void rejectsBadArguments();
};

void SysInfoToolTest::metadata()
{
    SysInfoTool tool;
    QCOMPARE(tool.name(), QStringLiteral("sys_info"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("section")));
    QVERIFY(properties.contains(QStringLiteral("limit")));

    QCOMPARE(properties.value(QStringLiteral("section"))
                 .toObject()
                 .value(QStringLiteral("type"))
                 .toString(),
             QStringLiteral("string"));
    const QJsonArray sectionEnum = properties.value(QStringLiteral("section"))
                                       .toObject()
                                       .value(QStringLiteral("enum"))
                                       .toArray();
    const QStringList expected{QStringLiteral("all"),
                               QStringLiteral("os"),
                               QStringLiteral("uptime"),
                               QStringLiteral("cpu"),
                               QStringLiteral("memory"),
                               QStringLiteral("disk"),
                               QStringLiteral("battery"),
                               QStringLiteral("processes")};
    QCOMPARE(sectionEnum.size(), expected.size());
    for (const QString &value : expected) {
        QVERIFY2(sectionEnum.contains(QJsonValue(value)), qPrintable(value));
    }

    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
}

void SysInfoToolTest::defaults()
{
    SysInfoTool tool;
    const ToolResult result = runTool(tool, QJsonObject{}, __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("[OS]")));
    QVERIFY(result.output.contains(QStringLiteral("[Uptime]")));
    QVERIFY(result.output.contains(QStringLiteral("[CPU]")));
    QVERIFY(result.output.contains(QStringLiteral("[Memory]")));
    QVERIFY(result.output.contains(QStringLiteral("[Disk]")));
    QVERIFY(result.output.contains(QStringLiteral("[Battery]")));
    QVERIFY(!result.output.contains(QStringLiteral("[Processes]")));
}

void SysInfoToolTest::sectionOs()
{
    SysInfoTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{QStringLiteral("section"), QStringLiteral("os")}}, __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("[OS]")));
    QVERIFY(result.output.contains(QStringLiteral("Product:")));
    QVERIFY(result.output.contains(QStringLiteral("Kernel:")));
    QVERIFY(result.output.contains(QStringLiteral("Architecture:")));
    QVERIFY(result.output.contains(QStringLiteral("Hostname:")));
}

void SysInfoToolTest::sectionUptime()
{
    SysInfoTool tool;
    const ToolResult result = runTool(
        tool, QJsonObject{{QStringLiteral("section"), QStringLiteral("uptime")}}, __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("[Uptime]")));
    QVERIFY(result.output.contains(QStringLiteral("Up:")));
    QVERIFY(result.output.contains(QStringLiteral("Load average:")));
}

void SysInfoToolTest::sectionCpu()
{
    SysInfoTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{QStringLiteral("section"), QStringLiteral("cpu")}}, __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("[CPU]")));
    QVERIFY(result.output.contains(QStringLiteral("Model:")));
    QVERIFY(result.output.contains(QStringLiteral("Cores:")));
    QVERIFY(result.output.contains(QStringLiteral("Load average:")));
}

void SysInfoToolTest::sectionMemory()
{
    SysInfoTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{QStringLiteral("section"), QStringLiteral("memory")}}, __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("[Memory]")));
    QVERIFY(result.output.contains(QStringLiteral("MemTotal:")));
    QVERIFY(result.output.contains(QStringLiteral("MemAvailable:")));
}

void SysInfoToolTest::sectionDisk()
{
    SysInfoTool tool;
    const ToolResult result =
        runTool(tool, QJsonObject{{QStringLiteral("section"), QStringLiteral("disk")}}, __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("[Disk]")));
    QVERIFY(result.output.contains(QStringLiteral("GiB"))
            || result.output.contains(QStringLiteral("No mounted filesystems.")));
}

void SysInfoToolTest::sectionBattery()
{
    SysInfoTool tool;
    const ToolResult result = runTool(
        tool, QJsonObject{{QStringLiteral("section"), QStringLiteral("battery")}}, __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("[Battery]")));
    QVERIFY(result.output.contains(QStringLiteral("%"))
            || result.output.contains(QStringLiteral("No battery found.")));
}

void SysInfoToolTest::processesLimit()
{
    SysInfoTool tool;
    const ToolResult result = runTool(
        tool,
        QJsonObject{{QStringLiteral("section"), QStringLiteral("processes")},
                    {QStringLiteral("limit"), 3}},
        __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("[Processes]")));

    const QStringList lines = result.output.split(QLatin1Char('\n'));
    if (result.output.contains(QStringLiteral("No processes found."))) {
        QCOMPARE(lines.size(), 2);
    } else {
        QVERIFY(lines.size() - 1 <= 3);
    }
}

void SysInfoToolTest::rejectsBadArguments()
{
    SysInfoTool tool;

    const QString sectionError =
        QStringLiteral("section must be one of: all, os, uptime, cpu, memory, disk, battery, "
                       "processes");
    const QString limitError = QStringLiteral("limit must be an integer between 1 and 100");

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{QStringLiteral("section"), QStringLiteral("gpu")}}, __LINE__);
        QVERIFY(!result.ok);
        QCOMPARE(result.error, sectionError);
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{QStringLiteral("limit"), 2.5}}, __LINE__);
        QVERIFY(!result.ok);
        QCOMPARE(result.error, limitError);
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{QStringLiteral("limit"), QStringLiteral("5")}}, __LINE__);
        QVERIFY(!result.ok);
        QCOMPARE(result.error, limitError);
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{QStringLiteral("limit"), 0}}, __LINE__);
        QVERIFY(!result.ok);
        QCOMPARE(result.error, limitError);
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{QStringLiteral("limit"), 101}}, __LINE__);
        QVERIFY(!result.ok);
        QCOMPARE(result.error, limitError);
    }
}

QTEST_GUILESS_MAIN(SysInfoToolTest)

#include "SysInfoToolTest.moc"
