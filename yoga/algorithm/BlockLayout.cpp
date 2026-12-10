/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/algorithm/AbsoluteLayout.h>
#include <yoga/algorithm/BlockLayout.h>
#include <yoga/algorithm/BoundAxis.h>
#include <yoga/algorithm/CalculateLayout.h>
#include <yoga/algorithm/TrailingPosition.h>

namespace facebook::yoga {

// A laid out child's margin and relative offset from an inline edge of its
// container. `setPosition` adds the offset to the margin on both edges of the
// child's own inline axis, as measured from its inline start. From the other
// edge the offset runs the other way, which matters when that is the edge the
// container, with the opposite direction, measures from.
static float inlinePosition(
    const yoga::Node* const child,
    const PhysicalEdge edge) {
  const LayoutResults& layout = child->getLayout();
  const PhysicalEdge childInlineStart = layout.direction() == Direction::RTL
      ? PhysicalEdge::Right
      : PhysicalEdge::Left;
  const float relativeOffset =
      layout.position(childInlineStart) - layout.margin(childInlineStart);
  return edge == childInlineStart
      ? layout.position(edge)
      : layout.position(edge) - 2.0f * relativeOffset;
}

// The size to lay a block-level child out at along one axis, as
// `calculateLayoutInternal` takes it: the margin box, with its sizing mode.
struct ChildAxisSize {
  float available;
  SizingMode sizingMode;
};

// A definite style dimension decides the size. Without one the child gets
// `autoSize`.
static ChildAxisSize resolveChildAxisSize(
    yoga::Node* const child,
    const Direction direction,
    const FlexDirection axis,
    const float ownerAxisSize,
    const float ownerWidth,
    const ChildAxisSize autoSize) {
  ChildAxisSize size = autoSize;
  if (child->hasDefiniteLength(dimension(axis), ownerAxisSize)) {
    size.available =
        child
            ->getResolvedDimension(
                direction, dimension(axis), ownerAxisSize, ownerWidth)
            .unwrap() +
        child->style().computeMarginForAxis(axis, ownerWidth);
    size.sizingMode = SizingMode::StretchFit;
  }
  constrainMaxSizeForMode(
      child,
      direction,
      axis,
      ownerAxisSize,
      ownerWidth,
      &size.sizingMode,
      &size.available);
  return size;
}

void calculateBlockLayout(
    yoga::Node* const node,
    const float availableWidth,
    const float availableHeight,
    const Direction direction,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    const bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t depth,
    const uint32_t generationCount) {
  const float marginAxisRow =
      node->style().computeMarginForAxis(FlexDirection::Row, ownerWidth);
  const float marginAxisColumn =
      node->style().computeMarginForAxis(FlexDirection::Column, ownerWidth);
  const float paddingAndBorderAxisRow =
      paddingAndBorderForAxis(node, FlexDirection::Row, direction, ownerWidth);
  const float paddingAndBorderAxisColumn = paddingAndBorderForAxis(
      node, FlexDirection::Column, direction, ownerWidth);

  const float availableInnerWidth = calculateAvailableInnerDimension(
      node,
      direction,
      Dimension::Width,
      availableWidth - marginAxisRow,
      paddingAndBorderAxisRow,
      ownerWidth,
      ownerWidth);
  const float availableInnerHeight = calculateAvailableInnerDimension(
      node,
      direction,
      Dimension::Height,
      availableHeight - marginAxisColumn,
      paddingAndBorderAxisColumn,
      ownerHeight,
      ownerWidth);

  // A child's percentage height resolves only against a height that does not
  // depend on the content (CSS 2.1 §10.5).
  const float containingBlockHeight = heightSizingMode == SizingMode::StretchFit
      ? availableInnerHeight
      : YGUndefined;

  // A width that depends on the content is found first, by measuring the
  // children, and the children are laid out afterwards at that width. While
  // measuring, a percentage that resolves against the width being found
  // behaves as auto on a size and as zero on a margin or padding (css-sizing-3
  // §5.2.1), which an undefined containing block width gives.
  const bool isWidthDefinite = widthSizingMode == SizingMode::StretchFit;
  const bool layOutChildren = performLayout && isWidthDefinite;
  const float containingBlockWidth =
      isWidthDefinite ? availableInnerWidth : YGUndefined;
  // An auto width fills a definite containing block (CSS 2.1 §10.3.3). Within
  // a fit-content width the child is fit-content too, so its text wraps at the
  // width on offer.
  const ChildAxisSize autoWidth = widthSizingMode == SizingMode::MaxContent
      ? ChildAxisSize{YGUndefined, SizingMode::MaxContent}
      : ChildAxisSize{availableInnerWidth, widthSizingMode};

  if (isWidthDefinite) {
    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Row,
            direction,
            availableWidth - marginAxisRow,
            ownerWidth,
            ownerWidth),
        Dimension::Width);
  }

  const PhysicalEdge inlineStartEdge =
      direction == Direction::RTL ? PhysicalEdge::Right : PhysicalEdge::Left;
  // Where the next child's margin box starts, from the top of the content box
  float blockOffset = 0.0f;
  float maxChildOuterWidth = 0.0f;

  for (auto* child : node->getLayoutChildren()) {
    child->processDimensions();
    if (child->style().display() == Display::None) {
      // As in flex layout, only a layout pass zeroes out a hidden child.
      if (layOutChildren) {
        zeroOutLayoutRecursively(child);
        child->setHasNewLayout(true);
        child->setDirty(false);
      }
      continue;
    }
    if (layOutChildren) {
      // The child's margins and relative offset, from each edge
      child->setPosition(
          child->resolveDirection(direction),
          availableInnerWidth,
          availableInnerHeight);
      child->setLineIndex(0);
    }
    if (child->style().positionType() == PositionType::Absolute) {
      continue;
    }

    const ChildAxisSize childWidth = resolveChildAxisSize(
        child,
        direction,
        FlexDirection::Row,
        containingBlockWidth,
        containingBlockWidth,
        autoWidth);
    const ChildAxisSize childHeight = resolveChildAxisSize(
        child,
        direction,
        FlexDirection::Column,
        containingBlockHeight,
        containingBlockWidth,
        {YGUndefined, SizingMode::MaxContent});

    calculateLayoutInternal(
        child,
        childWidth.available,
        childHeight.available,
        direction,
        childWidth.sizingMode,
        childHeight.sizingMode,
        containingBlockWidth,
        containingBlockHeight,
        layOutChildren,
        layOutChildren ? LayoutPassReason::kFlexLayout
                       : LayoutPassReason::kFlexMeasure,
        layoutMarkerData,
        depth,
        generationCount);

    if (layOutChildren) {
      child->setLayoutPosition(
          child->getLayout().position(PhysicalEdge::Top) +
              node->getLayout().border(PhysicalEdge::Top) +
              node->getLayout().padding(PhysicalEdge::Top) + blockOffset,
          PhysicalEdge::Top);
      child->setLayoutPosition(
          inlinePosition(child, inlineStartEdge) +
              node->getLayout().border(inlineStartEdge) +
              node->getLayout().padding(inlineStartEdge),
          inlineStartEdge);
      if (direction == Direction::RTL) {
        setChildTrailingPosition(node, child, FlexDirection::RowReverse);
      }
    }

    blockOffset += child->getLayout().measuredDimension(Dimension::Height) +
        child->style().computeMarginForAxis(
            FlexDirection::Column, containingBlockWidth);
    maxChildOuterWidth = yoga::maxOrDefined(
        maxChildOuterWidth,
        child->getLayout().measuredDimension(Dimension::Width) +
            child->style().computeMarginForAxis(
                FlexDirection::Row, containingBlockWidth));
  }

  if (!isWidthDefinite) {
    node->setLayoutMeasuredDimension(
        boundAxis(
            node,
            FlexDirection::Row,
            direction,
            maxChildOuterWidth + paddingAndBorderAxisRow,
            ownerWidth,
            ownerWidth),
        Dimension::Width);
    if (performLayout) {
      calculateBlockLayout(
          node,
          node->getLayout().measuredDimension(Dimension::Width) + marginAxisRow,
          availableHeight,
          direction,
          SizingMode::StretchFit,
          heightSizingMode,
          ownerWidth,
          ownerHeight,
          performLayout,
          layoutMarkerData,
          depth,
          generationCount);
      return;
    }
  }

  node->setLayoutMeasuredDimension(
      boundAxis(
          node,
          FlexDirection::Column,
          direction,
          heightSizingMode == SizingMode::StretchFit
              ? availableHeight - marginAxisColumn
              : blockOffset + paddingAndBorderAxisColumn,
          ownerHeight,
          ownerWidth),
      Dimension::Height);

  // As in flex layout, the containing block lays out its absolute descendants.
  if (performLayout &&
      (node->style().positionType() != PositionType::Static ||
       node->alwaysFormsContainingBlock() || depth == 1)) {
    layoutAbsoluteDescendants(
        node,
        node,
        widthSizingMode,
        direction,
        layoutMarkerData,
        depth,
        generationCount,
        0.0f,
        0.0f,
        availableInnerWidth,
        availableInnerHeight);
  }
}

} // namespace facebook::yoga
