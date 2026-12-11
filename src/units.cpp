#include "specflow/units.hpp"

#include <cstdlib>
#include <numeric>
#include <sstream>

namespace specflow {

RationalScale::RationalScale(std::int64_t n, std::int64_t d) : num(n), den(d) {
    if (den == 0) {
        den = 1;
    }
    if (den < 0) {
        num = -num;
        den = -den;
    }
    if (num == 0) {
        den = 1;
        return;
    }
    std::int64_t g = std::gcd(std::llabs(num), std::llabs(den));
    if (g > 1) {
        num /= g;
        den /= g;
    }
}

RationalScale RationalScale::multiply(const RationalScale& o) const {
    std::int64_t g1 = std::gcd(std::llabs(num), std::llabs(o.den));
    std::int64_t g2 = std::gcd(std::llabs(o.num), std::llabs(den));
    std::int64_t n = (num / g1) * (o.num / g2);
    std::int64_t d = (den / g2) * (o.den / g1);
    return RationalScale(n, d);
}

RationalScale RationalScale::divide(const RationalScale& o) const {
    return multiply(RationalScale(o.den, o.num));
}

Unit Unit::multiply(const Unit& other) const {
    return Unit{dim + other.dim, scale.multiply(other.scale)};
}

Unit Unit::divide(const Unit& other) const {
    return Unit{dim - other.dim, scale.divide(other.scale)};
}

RationalScale Unit::conversion_ratio_to(const Unit& target) const {
    return scale.divide(target.scale);
}

std::optional<Unit> Unit::from_atomic(std::string_view name) {
    if (name == "mcg") return Unit{DimVec{1, 0, 0, 0}, RationalScale(1, 1000000)};
    if (name == "mg")  return Unit{DimVec{1, 0, 0, 0}, RationalScale(1, 1000)};
    if (name == "g")   return Unit{DimVec{1, 0, 0, 0}, RationalScale(1, 1)};
    if (name == "kg")  return Unit{DimVec{1, 0, 0, 0}, RationalScale(1000, 1)};

    if (name == "mL")  return Unit{DimVec{0, 1, 0, 0}, RationalScale(1, 1000)};
    if (name == "L")   return Unit{DimVec{0, 1, 0, 0}, RationalScale(1, 1)};

    if (name == "ms")  return Unit{DimVec{0, 0, 1, 0}, RationalScale(1, 1000)};
    if (name == "sec") return Unit{DimVec{0, 0, 1, 0}, RationalScale(1, 1)};
    if (name == "min") return Unit{DimVec{0, 0, 1, 0}, RationalScale(60, 1)};
    if (name == "hr")  return Unit{DimVec{0, 0, 1, 0}, RationalScale(3600, 1)};

    if (name == "cents") return Unit{DimVec{0, 0, 0, 1}, RationalScale(1, 100)};
    if (name == "USD")   return Unit{DimVec{0, 0, 0, 1}, RationalScale(1, 1)};

    return std::nullopt;
}

std::string Unit::to_string() const {
    if (is_none()) {
        return "unitless";
    }
    // Check common single-dimension and clinical/financial compound units first.
    if (dim == DimVec{1, 0, 0, 0}) {
        if (scale == RationalScale(1, 1000000)) return "mcg";
        if (scale == RationalScale(1, 1000))    return "mg";
        if (scale == RationalScale(1, 1))       return "g";
        if (scale == RationalScale(1000, 1))    return "kg";
    }
    if (dim == DimVec{0, 1, 0, 0}) {
        if (scale == RationalScale(1, 1000)) return "mL";
        if (scale == RationalScale(1, 1))    return "L";
    }
    if (dim == DimVec{0, 0, 1, 0}) {
        if (scale == RationalScale(1, 1000)) return "ms";
        if (scale == RationalScale(1, 1))    return "sec";
        if (scale == RationalScale(60, 1))   return "min";
        if (scale == RationalScale(3600, 1)) return "hr";
    }
    if (dim == DimVec{0, 0, 0, 1}) {
        if (scale == RationalScale(1, 100)) return "cents";
        if (scale == RationalScale(1, 1))   return "USD";
    }
    // Common compound clinical/financial ratios:
    if (dim == DimVec{0, 0, 0, 0}) {
        if (scale == RationalScale(1, 1000000)) return "mg/kg";
        if (scale == RationalScale(1, 1000000000)) return "mcg/kg";
    }
    if (dim == DimVec{1, -1, 0, 0}) {
        if (scale == RationalScale(1, 1))    return "mg/mL";
        if (scale == RationalScale(1, 1000)) return "mcg/mL";
    }
    if (dim == DimVec{1, 0, -1, 0}) {
        if (scale == RationalScale(1, 1000))    return "mg/sec";
        if (scale == RationalScale(1, 3600000)) return "mg/hr";
    }
    if (dim == DimVec{0, 0, -1, 0}) {
        if (scale == RationalScale(1, 3600000000)) return "mg/kg/hr";
    }
    if (dim == DimVec{0, 0, -1, 1}) {
        if (scale == RationalScale(1, 3600)) return "USD/hr";
        if (scale == RationalScale(1, 100))  return "cents/sec";
    }

    // Generic fallback representation: scale * g^m * L^v * sec^t * USD^c
    std::ostringstream oss;
    if (!(scale.num == 1 && scale.den == 1)) {
        oss << "(" << scale.num;
        if (scale.den != 1) {
            oss << "/" << scale.den;
        }
        oss << ")*";
    }
    auto emit_dim = [&](const char* name, std::int8_t exp, bool& first) {
        if (exp == 0) return;
        if (!first) oss << "*";
        first = false;
        oss << name;
        if (exp != 1) oss << "^" << static_cast<int>(exp);
    };
    bool first = true;
    emit_dim("g", dim.mass, first);
    emit_dim("L", dim.volume, first);
    emit_dim("sec", dim.time, first);
    emit_dim("USD", dim.currency, first);
    if (first) {
        oss << "1";
    }
    return oss.str();
}

} // namespace specflow
