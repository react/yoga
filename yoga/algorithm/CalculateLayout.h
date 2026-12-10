/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <optional>

#include <yoga/Yoga.h>
#include <yoga/algorithm/FlexDirection.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

void calculateLayout(
    yoga::Node* node,
    float ownerWidth,
    float ownerHeight,
    Direction ownerDirection);

bool calculateLayoutInternal(
    yoga::Node* node,
    float availableWidth,
    float availableHeight,
    LayoutOwnerContext ownerContext,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    float ownerWidth,
    float ownerHeight,
    bool performLayout,
    LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount);

inline bool calculateLayoutInternal(
    yoga::Node* node,
    float availableWidth,
    float availableHeight,
    Direction ownerDirection,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    float ownerWidth,
    float ownerHeight,
    bool performLayout,
    LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount) {
  return calculateLayoutInternal(
      node,
      availableWidth,
      availableHeight,
      layoutOwnerContext(ownerDirection),
      widthSizingMode,
      heightSizingMode,
      ownerWidth,
      ownerHeight,
      performLayout,
      reason,
      layoutMarkerData,
      depth,
      generationCount);
}

std::optional<float> calculateLayoutImpl(
    yoga::Node* node,
    float availableWidth,
    float availableHeight,
    LayoutOwnerContext ownerContext,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    float ownerWidth,
    float ownerHeight,
    bool hasDefiniteHeight,
    bool performLayout,
    LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount);

// Whether the exact height `node` is laid out at is the main size of an item
// that is not definite: the container is a column whose own height is
// indefinite, and the item has no definite height, no definite flex basis
// (css-flexbox-1 §9.8) and no aspect ratio to take a height from its width.
// Yoga's `flex: <number>` is not a definite flex basis here: it stands for the
// web's, whose basis is `0%`, which an indefinite container cannot resolve.
static inline bool isIndefiniteMainSizeOfColumnItem(
    const yoga::Node* const node,
    const float ownerHeight) {
  if (yoga::isDefined(ownerHeight)) {
    return false;
  }
  auto owner = node->getOwner();
  while (owner != nullptr && owner->style().display() == Display::Contents) {
    owner = owner->getOwner();
  }
  return owner != nullptr && isColumn(owner->style().flexDirection()) &&
      node->getProcessedDimension(Dimension::Height)
          .resolve(ownerHeight)
          .isUndefined() &&
      node->style().flexBasis().resolve(ownerHeight).isUndefined() &&
      node->style().aspectRatio().isUndefined();
}

void constrainMaxSizeForMode(
    const yoga::Node* node,
    Direction direction,
    FlexDirection axis,
    float ownerAxisSize,
    float ownerWidth,
    /*in_out*/ SizingMode* mode,
    /*in_out*/ float* size);

float calculateAvailableInnerDimension(
    const yoga::Node* const node,
    const Direction direction,
    const Dimension dimension,
    const float availableDim,
    float paddingAndBorder,
    const float ownerDim,
    const float ownerWidth);

void zeroOutLayoutRecursively(yoga::Node* const node);

void cleanupContentsNodesRecursively(yoga::Node* node, bool didPerformLayout);

} // namespace facebook::yoga
