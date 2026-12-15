#include "FetchPageTool.h"
#include "SearchProvider.h"
#include "Tool.h"
#include "ToolRunner.h"
#include "WebSearchTool.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStringList>
#include <QTimer>
#include <QtTest>

#include <memory>
#include <utility>

class FakeProvider : public SearchProvider
{
    Q_OBJECT
public:
    FakeProvider()
        : SearchProvider(QStringLiteral("fake"), QStringLiteral("Fake"), false)
    {
    }

    bool isReady(QString *reason) const override
    {
        if (reason)
            reason->clear();
        return true;
    }

    void search(const QString &query, int maxResults, bool fetchContent,
                std::function<void(const SearchOutcome &)> done) override
    {
        Q_UNUSED(query);
        Q_UNUSED(maxResults);
        Q_UNUSED(fetchContent);
        ++searchCalls;
        if (neverCallBack)
            return;
        done(searchResult);
    }

    void fetchPage(const QString &url,
                   std::function<void(const QString &markdown, const QString &error)> done) override
    {
        Q_UNUSED(url);
        ++fetchCalls;
        if (neverCallBack)
            return;
        done(pageMarkdown, pageError);
    }

    void cancel() override { ++cancelCalls; }

    SearchOutcome searchResult;
    QString pageMarkdown;
    QString pageError;
    int searchCalls = 0;
    int fetchCalls = 0;
    int cancelCalls = 0;
    bool neverCallBack = false;
};

class ImmediateTool : public Tool
{
public:
    ImmediateTool(QString name, ToolResult result)
        : m_name(std::move(name))
        , m_result(std::move(result))
    {
    }

    QString name() const override { return m_name; }
    QString description() const override { return QStringLiteral("immediate tool"); }
    QJsonObject parameterSchema() const override
    {
        QJsonObject schema;
        schema.insert(QStringLiteral("type"), QStringLiteral("object"));
        schema.insert(QStringLiteral("properties"), QJsonObject());
        return schema;
    }
    int timeoutMs() const override { return 1000; }

    void run(const QJsonObject &arguments, std::function<void(const ToolResult &)> done) override
    {
        Q_UNUSED(arguments);
        done(m_result);
    }

    void cancel() override { ++cancelCalls; }

    int cancelCalls = 0;

private:
    QString m_name;
    ToolResult m_result;
};

class SilentTool : public Tool
{
public:
    QString name() const override { return QStringLiteral("silent"); }
    QString description() const override { return QStringLiteral("silent tool"); }
    QJsonObject parameterSchema() const override
    {
        QJsonObject schema;
        schema.insert(QStringLiteral("type"), QStringLiteral("object"));
        schema.insert(QStringLiteral("properties"), QJsonObject());
        return schema;
    }
    int timeoutMs() const override { return 50; }

    void run(const QJsonObject &arguments, std::function<void(const ToolResult &)> done) override
    {
        Q_UNUSED(arguments);
        m_done = std::move(done);
    }

    void cancel() override { cancelled = true; }

    bool cancelled = false;

private:
    std::function<void(const ToolResult &)> m_done;
};

class DelayedTool : public Tool
{
public:
    DelayedTool(QString name, int delayMs, bool concurrentSafe)
        : m_name(std::move(name)), m_delayMs(delayMs), m_safe(concurrentSafe) {}

    QString name() const override { return m_name; }
    QString description() const override { return QStringLiteral("delayed tool"); }
    QJsonObject parameterSchema() const override
    {
        QJsonObject schema;
        schema.insert(QStringLiteral("type"), QStringLiteral("object"));
        schema.insert(QStringLiteral("properties"), QJsonObject());
        return schema;
    }
    int timeoutMs() const override { return 5000; }
    bool isConcurrentSafe() const override { return m_safe; }

    void run(const QJsonObject &arguments, std::function<void(const ToolResult &)> done) override
    {
        Q_UNUSED(arguments);
        QTimer::singleShot(m_delayMs, [done]() { done(ToolResult{true, QStringLiteral("ok"), {}}); });
    }

