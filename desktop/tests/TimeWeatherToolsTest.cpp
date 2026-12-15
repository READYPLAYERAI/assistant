#include "TimeTool.h"
#include "WeatherTool.h"

#include <QtTest>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QTimeZone>
#include <QUrl>

#include <cmath>

static TimeTool::Clock fixedClock()
{
    return []() {
        return QDateTime(QDate(2026, 12, 13), QTime(12, 0, 0), QTimeZone::utc());
    };
}

static ToolResult runTool(TimeTool &tool, const QJsonObject &args)
{
    int calls = 0;
    ToolResult result;
    tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

class TimeToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void currentFixedClock();
    void currentLocal();
    void difference();
    void differenceNegative();
    void addDays();
    void addMonths();
    void parseIsoDate();
    void parseIsoDateTime();
    void parseKeywords();
    void parseWeekdays();
    void parseRelative();
    void parseCaseInsensitive();
    void parseUnknownText();
    void parseMissingText();
    void parseInvalidTimezone();
    void rejectsBadArguments();
};

void TimeToolTest::metadata()
{
    TimeTool tool;
    QCOMPARE(tool.name(), QStringLiteral("now"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("operation")));
    QVERIFY(properties.contains(QStringLiteral("timezone")));
    QVERIFY(properties.contains(QStringLiteral("date")));
    QVERIFY(properties.contains(QStringLiteral("end_date")));
    QVERIFY(properties.contains(QStringLiteral("amount")));
    QVERIFY(properties.contains(QStringLiteral("unit")));
    QVERIFY(properties.contains(QStringLiteral("text")));

    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);

    QVERIFY(!schema.contains(QStringLiteral("required"))
            || schema.value(QStringLiteral("required")).toArray().isEmpty());
}

void TimeToolTest::currentFixedClock()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"timezone", "UTC"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("2026-12-13 12:00:00")));
    QVERIFY(result.output.contains(QStringLiteral("UTC+00:00")));
    QVERIFY(result.output.contains(QStringLiteral("Sunday")));
}

void TimeToolTest::currentLocal()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "current"}});

    QVERIFY(result.ok);
    QVERIFY(!result.output.isEmpty());
}

void TimeToolTest::difference()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "difference"},
                                                        {"date", "2026-12-13"},
                                                        {"end_date", "2026-12-25"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("12 days")));
}

void TimeToolTest::differenceNegative()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "difference"},
                                                        {"date", "2026-12-25"},
                                                        {"end_date", "2026-12-13"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("-12 days")));
}

void TimeToolTest::addDays()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "add"},
                                                        {"date", "2026-12-13"},
                                                        {"amount", 30},
                                                        {"unit", "days"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("2027-01-12")));
}

void TimeToolTest::addMonths()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "add"},
                                                        {"date", "2026-01-31"},
                                                        {"amount", 1},
                                                        {"unit", "months"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("2026-02-28")));
}

void TimeToolTest::parseIsoDate()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                        {"text", "2026-12-25"},
                                                        {"timezone", "UTC"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("2026-12-25 (Friday), epoch ")));
    const qint64 expected =
        QDateTime(QDate(2026, 12, 25), QTime(0, 0), QTimeZone::utc()).toSecsSinceEpoch();
    QVERIFY(result.output.endsWith(QString::number(expected)));
}

void TimeToolTest::parseIsoDateTime()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                        {"text", "2026-12-25T18:30:00"},
                                                        {"timezone", "UTC"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral("2026-12-25T18:30:00 (Friday), epoch ")));
    const qint64 expected =
        QDateTime(QDate(2026, 12, 25), QTime(18, 30, 0), QTimeZone::utc()).toSecsSinceEpoch();
    QVERIFY(result.output.endsWith(QString::number(expected)));
}

void TimeToolTest::parseKeywords()
{
    TimeTool tool(fixedClock());

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "today"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-13 (Sunday)")));
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "tomorrow"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-14 (Monday)")));
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "yesterday"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-12 (Saturday)")));
    }
}

void TimeToolTest::parseWeekdays()
{
    TimeTool tool(fixedClock());

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "friday"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-18")));
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "next monday"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-14")));
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "last friday"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-11")));
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "sunday"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-20")));
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "last sunday"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-06")));
    }
}

void TimeToolTest::parseRelative()
{
    TimeTool tool(fixedClock());

    const struct {
        const char *text;
        const char *prefix;
    } cases[] = {
        {"+3d", "2026-12-16"},   {"-2w", "2026-11-29"},
        {"in 2 weeks", "2026-12-27"}, {"2 days ago", "2026-12-11"},
        {"+1m", "2027-01-13"},   {"-1y", "2025-12-13"},
    };

    for (const auto &testCase : cases) {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", testCase.text},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QString::fromLatin1(testCase.prefix)));
    }
}

