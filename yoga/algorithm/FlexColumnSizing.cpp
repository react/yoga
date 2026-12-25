/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/algorithm/FlexColumnSizing.h>

#include <algorithm>

#include <yoga/algorithm/BoundAxis.h>
#include <yoga/algorithm/CalculateLayout.h>
#include <yoga/algorithm/FlexBasis.h>
#include <yoga/algorithm/MinContent.h>

namespace facebook::yoga {

// The border-box width that the item's aspect ratio gives a border-box height
static float transferHeightToWidth(
    const yoga::Node* child,
    const float height,
    const Direction direction) {
  if (usesContentBoxAspectRatio(child)) {
    return transferContentBoxAspectRatio(
        child->style(), height, Dimension::Height, direction, YGUndefined);
  }
  return height * child->style().aspectRatio().unwrap();
}

// Apply the maximum before the minimum so a conflicting minimum wins
static float boundContribution(
    const yoga::Node* node,
    const FlexDirection axis,
    const Direction direction,
    const float size,
    const float ownerSize) {
  const auto& style = node->style();
  const auto dimension = yoga::dimension(axis);
  if (!style.hasMinOrMaxDimension(dimension)) {
    return yoga::maxOrDefined(
        size, paddingAndBorderForAxis(node, axis, direction, YGUndefined));
  }
  const auto max =
      style.resolvedMaxDimension(direction, dimension, ownerSize, YGUndefined);
  const auto min =
      style.resolvedMinDimension(direction, dimension, ownerSize, YGUndefined);
  return yoga::maxOrDefined(
      yoga::maxOrDefined(
          (max >= FloatOptional{0} ? std::min(size, max.unwrap()) : size),
          min.unwrap()),
      paddingAndBorderForAxis(node, axis, direction, YGUndefined));
}

// The inline margins of a node, with its own direction choosing between
// logical and physical edges as its layout does
static float inlineMargins(
    const yoga::Node* node,
    const Direction direction,
    const float ownerWidth) {
  const auto axis = resolveDirection(FlexDirection::Row, direction);
  return node->style().computeInlineStartMargin(axis, direction, ownerWidth) +
      node->style().computeInlineEndMargin(axis, direction, ownerWidth);
}

static float measureColumnItemWidth(
    yoga::Node* child,
    Direction ownerDirection,
    Direction direction,
    float height,
    float ownerHeight,
    bool minContent,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount) {
  const bool hasHeight = yoga::isDefined(height);
  const float marginColumn =
      child->style().computeMarginForAxis(FlexDirection::Column, YGUndefined);
  calculateLayoutInternal(
      child,
      minContent ? inlineMargins(child, direction, YGUndefined) : YGUndefined,
      height + marginColumn,
      ownerDirection,
      minContent ? SizingMode::FitContent : SizingMode::MaxContent,
      hasHeight ? SizingMode::StretchFit : SizingMode::MaxContent,
      YGUndefined,
      ownerHeight,
      false,
      LayoutPassReason::kMeasureChild,
      layoutMarkerData,
      depth,
      generationCount | provisionalLayoutBit);
  return child->getLayout().measuredDimension(Dimension::Width);
}

float measureFlexColumnContentFloor(
    yoga::Node* node,
    Direction ownerDirection,
    float ownerHeight,
    float stretchedHeight,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount) {
  node->processDimensions();
  const auto direction = node->resolveDirection(ownerDirection);
  const float height = yoga::isDefined(stretchedHeight)
      ? stretchedHeight
      : node->getResolvedDimension(
                direction, Dimension::Height, ownerHeight, YGUndefined)
            .unwrap();
  return measureColumnItemWidth(
      node,
      ownerDirection,
      direction,
      height,
      ownerHeight,
      !node->style().dimension(Dimension::Width).isMaxContent(),
      layoutMarkerData,
      depth,
      generationCount);
}

static float measureFlexItemMinContentWidth(
    yoga::Node* child,
    Direction direction,
    float ownerHeight,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount) {
  const auto read = readMinContentMainSize<true>(
      child, FlexDirection::Row, direction, YGUndefined, generationCount);
  if (read.has_value()) {
    return read->size;
  }
  return measureOrWalkMinContentMainSize<true>(
             child,
             FlexDirection::Row,
             direction,
             YGUndefined,
             ownerHeight,
             generationCount,
             {&layoutMarkerData, depth})
      .size;
}

float columnItemBorderBoxWidth(
    yoga::Node* child,
    const Direction direction,
    const float ownerHeight,
    const float boundsOwnerHeight,
    const bool minContent,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  child->processDimensions();
  // Resolved again after each min-content callback, which can change it
  auto childDirection = child->resolveDirection(direction);
  const auto& style = child->style();
  float width =
      child
          ->getResolvedDimension(
              childDirection, Dimension::Width, YGUndefined, YGUndefined)
          .unwrap();
  if (yoga::isUndefined(width)) {
    const float height =
        child
            ->getResolvedDimension(
                childDirection, Dimension::Height, ownerHeight, YGUndefined)
            .unwrap();
    if (yoga::isDefined(height) && style.aspectRatio().isDefined()) {
      // Measure before the transfer, which reads a content-box item's inline
      // padding in the direction that a min-content callback leaves
      float contentWidth = 0.0f;
      if (!style.minDimension(Dimension::Width).isDefined() &&
          style.overflow() == Overflow::Visible &&
          (child->getLayoutChildCount() != 0 || child->hasMeasureFunc() ||
           child->getMinContentWidth().isDefined())) {
        contentWidth = measureFlexItemMinContentWidth(
            child,
            direction,
            ownerHeight,
            layoutMarkerData,
            depth,
            generationCount);
        childDirection = child->resolveDirection(direction);
      }
      width = std::max(
          transferHeightToWidth(
              child,
              boundContribution(
                  child,
                  FlexDirection::Column,
                  childDirection,
                  height,
                  boundsOwnerHeight),
              childDirection),
          contentWidth);
    } else {
      if (minContent && !style.dimension(Dimension::Width).isMaxContent()) {
        width = measureFlexItemMinContentWidth(
            child,
            direction,
            ownerHeight,
            layoutMarkerData,
            depth,
            generationCount);
        childDirection = child->resolveDirection(direction);
      } else {
        width = measureColumnItemWidth(
            child,
            direction,
            childDirection,
            height,
            ownerHeight,
            false,
            layoutMarkerData,
            depth,
            generationCount);
      }
      if (style.aspectRatio().isDefined()) {
        // Transfer the item's height bounds, the least of which is its padding
        // and border (css-sizing-4 §4.4)
        const auto maxHeight = style.resolvedMaxDimension(
            childDirection, Dimension::Height, boundsOwnerHeight, YGUndefined);
        if (maxHeight >= FloatOptional{0}) {
          width = std::min(
              width,
              transferHeightToWidth(child, maxHeight.unwrap(), childDirection));
        }
        const float minHeight = yoga::maxOrDefined(
            style
                .resolvedMinDimension(
                    childDirection,
                    Dimension::Height,
                    boundsOwnerHeight,
                    YGUndefined)
                .unwrap(),
            paddingAndBorderForAxis(
                child, FlexDirection::Column, childDirection, YGUndefined));
        width = std::max(
            width, transferHeightToWidth(child, minHeight, childDirection));
      }
    }
  }
  return boundContribution(
      child, FlexDirection::Row, childDirection, width, YGUndefined);
}

static bool isInFlow(const yoga::Node* child) {
  return child->style().display() != Display::None &&
      child->style().positionType() != PositionType::Absolute;
}

void clearProvisionalFlexBases(
    yoga::Node* node,
    uint32_t generationCount,
    bool beforeProbing) {
  for (auto* child : node->getLayoutChildren()) {
    if (beforeProbing ? isInFlow(child)
                      : child->getLayout().computedFlexBasisGeneration ==
                generationCount) {
      child->setLayoutComputedFlexBasis(FloatOptional{});
    }
  }
}

static bool hasInFlowRatioItem(const yoga::Node* node) {
  for (const auto child : node->getLayoutChildren()) {
    if (child->style().hasAspectRatio() && isInFlow(child)) {
      return true;
    }
  }
  return false;
}

static bool hasUnsupportedContentFloor(const yoga::Node* node) {
  if (!isInFlow(node)) {
    return false;
  }
  const Display display = node->style().display();
  return display == Display::Grid || display == Display::GridLanes ||
      std::ranges::any_of(
             node->getLayoutChildren(), hasUnsupportedContentFloor);
}

bool canSizeFlexColumnWithPossibleRatioItem(
    const yoga::Node* node,
    const Direction ownerDirection) {
  const auto& columnStyle = node->style();
  if (columnStyle.flexWrap() != Wrap::NoWrap ||
      columnStyle.display() != Display::Flex || columnStyle.hasAspectRatio() ||
      !hasInFlowRatioItem(node) ||
      columnStyle.dimension(Dimension::Width).isStretch()) {
    return false;
  }
  const Direction direction = node->resolveDirection(ownerDirection);
  for (const auto child : node->getLayoutChildren()) {
    if (!isInFlow(child)) {
      continue;
    }
    const auto& style = child->style();
    const auto childDirection = child->resolveDirection(direction);
    // Compare fixed and percentage margins against the LTR sum the flex pass
    // uses for its constraints
    if (childDirection == Direction::RTL &&
        (inlineMargins(child, childDirection, YGUndefined) !=
             style.computeMarginForAxis(FlexDirection::Row, YGUndefined) ||
         inlineMargins(child, childDirection, 100) !=
             style.computeMarginForAxis(FlexDirection::Row, 100))) {
      return false;
    }
    // The content floor uses a flex min-content walk, which does not size
    // grid tracks
    if (!style.dimension(Dimension::Width).isPoints() &&
        hasUnsupportedContentFloor(child)) {
      return false;
    }
  }
  return true;
}

bool needsColumnIntrinsicWidth(
    const yoga::Node* node,
    const Direction ownerDirection,
    const float availableWidth,
    const SizingMode widthSizingMode) {
  return isColumn(node->style().flexDirection()) &&
      (widthSizingMode == SizingMode::FitContent ||
       yoga::isUndefined(availableWidth)) &&
      canSizeFlexColumnFromItems(node, ownerDirection);
}

float flexColumnRatioSourceHeight(
    const yoga::Node* item,
    const Direction direction,
    const float ownerHeight,
    const float ownerWidth,
    const float height) {
  const auto& style = item->style();
  if (!style.hasMinOrMaxDimension(Dimension::Height)) {
    return height;
  }
  const auto minHeight = style.resolvedMinDimension(
      direction, Dimension::Height, ownerHeight, ownerWidth);
  const auto maxHeight = style.resolvedMaxDimension(
      direction, Dimension::Height, ownerHeight, ownerWidth);
  if (maxHeight >= FloatOptional{0} && minHeight > maxHeight &&
      height < minHeight.unwrap()) {
    return minHeight.unwrap();
  }
  return height;
}

static float calculateFlexColumnMaxContentWidth(
    yoga::Node* node,
    const Direction ownerDirection,
    const float fitContentWidth,
    const float availableHeight,
    const float ownerWidth,
    const float ownerHeight,
    const bool hasDefiniteHeight,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  const Direction direction = node->resolveDirection(ownerDirection);
  // The heights that the items' percentage heights, and their percentage
  // minimum and maximum heights, resolve against, as in the flex layout
  const float itemOwnerHeight = hasDefiniteHeight
      ? calculateAvailableInnerDimension(
            node,
            direction,
            Dimension::Height,
            availableHeight -
                node->style().computeMarginForAxis(
                    FlexDirection::Column, ownerWidth),
            paddingAndBorderForAxis(
                node, FlexDirection::Column, direction, ownerWidth),
            ownerHeight,
            ownerWidth)
      : YGUndefined;
  const float itemBoundsOwnerHeight =
      node->hasErrata(Errata::FlexItemPercentMinMaxAgainstContainerOwner)
      ? ownerHeight
      : itemOwnerHeight;

  // A single-line column takes the largest outer contribution. Resolve cyclic
  // percentages in the items only after selecting the width.
  const auto intrinsicWidth = [&](bool minContent) {
    float width = 0.0f;
    for (auto child : node->getLayoutChildren()) {
      if (isInFlow(child)) {
        width = std::max(
            width,
            columnItemBorderBoxWidth(
                child,
                direction,
                itemOwnerHeight,
                itemBoundsOwnerHeight,
                minContent,
                layoutMarkerData,
                depth,
                generationCount) +
                child->style().computeMarginForAxis(
                    FlexDirection::Row, YGUndefined));
      }
    }
    return width;
  };

  const auto& style = node->style();
  const auto maxWidth = style.resolvedMaxDimension(
      direction, Dimension::Width, ownerWidth, ownerWidth);
  const auto minWidth = style.resolvedMinDimension(
      direction, Dimension::Width, ownerWidth, ownerWidth);
  const float margin = inlineMargins(node, direction, ownerWidth);
  if (maxWidth >= FloatOptional{0} && minWidth > maxWidth) {
    // Pass zero so the exact pass raises the inner and measured widths to
    // min-width
    return margin;
  }

  const float padding =
      paddingAndBorderForAxis(node, FlexDirection::Row, direction, ownerWidth);
  const float maxContentWidth = intrinsicWidth(false) + padding;
  float requestedWidth = maxContentWidth;
  const float availableWidth = fitContentWidth - margin;
  if (availableWidth < maxContentWidth &&
      !style.dimension(Dimension::Width).isMaxContent()) {
    const float minContentWidth = intrinsicWidth(true) + padding;
    requestedWidth =
        std::min(maxContentWidth, std::max(minContentWidth, availableWidth));
  }
  if (maxWidth >= FloatOptional{0}) {
    requestedWidth = std::min(requestedWidth, maxWidth.unwrap());
  }
  return std::max(
             padding, yoga::maxOrDefined(requestedWidth, minWidth.unwrap())) +
      margin;
}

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
    std::optional<float>& rowExactWidth) {
  if ((widthSizingMode != SizingMode::FitContent &&
       yoga::isDefined(availableWidth)) ||
      !canSizeFlexColumnWithPossibleRatioItem(node, ownerDirection)) {
    return false;
  }

  const bool root = depth == 1 && reason == LayoutPassReason::kInitial;
  const auto resolveDefiniteHeight = [&] {
    return node->hasErrata(Errata::PercentHeightAgainstIndefiniteOwner) ||
        (heightSizingMode == SizingMode::StretchFit &&
         (yoga::isDefined(ownerHeight) ||
          !isIndefiniteMainSizeOfColumnItem(node)));
  };
  const float exactWidth = calculateFlexColumnMaxContentWidth(
      node,
      ownerDirection,
      widthSizingMode == SizingMode::FitContent && !root ? availableWidth
                                                         : YGUndefined,
      availableHeight,
      ownerWidth,
      ownerHeight,
      resolveDefiniteHeight(),
      layoutMarkerData,
      depth,
      generationCount);
  if (!node->hasErrata(Errata::FlexColumnIntrinsicWidthUsesFlexedHeight)) {
    hasDefiniteHeight = resolveDefiniteHeight();
    calculateLayoutImpl(
        node,
        exactWidth,
        availableHeight,
        ownerDirection,
        SizingMode::StretchFit,
        heightSizingMode,
        ownerWidth,
        ownerHeight,
        hasDefiniteHeight,
        performLayout,
        reason,
        layoutMarkerData,
        depth,
        generationCount,
        true);
    if (!node->hasErrata(Errata::FlexColumnIntrinsicWidthUsesFlexedHeight)) {
      return true;
    }
  }
  // A descendant's clone can enable the erratum during the intrinsic
  // probe or its exact pass. Retry the original request after ownership
  // of that child has been resolved.
  hasDefiniteHeight = resolveDefiniteHeight();
  rowExactWidth = calculateLayoutImpl(
      node,
      availableWidth,
      availableHeight,
      ownerDirection,
      widthSizingMode,
      heightSizingMode,
      ownerWidth,
      ownerHeight,
      hasDefiniteHeight,
      performLayout,
      reason,
      layoutMarkerData,
      depth,
      generationCount,
      false);
  return true;
}

} // namespace facebook::yoga
