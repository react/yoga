/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <yoga/algorithm/SizingMode.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

// Whether `display` lays its children out as block-level boxes
inline bool isBlockContainer(const Display display) {
  return display == Display::Block || display == Display::FlowRoot;
}

inline bool isBlockContainer(const yoga::Node* const node) {
  return isBlockContainer(node->style().display());
}

// Sizes a block container and lays out its children as block-level boxes
// in a block formatting context (CSS 2.1 §9.4.1). The parameters are those of
// `calculateLayoutImpl`, which has resolved the node's direction, margin,
// border and padding.
void calculateBlockLayout(
    yoga::Node* node,
    float availableWidth,
    float availableHeight,
    Direction direction,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    float ownerWidth,
    float ownerHeight,
    bool inBlockFlow,
    bool performLayout,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount);

} // namespace facebook::yoga