    void cancel() override {}

private:
    QString m_name;
    int m_delayMs;
    bool m_safe;
};

class GateTool : public Tool
{
public:
    GateTool(QString name, ToolResult result, ToolRisk risk, int timeoutMs = 5000)
        : m_name(std::move(name)), m_result(std::move(result)), m_risk(risk), m_timeout(timeoutMs) {}

    QString name() const override { return m_name; }
    QString description() const override { return QStringLiteral("gated tool"); }
    QJsonObject parameterSchema() const override
    {
        QJsonObject schema;
        schema.insert(QStringLiteral("type"), QStringLiteral("object"));
        schema.insert(QStringLiteral("properties"), QJsonObject());
        return schema;
    }
    int timeoutMs() const override { return m_timeout; }
    ToolRisk riskLevel() const override { return m_risk; }

    void run(const QJsonObject &arguments, std::function<void(const ToolResult &)> done) override
    {
        Q_UNUSED(arguments);
        ++runs;
        done(m_result);
    }

    void cancel() override { ++cancelCalls; }

    int runs = 0;
    int cancelCalls = 0;

private:
    QString m_name;
    ToolResult m_result;
    ToolRisk m_risk;
    int m_timeout;
};

namespace {

QJsonObject makeRawToolCall(const QString &id, const QString &name, const QString &arguments)
{
    QJsonObject function;
    function.insert(QStringLiteral("name"), name);
    function.insert(QStringLiteral("arguments"), arguments);
    QJsonObject call;
    call.insert(QStringLiteral("id"), id);
    call.insert(QStringLiteral("type"), QStringLiteral("function"));
    call.insert(QStringLiteral("function"), function);
    return call;
}

QJsonObject makeToolCall(const QString &id, const QString &name, const QJsonObject &arguments)
{
    return makeRawToolCall(
        id, name, QString::fromUtf8(QJsonDocument(arguments).toJson(QJsonDocument::Compact)));
}

ToolResult resultAt(const QSignalSpy &spy, int index)
{
    return spy.at(index).at(2).value<ToolResult>();
}

} // namespace

class ToolRunnerTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void definitionsShape();
    void webSearchFormatsResults();
    void webSearchEmptyResults();
    void webSearchProviderError();
    void webSearchRejectsEmptyQuery();
    void fetchPageValidatesUrl();
    void malformedArguments();
    void unknownTool();
    void sequentialOrder();
    void timeout();
    void cancel();
    void parallelBatchOverlaps();
    void nonConcurrentSafeBatchIsSequential();
    void parallelBatchEmitsBatchFinishedOnce();

    void approvalGateBlocksUntilDecided();
    void approvalAllowOnceDoesNotPersist();
    void approvalAllowChatSkipsSecondPrompt();
    void approvalDeniedYieldsDeniedResultAndContinues();
    void approvalForcesSequentialBatch();
    void approvalTimeoutStartsAfterDecision();
    void cancelWhileAwaitingApprovalEmitsBatchFinishedOnce();
};

void ToolRunnerTest::initTestCase()
{
    qRegisterMetaType<ToolResult>("ToolResult");
    qRegisterMetaType<ApprovalRequest>("ApprovalRequest");
    qRegisterMetaType<ApprovalKind>("ApprovalKind");
}

void ToolRunnerTest::definitionsShape()
{
    FakeProvider provider;
    ToolRunner runner;
    runner.addTool(std::make_unique<WebSearchTool>(&provider));
    runner.addTool(std::make_unique<FetchPageTool>(&provider));

    const QJsonArray definitions = runner.definitions();
    QCOMPARE(definitions.size(), 2);
    for (const QJsonValue &value : definitions) {
        const QJsonObject entry = value.toObject();
        QCOMPARE(entry.value(QStringLiteral("type")).toString(), QStringLiteral("function"));
        const QJsonObject function = entry.value(QStringLiteral("function")).toObject();
        QVERIFY(!function.value(QStringLiteral("name")).toString().isEmpty());
        QVERIFY(!function.value(QStringLiteral("description")).toString().isEmpty());
        QCOMPARE(function.value(QStringLiteral("parameters")).toObject()
                     .value(QStringLiteral("type")).toString(),
                 QStringLiteral("object"));
    }
}

