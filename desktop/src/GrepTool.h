#pragma once

#include "Tool.h"

#include <QObject>
#include <QSet>

class ProcessCapture;

class GrepTool : public QObject, public Tool {
public:
    GrepTool() = default;

    QString name() const override;
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;

private:
    QSet<ProcessCapture *> m_running;
};
