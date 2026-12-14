#include "MarkdownDocument.h"
#include "MarkdownEmitter.h"

#include <QtTest>

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QFontMetricsF>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextFragment>
#include <QTextOption>

namespace {

const md::Block *first(const QVector<md::Block> &blocks, md::BlockKind kind)
{
    for (const md::Block &block : blocks) {
        if (block.kind == kind)
            return &block;
    }
    return nullptr;
}

QString plain(const md::Block &block)
{
    QString text;
    for (const md::InlineSpan &span : block.spans)
        text += span.text;
    return text;
}

md::Theme makeTheme()
{
    md::Theme theme;
    theme.contX = 120;
    theme.base = QFont(QStringLiteral("DejaVu Sans"), 12);
    theme.bold = theme.base;   theme.bold.setBold(true);
    theme.italic = theme.base; theme.italic.setItalic(true);
    theme.boldItalic = theme.base; theme.boldItalic.setBold(true); theme.boldItalic.setItalic(true);
    theme.mono = QFont(QStringLiteral("DejaVu Sans Mono"), 12);
    theme.normal = QColor(30, 30, 30);
    theme.dim = QColor(120, 120, 120);
    theme.link = QColor(0, 0, 255);
    theme.negative = QColor(200, 0, 0);
    theme.codeBackground = QColor(240, 240, 240);
    theme.ruleColor = QColor(150, 150, 150);
    return theme;
}

QTextDocument *docFor(const QString &markdown, const md::Theme &theme)
{
    QTextDocument *doc = new QTextDocument;
    QTextCursor cursor(doc);
    md::render(cursor, md::parse(markdown), theme, false);
    return doc;
}

QTextFragment findFragment(QTextDocument *doc, const QString &text)
{
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            if (it.fragment().text() == text)
                return it.fragment();
        }
    }
    return QTextFragment();
}

} // namespace

class MarkdownTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void emptyInput();
    void headings();
    void inlineKinds();
    void boldItalicSpan();
    void autolink();
    void images();
    void fencedCodeWithLanguage();
    void unterminatedFence();
    void codeBlockBlankLine();
    void inlineCodeOnlyParagraph();
    void adjacentFences();
    void codeInQuote();
    void indentedCodeIsNotCode();
    void nestedLists();
    void orderedLists();
    void taskLists();
    void blockQuotes();
    void thematicBreak();
    void tables();
    void tableAfterCodeFence();
    void hardBreak();
    void noMarkdownSyntaxLeak();
    void nestedListIndent();
    void emitHeadingSizes();
    void emitInlineFormats();
    void emitImagePlaceholder();
    void emitListIndents();
    void emitTaskCheckboxes();
    void emitQuoteIndents();
    void emitTableAlignment();
    void emitRuleBlock();
    void emitNoSyntaxLeak();
    void emitRawAngleBrackets();
    void emitReuseCurrentBlock();
    void emitNonParagraphStartsNewBlock();
    void emitCodeBlock();
    void emitPerformanceBudget();
    void linkTargetsSanitized();
    void imageTargetsSanitized();
    void fencedCodeKeepsRawHtml();
};

void MarkdownTest::emptyInput()
{
    QVERIFY(md::parse(QString()).isEmpty());
    QVERIFY(md::parse(QStringLiteral("   \n\n ")).isEmpty());
}

void MarkdownTest::headings()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("# One\n\n### Three\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 2);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Heading));
    QCOMPARE(blocks.at(0).headingLevel, 1);
    QCOMPARE(static_cast<int>(blocks.at(1).kind), static_cast<int>(md::BlockKind::Heading));
    QCOMPARE(blocks.at(1).headingLevel, 3);
}

