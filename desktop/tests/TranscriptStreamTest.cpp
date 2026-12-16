#include "TranscriptView.h"

#include <QtTest>

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextFragment>

namespace {

MessageRecord makeRecord(const QString &text,
                         const QString &status = QStringLiteral("streaming"))
{
    MessageRecord record;
    record.role = QStringLiteral("assistant");
    record.status = status;
    record.model = QStringLiteral("openrouter/deepseek/deepseek-v4.1-flash");
    record.sentAt = QStringLiteral("2026-12-14T20:00:00Z");
    record.createdAt = QStringLiteral("2026-12-14T20:00:00Z");
    record.text = text;
    return record;
}

bool documentHasMonospace(QTextDocument *document)
{
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.isValid()
                && fragment.charFormat().fontFamilies().toStringList().contains(
                       QStringLiteral("monospace"))) {
                return true;
            }
        }
    }
    return false;
}

bool documentHasRule(QTextDocument *document)
{
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        if (block.blockFormat().hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth))
            return true;
    }
    return false;
}

} // namespace

class TranscriptStreamTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void streamingMatchesOneShot();
    void streamingNoDuplicateText();
    void streamingFinalizeIsIdempotent();
    void streamingOpenFenceIsCode();
    void streamingCaret();
    void streamingPerformanceBudget();
    void findSafeBoundaryRules();
    void toolDeniedLine();
    void bodyStartsUnderHeader();
};

void TranscriptStreamTest::streamingMatchesOneShot()
{
    const QString text = QStringLiteral(
        "# Title\n"
        "\n"
        "Some **bold** and `code`.\n"
        "\n"
        "- one\n"
        "- two\n"
        "\n"
        "```cpp\n"
        "int main() {}\n"
        "```\n");

    TranscriptView streamed;
    streamed.resize(800, 600);
    streamed.beginStreaming(makeRecord(QString()));
    for (int i = 0; i < text.size(); i += 10)
        streamed.appendStreamingDelta(text.mid(i, 10));
    streamed.finalizeStreaming();

    TranscriptView oneShot;
    oneShot.resize(800, 600);
    oneShot.setMessages({ makeRecord(text, QStringLiteral("complete")) });

    QCOMPARE(streamed.document()->toPlainText(), oneShot.document()->toPlainText());
}

void TranscriptStreamTest::streamingNoDuplicateText()
{
    const QString text = QStringLiteral(
        "## NARWHAL\n"
        "\n"
        "prose with **bold** text\n"
        "\n"
        "```txt\n"
        "alpha\n"
        "\n"
        "- bravo\n"
        "\n"
        "charlie\n"
        "```\n"
        "\n"
        "tail paragraph\n");

    TranscriptView view;
    view.resize(800, 600);
    view.beginStreaming(makeRecord(QString()));
    for (int i = 0; i < text.size(); i += 3)
        view.appendStreamingDelta(text.mid(i, 3));
    view.flushStreaming();
    view.finalizeStreaming();

    const QString plain = view.document()->toPlainText();
    QCOMPARE(plain.count(QStringLiteral("NARWHAL")), 1);
    QVERIFY(!plain.contains(QStringLiteral("**")));
    QVERIFY(!plain.contains(QStringLiteral("```")));
    QVERIFY(!plain.contains(QStringLiteral("##")));
}

void TranscriptStreamTest::streamingFinalizeIsIdempotent()
{
    TranscriptView view;
    view.resize(800, 600);
    view.beginStreaming(makeRecord(QString()));
    view.appendStreamingDelta(QStringLiteral("# Hi\n\nbody"));
    view.flushStreaming();
    view.finalizeStreaming();

    const QString afterFirst = view.document()->toPlainText();
    QVERIFY(!view.isStreaming());

    view.finalizeStreaming();
    QCOMPARE(view.document()->toPlainText(), afterFirst);
    QVERIFY(!view.isStreaming());
}

void TranscriptStreamTest::streamingOpenFenceIsCode()
{
    TranscriptView view;
    view.resize(800, 600);
    view.beginStreaming(makeRecord(QString()));
    view.appendStreamingDelta(QStringLiteral("```cpp\nint x = 1;\n"));
    view.flushStreaming();

    QVERIFY(documentHasMonospace(view.document()));
}

void TranscriptStreamTest::streamingCaret()
{
    TranscriptView view;
    view.resize(800, 600);
    view.beginStreaming(makeRecord(QString()));
    view.appendStreamingDelta(QStringLiteral("hello"));
    view.flushStreaming();

    QVERIFY(view.document()->toPlainText().endsWith(QStringLiteral("▍")));

    view.finalizeStreaming();
    QVERIFY(!view.document()->toPlainText().endsWith(QStringLiteral("▍")));
}

