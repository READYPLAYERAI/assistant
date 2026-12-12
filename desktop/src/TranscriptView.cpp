#include "TranscriptView.h"

#include "TimeFormat.h"

#include <KColorScheme>

#include <QFont>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QJsonDocument>
#include <QJsonValue>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlockFormat>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextOption>

namespace {
constexpr int kToolLineMaxChars = 100;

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
    setCursorWidth(0);
    setOpenExternalLinks(true);
    setFrameShape(QFrame::NoFrame);
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    document()->setDocumentMargin(8);
    setObjectName(QStringLiteral("transcript"));
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard
                            | Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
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

    const QPalette pal = palette();
    m_normal = pal.color(QPalette::Active, QPalette::Text);
    m_dim = pal.color(QPalette::Active, QPalette::PlaceholderText);
    if (!m_dim.isValid())
        m_dim = pal.color(QPalette::Disabled, QPalette::Text);
    m_active = pal.color(QPalette::Active, QPalette::Link);
    m_link = pal.color(QPalette::Active, QPalette::Link);
    m_negative = KColorScheme(QPalette::Active, KColorScheme::View)
                     .foreground(KColorScheme::NegativeText).color();

    m_bodyFormat = QTextCharFormat();
    m_bodyFormat.setForeground(m_normal);
    m_bodyFormat.setFontWeight(QFont::Normal);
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

QString TranscriptView::toolActionLabel(const QJsonObject &call)
{
    const QJsonObject function = call.value(QStringLiteral("function")).toObject();
    const QString name = function.value(QStringLiteral("name")).toString();
    const QString raw = function.value(QStringLiteral("arguments")).toString();
    const QJsonObject arguments = QJsonDocument::fromJson(raw.toUtf8()).object();

    if (name == QStringLiteral("web_search")) {
        const QString query = arguments.value(QStringLiteral("query")).toString().simplified();
        return QStringLiteral("searching for \"%1\"").arg(query);
    }
    if (name == QStringLiteral("fetch_page")) {
        const QString url = arguments.value(QStringLiteral("url")).toString().simplified();
        return QStringLiteral("reading %1").arg(url);
    }

    QString value;
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        if (it.value().isString() && !it.value().toString().isEmpty()) {
            value = it.value().toString().simplified();
            break;
        }
    }
    if (value.isEmpty())
        return QStringLiteral("using %1").arg(name);
    return QStringLiteral("using %1 \"%2\"").arg(name, value);
}

void TranscriptView::rememberToolCalls(const QString &toolCallsJson)
{
    const QJsonArray calls = parseToolCalls(toolCallsJson);
    for (const QJsonValue &value : calls) {
        const QJsonObject call = value.toObject();
        const QString id = call.value(QStringLiteral("id")).toString();
        if (id.isEmpty())
            continue;
        m_toolCallLabels.insert(id, toolActionLabel(call));
    }
}

void TranscriptView::renderDimLine(const QDateTime &localTime, const QString &nick,
                                   const QString &body)
{
    renderDateIfNeeded(localTime);

    QTextCharFormat dimFormat;
    dimFormat.setForeground(m_dim);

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
        const QString label = toolActionLabel(call);
        const QString body = truncate(label, kToolLineMaxChars - 2) + QStringLiteral(" …");
        renderDimLine(local, QStringLiteral("tool"), body);
    }
}

void TranscriptView::renderToolResult(const MessageRecord &message)
{
    const QDateTime local = parseMessageTime(message.sentAt, message.createdAt);
    const QString label = m_toolCallLabels.value(message.toolCallId);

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
    nickFormat.setForeground(message.role == QStringLiteral("user") ? m_active : m_normal);

    QTextCharFormat bodyFormat;
    bodyFormat.setForeground(m_normal);
    bodyFormat.setFontWeight(QFont::Normal);

    QTextCursor c = beginBlock(m_messageFormat);
    c.setCharFormat(dimFormat);
    c.insertText(clock);
    c.insertText(QStringLiteral(" "));
    c.setCharFormat(nickFormat);
    c.insertText(nick);
    c.setCharFormat(dimFormat);
    c.insertText(QStringLiteral("\t"));
    c.insertText(QStringLiteral("| "));
    c.setCharFormat(bodyFormat);

    insertBody(c, message, bodyFormat);
    insertStatusSuffix(c, message, dimFormat);
    if (!toolCalls.isEmpty())
        renderPendingToolLines(message, toolCalls);
}

void TranscriptView::insertBody(QTextCursor &cursor, const MessageRecord &message,
                                const QTextCharFormat &bodyFormat)
{
    static const QRegularExpression urlRe(QStringLiteral("https?://[^\\s<>]+"));

    QTextCharFormat linkFormat = bodyFormat;
    linkFormat.setAnchor(true);
    linkFormat.setForeground(m_link);
    linkFormat.setFontUnderline(true);

    const QStringList lines = message.text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            cursor.insertBlock(m_continuationFormat);
            cursor.setCharFormat(bodyFormat);
        }

        const QString &line = lines.at(i);
        int pos = 0;
        QRegularExpressionMatchIterator it = urlRe.globalMatch(line);
        while (it.hasNext()) {
            const QRegularExpressionMatch match = it.next();
            const int start = match.capturedStart();
            if (start > pos)
                cursor.insertText(line.mid(pos, start - pos));

            const QString url = match.captured();
            linkFormat.setAnchorHref(url);
            cursor.setCharFormat(linkFormat);
            cursor.insertText(url);
            cursor.setCharFormat(bodyFormat);
            pos = match.capturedEnd();
        }
        if (pos < line.size())
            cursor.insertText(line.mid(pos));
    }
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
    document()->clear();
    m_hasContent = false;
    m_placeholderVisible = false;
    m_streaming = false;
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

    for (const MessageRecord &message : messages)
        renderMessage(message);

    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void TranscriptView::beginStreaming(const MessageRecord &message)
{
    if (m_placeholderVisible) {
        document()->clear();
        m_hasContent = false;
        m_lastDate = QDate();
        m_placeholderVisible = false;
    }

    prepare();

    MessageRecord copy = message;
    copy.status = QStringLiteral("complete");
    renderMessage(copy);

    QTextCursor c(document());
    c.movePosition(QTextCursor::End);
    QTextCharFormat f;
    f.setForeground(m_dim);
    c.setCharFormat(f);
    c.insertText(QStringLiteral("▍"));

    m_streamInsert = c;
    m_streamInsert.movePosition(QTextCursor::Left);
    m_streaming = true;

    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void TranscriptView::appendStreamingDelta(const QString &text)
{
    if (!m_streaming)
        return;

    const bool atBottom = verticalScrollBar()->value() >= verticalScrollBar()->maximum() - 4;

    const QStringList parts = text.split(QLatin1Char('\n'));
    for (int i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            m_streamInsert.insertBlock(m_continuationFormat);
            m_streamInsert.setCharFormat(m_bodyFormat);
        }
        m_streamInsert.setCharFormat(m_bodyFormat);
        m_streamInsert.insertText(parts.at(i));
    }

    if (atBottom)
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

bool TranscriptView::isStreaming() const
{
    return m_streaming;
}

void TranscriptView::appendMessage(const MessageRecord &message)
{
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
    document()->clear();
    m_hasContent = false;
    m_streaming = false;
    m_lastDate = QDate();
    m_toolCallLabels.clear();
    prepare();
    renderPlaceholder();
}
