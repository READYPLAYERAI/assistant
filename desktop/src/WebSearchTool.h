#pragma once

#include "Tool.h"

class SearchProvider;

class WebSearchTool : public Tool {
public:
    explicit WebSearchTool(SearchProvider *provider);

    QString name() const override;
    QString description() const override;
    QJsonObject parameterSchema() const override;
    int timeoutMs() const override;
    void run(const QJsonObject &arguments,
             std::function<void(const ToolResult &)> done) override;
    void cancel() override;

private:
    SearchProvider *m_provider = nullptr;
};