void TimeToolTest::parseCaseInsensitive()
{
    TimeTool tool(fixedClock());

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "TOMORROW"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-14 (Monday)")));
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                            {"text", "Next Friday"},
                                                            {"timezone", "UTC"}});
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("2026-12-18 (Friday)")));
    }
}

void TimeToolTest::parseUnknownText()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                        {"text", "someday"},
                                                        {"timezone", "UTC"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("cannot parse \"someday\"")));
    QVERIFY(result.error.contains(QStringLiteral("supported forms")));
}

void TimeToolTest::parseMissingText()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                        {"timezone", "UTC"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("text is required for operation \"parse\"")));
}

void TimeToolTest::parseInvalidTimezone()
{
    TimeTool tool(fixedClock());
    const ToolResult result = runTool(tool, QJsonObject{{"operation", "parse"},
                                                        {"text", "today"},
                                                        {"timezone", "Mars/Base"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("unknown timezone")));
}

void TimeToolTest::rejectsBadArguments()
{
    TimeTool tool(fixedClock());

    {
        const ToolResult result = runTool(tool, QJsonObject{{"timezone", "Not/AZone"}});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "difference"},
                                                            {"date", "2026-13-99"},
                                                            {"end_date", "2026-12-25"}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "difference"},
                                                            {"date", "2026-12-13"}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "sideways"}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = runTool(
            tool, QJsonObject{{"operation", "add"}, {"amount", 1.5}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"operation", "add"},
                                                            {"amount", 1},
                                                            {"unit", "fortnights"}});
        QVERIFY(!result.ok);
    }
}

static QJsonObject geocodePayload()
{
    return QJsonObject{
        {"results", QJsonArray{QJsonObject{
            {"name", "Berlin"}, {"country", "Germany"},
            {"latitude", 52.52}, {"longitude", 13.41},
            {"timezone", "Europe/Berlin"}}}}};
}

static QJsonObject forecastPayload()
{
    return QJsonObject{
        {"latitude", 52.52}, {"longitude", 13.41},
        {"timezone", "Europe/Berlin"},
        {"current_units", QJsonObject{
            {"temperature_2m", "°C"}, {"relative_humidity_2m", "%"},
            {"apparent_temperature", "°C"}, {"precipitation", "mm"},
            {"wind_speed_10m", "km/h"}, {"wind_direction_10m", "°"}}},
        {"current", QJsonObject{
            {"time", "2026-12-13T03:30"}, {"temperature_2m", -0.6},
            {"relative_humidity_2m", 87}, {"apparent_temperature", -3.5},
            {"is_day", 0}, {"precipitation", 0.0}, {"weather_code", 3},
            {"wind_speed_10m", 3.1}, {"wind_direction_10m", 249}}},
        {"daily_units", QJsonObject{
            {"weather_code", "wmo code"}, {"temperature_2m_max", "°C"},
            {"temperature_2m_min", "°C"}, {"precipitation_probability_max", "%"}}},
        {"daily", QJsonObject{
            {"time", QJsonArray{"2026-12-13", "2026-12-14", "2026-12-15"}},
            {"weather_code", QJsonArray{80, 77, 61}},
            {"temperature_2m_max", QJsonArray{1.6, 2.0, 8.5}},
            {"temperature_2m_min", QJsonArray{-0.9, -0.8, 0.5}},
            {"precipitation_probability_max", QJsonArray{100, 33, 87}}}}};
}

static WeatherTool::JsonFetcher makeFetcher(QStringList *urls, bool geocodeFound = true)
{
    return [urls, geocodeFound](const QUrl &url, auto done) {
        if (urls)
            urls->append(url.toString());
        if (url.host().contains(QStringLiteral("geocoding"))) {
            done(true, geocodeFound ? geocodePayload() : QJsonObject{{"results", QJsonArray{}}},
                 QString());
        } else {
            done(true, forecastPayload(), QString());
        }
    };
}

static ToolResult runWeather(WeatherTool &tool, const QJsonObject &args)
{
    int calls = 0;
    ToolResult result;
    tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

class WeatherToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void currentOnly();
    void forecastThreeDays();
    void imperialRequestsFahrenheit();
    void locationNotFound();
    void reportsFetchError();
    void reportsMalformedForecast();
    void cancelSuppressesCallback();
    void rejectsBadArguments();
};

