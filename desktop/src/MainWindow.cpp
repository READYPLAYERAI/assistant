#include "MainWindow.h"

#include "ApprovalBar.h"
#include "ConfigureDialog.h"
#include "OpenRouterClient.h"
#include "Settings.h"
#include "ThreadItemDelegate.h"
#include "TranscriptView.h"

#include "BrowserEngine.h"
#include "CalculatorTool.h"
#include "ClipboardReadTool.h"
#include "ColorConvertTool.h"
#include "CsvQueryTool.h"
#include "CurrencyTool.h"
#include "DictionaryTool.h"
#include "DiffTool.h"
#include "EnvVarTool.h"
#include "FetchPageTool.h"
#include "FileStatTool.h"
#include "GitInfoTool.h"
#include "GlobTool.h"
#include "GrepTool.h"
#include "HashFileTool.h"
#include "JsonQueryTool.h"
#include "KagiLoginDialog.h"
#include "KagiSearchProvider.h"
#include "ListDirTool.h"
#include "NetDiagTool.h"
#include "ReadFileTool.h"
#include "RegexTool.h"
#include "SemverCompareTool.h"
#include "SqliteQueryTool.h"
#include "SunTimesTool.h"
#include "SysInfoTool.h"
#include "TextCodecTool.h"
#include "TextStatsTool.h"
#include "TimeTool.h"
#include "TokenCountTool.h"
#include "TomlQueryTool.h"
#include "ToolRunner.h"
#include "UnitConvertTool.h"
#include "UrlParseTool.h"
#include "WeatherTool.h"
#include "WebSearchTool.h"
#include "WhichTool.h"
#include "WikiSummaryTool.h"
#include "XmlQueryTool.h"
#include "YamlQueryTool.h"

#include <KAboutApplicationDialog>
#include <KAboutData>
#include <KActionCollection>
#include <KConfigGroup>
#include <KSharedConfig>
#include <KStandardAction>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSize>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTextCursor>
#include <QTextDocument>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdio>
#include <memory>

namespace {
// Tool-round cap disabled: the model decides when to stop researching.
// Re-introduce a limit here once a sensible value has been established in practice.
// constexpr int kMaxToolRounds = 5;

ApprovalMode approvalModeFromString(const QString &mode)
{
    if (mode == QStringLiteral("strict"))
        return ApprovalMode::Strict;
    if (mode == QStringLiteral("off"))
        return ApprovalMode::Off;
    return ApprovalMode::Smart;
}
}

void MainWindow::setupActions()
{
    m_newChatAction = KStandardAction::openNew(this, &MainWindow::newChat, actionCollection());
    m_newChatAction->setText(tr("New chat"));
    m_newChatAction->setIcon(QIcon::fromTheme(QStringLiteral("document-new")));

    KStandardAction::quit(this, &MainWindow::close, actionCollection());

    QAction *prefs = KStandardAction::preferences(this, &MainWindow::configure, actionCollection());
    prefs->setText(tr("Configure assistant…"));
    prefs->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));

    KStandardAction::aboutApp(this, &MainWindow::showAbout, actionCollection());

    KStandardAction::copy(actionCollection());
    KStandardAction::find(this, &MainWindow::showFindBar, actionCollection());
    KStandardAction::findNext(this, &MainWindow::findNextMatch, actionCollection());
    KStandardAction::findPrev(this, &MainWindow::findPreviousMatch, actionCollection());

    m_showArchivedAction = new QAction(tr("Show Archived Chats"), this);
    m_showArchivedAction->setCheckable(true);
    connect(m_showArchivedAction, &QAction::toggled, this, &MainWindow::onShowArchivedToggled);
    actionCollection()->addAction(QStringLiteral("show_archived"), m_showArchivedAction);

    auto *focusAct = new QAction(tr("Focus Message Input"), this);
    focusAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
    connect(focusAct, &QAction::triggered, this, [this] { m_input->setFocus(); });
    actionCollection()->addAction(QStringLiteral("focus_input"), focusAct);
}

void MainWindow::configure()
{
    Settings &s = Settings::instance();
    ConfigureDialog dlg(this, s.apiKey(),
                        m_currentModel.isEmpty() ? s.model() : m_currentModel,
                        s.rememberKey(), browserEngine(), searchProvider(),
                        s.approvalMode(), s.askClipboard(), s.alwaysAllowed());
    if (dlg.exec() != QDialog::Accepted)
        return;
    s.setApiKey(dlg.apiKey());
    s.setModel(dlg.model());
    s.setRememberKey(dlg.rememberKey());
    s.setSearchEnabled(dlg.searchEnabled());
    s.setSearchProvider(dlg.searchProvider());
    s.setSearchNumResults(dlg.searchNumResults());
    s.setSearchFetchContent(dlg.searchFetchContent());
    s.setFsToolsEnabled(dlg.fsToolsEnabled());
    s.setApprovalMode(dlg.approvalMode());
    s.setAskClipboard(dlg.askClipboard());
    s.setAlwaysAllowed(dlg.alwaysAllowed());
    s.save();
    m_currentModel = dlg.model().trimmed();
    if (m_storeOpen && !m_activeThreadId.isEmpty())
        m_store.setThreadModel(m_activeThreadId, m_currentModel);
    updateModelLabel();
    refreshTools();
    m_toolsReady = true;
}

