#include "SemverCompareTool.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

namespace {

struct Semver {
    int major = 0;
    int minor = 0;
    int patch = 0;
    QStringList prerelease;
};

bool isNumericIdentifier(const QString &identifier)
{
    for (const QChar c : identifier) {
        if (c < QLatin1Char('0') || c > QLatin1Char('9'))
            return false;
    }
    return true;
}

bool hasLeadingZero(const QString &identifier)
{
    return identifier.size() > 1 && identifier.startsWith(QLatin1Char('0'));
}

bool parseVersion(const QString &input, Semver &version)
{
    static const QRegularExpression pattern(QStringLiteral(
        "^([0-9]+)\\.([0-9]+)\\.([0-9]+)"
        "(?:-([0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*))?"
        "(?:\\+([0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*))?$"));
    const QRegularExpressionMatch match = pattern.match(input);
    if (!match.hasMatch())
        return false;

    const QString majorText = match.captured(1);
    const QString minorText = match.captured(2);
    const QString patchText = match.captured(3);
    if (hasLeadingZero(majorText) || hasLeadingZero(minorText) || hasLeadingZero(patchText))
        return false;

    bool ok = false;
    version.major = majorText.toInt(&ok);
    if (!ok)
        return false;
    version.minor = minorText.toInt(&ok);
    if (!ok)
        return false;
    version.patch = patchText.toInt(&ok);
    if (!ok)
        return false;

    version.prerelease.clear();
    const QString prerelease = match.captured(4);
    if (!prerelease.isEmpty()) {
        const QStringList identifiers = prerelease.split(QLatin1Char('.'));
        for (const QString &identifier : identifiers) {
            if (identifier.isEmpty())
                return false;
            if (isNumericIdentifier(identifier) && hasLeadingZero(identifier))
                return false;
            version.prerelease.append(identifier);
        }
    }
    return true;
}

int compareNumericIdentifiers(const QString &a, const QString &b)
{
    if (a.size() != b.size())
        return a.size() < b.size() ? -1 : 1;
    if (a == b)
        return 0;
    return a < b ? -1 : 1;
}

int comparePrerelease(const QStringList &a, const QStringList &b)
{
    if (a.isEmpty() && b.isEmpty())
        return 0;
    if (a.isEmpty())
        return 1;
    if (b.isEmpty())
        return -1;

    const int shared = qMin(a.size(), b.size());
    for (int i = 0; i < shared; ++i) {
        const QString &left = a.at(i);
        const QString &right = b.at(i);
        const bool leftNumeric = isNumericIdentifier(left);
        const bool rightNumeric = isNumericIdentifier(right);

        if (leftNumeric && rightNumeric) {
            const int comparison = compareNumericIdentifiers(left, right);
            if (comparison != 0)
                return comparison;
        } else if (leftNumeric) {
            return -1;
        } else if (rightNumeric) {
            return 1;
        } else {
            const int comparison = QString::compare(left, right, Qt::CaseSensitive);
            if (comparison != 0)
                return comparison < 0 ? -1 : 1;
        }
    }

    if (a.size() == b.size())
        return 0;
    return a.size() < b.size() ? -1 : 1;
}

int compareVersions(const Semver &a, const Semver &b)
{
    if (a.major != b.major)
        return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor)
        return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch)
        return a.patch < b.patch ? -1 : 1;
    return comparePrerelease(a.prerelease, b.prerelease);
}

} // namespace

QString SemverCompareTool::name() const
{
    return QStringLiteral("semver_compare");
}

QString SemverCompareTool::description() const
{
    return QStringLiteral(
        "Compare two semantic versions (SemVer 2.0) and report their precedence. Build "
        "metadata is ignored.");
}

QJsonObject SemverCompareTool::parameterSchema() const
{
    QJsonObject properties;

    properties.insert(
        QStringLiteral("a"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"),
             QStringLiteral("First version, e.g. `1.2.3-beta.1`.")}});

    properties.insert(
        QStringLiteral("b"),
        QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"), QStringLiteral("Second version.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("required"),
                  QJsonArray{QStringLiteral("a"), QStringLiteral("b")});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int SemverCompareTool::timeoutMs() const
{
    return 5000;
}

void SemverCompareTool::run(const QJsonObject &arguments,
                            std::function<void(const ToolResult &)> done)
{
    const QString a = arguments.value(QStringLiteral("a")).toString();
    const QString b = arguments.value(QStringLiteral("b")).toString();

    Semver first;
    if (!parseVersion(a, first)) {
        done(ToolResult{false, {}, QStringLiteral("invalid version: %1").arg(a)});
        return;
    }

    Semver second;
    if (!parseVersion(b, second)) {
        done(ToolResult{false, {}, QStringLiteral("invalid version: %1").arg(b)});
        return;
    }

    const int comparison = compareVersions(first, second);
    QString output;
    if (comparison > 0)
        output = QStringLiteral("%1 > %2").arg(a, b);
    else if (comparison < 0)
        output = QStringLiteral("%1 < %2").arg(a, b);
    else
        output = QStringLiteral("%1 = %2").arg(a, b);
    done(ToolResult{true, output, {}});
}

void SemverCompareTool::cancel()
{
}
