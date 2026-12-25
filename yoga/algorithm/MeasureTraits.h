/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <yoga/Yoga.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

// What in the styles of a node's subtree can make the node measure differently
// in an available size that its content fits in. Without any of these, a node
// that was measured within a size gives the same answer in each smaller size
// that still fits the answer, and at exactly the size of the answer.
enum MeasureTrait : uint16_t {
  // The subtree depends on the exact available width (or height), for example
  // through a percentage
  kDependsOnWidth = 1 << 0,
  kDependsOnHeight = 1 << 1,
  // The subtree has items along the axis that flex, so that its size can depend
  // on whether the size is definite
  kFlexesWidth = 1 << 2,
  kFlexesHeight = 1 << 3,
  // The subtree has a node with a measure function whose width (or height) is
  // that of the node, for example because it is stretched
  kHasContentOfWidth = 1 << 4,
  kHasContentOfHeight = 1 << 5,
  // Such a node can be smaller than that when the size is not exact. An exact
  // size then stretches it to a size that it was not measured in, where it can
  // answer anything: an image gets higher when it gets wider.
  kStretchesContentWidth = 1 << 6,
  kStretchesContentHeight = 1 << 7,
  // The subtree can depend on the limit of its height even if its width is
  // exact and stays the same. Without this trait, a cell of a vertical list
  // gives the same answer when only the height of the list changes, also if it
  // has kDependsOnWidth and kDependsOnHeight.
  kDependsOnHeightLimit = 1 << 8,
  // The subtree has a node whose answer stays the same under another height
  // limit only while the node always gets an exact width: a row that wraps, or
  // the owner of an item with an aspect ratio or a flex basis
  kNeedsExactWidth = 1 << 9,
};

// The traits of `node`, computed at most once for each layout generation in
// which it is dirty.
uint16_t measureTraits(const yoga::Node* node, uint32_t generationCount);

} // namespace facebook::yoga
