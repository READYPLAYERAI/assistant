#include "WikiSummaryTool.h"

#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QUrl>

static ToolResult runTool(WikiSummaryTool &tool, const QJsonObject &args)
{
    int calls = 0;
    ToolResult result;
    tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

static QJsonDocument summaryDoc()
{
    QJsonObject desktop;
    desktop.insert(QStringLiteral("page"),
                   QStringLiteral("https://en.wikipedia.org/wiki/Ada_Lovelace"));

    QJsonObject contentUrls;
    contentUrls.insert(QStringLiteral("desktop"), desktop);

    QJsonObject root;
    root.insert(QStringLiteral("type"), QStringLiteral("standard"));
    root.insert(QStringLiteral("title"), QStringLiteral("Ada Lovelace"));
    root.insert(QStringLiteral("description"), QStringLiteral("English mathematician"));
    root.insert(QStringLiteral("extract"),
                QStringLiteral("Ada Lovelace was an English mathematician."));
    root.insert(QStringLiteral("content_urls"), contentUrls);
    return QJsonDocument(root);
}

static WikiSummaryTool::JsonFetcher docFetcher(const QJsonDocument &doc,
                                               QStringList *urls = nullptr)
{
    return [doc, urls](const QUrl &url, auto done) {
        if (urls)
            urls->append(QString::fromLatin1(url.toEncoded()));
        done(true, doc, QString());
    };
}

class WikiSummaryToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void summaryOutput();
    void noDescriptionOmitted();
    void disambiguation();
    void disambiguationWithoutExtract();
    void requestUrlEncoding();
    void missingTitle();
    void invalidLanguage();
    void noArticle();
    void http404();
    void transportFailure();
    void cancelSuppressesCallback();
};

void WikiSummaryToolTest::metadata()
{
    WikiSummaryTool tool;
    QCOMPARE(tool.name(), QStringLiteral("wiki_summary"));
    QCOMPARE(tool.timeoutMs(), 15000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("title")));
    QVERIFY(properties.contains(QStringLiteral("language")));
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("title")));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
}

void WikiSummaryToolTest::summaryOutput()
{
    WikiSummaryTool tool(docFetcher(summaryDoc()));
    const ToolResult result = runTool(tool, QJsonObject{{"title", "Ada Lovelace"}});

    QVERIFY(result.ok);
    const QString expected = QStringLiteral(
        "Ada Lovelace (English mathematician)\n"
        "Ada Lovelace was an English mathematician.\n"
        "https://en.wikipedia.org/wiki/Ada_Lovelace");
    QCOMPARE(result.output, expected);
}

void WikiSummaryToolTest::noDescriptionOmitted()
{
    QJsonObject root = summaryDoc().object();
    root.remove(QStringLiteral("description"));

    WikiSummaryTool tool(docFetcher(QJsonDocument(root)));
    const ToolResult result = runTool(tool, QJsonObject{{"title", "Ada Lovelace"}});

    QVERIFY(result.ok);
    QCOMPARE(result.output.split(QLatin1Char('\n')).first(), QStringLiteral("Ada Lovelace"));
}

