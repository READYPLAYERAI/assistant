#pragma once

#include <QString>

struct CalcResult {
    bool ok = false;
    double value = 0.0;
    QString error;
};

class ExpressionParser {
public:
    static CalcResult evaluate(const QString &expression);
};
