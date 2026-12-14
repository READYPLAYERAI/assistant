#pragma once

#include "MarkdownDocument.h"

#include <QColor>
#include <QFont>
#include <QTextCursor>

namespace md {

struct Theme {
    qreal contX = 0;            // left margin of a normal continuation block
    qreal blockGap = 4;         // top+bottom margin for paragraph-like blocks
    qreal listIndentStep = 16;  // extra indent per list nesting level
    qreal quoteStep = 14;       // extra indent per quote level
    qreal tableGutter = 12;     // space between table columns
    qreal codeIndent = 8;       // extra indent for code blocks
    QFont base;
    QFont bold;
    QFont italic;
    QFont boldItalic;
    QFont mono;
    QColor normal;
    QColor dim;
    QColor link;
    QColor negative;
    QColor codeBackground;
    QColor ruleColor;
};

// Renders `blocks` at `cursor`. When `reuseCurrentBlock` is true and the first block is a
// Paragraph with quoteLevel 0, its spans are appended to the current block (the caller has
// already formatted it as the IRC header line). Otherwise the current block is reused if it
// is empty, or a new block is started.
// Named render() rather than emit() so it does not collide with Qt's `emit` keyword macro.
void render(QTextCursor &cursor, const QVector<Block> &blocks, const Theme &theme,
            bool reuseCurrentBlock);

} // namespace md
