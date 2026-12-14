#include "MarkdownEmitter.h"

#include <QFontMetricsF>
#include <QList>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextFormat>
#include <QTextLength>
#include <QTextOption>

namespace {

QTextCharFormat baseCharFormat(const md::Theme &theme)
{
    QTextCharFormat format;
    format.setFont(theme.base);
    format.setForeground(theme.normal);
    return format;
}

QString listPrefix(const md::Block &block)
{
    if (block.marker != 0)
        return block.marker == 2 ? QStringLiteral("☑ ") : QStringLiteral("☐ ");

    switch (block.listStyle) {
    case -1: // ListDisc
    case -2: // ListCircle
    case -3: // ListSquare
        return QStringLiteral("• ");
    case -4: // ListDecimal
    case -5: // ListLowerAlpha
    case -6: // ListUpperAlpha
    case -7: // ListLowerRoman
    case -8: // ListUpperRoman
        return QString::number(qMax(1, block.listOrdinal)) + QStringLiteral(". ");
    default:
        return QStringLiteral("• ");
    }
}

QFont headingFont(const md::Theme &theme, int level)
{
    const qreal basePt = theme.base.pointSizeF() > 0 ? theme.base.pointSizeF() : 12.0;
    qreal factor = 1.35;
    if (level == 1)
        factor = 1.55;
    else if (level == 2)
        factor = 1.35;
    else if (level == 3)
        factor = 1.2;
    else if (level >= 4)
        factor = 1.1;

    QFont font = theme.bold;
    font.setPointSizeF(basePt * factor);
    font.setBold(true);
    return font;
}

QTextCharFormat spanFormat(const md::InlineSpan &span, const md::Theme &theme)
{
    QTextCharFormat format;
    switch (span.kind) {
    case md::InlineKind::Text:
        format.setFont(theme.base);
        format.setForeground(theme.normal);
        break;
    case md::InlineKind::Strong:
        format.setFont(theme.bold);
        break;
    case md::InlineKind::Emphasis:
        format.setFont(theme.italic);
        break;
    case md::InlineKind::StrongEmphasis:
        format.setFont(theme.boldItalic);
        break;
    case md::InlineKind::Strike:
        format.setFont(theme.base);
        format.setFontStrikeOut(true);
        break;
    case md::InlineKind::Code:
        format.setFont(theme.mono);
        format.setBackground(theme.codeBackground);
        break;
    case md::InlineKind::Link:
        format.setFont(theme.base);
        format.setAnchor(true);
        format.setAnchorHref(span.target);
        format.setForeground(theme.link);
        format.setFontUnderline(true);
        break;
    case md::InlineKind::Image:
        format.setFont(theme.base);
        format.setAnchor(true);
        format.setAnchorHref(span.target);
        format.setForeground(theme.dim);
        break;
    }
    return format;
}

// Pre-computes the shared tab stops for each contiguous run of TableRow blocks.
QVector<QList<QTextOption::Tab>> tableRunTabs(const QVector<md::Block> &blocks,
                                              const md::Theme &theme)
{
    QVector<QList<QTextOption::Tab>> result(blocks.size());

    int index = 0;
    while (index < blocks.size()) {
        if (blocks.at(index).kind != md::BlockKind::TableRow) {
            ++index;
            continue;
        }

        const int start = index;
        int end = index;
        int maxColumns = 0;
        while (end < blocks.size() && blocks.at(end).kind == md::BlockKind::TableRow) {
            maxColumns = qMax(maxColumns, blocks.at(end).cells.size());
            ++end;
        }

        QVector<qreal> widths(maxColumns, 0);
        const QFontMetricsF metrics(theme.base);
        for (int row = start; row < end; ++row) {
            const md::Block &block = blocks.at(row);
            for (int column = 0; column < block.cells.size(); ++column)
                widths[column] = qMax(widths[column],
                                      metrics.horizontalAdvance(block.cells.at(column)));
        }

        QList<QTextOption::Tab> tabs;
        qreal position = 0;
        for (int column = 0; column + 1 < maxColumns; ++column) {
            position += widths.at(column) + theme.tableGutter;
            QTextOption::Tab tab;
            tab.position = position;
            tab.type = QTextOption::LeftTab;
            tabs.append(tab);
        }

        for (int row = start; row < end; ++row)
            result[row] = tabs;

        index = end;
    }

    return result;
}

QTextBlockFormat blockFormatFor(const md::Block &block, const md::Theme &theme,
                                const QList<QTextOption::Tab> *tableTabs = nullptr)
{
    QTextBlockFormat format;
    switch (block.kind) {
    case md::BlockKind::Paragraph:
        format.setLeftMargin(theme.contX);
        format.setTextIndent(0);
        format.setTopMargin(theme.blockGap);
        format.setBottomMargin(theme.blockGap);
        break;
    case md::BlockKind::Heading:
        format.setLeftMargin(theme.contX);
        format.setTextIndent(0);
        format.setTopMargin(theme.blockGap * 3);
        format.setBottomMargin(theme.blockGap);
        break;
    case md::BlockKind::ListItem: {
        const qreal hang =
            QFontMetricsF(theme.base).horizontalAdvance(listPrefix(block));
        const int depth = qMax(1, block.listDepth);
        format.setLeftMargin(theme.contX + (depth - 1) * theme.listIndentStep + hang);
        format.setTextIndent(-hang);
        format.setTopMargin(theme.blockGap);
        format.setBottomMargin(theme.blockGap);
        break;
    }
    case md::BlockKind::Quote:
        format.setLeftMargin(theme.contX + block.quoteLevel * theme.quoteStep);
        format.setTextIndent(0);
        format.setTopMargin(theme.blockGap);
        format.setBottomMargin(theme.blockGap);
        break;
    case md::BlockKind::Code:
        format.setLeftMargin(theme.contX + theme.codeIndent
                             + block.quoteLevel * theme.quoteStep);
        format.setTextIndent(0);
        format.setTopMargin(0);
        format.setBottomMargin(0);
        break;
    case md::BlockKind::Rule:
        format.setLeftMargin(theme.contX);
        format.setTextIndent(0);
        format.setTopMargin(theme.blockGap * 2);
        format.setBottomMargin(theme.blockGap * 2);
        format.setProperty(QTextFormat::BlockTrailingHorizontalRulerWidth,
                           QTextLength(QTextLength::PercentageLength, 100));
        break;
    case md::BlockKind::TableRow:
        format.setLeftMargin(theme.contX);
        format.setTextIndent(0);
        format.setTopMargin(theme.blockGap / 2);
        format.setBottomMargin(theme.blockGap / 2);
        if (tableTabs && !tableTabs->isEmpty())
            format.setTabPositions(*tableTabs);
        break;
    }
    return format;
}

void emitContents(QTextCursor &cursor, const md::Block &block, const md::Theme &theme)
{
    switch (block.kind) {
    case md::BlockKind::Paragraph:
    case md::BlockKind::Heading:
    case md::BlockKind::ListItem:
    case md::BlockKind::Quote: {
        if (block.kind == md::BlockKind::ListItem) {
            QTextCharFormat format;
            format.setFont(theme.base);
            format.setForeground(theme.normal);
            cursor.setCharFormat(format);
            cursor.insertText(listPrefix(block));
        }

        for (const md::InlineSpan &span : block.spans) {
            QTextCharFormat format;
            if (block.kind == md::BlockKind::Heading) {
                format.setFont(headingFont(theme, block.headingLevel));
            } else if (block.kind == md::BlockKind::Quote) {
                format = spanFormat(span, theme); // keeps anchors, code background, strike, …
                format.setFontItalic(true);
                format.setForeground(theme.dim);
            } else {
                format = spanFormat(span, theme);
            }
            cursor.setCharFormat(format);
            if (span.kind == md::InlineKind::Image)
                cursor.insertText(QStringLiteral("[image: %1]").arg(span.text));
            else
                cursor.insertText(span.text);
        }
        break;
    }
    case md::BlockKind::Code: {
        QTextCharFormat format;
        format.setFont(theme.mono);
        format.setForeground(theme.normal);
        format.setBackground(theme.codeBackground);
        cursor.setCharFormat(format);
        const QString text = block.lines.value(0);
        cursor.insertText(text.isEmpty() ? QStringLiteral(" ") : text);
        break;
    }
    case md::BlockKind::Rule: {
        QTextCharFormat format;
        format.setForeground(theme.ruleColor);
        cursor.setBlockCharFormat(format);
        break;
    }
    case md::BlockKind::TableRow: {
        for (int column = 0; column < block.cells.size(); ++column) {
            if (column > 0)
                cursor.insertText(QStringLiteral("\t"));

            QTextCharFormat format;
            format.setFont(theme.base);
            if (block.tableHeader) {
                format.setFontWeight(QFont::Bold);
                format.setForeground(theme.dim);
            } else {
                format.setForeground(theme.normal);
            }
            cursor.setCharFormat(format);
            cursor.insertText(block.cells.at(column));
        }

        if (block.tableHeader && block.tableStart) {
            QTextBlockFormat ruleFormat;
            ruleFormat.setLeftMargin(theme.contX);
            ruleFormat.setTextIndent(0);
            ruleFormat.setTopMargin(theme.blockGap * 2);
            ruleFormat.setBottomMargin(theme.blockGap * 2);
            ruleFormat.setProperty(QTextFormat::BlockTrailingHorizontalRulerWidth,
                                   QTextLength(QTextLength::PercentageLength, 100));
            QTextCharFormat ruleCharFormat;
            ruleCharFormat.setForeground(theme.ruleColor);
            cursor.insertBlock(ruleFormat, ruleCharFormat);
        }
        break;
    }
    }
}

} // namespace

