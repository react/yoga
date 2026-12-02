/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/algorithm/FlexBasis.h>

namespace facebook::yoga {

// Compile the refreshing variants apart from FlexBasis.cpp, so that they do not
// change how the compiler inlines the ordinary flex-basis loop there

FlexBasisResult computeRefreshedFlexBases(
    yoga::Node* const node,
    const float availableInnerWidth,
    const float availableInnerHeight,
    const float ownerWidth,
    const float ownerHeight,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    Direction direction,
    FlexDirection mainAxis,
    bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  return computeFlexBasisForChildren<false, true>(
      node,
      availableInnerWidth,
      availableInnerHeight,
      ownerWidth,
      ownerHeight,
      widthSizingMode,
      heightSizingMode,
      direction,
      mainAxis,
      performLayout,
      layoutMarkerData,
      depth,
      generationCount);
}

FlexBasisResult computeRefreshedContentSizedRowFlexBases(
    yoga::Node* const node,
    const float availableInnerWidth,
    const float availableInnerHeight,
    const float ownerWidth,
    const float ownerHeight,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    Direction direction,
    FlexDirection mainAxis,
    bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  return computeFlexBasisForChildren<true, true>(
      node,
      availableInnerWidth,
      availableInnerHeight,
      ownerWidth,
      ownerHeight,
      widthSizingMode,
      heightSizingMode,
      direction,
      mainAxis,
      performLayout,
      layoutMarkerData,
      depth,
      generationCount);
}

} // namespace facebook::yoga