void MarkdownTest::inlineKinds()
{
    const QVector<md::Block> blocks = md::parse(
        QStringLiteral("Plain **bold** and *italic* and `code` and ~~strike~~ and [link](https://x.y)."));
    QCOMPARE(static_cast<int>(blocks.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));

    const QVector<md::InlineSpan> &spans = blocks.at(0).spans;
    QCOMPARE(static_cast<int>(spans.size()), 11);

    QCOMPARE(static_cast<int>(spans.at(0).kind), static_cast<int>(md::InlineKind::Text));
    QCOMPARE(spans.at(0).text, QStringLiteral("Plain "));

    QCOMPARE(static_cast<int>(spans.at(1).kind), static_cast<int>(md::InlineKind::Strong));
    QCOMPARE(spans.at(1).text, QStringLiteral("bold"));

    QCOMPARE(static_cast<int>(spans.at(2).kind), static_cast<int>(md::InlineKind::Text));
    QCOMPARE(spans.at(2).text, QStringLiteral(" and "));

    QCOMPARE(static_cast<int>(spans.at(3).kind), static_cast<int>(md::InlineKind::Emphasis));
    QCOMPARE(spans.at(3).text, QStringLiteral("italic"));

    QCOMPARE(static_cast<int>(spans.at(4).kind), static_cast<int>(md::InlineKind::Text));
    QCOMPARE(spans.at(4).text, QStringLiteral(" and "));

    QCOMPARE(static_cast<int>(spans.at(5).kind), static_cast<int>(md::InlineKind::Code));
    QCOMPARE(spans.at(5).text, QStringLiteral("code"));

    QCOMPARE(static_cast<int>(spans.at(6).kind), static_cast<int>(md::InlineKind::Text));
    QCOMPARE(spans.at(6).text, QStringLiteral(" and "));

    QCOMPARE(static_cast<int>(spans.at(7).kind), static_cast<int>(md::InlineKind::Strike));
    QCOMPARE(spans.at(7).text, QStringLiteral("strike"));

    QCOMPARE(static_cast<int>(spans.at(8).kind), static_cast<int>(md::InlineKind::Text));
    QCOMPARE(spans.at(8).text, QStringLiteral(" and "));

    QCOMPARE(static_cast<int>(spans.at(9).kind), static_cast<int>(md::InlineKind::Link));
    QCOMPARE(spans.at(9).text, QStringLiteral("link"));
    QCOMPARE(spans.at(9).target, QStringLiteral("https://x.y"));

    QCOMPARE(static_cast<int>(spans.at(10).kind), static_cast<int>(md::InlineKind::Text));
    QCOMPARE(spans.at(10).text, QStringLiteral("."));
}

void MarkdownTest::boldItalicSpan()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("***both***"));
    QCOMPARE(static_cast<int>(blocks.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));
    QCOMPARE(static_cast<int>(blocks.at(0).spans.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).spans.at(0).kind),
             static_cast<int>(md::InlineKind::StrongEmphasis));
    QCOMPARE(blocks.at(0).spans.at(0).text, QStringLiteral("both"));
}

void MarkdownTest::autolink()
{
    const QVector<md::Block> blocks = md::parse(
        QStringLiteral("see https://bare.example/x and <https://auto.example/y>"));
    QCOMPARE(static_cast<int>(blocks.size()), 1);

    QVector<const md::InlineSpan *> links;
    for (const md::InlineSpan &span : blocks.at(0).spans) {
        if (span.kind == md::InlineKind::Link)
            links.append(&span);
    }
    QCOMPARE(static_cast<int>(links.size()), 2);
    QCOMPARE(links.at(0)->target, QStringLiteral("https://bare.example/x"));
    QCOMPARE(links.at(1)->target, QStringLiteral("https://auto.example/y"));
}

void MarkdownTest::images()
{
    const QVector<md::Block> blocks =
        md::parse(QStringLiteral("![alt text](https://img.example/p.png)"));
    QCOMPARE(static_cast<int>(blocks.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));
    QCOMPARE(static_cast<int>(blocks.at(0).spans.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).spans.at(0).kind),
             static_cast<int>(md::InlineKind::Image));
    QCOMPARE(blocks.at(0).spans.at(0).text, QStringLiteral("alt text"));
    QCOMPARE(blocks.at(0).spans.at(0).target, QStringLiteral("https://img.example/p.png"));
}

