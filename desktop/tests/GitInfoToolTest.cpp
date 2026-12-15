#include "GitInfoTool.h"

#include <QtTest>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace {

ToolResult runTool(GitInfoTool &tool, const QJsonObject &arguments, int line)
{
    int calls = 0;
    ToolResult result;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });

    QElapsedTimer timer;
    timer.start();
    while (calls == 0 && timer.elapsed() < 20000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QTest::qWait(5);
    }

    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once", __FILE__, line);
    return result;
}

bool gitInstalled()
{
    return !QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty();
}

bool writeText(const QString &path, const QByteArray &data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(data) == data.size();
}

void runGit(const QString &repo, const QStringList &args)
{
    QProcess process;
    process.start(QStringLiteral("git"),
                  QStringList{QStringLiteral("-C"), repo} + args);
    QVERIFY2(process.waitForFinished(20000), "git timed out");
    QVERIFY2(process.exitCode() == 0,
             qPrintable(QString::fromLocal8Bit(process.readAllStandardError())));
}

// Creates a temporary repository with two commits.
void populateRepo(const QTemporaryDir &dir)
{
    const QString repo = dir.path();
    runGit(repo, {QStringLiteral("init"), QStringLiteral("-q")});
    runGit(repo, {QStringLiteral("config"), QStringLiteral("user.email"),
                  QStringLiteral("t@example.com")});
    runGit(repo, {QStringLiteral("config"), QStringLiteral("user.name"),
                  QStringLiteral("Tester")});
    QVERIFY(writeText(repo + QStringLiteral("/a.txt"), QByteArray("one\n")));
    runGit(repo, {QStringLiteral("add"), QStringLiteral("a.txt")});
    runGit(repo, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"),
                  QStringLiteral("first commit")});
    QVERIFY(writeText(repo + QStringLiteral("/a.txt"), QByteArray("two\n")));
    runGit(repo, {QStringLiteral("add"), QStringLiteral("a.txt")});
    runGit(repo, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"),
                  QStringLiteral("second commit")});
}

QJsonObject args(std::initializer_list<std::pair<QString, QJsonValue>> pairs)
{
    QJsonObject object;
    for (const auto &pair : pairs)
        object.insert(pair.first, pair.second);
    return object;
}

} // namespace

class GitInfoToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void logReturnsNewestFirst();
    void logHonoursMax();
    void logPatternFilter();
    void statusShowsModification();
    void diffShowsModification();
    void showPrintsSubject();
    void blameRequiresFile();
    void blameReportsAuthor();
    void rejectsNonRepository();
    void rejectsOutsideRoot();
    void rejectsOptionInjection();
    void rejectsEscapingFile();
    void rejectsUnknownOperation();
    void cancelNeverCallsDone();
};

void GitInfoToolTest::metadata()
{
    GitInfoTool tool;
    QCOMPARE(tool.name(), QStringLiteral("git_info"));
    QCOMPARE(tool.timeoutMs(), 15000);
    QVERIFY(tool.riskLevel() == ToolRisk::Execute);
    QVERIFY(!tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);

    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QJsonValue(QStringLiteral("operation"))));

    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    const QJsonArray operations =
        properties.value(QStringLiteral("operation")).toObject().value(
            QStringLiteral("enum")).toArray();
    const QStringList expected{QStringLiteral("log"), QStringLiteral("diff"),
                               QStringLiteral("show"), QStringLiteral("blame"),
                               QStringLiteral("status")};
    QCOMPARE(operations.size(), expected.size());
    for (const QString &value : expected)
        QVERIFY2(operations.contains(QJsonValue(value)), qPrintable(value));

    const QJsonObject max = properties.value(QStringLiteral("max")).toObject();
    QCOMPARE(max.value(QStringLiteral("type")).toString(), QStringLiteral("integer"));
    QCOMPARE(max.value(QStringLiteral("minimum")).toInt(), 1);
    QCOMPARE(max.value(QStringLiteral("maximum")).toInt(), 200);
    QCOMPARE(max.value(QStringLiteral("default")).toInt(), 20);
}

void GitInfoToolTest::logReturnsNewestFirst()
{
    QTemporaryDir dir;
    if (!gitInstalled())
        QSKIP("git is not installed");
    populateRepo(dir);

    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("log")},
                            {QStringLiteral("path"), dir.path()}}),
                __LINE__);
    QVERIFY(result.ok);

    const QStringList lines = result.output.split(QLatin1Char('\n'));
    QVERIFY(lines.size() >= 3);
    QVERIFY(lines.at(0).startsWith(QStringLiteral("log in ")));
    QVERIFY(lines.at(1).contains(QStringLiteral("second commit")));
    QVERIFY(result.output.contains(QStringLiteral("first commit")));
}

