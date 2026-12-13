#include "WeatherTool.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

QString weatherCondition(int code)
{
    switch (code) {
    case 0:
        return QStringLiteral("clear sky");
    case 1:
        return QStringLiteral("mainly clear");
    case 2:
        return QStringLiteral("partly cloudy");
    case 3:
        return QStringLiteral("overcast");
    case 45:
    case 48:
        return QStringLiteral("fog");
    case 51:
        return QStringLiteral("light drizzle");
    case 53:
        return QStringLiteral("moderate drizzle");
    case 55:
        return QStringLiteral("dense drizzle");
    case 56:
    case 57:
        return QStringLiteral("freezing drizzle");
    case 61:
        return QStringLiteral("slight rain");
    case 63:
        return QStringLiteral("moderate rain");
    case 65:
        return QStringLiteral("heavy rain");
    case 66:
    case 67:
        return QStringLiteral("freezing rain");
    case 71:
        return QStringLiteral("slight snow");
    case 73:
        return QStringLiteral("moderate snow");
    case 75:
        return QStringLiteral("heavy snow");
    case 77:
        return QStringLiteral("snow grains");
    case 80:
        return QStringLiteral("slight rain showers");
    case 81:
        return QStringLiteral("moderate rain showers");
    case 82:
        return QStringLiteral("violent rain showers");
    case 85:
    case 86:
        return QStringLiteral("snow showers");
    case 95:
        return QStringLiteral("thunderstorm");
    case 96:
    case 99:
        return QStringLiteral("thunderstorm with hail");
    default:
        return QStringLiteral("weather code %1").arg(code);
    }
}

QString windCompass(double degrees)
{
    static const char *const directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    long index = std::lround(degrees / 45.0) % 8;
    if (index < 0)
        index += 8;
    return QString::fromLatin1(directions[index]);
}

double numberAt(const QJsonArray &array, int index, double fallback = 0.0)
{
    if (index < 0 || index >= array.size())
        return fallback;
    return array.at(index).toDouble(fallback);
}

int intAt(const QJsonArray &array, int index, int fallback = 0)
{
    if (index < 0 || index >= array.size())
        return fallback;
    return array.at(index).toInt(fallback);
}

} // namespace

WeatherTool::WeatherTool(JsonFetcher fetcher)
    : m_fetcher(std::move(fetcher))
{
}

WeatherTool::~WeatherTool() = default;

QString WeatherTool::name() const
{
    return QStringLiteral("weather");
}

QString WeatherTool::description() const
{
    return QStringLiteral(
        "Report the current weather and a short daily forecast for a location, using "
        "Open-Meteo. location is a city name such as \"Berlin\" or \"Paris, France\". "
        "days is the number of forecast days to show including today (1-7, default 1). "
        "units is \"metric\" (default, °C and km/h) or \"imperial\" (°F and mph). Requires "
        "internet access; no API key is needed.");
}