void MarkdownTest::fencedCodeWithLanguage()
{
    const QVector<md::Block> blocks =
        md::parse(QStringLiteral("```cpp\nint x = 1;\nint y = 2;\n```\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 2);

    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Code));
    QCOMPARE(blocks.at(0).codeLanguage, QStringLiteral("cpp"));
    QCOMPARE(blocks.at(0).lines, QStringList({ QStringLiteral("int x = 1;") }));

    QCOMPARE(static_cast<int>(blocks.at(1).kind), static_cast<int>(md::BlockKind::Code));
    QCOMPARE(blocks.at(1).codeLanguage, QStringLiteral("cpp"));
    QCOMPARE(blocks.at(1).lines, QStringList({ QStringLiteral("int y = 2;") }));
}

void MarkdownTest::unterminatedFence()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("```cpp\nint x = 1;\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 1);
    const md::Block &code = blocks.at(0);
    QCOMPARE(static_cast<int>(code.kind), static_cast<int>(md::BlockKind::Code));
    QCOMPARE(code.lines.size(), 1);
    QCOMPARE(code.lines.at(0), QStringLiteral("int x = 1;"));
}

void MarkdownTest::codeBlockBlankLine()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("```\na\n\nb\n```\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 3);
    for (int i = 0; i < blocks.size(); ++i) {
        QCOMPARE(static_cast<int>(blocks.at(i).kind), static_cast<int>(md::BlockKind::Code));
        QCOMPARE(static_cast<int>(blocks.at(i).lines.size()), 1);
    }
    QCOMPARE(blocks.at(0).lines, QStringList({ QStringLiteral("a") }));
    QCOMPARE(blocks.at(1).lines, QStringList({ QStringLiteral("") }));
    QCOMPARE(blocks.at(2).lines, QStringList({ QStringLiteral("b") }));
}

void MarkdownTest::inlineCodeOnlyParagraph()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("`make -j8`"));
    QCOMPARE(static_cast<int>(blocks.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));
    QCOMPARE(static_cast<int>(blocks.at(0).spans.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).spans.at(0).kind),
             static_cast<int>(md::InlineKind::Code));
    QCOMPARE(blocks.at(0).spans.at(0).text, QStringLiteral("make -j8"));
}

void MarkdownTest::adjacentFences()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("```\na\n```\n\n```\nb\n```\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 2);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Code));
    QCOMPARE(blocks.at(0).lines, QStringList({ QStringLiteral("a") }));
    QCOMPARE(static_cast<int>(blocks.at(1).kind), static_cast<int>(md::BlockKind::Code));
    QCOMPARE(blocks.at(1).lines, QStringList({ QStringLiteral("b") }));
}

void MarkdownTest::codeInQuote()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("> ```\n> code here\n> ```\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Code));
    QCOMPARE(blocks.at(0).quoteLevel, 1);
    QCOMPARE(blocks.at(0).lines, QStringList({ QStringLiteral("code here") }));
}

void MarkdownTest::indentedCodeIsNotCode()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("text\n\n    indented code line\n"));
    QVERIFY(!blocks.isEmpty());
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));
    for (const md::Block &block : blocks)
        QVERIFY(block.kind != md::BlockKind::Code);
}

void MarkdownTest::nestedLists()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("- a\n- b\n  - nested\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 3);

    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::ListItem));
    QCOMPARE(blocks.at(0).listDepth, 1);
    QCOMPARE(blocks.at(0).listStyle, -1);
    QCOMPARE(blocks.at(0).listOrdinal, 0);

    QCOMPARE(static_cast<int>(blocks.at(1).kind), static_cast<int>(md::BlockKind::ListItem));
    QCOMPARE(blocks.at(1).listDepth, 1);
    QCOMPARE(blocks.at(1).listStyle, -1);
    QCOMPARE(blocks.at(1).listOrdinal, 0);

    QCOMPARE(static_cast<int>(blocks.at(2).kind), static_cast<int>(md::BlockKind::ListItem));
    QCOMPARE(blocks.at(2).listDepth, 2);
    QCOMPARE(blocks.at(2).listStyle, -1);
    QCOMPARE(blocks.at(2).listOrdinal, 0);
}