void ToolRunnerTest::webSearchFormatsResults()
{
    FakeProvider provider;
    SearchResult first;
    first.title = QStringLiteral("A");
    first.link = QStringLiteral("https://a");
    first.snippet = QStringLiteral("a snippet");
    SearchResult second;
    second.title = QStringLiteral("B");
    second.link = QStringLiteral("https://b");
    second.snippet = QStringLiteral("b snippet");
    second.content = QStringLiteral("Some page");
    provider.searchResult.results = {first, second};

    ToolRunner runner;
    runner.addTool(std::make_unique<WebSearchTool>(&provider));

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    QJsonObject arguments;
    arguments.insert(QStringLiteral("query"), QStringLiteral("kagi"));
    arguments.insert(QStringLiteral("num_results"), 2);
    runner.execute(QJsonArray{makeToolCall(QStringLiteral("c1"), QStringLiteral("web_search"), arguments)});

    QTRY_COMPARE(finishedSpy.count(), 1);
    const ToolResult result = resultAt(finishedSpy, 0);
    QVERIFY(result.ok);
    QVERIFY(result.output.startsWith(QStringLiteral(
        "--- Result 1 ---\nTitle: A\nLink: https://a\nSnippet: a snippet\n")));
    QVERIFY(result.output.contains(QStringLiteral("Content:\nSome page")));
    QVERIFY(result.output.contains(QStringLiteral("--- Result 2 ---")));
    QVERIFY(result.output.endsWith(QStringLiteral("\n")));
}

void ToolRunnerTest::webSearchEmptyResults()
{
    FakeProvider provider;
    ToolRunner runner;
    runner.addTool(std::make_unique<WebSearchTool>(&provider));

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    QJsonObject arguments;
    arguments.insert(QStringLiteral("query"), QStringLiteral("kagi"));
    runner.execute(QJsonArray{makeToolCall(QStringLiteral("c1"), QStringLiteral("web_search"), arguments)});

    QTRY_COMPARE(finishedSpy.count(), 1);
    const ToolResult result = resultAt(finishedSpy, 0);
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("No results found for: kagi"));
}

void ToolRunnerTest::webSearchProviderError()
{
    FakeProvider provider;
    provider.searchResult.error = QStringLiteral("Kagi requires sign-in");

    ToolRunner runner;
    runner.addTool(std::make_unique<WebSearchTool>(&provider));

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    QJsonObject arguments;
    arguments.insert(QStringLiteral("query"), QStringLiteral("kagi"));
    runner.execute(QJsonArray{makeToolCall(QStringLiteral("c1"), QStringLiteral("web_search"), arguments)});

    QTRY_COMPARE(finishedSpy.count(), 1);
    const ToolResult result = resultAt(finishedSpy, 0);
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("Kagi requires sign-in"));
}

void ToolRunnerTest::webSearchRejectsEmptyQuery()
{
    FakeProvider provider;
    ToolRunner runner;
    runner.addTool(std::make_unique<WebSearchTool>(&provider));

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    runner.execute(QJsonArray{
        makeToolCall(QStringLiteral("c1"), QStringLiteral("web_search"), QJsonObject())});

    QTRY_COMPARE(finishedSpy.count(), 1);
    const ToolResult result = resultAt(finishedSpy, 0);
    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("query")));
}

