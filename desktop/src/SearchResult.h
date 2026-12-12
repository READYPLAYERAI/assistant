#pragma once

#include <QString>
#include <QVector>

// One ranked search hit. `content` stays empty unless readable page text was
// requested for this result.
struct SearchResult {
    QString title;
    QString link;
    QString snippet;
    QString content;
};

// Result of a provider search call: exactly one of `results` or `error` is
// meaningful. An empty `results` vector without an error means "no hits".
struct SearchOutcome {
    QVector<SearchResult> results;
    QString error;
};
