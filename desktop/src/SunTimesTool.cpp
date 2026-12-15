#include "SunTimesTool.h"

#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QTime>
#include <QTimeZone>

#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kZenithDegrees = 90.833;

struct SolarTimes {
    bool polarDay = false;
    bool polarNight = false;
    double sunriseMinutes = 0.0;    // minutes after 00:00 UTC
    double solarNoonMinutes = 0.0;  // minutes after 00:00 UTC
    double sunsetMinutes = 0.0;     // minutes after 00:00 UTC
};

// NOAA/Meeus solar-position approximation for the given calendar date.
SolarTimes computeSolarTimes(const QDate &date, double latitude, double longitude)
{
    const double gamma = 2.0 * kPi / 365.0 * (date.dayOfYear() - 1);

    const double eqTime = 229.18
        * (0.000075 + 0.001868 * std::cos(gamma) - 0.032077 * std::sin(gamma)
           - 0.014615 * std::cos(2 * gamma) - 0.040849 * std::sin(2 * gamma));

    const double declination = 0.006918 - 0.399912 * std::cos(gamma)
        + 0.070257 * std::sin(gamma) - 0.006758 * std::cos(2 * gamma)
        + 0.000907 * std::sin(2 * gamma) - 0.002697 * std::cos(3 * gamma)
        + 0.00148 * std::sin(3 * gamma);

    const double latRad = latitude * kPi / 180.0;
    const double cosHourAngle =
        std::cos(kZenithDegrees * kPi / 180.0) / (std::cos(latRad) * std::cos(declination))
        - std::tan(latRad) * std::tan(declination);

    SolarTimes times;
    times.solarNoonMinutes = 720.0 - 4.0 * longitude - eqTime;

    if (cosHourAngle > 1.0) {
        times.polarNight = true;
        return times;
    }
    if (cosHourAngle < -1.0) {
        times.polarDay = true;
        return times;
    }

    const double hourAngleDegrees = std::acos(cosHourAngle) * 180.0 / kPi;
    times.sunriseMinutes = times.solarNoonMinutes - 4.0 * hourAngleDegrees;
    times.sunsetMinutes = times.solarNoonMinutes + 4.0 * hourAngleDegrees;
    return times;
}

QString formatUtcMinutes(const QDate &date, const QTimeZone &zone, double utcMinutes)
{
    const QDateTime instant = QDateTime(date, QTime(0, 0), QTimeZone::UTC)
                                  .addSecs(qRound64(utcMinutes * 60.0))
                                  .toTimeZone(zone);
    return instant.toString(QStringLiteral("HH:mm"));
}

} // namespace

QString SunTimesTool::name() const
{
    return QStringLiteral("sun_times");
}

QString SunTimesTool::description() const
{
    return QStringLiteral(
        "Compute sunrise, solar noon, sunset and day length for a date and coordinates "
        "using the NOAA solar-position algorithm. `latitude` and `longitude` are required "
        "decimal degrees.");
}