void ToolRunnerTest::fetchPageValidatesUrl()
{
    FakeProvider provider;
    provider.pageMarkdown = QStringLiteral("# Hello");

    {
        ToolRunner runner;
        runner.addTool(std::make_unique<FetchPageTool>(&provider));
        QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

        QJsonObject arguments;
        arguments.insert(QStringLiteral("url"), QStringLiteral("not a url"));
        runner.execute(QJsonArray{makeToolCall(QStringLiteral("c1"), QStringLiteral("fetch_page"), arguments)});

        QTRY_COMPARE(finishedSpy.count(), 1);
        QVERIFY(!resultAt(finishedSpy, 0).ok);
    }

    {
        ToolRunner runner;
        runner.addTool(std::make_unique<FetchPageTool>(&provider));
        QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

        QJsonObject arguments;
        arguments.insert(QStringLiteral("url"), QStringLiteral("https://example.com"));
        runner.execute(QJsonArray{makeToolCall(QStringLiteral("c1"), QStringLiteral("fetch_page"), arguments)});

        QTRY_COMPARE(finishedSpy.count(), 1);
        const ToolResult result = resultAt(finishedSpy, 0);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("# Hello"));
    }
}

void ToolRunnerTest::malformedArguments()
{
    FakeProvider provider;
    ToolRunner runner;
    runner.addTool(std::make_unique<WebSearchTool>(&provider));

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    runner.execute(QJsonArray{makeRawToolCall(
        QStringLiteral("c1"), QStringLiteral("web_search"), QStringLiteral("{not json"))});

    QTRY_COMPARE(finishedSpy.count(), 1);
    const ToolResult result = resultAt(finishedSpy, 0);
    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("Invalid arguments")));
}

void ToolRunnerTest::unknownTool()
{
    ToolRunner runner;

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    runner.execute(QJsonArray{makeRawToolCall(
        QStringLiteral("c1"), QStringLiteral("nope"), QStringLiteral("{}"))});

    QTRY_COMPARE(finishedSpy.count(), 1);
    const ToolResult result = resultAt(finishedSpy, 0);
    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("Unknown tool")));
}

void ToolRunnerTest::sequentialOrder()
{
    ToolRunner runner;
    runner.addTool(std::make_unique<ImmediateTool>(
        QStringLiteral("one"), ToolResult{true, QStringLiteral("first"), {}}));
    runner.addTool(std::make_unique<ImmediateTool>(
        QStringLiteral("two"), ToolResult{true, QStringLiteral("second"), {}}));

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);
    QSignalSpy batchSpy(&runner, &ToolRunner::batchFinished);

    QStringList order;
    connect(&runner, &ToolRunner::toolFinished, this,
            [&order](const QString &callId, const QString &, const ToolResult &) {
                order.append(QStringLiteral("tool:") + callId);
            });
    connect(&runner, &ToolRunner::batchFinished, this,
            [&order]() { order.append(QStringLiteral("batch")); });

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("one"), QStringLiteral("{}")),
        makeRawToolCall(QStringLiteral("c2"), QStringLiteral("two"), QStringLiteral("{}"))});

    QTRY_COMPARE(finishedSpy.count(), 2);
    QCOMPARE(batchSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toString(), QStringLiteral("c1"));
    QCOMPARE(finishedSpy.at(1).at(0).toString(), QStringLiteral("c2"));

    QTRY_VERIFY(order.size() == 3);
    QCOMPARE(order, QStringList({QStringLiteral("tool:c1"), QStringLiteral("tool:c2"),
                                 QStringLiteral("batch")}));
}

void ToolRunnerTest::timeout()
{
    ToolRunner runner;
    runner.addTool(std::make_unique<SilentTool>());

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);
    QSignalSpy batchSpy(&runner, &ToolRunner::batchFinished);

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("silent"), QStringLiteral("{}"))});

    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 5000);
    const ToolResult result = resultAt(finishedSpy, 0);
    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("timed out")));
    QCOMPARE(batchSpy.count(), 1);
}

void ToolRunnerTest::cancel()
{
    ToolRunner runner;
    SilentTool *silent = new SilentTool();
    runner.addTool(std::unique_ptr<Tool>(silent));

    QSignalSpy startedSpy(&runner, &ToolRunner::toolStarted);
    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);
    QSignalSpy batchSpy(&runner, &ToolRunner::batchFinished);

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("silent"), QStringLiteral("{}"))});

    QTRY_COMPARE(startedSpy.count(), 1);
    QVERIFY(runner.isRunning());

    runner.cancel();

    QCOMPARE(batchSpy.count(), 1);
    QVERIFY(silent->cancelled);

    const int finishedBefore = finishedSpy.count();
    QTest::qWait(100);
    QCOMPARE(finishedSpy.count(), finishedBefore);
}

