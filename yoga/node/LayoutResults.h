/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <array>

#include <yoga/YGMacros.h>
#include <yoga/debug/AssertFatal.h>
#include <yoga/enums/Dimension.h>
#include <yoga/enums/Direction.h>
#include <yoga/enums/Edge.h>
#include <yoga/enums/PhysicalEdge.h>
#include <yoga/node/CachedMeasurement.h>
#include <yoga/numeric/FloatOptional.h>

namespace facebook::yoga {

// The bound that a flex distribution froze an item at (css-flexbox-1 §9.7,
// "Freeze over-flexed items")
enum class FlexFreeze : uint8_t { None, AtMinimum, AtMaximum };

// Cache identity for a node's owner. A block in a parent's flow collapses
// margins through its edges, so its measurements use a distinct context.
constexpr uint8_t ownerDirectionMask = 0x3f;
static_assert(yoga::to_underlying(Direction::Inherit) <= ownerDirectionMask);
static_assert(yoga::to_underlying(Direction::LTR) <= ownerDirectionMask);
static_assert(yoga::to_underlying(Direction::RTL) <= ownerDirectionMask);

enum class LayoutOwnerContext : uint8_t {
  BlockFlow = 0x40,
  Invalid = 0x80,
};

constexpr LayoutOwnerContext layoutOwnerContext(Direction direction) {
  return static_cast<LayoutOwnerContext>(yoga::to_underlying(direction));
}

constexpr LayoutOwnerContext blockFlowOwnerContext(Direction direction) {
  return static_cast<LayoutOwnerContext>(
      yoga::to_underlying(direction) |
      yoga::to_underlying(LayoutOwnerContext::BlockFlow));
}

constexpr Direction ownerDirectionFromContext(LayoutOwnerContext context) {
  return static_cast<Direction>(
      yoga::to_underlying(context) & ownerDirectionMask);
}

constexpr bool isBlockFlowContext(LayoutOwnerContext context) {
  return (yoga::to_underlying(context) &
          yoga::to_underlying(LayoutOwnerContext::BlockFlow)) != 0;
}

constexpr LayoutOwnerContext invalidatedOwnerContext(
    LayoutOwnerContext context) {
  return static_cast<LayoutOwnerContext>(
      yoga::to_underlying(context) |
      yoga::to_underlying(LayoutOwnerContext::Invalid));
}

struct LayoutResults {
  // This value was chosen based on empirical data:
  // 98% of analyzed layouts require less than 8 entries.
  static constexpr int32_t MaxCachedMeasurements = 8;

  uint32_t computedFlexBasisGeneration = 0;
  FloatOptional computedFlexBasis = {};

  // Per-flex-item floor along the main axis derived from CSS Flexbox §4.5
  // automatic minimum sizing, applied when the parent's config does NOT carry
  // the `MinSizeUndefinedInsteadOfAuto` errata and the item has no explicit
  // main-axis `min-{width,height}`. Computed on first use by the shrink/grow
  // bound machinery and valid while `computedAutoMinMainSizeResolved()` is
  // set; `resolveFlexibleLength` resets both for each flex line. `Undefined`
  // means "no auto-min applies."
  FloatOptional computedAutoMinMainSize = {};

  // Memoized min-content sizes for §4.5, indexed by dimension, with the layout
  // generation each was computed in (0 for none). Like `cachedMeasurements`,
  // they hold until the node, its config or its direction changes. A leaf
  // stores its measured min-content without padding and border, which doesn't
  // depend on the owner. A container stores its full min-content, which
  // depends on `minContentOwnerWidth` when its own percentage padding, or a
  // percentage padding or margin below it, resolves against it
  // (`minContentResolvesAgainstOwnerWidth`).
  std::array<uint32_t, 2> minContentGeneration = {};
  std::array<float, 2> minContentOwnerWidth = {{YGUndefined, YGUndefined}};
  std::array<float, 2> minContent = {{YGUndefined, YGUndefined}};

  // Instead of recomputing the entire layout every single time, we cache some
  // information to break early when nothing changed
  uint32_t generationCount = 0;
  uint32_t configVersion = 0;
  LayoutOwnerContext lastOwnerContext = layoutOwnerContext(Direction::Inherit);

  uint32_t nextCachedMeasurementsIndex = 0;
  std::array<CachedMeasurement, MaxCachedMeasurements> cachedMeasurements = {};

  CachedMeasurement cachedLayout{};

  Direction direction() const {
    return direction_;
  }

  void setDirection(Direction direction) {
    direction_ = direction;
  }

  bool hadOverflow() const {
    return hadOverflow_;
  }

  // Whether the margins at the bottom of a block container's content collapsed
  // through its bottom edge in its last layout, for its owner to fold
  bool marginsCollapseThroughBottom() const {
    return marginsCollapseThroughBottom_;
  }