void MainWindow::showAbout()
{
    KAboutApplicationDialog dlg(KAboutData::applicationData(), this);
    dlg.exec();
}

void MainWindow::showFindBar()
{
    m_findBar->show();
    m_findEdit->setFocus();
    m_findEdit->selectAll();
}

void MainWindow::hideFindBar()
{
    m_findBar->hide();
    m_transcript->setFocus();
}

void MainWindow::findNextMatch()
{
    findMatch(false);
}

void MainWindow::findPreviousMatch()
{
    findMatch(true);
}

void MainWindow::findMatch(bool backward)
{
    if (!m_findBar->isVisible())
        showFindBar();
    const QString needle = m_findEdit->text();
    if (needle.isEmpty())
        return;

    QTextDocument::FindFlags flags;
    if (backward)
        flags |= QTextDocument::FindBackward;

    QTextCursor start = m_transcript->textCursor();
    if (start.hasSelection()) {
        start.setPosition(backward ? start.selectionStart() : start.selectionEnd());
    } else {
        start.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
    }

    QTextCursor found = m_transcript->document()->find(needle, start, flags);
    if (found.isNull()) {
        QTextCursor wrap(m_transcript->document());
        wrap.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
        found = m_transcript->document()->find(needle, wrap, flags);
    }

    if (!found.isNull()) {
        m_transcript->setTextCursor(found);
        m_transcript->ensureCursorVisible();
    } else {
        statusBar()->showMessage(tr("No matches for “%1”").arg(needle), 3000);
    }
}

