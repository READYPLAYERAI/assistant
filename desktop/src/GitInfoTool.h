#pragma once

#include "Tool.h"

#include <QSet>

class ProcessCapture;

class GitInfoTool : public Tool {
public:
    GitInfoTool() = default;
    ~GitInfoTool() override;

    QString name() const override;
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;
    bool isConcurrentSafe() const override;
    ToolRisk riskLevel() const override;
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;

private:
    QSet<ProcessCapture *> m_processes;
    quint64 m_generation = 0;
};