void GitInfoToolTest::logHonoursMax()
{
    QTemporaryDir dir;
    if (!gitInstalled())
        QSKIP("git is not installed");
    populateRepo(dir);

    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("log")},
                            {QStringLiteral("path"), dir.path()},
                            {QStringLiteral("max"), 1}}),
                __LINE__);
    QVERIFY(result.ok);

    const QStringList lines =
        result.output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QCOMPARE(lines.size(), 2);
    QVERIFY(lines.at(0).startsWith(QStringLiteral("log in ")));
}

void GitInfoToolTest::logPatternFilter()
{
    QTemporaryDir dir;
    if (!gitInstalled())
        QSKIP("git is not installed");
    populateRepo(dir);

    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("log")},
                            {QStringLiteral("path"), dir.path()},
                            {QStringLiteral("pattern"), QStringLiteral("first")}}),
                __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("first commit")));
    QVERIFY(!result.output.contains(QStringLiteral("second commit")));
}

void GitInfoToolTest::statusShowsModification()
{
    QTemporaryDir dir;
    if (!gitInstalled())
        QSKIP("git is not installed");
    populateRepo(dir);

    QVERIFY(writeText(dir.path() + QStringLiteral("/a.txt"), QByteArray("two\nmodified\n")));

    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("status")},
                            {QStringLiteral("path"), dir.path()}}),
                __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral(" M a.txt")));
}

void GitInfoToolTest::diffShowsModification()
{
    QTemporaryDir dir;
    if (!gitInstalled())
        QSKIP("git is not installed");
    populateRepo(dir);

    QVERIFY(writeText(dir.path() + QStringLiteral("/a.txt"), QByteArray("three\n")));

    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("diff")},
                            {QStringLiteral("path"), dir.path()}}),
                __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("+three")));
}

void GitInfoToolTest::showPrintsSubject()
{
    QTemporaryDir dir;
    if (!gitInstalled())
        QSKIP("git is not installed");
    populateRepo(dir);

    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("show")},
                            {QStringLiteral("path"), dir.path()}}),
                __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("second commit")));
}

void GitInfoToolTest::blameRequiresFile()
{
    QTemporaryDir dir;
    if (!gitInstalled())
        QSKIP("git is not installed");
    populateRepo(dir);

    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("blame")},
                            {QStringLiteral("path"), dir.path()}}),
                __LINE__);
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("file is required for blame"));
}

void GitInfoToolTest::blameReportsAuthor()
{
    QTemporaryDir dir;
    if (!gitInstalled())
        QSKIP("git is not installed");
    populateRepo(dir);

    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("blame")},
                            {QStringLiteral("path"), dir.path()},
                            {QStringLiteral("file"), QStringLiteral("a.txt")}}),
                __LINE__);
    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("Tester")));
}

void GitInfoToolTest::rejectsNonRepository()
{
    QTemporaryDir dir;

    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("log")},
                            {QStringLiteral("path"), dir.path()}}),
                __LINE__);
    QVERIFY(!result.ok);
}

void GitInfoToolTest::rejectsOutsideRoot()
{
    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("log")},
                            {QStringLiteral("path"), QStringLiteral("/etc")}}),
                __LINE__);
    QVERIFY(!result.ok);
}

void GitInfoToolTest::rejectsOptionInjection()
{
    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("log")},
                            {QStringLiteral("path"), QStringLiteral("/tmp")},
                            {QStringLiteral("ref"), QStringLiteral("--output=/tmp/x")}}),
                __LINE__);
    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid ref:")));
}

void GitInfoToolTest::rejectsEscapingFile()
{
    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("show")},
                            {QStringLiteral("path"), QStringLiteral("/tmp")},
                            {QStringLiteral("file"), QStringLiteral("../escape")}}),
                __LINE__);
    QVERIFY(!result.ok);
    QVERIFY(result.error.startsWith(QStringLiteral("invalid file:")));
}

void GitInfoToolTest::rejectsUnknownOperation()
{
    GitInfoTool tool;
    const ToolResult result =
        runTool(tool, args({{QStringLiteral("operation"), QStringLiteral("frobnicate")}}),
                __LINE__);
    QVERIFY(!result.ok);
    QCOMPARE(result.error,
             QStringLiteral("operation must be one of log, diff, show, blame, status"));
}

void GitInfoToolTest::cancelNeverCallsDone()
{
    QTemporaryDir dir;
    if (!gitInstalled())
        QSKIP("git is not installed");
    populateRepo(dir);

    GitInfoTool tool;
    bool called = false;
    tool.run(args({{QStringLiteral("operation"), QStringLiteral("log")},
                   {QStringLiteral("path"), dir.path()}}),
             [&called](const ToolResult &) { called = true; });
    tool.cancel();
    QTest::qWait(300);
    QVERIFY(!called);
}

QTEST_GUILESS_MAIN(GitInfoToolTest)

#include "GitInfoToolTest.moc"
