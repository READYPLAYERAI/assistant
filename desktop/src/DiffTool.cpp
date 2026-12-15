#include "DiffTool.h"

#include "FsPath.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QStringList>
#include <QVector>

#include <algorithm>

namespace {

constexpr qint64 kMaxFileSize = 5 * 1024 * 1024;
constexpr qint64 kMaxBinaryProbe = 8192;
constexpr int kMaxLines = 2000;
constexpr int kContextLines = 3;
constexpr int kMergeGap = 6;
constexpr int kMaxOutputBytes = 50 * 1024;

struct Operation {
    QChar type; // ' ' equal, '-' delete from a, '+' insert from b
    QString line;
};

bool valueSupplied(const QJsonValue &value)
{
    return !value.isUndefined() && !value.isNull();
}

QStringList splitLines(const QString &text)
{
    if (text.isEmpty())
        return {};
    QStringList lines = text.split(QLatin1Char('\n'));
    // A single trailing newline does not create a trailing empty line, so
    // "a\nb" and "a\nb\n" are considered identical.
    if (text.endsWith(QLatin1Char('\n')) && !lines.isEmpty())
        lines.removeLast();
    return lines;
}

bool loadFile(const QString &input, QString *text, QString *error)
{
    QString resolveError;
    const QString abs = FsPath::resolve(input, &resolveError);
    if (!resolveError.isEmpty()) {
        *error = resolveError;
        return false;
    }

    const QFileInfo info(abs);
    if (!info.exists()) {
        *error = QStringLiteral("no such file: ") + input;
        return false;
    }
    if (!info.isFile()) {
        *error = input + QStringLiteral(" is not a regular file");
        return false;
    }
    if (info.size() > kMaxFileSize) {
        *error = input + QStringLiteral(" is larger than 5 MiB");
        return false;
    }

    QFile file(abs);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open ") + input + QStringLiteral(": ")
            + file.errorString();
        return false;
    }

    const QByteArray probe = file.read(kMaxBinaryProbe);
    if (probe.contains('\0')) {
        *error = QStringLiteral("binary files are not supported");
        return false;
    }
    file.seek(0);

    *text = QString::fromUtf8(file.readAll());
    return true;
}

} // namespace

QString DiffTool::name() const
{
    return QStringLiteral("diff");
}

QString DiffTool::description() const
{
    return QStringLiteral(
        "Compare two inline texts or two files and return a unified diff with three lines of "
        "context. Files must be UTF-8 text inside $HOME or /tmp. Provide exactly one of a/a_path "
        "and exactly one of b/b_path.");
}

QJsonObject DiffTool::parameterSchema() const
{
    QJsonObject properties;
    properties.insert(QStringLiteral("a"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("First inline text to compare. Provide exactly one of a or a_path.")}});
    properties.insert(QStringLiteral("b"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Second inline text to compare. Provide exactly one of b or b_path.")}});
    properties.insert(QStringLiteral("a_path"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Path to the first file to compare: absolute, ~-relative, or relative "
                        "to $HOME; must resolve inside $HOME or /tmp. Provide exactly one of a "
                        "or a_path.")}});
    properties.insert(QStringLiteral("b_path"), QJsonObject{
        {QStringLiteral("type"), QStringLiteral("string")},
        {QStringLiteral("description"),
         QStringLiteral("Path to the second file to compare: absolute, ~-relative, or relative "
                        "to $HOME; must resolve inside $HOME or /tmp. Provide exactly one of b "
                        "or b_path.")}});

    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int DiffTool::timeoutMs() const
{
    return 5000;
}

