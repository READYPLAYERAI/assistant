#pragma once

#include "Tool.h"

class YamlQueryTool : public Tool {
public:
    YamlQueryTool() = default;

    QString name() const override;
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;
};
