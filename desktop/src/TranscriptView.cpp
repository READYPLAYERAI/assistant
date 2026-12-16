#include "TranscriptView.h"

#include "TimeFormat.h"
#include "ToolPresentation.h"

#include <KColorScheme>

#include <QFont>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QJsonDocument>
#include <QJsonValue>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextOption>

namespace {
constexpr int kToolLineMaxChars = 100;
constexpr int kMaxRenderedMessages = 120;
constexpr int kHeaderBlockProperty = QTextFormat::UserProperty + 1;

QString truncate(const QString &text, int budget)
{
    if (budget <= 0)
        return QString();
    if (budget == 1)
        return QStringLiteral("…");
    if (text.size() <= budget)
        return text;
    return text.left(budget - 1) + QStringLiteral("…");
}
} // namespace

TranscriptView::TranscriptView(QWidget *parent)
    : QTextBrowser(parent)
{
    setReadOnly(true);
    document()->setUndoRedoEnabled(false);
    m_flushTimer.setSingleShot(true);
    m_flushTimer.setInterval(33);
    connect(&m_flushTimer, &QTimer::timeout, this, &TranscriptView::flushStreaming);
    setCursorWidth(0);
    setOpenExternalLinks(true);
    setFrameShape(QFrame::NoFrame);
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    document()->setDocumentMargin(8);
    setObjectName(QStringLiteral("transcript"));
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard
                            | Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    connect(verticalScrollBar(), &QScrollBar::rangeChanged, this,
            [this](int, int) { updateHeaderTabStops(); });
}

void TranscriptView::prepare()
{
    const QFontMetricsF fm(font());

    QFont nickFont = font();
    nickFont.setBold(true);

    m_timeWidth = fm.horizontalAdvance(QStringLiteral("00:00"));
    m_nickWidth = QFontMetricsF(nickFont).horizontalAdvance(QStringLiteral("MMMMMMMMMMMM"));
    m_bodyX = m_timeWidth + fm.horizontalAdvance(QLatin1Char(' ')) + m_nickWidth;
    const qreal sepWidth = fm.horizontalAdvance(QStringLiteral("| "));
    m_contX = m_bodyX + sepWidth;

    QTextOption::Tab tab;
    tab.position = m_bodyX;
    tab.type = QTextOption::LeftTab;
    QList<QTextOption::Tab> tabs;
    tabs.append(tab);

    m_messageFormat = QTextBlockFormat();
    m_messageFormat.setTabPositions(tabs);
    m_messageFormat.setLeftMargin(m_contX);
    m_messageFormat.setTextIndent(-m_contX);
    m_messageFormat.setTopMargin(2);
    m_messageFormat.setBottomMargin(2);

    m_continuationFormat = QTextBlockFormat();
    m_continuationFormat.setLeftMargin(m_contX);
    m_continuationFormat.setTextIndent(0);
    m_continuationFormat.setTopMargin(0);
    m_continuationFormat.setBottomMargin(0);

    m_headerFormat = QTextBlockFormat();
    m_headerFormat.setLeftMargin(0);
    m_headerFormat.setTextIndent(0);
    m_headerFormat.setTopMargin(16);
    m_headerFormat.setBottomMargin(0);
    m_headerFormat.setProperty(kHeaderBlockProperty, true);
    updateHeaderTabStops();

    const QPalette pal = palette();
    m_normal = pal.color(QPalette::Active, QPalette::Text);
    m_dim = pal.color(QPalette::Active, QPalette::PlaceholderText);
    if (!m_dim.isValid())
        m_dim = pal.color(QPalette::Disabled, QPalette::Text);
    m_active = pal.color(QPalette::Active, QPalette::Link);
    m_link = pal.color(QPalette::Active, QPalette::Link);
    m_negative = KColorScheme(QPalette::Active, KColorScheme::View)
                     .foreground(KColorScheme::NegativeText).color();
    m_assistantNick = KColorScheme(QPalette::Active, KColorScheme::View)
                          .foreground(KColorScheme::NeutralText).color();
    if (!m_assistantNick.isValid())
        m_assistantNick = m_normal;

    m_bodyFormat = QTextCharFormat();
    m_bodyFormat.setForeground(m_normal);
    m_bodyFormat.setFontWeight(QFont::Normal);

    m_theme.contX = 0;
    m_theme.base = font();

    m_theme.bold = font();
    m_theme.bold.setBold(true);
    m_theme.italic = font();
    m_theme.italic.setItalic(true);
    m_theme.boldItalic = font();
    m_theme.boldItalic.setBold(true);
    m_theme.boldItalic.setItalic(true);

    m_theme.mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (m_theme.base.pointSizeF() > 0)
        m_theme.mono.setPointSizeF(m_theme.base.pointSizeF());

    m_theme.normal = m_normal;
    m_theme.dim = m_dim;
    m_theme.link = m_link;
    m_theme.negative = m_negative;

    QColor codeBackground = pal.color(QPalette::Active, QPalette::AlternateBase);
    if (!codeBackground.isValid())
        codeBackground = pal.color(QPalette::Active, QPalette::Base);
    m_theme.codeBackground = codeBackground;
    m_theme.ruleColor = m_dim;
}