void ToolRunnerTest::parallelBatchOverlaps()
{
    ToolRunner runner;
    runner.addTool(std::make_unique<DelayedTool>(QStringLiteral("slow1"), 300, true));
    runner.addTool(std::make_unique<DelayedTool>(QStringLiteral("slow2"), 300, true));

    QSignalSpy startedSpy(&runner, &ToolRunner::toolStarted);
    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);
    QSignalSpy batchSpy(&runner, &ToolRunner::batchFinished);

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("slow1"), QStringLiteral("{}")),
        makeRawToolCall(QStringLiteral("c2"), QStringLiteral("slow2"), QStringLiteral("{}"))});

    QTest::qWait(100);
    QCOMPARE(startedSpy.count(), 2);
    QCOMPARE(finishedSpy.count(), 0);

    QTRY_COMPARE(finishedSpy.count(), 2);
    QCOMPARE(batchSpy.count(), 1);
}

void ToolRunnerTest::nonConcurrentSafeBatchIsSequential()
{
    ToolRunner runner;
    runner.addTool(std::make_unique<DelayedTool>(QStringLiteral("slow1"), 300, false));
    runner.addTool(std::make_unique<DelayedTool>(QStringLiteral("slow2"), 300, false));

    QSignalSpy startedSpy(&runner, &ToolRunner::toolStarted);
    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);
    QSignalSpy batchSpy(&runner, &ToolRunner::batchFinished);

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("slow1"), QStringLiteral("{}")),
        makeRawToolCall(QStringLiteral("c2"), QStringLiteral("slow2"), QStringLiteral("{}"))});

    QTest::qWait(100);
    QCOMPARE(startedSpy.count(), 1);
    QCOMPARE(finishedSpy.count(), 0);

    QTRY_COMPARE(finishedSpy.count(), 2);
    QCOMPARE(finishedSpy.at(0).at(0).toString(), QStringLiteral("c1"));
    QCOMPARE(finishedSpy.at(1).at(0).toString(), QStringLiteral("c2"));
    QCOMPARE(batchSpy.count(), 1);
}

void ToolRunnerTest::parallelBatchEmitsBatchFinishedOnce()
{
    ToolRunner runner;
    runner.addTool(std::make_unique<DelayedTool>(QStringLiteral("slow1"), 10, true));

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);
    QSignalSpy batchSpy(&runner, &ToolRunner::batchFinished);

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("nope"), QStringLiteral("{}")),
        makeRawToolCall(QStringLiteral("c2"), QStringLiteral("slow1"), QStringLiteral("{}"))});

    QTRY_COMPARE(batchSpy.count(), 1);
    QTest::qWait(100);
    QCOMPARE(batchSpy.count(), 1);
    QTRY_COMPARE(finishedSpy.count(), 2);

    bool unknownFailed = false;
    for (int i = 0; i < finishedSpy.count(); ++i) {
        if (finishedSpy.at(i).at(0).toString() == QStringLiteral("c1"))
            unknownFailed = !resultAt(finishedSpy, i).ok;
    }
    QVERIFY(unknownFailed);
}

void ToolRunnerTest::approvalGateBlocksUntilDecided()
{
    ToolRunner runner;
    GateTool *gate = new GateTool(QStringLiteral("gated"), ToolResult{true, QStringLiteral("ok"), {}},
                                  ToolRisk::Privacy);
    runner.addTool(std::unique_ptr<Tool>(gate));

    QSignalSpy requestSpy(&runner, &ToolRunner::approvalRequired);
    QSignalSpy startedSpy(&runner, &ToolRunner::toolStarted);
    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);
    QSignalSpy batchSpy(&runner, &ToolRunner::batchFinished);

    runner.execute(QJsonArray{makeRawToolCall(QStringLiteral("c1"), QStringLiteral("gated"),
                                              QStringLiteral("{}"))});

    QTRY_COMPARE(requestSpy.count(), 1);
    QVERIFY(runner.isAwaitingApproval());
    QCOMPARE(startedSpy.count(), 0);
    QCOMPARE(gate->runs, 0);

    runner.resolveApproval(ApprovalKind::AllowOnce);

    QTRY_COMPARE(finishedSpy.count(), 1);
    QCOMPARE(startedSpy.count(), 1);
    QCOMPARE(gate->runs, 1);
    QVERIFY(resultAt(finishedSpy, 0).ok);
    QCOMPARE(batchSpy.count(), 1);
    QVERIFY(!runner.isAwaitingApproval());
}

