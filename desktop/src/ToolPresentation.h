#pragma once

#include <QJsonObject>
#include <QString>

// Pure presentation helpers shared by the IRC transcript and the approval bar.
// Nothing here performs I/O, network access or GUI work.
namespace toolpres {

// Parsed "arguments" object of an OpenAI-style tool call. Empty on malformed
// or missing arguments.
QJsonObject argumentsOf(const QJsonObject &toolCall);

// Tool call name ("web_search", "read_file", ...). Empty when absent.
QString toolNameOf(const QJsonObject &toolCall);

// Human-readable one-line action label, e.g. `searching for "x"`.
QString actionLabel(const QJsonObject &toolCall);

// The most relevant target of the call: path, url, host, query, word,
// expression, or the first non-empty string argument. Empty when none.
QString primaryTarget(const QJsonObject &toolCall);

// Compact `key=value; key=value` rendering of arguments, elided at maxChars
// with a trailing "…".
QString summarizeArguments(const QJsonObject &arguments, int maxChars = 200);

// Expands a leading "~" using QDir::homePath(); otherwise returns path as-is.
QString expandUser(const QString &path);

// True when path points at credentials or private profile data. Pure: uses no
// filesystem access beyond QDir::homePath(). Case-insensitive where noted.
bool isSensitivePath(const QString &path);

} // namespace toolpres