void TranscriptView::updateHeaderTabStops()
{
    QTextOption::Tab tab;
    tab.position = qMax<qreal>(0.0, viewport()->width() - 2 * document()->documentMargin());
    tab.type = QTextOption::RightTab;
    QList<QTextOption::Tab> tabs;
    tabs.append(tab);

    m_headerFormat.setTabPositions(tabs);

    for (QTextBlock block = document()->begin(); block.isValid(); block = block.next()) {
        const QTextBlockFormat format = block.blockFormat();
        if (!format.property(kHeaderBlockProperty).toBool())
            continue;
        if (format.tabPositions() == tabs)
            continue;
        QTextBlockFormat updated = format;
        updated.setTabPositions(tabs);
        QTextCursor cursor(block);
        cursor.setBlockFormat(updated);
    }
}

void TranscriptView::resizeEvent(QResizeEvent *event)
{
    QTextBrowser::resizeEvent(event);
    updateHeaderTabStops();
}

QTextCursor TranscriptView::beginBlock(const QTextBlockFormat &format)
{
    QTextCursor c(document());
    c.movePosition(QTextCursor::End);
    if (!m_hasContent) {
        c.setBlockFormat(format);
        c.movePosition(QTextCursor::Start);
    } else {
        c.insertBlock(format);
    }
    m_hasContent = true;
    return c;
}

void TranscriptView::renderPlaceholder()
{
    QTextBlockFormat fmt;
    fmt.setAlignment(Qt::AlignCenter);
    fmt.setTopMargin(32);

    QTextCursor c = beginBlock(fmt);
    QTextCharFormat f;
    f.setForeground(m_dim);
    c.setCharFormat(f);
    c.insertText(tr("Conversation will appear here."));
    m_placeholderVisible = true;
}

void TranscriptView::renderDateIfNeeded(const QDateTime &localTime)
{
    if (!localTime.isValid())
        return;

    const QDate date = localTime.date();
    if (date == m_lastDate)
        return;

    QTextBlockFormat dateFmt;
    dateFmt.setAlignment(Qt::AlignCenter);
    dateFmt.setTopMargin(14);
    dateFmt.setBottomMargin(6);

    QTextCursor c = beginBlock(dateFmt);
    QTextCharFormat f;
    f.setForeground(m_dim);
    c.setCharFormat(f);
    c.insertText(QStringLiteral("──── %1 ────").arg(formatDateHeading(date)));
    m_lastDate = date;
}

QJsonArray TranscriptView::parseToolCalls(const QString &json)
{
    if (json.isEmpty())
        return QJsonArray();
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    return doc.isArray() ? doc.array() : QJsonArray();
}

