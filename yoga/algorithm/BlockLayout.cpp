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

// A set of adjoining vertical margins, which collapse into one: the largest
// positive margin plus the most negative one (CSS 2.1 §8.3.1).
struct CollapsedMargin {
  float positive{0.0f};
  float negative{0.0f};

  void fold(const float margin) {
    positive = yoga::maxOrDefined(positive, margin);
    negative = yoga::minOrDefined(negative, margin);
  }

  float size() const {
    return positive + negative;
  }
};

static bool isInFlow(const yoga::Node* const child) {
  return child->style().display() != Display::None &&
      child->style().positionType() != PositionType::Absolute;
}

// Whether a block container's `align-content` is other than `normal`, which
// makes it establish a formatting context of its own (css-align-3 §5.1.1).
// Yoga defaults to `auto` (`normal`), `flex-start`, or `stretch` with web
// defaults.
static bool alignsContent(const yoga::Node* const box) {
  const Align alignContent = box->style().alignContent();
  return alignContent != Align::Auto && alignContent != Align::FlexStart &&
      alignContent != Align::Stretch;
}

// Whether a block-level box lays its children out in its parent's block
// formatting context rather than in one of its own, which a flex container or a
// box with `overflow` other than visible establishes. Only then can margins
// inside the box collapse with margins outside it.
static bool sharesParentFormattingContext(const yoga::Node* const box) {
  return box->style().display() == Display::Block &&
      box->style().overflow() == Overflow::Visible && !alignsContent(box);
}

// Whether the top and bottom margins of a laid out box adjoin, so that they
// collapse with each other and the margins before the box with those after
// it: the box has no height and nothing in flow inside it has any
// (CSS 2.1 §8.3.1).
static bool isSelfCollapsing(const yoga::Node* const box) {
  if (box->getLayout().measuredDimension(Dimension::Height) != 0.0f ||
      !sharesParentFormattingContext(box)) {
    return false;
  }
  for (const auto* child : box->getLayoutChildren()) {
    if (isInFlow(child) && !isSelfCollapsing(child)) {
      return false;
    }
  }
  return true;
}

// Folds the margins of a self-collapsing box and of the boxes in it, which
// all adjoin.
static void foldMarginsOfSelfCollapsing(
    const yoga::Node* const box,
    CollapsedMargin& margin) {
  margin.fold(box->getLayout().margin(PhysicalEdge::Top));
  margin.fold(box->getLayout().margin(PhysicalEdge::Bottom));
  for (const auto* child : box->getLayoutChildren()) {
    if (isInFlow(child)) {
      foldMarginsOfSelfCollapsing(child, margin);
    }
  }
}

// Whether nothing at the top or bottom edge of a block-level box in a block
// container's flow separates the margins of its children from the margins
// outside it: the box shares its parent's formatting context and has no padding
// or border there (CSS 2.1 §8.3.1).
static bool isOpenAtEdge(const yoga::Node* const box, const PhysicalEdge edge) {
  return sharesParentFormattingContext(box) &&
      box->getLayout().padding(edge) + box->getLayout().border(edge) == 0.0f;
}

// Folds the margins inside a laid out child that collapse through its top or
// bottom edge: those of the empty boxes at that edge, the margin of the first
// box with a height, and what collapses through that box's edge in turn.
static void foldMarginsThroughEdge(
    const yoga::Node* box,
    const PhysicalEdge edge,
    CollapsedMargin& margin) {
  // At the bottom the box's own layout recorded whether they do, since that
  // also takes a height that comes from its content.
  while (box != nullptr &&
         (edge == PhysicalEdge::Top
              ? isOpenAtEdge(box, edge)
              : box->getLayout().marginsCollapseThroughBottom())) {
    const yoga::Node* nearest = nullptr;
    CollapsedMargin emptyBoxes;
    for (const auto* child : box->getLayoutChildren()) {
      if (!isInFlow(child)) {
        continue;
      }
      if (isSelfCollapsing(child)) {
        foldMarginsOfSelfCollapsing(child, emptyBoxes);
        continue;
      }
      nearest = child;
      if (edge == PhysicalEdge::Top) {
        break;
      }
      emptyBoxes = {};
    }
    margin.fold(emptyBoxes.positive);
    margin.fold(emptyBoxes.negative);
    if (nearest != nullptr) {
      margin.fold(nearest->getLayout().margin(edge));
    }
    box = nearest;
  }
}

