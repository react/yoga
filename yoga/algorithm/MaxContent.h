/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <utility>

#include <yoga/algorithm/FlexDirection.h>
#include <yoga/algorithm/SizingMode.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

// A size on one axis and the mode to lay a node out in on it
struct SizedAxis {
  float size;
  SizingMode sizingMode;
};

// Resolves the `max-content` cross size of the flex item `node` at its outer
// main size `mainSize`: an outer size, or undefined for a height the item's own
// layout finds. Records the size as the item's processed cross size, so that
// its container does not stretch it.
SizedAxis resolveMaxContentCrossSize(
    yoga::Node* node,
    FlexDirection crossAxis,
    float mainSize,
    Direction direction,
    float ownerWidth,
    float ownerHeight,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount);

// Clears the percentage flex bases stored in the children of `node`, so that a
// layout at the size a measurement found computes them again where the
// measurement had no size to resolve them against. A flex basis in points keeps
// the item's contribution from the measurement, which its content may have
// floored.
void clearPercentageFlexBases(yoga::Node* node);

// The border-box size `node`'s aspect ratio transfers from the border-box size
// `size` on dimension `from`, through the box its `box-sizing` selects
float transferAspectRatio(
    const yoga::Node* node,
    float size,
    Dimension from,
    Direction direction,
    float ownerWidth);

// Bounds the border-box width `width` of `node`, a `max-content` width that
// its aspect ratio relates to its height, by the minimum and maximum heights
// the ratio transfers to the width (css-sizing-4 §4.4). Layout applies the
// box's own minimum and maximum width afterwards, which override these.
float boundByTransferredHeightLimits(
    const yoga::Node* node,
    float width,
    Direction direction,
    float ownerWidth,
    float ownerHeight);

// The height of `node`, just measured, at the border-box width `width` under a
// `max-content` height and its aspect ratio: the height the ratio transfers
// from the width, or its content height where that is larger and the content
// height is the box's automatic minimum, which an explicit `min-height` or
// clipping turns off (css-sizing-4 §4.2 and §4.3)
float maxContentHeightWithAspectRatio(
    const yoga::Node* node,
    float width,
    Direction direction,
    float ownerWidth);

// Sizes a root with a `max-content` width or height: as though the owner gave
// no size on that axis, and through its aspect ratio, which gives a
// `max-content` width the size it transfers from an exact height, or else
// gives the height the size it transfers from the width the root measures
std::pair<SizedAxis, SizedAxis> resolveMaxContentRootSize(
    yoga::Node* node,
    Direction ownerDirection,
    float ownerWidth,
    float ownerHeight,
    SizedAxis width,
    SizedAxis height,
    LayoutData& layoutMarkerData,
    uint32_t generationCount);

} // namespace facebook::yoga