void MarkdownTest::orderedLists()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("3. three\n4. four\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 2);

    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::ListItem));
    QCOMPARE(blocks.at(0).listStyle, -4);
    QCOMPARE(blocks.at(0).listOrdinal, 3);
    QCOMPARE(blocks.at(0).listDepth, 1);

    QCOMPARE(static_cast<int>(blocks.at(1).kind), static_cast<int>(md::BlockKind::ListItem));
    QCOMPARE(blocks.at(1).listStyle, -4);
    QCOMPARE(blocks.at(1).listOrdinal, 4);
    QCOMPARE(blocks.at(1).listDepth, 1);
}

void MarkdownTest::taskLists()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("- [ ] todo\n- [x] done\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 2);

    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::ListItem));
    QCOMPARE(blocks.at(0).marker, 1);
    QCOMPARE(plain(blocks.at(0)), QStringLiteral("todo"));

    QCOMPARE(static_cast<int>(blocks.at(1).kind), static_cast<int>(md::BlockKind::ListItem));
    QCOMPARE(blocks.at(1).marker, 2);
    QCOMPARE(plain(blocks.at(1)), QStringLiteral("done"));
}

void MarkdownTest::blockQuotes()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("> one\n> > two\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 2);

    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Quote));
    QCOMPARE(blocks.at(0).quoteLevel, 1);

    QCOMPARE(static_cast<int>(blocks.at(1).kind), static_cast<int>(md::BlockKind::Quote));
    QCOMPARE(blocks.at(1).quoteLevel, 2);
}

void MarkdownTest::thematicBreak()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("a\n\n---\n\nb\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 3);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));
    QCOMPARE(static_cast<int>(blocks.at(1).kind), static_cast<int>(md::BlockKind::Rule));
    QCOMPARE(static_cast<int>(blocks.at(2).kind), static_cast<int>(md::BlockKind::Paragraph));
}

void MarkdownTest::tables()
{
    const QVector<md::Block> blocks =
        md::parse(QStringLiteral("| a | b |\n|---|---|\n| 1 | 2 |\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 2);

    const md::Block &header = blocks.at(0);
    QCOMPARE(static_cast<int>(header.kind), static_cast<int>(md::BlockKind::TableRow));
    QCOMPARE(header.cells, QStringList({ QStringLiteral("a"), QStringLiteral("b") }));
    QCOMPARE(header.tableHeader, true);
    QCOMPARE(header.tableStart, true);
    QCOMPARE(header.tableEnd, false);

    const md::Block &body = blocks.at(1);
    QCOMPARE(static_cast<int>(body.kind), static_cast<int>(md::BlockKind::TableRow));
    QCOMPARE(body.cells, QStringList({ QStringLiteral("1"), QStringLiteral("2") }));
    QCOMPARE(body.tableHeader, false);
    QCOMPARE(body.tableStart, false);
    QCOMPARE(body.tableEnd, true);
}

void MarkdownTest::tableAfterCodeFence()
{
    const QVector<md::Block> blocks =
        md::parse(QStringLiteral("```\nx\n```\n\n| a | b |\n|---|---|\n| 1 | 2 |\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 3);

    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Code));

    const md::Block &header = blocks.at(1);
    QCOMPARE(static_cast<int>(header.kind), static_cast<int>(md::BlockKind::TableRow));
    QCOMPARE(header.cells, QStringList({ QStringLiteral("a"), QStringLiteral("b") }));
    QCOMPARE(header.tableHeader, true);
    QCOMPARE(header.tableStart, true);
    QCOMPARE(header.tableEnd, false);

    const md::Block &body = blocks.at(2);
    QCOMPARE(static_cast<int>(body.kind), static_cast<int>(md::BlockKind::TableRow));
    QCOMPARE(body.cells, QStringList({ QStringLiteral("1"), QStringLiteral("2") }));
    QCOMPARE(body.tableHeader, false);
    QCOMPARE(body.tableStart, false);
    QCOMPARE(body.tableEnd, true);
}

void MarkdownTest::hardBreak()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("line one  \nline two\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 2);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));
    QCOMPARE(static_cast<int>(blocks.at(1).kind), static_cast<int>(md::BlockKind::Paragraph));
}

void MarkdownTest::noMarkdownSyntaxLeak()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("plain text, no markers"));
    QCOMPARE(static_cast<int>(blocks.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));
    QCOMPARE(static_cast<int>(blocks.at(0).spans.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).spans.at(0).kind),
             static_cast<int>(md::InlineKind::Text));
    QCOMPARE(blocks.at(0).spans.at(0).text, QStringLiteral("plain text, no markers"));
}

