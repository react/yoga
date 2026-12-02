/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <cmath>

#include <yoga/Yoga.h>

#include <yoga/algorithm/SizingMode.h>
#include <yoga/numeric/Comparison.h>

namespace facebook::yoga {

struct CachedMeasurement {
  float availableWidth{-1};
  float availableHeight{-1};
  float computedWidth{-1};
  float computedHeight{-1};

  float ownerWidth{-1};
  float ownerHeight{-1};

  // Keep the two modes and the flag together in one four-byte slot
  SizingMode widthSizingMode{SizingMode::MaxContent};
  SizingMode heightSizingMode{SizingMode::MaxContent};

  // Whether the node's height was definite, so that its children's percentage
  // heights resolved against it.
  bool hasDefiniteHeight{true};

  // Tag the width mode so an ordinary lookup compares the same one-byte key
  static constexpr uint8_t contentSizedRootPassMask = 0x80;

  static SizingMode contentSizedRootWidthMode(SizingMode mode) {
    return static_cast<SizingMode>(
        static_cast<uint8_t>(mode) | contentSizedRootPassMask);
  }

  static bool needsWidthDependentFlexBasisRefresh(
      SizingMode requestedWidthMode,
      SizingMode cachedWidthMode) {
    return ((static_cast<uint8_t>(requestedWidthMode) |
             static_cast<uint8_t>(cachedWidthMode)) &
            contentSizedRootPassMask) != 0;
  }

  static SizingMode widthSizingModeForLayout(SizingMode mode) {
    return static_cast<SizingMode>(
        static_cast<uint8_t>(mode) & ~contentSizedRootPassMask);
  }

  // Keep the history of the layout while invalidating its cached dimensions
  void invalidateWidthSizingMode() {
    widthSizingMode = static_cast<SizingMode>(
        (static_cast<uint8_t>(widthSizingMode) & contentSizedRootPassMask) |
        static_cast<uint8_t>(SizingMode::MaxContent));
  }

  bool operator==(CachedMeasurement measurement) const {
    bool isEqual = widthSizingMode == measurement.widthSizingMode &&
        heightSizingMode == measurement.heightSizingMode &&
        hasDefiniteHeight == measurement.hasDefiniteHeight;

    if (!yoga::isUndefined(availableWidth) ||
        !yoga::isUndefined(measurement.availableWidth)) {
      isEqual = isEqual && availableWidth == measurement.availableWidth;
    }
    if (!yoga::isUndefined(availableHeight) ||
        !yoga::isUndefined(measurement.availableHeight)) {
      isEqual = isEqual && availableHeight == measurement.availableHeight;
    }
    if (!yoga::isUndefined(computedWidth) ||
        !yoga::isUndefined(measurement.computedWidth)) {
      isEqual = isEqual && computedWidth == measurement.computedWidth;
    }
    if (!yoga::isUndefined(computedHeight) ||
        !yoga::isUndefined(measurement.computedHeight)) {
      isEqual = isEqual && computedHeight == measurement.computedHeight;
    }
    if (!yoga::isUndefined(ownerWidth) ||
        !yoga::isUndefined(measurement.ownerWidth)) {
      isEqual = isEqual && ownerWidth == measurement.ownerWidth;
    }
    if (!yoga::isUndefined(ownerHeight) ||
        !yoga::isUndefined(measurement.ownerHeight)) {
      isEqual = isEqual && ownerHeight == measurement.ownerHeight;
    }

    return isEqual;
  }
};

} // namespace facebook::yoga
