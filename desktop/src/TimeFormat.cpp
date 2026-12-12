#include "TimeFormat.h"

#include <KFormat>
#include <QLocale>
#include <QTimeZone>

QDateTime parseMessageTime(const QString &sentAt, const QString &createdAt)
{
    QString s = sentAt.trimmed();
    if (s.isEmpty())
        s = createdAt.trimmed();
    if (s.isEmpty())
        return QDateTime();

    QDateTime dt = QDateTime::fromString(s.left(23), QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    if (dt.isValid()) {
        dt.setTimeZone(QTimeZone::UTC);
        return dt.toLocalTime();
    }

    dt = QDateTime::fromString(s, Qt::ISODateWithMs);
    if (dt.isValid())
        return dt.toLocalTime();

    dt = QDateTime::fromString(s, Qt::ISODate);
    if (dt.isValid())
        return dt.toLocalTime();

    return QDateTime();
}

QString formatClockTime(const QDateTime &localTime)
{
    if (!localTime.isValid())
        return QStringLiteral("--:--");
    return localTime.toString(QStringLiteral("HH:mm"));
}

QString formatRelativeTime(const QDateTime &localTime)
{
    if (!localTime.isValid())
        return QString();
    return KFormat().formatRelativeDateTime(localTime, QLocale::ShortFormat);
}

QString formatDateHeading(const QDate &date)
{
    return QLocale().toString(date, QStringLiteral("ddd d MMM yyyy"));
}