namespace md {

void render(QTextCursor &cursor, const QVector<Block> &blocks, const Theme &theme,
            bool reuseCurrentBlock)
{
    if (blocks.isEmpty())
        return;

    const QVector<QList<QTextOption::Tab>> tabsByBlock = tableRunTabs(blocks, theme);

    for (int i = 0; i < blocks.size(); ++i) {
        const Block &block = blocks.at(i);
        const QList<QTextOption::Tab> *tabs =
            block.kind == BlockKind::TableRow ? &tabsByBlock.at(i) : nullptr;

        if (i == 0) {
            if (reuseCurrentBlock && block.kind == BlockKind::Paragraph
                && block.quoteLevel == 0) {
                // append spans into the caller-formatted header block; no block format change
            } else if (cursor.block().text().isEmpty()) {
                cursor.setBlockFormat(blockFormatFor(block, theme, tabs));
                cursor.setBlockCharFormat(baseCharFormat(theme)); // clear stale char state
            } else {
                cursor.insertBlock(blockFormatFor(block, theme, tabs),
                                   baseCharFormat(theme));
            }
        } else {
            cursor.insertBlock(blockFormatFor(block, theme, tabs), baseCharFormat(theme));
        }

        emitContents(cursor, block, theme);
    }
}

} // namespace md
