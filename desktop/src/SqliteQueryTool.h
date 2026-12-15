#pragma once

#include "Tool.h"

class SqliteQueryTool : public Tool {
public:
    SqliteQueryTool() = default;

    QString name() const override;
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;

private:
    quint64 m_counter = 0;
};