MainWindow::MainWindow(QWidget *parent)
    : KXmlGuiWindow(parent)
{
    setupActions();

    setWindowTitle(tr("assistant"));
    resize(900, 700);

    m_modelLabel = new QLabel(this);
    m_currentModel = Settings::instance().model();

    m_splitter = new QSplitter(Qt::Horizontal, this);

    // Left pane: thread sidebar
    auto *leftPane = new QWidget;
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(8, 8, 4, 8);
    leftLayout->setSpacing(8);

    m_threadList = new QListWidget(leftPane);
    m_threadList->setObjectName(QStringLiteral("threadList"));
    m_threadList->setItemDelegate(new ThreadItemDelegate(m_threadList));
    m_threadList->setUniformItemSizes(true);
    m_threadList->setMouseTracking(true);
    m_threadList->setSpacing(0);
    m_threadList->setAlternatingRowColors(false);

    leftLayout->addWidget(m_threadList, 1);

    leftPane->setMinimumWidth(180);
    leftPane->setMaximumWidth(320);

    // Right pane: transcript, input
    auto *rightPane = new QWidget;
    auto *rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(4, 8, 8, 8);
    rightLayout->setSpacing(8);

    // Transcript
    m_transcript = new TranscriptView(rightPane);
    rightLayout->addWidget(m_transcript, 1);

    // Find bar (hidden until requested)
    m_findBar = new QWidget(rightPane);
    auto *findLayout = new QHBoxLayout(m_findBar);
    findLayout->setContentsMargins(0, 0, 0, 0);
    findLayout->setSpacing(4);

    m_findEdit = new QLineEdit(m_findBar);
    m_findEdit->setPlaceholderText(tr("Find in conversation"));
    m_findEdit->setClearButtonEnabled(true);

    m_findPrevButton = new QToolButton(m_findBar);
    m_findPrevButton->setIcon(QIcon::fromTheme(QStringLiteral("go-up")));
    m_findPrevButton->setToolTip(tr("Previous match (Shift+Enter)"));
    m_findPrevButton->setAutoRaise(true);

    m_findNextButton = new QToolButton(m_findBar);
    m_findNextButton->setIcon(QIcon::fromTheme(QStringLiteral("go-down")));
    m_findNextButton->setToolTip(tr("Next match (Enter)"));
    m_findNextButton->setAutoRaise(true);

    m_findCloseButton = new QToolButton(m_findBar);
    m_findCloseButton->setIcon(QIcon::fromTheme(QStringLiteral("window-close")));
    m_findCloseButton->setToolTip(tr("Close find bar (Esc)"));
    m_findCloseButton->setAutoRaise(true);

    findLayout->addWidget(m_findEdit, 1);
    findLayout->addWidget(m_findPrevButton);
    findLayout->addWidget(m_findNextButton);
    findLayout->addWidget(m_findCloseButton);
    m_findBar->hide();
    rightLayout->addWidget(m_findBar);

    m_approvalBar = new ApprovalBar(rightPane);
    m_approvalBar->setObjectName(QStringLiteral("approvalBarView"));
    rightLayout->addWidget(m_approvalBar);

    // Input row
    auto *inputLayout = new QHBoxLayout;
    m_input = new QPlainTextEdit(rightPane);
    m_input->setObjectName(QStringLiteral("input"));
    m_input->setPlaceholderText(tr("Message… (Enter to send, Shift+Enter for newline)"));

    m_sendStopButton = new QToolButton(rightPane);
    m_sendStopButton->setObjectName(QStringLiteral("sendStopButton"));
    m_sendStopButton->setIcon(QIcon::fromTheme(QStringLiteral("document-send")));
    m_sendStopButton->setToolTip(tr("Send (Enter)"));
    m_sendStopButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_sendStopButton->setIconSize(QSize(22, 22));

    m_input->setFixedHeight(m_sendStopButton->sizeHint().height());

    inputLayout->addWidget(m_input, 1);
    inputLayout->addWidget(m_sendStopButton, 0);
    rightLayout->addLayout(inputLayout);

    m_splitter->addWidget(leftPane);
    m_splitter->addWidget(rightPane);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({240, 660});
    m_splitter->setChildrenCollapsible(false);

    setCentralWidget(m_splitter);

    statusBar()->showMessage(tr("Ready"));

    m_client = new OpenRouterClient(this);
    connect(m_client, &OpenRouterClient::streamStarted, this, &MainWindow::onStreamStarted);
    connect(m_client, &OpenRouterClient::contentDelta, this, &MainWindow::onContentDelta);
    connect(m_client, &OpenRouterClient::streamFinished, this, &MainWindow::onStreamFinished);
    connect(m_client, &OpenRouterClient::streamFailed, this, &MainWindow::onStreamFailed);

    m_streamWriteTimer = new QTimer(this);
    m_streamWriteTimer->setSingleShot(true);
    m_streamWriteTimer->setInterval(500);
    connect(m_streamWriteTimer, &QTimer::timeout, this, &MainWindow::flushStreamWrite);

    m_tools = new ToolRunner(this);
    connect(m_tools, &ToolRunner::toolFinished, this, &MainWindow::onToolFinished);
    connect(m_tools, &ToolRunner::batchFinished, this, &MainWindow::onToolBatchFinished);
    connect(m_client, &OpenRouterClient::toolCallsReady, this, &MainWindow::onToolCallsReady);

    connect(m_tools, &ToolRunner::approvalRequired, this, &MainWindow::onApprovalRequired);
    connect(m_approvalBar, &ApprovalBar::decided, this, &MainWindow::onApprovalDecided);
    connect(m_approvalBar, &ApprovalBar::dismissed, this,
            [this] { onApprovalDecided(ApprovalKind::Deny); });

    connect(m_sendStopButton, &QToolButton::clicked, this, &MainWindow::onSendStopClicked);

    connect(m_findEdit, &QLineEdit::returnPressed, this, &MainWindow::findNextMatch);
    connect(m_findPrevButton, &QToolButton::clicked, this, &MainWindow::findPreviousMatch);
    connect(m_findNextButton, &QToolButton::clicked, this, &MainWindow::findNextMatch);
    connect(m_findCloseButton, &QToolButton::clicked, this, &MainWindow::hideFindBar);

    auto *esc = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(esc, &QShortcut::activated, this, [this] {
        if (m_approvalBar && m_approvalBar->isShowing()) {
            onApprovalDecided(ApprovalKind::Deny);
        } else if (m_findBar->isVisible()) {
            hideFindBar();
        } else if (m_assistantStreaming) {
            stopStreaming();
        }
    });

    connect(m_threadList, &QListWidget::currentRowChanged, this, &MainWindow::onThreadSelected);
    m_threadList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_threadList, &QListWidget::customContextMenuRequested,
            this, &MainWindow::showThreadContextMenu);

    m_input->installEventFilter(this);
    m_findEdit->installEventFilter(this);

    const QString dbPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                           + QStringLiteral("/assistant.db");
    QString storeError;
    m_storeOpen = m_store.open(dbPath, &storeError);
    if (!m_storeOpen) {
        statusBar()->showMessage(tr("Cannot open chat database: %1").arg(storeError), 15000);
        m_sendStopButton->setEnabled(false);
    } else {
        // cleanup abandoned empty threads (unarchived, no messages)
        const QVector<ThreadRecord> threads = m_store.listThreads(false);
        for (const ThreadRecord &t : threads) {
            if (t.messageCount == 0)
                m_store.deleteThread(t.id);
        }
        reloadThreadList();
        // select most recent remaining unarchived thread
        const QVector<ThreadRecord> remaining = m_store.listThreads(false);
        if (!remaining.isEmpty()) {
            loadThread(remaining.first().id);
            reloadThreadList();
        } else {
            renderEmptyState();
        }
    }

    setHelpMenuEnabled(false);
    setupGUI(Keys | StatusBar | Save | Create, QStringLiteral(":/resources/assistantui.rc"));
    statusBar()->showMessage(tr("Ready"));
    statusBar()->addPermanentWidget(m_modelLabel);
    updateModelLabel();

    KConfigGroup cfg(KSharedConfig::openConfig(), QStringLiteral("MainWindow"));
    const QByteArray state = cfg.readEntry("SplitterState", QByteArray());
    if (!state.isEmpty())
        m_splitter->restoreState(state);
}

void MainWindow::newChat()
{
    if (!m_storeOpen)
        return;

    const QString model = Settings::instance().model();

    const QString id = m_store.createThread(model);
    if (id.isEmpty()) {
        statusBar()->showMessage(tr("Cannot create chat: %1").arg(m_store.lastError()), 10000);
        return;
    }

    m_activeThreadId = id;
    reloadThreadList();
    loadThread(id);
    m_input->setFocus();
}

void MainWindow::startAutomation(const QStringList &prompts, int delayMs)
{
    if (prompts.isEmpty())
        return;

    m_autoPrompts = prompts;
    m_autoIndex = 0;
    m_autoDelayMs = qMax(0, delayMs);
    m_autoActive = true;

    std::fprintf(stdout, "[auto] queued %d prompt(s)\n", static_cast<int>(prompts.size()));
    std::fflush(stdout);

    connect(this, &MainWindow::turnFinished, this, [this]() {
        if (!m_autoActive)
            return;
        QTimer::singleShot(m_autoDelayMs, this, &MainWindow::runNextAutomationPrompt);
    });

    QTimer::singleShot(m_autoDelayMs, this, &MainWindow::runNextAutomationPrompt);
}

