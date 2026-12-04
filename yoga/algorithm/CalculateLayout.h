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

// Keep the provisional bit with the generation passed to recursive layouts
inline constexpr uint32_t provisionalLayoutBit = 1 << 2;

void calculateLayout(
    yoga::Node* node,
    float ownerWidth,
    float ownerHeight,
    Direction ownerDirection);

bool calculateLayoutInternal(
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
    uint32_t generationCount);

std::optional<float> calculateLayoutImpl(
    yoga::Node* const node,
    const float availableWidth,
    const float availableHeight,
    const Direction ownerDirection,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    bool& hasDefiniteHeight,
    const bool performLayout,
    const LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount,
    bool sizesColumnFromItems);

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

// Whether the exact height `node` is laid out at is the main size of an item
// that is not definite: the container is a column whose own height is
// indefinite, and the item has no definite height, no definite flex basis
// (css-flexbox-1 §9.8) and no aspect ratio to take a height from its width.
// Yoga's `flex: <number>` is not a definite flex basis here: it stands for the
// web's, whose basis is `0%`, which an indefinite container cannot resolve.
inline bool isIndefiniteMainSizeOfColumnItem(const yoga::Node* const node) {
  auto owner = node->getOwner();
  while (owner != nullptr && owner->style().display() == Display::Contents) {
    owner = owner->getOwner();
  }
  return owner != nullptr && isColumn(owner->style().flexDirection()) &&
      node->getProcessedDimension(Dimension::Height)
          .resolve(YGUndefined)
          .isUndefined() &&
      node->style().flexBasis().resolve(YGUndefined).isUndefined() &&
      node->style().aspectRatio().isUndefined();
}

void zeroOutLayoutRecursively(yoga::Node* const node);

void cleanupContentsNodesRecursively(yoga::Node* node, bool didPerformLayout);

} // namespace facebook::yoga
