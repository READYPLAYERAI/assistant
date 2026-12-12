#include "FsPath.h"
#include "GlobTool.h"
#include "GrepTool.h"
#include "ListDirTool.h"
#include "ReadFileTool.h"
#include "Tool.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>
#include <QtTest>

#include <initializer_list>
#include <utility>

namespace {

// Runs a tool and spins the event loop until the callback fires.
ToolResult runTool(Tool &tool, const QJsonObject &arguments, int timeoutMs = 20000)
{
    ToolResult result{false, {}, QStringLiteral("callback never fired")};
    bool called = false;
    tool.run(arguments, [&result, &called](const ToolResult &r) {
        result = r;
        called = true;
    });

    QElapsedTimer timer;
    timer.start();
    while (!called && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QTest::qWait(5);
    }
    return result;
}

QJsonObject args(std::initializer_list<std::pair<const char *, QJsonValue>> values)
{
    QJsonObject object;
    for (const auto &entry : values)
        object.insert(QString::fromUtf8(entry.first), entry.second);
    return object;
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(data) == data.size();
}

// Builds the shared fixture under `root`. `root` must live under /tmp so the
// path policy accepts it.
bool populateFixture(const QString &root)
{
    if (!QDir().mkpath(root + QStringLiteral("/sub")))
        return false;
    if (!QDir().mkpath(root + QStringLiteral("/.git")))
        return false;
    if (!QDir().mkpath(root + QStringLiteral("/node_modules")))
        return false;

    if (!writeFile(root + QStringLiteral("/a.txt"),
                   QByteArray("alpha\nneedle one\nomega\n")))
        return false;

    QByteArray many;
    for (int i = 1; i <= 3000; ++i)
        many += QByteArray("line ") + QByteArray::number(i) + '\n';
    if (!writeFile(root + QStringLiteral("/many.txt"), many))
        return false;

    // Embedded NUL makes the file binary.
    if (!writeFile(root + QStringLiteral("/bin.dat"), QByteArray("text\0binary", 11)))
        return false;

    if (!writeFile(root + QStringLiteral("/sub/b.cpp"), QByteArray("int needle = 1;\n")))
        return false;
    if (!writeFile(root + QStringLiteral("/sub/.hidden"), QByteArray("hidden needle\n")))
        return false;
    if (!writeFile(root + QStringLiteral("/.git/config"), QByteArray("needle in git\n")))
        return false;
    if (!writeFile(root + QStringLiteral("/node_modules/x.js"),
                   QByteArray("needle in node_modules\n")))
        return false;
    return true;
}

QString fixturePath(const QTemporaryDir &dir, const QString &relative)
{
    return dir.path() + QLatin1Char('/') + relative;
}

} // namespace

class FsToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void readFileFull();
    void readFileOffsetLimit();
    void readFilePastEnd();
    void readFileMissing();
    void readFileDirectoryRejected();
    void readFileBinaryRejected();
    void readFileTruncates();
    void listDirShowsHidden();
    void listDirDepthTwo();
    void listDirSkipsPruned();
    void listDirBadDepth();
    void globFindsFiles();
    void globCaps();
    void globNoMatch();
    void grepFindsMatches();
    void grepInclude();
    void grepRegex();
    void grepIgnoreCase();
    void grepNoMatches();
    void pathPolicyRejectsOutsiders();
};

void FsToolsTest::readFileFull()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ReadFileTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", fixturePath(dir, QStringLiteral("a.txt"))}, {"offset", 0}}));

    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("alpha\nneedle one\nomega"));
    QVERIFY(!result.output.contains(QStringLiteral("truncated")));
}

void FsToolsTest::readFileOffsetLimit()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ReadFileTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", fixturePath(dir, QStringLiteral("a.txt"))},
                    {"offset", 1},
                    {"limit", 1}}));

    QVERIFY(result.ok);
    // Documents the actual behaviour: the requested window is line 2 only, but
    // production appends the standard truncation marker because further lines
    // remain after the window.
    QCOMPARE(result.output,
             QStringLiteral("needle one\n[… truncated; showing lines 2-2 of 3 …]"));
}

void FsToolsTest::readFilePastEnd()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ReadFileTool tool;
    const ToolResult result = runTool(
        tool, args({{"path", fixturePath(dir, QStringLiteral("a.txt"))}, {"offset", 99}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("past the end")));
}

void FsToolsTest::readFileMissing()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ReadFileTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", fixturePath(dir, QStringLiteral("missing.txt"))}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("no such file")));
}

void FsToolsTest::readFileDirectoryRejected()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ReadFileTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", fixturePath(dir, QStringLiteral("sub"))}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("is a directory")));
}

void FsToolsTest::readFileBinaryRejected()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ReadFileTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", fixturePath(dir, QStringLiteral("bin.dat"))}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("binary")));
}

void FsToolsTest::readFileTruncates()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ReadFileTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", fixturePath(dir, QStringLiteral("many.txt"))}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("truncated")));
}