void MainWindow::runNextAutomationPrompt()
{
    if (m_autoIndex >= m_autoPrompts.size()) {
        std::fprintf(stdout, "[auto] all prompts submitted\n");
        std::fflush(stdout);
        m_autoActive = false;
        return;
    }

    newChat();

    const QString prompt = m_autoPrompts.at(m_autoIndex);
    QString preview = prompt;
    preview.replace(QLatin1Char('\n'), QLatin1Char(' '));
    if (preview.size() > 60)
        preview = preview.left(60);
    std::fprintf(stdout, "[auto] thread %d/%d: %s\n",
                 m_autoIndex + 1, static_cast<int>(m_autoPrompts.size()),
                 preview.toUtf8().constData());
    std::fflush(stdout);

    m_input->setPlainText(prompt);
    sendMessage();

    if (!m_assistantStreaming) {
        std::fprintf(stderr, "[auto] send failed, stopping\n");
        std::fflush(stderr);
        m_autoActive = false;
        return;
    }

    ++m_autoIndex;
}

void MainWindow::onThreadSelected()
{
    QListWidgetItem *item = m_threadList->currentItem();
    if (!item)
        return;
    const QString id = item->data(Qt::UserRole).toString();
    if (id.isEmpty() || id == m_activeThreadId)
        return;
    loadThread(id);
}

void MainWindow::reloadThreadList()
{
    const QString selectedId = m_activeThreadId;

    QSignalBlocker blocker(m_threadList);
    m_threadList->clear();

    const QVector<ThreadRecord> threads = m_store.listThreads(m_showArchivedAction->isChecked());
    int selectedRow = -1;
    for (int i = 0; i < threads.size(); ++i) {
        const ThreadRecord &t = threads.at(i);
        auto *item = new QListWidgetItem(m_threadList);
        item->setText(t.title.isEmpty() ? tr("New chat") : t.title);
        item->setData(Qt::UserRole, t.id);
        item->setData(ThreadItemRoles::Preview, t.preview);
        item->setData(ThreadItemRoles::LastMessageAt, t.lastMessageAt);
        item->setToolTip(t.lastMessageAt);
        if (t.id == selectedId)
            selectedRow = i;
    }

    if (selectedRow >= 0)
        m_threadList->setCurrentRow(selectedRow);
    else
        m_threadList->clearSelection();
    updateWindowTitle();
}

void MainWindow::onShowArchivedToggled()
{
    reloadThreadList();
}

void MainWindow::showThreadContextMenu(const QPoint &pos)
{
    QListWidgetItem *item = m_threadList->itemAt(pos);
    if (!item)
        return;

    const QString id = item->data(Qt::UserRole).toString();
    const std::optional<ThreadRecord> t = m_store.thread(id);
    if (!t)
        return;

    QMenu menu(this);
    QAction *archiveAction = menu.addAction(t->archived ? tr("Unarchive") : tr("Archive"));
    archiveAction->setIcon(QIcon::fromTheme(t->archived
        ? QStringLiteral("archive-extract")
        : QStringLiteral("archive-insert")));
    QAction *deleteAction = menu.addAction(tr("Delete"));
    deleteAction->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));

    QAction *chosen = menu.exec(m_threadList->viewport()->mapToGlobal(pos));
    if (chosen == archiveAction)
        archiveThread(id, !t->archived);
    else if (chosen == deleteAction)
        deleteThread(id);
}

void MainWindow::archiveThread(const QString &threadId, bool archived)
{
    if (!m_storeOpen)
        return;

    if (archived)
        cancelStreamIfTarget(threadId);

    m_store.setThreadArchived(threadId, archived);

    if (archived && m_activeThreadId == threadId && !m_showArchivedAction->isChecked())
        renderEmptyState();

    reloadThreadList();
}

void MainWindow::deleteThread(const QString &threadId)
{
    if (!m_storeOpen)
        return;

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, tr("Delete chat"),
        tr("Delete this chat? This cannot be undone."),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    cancelStreamIfTarget(threadId);
    m_store.deleteThread(threadId);

    if (m_activeThreadId == threadId) {
        const QVector<ThreadRecord> remaining =
            m_store.listThreads(m_showArchivedAction->isChecked());
        if (!remaining.isEmpty())
            loadThread(remaining.first().id);
        else
            renderEmptyState();
    }

    reloadThreadList();
}

void MainWindow::loadThread(const QString &threadId)
{
    m_activeThreadId = threadId;
    if (m_tools)
        m_tools->setThreadId(threadId);
    renderTranscript();
    refreshActiveThreadModel();
    updateWindowTitle();
}

void MainWindow::renderTranscript()
{
    QVector<MessageRecord> messages = m_store.messages(m_activeThreadId);
    std::optional<MessageRecord> streaming;
    if (m_streamThreadId == m_activeThreadId && !m_streamMessageId.isEmpty()
        && !messages.isEmpty() && messages.last().id == m_streamMessageId) {
        streaming = messages.takeLast();
    }
    m_transcript->setMessages(messages);
    if (streaming)
        m_transcript->beginStreaming(*streaming);
}

