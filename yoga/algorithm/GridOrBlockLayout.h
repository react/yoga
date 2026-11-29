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

// Lays out a grid or block container. It is in a translation unit of its own
// so that compilers cannot inline it into `calculateLayoutImpl`, which every
// flex container runs.
void calculateGridOrBlockLayout(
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

} // namespace facebook::yoga
