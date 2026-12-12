#pragma once

#include <QString>
#include <QStringList>

// Path policy for the read-only filesystem tools: every path the model supplies
// must resolve inside one of the allowed roots, after canonicalisation.
namespace FsPath {

// Canonical $HOME and /tmp.
QStringList allowedRoots();

// Expands a leading "~", treats relative paths as relative to $HOME,
// canonicalises, and requires the result to be inside an allowed root.
// Returns an empty string and sets *error on rejection. Does not require the
// path to exist.
QString resolve(const QString &input, QString *error);

// Path as shown to the model: relative to its allowed root, else absolute.
QString displayPath(const QString &absolutePath);

// Directory names pruned from recursive searches.
const QStringList &pruneDirNames();

} // namespace FsPath