void MainWindow::renderEmptyState()
{
    m_activeThreadId.clear();
    m_transcript->clearAll();
    updateWindowTitle();
}

void MainWindow::refreshActiveThreadModel()
{
    const std::optional<ThreadRecord> t = m_store.thread(m_activeThreadId);
    if (t && !t->model.isEmpty())
        m_currentModel = t->model;
    else
        m_currentModel = Settings::instance().model();
    updateModelLabel();
}

void MainWindow::updateWindowTitle()
{
    if (m_activeThreadId.isEmpty()) {
        setWindowTitle(tr("assistant"));
        return;
    }
    const std::optional<ThreadRecord> t = m_store.thread(m_activeThreadId);
    if (!t || t->title.isEmpty()) {
        setWindowTitle(tr("assistant"));
        return;
    }
    setWindowTitle(tr("%1 — assistant").arg(t->title));
}

void MainWindow::updateModelLabel()
{
    m_modelLabel->setText(m_currentModel);
    m_modelLabel->setToolTip(m_currentModel);
}

QString MainWindow::autoTitle(const QString &text) const
{
    QString t = text.simplified();
    if (t.size() > 60)
        t = t.left(60) + QStringLiteral("…");
    return t;
}

void MainWindow::cancelStreamIfTarget(const QString &threadId)
{
    if (threadId != m_streamThreadId)
        return;
    if (m_client && m_client->isStreaming()) {
        m_stopRequested = true;
        m_toolCancelled = true;
        m_client->cancel();
    }
    if (m_tools && m_tools->isRunning()) {
        m_toolCancelled = true;
        m_tools->cancel();
    }
}

BrowserEngine *MainWindow::browserEngine()
{
    if (!m_browser)
        m_browser = new BrowserEngine(this);
    return m_browser;
}

KagiSearchProvider *MainWindow::searchProvider()
{
    if (!m_searchProvider) {
        m_searchProvider = new KagiSearchProvider(
            browserEngine(),
            [this](std::function<void(bool)> done) {
                KagiLoginDialog dialog(browserEngine(), this);
                dialog.exec();
                done(dialog.signedIn());
            },
            this);
    }
    return m_searchProvider;
}

void MainWindow::refreshTools()
{
    if (!m_tools)
        return;
    m_tools->clearTools();
    m_tools->addTool(std::make_unique<CalculatorTool>());
    m_tools->addTool(std::make_unique<UnitConvertTool>());
    m_tools->addTool(std::make_unique<CurrencyTool>());
    m_tools->addTool(std::make_unique<TimeTool>());
    m_tools->addTool(std::make_unique<WeatherTool>());
    m_tools->addTool(std::make_unique<ClipboardReadTool>());
    m_tools->addTool(std::make_unique<DictionaryTool>());
    m_tools->addTool(std::make_unique<WikiSummaryTool>());
    m_tools->addTool(std::make_unique<DiffTool>());
    m_tools->addTool(std::make_unique<NetDiagTool>());
    m_tools->addTool(std::make_unique<RegexTool>());
    m_tools->addTool(std::make_unique<SysInfoTool>());
    m_tools->addTool(std::make_unique<TextCodecTool>());
    m_tools->addTool(std::make_unique<UrlParseTool>());
    m_tools->addTool(std::make_unique<ColorConvertTool>());
    m_tools->addTool(std::make_unique<SemverCompareTool>());
    m_tools->addTool(std::make_unique<WhichTool>());
    m_tools->addTool(std::make_unique<EnvVarTool>());
    m_tools->addTool(std::make_unique<SunTimesTool>());
    if (Settings::instance().searchEnabled()) {
        KagiSearchProvider *provider = searchProvider();
        m_tools->addTool(std::make_unique<WebSearchTool>(provider));
        m_tools->addTool(std::make_unique<FetchPageTool>(provider));
    }
    if (Settings::instance().fsToolsEnabled()) {
        m_tools->addTool(std::make_unique<ListDirTool>());
        m_tools->addTool(std::make_unique<ReadFileTool>());
        m_tools->addTool(std::make_unique<GlobTool>());
        m_tools->addTool(std::make_unique<GrepTool>());
        m_tools->addTool(std::make_unique<FileStatTool>());
        m_tools->addTool(std::make_unique<HashFileTool>());
        m_tools->addTool(std::make_unique<SqliteQueryTool>());
        m_tools->addTool(std::make_unique<JsonQueryTool>());
        m_tools->addTool(std::make_unique<CsvQueryTool>());
        m_tools->addTool(std::make_unique<GitInfoTool>());
        m_tools->addTool(std::make_unique<XmlQueryTool>());
        m_tools->addTool(std::make_unique<TomlQueryTool>());
        m_tools->addTool(std::make_unique<YamlQueryTool>());
        m_tools->addTool(std::make_unique<TextStatsTool>());
        m_tools->addTool(std::make_unique<TokenCountTool>());
    }
    m_tools->setApprovalMode(approvalModeFromString(Settings::instance().approvalMode()));
    m_tools->setAskClipboard(Settings::instance().askClipboard());
    m_tools->approvals().loadAlways(Settings::instance().alwaysAllowed());
    m_toolsReady = true;
}

void MainWindow::ensureTools()
{
    if (!m_toolsReady)
        refreshTools();
}

