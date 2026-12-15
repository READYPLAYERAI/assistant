#include "ClipboardReadTool.h"

#include <QClipboard>
#include <QGuiApplication>

#include <algorithm>

namespace {

constexpr int kMaxBytes = 102400;

QString truncatedPrefix(const QString &text)
{
    QByteArray bytes = text.toUtf8();
    if (bytes.size() <= kMaxBytes)
        return text;

    int end = kMaxBytes;
    if (end < bytes.size()
        && (static_cast<unsigned char>(bytes.at(end)) & 0xC0) == 0x80) {
        // The cut falls in the middle of a multi-byte character: skip its
        // continuation bytes, then drop the lead byte as well.
        while (end > 0
               && (static_cast<unsigned char>(bytes.at(end - 1)) & 0xC0) == 0x80) {
            --end;
        }
        if (end > 0)
            --end;
    }

    return QString::fromUtf8(bytes.left(end));
}

} // namespace

ClipboardReadTool::ClipboardReadTool(Reader reader)
    : m_reader(std::move(reader))
{
}

QString ClipboardReadTool::name() const
{
    return QStringLiteral("clipboard_read");
}

QString ClipboardReadTool::description() const
{
    return QStringLiteral(
        "Read the current system clipboard text. Read-only: never modifies the clipboard. "
        "Returns \"(clipboard is empty)\" when there is no text, and truncates very large "
        "content at 100 KiB.");
}

QJsonObject ClipboardReadTool::parameterSchema() const
{
    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), QJsonObject{});
    schema.insert(QStringLiteral("additionalProperties"), false);
    return schema;
}

int ClipboardReadTool::timeoutMs() const
{
    return 5000;
}

void ClipboardReadTool::run(const QJsonObject &arguments,
                            std::function<void(const ToolResult &)> done)
{
    Q_UNUSED(arguments);

    const QString text =
        m_reader ? m_reader() : (qApp ? QGuiApplication::clipboard()->text() : QString());

    if (text.isEmpty()) {
        done(ToolResult{true, QStringLiteral("(clipboard is empty)"), {}});
        return;
    }

    const QByteArray bytes = text.toUtf8();
    if (bytes.size() <= kMaxBytes) {
        done(ToolResult{true, text, {}});
        return;
    }

    const QString output =
        truncatedPrefix(text) + QStringLiteral("\n[truncated at 100 KiB]");
    done(ToolResult{true, output, {}});
}

void ClipboardReadTool::cancel()
{
}