void ToolRunnerTest::approvalAllowOnceDoesNotPersist()
{
    ToolRunner runner;
    GateTool *gate = new GateTool(QStringLiteral("gated"), ToolResult{true, QStringLiteral("ok"), {}},
                                  ToolRisk::Privacy);
    runner.addTool(std::unique_ptr<Tool>(gate));

    QSignalSpy requestSpy(&runner, &ToolRunner::approvalRequired);
    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    connect(&runner, &ToolRunner::approvalRequired, this,
            [&runner, &requestSpy](const ApprovalRequest &) {
                // Only the first prompt is auto-allowed here; the second must
                // also arrive, so do nothing special.
                Q_UNUSED(requestSpy);
                runner.resolveApproval(ApprovalKind::AllowOnce);
            });

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("gated"), QStringLiteral("{}")),
        makeRawToolCall(QStringLiteral("c2"), QStringLiteral("gated"), QStringLiteral("{}"))});

    QTRY_COMPARE(finishedSpy.count(), 2);
    QCOMPARE(requestSpy.count(), 2);
    QCOMPARE(gate->runs, 2);
}

void ToolRunnerTest::approvalAllowChatSkipsSecondPrompt()
{
    ToolRunner runner;
    runner.setThreadId(QStringLiteral("thread-1"));
    GateTool *gate = new GateTool(QStringLiteral("gated"), ToolResult{true, QStringLiteral("ok"), {}},
                                  ToolRisk::Privacy);
    runner.addTool(std::unique_ptr<Tool>(gate));

    QSignalSpy requestSpy(&runner, &ToolRunner::approvalRequired);
    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    connect(&runner, &ToolRunner::approvalRequired, this,
            [&runner](const ApprovalRequest &) {
                runner.resolveApproval(ApprovalKind::AllowChat);
            });

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("gated"), QStringLiteral("{}")),
        makeRawToolCall(QStringLiteral("c2"), QStringLiteral("gated"), QStringLiteral("{}"))});

    QTRY_COMPARE(finishedSpy.count(), 2);
    QCOMPARE(requestSpy.count(), 1);
    QCOMPARE(gate->runs, 2);
}

void ToolRunnerTest::approvalDeniedYieldsDeniedResultAndContinues()
{
    ToolRunner runner;
    GateTool *gate = new GateTool(QStringLiteral("gated"), ToolResult{true, QStringLiteral("ok"), {}},
                                  ToolRisk::Privacy);
    runner.addTool(std::unique_ptr<Tool>(gate));
    runner.addTool(std::make_unique<ImmediateTool>(
        QStringLiteral("two"), ToolResult{true, QStringLiteral("second"), {}}));

    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    connect(&runner, &ToolRunner::approvalRequired, this,
            [&runner](const ApprovalRequest &request) {
                if (request.toolName == QStringLiteral("gated"))
                    runner.resolveApproval(ApprovalKind::Deny);
            });

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("gated"), QStringLiteral("{}")),
        makeRawToolCall(QStringLiteral("c2"), QStringLiteral("two"), QStringLiteral("{}"))});

    QTRY_COMPARE(finishedSpy.count(), 2);
    const ToolResult denied = resultAt(finishedSpy, 0);
    QVERIFY(!denied.ok);
    QVERIFY(denied.denied);
    QCOMPARE(denied.error, QStringLiteral("Denied by user: gated was not run. Ask the user before retrying."));
    QVERIFY(resultAt(finishedSpy, 1).ok);
    QCOMPARE(gate->runs, 0);
}

