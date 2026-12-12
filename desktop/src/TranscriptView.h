#pragma once

#include "ChatStore.h"

#include <QDate>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTextBrowser>

class TranscriptView : public QTextBrowser {
    Q_OBJECT
public:
    explicit TranscriptView(QWidget *parent = nullptr);
    void setMessages(const QVector<MessageRecord> &messages);
    void appendMessage(const MessageRecord &message);
    void beginStreaming(const MessageRecord &message);
    void appendStreamingDelta(const QString &text);
    bool isStreaming() const;
    void clearAll();

private:
    void prepare();
    QTextCursor beginBlock(const QTextBlockFormat &format);
    void renderPlaceholder();
    void renderDateIfNeeded(const QDateTime &localTime);
    void renderMessage(const MessageRecord &message);
    void insertBody(QTextCursor &cursor, const MessageRecord &message,
                    const QTextCharFormat &bodyFormat);
    void insertStatusSuffix(QTextCursor &cursor, const MessageRecord &message,
                            const QTextCharFormat &dimFormat);
    void renderDimLine(const QDateTime &localTime, const QString &nick, const QString &body);
    void renderPendingToolLines(const MessageRecord &message, const QJsonArray &calls);
    void renderToolResult(const MessageRecord &message);
    void rememberToolCalls(const QString &toolCallsJson);
    static QJsonArray parseToolCalls(const QString &json);
    static QString toolActionLabel(const QJsonObject &call);

    bool m_hasContent = false;
    bool m_placeholderVisible = false;
    bool m_streaming = false;
    QDate m_lastDate;
    QHash<QString, QString> m_toolCallLabels; // tool_call_id -> human-readable action label
    QSet<QString> m_resolvedToolCalls;        // tool_call_ids that already have a result row
    QTextCursor m_streamInsert;        // positioned immediately before the caret character

    qreal m_timeWidth = 0;
    qreal m_nickWidth = 0;
    qreal m_bodyX = 0;
    qreal m_contX = 0;

    QTextBlockFormat m_messageFormat;
    QTextBlockFormat m_continuationFormat;

    QColor m_dim;
    QColor m_normal;
    QTextCharFormat m_bodyFormat;
    QColor m_active;
    QColor m_link;
    QColor m_negative;
};
