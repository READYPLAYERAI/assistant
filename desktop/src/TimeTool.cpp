#include "TimeTool.h"

#include <QDate>
#include <QJsonArray>
#include <QLocale>
#include <QTimeZone>

#include <cmath>

namespace {

QTimeZone resolveTimeZone(const QString &name)
{
    if (name.isEmpty() || name.compare(QStringLiteral("local"), Qt::CaseInsensitive) == 0)
        return QTimeZone::systemTimeZone();
    if (name.compare(QStringLiteral("utc"), Qt::CaseInsensitive) == 0
        || name.compare(QStringLiteral("z"), Qt::CaseInsensitive) == 0
        || name.compare(QStringLiteral("gmt"), Qt::CaseInsensitive) == 0)
        return QTimeZone::utc();
    return QTimeZone(name.toUtf8());
}

} // namespace

TimeTool::TimeTool(Clock clock)
    : m_clock(std::move(clock))
{
}

QString TimeTool::name() const
{
    return QStringLiteral("now");
}

QString TimeTool::description() const
{
    return QStringLiteral(
        "Report the current date and time in a timezone, and do date arithmetic. "
        "operation=\"current\" (default) returns the current date/time; "
        "operation=\"difference\" returns the signed number of days from date to end_date; "
        "operation=\"add\" adds amount units (days, weeks, months, years) to date (default "
        "today). Dates are YYYY-MM-DD. timezone accepts an IANA id such as \"Europe/Berlin\", "
        "or \"local\"/\"UTC\"; it defaults to local. Use this instead of guessing today's "
        "date.");
}

