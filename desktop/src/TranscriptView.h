#pragma once

#include "ChatStore.h"
#include "MarkdownEmitter.h"

#include <QDate>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTextBrowser>
#include <QTimer>

class TranscriptView : public QTextBrowser {
    Q_OBJECT
public:
    explicit TranscriptView(QWidget *parent = nullptr);
    void setMessages(const QVector<MessageRecord> &messages);
    void appendMessage(const MessageRecord &message);
    void beginStreaming(const MessageRecord &message);
    void appendStreamingDelta(const QString &text);
    void finalizeStreaming();
    bool isStreaming() const;
    void clearAll();

private:
    friend class TranscriptStreamTest;
    void prepare();
    void updateHeaderTabStops();
    void resizeEvent(QResizeEvent *event) override;
    QTextCursor beginBlock(const QTextBlockFormat &format);
    void renderPlaceholder();
    void renderDateIfNeeded(const QDateTime &localTime);
    void renderMessage(const MessageRecord &message);
    void insertMarkdownBody(QTextCursor &cursor, const MessageRecord &message);
    void insertStatusSuffix(QTextCursor &cursor, const MessageRecord &message,
                            const QTextCharFormat &dimFormat);
    void renderDimLine(const QDateTime &localTime, const QString &nick, const QString &body);
    void renderDimLine(const QDateTime &localTime, const QString &nick, const QString &body,
                       const QColor &color);
    void renderPendingToolLines(const MessageRecord &message, const QJsonArray &calls);
    void renderToolResult(const MessageRecord &message);
    void rememberToolCalls(const QString &toolCallsJson);
    static QJsonArray parseToolCalls(const QString &json);
    void scheduleStreamingFlush();
    void flushStreaming();
    int findSafeBoundary(const QString &source);
    void removeCaret();
    void appendCaret();
    void scrollToBottomIfAtBottom(bool wasAtBottom);

    bool m_hasContent = false;
    bool m_placeholderVisible = false;
    bool m_streaming = false;
    QDate m_lastDate;
    QHash<QString, QString> m_toolCallLabels; // tool_call_id -> human-readable action label
    QSet<QString> m_resolvedToolCalls;        // tool_call_ids that already have a result row
    QTextCursor m_streamInsert;        // positioned immediately before the caret character
    QString m_streamSource;     // full raw markdown received so far
    int m_committedOffset = 0;  // chars of m_streamSource already rendered immutably
    int m_bodyStartPos = 0;     // document position at the end of the header block where the body starts
    int m_committedDocPos = 0;  // document position where the uncommitted tail starts
    bool m_flushing = false;    // re-entrancy guard
    bool m_caretInserted = false;
    int m_scanOffset = 0;        // source offset up to which lines have been analysed
    int m_boundary = 0;          // last accepted safe boundary offset
    bool m_fenceOpen = false;
    QChar m_fenceChar;
    bool m_haveNonBlank = false;
    QString m_lastNonBlank;      // last non-blank line outside a fence, trimmed
    QTimer m_flushTimer;

    qreal m_timeWidth = 0;
    qreal m_nickWidth = 0;
    qreal m_bodyX = 0;
    qreal m_contX = 0;

    QTextBlockFormat m_messageFormat;
    QTextBlockFormat m_headerFormat;
    QTextBlockFormat m_continuationFormat;

    QColor m_dim;
    QColor m_normal;
    QTextCharFormat m_bodyFormat;
    md::Theme m_theme;
    QColor m_active;
    QColor m_assistantNick;
    QColor m_link;
    QColor m_negative;
};
