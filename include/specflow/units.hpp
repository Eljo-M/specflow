#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace specflow {

// 4-dimensional physical/financial unit basis:
// [0] Mass (base: g)
// [1] Volume (base: L)
// [2] Time (base: sec)
// [3] Currency (base: USD)
struct DimVec {
    std::int8_t mass = 0;
    std::int8_t volume = 0;
    std::int8_t time = 0;
    std::int8_t currency = 0;

    bool operator==(const DimVec&) const = default;

    bool is_zero() const {
        return mass == 0 && volume == 0 && time == 0 && currency == 0;
    }

    DimVec operator+(const DimVec& o) const {
        return DimVec{
            static_cast<std::int8_t>(mass + o.mass),
            static_cast<std::int8_t>(volume + o.volume),
            static_cast<std::int8_t>(time + o.time),
            static_cast<std::int8_t>(currency + o.currency),
        };
    }

    DimVec operator-(const DimVec& o) const {
        return DimVec{
            static_cast<std::int8_t>(mass - o.mass),
            static_cast<std::int8_t>(volume - o.volume),
            static_cast<std::int8_t>(time - o.time),
            static_cast<std::int8_t>(currency - o.currency),
        };
    }
};

struct RationalScale {
    std::int64_t num = 1;
    std::int64_t den = 1;

    RationalScale() = default;
    RationalScale(std::int64_t n, std::int64_t d);

    bool operator==(const RationalScale&) const = default;

    RationalScale multiply(const RationalScale& o) const;
    RationalScale divide(const RationalScale& o) const;
    double to_double() const { return static_cast<double>(num) / static_cast<double>(den); }
};

struct Unit {
    DimVec dim{};
    RationalScale scale{1, 1};

    bool operator==(const Unit&) const = default;

    static Unit none() { return Unit{}; }
    bool is_none() const { return dim.is_zero() && scale.num == 1 && scale.den == 1; }
    bool same_dimension(const Unit& other) const { return dim == other.dim; }

    Unit multiply(const Unit& other) const;
    Unit divide(const Unit& other) const;

    // Exact conversion multiplier to transform a value in `this` unit into `target`.
    // Precondition: same_dimension(target).
    RationalScale conversion_ratio_to(const Unit& target) const;

    // Look up a single atomic unit name: mg, mcg, g, kg, mL, L, ms, sec, min, hr, cents, USD
    static std::optional<Unit> from_atomic(std::string_view name);

    // Format a human-readable unit string (e.g. "mg", "mg/kg", "USD/hr", "cents").
    std::string to_string() const;
};

} // namespace specflow