void WikiSummaryToolTest::disambiguation()
{
    QJsonObject root = summaryDoc().object();
    root.insert(QStringLiteral("type"), QStringLiteral("disambiguation"));

    WikiSummaryTool tool(docFetcher(QJsonDocument(root)));
    const ToolResult result = runTool(tool, QJsonObject{{"title", "Ada Lovelace"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(
        QStringLiteral("Ada Lovelace was an English mathematician.")));
    QVERIFY(result.output.contains(
        QStringLiteral("(disambiguation page; see one of the linked articles)")));
}

void WikiSummaryToolTest::disambiguationWithoutExtract()
{
    QJsonObject root = summaryDoc().object();
    root.insert(QStringLiteral("type"), QStringLiteral("disambiguation"));
    root.remove(QStringLiteral("extract"));

    WikiSummaryTool tool(docFetcher(QJsonDocument(root)));
    const ToolResult result = runTool(tool, QJsonObject{{"title", "Ada Lovelace"}});

    QVERIFY(result.ok);
    const QStringList lines = result.output.split(QLatin1Char('\n'));
    QCOMPARE(lines.at(0), QStringLiteral("Ada Lovelace (English mathematician)"));
    QCOMPARE(lines.at(1),
             QStringLiteral("(disambiguation page; see one of the linked articles)"));
    QCOMPARE(lines.at(2),
             QStringLiteral("https://en.wikipedia.org/wiki/Ada_Lovelace"));
    QCOMPARE(lines.size(), 3);
}

void WikiSummaryToolTest::requestUrlEncoding()
{
    {
        QStringList urls;
        WikiSummaryTool tool(docFetcher(summaryDoc(), &urls));
        runTool(tool, QJsonObject{{"title", "Ada Lovelace"}, {"language", "de"}});

        QCOMPARE(urls.size(), 1);
        QCOMPARE(urls.first(),
                 QStringLiteral("https://de.wikipedia.org/api/rest_v1/page/summary/"
                                "Ada_Lovelace"));
    }
    {
        QStringList urls;
        WikiSummaryTool tool(docFetcher(summaryDoc(), &urls));
        runTool(tool, QJsonObject{{"title", "C++ (programming language)"}});

        QCOMPARE(urls.size(), 1);
        QVERIFY(urls.first().contains(QStringLiteral("C%2B%2B")));
    }
}

void WikiSummaryToolTest::missingTitle()
{
    WikiSummaryTool tool(docFetcher(summaryDoc()));

    {
        const ToolResult result = runTool(tool, QJsonObject{});
        QVERIFY(!result.ok);
        QCOMPARE(result.error, QStringLiteral("title is required"));
    }
    {
        const ToolResult result = runTool(tool, QJsonObject{{"title", "   "}});
        QVERIFY(!result.ok);
        QCOMPARE(result.error, QStringLiteral("title is required"));
    }
}

void WikiSummaryToolTest::invalidLanguage()
{
    WikiSummaryTool tool(docFetcher(summaryDoc()));

    for (const QString &language : {QStringLiteral("english"), QStringLiteral("e"),
                                    QStringLiteral("e1")}) {
        const ToolResult result =
            runTool(tool, QJsonObject{{"title", "Ada Lovelace"}, {"language", language}});
        QVERIFY(!result.ok);
        QCOMPARE(result.error,
                 QStringLiteral("language must be a two- or three-letter code such as \"en\""));
    }
}

void WikiSummaryToolTest::noArticle()
{
    WikiSummaryTool tool(docFetcher(QJsonDocument(QJsonObject{})));
    const ToolResult result = runTool(tool, QJsonObject{{"title", "Nope"}});

    QVERIFY(!result.ok);
    QCOMPARE(result.error,
             QStringLiteral("Wikipedia returned no article for \"Nope\""));
}

void WikiSummaryToolTest::http404()
{
    WikiSummaryTool tool([](const QUrl &, auto done) {
        done(false, {}, QStringLiteral("no Wikipedia article titled \"Nope\" in en"));
    });
    const ToolResult result = runTool(tool, QJsonObject{{"title", "Nope"}});

    QVERIFY(!result.ok);
    QCOMPARE(result.error,
             QStringLiteral("no Wikipedia article titled \"Nope\" in en"));
}

void WikiSummaryToolTest::transportFailure()
{
    WikiSummaryTool tool([](const QUrl &, auto done) {
        done(false, {}, QStringLiteral("Wikipedia request failed: Host not found"));
    });
    const ToolResult result = runTool(tool, QJsonObject{{"title", "Nope"}});

    QVERIFY(!result.ok);
    QCOMPARE(result.error,
             QStringLiteral("Wikipedia request failed: Host not found"));
}

void WikiSummaryToolTest::cancelSuppressesCallback()
{
    std::function<void(bool, const QJsonDocument &, const QString &)> saved;
    WikiSummaryTool tool([&](const QUrl &, auto done) { saved = done; });

    bool called = false;
    tool.run(QJsonObject{{"title", "Ada Lovelace"}},
             [&](const ToolResult &) { called = true; });
    QVERIFY(saved != nullptr);
    tool.cancel();
    saved(true, summaryDoc(), QString());
    QTest::qWait(1);
    QVERIFY(!called);
}

QTEST_GUILESS_MAIN(WikiSummaryToolTest)

#include "WikiSummaryToolTest.moc"
