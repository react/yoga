/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/style/StyleValuePool.h>

namespace facebook::yoga {

FloatOptional StyleValuePool::resolveCalc(
    StyleValueHandle handle,
    float referenceLength,
    CalcRule rule) const {
  switch (rule) {
    case CalcRule::None:
      return getCalc<StyleLength>(handle).resolve(referenceLength);
    case CalcRule::IndefiniteAsZero:
      return getCalc<StyleLength>(handle).resolve(
          yoga::isUndefined(referenceLength) ? 0.0f : referenceLength);
    case CalcRule::NonNegative:
      return getCalc<StyleSizeLength>(handle).resolve(referenceLength);
  }
  return FloatOptional{};
}

template <StyleValuePool::CalcRule rule>
FloatOptional StyleValuePool::resolveLength(
    StyleValueHandle handle,
    float referenceLength) const {
  assert(handle.isResolvableLength());
  if ((handle.repr_ & StyleValueHandle::kPercentTypeBit) == 0) {
    return FloatOptional{getStoredValue(handle)};
  }
  if ((handle.repr_ & StyleValueHandle::kCalcTypeBit) != 0) [[unlikely]] {
    return resolveCalc(handle, referenceLength, rule);
  }
  return FloatOptional{getStoredValue(handle) * referenceLength * 0.01f};
}

template FloatOptional StyleValuePool::resolveLength<
    StyleValuePool::CalcRule::None>(StyleValueHandle, float) const;
template FloatOptional StyleValuePool::resolveLength<
    StyleValuePool::CalcRule::IndefiniteAsZero>(StyleValueHandle, float) const;
template FloatOptional StyleValuePool::resolveLength<
    StyleValuePool::CalcRule::NonNegative>(StyleValueHandle, float) const;

} // namespace facebook::yoga
