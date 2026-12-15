#include "EnvVarTool.h"
#include "SunTimesTool.h"
#include "WhichTool.h"

#include <QtTest>

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>

#include <cmath>

static ToolResult runWhich(WhichTool &tool, const QJsonObject &args)
{
    int calls = 0;
    ToolResult result;
    tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

static ToolResult runEnv(EnvVarTool &tool, const QJsonObject &args)
{
    int calls = 0;
    ToolResult result;
    tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

static ToolResult runSun(SunTimesTool &tool, const QJsonObject &args)
{
    int calls = 0;
    ToolResult result;
    tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

// Extracts an HH:MM field (minutes of day) from a labelled output line.
static int minutesOf(const QString &output, const QString &prefix)
{
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (!line.startsWith(prefix))
            continue;
        const QStringList parts = line.mid(prefix.size()).trimmed().split(QLatin1Char(':'));
        if (parts.size() != 2)
            return -1;
        return parts.at(0).toInt() * 60 + parts.at(1).toInt();
    }
    return -1;
}

class SysTextToolsTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void whichMetadata();
    void whichFindsShell();
    void whichNotFound();
    void whichRejectsPath();
    void whichRejectsOption();
    void envMetadata();
    void envListMode();
    void envReadsValue();
    void envRedactsSecret();
    void envMissing();
    void sunMetadata();
    void sunBerlinSummer();
    void sunBerlinWinter();
    void sunPolarNight();
    void sunPolarDay();
    void sunInvalidDate();
    void sunInvalidLatitude();
    void sunInvalidLongitude();
    void sunUnknownTimezone();
    void sunUtcTimezone();
};

void SysTextToolsTest::whichMetadata()
{
    WhichTool tool;
    QCOMPARE(tool.name(), QStringLiteral("which"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());
    QCOMPARE(tool.riskLevel(), ToolRisk::Safe);

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
    QVERIFY(schema.value(QStringLiteral("properties")).toObject().contains(
        QStringLiteral("command")));
    QVERIFY(schema.value(QStringLiteral("required")).toArray().contains(
        QStringLiteral("command")));
}

void SysTextToolsTest::whichFindsShell()
{
    const QString sh = QStandardPaths::findExecutable(QStringLiteral("sh"));
    const QString bash = QStandardPaths::findExecutable(QStringLiteral("bash"));
    if (sh.isEmpty() && bash.isEmpty())
        QSKIP("neither sh nor bash is on the PATH");

    const QString name = sh.isEmpty() ? QStringLiteral("bash") : QStringLiteral("sh");
    WhichTool tool;
    const ToolResult result = runWhich(tool, QJsonObject{{QStringLiteral("command"), name}});
    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("command: %1\npath: ").arg(name)));
    const QString path = result.output.section(QStringLiteral("path: "), 1).trimmed();
    QVERIFY(QFileInfo(path).isAbsolute());
}

void SysTextToolsTest::whichNotFound()
{
    WhichTool tool;
    const ToolResult result = runWhich(
        tool, QJsonObject{{QStringLiteral("command"),
                           QStringLiteral("definitely-not-installed-xyz-123")}});
    QVERIFY(!result.ok);
    QCOMPARE(result.error,
             QStringLiteral("not found on PATH: definitely-not-installed-xyz-123"));
}

void SysTextToolsTest::whichRejectsPath()
{
    WhichTool tool;
    const ToolResult result =
        runWhich(tool, QJsonObject{{QStringLiteral("command"), QStringLiteral("./sh")}});
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("command must be a bare program name"));
}

void SysTextToolsTest::whichRejectsOption()
{
    WhichTool tool;
    const ToolResult result =
        runWhich(tool, QJsonObject{{QStringLiteral("command"), QStringLiteral("-sh")}});
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("command must be a bare program name"));
}