QJsonObject WeatherTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("location"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("City name, e.g. \"Berlin\" or \"Paris, France\".")}});
    properties.insert(QStringLiteral("days"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("description"),
         QStringLiteral("Number of forecast days including today (1-7, default 1).")}});
    properties.insert(QStringLiteral("units"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("enum"), QJsonArray{QStringLiteral("metric"), QStringLiteral("imperial")}},
        {QStringLiteral("description"),
         QStringLiteral("\"metric\" (default, °C and km/h) or \"imperial\" (°F and mph).")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("location")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int WeatherTool::timeoutMs() const
{
    return 20000;
}

void WeatherTool::run(const QJsonObject &arguments,
                      std::function<void(const ToolResult &)> done)
{
    const QString location = arguments.value(QStringLiteral("location")).toString().trimmed();
    if (location.isEmpty()) {
        done(ToolResult{false, {}, QStringLiteral("location is required")});
        return;
    }

    int days = 1;
    const QJsonValue rawDays = arguments.value(QStringLiteral("days"));
    if (!rawDays.isUndefined() && !rawDays.isNull()) {
        if (!rawDays.isDouble()) {
            done(ToolResult{false, {}, QStringLiteral("days must be an integer between 1 and 7")});
            return;
        }
        const double value = rawDays.toDouble();
        if (value < 1.0 || value > 7.0 || value != std::floor(value)) {
            done(ToolResult{false, {}, QStringLiteral("days must be an integer between 1 and 7")});
            return;
        }
        days = static_cast<int>(value);
    }

    QString units = arguments.value(QStringLiteral("units")).toString().trimmed().toLower();
    if (units.isEmpty())
        units = QStringLiteral("metric");
    else if (units != QStringLiteral("metric") && units != QStringLiteral("imperial")) {
        done(ToolResult{false, {}, QStringLiteral("units must be \"metric\" or \"imperial\"")});
        return;
    }
    const bool imperial = units == QStringLiteral("imperial");

    const quint64 generation = m_generation;

    geocode(location, [this, days, imperial, done, generation](
                          bool ok, const QJsonObject &geo, const QString &error) {
        if (generation != m_generation)
            return;
        if (!ok) {
            done(ToolResult{false, {}, error});
            return;
        }

        const double latitude = geo.value(QStringLiteral("latitude")).toDouble();
        const double longitude = geo.value(QStringLiteral("longitude")).toDouble();

        QUrl url(QStringLiteral("https://api.open-meteo.com/v1/forecast"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("latitude"), QString::number(latitude, 'f', 6));
        query.addQueryItem(QStringLiteral("longitude"), QString::number(longitude, 'f', 6));
        query.addQueryItem(
            QStringLiteral("current"),
            QStringLiteral("temperature_2m,relative_humidity_2m,apparent_temperature,is_day,"
                           "precipitation,weather_code,wind_speed_10m,wind_direction_10m"));
        query.addQueryItem(QStringLiteral("daily"),
                           QStringLiteral("weather_code,temperature_2m_max,temperature_2m_min,"
                                          "precipitation_probability_max"));
        query.addQueryItem(QStringLiteral("timezone"), QStringLiteral("auto"));
        query.addQueryItem(QStringLiteral("forecast_days"), QString::number(days));
        if (imperial) {
            query.addQueryItem(QStringLiteral("temperature_unit"), QStringLiteral("fahrenheit"));
            query.addQueryItem(QStringLiteral("wind_speed_unit"), QStringLiteral("mph"));
            query.addQueryItem(QStringLiteral("precipitation_unit"), QStringLiteral("inch"));
        }
        url.setQuery(query);

        auto forecastDone = [this, geo, days, done, generation](
                                bool forecastOk, const QJsonObject &forecast,
                                const QString &forecastError) {
            if (generation != m_generation)
                return;
            if (!forecastOk) {
                done(ToolResult{false, {}, forecastError});
                return;
            }
            complete(geo, forecast, days, done);
        };

        if (m_fetcher) {
            m_fetcher(url, forecastDone);
        } else {
            fetchDefault(url, forecastDone);
        }
    });
}

void WeatherTool::geocode(const QString &location,
                          std::function<void(bool, const QJsonObject &, const QString &)> done)
{
    QUrl url(QStringLiteral("https://geocoding-api.open-meteo.com/v1/search"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("name"), location);
    query.addQueryItem(QStringLiteral("count"), QStringLiteral("1"));
    query.addQueryItem(QStringLiteral("language"), QStringLiteral("en"));
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    url.setQuery(query);

    auto callback = [done, location](bool ok, const QJsonObject &json, const QString &error) {
        if (!ok) {
            done(false, {}, error);
            return;
        }
        const QJsonArray results = json.value(QStringLiteral("results")).toArray();
        if (results.isEmpty()) {
            done(false, {}, QStringLiteral("location \"%1\" not found").arg(location));
            return;
        }
        done(true, results.at(0).toObject(), {});
    };

    if (m_fetcher) {
        m_fetcher(url, callback);
    } else {
        fetchDefault(url, callback);
    }
}

void WeatherTool::complete(const QJsonObject &geo, const QJsonObject &forecast, int days,
                           std::function<void(const ToolResult &)> done)
{
    const QString name = geo.value(QStringLiteral("name")).toString();
    const QString country = geo.value(QStringLiteral("country")).toString();
    const double latitude = geo.value(QStringLiteral("latitude")).toDouble();
    const double longitude = geo.value(QStringLiteral("longitude")).toDouble();

    const QJsonObject current = forecast.value(QStringLiteral("current")).toObject();
    if (current.isEmpty()) {
        done(ToolResult{false, {},
                        QStringLiteral("weather data is unavailable for \"%1\"").arg(name)});
        return;
    }

    const QJsonObject currentUnits = forecast.value(QStringLiteral("current_units")).toObject();
    const QJsonObject dailyUnits = forecast.value(QStringLiteral("daily_units")).toObject();

    const QString tempUnit =
        currentUnits.value(QStringLiteral("temperature_2m")).toString(QStringLiteral("°C"));
    const QString humidityUnit =
        currentUnits.value(QStringLiteral("relative_humidity_2m")).toString(QStringLiteral("%"));
    const QString windUnit =
        currentUnits.value(QStringLiteral("wind_speed_10m")).toString(QStringLiteral("km/h"));
    const QString precipUnit =
        currentUnits.value(QStringLiteral("precipitation")).toString(QStringLiteral("mm"));
    const QString dailyTempUnit =
        dailyUnits.value(QStringLiteral("temperature_2m_max")).toString(tempUnit);

    QStringList lines;
    if (country.isEmpty()) {
        lines << QStringLiteral("%1 (%2, %3)")
                     .arg(name)
                     .arg(QString::number(latitude, 'f', 2))
                     .arg(QString::number(longitude, 'f', 2));
    } else {
        lines << QStringLiteral("%1, %2 (%3, %4)")
                     .arg(name, country)
                     .arg(QString::number(latitude, 'f', 2))
                     .arg(QString::number(longitude, 'f', 2));
    }

    const double temp = current.value(QStringLiteral("temperature_2m")).toDouble();
    const double feels = current.value(QStringLiteral("apparent_temperature")).toDouble();
    const double humidity = current.value(QStringLiteral("relative_humidity_2m")).toDouble();
    const double wind = current.value(QStringLiteral("wind_speed_10m")).toDouble();
    const double windDirection = current.value(QStringLiteral("wind_direction_10m")).toDouble();
    const double precipitation = current.value(QStringLiteral("precipitation")).toDouble();
    const int condition = current.value(QStringLiteral("weather_code")).toInt();

    lines << QStringLiteral(
                 "Current: %1 %2 (feels like %3 %2), %4, humidity %5%6, wind %7 %8 %9, "
                 "precipitation %10 %11")
                 .arg(QString::number(temp, 'f', 1), tempUnit)
                 .arg(QString::number(feels, 'f', 1))
                 .arg(weatherCondition(condition))
                 .arg(QString::number(humidity, 'f', 0), humidityUnit)
                 .arg(QString::number(wind, 'f', 1), windUnit, windCompass(windDirection))
                 .arg(QString::number(precipitation, 'f', 1), precipUnit);

    const QJsonObject daily = forecast.value(QStringLiteral("daily")).toObject();
    const QJsonArray times = daily.value(QStringLiteral("time")).toArray();
    const QJsonArray codes = daily.value(QStringLiteral("weather_code")).toArray();
    const QJsonArray maxima = daily.value(QStringLiteral("temperature_2m_max")).toArray();
    const QJsonArray minima = daily.value(QStringLiteral("temperature_2m_min")).toArray();
    const QJsonArray probabilities =
        daily.value(QStringLiteral("precipitation_probability_max")).toArray();

    for (int i = 0; i < days; ++i) {
        if (i >= times.size())
            break;

        const QString date = times.at(i).toString();
        const QString prefix =
            i == 0 ? QStringLiteral("Today (%1)").arg(date) : QStringLiteral("%1").arg(date);

        lines << QStringLiteral("%1: %2 / %3 %4, %5, %6% chance of precipitation")
                     .arg(prefix)
                     .arg(QString::number(numberAt(maxima, i), 'f', 1))
                     .arg(QString::number(numberAt(minima, i), 'f', 1))
                     .arg(dailyTempUnit)
                     .arg(weatherCondition(intAt(codes, i)))
                     .arg(QString::number(numberAt(probabilities, i), 'f', 0));
    }

    done(ToolResult{true, lines.join(QStringLiteral("\n")), {}});
}

void WeatherTool::fetchDefault(const QUrl &url,
                               std::function<void(bool, const QJsonObject &, const QString &)> done)
{
    if (!m_network)
        m_network = std::make_unique<QNetworkAccessManager>();

    QNetworkRequest request(url);
    request.setTransferTimeout(10000);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("assistant/0.1"));

    QNetworkReply *reply = m_network->get(request);
    if (!reply) {
        done(false, {}, QStringLiteral("could not start weather request"));
        return;
    }
    m_replies.insert(reply);

    QObject::connect(reply, &QNetworkReply::finished, reply, [this, reply, done]() {
        m_replies.remove(reply);
        const QVariant statusVar = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const int status = statusVar.isValid() ? statusVar.toInt() : 0;
        const QString networkError =
            reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            done(false, {}, networkError.isEmpty() ? QStringLiteral("weather request failed")
                                                   : networkError);
            return;
        }
        if (status < 200 || status >= 300) {
            done(false, {}, QStringLiteral("weather request failed (HTTP %1)").arg(status));
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            done(false, {}, QStringLiteral("could not parse weather response"));
            return;
        }
        done(true, doc.object(), {});
    });
}

void WeatherTool::cancel()
{
    ++m_generation;
    const QSet<QNetworkReply *> replies = m_replies;
    m_replies.clear();
    for (QNetworkReply *reply : replies) {
        QObject::disconnect(reply, nullptr, nullptr, nullptr);
        reply->abort();
        reply->deleteLater();
    }
}
