#pragma once

#include "Tool.h"

#include <QDateTime>
#include <QJsonObject>
#include <QString>

#include <functional>

class TimeTool : public Tool {
public:
    // Test seam: returns the current instant in UTC.
    using Clock = std::function<QDateTime()>;

    explicit TimeTool(Clock clock = {});

    QString name() const override;            // "now"
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;           // 5000
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;                   // no-op

private:
    Clock m_clock;
};