void MainWindow::sendMessage()
{
    if (m_assistantStreaming)
        return;

    const QString key = Settings::instance().apiKey();
    const QString model = m_currentModel.isEmpty() ? Settings::instance().model() : m_currentModel;
    m_turnModel = model;
    const QString text = m_input->toPlainText().trimmed();
    if (key.isEmpty()) {
        statusBar()->showMessage(tr("Enter an OpenRouter API key"), 5000);
        configure();
        return;
    }
    if (model.isEmpty()) {
        statusBar()->showMessage(tr("Enter a model id"), 5000);
        configure();
        return;
    }
    if (text.isEmpty())
        return;

    if (!m_storeOpen) {
        statusBar()->showMessage(tr("Chat database is not available"), 5000);
        return;
    }

    if (m_activeThreadId.isEmpty()) {
        const QString id = m_store.createThread(model);
        if (id.isEmpty()) {
            statusBar()->showMessage(tr("Cannot create chat: %1").arg(m_store.lastError()), 10000);
            return;
        }
        m_activeThreadId = id;
        reloadThreadList();
    }

    m_store.setThreadModel(m_activeThreadId, model);

    m_input->clear();

    const QString userMessageId = m_store.createMessage(m_activeThreadId,
        QStringLiteral("user"), QStringLiteral("complete"), text, model);
    if (userMessageId.isEmpty()) {
        statusBar()->showMessage(tr("Cannot save message: %1").arg(m_store.lastError()), 10000);
        m_input->setPlainText(text);
        return;
    }

    const std::optional<MessageRecord> userRecord = m_store.message(userMessageId);
    if (userRecord)
        m_transcript->appendMessage(*userRecord);

    const std::optional<ThreadRecord> thread = m_store.thread(m_activeThreadId);
    if (thread && thread->title.isEmpty())
        m_store.renameThread(m_activeThreadId, autoTitle(text));

    m_streamThreadId = m_activeThreadId;
    m_streamBuffer.clear();
    m_streamMessageId = m_store.createMessage(m_activeThreadId, QStringLiteral("assistant"),
        QStringLiteral("pending"), QString(), model, userMessageId);
    if (m_streamMessageId.isEmpty()) {
        statusBar()->showMessage(tr("Cannot save message: %1").arg(m_store.lastError()), 10000);
        m_streamThreadId.clear();
        setBusy(false);
        return;
    }

    const std::optional<MessageRecord> assistantRecord = m_store.message(m_streamMessageId);
    if (assistantRecord)
        m_transcript->beginStreaming(*assistantRecord);

    m_stopRequested = false;
    setBusy(true);
    statusBar()->showMessage(tr("Contacting %1…").arg(model));

    reloadThreadList();
    ensureTools();
    m_tools->setThreadId(m_activeThreadId);
    m_tools->setApprovalMode(m_autoActive
        ? ApprovalMode::Off
        : approvalModeFromString(Settings::instance().approvalMode()));
    m_tools->setAskClipboard(m_autoActive ? false : Settings::instance().askClipboard());
    m_tools->approvals().beginTurn();
    m_toolRound = 0;
    m_toolCancelled = false;
    continueTurn();
}

void MainWindow::continueTurn()
{
    const QString key = Settings::instance().apiKey();
    if (key.isEmpty()) {
        onStreamFailed(tr("Enter an OpenRouter API key"));
        return;
    }

    ensureTools();
    m_client->sendChat(key, m_turnModel, buildTurnMessages(m_streamThreadId),
                       m_tools->definitions());
}

void MainWindow::finishTurn()
{
    if (m_pendingApprovalValid) {
        m_pendingApprovalValid = false;
        if (m_approvalBar)
            m_approvalBar->clear();
    }
    m_streamWriteTimer->stop();
    m_stopRequested = false;
    m_toolCancelled = false;
    m_toolRound = 0;
    m_streamThreadId.clear();
    m_streamMessageId.clear();
    m_streamBuffer.clear();
    setBusy(false);
    reloadThreadList();
    emit turnFinished();
}

QJsonArray MainWindow::buildTurnMessages(const QString &threadId) const
{
    QJsonArray messages;
    for (const MessageRecord &m : m_store.messages(threadId)) {
        if (m.role != QStringLiteral("system") && m.role != QStringLiteral("user")
            && m.role != QStringLiteral("assistant") && m.role != QStringLiteral("tool"))
            continue;

        const bool assistantWithTools =
            m.role == QStringLiteral("assistant") && !m.toolCalls.isEmpty();
        if (m.text.isEmpty() && !assistantWithTools && m.role != QStringLiteral("tool"))
            continue;

        QJsonObject o;
        o.insert(QStringLiteral("role"), m.role);
        o.insert(QStringLiteral("content"), m.text);

        if (assistantWithTools) {
            const QJsonDocument doc = QJsonDocument::fromJson(m.toolCalls.toUtf8());
            if (!doc.isArray())
                continue; // cannot replay a malformed tool call
            o.insert(QStringLiteral("tool_calls"), doc.array());
        }
        if (m.role == QStringLiteral("tool"))
            o.insert(QStringLiteral("tool_call_id"), m.toolCallId);

        messages.append(o);
    }
    return messages;
}

