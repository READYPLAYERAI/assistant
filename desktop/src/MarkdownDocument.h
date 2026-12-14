#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace md {

enum class BlockKind {
    Paragraph,
    Heading,
    ListItem,
    Code,
    Quote,
    Rule,
    TableRow
};

enum class InlineKind {
    Text,
    Strong,
    Emphasis,
    StrongEmphasis,
    Code,
    Strike,
    Link,
    Image
};

struct InlineSpan {
    InlineKind kind = InlineKind::Text;
    QString text;    // visible text; for Image: the alt text
    QString target;  // Link href / Image url; empty otherwise
};

struct Block {
    BlockKind kind = BlockKind::Paragraph;
    QVector<InlineSpan> spans;   // Paragraph / Heading / ListItem / Quote / TableRow
    QStringList lines;           // Code: one entry per source line
    QString codeLanguage;        // Code: fence language, may be empty
    int headingLevel = 0;        // Heading: 1..6
    int quoteLevel = 0;          // Quote: 1..n, nested quotes raise it
    int listDepth = 0;           // ListItem: 1-based nesting depth
    int listStyle = 0;           // ListItem: QTextListFormat::Style value (ListDisc = -1, ListDecimal = -4, …)
    int listOrdinal = 0;         // ListItem: 1-based number for ordered lists, 0 for bullets
    int marker = 0;              // ListItem: 0 none, 1 unchecked task, 2 checked task
    QStringList cells;           // TableRow: cell texts, in column order
    bool tableHeader = false;    // TableRow: this row is the header row
    bool tableStart = false;     // TableRow: first row of a table
    bool tableEnd = false;       // TableRow: last row of a table
};

// Parses one message body. Returns an empty vector for empty/whitespace-only input.
QVector<Block> parse(const QString &text);

} // namespace md
