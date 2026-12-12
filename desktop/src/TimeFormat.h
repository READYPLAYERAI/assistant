#pragma once

#include <QDate>
#include <QDateTime>
#include <QString>

QDateTime parseMessageTime(const QString &sentAt, const QString &createdAt = {});
QString formatClockTime(const QDateTime &localTime);
QString formatRelativeTime(const QDateTime &localTime);
QString formatDateHeading(const QDate &date);
