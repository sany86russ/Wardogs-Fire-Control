#pragma once

#include <cmath>
#include <limits>

namespace wardogs::detail {

// A WARDOGS map label has two decimals. Subtracting two such labels can
// move an integer metre just below a table knot or a half-step. Only
// remove binary noise, never round general map distances before lookup.
inline double table_distance(double metres, double table_maximum) noexcept {
    const double nearest = std::round(metres);
    const double tolerance = 32.0 * std::numeric_limits<double>::epsilon() * table_maximum;
    return nearest > 0.0 && std::abs(metres - nearest) <= tolerance ? nearest : metres;
}

} // namespace wardogs::detail
