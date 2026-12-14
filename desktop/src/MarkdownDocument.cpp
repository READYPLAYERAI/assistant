#include "MarkdownDocument.h"

#include <QFont>
#include <QHash>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextFragment>
#include <QStringList>
#include <QTextList>
#include <QTextListFormat>
#include <QTextTable>
#include <QTextTableCell>

namespace {

bool fontIsMonospace(const QTextCharFormat &format)
{
    return format.fontFamilies().toStringList().contains(QStringLiteral("monospace"));
}

bool isNumberedListStyle(int style)
{
    switch (style) {
    case QTextListFormat::ListDecimal:
    case QTextListFormat::ListLowerAlpha:
    case QTextListFormat::ListUpperAlpha:
    case QTextListFormat::ListLowerRoman:
    case QTextListFormat::ListUpperRoman:
        return true;
    default:
        return false;
    }
}

bool isAllowedLinkTarget(const QString &target)
{
    return target.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
        || target.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)
        || target.startsWith(QStringLiteral("mailto:"), Qt::CaseInsensitive);
}

bool isAllowedImageTarget(const QString &target)
{
    return target.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
        || target.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive);
}

QString cellText(const QTextTableCell &cell)
{
    QStringList parts;
    const QTextBlock last = cell.lastCursorPosition().block();
    for (QTextBlock block = cell.firstCursorPosition().block(); block.isValid();
         block = block.next()) {
        const QString text = block.text().trimmed();
        if (!text.isEmpty())
            parts.append(text);
        if (block == last)
            break;
    }
    return parts.join(QLatin1Char(' '));
}

void appendSpan(QVector<md::InlineSpan> &spans, md::InlineKind kind, const QString &text,
                const QString &target = QString())
{
    if (text.isEmpty())
        return;

    if (!spans.isEmpty() && spans.last().kind == kind && spans.last().target == target) {
        spans.last().text += text;
        return;
    }

    md::InlineSpan span;
    span.kind = kind;
    span.text = text;
    span.target = target;
    spans.append(span);
}

QVector<md::InlineSpan> spansFromBlock(const QTextBlock &block)
{
    QVector<md::InlineSpan> spans;

    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (fragment.text().isEmpty())
            continue;

        const QTextCharFormat format = fragment.charFormat();
        md::InlineKind kind = md::InlineKind::Text;
        QString target;
        QString text = fragment.text();

        if (format.objectType() == QTextFormat::ImageObject) {
            kind = md::InlineKind::Image;
            target = format.stringProperty(QTextFormat::ImageName);
            text = format.stringProperty(QTextFormat::ImageAltText);
            if (text.isEmpty())
                text = target;
        } else if (format.isAnchor()) {
            kind = md::InlineKind::Link;
            target = format.anchorHref();
        } else if (fontIsMonospace(format)) {
            kind = md::InlineKind::Code;
        } else if (format.fontWeight() >= QFont::Bold && format.fontItalic()) {
            kind = md::InlineKind::StrongEmphasis;
        } else if (format.fontWeight() >= QFont::Bold) {
            kind = md::InlineKind::Strong;
        } else if (format.fontItalic()) {
            kind = md::InlineKind::Emphasis;
        } else if (format.fontStrikeOut()) {
            kind = md::InlineKind::Strike;
        }

        // Only allow schemes that are safe to hand to QDesktopServices::openUrl; anything
        // else (javascript:, data:, relative paths, …) is downgraded to plain text.
        if (kind == md::InlineKind::Link && !isAllowedLinkTarget(target)) {
            kind = md::InlineKind::Text;
            target.clear();
        } else if (kind == md::InlineKind::Image && !isAllowedImageTarget(target)) {
            kind = md::InlineKind::Text;
            target.clear();
        }

        appendSpan(spans, kind, text, target);
    }

    return spans;
}

} // namespace

QVector<md::Block> md::parse(const QString &text)
{
    QVector<Block> out;
    if (text.trimmed().isEmpty())
        return out;

    QTextDocument scratch;
    scratch.setMarkdown(text, QTextDocument::MarkdownDialectGitHub);

    QTextTable *table = nullptr;
    int tableRow = -1;
    QHash<const QTextList *, int> listItemCounters;

    for (QTextBlock block = scratch.begin(); block.isValid(); block = block.next()) {
        QTextCursor cursor(block);
        QTextTable *current = cursor.currentTable();

        if (current != nullptr) {
            if (current != table) {
                table = current;
                tableRow = -1;
            }

            const int row = current->cellAt(cursor).row();
            if (tableRow != row) {
                Block rowBlock;
                rowBlock.kind = BlockKind::TableRow;
                rowBlock.tableStart = (row == 0);
                rowBlock.tableHeader = (row == 0);
                for (int col = 0; col < current->columns(); ++col)
                    rowBlock.cells.append(cellText(current->cellAt(row, col)));
                rowBlock.tableEnd = (row == current->rows() - 1);
                out.append(rowBlock);
                tableRow = row;
            }
            continue;
        }

        if (table != nullptr) {
            table = nullptr;
            tableRow = -1;
        }

        const QTextBlockFormat blockFormat = block.blockFormat();
        const QString language = blockFormat.stringProperty(QTextFormat::BlockCodeLanguage);
        const bool isFence = blockFormat.hasProperty(QTextFormat::BlockCodeFence);

        if (isFence || !language.isEmpty()) {
            Block code;
            code.kind = BlockKind::Code;
            code.codeLanguage = language;
            code.quoteLevel = blockFormat.intProperty(QTextFormat::BlockQuoteLevel);
            code.lines = { block.text() };
            out.append(code);
            continue;
        }

        if (blockFormat.headingLevel() > 0) {
            Block heading;
            heading.kind = BlockKind::Heading;
            heading.headingLevel = blockFormat.headingLevel();
            heading.spans = spansFromBlock(block);
            out.append(heading);
            continue;
        }

        if (QTextList *list = block.textList()) {
            Block item;
            item.kind = BlockKind::ListItem;
            item.spans = spansFromBlock(block);

            const QTextListFormat listFormat = list->format();
            item.listStyle = static_cast<int>(listFormat.style());
            item.listDepth = listFormat.indent();
            item.marker = static_cast<int>(blockFormat.marker());

            if (isNumberedListStyle(item.listStyle)) {
                const int base = qMax(1, listFormat.start());
                const int counter = listItemCounters.value(list, 0);
                item.listOrdinal = base + counter;
                listItemCounters.insert(list, counter + 1);
            }

            out.append(item);
            continue;
        }

        const int quoteLevel = blockFormat.intProperty(QTextFormat::BlockQuoteLevel);
        if (quoteLevel > 0) {
            Block quote;
            quote.kind = BlockKind::Quote;
            quote.quoteLevel = quoteLevel;
            quote.spans = spansFromBlock(block);
            out.append(quote);
            continue;
        }

        if (blockFormat.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth)) {
            Block rule;
            rule.kind = BlockKind::Rule;
            out.append(rule);
            continue;
        }

        // Qt emits spurious empty blocks immediately before and after a table
        // region; drop empty paragraphs rather than emitting empty blocks.
        if (block.text().isEmpty())
            continue;

        Block paragraph;
        paragraph.kind = BlockKind::Paragraph;
        paragraph.spans = spansFromBlock(block);
        out.append(paragraph);
    }

    return out;
}