void TranscriptView::rememberToolCalls(const QString &toolCallsJson)
{
    const QJsonArray calls = parseToolCalls(toolCallsJson);
    for (const QJsonValue &value : calls) {
        const QJsonObject call = value.toObject();
        const QString id = call.value(QStringLiteral("id")).toString();
        if (id.isEmpty())
            continue;
        m_toolCallLabels.insert(id, toolpres::actionLabel(call));
    }
}

void TranscriptView::renderDimLine(const QDateTime &localTime, const QString &nick,
                                   const QString &body)
{
    renderDimLine(localTime, nick, body, m_dim);
}

void TranscriptView::renderDimLine(const QDateTime &localTime, const QString &nick,
                                   const QString &body, const QColor &color)
{
    renderDateIfNeeded(localTime);

    QTextCharFormat dimFormat;
    dimFormat.setForeground(color);

    QFont nickFont = font();
    nickFont.setBold(true);
    const QString elided = QFontMetrics(nickFont).elidedText(
        nick, Qt::ElideRight, qMax(1, qRound(m_nickWidth) - 2));

    QTextCursor c = beginBlock(m_messageFormat);
    c.setCharFormat(dimFormat);
    c.insertText(formatClockTime(localTime));
    c.insertText(QStringLiteral(" "));
    c.insertText(elided);
    c.insertText(QStringLiteral("\t"));
    c.insertText(QStringLiteral("| "));
    c.insertText(body);
}

void TranscriptView::renderPendingToolLines(const MessageRecord &message, const QJsonArray &calls)
{
    const QDateTime local = parseMessageTime(message.sentAt, message.createdAt);

    for (const QJsonValue &value : calls) {
        const QJsonObject call = value.toObject();
        const QString id = call.value(QStringLiteral("id")).toString();
        if (m_resolvedToolCalls.contains(id))
            continue;
        const QString label = toolpres::actionLabel(call);
        const QString body = truncate(label, kToolLineMaxChars - 2) + QStringLiteral(" …");
        renderDimLine(local, QStringLiteral("tool"), body);
    }
}

void TranscriptView::renderToolResult(const MessageRecord &message)
{
    const QDateTime local = parseMessageTime(message.sentAt, message.createdAt);
    const QString label = m_toolCallLabels.value(message.toolCallId);

    if (message.status == QStringLiteral("denied")) {
        const QString suffix = QStringLiteral(" → denied by you");
        QString body = label.isEmpty()
            ? QStringLiteral("tool")
            : truncate(label, kToolLineMaxChars - suffix.size());
        body = QStringLiteral("⚠ ") + body + suffix;
        renderDimLine(local, QStringLiteral("tool"), body, m_negative);
        return;
    }

    QString summary;
    if (message.status == QStringLiteral("error")) {
        QString firstLine = message.text.section(QLatin1Char('\n'), 0, 0).simplified();
        if (firstLine.size() > 60)
            firstLine = firstLine.left(60) + QStringLiteral("…");
        summary = QStringLiteral("error: ") + firstLine;
    } else {
        const int count = message.text.count(QStringLiteral("--- Result "));
        summary = count > 0 ? QStringLiteral("%1 results").arg(count)
                            : QStringLiteral("ok (%1 chars)").arg(message.text.size());
    }

    const QString suffix = QStringLiteral(" → ") + summary;
    QString body = label.isEmpty() ? QStringLiteral("tool")
                                   : truncate(label, kToolLineMaxChars - suffix.size());
    body += suffix;
    renderDimLine(local, QStringLiteral("tool"), body);
}

