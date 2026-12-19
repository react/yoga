/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <bit>
#include <cstdint>
#include <limits>

#include <yoga/enums/Unit.h>
#include <yoga/numeric/Comparison.h>

namespace facebook::yoga {

// A finite calc percentage uses the same word as the tag of a simple length
class StyleLengthUnit {
  friend class StyleLength;
  friend class StyleSizeLength;

  explicit constexpr StyleLengthUnit(Unit unit) : bits_(encode(unit)) {}

  explicit constexpr StyleLengthUnit(float calcPercent)
      : bits_(std::bit_cast<uint32_t>(calcPercent)) {}

  constexpr bool is(Unit unit) const {
    return bits_ == encode(unit);
  }

  constexpr bool isCalc() const {
    return bits_ < FirstUnitTag;
  }

  constexpr bool hasPercentage() const {
    return bits_ <= FirstUnitTag;
  }

  constexpr bool isResolvable() const {
    return bits_ <= FirstUnitTag + 1;
  }

  constexpr Unit unit() const {
    return isCalc() ? Unit::Calc
                    : static_cast<Unit>(unitCode(bits_ & UnitMask));
  }

  constexpr float calcPercent() const {
    return isCalc() ? std::bit_cast<float>(bits_) : 0.0f;
  }

  constexpr bool operator==(StyleLengthUnit other) const {
    return bits_ == other.bits_ ||
        (isCalc() && other.isCalc() &&
         std::bit_cast<float>(bits_) == std::bit_cast<float>(other.bits_));
  }

  bool inexactEquals(StyleLengthUnit other) const {
    return bits_ == other.bits_ ||
        (isCalc() && other.isCalc() &&
         yoga::inexactEquals(
             std::bit_cast<float>(bits_), std::bit_cast<float>(other.bits_)));
  }

  static_assert(std::numeric_limits<float>::is_iec559);

  // Percent and point use the first two tags so one comparison identifies
  // resolvable lengths. Finite calc terms sort below every unit tag.
  static constexpr uint32_t UnitMask = 0b111;
  static constexpr uint32_t FirstUnitTag = ~UnitMask;
  static_assert(ordinalCount<Unit>() <= 8);
  static_assert(to_underlying(Unit::Percent) - to_underlying(Unit::Point) == 1);

  // Subtracting from the percent ordinal modulo eight also decodes the tag.
  static constexpr uint32_t unitCode(uint32_t unit) {
    return (to_underlying(Unit::Percent) - unit) & UnitMask;
  }

  static constexpr uint32_t encode(Unit unit) {
    return FirstUnitTag | unitCode(to_underlying(unit));
  }

  uint32_t bits_;
};

} // namespace facebook::yoga
