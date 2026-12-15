#include "DictionaryTool.h"

#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QUrl>

static ToolResult runTool(DictionaryTool &tool, const QJsonObject &args)
{
    int calls = 0;
    ToolResult result;
    tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    return result;
}

static QJsonDocument successDoc()
{
    QJsonObject firstDefinition;
    firstDefinition.insert(QStringLiteral("definition"),
                           QStringLiteral("A fortunate discovery made by accident."));
    firstDefinition.insert(QStringLiteral("example"),
                           QStringLiteral("Finding the cafe was pure serendipity."));
    firstDefinition.insert(QStringLiteral("synonyms"),
                           QJsonArray{QStringLiteral("chance"), QStringLiteral("fluke")});

    QJsonObject secondDefinition;
    secondDefinition.insert(QStringLiteral("definition"),
                            QStringLiteral("An aptitude for making desirable discoveries."));

    QJsonObject noun;
    noun.insert(QStringLiteral("partOfSpeech"), QStringLiteral("noun"));
    noun.insert(QStringLiteral("definitions"),
                QJsonArray{firstDefinition, secondDefinition});

    QJsonObject thirdDefinition;
    thirdDefinition.insert(QStringLiteral("definition"),
                           QStringLiteral("To discover something by chance."));

    QJsonObject verb;
    verb.insert(QStringLiteral("partOfSpeech"), QStringLiteral("verb"));
    verb.insert(QStringLiteral("definitions"), QJsonArray{thirdDefinition});

    QJsonObject entry;
    entry.insert(QStringLiteral("word"), QStringLiteral("serendipity"));
    entry.insert(QStringLiteral("phonetic"), QStringLiteral("/ˌsɛr.ənˈdɪp.ɪ.ti/"));
    entry.insert(QStringLiteral("meanings"), QJsonArray{noun, verb});

    return QJsonDocument(QJsonArray{entry});
}

static DictionaryTool::JsonFetcher docFetcher(const QJsonDocument &doc,
                                              QStringList *urls = nullptr)
{
    return [doc, urls](const QUrl &url, auto done) {
        if (urls)
            urls->append(url.toString());
        done(true, doc, QString());
    };
}

class DictionaryToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void success();
    void phoneticFallback();
    void languageFrench();
    void noDefinitions404();
    void emptyArray();
    void unexpectedResponse();
    void reportsFetchError();
    void rejectsBadArguments();
    void definitionCap();
    void truncatesLongOutputUtf8Safely();
    void cancelSuppressesCallback();
};

void DictionaryToolTest::metadata()
{
    DictionaryTool tool;
    QCOMPARE(tool.name(), QStringLiteral("dictionary"));
    QCOMPARE(tool.timeoutMs(), 15000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("word")));
    QVERIFY(properties.contains(QStringLiteral("language")));
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("word")));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
}