  void setMarginsCollapseThroughBottom(bool marginsCollapseThroughBottom) {
    marginsCollapseThroughBottom_ = marginsCollapseThroughBottom;
  }

  // Whether the block container this box is in the flow of gave it clearance
  // from a float, which keeps its top margin from collapsing with its
  // parent's (CSS 2.1 §8.3.1)
  bool hasClearance() const {
    return hasClearance_;
  }

  void setHasClearance(bool hasClearance) {
    hasClearance_ = hasClearance;
  }

  // Whether a block container shares floats with the formatting context it
  // shares with its parent, as of its last layout: it handed floats up, or
  // floats passed down to it could move something in it. It is also set when
  // the box has just entered a flow and has not been laid out there. The
  // layout cache keys on neither, so the box is laid out again each time.
  bool sharesFloats() const {
    return sharesFloats_;
  }

  void setSharesFloats(bool sharesFloats) {
    sharesFloats_ = sharesFloats;
  }

  void setHadOverflow(bool hadOverflow) {
    hadOverflow_ = hadOverflow;
  }

  bool computedAutoMinMainSizeResolved() const {
    return computedAutoMinMainSizeResolved_;
  }

  void setComputedAutoMinMainSizeResolved(bool resolved) {
    computedAutoMinMainSizeResolved_ = resolved;
  }

  // Set by the first pass of a flex distribution and reset for each line
  FlexFreeze flexFreeze() const {
    return flexFreeze_;
  }

  void setFlexFreeze(FlexFreeze flexFreeze) {
    flexFreeze_ = flexFreeze;
  }

  bool minContentResolvesAgainstOwnerWidth(Dimension axis) const {
    return axis == Dimension::Width
        ? minContentWidthResolvesAgainstOwnerWidth_
        : minContentHeightResolvesAgainstOwnerWidth_;
  }

  void setMinContentResolvesAgainstOwnerWidth(Dimension axis, bool resolves) {
    if (axis == Dimension::Width) {
      minContentWidthResolvesAgainstOwnerWidth_ = resolves;
    } else {
      minContentHeightResolvesAgainstOwnerWidth_ = resolves;
    }
  }

  float dimension(Dimension axis) const {
    return dimensions_[yoga::to_underlying(axis)];
  }

  void setDimension(Dimension axis, float dimension) {
    dimensions_[yoga::to_underlying(axis)] = dimension;
  }

  float measuredDimension(Dimension axis) const {
    return measuredDimensions_[yoga::to_underlying(axis)];
  }

  float rawDimension(Dimension axis) const {
    return rawDimensions_[yoga::to_underlying(axis)];
  }

  void setMeasuredDimension(Dimension axis, float dimension) {
    measuredDimensions_[yoga::to_underlying(axis)] = dimension;
  }

  void setRawDimension(Dimension axis, float dimension) {
    rawDimensions_[yoga::to_underlying(axis)] = dimension;
  }

  float position(PhysicalEdge physicalEdge) const {
    return position_[yoga::to_underlying(physicalEdge)];
  }

  void setPosition(PhysicalEdge physicalEdge, float dimension) {
    position_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  float margin(PhysicalEdge physicalEdge) const {
    return margin_[yoga::to_underlying(physicalEdge)];
  }

  void setMargin(PhysicalEdge physicalEdge, float dimension) {
    margin_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  float border(PhysicalEdge physicalEdge) const {
    return border_[yoga::to_underlying(physicalEdge)];
  }

  void setBorder(PhysicalEdge physicalEdge, float dimension) {
    border_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  float padding(PhysicalEdge physicalEdge) const {
    return padding_[yoga::to_underlying(physicalEdge)];
  }

  void setPadding(PhysicalEdge physicalEdge, float dimension) {
    padding_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  YG_EXPORT bool operator==(LayoutResults layout) const;

 private:
  Direction direction_ : bitCount<Direction>() = Direction::Inherit;
  bool hadOverflow_ : 1 = false;
  bool computedAutoMinMainSizeResolved_ : 1 = false;
  bool minContentWidthResolvesAgainstOwnerWidth_ : 1 = false;
  bool minContentHeightResolvesAgainstOwnerWidth_ : 1 = false;
  FlexFreeze flexFreeze_ : 2 = FlexFreeze::None;
  bool marginsCollapseThroughBottom_ : 1 = false;
  bool hasClearance_ : 1 = false;
  bool sharesFloats_ : 1 = false;

  std::array<float, 2> dimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 2> measuredDimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 2> rawDimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 4> position_ = {};
  std::array<float, 4> margin_ = {};
  std::array<float, 4> border_ = {};
  std::array<float, 4> padding_ = {};
};

} // namespace facebook::yoga