void FsToolsTest::listDirShowsHidden()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ListDirTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", dir.path()}, {"depth", 1}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral(".git/")));
    QVERIFY(result.output.contains(QStringLiteral("sub/")));
    QVERIFY(result.output.contains(QStringLiteral("a.txt")));
    QVERIFY(result.output.contains(QStringLiteral("a.txt (")));
    QVERIFY(result.output.contains(QStringLiteral(" B)")));
}

void FsToolsTest::listDirDepthTwo()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ListDirTool tool;

    const ToolResult two = runTool(tool, args({{"path", dir.path()}, {"depth", 2}}));
    QVERIFY(two.ok);
    QVERIFY(two.output.contains(QStringLiteral("sub/b.cpp")));

    const ToolResult one = runTool(tool, args({{"path", dir.path()}, {"depth", 1}}));
    QVERIFY(one.ok);
    QVERIFY(!one.output.contains(QStringLiteral("sub/b.cpp")));
}

void FsToolsTest::listDirSkipsPruned()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ListDirTool tool;
    const ToolResult result = runTool(tool, args({{"path", dir.path()}, {"depth", 3}}));

    QVERIFY(result.ok);
    QVERIFY(!result.output.contains(QStringLiteral("node_modules/x.js")));
}

void FsToolsTest::listDirBadDepth()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    ListDirTool tool;
    const ToolResult result = runTool(tool, args({{"path", dir.path()}, {"depth", 99}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("depth")));
}

void FsToolsTest::globFindsFiles()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    GlobTool tool;
    const ToolResult result =
        runTool(tool, args({{"pattern", QStringLiteral("*.cpp")}, {"path", dir.path()}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("sub/b.cpp")));
    QVERIFY(!result.output.contains(QStringLiteral(".git/config")));
}

void FsToolsTest::globCaps()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    GlobTool tool;
    const ToolResult result = runTool(
        tool, args({{"pattern", QStringLiteral("*.txt")}, {"path", dir.path()}, {"max", 1}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("truncated at 1")));
}

void FsToolsTest::globNoMatch()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    GlobTool tool;
    const ToolResult result =
        runTool(tool, args({{"pattern", QStringLiteral("*.nope")}, {"path", dir.path()}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("No files matching")));
}

void FsToolsTest::grepFindsMatches()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    GrepTool tool;
    const ToolResult result =
        runTool(tool, args({{"pattern", QStringLiteral("needle")}, {"path", dir.path()}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("a.txt:2:needle one")));
    QVERIFY(!result.output.contains(QStringLiteral("in git")));
}

void FsToolsTest::grepInclude()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    GrepTool tool;
    const ToolResult result = runTool(
        tool, args({{"pattern", QStringLiteral("needle")},
                    {"path", dir.path()},
                    {"glob", QStringLiteral("*.cpp")}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("sub/b.cpp")));
    QVERIFY(!result.output.contains(QStringLiteral("a.txt")));
}

void FsToolsTest::grepRegex()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    GrepTool tool;
    const ToolResult result = runTool(
        tool, args({{"pattern", QStringLiteral("ne+dle")},
                    {"path", dir.path()},
                    {"regex", true}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("a.txt")));
}

void FsToolsTest::grepIgnoreCase()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    GrepTool tool;

    const ToolResult insensitive = runTool(
        tool, args({{"pattern", QStringLiteral("NEEDLE")},
                    {"path", dir.path()},
                    {"ignore_case", true}}));
    QVERIFY(insensitive.ok);
    QVERIFY(insensitive.output.contains(QStringLiteral("a.txt")));

    const ToolResult sensitive = runTool(
        tool, args({{"pattern", QStringLiteral("NEEDLE")}, {"path", dir.path()}}));
    QVERIFY(sensitive.ok);
    QVERIFY(sensitive.output.contains(QStringLiteral("No matches")));
}

void FsToolsTest::grepNoMatches()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-fs-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(populateFixture(dir.path()));

    GrepTool tool;
    const ToolResult result =
        runTool(tool, args({{"pattern", QStringLiteral("zzzz")}, {"path", dir.path()}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("No matches")));
}

void FsToolsTest::pathPolicyRejectsOutsiders()
{
    ListDirTool listDir;
    ReadFileTool readFile;
    GlobTool glob;
    GrepTool grep;

    Tool *const tools[] = {&listDir, &readFile, &glob, &grep};
    const QStringList badPaths{
        QStringLiteral("/etc/passwd"),
        QStringLiteral("../../etc/passwd"),
        QStringLiteral("~root/x"),
    };

    for (Tool *tool : tools) {
        for (const QString &path : badPaths) {
            const ToolResult result =
                runTool(*tool, args({{"path", path}, {"pattern", QStringLiteral("*")}}));
            QVERIFY2(!result.ok,
                     qPrintable(tool->name() + QLatin1Char(' ') + path
                                + QStringLiteral(" was not rejected")));
        }
    }
}

QTEST_GUILESS_MAIN(FsToolsTest)

#include "FsToolsTest.moc"
