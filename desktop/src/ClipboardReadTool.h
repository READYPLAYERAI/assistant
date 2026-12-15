#pragma once

#include "Tool.h"

#include <QString>

#include <functional>

class ClipboardReadTool : public Tool {
public:
    // Test seam: returns the current clipboard text.
    using Reader = std::function<QString()>;

    explicit ClipboardReadTool(Reader reader = {});

    QString name() const override;            // "clipboard_read"
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;           // 5000
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;                   // no-op

private:
    Reader m_reader;
};