void SysTextToolsTest::envMetadata()
{
    EnvVarTool tool;
    QCOMPARE(tool.name(), QStringLiteral("env_var"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QCOMPARE(tool.riskLevel(), ToolRisk::Privacy);
    QVERIFY(tool.isConcurrentSafe());
}

void SysTextToolsTest::envListMode()
{
    EnvVarTool tool;
    const ToolResult result = runEnv(tool, QJsonObject());
    QVERIFY(result.ok);

    const QStringList lines = result.output.split(QLatin1Char('\n'));
    QVERIFY(!lines.isEmpty());
    QVERIFY(QRegularExpression(QStringLiteral("^\\d+ variables$"))
                .match(lines.first())
                .hasMatch());
    for (const QString &line : lines)
        QVERIFY2(!line.contains(QLatin1Char('=')), qPrintable(line));
}

void SysTextToolsTest::envReadsValue()
{
    const QByteArray previous = qgetenv("ASSISTANT_TEST_PLAIN");
    qputenv("ASSISTANT_TEST_PLAIN", "hello");

    EnvVarTool tool;
    const ToolResult result =
        runEnv(tool, QJsonObject{{QStringLiteral("name"),
                                  QStringLiteral("ASSISTANT_TEST_PLAIN")}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("ASSISTANT_TEST_PLAIN=hello"));

    if (previous.isNull())
        qunsetenv("ASSISTANT_TEST_PLAIN");
    else
        qputenv("ASSISTANT_TEST_PLAIN", previous);
}

void SysTextToolsTest::envRedactsSecret()
{
    const QByteArray previous = qgetenv("ASSISTANT_TEST_TOKEN");
    qputenv("ASSISTANT_TEST_TOKEN", "s3cret");

    EnvVarTool tool;
    const ToolResult result =
        runEnv(tool, QJsonObject{{QStringLiteral("name"),
                                  QStringLiteral("ASSISTANT_TEST_TOKEN")}});
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("ASSISTANT_TEST_TOKEN=(redacted)"));
    QVERIFY(!result.output.contains(QStringLiteral("s3cret")));

    if (previous.isNull())
        qunsetenv("ASSISTANT_TEST_TOKEN");
    else
        qputenv("ASSISTANT_TEST_TOKEN", previous);
}

void SysTextToolsTest::envMissing()
{
    EnvVarTool tool;
    const ToolResult result =
        runEnv(tool, QJsonObject{{QStringLiteral("name"),
                                  QStringLiteral("ASSISTANT_TEST_MISSING")}});
    QVERIFY(!result.ok);
    QCOMPARE(result.error,
             QStringLiteral("environment variable ASSISTANT_TEST_MISSING is not set"));
}

void SysTextToolsTest::sunMetadata()
{
    SunTimesTool tool;
    QCOMPARE(tool.name(), QStringLiteral("sun_times"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());
    QCOMPARE(tool.riskLevel(), ToolRisk::Safe);

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("latitude")));
    QVERIFY(required.contains(QStringLiteral("longitude")));

    const QJsonObject timezone = schema.value(QStringLiteral("properties"))
                                     .toObject()
                                     .value(QStringLiteral("timezone"))
                                     .toObject();
    QCOMPARE(timezone.value(QStringLiteral("default")).toString(), QStringLiteral("local"));
}

void SysTextToolsTest::sunBerlinSummer()
{
    SunTimesTool tool;
    const ToolResult result =
        runSun(tool, QJsonObject{{QStringLiteral("date"), QStringLiteral("2026-06-21")},
                                 {QStringLiteral("latitude"), 52.52},
                                 {QStringLiteral("longitude"), 13.405},
                                 {QStringLiteral("timezone"), QStringLiteral("Europe/Berlin")}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("timezone: Europe/Berlin")));

    const int sunrise = minutesOf(result.output, QStringLiteral("sunrise: "));
    const int sunset = minutesOf(result.output, QStringLiteral("sunset: "));
    const int dayLength = minutesOf(result.output, QStringLiteral("day length: "));
    QVERIFY(sunrise >= 0);
    QVERIFY(sunset >= 0);
    QVERIFY(dayLength >= 0);
    QVERIFY(std::abs(sunrise - (4 * 60 + 43)) <= 4);
    QVERIFY(std::abs(sunset - (21 * 60 + 33)) <= 4);
    QVERIFY(dayLength >= 16 * 60 + 45);
    QVERIFY(dayLength <= 16 * 60 + 55);
}

void SysTextToolsTest::sunBerlinWinter()
{
    SunTimesTool tool;
    const ToolResult result =
        runSun(tool, QJsonObject{{QStringLiteral("date"), QStringLiteral("2026-12-21")},
                                 {QStringLiteral("latitude"), 52.52},
                                 {QStringLiteral("longitude"), 13.405},
                                 {QStringLiteral("timezone"), QStringLiteral("Europe/Berlin")}});
    QVERIFY(result.ok);

    const int sunrise = minutesOf(result.output, QStringLiteral("sunrise: "));
    const int sunset = minutesOf(result.output, QStringLiteral("sunset: "));
    QVERIFY(sunrise >= 0);
    QVERIFY(sunset >= 0);
    QVERIFY(std::abs(sunrise - (8 * 60 + 15)) <= 4);
    QVERIFY(std::abs(sunset - (15 * 60 + 53)) <= 4);
}

void SysTextToolsTest::sunPolarNight()
{
    SunTimesTool tool;
    const ToolResult result =
        runSun(tool, QJsonObject{{QStringLiteral("date"), QStringLiteral("2026-12-21")},
                                 {QStringLiteral("latitude"), 78.22},
                                 {QStringLiteral("longitude"), 15.65},
                                 {QStringLiteral("timezone"), QStringLiteral("UTC")}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("sunrise: (polar night")));
}

void SysTextToolsTest::sunPolarDay()
{
    SunTimesTool tool;
    const ToolResult result =
        runSun(tool, QJsonObject{{QStringLiteral("date"), QStringLiteral("2026-06-21")},
                                 {QStringLiteral("latitude"), 78.22},
                                 {QStringLiteral("longitude"), 15.65},
                                 {QStringLiteral("timezone"), QStringLiteral("UTC")}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("sunrise: (polar day")));
    QVERIFY(result.output.contains(QStringLiteral("day length: (24:00)")));
}

void SysTextToolsTest::sunInvalidDate()
{
    SunTimesTool tool;
    const ToolResult result =
        runSun(tool, QJsonObject{{QStringLiteral("date"), QStringLiteral("2026-13-45")},
                                 {QStringLiteral("latitude"), 52.52},
                                 {QStringLiteral("longitude"), 13.405}});
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("invalid date: 2026-13-45"));
}

