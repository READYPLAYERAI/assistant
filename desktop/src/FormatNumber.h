#pragma once

#include <QString>

#include <cmath>

// Formats a finite double compactly: whole numbers without a decimal point,
// everything else with up to 12 significant digits. Normalises -0 to 0.
inline QString formatNumber(double value)
{
    if (!std::isfinite(value))
        return QStringLiteral("NaN");
    if (value == 0.0)
        value = 0.0; // normalise -0
    if (std::abs(value) < 1e15 && std::floor(value) == value)
        return QString::number(value, 'f', 0);
    return QString::number(value, 'g', 12);
}