void DictionaryToolTest::success()
{
    QStringList urls;
    DictionaryTool tool(docFetcher(successDoc(), &urls));
    const ToolResult result = runTool(tool, QJsonObject{{"word", "serendipity"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("serendipity")));
    QVERIFY(result.output.contains(QStringLiteral("phonetic:")));
    QVERIFY(result.output.contains(QStringLiteral("noun")));
    QVERIFY(result.output.contains(QStringLiteral("1.")));
    QVERIFY(result.output.contains(QStringLiteral("example:")));
    QVERIFY(result.output.contains(QStringLiteral("synonyms:")));

    QCOMPARE(urls.size(), 1);
    QVERIFY(urls.first().contains(QStringLiteral("api.dictionaryapi.dev")));
    QVERIFY(urls.first().endsWith(QStringLiteral("/en/serendipity")));
}

void DictionaryToolTest::phoneticFallback()
{
    QJsonObject phoneticsEntry;
    phoneticsEntry.insert(QStringLiteral("text"), QStringLiteral("/abc/"));

    QJsonObject definition;
    definition.insert(QStringLiteral("definition"), QStringLiteral("A thing."));

    QJsonObject meaning;
    meaning.insert(QStringLiteral("partOfSpeech"), QStringLiteral("noun"));
    meaning.insert(QStringLiteral("definitions"), QJsonArray{definition});

    QJsonObject entry;
    entry.insert(QStringLiteral("word"), QStringLiteral("abc"));
    entry.insert(QStringLiteral("phonetics"), QJsonArray{phoneticsEntry});
    entry.insert(QStringLiteral("meanings"), QJsonArray{meaning});

    DictionaryTool tool(docFetcher(QJsonDocument(QJsonArray{entry})));
    const ToolResult result = runTool(tool, QJsonObject{{"word", "abc"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("/abc/")));
}

void DictionaryToolTest::languageFrench()
{
    QStringList urls;
    DictionaryTool tool(docFetcher(successDoc(), &urls));
    runTool(tool, QJsonObject{{"word", "bonjour"}, {"language", "fr"}});

    QCOMPARE(urls.size(), 1);
    QVERIFY(urls.first().contains(QStringLiteral("/fr/bonjour")));
}

void DictionaryToolTest::noDefinitions404()
{
    QJsonObject error;
    error.insert(QStringLiteral("title"), QStringLiteral("No Definitions Found"));
    error.insert(QStringLiteral("message"),
                 QStringLiteral("Sorry pal, we couldn't find definitions."));
    error.insert(QStringLiteral("resolution"),
                 QStringLiteral("You can try the search again at later time."));

    DictionaryTool tool(docFetcher(QJsonDocument(error)));
    const ToolResult result = runTool(tool, QJsonObject{{"word", "xyz"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("no definitions found for \"xyz\"")));
}

void DictionaryToolTest::emptyArray()
{
    DictionaryTool tool(docFetcher(QJsonDocument(QJsonArray{})));
    const ToolResult result = runTool(tool, QJsonObject{{"word", "xyz"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("no definitions found for \"xyz\"")));
}

void DictionaryToolTest::unexpectedResponse()
{
    DictionaryTool tool(docFetcher(QJsonDocument(QJsonObject{{"foo", "bar"}})));
    const ToolResult result = runTool(tool, QJsonObject{{"word", "xyz"}});

    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("unexpected response from dictionary service"));
}

void DictionaryToolTest::reportsFetchError()
{
    DictionaryTool tool([](const QUrl &, auto done) {
        done(false, {}, QStringLiteral("offline"));
    });
    const ToolResult result = runTool(tool, QJsonObject{{"word", "xyz"}});

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("offline")));
}

void DictionaryToolTest::rejectsBadArguments()
{
    DictionaryTool tool(docFetcher(successDoc()));

    {
        const ToolResult result = runTool(tool, QJsonObject{});
        QVERIFY(!result.ok);
        QCOMPARE(result.error, QStringLiteral("word is required"));
    }

    {
        const ToolResult result = runTool(tool, QJsonObject{{"word", "   "}});
        QVERIFY(!result.ok);
        QCOMPARE(result.error, QStringLiteral("word is required"));
    }

    {
        const ToolResult result =
            runTool(tool, QJsonObject{{"word", QString(101, QLatin1Char('a'))}});
        QVERIFY(!result.ok);
        QCOMPARE(result.error,
                 QStringLiteral("word is too long (maximum 100 characters)"));
    }

    for (const QString &language : {QStringLiteral("english"), QStringLiteral("e"),
                                    QStringLiteral("EN")}) {
        const ToolResult result =
            runTool(tool, QJsonObject{{"word", "hello"}, {"language", language}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("language must be a 2-3 letter")));
    }
}

void DictionaryToolTest::definitionCap()
{
    QJsonArray definitions;
    for (int i = 0; i < 25; ++i) {
        QJsonObject definition;
        definition.insert(QStringLiteral("definition"),
                          QStringLiteral("Definition number %1.").arg(i + 1));
        definitions.append(definition);
    }

    QJsonObject meaning;
    meaning.insert(QStringLiteral("partOfSpeech"), QStringLiteral("noun"));
    meaning.insert(QStringLiteral("definitions"), definitions);

    QJsonObject entry;
    entry.insert(QStringLiteral("word"), QStringLiteral("many"));
    entry.insert(QStringLiteral("meanings"), QJsonArray{meaning});

    DictionaryTool tool(docFetcher(QJsonDocument(QJsonArray{entry})));
    const ToolResult result = runTool(tool, QJsonObject{{"word", "many"}});

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(
        QStringLiteral("[truncated: more definitions not shown]")));
}

void DictionaryToolTest::truncatesLongOutputUtf8Safely()
{
    for (int offset : {0, 1, 2}) {
        QJsonObject definition;
        definition.insert(
            QStringLiteral("definition"),
            QString(offset, QLatin1Char('a')) + QString(20000, QChar(0x20AC)));

        QJsonObject meaning;
        meaning.insert(QStringLiteral("partOfSpeech"), QStringLiteral("noun"));
        meaning.insert(QStringLiteral("definitions"), QJsonArray{definition});

        QJsonObject entry;
        entry.insert(QStringLiteral("word"), QStringLiteral("w"));
        entry.insert(QStringLiteral("meanings"), QJsonArray{meaning});

        DictionaryTool tool(docFetcher(QJsonDocument(QJsonArray{entry})));
        const ToolResult result = runTool(tool, QJsonObject{{"word", "w"}});

        QVERIFY(result.ok);
        QVERIFY(result.output.endsWith(QStringLiteral("\n[truncated at 50 KiB]")));
        QVERIFY(!result.output.contains(QChar(0xFFFD)));
    }
}

void DictionaryToolTest::cancelSuppressesCallback()
{
    std::function<void(bool, const QJsonDocument &, const QString &)> saved;
    DictionaryTool tool([&](const QUrl &, auto done) { saved = done; });
    int calls = 0;
    tool.run(QJsonObject{{"word", "test"}}, [&](const ToolResult &) { ++calls; });
    QVERIFY(saved != nullptr);
    tool.cancel();
    saved(true, successDoc(), QString());
    QCOMPARE(calls, 0);
}

QTEST_GUILESS_MAIN(DictionaryToolTest)

#include "DictionaryToolTest.moc"