void TranscriptView::renderMessage(const MessageRecord &message)
{
    if (message.role == QStringLiteral("tool")) {
        renderToolResult(message);
        return;
    }
    if (message.role != QStringLiteral("user")
        && message.role != QStringLiteral("assistant"))
        return;

    const QJsonArray toolCalls = parseToolCalls(message.toolCalls);
    if (message.role == QStringLiteral("assistant") && message.text.trimmed().isEmpty()
        && !toolCalls.isEmpty()) {
        renderPendingToolLines(message, toolCalls);
        return;
    }

    const QDateTime local = parseMessageTime(message.sentAt, message.createdAt);
    const QString clock = formatClockTime(local);

    renderDateIfNeeded(local);

    QString nick;
    if (message.role == QStringLiteral("user")) {
        nick = QStringLiteral("you");
    } else {
        nick = message.model.trimmed();
        if (nick.startsWith(QLatin1Char('~')))
            nick.remove(0, 1);
        const int slash = nick.lastIndexOf(QLatin1Char('/'));
        if (slash >= 0)
            nick = nick.mid(slash + 1);
        if (nick.isEmpty())
            nick = QStringLiteral("assistant");
    }
    QFont nickFont = font();
    nickFont.setBold(true);
    nick = QFontMetrics(nickFont).elidedText(nick, Qt::ElideRight,
                                             qMax(1, qRound(m_nickWidth) - 2));

    QTextCharFormat dimFormat;
    dimFormat.setForeground(m_dim);

    QTextCharFormat nickFormat;
    nickFormat.setFontWeight(QFont::Bold);
    nickFormat.setForeground(message.role == QStringLiteral("user") ? m_active : m_assistantNick);

    QTextCursor c = beginBlock(m_headerFormat);
    c.setCharFormat(nickFormat);
    c.insertText(nick);
    c.setCharFormat(dimFormat);
    c.insertText(QStringLiteral("\t"));
    c.insertText(clock);

    insertMarkdownBody(c, message);
    insertStatusSuffix(c, message, dimFormat);
    if (!toolCalls.isEmpty())
        renderPendingToolLines(message, toolCalls);
}

void TranscriptView::insertMarkdownBody(QTextCursor &cursor, const MessageRecord &message)
{
    const QVector<md::Block> blocks = md::parse(message.text);
    md::render(cursor, blocks, m_theme, false);
}

void TranscriptView::insertStatusSuffix(QTextCursor &cursor, const MessageRecord &message,
                                        const QTextCharFormat &dimFormat)
{
    if (message.status == QStringLiteral("stopped")) {
        QTextCharFormat f = dimFormat;
        f.setFontItalic(true);
        cursor.setCharFormat(f);
        cursor.insertText(QStringLiteral(" (stopped)"));
    } else if (message.status == QStringLiteral("error")) {
        QTextCharFormat f;
        f.setForeground(m_negative);
        cursor.setCharFormat(f);
        if (message.error.isEmpty())
            cursor.insertText(QStringLiteral(" [error]"));
        else
            cursor.insertText(QStringLiteral(" [error: %1]").arg(message.error));
    } else if (message.status == QStringLiteral("pending")
               || message.status == QStringLiteral("streaming")) {
        cursor.setCharFormat(dimFormat);
        cursor.insertText(QStringLiteral(" ▍"));
    }
}