void MarkdownTest::nestedListIndent()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("- a\n  - b\n    - c\n"));
    QVERIFY(!blocks.isEmpty());
    for (const md::Block &block : blocks)
        QCOMPARE(static_cast<int>(block.kind), static_cast<int>(md::BlockKind::ListItem));

    const md::Block *outer = first(blocks, md::BlockKind::ListItem);
    QVERIFY(outer != nullptr);
    QCOMPARE(blocks.at(0).listDepth, 1);
    QVERIFY(blocks.at(1).listDepth > blocks.at(0).listDepth);
    QVERIFY(blocks.at(2).listDepth > blocks.at(1).listDepth);
}

void MarkdownTest::emitHeadingSizes()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc = docFor(QStringLiteral("# Big\n\ntext\n"), theme);

    QTextBlock heading = doc->firstBlock();
    QVERIFY(heading.isValid());
    QTextBlock::iterator hit = heading.begin();
    QVERIFY(!hit.atEnd());
    QVERIFY(hit.fragment().charFormat().fontWeight() >= QFont::Bold);
    QVERIFY(hit.fragment().charFormat().fontPointSize() > theme.base.pointSizeF());

    QTextBlock paragraph = heading.next();
    QVERIFY(paragraph.isValid());
    QTextBlock::iterator pit = paragraph.begin();
    QVERIFY(!pit.atEnd());
    QCOMPARE(pit.fragment().charFormat().fontPointSize(), theme.base.pointSizeF());

    delete doc;
}

void MarkdownTest::emitInlineFormats()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc = docFor(
        QStringLiteral("Plain **bold** *ital* `code` ~~strike~~ [link](https://x.y)"), theme);

    QTextFragment bold = findFragment(doc, QStringLiteral("bold"));
    QVERIFY(bold.isValid());
    QVERIFY(bold.charFormat().fontWeight() >= QFont::Bold);

    QTextFragment ital = findFragment(doc, QStringLiteral("ital"));
    QVERIFY(ital.isValid());
    QVERIFY(ital.charFormat().fontItalic());

    QTextFragment code = findFragment(doc, QStringLiteral("code"));
    QVERIFY(code.isValid());
    QVERIFY(code.charFormat().fontFamilies().toStringList().contains(
        QStringLiteral("DejaVu Sans Mono")));
    QCOMPARE(code.charFormat().background().color(), theme.codeBackground);

    QTextFragment strike = findFragment(doc, QStringLiteral("strike"));
    QVERIFY(strike.isValid());
    QVERIFY(strike.charFormat().fontStrikeOut());

    QTextFragment link = findFragment(doc, QStringLiteral("link"));
    QVERIFY(link.isValid());
    QVERIFY(link.charFormat().isAnchor());
    QCOMPARE(link.charFormat().anchorHref(), QStringLiteral("https://x.y"));
    QCOMPARE(link.charFormat().foreground().color(), theme.link);
    QVERIFY(link.charFormat().fontUnderline());

    delete doc;
}

void MarkdownTest::emitImagePlaceholder()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc =
        docFor(QStringLiteral("![alt text](https://img.example/p.png)"), theme);

    QVERIFY(doc->toPlainText().contains(QStringLiteral("[image: alt text]")));
    QTextFragment fragment = findFragment(doc, QStringLiteral("[image: alt text]"));
    QVERIFY(fragment.isValid());
    QVERIFY(fragment.charFormat().isAnchor());
    QCOMPARE(fragment.charFormat().anchorHref(), QStringLiteral("https://img.example/p.png"));

    delete doc;
}

