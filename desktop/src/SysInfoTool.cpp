#include "SysInfoTool.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QStorageInfo>
#include <QSysInfo>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <unistd.h>

namespace {

QString readFileText(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    return QString::fromUtf8(file.readAll());
}

QStringList readFileLines(const QString &path)
{
    const QString text = readFileText(path);
    if (text.isEmpty()) {
        return QStringList();
    }
    return text.split(QLatin1Char('\n'));
}

QString osPrettyName()
{
    const QStringList lines = readFileLines(QStringLiteral("/etc/os-release"));
    for (const QString &line : lines) {
        if (!line.startsWith(QStringLiteral("PRETTY_NAME="))) {
            continue;
        }
        QString value = line.section(QLatin1Char('='), 1).trimmed();
        if (value.size() >= 2
            && ((value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
                || (value.startsWith(QLatin1Char('\'')) && value.endsWith(QLatin1Char('\''))))) {
            value = value.mid(1, value.size() - 2);
        }
        if (!value.isEmpty()) {
            return value;
        }
    }
    return QSysInfo::prettyProductName();
}

QString parseLoadAverage()
{
    const QString text = readFileText(QStringLiteral("/proc/loadavg"));
    const QStringList parts =
        text.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() < 3) {
        return QStringLiteral("unavailable");
    }
    return QStringLiteral("%1 %2 %3").arg(parts.at(0), parts.at(1), parts.at(2));
}

QString parseUptimeLine()
{
    const QString text = readFileText(QStringLiteral("/proc/uptime"));
    const QStringList parts =
        text.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    bool ok = false;
    const double seconds = parts.isEmpty() ? 0.0 : parts.first().toDouble(&ok);
    if (!ok || seconds < 0) {
        return QStringLiteral("Up: unavailable");
    }
    const int totalMinutes = static_cast<int>(seconds / 60.0);
    const int days = totalMinutes / (60 * 24);
    const int hours = (totalMinutes / 60) % 24;
    const int minutes = totalMinutes % 60;
    if (days == 0) {
        return QStringLiteral("Up: %1 hours, %2 minutes")
            .arg(hours)
            .arg(minutes);
    }
    return QStringLiteral("Up: %1 days, %2 hours, %3 minutes")
        .arg(days)
        .arg(hours)
        .arg(minutes);
}

QString parseCpuModel()
{
    const QStringList lines = readFileLines(QStringLiteral("/proc/cpuinfo"));
    for (const QString &line : lines) {
        if (!line.startsWith(QStringLiteral("model name"))) {
            continue;
        }
        const QString model = line.section(QLatin1Char(':'), 1).trimmed();
        if (!model.isEmpty()) {
            return model;
        }
    }
    return QSysInfo::currentCpuArchitecture();
}

QHash<QString, qint64> parseMeminfo()
{
    QHash<QString, qint64> values;
    const QStringList lines = readFileLines(QStringLiteral("/proc/meminfo"));
    for (const QString &line : lines) {
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon < 0) {
            continue;
        }
        const QString key = line.left(colon).trimmed();
        QString value = line.mid(colon + 1).trimmed().section(QLatin1Char(' '), 0, 0);
        bool ok = false;
        const qint64 number = value.toLongLong(&ok);
        if (ok && !key.isEmpty()) {
            values.insert(key, number);
        }
    }
    return values;
}

QString memoryLine(const QHash<QString, qint64> &values, const QString &key)
{
    const auto it = values.constFind(key);
    if (it == values.constEnd()) {
        return QStringLiteral("%1: unavailable").arg(key);
    }
    return QStringLiteral("%1: %2 MiB")
        .arg(key, QString::number(it.value() / 1024.0, 'f', 1));
}

QString gib(qint64 bytes)
{
    return QString::number(bytes / 1024.0 / 1024.0 / 1024.0, 'f', 1);
}

bool isNumeric(const QString &text)
{
    if (text.isEmpty()) {
        return false;
    }
    for (const QChar &c : text) {
        if (!c.isDigit()) {
            return false;
        }
    }
    return true;
}

bool readBatteryFile(const QString &dirPath, const QString &name, QString *out)
{
    const QString text = readFileText(dirPath + QLatin1Char('/') + name);
    if (text.isEmpty()) {
        return false;
    }
    *out = text.trimmed();
    return !out->isEmpty();
}

} // namespace

QString SysInfoTool::name() const
{
    return QStringLiteral("sys_info");
}

QString SysInfoTool::description() const
{
    return QStringLiteral(
        "Report read-only Linux system information. Choose a section (os, uptime, cpu, "
        "memory, disk, battery, processes) or use \"all\" for everything except the "
        "process list. Reads from Qt and /proc and /sys only; runs no commands and "
        "writes nothing.");
}

