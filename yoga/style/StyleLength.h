/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <yoga/enums/Unit.h>
#include <yoga/numeric/FloatOptional.h>
#include <yoga/style/StyleLengthUnit.h>

namespace facebook::yoga {

/**
 * Style::Length represents a CSS Value which may be one of:
 * 1. Undefined
 * 2. A keyword (e.g. auto)
 * 3. A CSS <length-percentage> value:
 *    a. <length> value (e.g. 10px)
 *    b. <percentage> value of a reference <length>
 *
 * References:
 * 1. https://www.w3.org/TR/css-values-4/#lengths
 * 2. https://www.w3.org/TR/css-values-4/#percentage-value
 * 3. https://www.w3.org/TR/css-values-4/#mixed-percentages
 */
class StyleLength {
 public:
  constexpr StyleLength() = default;

  constexpr static StyleLength points(float value) {
    return yoga::isUndefined(value) || yoga::isinf(value)
        ? undefined()
        : StyleLength{FloatOptional{value}, Unit::Point};
  }

  constexpr static StyleLength percent(float value) {
    return yoga::isUndefined(value) || yoga::isinf(value)
        ? undefined()
        : StyleLength{FloatOptional{value}, Unit::Percent};
  }

  // calc(<points>px + <percent>%): what a math expression simplifies to when
  // it only adds, subtracts, and multiplies or divides by numbers (css-values-4
  // §10.10.1). It stays a percentage when `percent` is zero (css-sizing-3
  // §5.2.1).
  constexpr static StyleLength calc(float points, float percent) {
    return yoga::isUndefined(points) || yoga::isinf(points) ||
            yoga::isUndefined(percent) || yoga::isinf(percent)
        ? undefined()
        : StyleLength{points, percent};
  }

  constexpr static StyleLength ofAuto() {
    return StyleLength{{}, Unit::Auto};
  }

  constexpr static StyleLength undefined() {
    return StyleLength{{}, Unit::Undefined};
  }

  constexpr bool isAuto() const {
    return unit_.is(Unit::Auto);
  }

  constexpr bool isUndefined() const {
    return unit_.is(Unit::Undefined);
  }

  constexpr bool isPoints() const {
    return unit_.is(Unit::Point);
  }

  constexpr bool isPercent() const {
    return unit_.is(Unit::Percent);
  }

  constexpr bool isDefined() const {
    return !isUndefined();
  }

  constexpr bool isCalc() const {
    return unit_.isCalc();
  }

  // Whether the length depends on the reference length it resolves against
  constexpr bool hasPercentage() const {
    return unit_.hasPercentage();
  }

  // The number of points or percent. A calc has two, so it has none here.
  constexpr FloatOptional value() const {
    return isCalc() ? FloatOptional{} : value_;
  }

  constexpr float calcPoints() const {
    return value_.unwrap();
  }

  constexpr float calcPercent() const {
    return unit_.calcPercent();
  }

  constexpr FloatOptional resolve(float referenceLength) {
    if (!unit_.isResolvable()) {
      return FloatOptional{};
    }
    if (isPoints()) {
      return value_;
    }
    if (isPercent()) {
      return FloatOptional{value_.unwrap() * referenceLength * 0.01f};
    }
    return FloatOptional{
        value_.unwrap() + calcPercent() * referenceLength * 0.01f};
  }

  explicit constexpr operator YGValue() const {
    return YGValue{value().unwrap(), unscopedEnum(unit_.unit())};
  }

  constexpr bool operator==(const StyleLength& rhs) const {
    return unit_ == rhs.unit_ && value_ == rhs.value_;
  }

  bool inexactEquals(const StyleLength& other) const {
    return unit_.inexactEquals(other.unit_) &&
        facebook::yoga::inexactEquals(value_, other.value_);
  }

 private:
  // We intentionally do not allow direct construction using value and unit, to
  // avoid invalid, or redundant combinations.
  constexpr StyleLength(FloatOptional value, Unit unit)
      : value_(value), unit_(unit) {}

  constexpr StyleLength(float points, float percent)
      : value_(points), unit_(percent) {}

  FloatOptional value_{};
  StyleLengthUnit unit_{Unit::Undefined};
};

inline bool inexactEquals(const StyleLength& a, const StyleLength& b) {
  return a.inexactEquals(b);
}

} // namespace facebook::yoga
