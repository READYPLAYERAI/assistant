#pragma once

#include <QString>
#include <QStringList>

struct UnitResult {
    bool ok = false;
    double value = 0.0;
    QString fromUnit;   // canonical name of the source unit
    QString toUnit;     // canonical name of the target unit
    QString category;
    QString error;
};

class UnitConverter {
public:
    static UnitResult convert(double value, const QString &from, const QString &to);
    static QStringList categories();
};
