#include "FileStatTool.h"
#include "FsPath.h"
#include "HashFileTool.h"
#include "Tool.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QJsonValue>
#include <QStringList>
#include <QTemporaryDir>
#include <QtTest>

#include <initializer_list>
#include <utility>

namespace {

ToolResult runTool(Tool &tool, const QJsonObject &arguments)
{
    int calls = 0;
    ToolResult result;
    tool.run(arguments, [&](const ToolResult &r) {
        ++calls;
        result = r;
    });
    QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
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

QString lineStartingWith(const QString &output, const QString &prefix)
{
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.startsWith(prefix))
            return line;
    }
    return QString();
}

QString fixturePath(const QTemporaryDir &dir, const QString &relative)
{
    return dir.path() + QLatin1Char('/') + relative;
}

} // namespace

class FileToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void fileStatFile();
    void fileStatDirectory();
    void fileStatMissing();
    void fileStatOutsideRoot();
    void fileStatEmptyPath();
    void fileStatBrokenSymlink();
    void hashFileAlgorithms();
    void hashFileDirectoryRejected();
    void hashFileMissing();
    void hashFileOutsideRoot();
    void hashFileBadAlgorithm();
    void hashFileEmptyPath();
};

void FileToolsTest::fileStatFile()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-filetools-XXXXXX"));
    QVERIFY(dir.isValid());

    const QByteArray bytes("hello file\n");
    QVERIFY(writeFile(fixturePath(dir, QStringLiteral("a.txt")), bytes));

    FileStatTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", fixturePath(dir, QStringLiteral("a.txt"))}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("type: file")));
    QVERIFY(result.output.contains(QStringLiteral("size: %1 bytes").arg(bytes.size())));
    QVERIFY(result.output.contains(QStringLiteral("mime:")));
    QVERIFY(result.output.contains(QStringLiteral("modified:")));
    QVERIFY(result.output.contains(QStringLiteral("owner:")));
    QVERIFY(result.output.contains(QStringLiteral("path:")));

    const QString permissionsLine =
        lineStartingWith(result.output, QStringLiteral("permissions: "));
    QVERIFY(!permissionsLine.isEmpty());
    QCOMPARE(permissionsLine.mid(QStringLiteral("permissions: ").size()).size(), 9);
}

void FileToolsTest::fileStatDirectory()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-filetools-XXXXXX"));
    QVERIFY(dir.isValid());
    QVERIFY(QDir().mkpath(fixturePath(dir, QStringLiteral("sub"))));

    FileStatTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", fixturePath(dir, QStringLiteral("sub"))}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("type: directory")));
    QVERIFY(!result.output.contains(QStringLiteral("size:")));
}

void FileToolsTest::fileStatMissing()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-filetools-XXXXXX"));
    QVERIFY(dir.isValid());

    FileStatTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", fixturePath(dir, QStringLiteral("missing.txt"))}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("does not exist")));
}

void FileToolsTest::fileStatOutsideRoot()
{
    FileStatTool tool;

    for (const QString &path : {QStringLiteral("/etc/passwd"),
                                QStringLiteral("../../etc/passwd")}) {
        const ToolResult result = runTool(tool, args({{"path", path}}));
        QVERIFY2(!result.ok, qPrintable(path + QStringLiteral(" was not rejected")));
    }
}

void FileToolsTest::fileStatEmptyPath()
{
    FileStatTool tool;
    const ToolResult result = runTool(tool, QJsonObject());
    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("path is required")));
}

void FileToolsTest::fileStatBrokenSymlink()
{
#if defined(Q_OS_UNIX)
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-filetools-XXXXXX"));
    QVERIFY(dir.isValid());

    const QString target = fixturePath(dir, QStringLiteral("missing-target"));
    const QString link = fixturePath(dir, QStringLiteral("link"));
    QVERIFY(QFile::link(target, link));

    FileStatTool tool;
    const ToolResult result = runTool(tool, args({{"path", link}}));

    QVERIFY(result.ok);
    QVERIFY(result.output.contains(QStringLiteral("type: symlink")));
    QVERIFY(result.output.contains(QStringLiteral("symlink target:")));
#else
    QSKIP("symlinks require a POSIX platform");
#endif
}

void FileToolsTest::hashFileAlgorithms()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-filetools-XXXXXX"));
    QVERIFY(dir.isValid());

    const QByteArray bytes("hash me, please\n");
    const QString path = fixturePath(dir, QStringLiteral("h.txt"));
    QVERIFY(writeFile(path, bytes));

    const QString display = FsPath::displayPath(path);
    const QString suffix = QStringLiteral("  ") + display;

    HashFileTool tool;
    const struct {
        const char *name;
        QCryptographicHash::Algorithm algorithm;
        int hexLength;
    } cases[] = {
        {"sha256", QCryptographicHash::Sha256, 64},
        {"sha1", QCryptographicHash::Sha1, 40},
        {"sha512", QCryptographicHash::Sha512, 128},
        {"md5", QCryptographicHash::Md5, 32},
    };

    for (const auto &entry : cases) {
        const ToolResult result =
            runTool(tool, args({{"path", path}, {"algorithm", entry.name}}));
        QVERIFY(result.ok);
        QVERIFY2(result.output.endsWith(suffix), qPrintable(result.output));

        const QString digest = result.output.left(result.output.size() - suffix.size());
        QCOMPARE(digest.size(), entry.hexLength);

        const QByteArray expected = QCryptographicHash::hash(bytes, entry.algorithm).toHex();
        QCOMPARE(digest, QString::fromLatin1(expected));
    }
}

void FileToolsTest::hashFileDirectoryRejected()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-filetools-XXXXXX"));
    QVERIFY(dir.isValid());

    HashFileTool tool;
    const ToolResult result = runTool(tool, args({{"path", dir.path()}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("is a directory")));
}

void FileToolsTest::hashFileMissing()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-filetools-XXXXXX"));
    QVERIFY(dir.isValid());

    HashFileTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", fixturePath(dir, QStringLiteral("missing.txt"))}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("does not exist")));
}

void FileToolsTest::hashFileOutsideRoot()
{
    HashFileTool tool;

    for (const QString &path : {QStringLiteral("/etc/passwd"),
                                QStringLiteral("../../etc/passwd")}) {
        const ToolResult result = runTool(tool, args({{"path", path}}));
        QVERIFY2(!result.ok, qPrintable(path + QStringLiteral(" was not rejected")));
    }
}

void FileToolsTest::hashFileBadAlgorithm()
{
    QTemporaryDir dir(QStringLiteral("/tmp/assistant-filetools-XXXXXX"));
    QVERIFY(dir.isValid());

    const QString path = fixturePath(dir, QStringLiteral("a.txt"));
    QVERIFY(writeFile(path, QByteArray("x")));

    HashFileTool tool;
    const ToolResult result =
        runTool(tool, args({{"path", path}, {"algorithm", "sha3"}}));

    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("unknown algorithm")));
}

void FileToolsTest::hashFileEmptyPath()
{
    HashFileTool tool;
    const ToolResult result = runTool(tool, QJsonObject());
    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("path is required")));
}

QTEST_GUILESS_MAIN(FileToolsTest)

#include "FileToolsTest.moc"