QJsonObject TimeTool::parameterSchema() const
{
    QJsonObject properties;

    properties.insert(
        QStringLiteral("operation"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Operation to perform: \"current\", \"difference\" or \"add\". "
                            "Defaults to \"current\".")},
            {QStringLiteral("enum"),
             QJsonArray{QStringLiteral("current"), QStringLiteral("difference"),
                        QStringLiteral("add")}},
            {QStringLiteral("default"), QStringLiteral("current")}});

    properties.insert(
        QStringLiteral("timezone"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Timezone: an IANA id such as \"Europe/Berlin\", or \"local\"/\"UTC\". "
                            "Defaults to local.")}});

    properties.insert(
        QStringLiteral("date"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Start date as YYYY-MM-DD. Defaults to today in the timezone.")}});

    properties.insert(
        QStringLiteral("end_date"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("End date as YYYY-MM-DD. Required for operation=\"difference\".")}});

    properties.insert(
        QStringLiteral("amount"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("integer")},
            {QStringLiteral("description"),
             QStringLiteral("Number of units to add for operation=\"add\". Defaults to 0.")}});

    properties.insert(
        QStringLiteral("unit"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("Unit to add for operation=\"add\": days, weeks, months or years. "
                            "Defaults to \"days\".")},
            {QStringLiteral("enum"),
             QJsonArray{QStringLiteral("days"), QStringLiteral("weeks"),
                        QStringLiteral("months"), QStringLiteral("years")}},
            {QStringLiteral("default"), QStringLiteral("days")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int TimeTool::timeoutMs() const
{
    return 5000;
}

void TimeTool::run(const QJsonObject &arguments,
                   std::function<void(const ToolResult &)> done)
{
    const QString operation =
        arguments.value(QStringLiteral("operation")).toString().trimmed().toLower();
    const QString op = operation.isEmpty() ? QStringLiteral("current") : operation;

    const QString timezoneName = arguments.value(QStringLiteral("timezone")).toString();
    const QTimeZone tz = resolveTimeZone(timezoneName);
    if (!tz.isValid()) {
        done(ToolResult{false, {},
                        QStringLiteral("unknown timezone \"%1\"; use an IANA id such as "
                                       "\"Europe/Berlin\", or \"local\"/\"UTC\"")
                            .arg(timezoneName)});
        return;
    }

    QDateTime nowUtc = m_clock ? m_clock() : QDateTime::currentDateTimeUtc();
    if (!nowUtc.isValid())
        nowUtc = QDateTime::currentDateTimeUtc();

    if (op == QStringLiteral("current")) {
        const QDateTime dt = nowUtc.toTimeZone(tz);
        const QString stamp = dt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        const QString weekday =
            QLocale::system().dayName(dt.date().dayOfWeek(), QLocale::LongFormat);
        const int secs = dt.offsetFromUtc();
        const QString sign = secs < 0 ? QStringLiteral("-") : QStringLiteral("+");
        const int absSecs = std::abs(secs);
        const QString offset = QStringLiteral("UTC%1%2:%3")
                                   .arg(sign)
                                   .arg(absSecs / 3600, 2, 10, QLatin1Char('0'))
                                   .arg((absSecs % 3600) / 60, 2, 10, QLatin1Char('0'));
        const QString tzId =
            tz.id().isEmpty() ? QStringLiteral("local") : QString::fromUtf8(tz.id());
        const QString output = QStringLiteral("%1 %2, %3 (%4), ISO %5")
                                   .arg(stamp, weekday, tzId, offset, dt.toString(Qt::ISODate));
        done(ToolResult{true, output, {}});
        return;
    }

    if (op == QStringLiteral("difference")) {
        const QString endDateValue =
            arguments.value(QStringLiteral("end_date")).toString().trimmed();
        if (endDateValue.isEmpty()) {
            done(ToolResult{false, {},
                            QStringLiteral("end_date is required for operation \"difference\"")});
            return;
        }

        const QString startDateValue =
            arguments.value(QStringLiteral("date")).toString().trimmed();
        QDate start;
        if (startDateValue.isEmpty())
            start = nowUtc.toTimeZone(tz).date();
        else
            start = QDate::fromString(startDateValue, Qt::ISODate);

        const QDate end = QDate::fromString(endDateValue, Qt::ISODate);

        if (!start.isValid()) {
            done(ToolResult{false, {},
                            QStringLiteral("invalid date \"%1\"; use YYYY-MM-DD")
                                .arg(startDateValue)});
            return;
        }
        if (!end.isValid()) {
            done(ToolResult{false, {},
                            QStringLiteral("invalid date \"%1\"; use YYYY-MM-DD")
                                .arg(endDateValue)});
            return;
        }

        const qint64 days = start.daysTo(end);
        const QString output = QStringLiteral("%1 to %2 = %3 days")
                                   .arg(start.toString(Qt::ISODate),
                                        end.toString(Qt::ISODate),
                                        QString::number(days));
        done(ToolResult{true, output, {}});
        return;
    }

    if (op == QStringLiteral("add")) {
        const QString startDateValue =
            arguments.value(QStringLiteral("date")).toString().trimmed();
        QDate start;
        if (startDateValue.isEmpty())
            start = nowUtc.toTimeZone(tz).date();
        else
            start = QDate::fromString(startDateValue, Qt::ISODate);

        if (!start.isValid()) {
            done(ToolResult{false, {},
                            QStringLiteral("invalid date \"%1\"; use YYYY-MM-DD")
                                .arg(startDateValue)});
            return;
        }

        int amount = 0;
        const QJsonValue amountValue = arguments.value(QStringLiteral("amount"));
        if (!amountValue.isUndefined() && !amountValue.isNull()) {
            if (!amountValue.isDouble()) {
                done(ToolResult{false, {},
                                QStringLiteral("amount must be an integer between -1000000 "
                                               "and 1000000")});
                return;
            }
            const double amountNumber = amountValue.toDouble();
            if (!std::isfinite(amountNumber) || std::trunc(amountNumber) != amountNumber
                || std::abs(amountNumber) > 1000000.0) {
                done(ToolResult{false, {},
                                QStringLiteral("amount must be an integer between -1000000 "
                                               "and 1000000")});
                return;
            }
            amount = static_cast<int>(amountNumber);
        }

        QString unit = arguments.value(QStringLiteral("unit")).toString().trimmed().toLower();
        if (unit.isEmpty())
            unit = QStringLiteral("days");

        QDate result;
        if (unit == QStringLiteral("days"))
            result = start.addDays(amount);
        else if (unit == QStringLiteral("weeks"))
            result = start.addDays(7 * amount);
        else if (unit == QStringLiteral("months"))
            result = start.addMonths(amount);
        else if (unit == QStringLiteral("years"))
            result = start.addYears(amount);
        else {
            done(ToolResult{false, {},
                            QStringLiteral("unknown unit \"%1\"; use days, weeks, months or "
                                           "years")
                                .arg(unit)});
            return;
        }

        if (!result.isValid()) {
            done(ToolResult{false, {}, QStringLiteral("date arithmetic is out of range")});
            return;
        }

        const QString sign = amount >= 0 ? QStringLiteral("+") : QStringLiteral("-");
        const QString weekday =
            QLocale::system().dayName(result.dayOfWeek(), QLocale::LongFormat);
        const QString output = QStringLiteral("%1 %2 %3 %4 = %5 (%6)")
                                   .arg(start.toString(Qt::ISODate))
                                   .arg(sign)
                                   .arg(std::abs(amount))
                                   .arg(unit)
                                   .arg(result.toString(Qt::ISODate))
                                   .arg(weekday);
        done(ToolResult{true, output, {}});
        return;
    }

    done(ToolResult{false, {}, QStringLiteral("unknown operation \"%1\"").arg(op)});
}

void TimeTool::cancel()
{
}
