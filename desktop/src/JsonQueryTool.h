#pragma once

#include "Tool.h"

class JsonQueryTool : public Tool {
public:
    JsonQueryTool() = default;

    QString name() const override;
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;
};