void DiffTool::run(const QJsonObject &arguments,
                   std::function<void(const ToolResult &)> done)
{
    const QString aKey = QStringLiteral("a");
    const QString bKey = QStringLiteral("b");
    const QString aPathKey = QStringLiteral("a_path");
    const QString bPathKey = QStringLiteral("b_path");

    const QJsonValue aValue = arguments.value(aKey);
    const QJsonValue bValue = arguments.value(bKey);
    const QJsonValue aPathValue = arguments.value(aPathKey);
    const QJsonValue bPathValue = arguments.value(bPathKey);

    if (valueSupplied(aValue) && !aValue.isString()) {
        done(ToolResult{false, {}, aKey + QStringLiteral(" must be a string")});
        return;
    }
    if (valueSupplied(bValue) && !bValue.isString()) {
        done(ToolResult{false, {}, bKey + QStringLiteral(" must be a string")});
        return;
    }
    if (valueSupplied(aPathValue) && !aPathValue.isString()) {
        done(ToolResult{false, {}, aPathKey + QStringLiteral(" must be a string")});
        return;
    }
    if (valueSupplied(bPathValue) && !bPathValue.isString()) {
        done(ToolResult{false, {}, bPathKey + QStringLiteral(" must be a string")});
        return;
    }

    const bool hasA = valueSupplied(aValue);
    const bool hasB = valueSupplied(bValue);
    const bool hasAPath = valueSupplied(aPathValue);
    const bool hasBPath = valueSupplied(bPathValue);

    if (hasA && hasAPath) {
        done(ToolResult{false, {}, QStringLiteral("provide either a or a_path, not both")});
        return;
    }
    if (!hasA && !hasAPath) {
        done(ToolResult{false, {}, QStringLiteral("provide a or a_path")});
        return;
    }
    if (hasB && hasBPath) {
        done(ToolResult{false, {}, QStringLiteral("provide either b or b_path, not both")});
        return;
    }
    if (!hasB && !hasBPath) {
        done(ToolResult{false, {}, QStringLiteral("provide b or b_path")});
        return;
    }

    QString sideA;
    QString sideB;
    if (hasA) {
        sideA = aValue.toString();
    } else {
        QString error;
        if (!loadFile(aPathValue.toString(), &sideA, &error)) {
            done(ToolResult{false, {}, error});
            return;
        }
    }
    if (hasB) {
        sideB = bValue.toString();
    } else {
        QString error;
        if (!loadFile(bPathValue.toString(), &sideB, &error)) {
            done(ToolResult{false, {}, error});
            return;
        }
    }

    const QStringList linesA = splitLines(sideA);
    const QStringList linesB = splitLines(sideB);
    if (linesA.size() > kMaxLines || linesB.size() > kMaxLines) {
        done(ToolResult{false, {},
                        QStringLiteral("too many lines to diff (maximum 2000 per side)")});
        return;
    }

    // Line-based LCS. Only a direction table and a single DP row are
    // allocated, never an (n+1)*(m+1) int matrix.
    const int n = linesA.size();
    const int m = linesB.size();
    const int stride = m + 1;
    QVector<quint8> dir(static_cast<int>((static_cast<qint64>(n) + 1)
                                         * (static_cast<qint64>(m) + 1)),
                        0);
    QVector<int> dp(stride, 0);
    for (int i = 1; i <= n; ++i) {
        int diag = 0; // dp[i-1][0]
        const QString &ai = linesA.at(i - 1);
        for (int j = 1; j <= m; ++j) {
            const int up = dp.at(j);      // dp[i-1][j]
            const int left = dp.at(j - 1); // dp[i][j-1]
            const int idx = i * stride + j;
            if (ai == linesB.at(j - 1)) {
                dp[j] = diag + 1;
                dir[idx] = 0; // diagonal: equal
            } else if (up >= left) {
                dp[j] = up;
                dir[idx] = 1; // up: delete from a
            } else {
                dp[j] = left;
                dir[idx] = 2; // left: insert from b
            }
            diag = up;
        }
    }

    QVector<Operation> reversed;
    int i = n;
    int j = m;
    while (i > 0 || j > 0) {
        if (i > 0 && j > 0 && dir.at(i * stride + j) == 0) {
            reversed.append({QLatin1Char(' '), linesA.at(i - 1)});
            --i;
            --j;
        } else if (i > 0 && (j == 0 || dir.at(i * stride + j) == 1)) {
            reversed.append({QLatin1Char('-'), linesA.at(i - 1)});
            --i;
        } else {
            reversed.append({QLatin1Char('+'), linesB.at(j - 1)});
            --j;
        }
    }
    std::reverse(reversed.begin(), reversed.end());
    const QVector<Operation> &ops = reversed;

    QVector<int> changeIndices;
    for (int k = 0; k < ops.size(); ++k) {
        if (ops.at(k).type != QLatin1Char(' '))
            changeIndices.append(k);
    }

    if (changeIndices.isEmpty()) {
        done(ToolResult{true, QStringLiteral("No differences."), {}});
        return;
    }

    // Group changes into hunks, merging blocks separated by <= 6 unchanged
    // lines.
    QVector<QPair<int, int>> hunks;
    for (int idx : changeIndices) {
        if (!hunks.isEmpty() && idx - hunks.last().second - 1 <= kMergeGap)
            hunks.last().second = idx;
        else
            hunks.append({idx, idx});
    }

    QVector<int> aBefore(ops.size() + 1, 0);
    QVector<int> bBefore(ops.size() + 1, 0);
    for (int k = 0; k < ops.size(); ++k) {
        aBefore[k + 1] = aBefore.at(k) + (ops.at(k).type == QLatin1Char('+') ? 0 : 1);
        bBefore[k + 1] = bBefore.at(k) + (ops.at(k).type == QLatin1Char('-') ? 0 : 1);
    }

    QString output = QStringLiteral("--- a\n+++ b\n");
    for (const QPair<int, int> &hunk : hunks) {
        const int start = qMax(0, hunk.first - kContextLines);
        const int end = qMin(ops.size() - 1, hunk.second + kContextLines);
        const int aStart = aBefore.at(start) + 1;
        const int bStart = bBefore.at(start) + 1;
        const int aCount = aBefore.at(end + 1) - aBefore.at(start);
        const int bCount = bBefore.at(end + 1) - bBefore.at(start);
        output += QStringLiteral("@@ -") + QString::number(aStart) + QLatin1Char(',')
            + QString::number(aCount) + QStringLiteral(" +") + QString::number(bStart)
            + QLatin1Char(',') + QString::number(bCount) + QStringLiteral(" @@\n");
        for (int k = start; k <= end; ++k) {
            output += QString(ops.at(k).type);
            output += ops.at(k).line;
            output += QLatin1Char('\n');
        }
    }

    QByteArray bytes = output.toUtf8();
    if (bytes.size() > kMaxOutputBytes) {
        bytes.truncate(kMaxOutputBytes);
        while (!bytes.isEmpty() && QString::fromUtf8(bytes).toUtf8() != bytes)
            bytes.chop(1);
        output = QString::fromUtf8(bytes) + QStringLiteral("\n[truncated at 50 KiB]");
    }

    done(ToolResult{true, output, {}});
}

void DiffTool::cancel()
{
}