void TranscriptView::setMessages(const QVector<MessageRecord> &messages)
{
    m_flushTimer.stop();
    document()->clear();
    m_hasContent = false;
    m_placeholderVisible = false;
    m_streaming = false;
    m_streamSource.clear();
    m_committedOffset = 0;
    m_scanOffset = 0;
    m_boundary = 0;
    m_fenceOpen = false;
    m_fenceChar = QChar();
    m_haveNonBlank = false;
    m_lastNonBlank = QString();
    m_caretInserted = false;
    m_committedDocPos = 0;
    m_lastDate = QDate();
    m_toolCallLabels.clear();
    m_resolvedToolCalls.clear();
    prepare();

    if (messages.isEmpty()) {
        renderPlaceholder();
        return;
    }

    for (const MessageRecord &message : messages) {
        if (message.role == QStringLiteral("assistant"))
            rememberToolCalls(message.toolCalls);
        else if (message.role == QStringLiteral("tool") && !message.toolCallId.isEmpty())
            m_resolvedToolCalls.insert(message.toolCallId);
    }

    for (int i = qMax(0, messages.size() - kMaxRenderedMessages); i < messages.size(); ++i)
        renderMessage(messages.at(i));

    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void TranscriptView::beginStreaming(const MessageRecord &message)
{
    m_flushTimer.stop();
    m_streaming = false;
    m_streamSource.clear();
    m_committedOffset = 0;
    m_scanOffset = 0;
    m_boundary = 0;
    m_fenceOpen = false;
    m_fenceChar = QChar();
    m_haveNonBlank = false;
    m_lastNonBlank = QString();
    m_caretInserted = false;
    m_committedDocPos = 0;

    if (m_placeholderVisible) {
        document()->clear();
        m_hasContent = false;
        m_lastDate = QDate();
        m_placeholderVisible = false;
    }

    prepare();

    m_streaming = true;
    m_streamSource = message.text;

    MessageRecord copy = message;
    copy.text.clear();
    copy.status = QStringLiteral("complete");
    renderMessage(copy);

    m_bodyStartPos = document()->characterCount() - 1;
    m_committedDocPos = m_bodyStartPos;

    appendCaret();

    if (!m_streamSource.isEmpty())
        flushStreaming();

    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void TranscriptView::appendStreamingDelta(const QString &text)
{
    if (!m_streaming)
        return;
    m_streamSource += text;
    scheduleStreamingFlush();
}

void TranscriptView::scheduleStreamingFlush()
{
    if (!m_flushTimer.isActive())
        m_flushTimer.start();
}

void TranscriptView::removeCaret()
{
    if (!m_caretInserted)
        return;

    QTextCursor cursor(document());
    const int last = document()->characterCount() - 1;
    if (last < 1)
        return;
    cursor.setPosition(last - 1);
    cursor.setPosition(last, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    m_caretInserted = false;

    if (m_committedDocPos > document()->characterCount() - 1)
        m_committedDocPos = document()->characterCount() - 1;
}

void TranscriptView::appendCaret()
{
    if (m_caretInserted)
        return;

    QTextCursor cursor(document());
    cursor.movePosition(QTextCursor::End);
    QTextCharFormat f;
    f.setForeground(m_dim);
    cursor.setCharFormat(f);
    cursor.insertText(QStringLiteral("▍"));
    m_streamInsert = cursor;
    m_streamInsert.movePosition(QTextCursor::Left);
    m_caretInserted = true;
}

void TranscriptView::scrollToBottomIfAtBottom(bool wasAtBottom)
{
    if (wasAtBottom)
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

// Incremental boundary scan: only the newline-terminated lines that arrived since
// m_scanOffset are analysed, with all fence/blank/last-non-blank state kept in members.
// Already-scanned text must never be re-read.
int TranscriptView::findSafeBoundary(const QString &source)
{
    const int size = source.size();
    int lineStart = m_scanOffset;
    for (int i = m_scanOffset; i < size; ++i) {
        if (source.at(i) != QLatin1Char('\n'))
            continue;

        const QString line = source.mid(lineStart, i - lineStart);
        const QString trimmed = line.trimmed();

        QChar marker;
        if (trimmed.startsWith(QStringLiteral("```")))
            marker = QLatin1Char('`');
        else if (trimmed.startsWith(QStringLiteral("~~~")))
            marker = QLatin1Char('~');

        if (!marker.isNull()) {
            if (!m_fenceOpen) {
                m_fenceOpen = true;
                m_fenceChar = marker;
            } else if (marker == m_fenceChar) {
                m_fenceOpen = false;
            }
        }

        if (trimmed.isEmpty()) {
            if (!m_fenceOpen && m_haveNonBlank) {
                bool reject = m_lastNonBlank.startsWith(QLatin1Char('|'));
                if (!reject && m_lastNonBlank.size() >= 3) {
                    reject = true;
                    for (const QChar ch : m_lastNonBlank) {
                        if (ch != QLatin1Char('-') && ch != QLatin1Char('*')
                            && ch != QLatin1Char('_')) {
                            reject = false;
                            break;
                        }
                    }
                }
                if (!reject)
                    m_boundary = qMax(m_boundary, qMin(i + 1, size));
            }
        } else if (!m_fenceOpen) {
            m_lastNonBlank = trimmed;
            m_haveNonBlank = true;
        }

        lineStart = i + 1;
    }

    m_scanOffset = lineStart;
    return m_boundary;
}

void TranscriptView::flushStreaming()
{
    if (!m_streaming || m_flushing)
        return;
    m_flushing = true;

    const bool wasAtBottom = verticalScrollBar()->value() >= verticalScrollBar()->maximum() - 4;
    removeCaret();

    const int boundary = findSafeBoundary(m_streamSource);

    if (boundary > m_committedOffset) {
        // 1. Drop the previously rendered (still mutable) tail.
        QTextCursor kill(document());
        kill.setPosition(m_committedDocPos);
        kill.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        kill.removeSelectedText();

        // 2. Render the newly immutable slice in its place.
        QTextCursor cursor(document());
        cursor.setPosition(m_committedDocPos);      // == end of the committed region
        const QVector<md::Block> committed =
            md::parse(m_streamSource.mid(m_committedOffset, boundary - m_committedOffset));
        md::render(cursor, committed, m_theme, false);
        m_committedOffset = boundary;

        // 3. Remember where the next, still-mutable tail starts.
        QTextCursor endCursor(document());
        endCursor.movePosition(QTextCursor::End);
        m_committedDocPos = endCursor.position();
    }

    // 4. Re-render the tail: everything after the committed offset.
    {
        QTextCursor kill(document());
        kill.setPosition(m_committedDocPos);
        kill.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        kill.removeSelectedText();

        QTextCursor cursor(document());
        cursor.setPosition(m_committedDocPos);
        md::render(cursor, md::parse(m_streamSource.mid(m_committedOffset)), m_theme,
                   false);
    }

    appendCaret();
    m_flushing = false;
    scrollToBottomIfAtBottom(wasAtBottom);

    m_flushTimer.stop();
}

void TranscriptView::finalizeStreaming()
{
    if (!m_streaming)
        return;
    m_flushTimer.stop();
    // commit everything that is left
    removeCaret();
    QTextCursor kill(document());
    kill.setPosition(m_committedDocPos);
    kill.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
    kill.removeSelectedText();
    QTextCursor cursor(document());
    cursor.setPosition(m_committedDocPos);
    md::render(cursor, md::parse(m_streamSource.mid(m_committedOffset)), m_theme, false);
    m_committedOffset = m_streamSource.size();
    m_committedDocPos = document()->characterCount() - 1;
    m_streaming = false;
    m_streamSource.clear();
    m_committedOffset = 0;
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

bool TranscriptView::isStreaming() const
{
    return m_streaming;
}

void TranscriptView::appendMessage(const MessageRecord &message)
{
    if (m_streaming)
        removeCaret();
    m_flushTimer.stop();
    m_streaming = false;
    m_streamSource.clear();
    m_committedOffset = 0;
    m_caretInserted = false;
    m_committedDocPos = 0;

    if (m_placeholderVisible) {
        document()->clear();
        m_hasContent = false;
        m_lastDate = QDate();
        m_placeholderVisible = false;
    }

    prepare();
    if (message.role == QStringLiteral("assistant"))
        rememberToolCalls(message.toolCalls);
    if (message.role == QStringLiteral("tool") && !message.toolCallId.isEmpty())
        m_resolvedToolCalls.insert(message.toolCallId);
    renderMessage(message);
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void TranscriptView::clearAll()
{
    m_flushTimer.stop();
    document()->clear();
    m_hasContent = false;
    m_streaming = false;
    m_streamSource.clear();
    m_committedOffset = 0;
    m_scanOffset = 0;
    m_boundary = 0;
    m_fenceOpen = false;
    m_fenceChar = QChar();
    m_haveNonBlank = false;
    m_lastNonBlank = QString();
    m_caretInserted = false;
    m_committedDocPos = 0;
    m_lastDate = QDate();
    m_toolCallLabels.clear();
    prepare();
    renderPlaceholder();
}