void SysTextToolsTest::sunInvalidLatitude()
{
    SunTimesTool tool;
    const ToolResult result =
        runSun(tool, QJsonObject{{QStringLiteral("latitude"), 91},
                                 {QStringLiteral("longitude"), 13.405}});
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("latitude must be between -90 and 90"));
}

void SysTextToolsTest::sunInvalidLongitude()
{
    SunTimesTool tool;
    const ToolResult result =
        runSun(tool, QJsonObject{{QStringLiteral("latitude"), 52.52},
                                 {QStringLiteral("longitude"), 181}});
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("longitude must be between -180 and 180"));
}

void SysTextToolsTest::sunUnknownTimezone()
{
    SunTimesTool tool;
    const ToolResult result =
        runSun(tool, QJsonObject{{QStringLiteral("latitude"), 52.52},
                                 {QStringLiteral("longitude"), 13.405},
                                 {QStringLiteral("timezone"), QStringLiteral("Mars/Olympus")}});
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("unknown timezone: Mars/Olympus"));
}

void SysTextToolsTest::sunUtcTimezone()
{
    SunTimesTool tool;
    const ToolResult result =
        runSun(tool, QJsonObject{{QStringLiteral("date"), QStringLiteral("2026-06-21")},
                                 {QStringLiteral("latitude"), 52.52},
                                 {QStringLiteral("longitude"), 13.405},
                                 {QStringLiteral("timezone"), QStringLiteral("UTC")}});
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("timezone: UTC")));
}

QTEST_GUILESS_MAIN(SysTextToolsTest)

#include "SysTextToolsTest.moc"