void MainWindow::finalizeAssistantMessage(const QString &text, const QString &status,
                                          const QString &error)
{
    if (m_streamMessageId.isEmpty())
        return;
    m_store.updateMessageText(m_streamMessageId, text);
    m_store.setMessageStatus(m_streamMessageId, status, error);
    if (!m_streamThreadId.isEmpty())
        m_store.touchThread(m_streamThreadId);
}

void MainWindow::stopStreaming()
{
    const bool clientStreaming = m_client && m_client->isStreaming();
    const bool toolsRunning = m_tools && m_tools->isRunning();
    if (!clientStreaming && !toolsRunning)
        return;

    m_stopRequested = true;
    m_toolCancelled = true;
    m_sendStopButton->setEnabled(false);

    if (m_pendingApprovalValid) {
        m_pendingApprovalValid = false;
        if (m_approvalBar)
            m_approvalBar->clear();
    }

    if (toolsRunning)
        m_tools->cancel();
    if (clientStreaming)
        m_client->cancel();
}

void MainWindow::onSendStopClicked()
{
    if (m_assistantStreaming)
        stopStreaming();
    else
        sendMessage();
}

void MainWindow::onStreamStarted()
{
    statusBar()->showMessage(tr("Streaming…"));
    if (m_storeOpen && !m_streamMessageId.isEmpty())
        m_store.setMessageStatus(m_streamMessageId, QStringLiteral("streaming"));
}

void MainWindow::onContentDelta(const QString &text)
{
    m_streamBuffer += text;

    if (m_streamThreadId == m_activeThreadId)
        m_transcript->appendStreamingDelta(text);

    if (m_storeOpen && !m_streamMessageId.isEmpty() && !m_streamWriteTimer->isActive())
        m_streamWriteTimer->start();
}

void MainWindow::onStreamFinished(const QString &fullText)
{
    const bool stopped = m_stopRequested;
    const QString finalText = fullText.trimmed().isEmpty() ? m_streamBuffer : fullText;
    m_streamWriteTimer->stop();

    if (m_storeOpen && !m_streamMessageId.isEmpty()) {
        if (!finalText.isEmpty())
            m_store.updateMessageText(m_streamMessageId, finalText);
        m_store.setMessageStatus(m_streamMessageId,
                                 stopped ? QStringLiteral("stopped")
                                         : QStringLiteral("complete"));
    }

    if (m_streamThreadId == m_activeThreadId) {
        if (!stopped && finalText == m_streamBuffer)
            m_transcript->finalizeStreaming();
        else
            m_transcript->setMessages(m_store.messages(m_streamThreadId));
    }

    m_stopRequested = false;
    m_streamThreadId.clear();
    m_streamMessageId.clear();
    m_streamBuffer.clear();

    setBusy(false);
    statusBar()->showMessage(stopped ? tr("Stopped") : tr("Ready"));
    reloadThreadList();
    emit turnFinished();
}

void MainWindow::flushStreamWrite()
{
    if (!m_storeOpen || m_streamMessageId.isEmpty() || m_streamBuffer.isEmpty())
        return;
    m_store.updateMessageText(m_streamMessageId, m_streamBuffer);
}

void MainWindow::onStreamFailed(const QString &message)
{
    m_streamWriteTimer->stop();
    const bool cancelled = (message == QStringLiteral("Cancelled"));

    if (m_storeOpen && !m_streamMessageId.isEmpty()) {
        if (!m_streamBuffer.isEmpty())
            m_store.updateMessageText(m_streamMessageId, m_streamBuffer);
        if (cancelled)
            m_store.setMessageStatus(m_streamMessageId, QStringLiteral("stopped"));
        else
            m_store.setMessageStatus(m_streamMessageId, QStringLiteral("error"), message);
    }

    if (m_streamThreadId == m_activeThreadId)
        m_transcript->setMessages(m_store.messages(m_activeThreadId));

    m_stopRequested = false;
    m_streamThreadId.clear();
    m_streamMessageId.clear();
    m_streamBuffer.clear();

    setBusy(false);
    if (cancelled)
        statusBar()->showMessage(tr("Stopped"));
    else
        statusBar()->showMessage(tr("Request failed: %1").arg(message), 10000);
    reloadThreadList();
    emit turnFinished();
}

void MainWindow::onToolCallsReady(const QString &assistantText, const QJsonArray &toolCalls)
{
    if (m_toolCancelled || m_stopRequested) {
        finalizeAssistantMessage(assistantText, QStringLiteral("stopped"));
        if (m_streamThreadId == m_activeThreadId)
            m_transcript->setMessages(m_store.messages(m_streamThreadId));
        finishTurn();
        statusBar()->showMessage(tr("Stopped"));
        return;
    }

    ++m_toolRound;
    // No tool-round cap: the model keeps going until it answers or the user stops it.
    // if (m_toolRound > kMaxToolRounds) {
    //     const QString note = assistantText.isEmpty()
    //         ? QStringLiteral("(tool call limit reached)")
    //         : assistantText + QStringLiteral("\n(tool call limit reached)");
    //     finalizeAssistantMessage(note, QStringLiteral("error"),
    //                              QStringLiteral("tool call limit reached"));
    //     if (m_streamThreadId == m_activeThreadId)
    //         m_transcript->setMessages(m_store.messages(m_streamThreadId));
    //     finishTurn();
    //     statusBar()->showMessage(tr("Tool call limit reached"), 10000);
    //     return;
    // }

    if (!m_streamMessageId.isEmpty()) {
        m_store.updateMessageText(m_streamMessageId, assistantText);
        m_store.setMessageToolCalls(
            m_streamMessageId,
            QString::fromUtf8(QJsonDocument(toolCalls).toJson(QJsonDocument::Compact)));
        m_store.setMessageStatus(m_streamMessageId, QStringLiteral("complete"));
        m_store.touchThread(m_streamThreadId);
    }

    if (m_streamThreadId == m_activeThreadId)
        m_transcript->setMessages(m_store.messages(m_streamThreadId));

    statusBar()->showMessage(tr("Running %1 tool(s)…").arg(toolCalls.size()));
    m_tools->execute(toolCalls);
}

