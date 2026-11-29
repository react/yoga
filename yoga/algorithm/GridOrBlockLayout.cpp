/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/algorithm/BlockLayout.h>
#include <yoga/algorithm/GridOrBlockLayout.h>
#include <yoga/algorithm/grid/GridLayout.h>

namespace facebook::yoga {

void calculateGridOrBlockLayout(
    yoga::Node* const node,
    const float availableWidth,
    const float availableHeight,
    const LayoutOwnerContext ownerContext,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    const bool performLayout,
    const LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  if (node->style().display() == Display::Grid) {
    calculateGridLayoutInternal(
        node,
        availableWidth,
        availableHeight,
        ownerDirectionFromContext(ownerContext),
        widthSizingMode,
        heightSizingMode,
        ownerWidth,
        ownerHeight,
        performLayout,
        reason,
        layoutMarkerData,
        depth,
        generationCount);
    return;
  }
  calculateBlockLayout(
      node,
      availableWidth,
      availableHeight,
      node->getLayout().direction(),
      widthSizingMode,
      heightSizingMode,
      ownerWidth,
      ownerHeight,
      isBlockFlowContext(ownerContext),
      performLayout,
      layoutMarkerData,
      depth,
      generationCount);
}

} // namespace facebook::yoga