QJsonObject SunTimesTool::parameterSchema() const
{
    QJsonObject properties;

    properties.insert(
        QStringLiteral("date"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Date as `YYYY-MM-DD`. Defaults to today in the chosen timezone.")}});

    properties.insert(
        QStringLiteral("latitude"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("number")},
            {QStringLiteral("description"),
             QStringLiteral("Latitude in decimal degrees, north of the equator positive.")},
            {QStringLiteral("minimum"), -90},
            {QStringLiteral("maximum"), 90}});

    properties.insert(
        QStringLiteral("longitude"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("number")},
            {QStringLiteral("description"),
             QStringLiteral("Longitude in decimal degrees, east of the prime meridian positive.")},
            {QStringLiteral("minimum"), -180},
            {QStringLiteral("maximum"), 180}});

    properties.insert(
        QStringLiteral("timezone"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("IANA id such as `Europe/Berlin`, or `local`/`UTC`.")},
            {QStringLiteral("default"), QStringLiteral("local")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"),
                  QJsonArray{QStringLiteral("latitude"), QStringLiteral("longitude")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int SunTimesTool::timeoutMs() const
{
    return 5000;
}

void SunTimesTool::run(const QJsonObject &arguments,
                       std::function<void(const ToolResult &)> done)
{
    const QString dateValue = arguments.value(QStringLiteral("date")).toString().trimmed();
    QDate date;
    if (!dateValue.isEmpty()) {
        static const QRegularExpression isoDate(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}$"));
        if (!isoDate.match(dateValue).hasMatch()) {
            done(ToolResult{false, {}, QStringLiteral("invalid date: %1").arg(dateValue)});
            return;
        }
        date = QDate::fromString(dateValue, Qt::ISODate);
        if (!date.isValid()) {
            done(ToolResult{false, {}, QStringLiteral("invalid date: %1").arg(dateValue)});
            return;
        }
    }

    const double latitude = arguments.value(QStringLiteral("latitude")).toDouble();
    const double longitude = arguments.value(QStringLiteral("longitude")).toDouble();
    if (latitude < -90.0 || latitude > 90.0) {
        done(ToolResult{false, {},
                        QStringLiteral("latitude must be between -90 and 90")});
        return;
    }
    if (longitude < -180.0 || longitude > 180.0) {
        done(ToolResult{false, {},
                        QStringLiteral("longitude must be between -180 and 180")});
        return;
    }

    const QString timezoneName = arguments.value(QStringLiteral("timezone")).toString().trimmed();
    QTimeZone zone;
    QString timezoneLabel;
    if (timezoneName.isEmpty()
        || timezoneName.compare(QStringLiteral("local"), Qt::CaseInsensitive) == 0) {
        zone = QTimeZone::systemTimeZone();
        timezoneLabel = QStringLiteral("local");
    } else if (timezoneName.compare(QStringLiteral("utc"), Qt::CaseInsensitive) == 0) {
        zone = QTimeZone::utc();
        timezoneLabel = QStringLiteral("UTC");
    } else {
        zone = QTimeZone(timezoneName.toUtf8());
        if (!zone.isValid()) {
            done(ToolResult{false, {},
                            QStringLiteral("unknown timezone: %1").arg(timezoneName)});
            return;
        }
        timezoneLabel = timezoneName;
    }

    if (!date.isValid())
        date = QDateTime::currentDateTime().toTimeZone(zone).date();

    const SolarTimes times = computeSolarTimes(date, latitude, longitude);

    QStringList lines;
    lines.append(QStringLiteral("date: %1").arg(date.toString(Qt::ISODate)));
    lines.append(QStringLiteral("latitude: %1").arg(QString::number(latitude, 'g', 10)));
    lines.append(QStringLiteral("longitude: %1").arg(QString::number(longitude, 'g', 10)));
    lines.append(QStringLiteral("timezone: %1").arg(timezoneLabel));

    if (times.polarDay)
        lines.append(QStringLiteral("sunrise: (polar day: sun does not set)"));
    else if (times.polarNight)
        lines.append(QStringLiteral("sunrise: (polar night: sun does not rise)"));
    else
        lines.append(QStringLiteral("sunrise: %1")
                         .arg(formatUtcMinutes(date, zone, times.sunriseMinutes)));

    lines.append(QStringLiteral("solar noon: %1")
                     .arg(formatUtcMinutes(date, zone, times.solarNoonMinutes)));

    if (times.polarDay)
        lines.append(QStringLiteral("sunset: (polar day: sun does not set)"));
    else if (times.polarNight)
        lines.append(QStringLiteral("sunset: (polar night: sun does not rise)"));
    else
        lines.append(QStringLiteral("sunset: %1")
                         .arg(formatUtcMinutes(date, zone, times.sunsetMinutes)));

    if (times.polarDay) {
        lines.append(QStringLiteral("day length: (24:00)"));
    } else if (times.polarNight) {
        lines.append(QStringLiteral("day length: (0:00)"));
    } else {
        const qint64 seconds = qRound64((times.sunsetMinutes - times.sunriseMinutes) * 60.0);
        const qint64 hours = seconds / 3600;
        const qint64 minutes = (seconds % 3600) / 60;
        lines.append(QStringLiteral("day length: %1:%2")
                         .arg(hours)
                         .arg(minutes, 2, 10, QLatin1Char('0')));
    }

    done(ToolResult{true, lines.join(QLatin1Char('\n')), {}});
}

void SunTimesTool::cancel()
{
}