void MainWindow::onApprovalRequired(const ApprovalRequest &request)
{
    if (!m_approvalBar)
        return;

    m_pendingApproval = request;
    m_pendingApprovalValid = true;
    m_approvalBar->showRequest(request, 1, request.remainingInBatch + 1);
    statusBar()->showMessage(tr("Waiting for approval…"));
    QApplication::alert(this);
}

void MainWindow::onApprovalDecided(ApprovalKind kind)
{
    if (!m_pendingApprovalValid || !m_tools)
        return;

    const ApprovalRequest request = m_pendingApproval;
    m_pendingApprovalValid = false;
    if (m_approvalBar)
        m_approvalBar->clear();
    statusBar()->showMessage(tr("Running tools…"));

    if (kind == ApprovalKind::AlwaysAllow) {
        Settings &settings = Settings::instance();
        QStringList keys = settings.alwaysAllowed();
        if (!keys.contains(request.grantKey)) {
            keys.append(request.grantKey);
            settings.setAlwaysAllowed(keys);
            settings.save();
        }
    }

    m_tools->resolveApproval(kind);
}

void MainWindow::onToolFinished(const QString &callId, const QString &name,
                                const ToolResult &result)
{
    Q_UNUSED(name);

    if (m_toolCancelled || m_stopRequested)
        return;

    const QString text = result.ok ? result.output : result.error;
    const QString status = result.denied ? QStringLiteral("denied")
        : result.ok                    ? QStringLiteral("complete")
                                       : QStringLiteral("error");
    const QString id = m_store.createMessage(
        m_streamThreadId, QStringLiteral("tool"), status,
        text.isEmpty() ? QStringLiteral("(no output)") : text,
        m_turnModel, m_streamMessageId, QString(), callId);

    if (!id.isEmpty() && !result.ok && !result.denied)
        m_store.setMessageStatus(id, QStringLiteral("error"), result.error);

    if (m_streamThreadId == m_activeThreadId)
        m_transcript->setMessages(m_store.messages(m_streamThreadId));
}

void MainWindow::onToolBatchFinished()
{
    if (m_toolCancelled || m_stopRequested) {
        finishTurn();
        statusBar()->showMessage(tr("Stopped"));
        return;
    }

    m_streamBuffer.clear();
    m_streamMessageId = m_store.createMessage(m_streamThreadId,
        QStringLiteral("assistant"), QStringLiteral("pending"), QString(),
        m_turnModel);
    if (m_streamMessageId.isEmpty()) {
        setBusy(false);
        statusBar()->showMessage(tr("Cannot save message: %1").arg(m_store.lastError()), 10000);
        finishTurn();
        return;
    }

    const std::optional<MessageRecord> record = m_store.message(m_streamMessageId);
    if (record && m_streamThreadId == m_activeThreadId)
        m_transcript->beginStreaming(*record);

    setBusy(true);
    statusBar()->showMessage(tr("Contacting %1…").arg(m_turnModel));
    continueTurn();
}

void MainWindow::setBusy(bool busy)
{
    m_assistantStreaming = busy;
    if (busy) {
        m_sendStopButton->setIcon(QIcon::fromTheme(QStringLiteral("process-stop")));
        m_sendStopButton->setToolTip(tr("Stop (Esc)"));
        m_sendStopButton->setEnabled(true);
    } else {
        m_sendStopButton->setIcon(QIcon::fromTheme(QStringLiteral("document-send")));
        m_sendStopButton->setToolTip(tr("Send (Enter)"));
        m_sendStopButton->setEnabled(m_storeOpen);
    }
    m_input->setEnabled(!busy);
    if (!busy)
        m_input->setFocus();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        const bool isEnter = keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter;
        if (isEnter && !(keyEvent->modifiers() & Qt::ShiftModifier)) {
            sendMessage();
            return true; // consume: no newline inserted
        }
    }
    if (watched == m_findEdit && event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        const bool isEnter = keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter;
        if (isEnter && (keyEvent->modifiers() & Qt::ShiftModifier)) {
            findPreviousMatch();
            return true; // consume Shift+Enter; plain Enter emits returnPressed
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_pendingApprovalValid) {
        m_pendingApprovalValid = false;
        if (m_approvalBar)
            m_approvalBar->clear();
    }
    Settings::instance().save();
    KConfigGroup cfg(KSharedConfig::openConfig(), QStringLiteral("MainWindow"));
    cfg.writeEntry("SplitterState", m_splitter->saveState());
    cfg.sync();
    if (m_client && m_client->isStreaming())
        m_client->cancel();
    if (m_tools && m_tools->isRunning())
        m_tools->cancel();
    KXmlGuiWindow::closeEvent(event);
}
