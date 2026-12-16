/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

/*
 * Fast path (see yoga/YGFastPath.h).
 *
 * The fast path keeps a flattened copy ("cache") of the trees it laid out, per
 * thread, with pointers to their nodes. A later layout reads only the nodes
 * marked dirty, so a cache relies on two things: the nodes it points to are
 * alive, and whatever changed since has marked its root dirty. Yoga does not
 * promise either. Nodes can be finalized, mounted elsewhere, given to another
 * owner, swapped or given a measure function without marking anything, and
 * another thread, or the layout of another root, clears dirty flags.
 *
 * So each node that a cache relies on has a stamp with the id of that cache,
 * and whatever may break what the cache relies on revokes it, from any thread:
 * replacing a child, giving the node another config or another owner, and
 * laying it out on its own. So does adding or removing a measure function,
 * unless the node is dirty by the next layout. The root's stamp says that it is
 * the root: a cache is found by it, so laying the tree out on another thread,
 * or mounting it in another tree, only has to change that.
 *
 * What the owner removed, and was marked dirty for, concerns the cache no more:
 * such nodes may change in any way, and be freed, on any thread and during a
 * layout. The cache does not use them. Their stamp says so (kFastPathDetached).
 * The one exception is a node that its owner has again by the next layout: what
 * is below it is still known if no layout by the regular algorithm, which
 * clears dirty flags, and no other cache came in between.
 *
 * A new node, a copy and a node that was reset have no stamp. The pointer and
 * the stamp together therefore identify a node, also if it has the address of
 * one that was freed. Only a node's owner claims it: trees that share nodes
 * with others have no cache.
 *
 * What is below a display:none node changes without marking the root dirty, so
 * a cache has no pointers to it, and claims it only while all of it is clean.
 *
 * Forgetting to call fastPathNoteDetached costs a revoked cache, not a wrong
 * layout.
 */

#pragma once

#include <yoga/enums/Direction.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

bool fastPathEnabled();

// Called by calculateLayout before a stock layout of `root` (keeps caches
// valid).
void fastPathNoteStockLayout(yoga::Node* root);

// Called when something about the node changed that the cache that relies on it
// may not notice: revokes the cache.
void fastPathNoteChanged(const yoga::Node* node);

// Called by setOwner before the owner of a node with a stamp changes.
void fastPathNoteOwnerChanged(yoga::Node* node);

// Called before the owner of a node that it removed from its children resets
// the node's owner. Either the owner is marked dirty before the next layout, or
// it is deleted.
inline void fastPathNoteDetached(yoga::Node* node) {
  if (node->getFastPathStamp() != 0) {
    node->setFastPathStamp(node->getFastPathStamp() | kFastPathDetached);
  }
}

// Called before a node is deleted.
void fastPathNoteRootFreed(const yoga::Node* node);
inline void fastPathNoteFreed(const yoga::Node* node) {
  if ((node->getFastPathStamp() & kFastPathRoot) != 0) {
    fastPathNoteRootFreed(node);
  }
}

// Called when something about a node with a stamp changed that marks it dirty,
// also if it is dirty already. The next layout reads it again: this matters
// only if a measure function changes the tree that is being laid out.
void fastPathNoteDirty(const yoga::Node* node);

// Called when a node may become the child of a node that does not own it.
void fastPathNoteShared();

// Called when a node with a stamp gets its first measure function or loses it.
void fastPathNoteMeasureFuncChanged(const yoga::Node* node);

// Called when the version or web defaults of a config changed.
void fastPathNoteConfigChanged();

// Called when the type of a node with a stamp changes. Stock pixel-grid
// rounding re-reads every node's type on each layout, while the fast path only
// re-rounds what changed.
void fastPathNoteNodeTypeChanged(yoga::Node* node);

#ifdef YG_FAST_PATH_TESTS
// Interrupt the next layout at this step of its passes, if not 0.
extern thread_local uint32_t gFastPathTestCallsLeft;
#endif

// Lays out the whole tree rooted at `root` if it is eligible; returns false
// (touching nothing) otherwise. Does not round to the pixel grid.
bool tryFastPathLayout(
    yoga::Node* root,
    float ownerWidth,
    float ownerHeight,
    Direction ownerDirection);

} // namespace facebook::yoga