// Moves the content of a block container down by its share of the free space
// in the block axis. The content is one alignment subject, so the distribution
// values act as their fallback alignments (css-align-3 §5.1.1). Content that
// overflows stays at the top, as in Chrome.
static void alignContent(yoga::Node* const node, const float freeSpace) {
  if (freeSpace <= 0.0f) {
    return;
  }
  float offset = 0.0f;
  switch (node->style().alignContent()) {
    case Align::Center:
    case Align::SpaceAround:
    case Align::SpaceEvenly:
      offset = freeSpace / 2.0f;
      break;
    case Align::FlexEnd:
    case Align::End:
      offset = freeSpace;
      break;
    default:
      break;
  }
  if (offset == 0.0f) {
    return;
  }
  for (auto* child : node->getLayoutChildren()) {
    if (child->style().display() == Display::None) {
      continue;
    }
    if (child->style().positionType() == PositionType::Absolute) {
      child->setStaticPositionTop(child->getStaticPositionTop() + offset);
    } else {
      child->setLayoutPosition(
          child->getLayout().position(PhysicalEdge::Top) + offset,
          PhysicalEdge::Top);
    }
  }
}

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
    const bool inBlockFlow,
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
  // The bottom border edge of the last child with a height, from the top of
  // the content box, and the margins that adjoin below it.
  float blockOffset = 0.0f;
  CollapsedMargin margin;
  // Margins that collapse through an edge of this node belong to its parent's
  // flow: the parent folds them (`foldMarginsThroughEdge`), and they take no
  // space here. At the top those are the margins above the first child with a
  // height.
  // At the bottom the height must also come from the content: a definite
  // height, or a minimum or maximum height that changes it, ends the margins
  // inside the box, as in Chrome.
  bool marginsCollapseThroughTop =
      inBlockFlow && isOpenAtEdge(node, PhysicalEdge::Top);
  const bool isOpenAtBottom = inBlockFlow &&
      isOpenAtEdge(node, PhysicalEdge::Bottom) &&
      heightSizingMode != SizingMode::StretchFit;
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
      if (layOutChildren) {
        child->setStaticPositionTop(
            blockOffset + (marginsCollapseThroughTop ? 0.0f : margin.size()));
      }
      continue;
    }

    // With an aspect ratio, a definite size in one axis gives the size in the
    // other (css-sizing-4 §4.1): a definite height an auto width, and otherwise
    // the width, once resolved, an auto height.
    const FloatOptional aspectRatio = child->style().aspectRatio();
    const float childMarginRow = child->style().computeMarginForAxis(
        FlexDirection::Row, containingBlockWidth);
    const float childMarginColumn = child->style().computeMarginForAxis(
        FlexDirection::Column, containingBlockWidth);
    const auto resolveChildHeight = [&](const ChildAxisSize autoHeight) {
      return resolveChildAxisSize(
          child,
          direction,
          FlexDirection::Column,
          containingBlockHeight,
          containingBlockWidth,
          autoHeight);
    };
    ChildAxisSize childHeight =
        resolveChildHeight({YGUndefined, SizingMode::MaxContent});
    const bool widthFromHeight = aspectRatio.isDefined() &&
        childHeight.sizingMode == SizingMode::StretchFit;
    const ChildAxisSize childWidth = resolveChildAxisSize(
        child,
        direction,
        FlexDirection::Row,
        containingBlockWidth,
        containingBlockWidth,
        widthFromHeight
            ? ChildAxisSize{
                  childMarginRow +
                      (childHeight.available - childMarginColumn) *
                          aspectRatio.unwrap(),
                  SizingMode::StretchFit}
            : autoWidth);
    if (aspectRatio.isDefined() && !widthFromHeight &&
        childWidth.sizingMode == SizingMode::StretchFit) {
      childHeight = resolveChildHeight(
          {childMarginColumn +
               (childWidth.available - childMarginRow) / aspectRatio.unwrap(),
           SizingMode::StretchFit});
    }

    calculateLayoutInternal(
        child,
        childWidth.available,
        childHeight.available,
        isBlockContainer(child) ? blockFlowOwnerContext(direction)
                                : layoutOwnerContext(direction),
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

    const float childOuterWidth =
        child->getLayout().measuredDimension(Dimension::Width) + childMarginRow;
    const float childMarginTop = child->getLayout().margin(PhysicalEdge::Top);
    margin.fold(childMarginTop);
    foldMarginsThroughEdge(child, PhysicalEdge::Top, margin);
    const float childTop =
        blockOffset + (marginsCollapseThroughTop ? 0.0f : margin.size());
    if (layOutChildren) {
      // `setPosition` counted the child's own top margin, which the collapsed
      // margin replaces.
      child->setLayoutPosition(
          child->getLayout().position(PhysicalEdge::Top) - childMarginTop +
              node->getLayout().border(PhysicalEdge::Top) +
              node->getLayout().padding(PhysicalEdge::Top) + childTop,
          PhysicalEdge::Top);
      // The space the child leaves in the containing block goes to its auto
      // inline margins: all to one, or split between two, which centers the
      // child. A child that overflows has none to give (CSS 2.1 §10.3.3).
      const float freeSpace = availableInnerWidth - childOuterWidth;
      float autoStartMargin = 0.0f;
      if (freeSpace > 0.0f &&
          child->style().inlineStartMarginIsAuto(
              FlexDirection::Row, direction)) {
        autoStartMargin =
            child->style().inlineEndMarginIsAuto(FlexDirection::Row, direction)
            ? freeSpace / 2.0f
            : freeSpace;
      }
      child->setLayoutPosition(
          inlinePosition(child, inlineStartEdge) +
              node->getLayout().border(inlineStartEdge) +
              node->getLayout().padding(inlineStartEdge) + autoStartMargin,
          inlineStartEdge);
      if (direction == Direction::RTL) {
        setChildTrailingPosition(node, child, FlexDirection::RowReverse);
      }
    }

    if (isSelfCollapsing(child)) {
      foldMarginsOfSelfCollapsing(child, margin);
    } else {
      blockOffset =
          childTop + child->getLayout().measuredDimension(Dimension::Height);
      marginsCollapseThroughTop = false;
      margin = {};
      margin.fold(child->getLayout().margin(PhysicalEdge::Bottom));
      foldMarginsThroughEdge(child, PhysicalEdge::Bottom, margin);
    }
    maxChildOuterWidth =
        yoga::maxOrDefined(maxChildOuterWidth, childOuterWidth);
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
          inBlockFlow,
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
              : blockOffset +
                  (marginsCollapseThroughTop || isOpenAtBottom
                       ? 0.0f
                       : margin.size()) +
                  paddingAndBorderAxisColumn,
          ownerHeight,
          ownerWidth),
      Dimension::Height);
  node->getLayout().setMarginsCollapseThroughBottom(
      isOpenAtBottom &&
      node->getLayout().measuredDimension(Dimension::Height) ==
          blockOffset + paddingAndBorderAxisColumn);

  if (performLayout) {
    alignContent(
        node,
        node->getLayout().measuredDimension(Dimension::Height) -
            paddingAndBorderAxisColumn - blockOffset - margin.size());
  }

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