void ToolRunnerTest::approvalForcesSequentialBatch()
{
    ToolRunner runner;
    GateTool *gate = new GateTool(QStringLiteral("gated"), ToolResult{true, QStringLiteral("ok"), {}},
                                  ToolRisk::Privacy);
    runner.addTool(std::unique_ptr<Tool>(gate));

    QSignalSpy startedSpy(&runner, &ToolRunner::toolStarted);
    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);
    QSignalSpy batchSpy(&runner, &ToolRunner::batchFinished);

    connect(&runner, &ToolRunner::approvalRequired, this,
            [&](const ApprovalRequest &) {
                // Gated batches run sequentially: each prompt arrives only after
                // the previous tool has finished, so nothing is in flight and the
                // started/finished counts are always equal here.
                QCOMPARE(startedSpy.count(), finishedSpy.count());
                QVERIFY(startedSpy.count() <= 1);
                runner.resolveApproval(ApprovalKind::AllowOnce);
            });

    runner.execute(QJsonArray{
        makeRawToolCall(QStringLiteral("c1"), QStringLiteral("gated"), QStringLiteral("{}")),
        makeRawToolCall(QStringLiteral("c2"), QStringLiteral("gated"), QStringLiteral("{}"))});

    QTRY_COMPARE(finishedSpy.count(), 2);
    QCOMPARE(batchSpy.count(), 1);
    QCOMPARE(gate->runs, 2);
}

void ToolRunnerTest::approvalTimeoutStartsAfterDecision()
{
    ToolRunner runner;
    GateTool *gate = new GateTool(QStringLiteral("gated"), ToolResult{true, QStringLiteral("ok"), {}},
                                  ToolRisk::Privacy, 300);
    runner.addTool(std::unique_ptr<Tool>(gate));

    QSignalSpy requestSpy(&runner, &ToolRunner::approvalRequired);
    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);

    runner.execute(QJsonArray{makeRawToolCall(QStringLiteral("c1"), QStringLiteral("gated"),
                                              QStringLiteral("{}"))});
    QTRY_COMPARE(requestSpy.count(), 1);

    QTest::qWait(600); // longer than the tool timeout
    QCOMPARE(finishedSpy.count(), 0);

    runner.resolveApproval(ApprovalKind::AllowOnce);
    QTRY_COMPARE(finishedSpy.count(), 1);
    QVERIFY(resultAt(finishedSpy, 0).ok);
    QVERIFY(!resultAt(finishedSpy, 0).error.contains(QStringLiteral("timed out")));
}

void ToolRunnerTest::cancelWhileAwaitingApprovalEmitsBatchFinishedOnce()
{
    ToolRunner runner;
    GateTool *gate = new GateTool(QStringLiteral("gated"), ToolResult{true, QStringLiteral("ok"), {}},
                                  ToolRisk::Privacy);
    runner.addTool(std::unique_ptr<Tool>(gate));

    QSignalSpy requestSpy(&runner, &ToolRunner::approvalRequired);
    QSignalSpy finishedSpy(&runner, &ToolRunner::toolFinished);
    QSignalSpy batchSpy(&runner, &ToolRunner::batchFinished);

    runner.execute(QJsonArray{makeRawToolCall(QStringLiteral("c1"), QStringLiteral("gated"),
                                              QStringLiteral("{}"))});
    QTRY_COMPARE(requestSpy.count(), 1);
    QVERIFY(runner.isRunning());

    runner.cancel();
    QCOMPARE(batchSpy.count(), 1);
    QCOMPARE(finishedSpy.count(), 0);
    QVERIFY(!runner.isAwaitingApproval());

    runner.resolveApproval(ApprovalKind::AllowOnce);
    QTest::qWait(100);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(gate->runs, 0);
    QCOMPARE(batchSpy.count(), 1);
}

QTEST_GUILESS_MAIN(ToolRunnerTest)

#include "ToolRunnerTest.moc"