void MarkdownTest::emitListIndents()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc = docFor(QStringLiteral("- a\n- b\n  - nested\n"), theme);

    QVector<QTextBlock> blocks;
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next())
        blocks.append(block);
    QCOMPARE(static_cast<int>(blocks.size()), 3);

    // Depth 1 blocks share a margin; the nested block is deeper. Never moves left of the body.
    for (int i = 1; i < blocks.size(); ++i) {
        QVERIFY(blocks.at(i).blockFormat().leftMargin()
                >= blocks.at(i - 1).blockFormat().leftMargin());
    }
    QVERIFY(blocks.at(2).blockFormat().leftMargin()
            > blocks.at(1).blockFormat().leftMargin());
    for (const QTextBlock &block : blocks) {
        QVERIFY(block.blockFormat().textIndent() < 0);
        QVERIFY(block.blockFormat().leftMargin() + block.blockFormat().textIndent()
                >= theme.contX);
    }
    delete doc;

    QTextDocument *numbered = docFor(QStringLiteral("3. three\n4. four\n"), theme);
    QString text;
    for (QTextBlock block = numbered->begin(); block.isValid(); block = block.next())
        text += block.text();
    QVERIFY(text.contains(QStringLiteral("3.")));
    QVERIFY(text.contains(QStringLiteral("4.")));
    delete numbered;
}

void MarkdownTest::emitTaskCheckboxes()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc = docFor(QStringLiteral("- [ ] todo\n- [x] done\n"), theme);

    QTextBlock first = doc->firstBlock();
    QVERIFY(first.isValid());
    QVERIFY(first.text().startsWith(QStringLiteral("\u2610")));

    QTextBlock second = first.next();
    QVERIFY(second.isValid());
    QVERIFY(second.text().startsWith(QStringLiteral("\u2611")));

    delete doc;
}

void MarkdownTest::emitQuoteIndents()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc = docFor(QStringLiteral("> one\n> > two\n"), theme);

    QTextBlock first = doc->firstBlock();
    QVERIFY(first.isValid());
    QTextBlock second = first.next();
    QVERIFY(second.isValid());

    QVERIFY(first.blockFormat().leftMargin() > theme.contX);
    QVERIFY(second.blockFormat().leftMargin() > first.blockFormat().leftMargin());

    QTextFragment fragment = findFragment(doc, QStringLiteral("one"));
    QVERIFY(fragment.isValid());
    QVERIFY(fragment.charFormat().fontItalic());

    // A link inside a quote must keep its anchor (per-span format), not be flattened to plain
    // italic dim text.
    QTextDocument *linked = docFor(QStringLiteral("> [link](https://x.y)\n"), theme);
    QTextFragment linkFragment = findFragment(linked, QStringLiteral("link"));
    QVERIFY(linkFragment.isValid());
    QVERIFY(linkFragment.charFormat().isAnchor());
    QCOMPARE(linkFragment.charFormat().anchorHref(), QStringLiteral("https://x.y"));
    delete linked;

    delete doc;
}

void MarkdownTest::emitTableAlignment()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc =
        docFor(QStringLiteral("| aaaa | b |\n|---|---|\n| 1 | 2 |\n"), theme);

    QVector<QTextBlock> blocks;
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next())
        blocks.append(block);
    QVERIFY(blocks.size() >= 3);

    QTextBlock header = blocks.at(0);
    QCOMPARE(header.text().count(QLatin1Char('\t')), 1);
    const QList<QTextOption::Tab> tabs = header.blockFormat().tabPositions();
    QVERIFY(!tabs.isEmpty());
    for (int i = 1; i < tabs.size(); ++i)
        QVERIFY(tabs.at(i).position > tabs.at(i - 1).position);

    for (QTextBlock::iterator it = header.begin(); !it.atEnd(); ++it) {
        if (!it.fragment().text().trimmed().isEmpty())
            QVERIFY(it.fragment().charFormat().fontWeight() >= QFont::Bold);
    }

    QTextBlock rule = blocks.at(1);
    QVERIFY(rule.blockFormat().hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth));

    QTextBlock data = blocks.at(2);
    QCOMPARE(data.text().count(QLatin1Char('\t')), 1);

    delete doc;
}

