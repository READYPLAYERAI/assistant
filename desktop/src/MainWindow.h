#pragma once

#include "ChatStore.h"
#include "Tool.h"
#include "ToolPolicy.h"

#include <KXmlGuiWindow>

#include <QJsonArray>
#include <QStringList>
#include <QTimer>

class BrowserEngine;
class KagiSearchProvider;
class QAction;
class QCheckBox;
class QCloseEvent;
class QEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPoint;
class QPushButton;
class QSplitter;
class QToolButton;
class QWidget;
class TranscriptView;
class ToolRunner;
class OpenRouterClient;
class ApprovalBar;

class MainWindow : public KXmlGuiWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

    // Submits each prompt in a fresh thread, serially, after the previous turn ends.
    void startAutomation(const QStringList &prompts, int delayMs = 1200);

signals:
    void turnFinished();

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void sendMessage();
    void stopStreaming();
    void onSendStopClicked();
    void onStreamStarted();
    void onContentDelta(const QString &text);
    void onStreamFinished(const QString &fullText);
    void flushStreamWrite();
    void onStreamFailed(const QString &errorMessage);
    void onToolCallsReady(const QString &assistantText, const QJsonArray &toolCalls);
    void onToolFinished(const QString &callId, const QString &name, const ToolResult &result);
    void onToolBatchFinished();
    void onApprovalRequired(const ApprovalRequest &request);
    void onApprovalDecided(ApprovalKind kind);
    void newChat();
    void onThreadSelected();
    void reloadThreadList();
    void onShowArchivedToggled();
    void showThreadContextMenu(const QPoint &pos);
    void archiveThread(const QString &threadId, bool archived);
    void deleteThread(const QString &threadId);
    void configure();
    void showAbout();
    void showFindBar();
    void hideFindBar();
    void findNextMatch();
    void findPreviousMatch();

private:
    void setupActions();
    void findMatch(bool backward);
    void updateWindowTitle();
    void updateModelLabel();
    void setBusy(bool busy);
    void loadThread(const QString &threadId);
    void renderTranscript();
    void renderEmptyState();
    void refreshActiveThreadModel();
    QString autoTitle(const QString &text) const;
    void cancelStreamIfTarget(const QString &threadId);
    void continueTurn();
    void finishTurn();
    void runNextAutomationPrompt();
    QJsonArray buildTurnMessages(const QString &threadId) const;
    void ensureTools();
    void refreshTools();
    BrowserEngine *browserEngine();
    KagiSearchProvider *searchProvider();
    void finalizeAssistantMessage(const QString &text, const QString &status,
                                  const QString &error = {});

    QLabel *m_modelLabel = nullptr;
    QSplitter *m_splitter = nullptr;
    QAction *m_newChatAction = nullptr;
    QString m_currentModel;

    TranscriptView *m_transcript = nullptr;
    QPlainTextEdit *m_input = nullptr;
    QToolButton *m_sendStopButton = nullptr;

    QWidget *m_findBar = nullptr;
    QLineEdit *m_findEdit = nullptr;
    QToolButton *m_findPrevButton = nullptr;
    QToolButton *m_findNextButton = nullptr;
    QToolButton *m_findCloseButton = nullptr;

    ChatStore m_store;
    QListWidget *m_threadList = nullptr;
    QAction *m_showArchivedAction = nullptr;

    QString m_activeThreadId;
    QString m_streamThreadId;
    QString m_streamMessageId;
    QString m_streamBuffer;
    QTimer *m_streamWriteTimer = nullptr;
    bool m_storeOpen = false;

    OpenRouterClient *m_client = nullptr;
    bool m_assistantStreaming = false;
    bool m_stopRequested = false;

    BrowserEngine *m_browser = nullptr;
    KagiSearchProvider *m_searchProvider = nullptr;
    ToolRunner *m_tools = nullptr;
    bool m_toolsReady = false;

    QString m_turnModel;
    int m_toolRound = 0;
    bool m_toolCancelled = false;
    ApprovalBar *m_approvalBar = nullptr;
    ApprovalRequest m_pendingApproval;
    bool m_pendingApprovalValid = false;

    QStringList m_autoPrompts;
    int m_autoIndex = 0;
    int m_autoDelayMs = 1200;
    bool m_autoActive = false;
};