void WeatherToolTest::metadata()
{
    WeatherTool tool;
    QCOMPARE(tool.name(), QStringLiteral("weather"));
    QCOMPARE(tool.timeoutMs(), 20000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("location")));
    QVERIFY(properties.contains(QStringLiteral("days")));
    QVERIFY(properties.contains(QStringLiteral("units")));
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("location")));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
}

void WeatherToolTest::currentOnly()
{
    WeatherTool tool(makeFetcher(nullptr));
    const ToolResult result = runWeather(tool, QJsonObject{{"location", "Berlin"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("Berlin")));
    QVERIFY(result.output.contains(QStringLiteral("Germany")));
    QVERIFY(result.output.contains(QStringLiteral("overcast")));
    QVERIFY(result.output.contains(QStringLiteral("Current:")));
    QVERIFY(result.output.contains(QStringLiteral("Today (")));
    QVERIFY(!result.output.contains(QStringLiteral("2026-12-14")));
}

void WeatherToolTest::forecastThreeDays()
{
    WeatherTool tool(makeFetcher(nullptr));
    const ToolResult result =
        runWeather(tool, QJsonObject{{"location", "Berlin"}, {"days", 3}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("2026-12-14")));
    QVERIFY(result.output.contains(QStringLiteral("2026-12-15")));
}

void WeatherToolTest::imperialRequestsFahrenheit()
{
    QStringList urls;
    WeatherTool imperial(makeFetcher(&urls));
    const ToolResult result =
        runWeather(imperial, QJsonObject{{"location", "Berlin"}, {"units", "imperial"}});
    QVERIFY(result.ok);

    int hits = 0;
    for (const QString &url : urls) {
        if (url.contains(QStringLiteral("temperature_unit=fahrenheit")))
            ++hits;
    }
    QCOMPARE(hits, 1);

    QStringList metricUrls;
    WeatherTool metric(makeFetcher(&metricUrls));
    const ToolResult metricResult =
        runWeather(metric, QJsonObject{{"location", "Berlin"}});
    QVERIFY(metricResult.ok);
    for (const QString &url : metricUrls)
        QVERIFY(!url.contains(QStringLiteral("temperature_unit=fahrenheit")));
}

void WeatherToolTest::locationNotFound()
{
    QStringList urls;
    WeatherTool tool(makeFetcher(&urls, false));
    const ToolResult result = runWeather(tool, QJsonObject{{"location", "Atlantis"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("not found")));
}

void WeatherToolTest::reportsFetchError()
{
    WeatherTool tool([](const QUrl &, auto done) {
        done(false, {}, QStringLiteral("boom"));
    });
    const ToolResult result = runWeather(tool, QJsonObject{{"location", "Berlin"}});

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("boom"));
}

void WeatherToolTest::reportsMalformedForecast()
{
    WeatherTool tool([](const QUrl &url, auto done) {
        if (url.host().contains(QStringLiteral("geocoding")))
            done(true, geocodePayload(), QString());
        else
            done(true, QJsonObject{}, QString());
    });
    const ToolResult result = runWeather(tool, QJsonObject{{"location", "Berlin"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("unavailable")));
}

void WeatherToolTest::cancelSuppressesCallback()
{
    std::function<void(bool, const QJsonObject &, const QString &)> saved;
    WeatherTool tool([&](const QUrl &, auto done) { saved = done; });
    int calls = 0;
    tool.run(QJsonObject{{"location", "Berlin"}}, [&](const ToolResult &) { ++calls; });
    QVERIFY(saved != nullptr);
    tool.cancel();
    saved(true, geocodePayload(), QString());
    QCOMPARE(calls, 0);
}

void WeatherToolTest::rejectsBadArguments()
{
    WeatherTool tool(makeFetcher(nullptr));

    {
        const ToolResult result = runWeather(tool, QJsonObject{});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    {
        const ToolResult result = runWeather(tool, QJsonObject{{"location", "   "}});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    {
        const ToolResult result =
            runWeather(tool, QJsonObject{{"location", "Berlin"}, {"days", 0}});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    {
        const ToolResult result =
            runWeather(tool, QJsonObject{{"location", "Berlin"}, {"days", 8}});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    {
        const ToolResult result =
            runWeather(tool, QJsonObject{{"location", "Berlin"}, {"days", 1.5}});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    {
        const ToolResult result =
            runWeather(tool, QJsonObject{{"location", "Berlin"}, {"units", "kelvin"}});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    int status = 0;
    TimeToolTest timeTc;
    status |= QTest::qExec(&timeTc, argc, argv);
    WeatherToolTest weatherTc;
    status |= QTest::qExec(&weatherTc, argc, argv);
    return status;
}

#include "TimeWeatherToolsTest.moc"