void MarkdownTest::emitRuleBlock()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc = docFor(QStringLiteral("a\n\n---\n\nb\n"), theme);

    QTextBlock middle = doc->firstBlock().next();
    QVERIFY(middle.isValid());
    QVERIFY(middle.blockFormat().hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth));
    QCOMPARE(QTextCursor(middle).blockCharFormat().foreground().color(), theme.ruleColor);

    delete doc;
}

void MarkdownTest::emitNoSyntaxLeak()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc =
        docFor(QStringLiteral("## not a heading? **b** `c` ~~s~~"), theme);

    const QString text = doc->toPlainText();
    QVERIFY(!text.contains(QStringLiteral("**")));
    QVERIFY(!text.contains(QStringLiteral("`")));
    QVERIFY(!text.contains(QStringLiteral("~~")));
    QVERIFY(!text.contains(QStringLiteral("##")));

    delete doc;
}

void MarkdownTest::emitRawAngleBrackets()
{
    // md::parse runs the text through QTextDocument::setMarkdown, which consumes raw HTML
    // tags, so feed the emitter a literal Text span directly to prove it never interprets
    // markup itself.
    const md::Theme theme = makeTheme();
    md::Block block;
    block.kind = md::BlockKind::Paragraph;
    md::InlineSpan span;
    span.kind = md::InlineKind::Text;
    span.text = QStringLiteral("text with <b>tags</b> and <script>alert(1)</script>");
    block.spans.append(span);

    QVector<md::Block> blocks;
    blocks.append(block);

    QTextDocument doc;
    QTextCursor cursor(&doc);
    md::render(cursor, blocks, theme, false);

    QVERIFY(doc.toPlainText().contains(QStringLiteral("<b>tags</b>")));
    QVERIFY(doc.toPlainText().contains(QStringLiteral("<script>alert(1)</script>")));
}

void MarkdownTest::emitReuseCurrentBlock()
{
    const md::Theme theme = makeTheme();
    QTextDocument doc;
    QTextCursor cursor(&doc);
    cursor.insertText(QStringLiteral("12:34 nick | "));

    md::render(cursor, md::parse(QStringLiteral("hello **world**")), theme, true);

    QCOMPARE(doc.blockCount(), 1);
    QCOMPARE(doc.toPlainText(), QStringLiteral("12:34 nick | hello world"));
}

void MarkdownTest::emitNonParagraphStartsNewBlock()
{
    const md::Theme theme = makeTheme();
    QTextDocument doc;
    QTextCursor cursor(&doc);
    cursor.insertText(QStringLiteral("12:34 nick | "));

    md::render(cursor, md::parse(QStringLiteral("# Title\n\nbody")), theme, true);

    QCOMPARE(doc.firstBlock().text(), QStringLiteral("12:34 nick | "));
    QCOMPARE(doc.firstBlock().next().text(), QStringLiteral("Title"));
}

void MarkdownTest::emitCodeBlock()
{
    const md::Theme theme = makeTheme();
    QTextDocument *doc = docFor(QStringLiteral("```\ncode line\n```\n"), theme);

    QTextFragment fragment = findFragment(doc, QStringLiteral("code line"));
    QVERIFY(fragment.isValid());
    QVERIFY(fragment.charFormat().fontFamilies().toStringList().contains(
        QStringLiteral("DejaVu Sans Mono")));
    QCOMPARE(fragment.charFormat().background().color(), theme.codeBackground);

    delete doc;
}