void TranscriptStreamTest::streamingPerformanceBudget()
{
    const QString block = QStringLiteral(
        "# Section\n"
        "\n"
        "Some **bold** prose and `inline code` to render.\n"
        "\n"
        "- first item\n"
        "- second item\n"
        "\n"
        "A closing paragraph with a [link](https://example.com).\n"
        "\n");
    QString text;
    while (text.size() < 120 * 1024)
        text += block;

    TranscriptView view;
    view.resize(800, 600);
    view.beginStreaming(makeRecord(QString()));

    QElapsedTimer timer;
    timer.start();
    int flushes = 0;
    for (int i = 0; i < text.size();) {
        const int step = 3 + (i % 6); // 3-8 chars per flush
        view.appendStreamingDelta(text.mid(i, step));
        view.flushStreaming();
        ++flushes;
        i += step;
    }
    const qint64 elapsed = timer.elapsed();
    QVERIFY2(text.size() >= 120 * 1024,
             qPrintable(QStringLiteral("source %1 bytes").arg(text.size())));
    QVERIFY2(flushes >= 8000, qPrintable(QStringLiteral("flushes %1").arg(flushes)));
    QVERIFY2(elapsed < 4000, qPrintable(QStringLiteral("elapsed %1 ms").arg(elapsed)));
    view.finalizeStreaming();
}

void TranscriptStreamTest::findSafeBoundaryRules()
{
    const QString text = QStringLiteral("para\n\n---\n\nmore text");

    TranscriptView view;
    view.resize(800, 600);
    view.beginStreaming(makeRecord(QString()));
    view.appendStreamingDelta(text.left(6));
    view.flushStreaming();
    view.appendStreamingDelta(text.mid(6));
    view.flushStreaming();
    view.finalizeStreaming();

    const QString plain = view.document()->toPlainText();
    QVERIFY(plain.contains(QStringLiteral("para")));
    QVERIFY(plain.contains(QStringLiteral("more text")));
    QVERIFY(documentHasRule(view.document()));
}

void TranscriptStreamTest::toolDeniedLine()
{
    const QJsonObject function{
        {QStringLiteral("name"), QStringLiteral("clipboard_read")},
        {QStringLiteral("arguments"), QStringLiteral("{}")},
    };
    const QJsonObject call{
        {QStringLiteral("id"), QStringLiteral("call-1")},
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"), function},
    };

    MessageRecord assistant;
    assistant.role = QStringLiteral("assistant");
    assistant.status = QStringLiteral("complete");
    assistant.model = QStringLiteral("openrouter/deepseek/deepseek-v4-flash");
    assistant.sentAt = QStringLiteral("2026-12-14T20:00:00Z");
    assistant.createdAt = QStringLiteral("2026-12-14T20:00:00Z");
    assistant.toolCalls = QString::fromUtf8(QJsonDocument(QJsonArray{call}).toJson(QJsonDocument::Compact));

    MessageRecord tool;
    tool.role = QStringLiteral("tool");
    tool.status = QStringLiteral("denied");
    tool.text = QStringLiteral("Denied by user: clipboard_read was not run.");
    tool.toolCallId = QStringLiteral("call-1");
    tool.model = assistant.model;
    tool.sentAt = assistant.sentAt;
    tool.createdAt = assistant.createdAt;

    TranscriptView view;
    view.resize(800, 600);
    view.setMessages({assistant, tool});

    const QString plain = view.document()->toPlainText();
    QVERIFY(plain.contains(QStringLiteral("denied by you")));
    QVERIFY(plain.contains(QStringLiteral("⚠")));
    QVERIFY(!plain.contains(QStringLiteral("→ error:")));
}

void TranscriptStreamTest::bodyStartsUnderHeader()
{
    TranscriptView view;
    view.resize(800, 600);
    view.setMessages({ makeRecord(QStringLiteral("Some **bold** text."),
                                  QStringLiteral("complete")) });

    QTextBlock header;
    for (QTextBlock block = view.document()->begin(); block.isValid(); block = block.next()) {
        if (block.text().contains(QStringLiteral("deepseek-v4.1-flash"))) {
            header = block;
            break;
        }
    }

    QVERIFY(header.isValid());
    QVERIFY(!header.text().contains(QLatin1Char('|')));
    QCOMPARE(header.text().count(QLatin1Char('\t')), 1);
    QVERIFY(header.text().startsWith(QStringLiteral("deepseek-v4.1-flash")));

    const QTextBlock body = header.next();
    QVERIFY(body.isValid());
    QCOMPARE(header.blockFormat().topMargin(), 16.0);
    QVERIFY(body.blockFormat().topMargin() < header.blockFormat().topMargin());
    QCOMPARE(body.text(), QStringLiteral("Some bold text."));
    QCOMPARE(body.blockFormat().leftMargin(), 0.0);
}

QTEST_MAIN(TranscriptStreamTest)

#include "TranscriptStreamTest.moc"
