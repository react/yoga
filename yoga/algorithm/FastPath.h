/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

/*
 * Two-sweep fast path (see yoga/YGFastPath.h).
 */

#pragma once

#include <yoga/enums/Direction.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

bool fastPathEnabled();

// Called by calculateLayout before a stock layout of `root` (keeps caches
// valid).
void fastPathNoteStockLayout(yoga::Node* root);

// Called before a node is deleted: forgets any cached state keyed by it.
void fastPathNoteNodeFreed(const yoga::Node* node);

// Called when a node's type changes. Stock pixel-grid rounding re-reads every
// node's type on each layout, while the fast path only re-rounds what
// changed, so the tree's next fast layout re-rounds every node.
void fastPathNoteNodeTypeChanged(yoga::Node* node);

// Called by YGNodeClone before it copies `node`.
void fastPathNoteNodeCloned(const yoga::Node* node);

// Lays out the whole tree rooted at `root` if it is eligible; returns false
// (touching nothing) otherwise. Does not round to the pixel grid.
bool tryFastPathLayout(
    yoga::Node* root,
    float ownerWidth,
    float ownerHeight,
    Direction ownerDirection);

} // namespace facebook::yoga