QJsonObject SysInfoTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("section"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("enum"),
         QJsonArray{QStringLiteral("all"),
                    QStringLiteral("os"),
                    QStringLiteral("uptime"),
                    QStringLiteral("cpu"),
                    QStringLiteral("memory"),
                    QStringLiteral("disk"),
                    QStringLiteral("battery"),
                    QStringLiteral("processes")}},
        {QStringLiteral("default"), QStringLiteral("all")},
        {QStringLiteral("description"),
         QStringLiteral("Which section to report. \"all\" emits os, uptime, cpu, memory, "
                        "disk and battery.")}});
    properties.insert(QStringLiteral("limit"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("integer")},
        {QStringLiteral("minimum"), 1},
        {QStringLiteral("maximum"), 100},
        {QStringLiteral("default"), 20},
        {QStringLiteral("description"),
         QStringLiteral("Maximum number of process rows; only used by the processes "
                        "section.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int SysInfoTool::timeoutMs() const
{
    return 5000;
}

void SysInfoTool::run(const QJsonObject &arguments,
                      std::function<void(const ToolResult &)> done)
{
    static const QStringList kSections{
        QStringLiteral("all"),       QStringLiteral("os"),
        QStringLiteral("uptime"),    QStringLiteral("cpu"),
        QStringLiteral("memory"),    QStringLiteral("disk"),
        QStringLiteral("battery"),   QStringLiteral("processes")};

    QString section = QStringLiteral("all");
    if (arguments.contains(QStringLiteral("section"))) {
        const QJsonValue value = arguments.value(QStringLiteral("section"));
        if (!value.isString() || !kSections.contains(value.toString())) {
            done(ToolResult{false,
                            {},
                            QStringLiteral("section must be one of: all, os, uptime, "
                                           "cpu, memory, disk, battery, processes")});
            return;
        }
        section = value.toString();
    }

    int limit = 20;
    if (arguments.contains(QStringLiteral("limit"))) {
        const QJsonValue value = arguments.value(QStringLiteral("limit"));
        bool valid = value.isDouble();
        if (valid) {
            const double number = value.toDouble();
            valid = number >= 1.0 && number <= 100.0 && number == std::floor(number);
            if (valid) {
                limit = static_cast<int>(number);
            }
        }
        if (!valid) {
            done(ToolResult{false, {},
                            QStringLiteral("limit must be an integer between 1 and 100")});
            return;
        }
    }

    QList<QStringList> blocks;
    if (section == QStringLiteral("all") || section == QStringLiteral("os")) {
        blocks.append(QStringList{QStringLiteral("[OS]"),
                                  QStringLiteral("Product: %1").arg(osPrettyName()),
                                  QStringLiteral("Kernel: %1 %2")
                                      .arg(QSysInfo::kernelType(), QSysInfo::kernelVersion()),
                                  QStringLiteral("Architecture: %1")
                                      .arg(QSysInfo::currentCpuArchitecture()),
                                  QStringLiteral("Hostname: %1")
                                      .arg(QSysInfo::machineHostName())});
    }
    if (section == QStringLiteral("all") || section == QStringLiteral("uptime")) {
        blocks.append(QStringList{QStringLiteral("[Uptime]"),
                                  parseUptimeLine(),
                                  QStringLiteral("Load average: %1").arg(parseLoadAverage())});
    }
    if (section == QStringLiteral("all") || section == QStringLiteral("cpu")) {
        blocks.append(QStringList{QStringLiteral("[CPU]"),
                                  QStringLiteral("Model: %1").arg(parseCpuModel()),
                                  QStringLiteral("Cores: %1").arg(QThread::idealThreadCount()),
                                  QStringLiteral("Load average: %1").arg(parseLoadAverage())});
    }
    if (section == QStringLiteral("all") || section == QStringLiteral("memory")) {
        const QHash<QString, qint64> meminfo = parseMeminfo();
        blocks.append(QStringList{QStringLiteral("[Memory]"),
                                  memoryLine(meminfo, QStringLiteral("MemTotal")),
                                  memoryLine(meminfo, QStringLiteral("MemAvailable")),
                                  memoryLine(meminfo, QStringLiteral("SwapTotal")),
                                  memoryLine(meminfo, QStringLiteral("SwapFree"))});
    }
    if (section == QStringLiteral("all") || section == QStringLiteral("disk")) {
        QStringList diskLines{QStringLiteral("[Disk]")};
        const QList<QStorageInfo> volumes = QStorageInfo::mountedVolumes();
        for (const QStorageInfo &volume : volumes) {
            if (diskLines.size() > 20) {
                break;
            }
            if (!volume.isReady() || volume.bytesTotal() <= 0) {
                continue;
            }
            diskLines.append(
                QStringLiteral("%1: %2 GiB used / %3 GiB total, %4 GiB free, %5")
                    .arg(volume.rootPath(),
                         gib(volume.bytesTotal() - volume.bytesFree()),
                         gib(volume.bytesTotal()),
                         gib(volume.bytesFree()),
                         volume.fileSystemType()));
        }
        if (diskLines.size() == 1) {
            diskLines.append(QStringLiteral("No mounted filesystems."));
        }
        blocks.append(diskLines);
    }
    if (section == QStringLiteral("all") || section == QStringLiteral("battery")) {
        QStringList batteryLines{QStringLiteral("[Battery]")};
        const QDir powerDir(QStringLiteral("/sys/class/power_supply"));
        const QList<QFileInfo> entries =
            powerDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo &entry : entries) {
            QString type;
            if (!readBatteryFile(entry.absoluteFilePath(), QStringLiteral("type"), &type)
                || type != QStringLiteral("Battery")) {
                continue;
            }
            QString capacity;
            QString status;
            readBatteryFile(entry.absoluteFilePath(), QStringLiteral("capacity"), &capacity);
            readBatteryFile(entry.absoluteFilePath(), QStringLiteral("status"), &status);
            batteryLines.append(
                QStringLiteral("%1: %2% (%3)").arg(entry.fileName(), capacity, status));
        }
        if (batteryLines.size() == 1) {
            batteryLines.append(QStringLiteral("No battery found."));
        }
        blocks.append(batteryLines);
    }
    if (section == QStringLiteral("processes")) {
        struct ProcessInfo {
            int pid = 0;
            qint64 rssKb = 0;
            QString name;
        };
        QList<ProcessInfo> processes;
        const QDir procDir(QStringLiteral("/proc"));
        const QStringList entries = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        long pageSize = sysconf(_SC_PAGESIZE);
        if (pageSize <= 0) {
            pageSize = 4096;
        }
        for (const QString &entry : entries) {
            if (!isNumeric(entry)) {
                continue;
            }
            bool pidOk = false;
            const int pid = entry.toInt(&pidOk);
            if (!pidOk) {
                continue;
            }
            const QString dirPath = QStringLiteral("/proc/") + entry;

            QString name;
            readBatteryFile(dirPath, QStringLiteral("comm"), &name);

            qint64 rssKb = -1;
            const QStringList statusLines = readFileLines(dirPath + QStringLiteral("/status"));
            for (const QString &line : statusLines) {
                if (!line.startsWith(QStringLiteral("VmRSS:"))) {
                    continue;
                }
                const QString raw =
                    line.mid(6).trimmed().section(QLatin1Char(' '), 0, 0);
                bool ok = false;
                const qint64 kb = raw.toLongLong(&ok);
                if (ok) {
                    rssKb = kb;
                }
                break;
            }
            if (rssKb < 0) {
                const QStringList statm = readFileText(dirPath + QStringLiteral("/statm"))
                                              .trimmed()
                                              .split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (statm.size() >= 2) {
                    bool ok = false;
                    const qint64 pages = statm.at(1).toLongLong(&ok);
                    if (ok) {
                        rssKb = pages * pageSize / 1024;
                    }
                }
            }
            if (rssKb < 0) {
                continue;
            }
            processes.append(ProcessInfo{pid, rssKb, name});
        }

        std::sort(processes.begin(), processes.end(),
                  [](const ProcessInfo &a, const ProcessInfo &b) {
                      if (a.rssKb != b.rssKb) {
                          return a.rssKb > b.rssKb;
                      }
                      return a.pid < b.pid;
                  });

        QStringList processLines{QStringLiteral("[Processes]")};
        const int count = std::min(limit, static_cast<int>(processes.size()));
        for (int i = 0; i < count; ++i) {
            const ProcessInfo &process = processes.at(i);
            processLines.append(QStringLiteral("%1 %2 %3")
                                    .arg(process.pid)
                                    .arg(QString::number(process.rssKb / 1024.0, 'f', 1),
                                         process.name));
        }
        if (processLines.size() == 1) {
            processLines.append(QStringLiteral("No processes found."));
        }
        blocks.append(processLines);
    }

    QStringList joined;
    for (const QStringList &block : blocks) {
        joined.append(block.join(QLatin1Char('\n')));
    }

    done(ToolResult{true, joined.join(QStringLiteral("\n\n")), {}});
}

void SysInfoTool::cancel()
{
}
