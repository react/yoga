/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <optional>

#include <yoga/algorithm/FlexDirection.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

inline bool takesFlexColumnItemWidths(const yoga::Node* node) {
  const auto& style = node->style();
  return style.display() == Display::Flex && node->getChildCount() != 0 &&
      isColumn(style.flexDirection()) && style.flexWrap() == Wrap::NoWrap &&
      !node->hasErrata(Errata::FlexColumnIntrinsicWidthUsesFlexedHeight);
}

bool canSizeFlexColumnWithPossibleRatioItem(
    const yoga::Node* node,
    Direction ownerDirection);

inline bool hasPossibleColumnRatioItem(const yoga::Node* node) {
  if (node->hasContentsChildren()) {
    return true;
  }
  for (const auto* child : node->getChildren()) {
    if (child->style().hasAspectRatio()) {
      return true;
    }
  }
  return false;
}

inline bool canSizeFlexColumnFromItems(
    const yoga::Node* node,
    Direction ownerDirection) {
  return hasPossibleColumnRatioItem(node) &&
      canSizeFlexColumnWithPossibleRatioItem(node, ownerDirection);
}

bool needsColumnIntrinsicWidth(
    const yoga::Node* node,
    Direction ownerDirection,
    float availableWidth,
    SizingMode widthSizingMode);

void clearProvisionalFlexBases(
    yoga::Node* node,
    uint32_t generationCount,
    bool beforeProbing);

float measureFlexColumnContentFloor(
    yoga::Node* node,
    Direction ownerDirection,
    float ownerHeight,
    float stretchedHeight,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount);

// The border-box width of a flex item, without its margins, from its content
// or from its height through its aspect ratio (css-sizing-4 §4.4). Only an
// authored height supplies a preferred ratio width. The item's height resolves
// against `ownerHeight`, and its minimum and maximum heights against
// `boundsOwnerHeight`, as its container's flex layout resolves them.
float columnItemBorderBoxWidth(
    yoga::Node* child,
    Direction direction,
    float ownerHeight,
    float boundsOwnerHeight,
    bool minContent,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount);

float flexColumnRatioSourceHeight(
    const yoga::Node* item,
    Direction direction,
    float ownerHeight,
    float ownerWidth,
    float height);

bool tryLayoutColumnFromItemWidths(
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
    std::optional<float>& rowExactWidth);

} // namespace facebook::yoga