void MarkdownTest::emitPerformanceBudget()
{
    const md::Theme theme = makeTheme();
    QString markdown;
    for (int i = 0; i < 120; ++i) {
        markdown += QStringLiteral("Paragraph %1 with **bold** and *italic* and `code` and "
                                   "[link](https://example.com/%1).\n\n").arg(i);
    }
    QVERIFY(markdown.size() > 9000);

    QElapsedTimer timer;
    timer.start();
    const QVector<md::Block> blocks = md::parse(markdown);
    QTextDocument doc;
    QTextCursor cursor(&doc);
    md::render(cursor, blocks, theme, false);
    const qint64 elapsed = timer.elapsed();

    QVERIFY(elapsed < 200);
}

void MarkdownTest::linkTargetsSanitized()
{
    const QStringList unsafe = {
        QStringLiteral("[click](javascript:alert(1))"),
        QStringLiteral("[click](data:text/html,<b>x</b>)"),
        QStringLiteral("[click](/docs/page)"),
    };
    for (const QString &markdown : unsafe) {
        const QVector<md::Block> blocks = md::parse(markdown);
        QCOMPARE(static_cast<int>(blocks.size()), 1);
        QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));
        QCOMPARE(static_cast<int>(blocks.at(0).spans.size()), 1);
        QCOMPARE(static_cast<int>(blocks.at(0).spans.at(0).kind),
                 static_cast<int>(md::InlineKind::Text));
        QCOMPARE(blocks.at(0).spans.at(0).text, QStringLiteral("click"));
        QVERIFY(blocks.at(0).spans.at(0).target.isEmpty());
    }

    const QVector<md::Block> https = md::parse(QStringLiteral("[ok](https://x.y)"));
    QCOMPARE(static_cast<int>(https.at(0).spans.size()), 1);
    QCOMPARE(static_cast<int>(https.at(0).spans.at(0).kind),
             static_cast<int>(md::InlineKind::Link));
    QCOMPARE(https.at(0).spans.at(0).target, QStringLiteral("https://x.y"));

    const QVector<md::Block> mail = md::parse(QStringLiteral("[mail](mailto:a@b.c)"));
    QCOMPARE(static_cast<int>(mail.at(0).spans.size()), 1);
    QCOMPARE(static_cast<int>(mail.at(0).spans.at(0).kind),
             static_cast<int>(md::InlineKind::Link));
    QCOMPARE(mail.at(0).spans.at(0).target, QStringLiteral("mailto:a@b.c"));
}

void MarkdownTest::imageTargetsSanitized()
{
    const QVector<md::Block> unsafe = md::parse(QStringLiteral("![x](javascript:alert(1))"));
    QCOMPARE(static_cast<int>(unsafe.size()), 1);
    QCOMPARE(static_cast<int>(unsafe.at(0).kind), static_cast<int>(md::BlockKind::Paragraph));
    QCOMPARE(static_cast<int>(unsafe.at(0).spans.size()), 1);
    QCOMPARE(static_cast<int>(unsafe.at(0).spans.at(0).kind),
             static_cast<int>(md::InlineKind::Text));
    QCOMPARE(unsafe.at(0).spans.at(0).text, QStringLiteral("x"));
    QVERIFY(unsafe.at(0).spans.at(0).target.isEmpty());

    const QVector<md::Block> safe =
        md::parse(QStringLiteral("![x](https://img.example/p.png)"));
    QCOMPARE(static_cast<int>(safe.at(0).spans.size()), 1);
    QCOMPARE(static_cast<int>(safe.at(0).spans.at(0).kind),
             static_cast<int>(md::InlineKind::Image));
    QCOMPARE(safe.at(0).spans.at(0).target, QStringLiteral("https://img.example/p.png"));
}

void MarkdownTest::fencedCodeKeepsRawHtml()
{
    const QVector<md::Block> blocks = md::parse(QStringLiteral("```\n<b>x</b>\n```\n"));
    QCOMPARE(static_cast<int>(blocks.size()), 1);
    QCOMPARE(static_cast<int>(blocks.at(0).kind), static_cast<int>(md::BlockKind::Code));
    QCOMPARE(blocks.at(0).lines, QStringList({ QStringLiteral("<b>x</b>") }));
}

QTEST_MAIN(MarkdownTest)

#include "MarkdownTest.moc"
