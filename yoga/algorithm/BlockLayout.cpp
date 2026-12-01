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

#include <algorithm>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace facebook::yoga {

// A set of adjoining vertical margins, which collapse into one: the largest
// positive margin plus the most negative one (CSS 2.1 §8.3.1).
struct CollapsedMargin {
  float positive{0.0f};
  float negative{0.0f};
  // Whether these include the margins of an empty box with clearance, which
  // do not collapse with the bottom margin of the box's parent
  // (CSS 2.1 §8.3.1).
  bool followsClearance{false};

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
      child->style().positionType() != PositionType::Absolute &&
      child->style().floatSide() == FloatSide::None;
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
// it: the box has no height, and nothing in flow inside it has any or has
// clearance (CSS 2.1 §8.3.1).
static bool isSelfCollapsing(const yoga::Node* const box) {
  if (box->getLayout().measuredDimension(Dimension::Height) != 0.0f ||
      !sharesParentFormattingContext(box)) {
    return false;
  }
  for (const auto* child : box->getLayoutChildren()) {
    if (isInFlow(child) &&
        (child->getLayout().hasClearance() || !isSelfCollapsing(child))) {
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
      // Nothing at or after a child with clearance adjoins the top edge.
      if (edge == PhysicalEdge::Top && child->getLayout().hasClearance()) {
        break;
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

// A float that has been placed: the vertical extent of its margin box, from
// the top of the content box of the block container that placed it, and how
// far it reaches into that box from its side.
struct PlacedFloat {
  float top;
  float bottom;
  float extent;
  FloatSide side;
};

// Where the content box of a child is in the content box of the block
// container laying it out: how far its top is below the container's, and how
// far each side is in from the container's.
struct ContentBoxOffset {
  float top;
  float left;
  float right;

  bool operator==(const ContentBoxOffset&) const = default;

  // A float of the container's, as the child sees it.
  PlacedFloat toChild(const PlacedFloat& placed) const {
    return {
        placed.top - top,
        placed.bottom - top,
        placed.extent - (placed.side == FloatSide::Left ? left : right),
        placed.side};
  }

  // A float of the child's, as the container sees it.
  PlacedFloat fromChild(const PlacedFloat& placed) const {
    return {
        placed.top + top,
        placed.bottom + top,
        placed.extent + (placed.side == FloatSide::Left ? left : right),
        placed.side};
  }
};

// What a block container passes down to a child that shares its formatting
// context: where the child's content box is among the container's floats, and
// how far below that the content box would be if nothing in the child got
// clearance from them, which the layout with no floats found.
struct PassedDownFloats {
  ContentBoxOffset contentBox;
  float hypotheticalTop;
};

// Floats belong to a formatting context, not to the box they are written in
// (CSS 2.1 §9.5), so a block container and a child that shares its formatting
// context exchange them. The container passes down the floats placed so far,
// which the child's floats and boxes with `clear` avoid, and the child hands
// up the floats it placed, in the coordinates of its content box. The two are
// several calls apart, behind `calculateLayoutInternal`, so for the length of
// each child's layout the container points this at itself.
class FloatExchange {
 public:
  // Without `passedDown` the child is laid out as if no float had been placed.
  FloatExchange(
      const yoga::Node* const child,
      const std::vector<PlacedFloat>& floats,
      const float lastFloatTop,
      const std::optional<PassedDownFloats> passedDown,
      std::vector<PlacedFloat>& handedUp)
      : child_(child),
        floats_(floats),
        lastFloatTop_(lastFloatTop),
        passedDown_(passedDown),
        handedUp_(handedUp),
        outer_(current_) {
    current_ = this;
  }
  ~FloatExchange() {
    current_ = outer_;
  }
  FloatExchange(const FloatExchange&) = delete;
  FloatExchange& operator=(const FloatExchange&) = delete;

  // Starts `child`'s floats with those passed down to it, and returns their
  // `hypotheticalTop`.
  static float takePassedDown(
      const yoga::Node* const child,
      std::vector<PlacedFloat>& floats,
      float& lastFloatTop) {
    if (current_ == nullptr || current_->child_ != child ||
        !current_->passedDown_.has_value()) {
      return 0.0f;
    }
    const ContentBoxOffset& offset = current_->passedDown_->contentBox;
    for (const auto& placed : current_->floats_) {
      floats.push_back(offset.toChild(placed));
    }
    lastFloatTop = current_->lastFloatTop_ - offset.top;
    return current_->passedDown_->hypotheticalTop;
  }

  static void handUp(
      const yoga::Node* const child,
      std::vector<PlacedFloat>&& floats) {
    if (current_ != nullptr && current_->child_ == child) {
      current_->handedUp_ = std::move(floats);
    }
  }

 private:
  static thread_local constinit FloatExchange* current_;
  const yoga::Node* child_;
  const std::vector<PlacedFloat>& floats_;
  float lastFloatTop_;
  std::optional<PassedDownFloats> passedDown_;
  std::vector<PlacedFloat>& handedUp_;
  FloatExchange* outer_;
};

thread_local constinit FloatExchange* FloatExchange::current_ = nullptr;

// The physical side `inline-start` and `inline-end` stand for.
static FloatSide resolveFloatSide(
    const FloatSide side,
    const Direction direction) {
  const bool isLTR = direction != Direction::RTL;
  switch (side) {
    case FloatSide::InlineStart:
      return isLTR ? FloatSide::Left : FloatSide::Right;
    case FloatSide::InlineEnd:
      return isLTR ? FloatSide::Right : FloatSide::Left;
    default:
      return side;
  }
}

// The bottom of the lowest float that a box with `clear` goes below
// (CSS 2.1 §9.5.2).
static float clearedFloatsBottom(
    const std::span<const PlacedFloat> floats,
    const Clear clear,
    const Direction direction) {
  const bool isLTR = direction != Direction::RTL;
  const bool clearsLeft = clear == Clear::Both || clear == Clear::Left ||
      clear == (isLTR ? Clear::InlineStart : Clear::InlineEnd);
  const bool clearsRight = clear == Clear::Both || clear == Clear::Right ||
      clear == (isLTR ? Clear::InlineEnd : Clear::InlineStart);
  float bottom = -std::numeric_limits<float>::infinity();
  for (const auto& placed : floats) {
    if (placed.side == FloatSide::Left ? clearsLeft : clearsRight) {
      bottom = std::max(bottom, placed.bottom);
    }
  }
  return bottom;
}

// How far the floats on one side reach into the band from `top` to `bottom`.
// A float that only touches the band is not in it, and a band with no height
// is in the float it starts in.
static float floatIntrusion(
    const std::vector<PlacedFloat>& floats,
    const FloatSide side,
    const float top,
    const float bottom) {
  float intrusion = 0.0f;
  for (const auto& placed : floats) {
    if (placed.side == side && placed.bottom > top &&
        (placed.top < bottom || placed.top <= top)) {
      intrusion = yoga::maxOrDefined(intrusion, placed.extent);
    }
  }
  return intrusion;
}

// The top of the highest band, at `top` or below, in which a float with this
// margin box fits beside the floats placed so far: each time it does not fit
// it moves down to where the next float ends (CSS 2.1 §9.5.1 rules 2, 3, 7
// and 8). A float wider than the container fits nowhere, and goes in the first
// band it has to itself. The search ends because a float in the way ends below
// `top`, so each step moves down, to one of a finite set of positions.
static float findFloatTop(
    const std::vector<PlacedFloat>& floats,
    float top,
    const float outerWidth,
    const float outerHeight,
    const float availableWidth) {
  while (true) {
    const float intrusion =
        floatIntrusion(floats, FloatSide::Left, top, top + outerHeight) +
        floatIntrusion(floats, FloatSide::Right, top, top + outerHeight);
    if (intrusion == 0.0f || intrusion + outerWidth <= availableWidth) {
      return top;
    }
    float nextTop = std::numeric_limits<float>::infinity();
    for (const auto& placed : floats) {
      if (placed.bottom > top) {
        nextTop = std::min(nextTop, placed.bottom);
      }
    }
    top = nextTop;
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

static LayoutOwnerContext blockChildOwnerContext(
    yoga::Node* const child,
    const Direction direction,
    const bool isFloat) {
  if (isFloat || !isBlockContainer(child)) {
    return layoutOwnerContext(direction);
  }

  auto& layout = child->getLayout();
  const bool wasInBlockFlow = isBlockFlowContext(layout.lastOwnerContext);
  const bool invalidateFloats = wasInBlockFlow && layout.sharesFloats();
  if (!wasInBlockFlow || invalidateFloats) {
    layout.setSharesFloats(
        !child->hasMeasureFunc() && child->getLayoutChildCount() != 0);
  }
  if (invalidateFloats) {
    // The cache has neither the floats passed down nor those handed back up.
    // Invalidate the cached context so this pass lays out the child again.
    layout.lastOwnerContext = invalidatedOwnerContext(layout.lastOwnerContext);
  }
  return blockFlowOwnerContext(direction);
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
  // The floats placed so far, and the top of the last one, which no later
  // float may be above (CSS 2.1 §9.5.1 rule 5). A float is as wide as its
  // content, within the width on offer (§10.3.5), and with no width on offer
  // floats line up without limit.
  std::vector<PlacedFloat> floats;
  float lastFloatTop = 0.0f;
  // A box that shares its parent's formatting context starts with the floats
  // placed there before it, and hands up the ones it adds.
  const bool sharesFloatsWithParent =
      inBlockFlow && sharesParentFormattingContext(node);
  // While margins collapse through this box's top, a child with `clear` is
  // judged against the floats passed down from where the box would be with no
  // clearance (CSS 2.1 §9.5.2), this far below its content box.
  const float hypotheticalTop = sharesFloatsWithParent
      ? FloatExchange::takePassedDown(node, floats, lastFloatTop)
      : 0.0f;
  const size_t passedDownFloatCount = floats.size();
  // Whether a float passed down could move something in this box
  bool readsPassedDownFloats = false;
  bool passesFloatsDownAtWidthFound = false;
  const ChildAxisSize autoFloatWidth = isWidthDefinite
      ? ChildAxisSize{availableInnerWidth, SizingMode::FitContent}
      : autoWidth;
  const float availableFloatWidth = yoga::isDefined(availableInnerWidth)
      ? availableInnerWidth
      : std::numeric_limits<float>::infinity();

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
    const FloatSide floatSide =
        resolveFloatSide(child->style().floatSide(), direction);
    const bool isFloat = floatSide != FloatSide::None;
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
            : isFloat ? autoFloatWidth
                      : autoWidth);
    if (aspectRatio.isDefined() && !widthFromHeight &&
        childWidth.sizingMode == SizingMode::StretchFit) {
      childHeight = resolveChildHeight(
          {childMarginColumn +
               (childWidth.available - childMarginRow) / aspectRatio.unwrap(),
           SizingMode::StretchFit});
    }

    // A child that shares this formatting context is laid out among the
    // floats placed so far, once `passedDown` says where its content box is.
    const bool childSharesFloats =
        !isFloat && sharesParentFormattingContext(child);
    std::vector<PlacedFloat> childFloats;
    const auto layOutChild =
        [&](const std::optional<PassedDownFloats> passedDown) {
          childFloats.clear();
          const FloatExchange exchange{
              child, floats, lastFloatTop, passedDown, childFloats};
          calculateLayoutInternal(
              child,
              childWidth.available,
              childHeight.available,
              blockChildOwnerContext(child, direction, isFloat),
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
        };
    layOutChild(std::nullopt);
    // The floats passed down are fixed in the formatting context. This box's
    // own floats move with it.
    const std::span<const PlacedFloat> placedFloats{floats};
    const float clearedPassedDownBottom = clearedFloatsBottom(
        placedFloats.first(passedDownFloatCount),
        child->style().clear(),
        direction);
    const float clearedBottom = std::max(
        clearedPassedDownBottom,
        clearedFloatsBottom(
            placedFloats.subspan(passedDownFloatCount),
            child->style().clear(),
            direction));
    const float childOuterWidth =
        child->getLayout().measuredDimension(Dimension::Width) + childMarginRow;
    const float childMarginTop = child->getLayout().margin(PhysicalEdge::Top);
    // The top of the child's border box, and the start of its margin box from
    // the inline-start edge, both in the content box
    float childTop = 0.0f;
    float inlineOffset = 0.0f;

    if (isFloat) {
      // A float is taken out of the flow and placed where the flow had
      // reached, to its side, as high as it fits (CSS 2.1 §9.5.1). Its
      // margins do not collapse with any other.
      const float outerHeight =
          child->getLayout().measuredDimension(Dimension::Height) +
          childMarginTop + child->getLayout().margin(PhysicalEdge::Bottom);
      const float top = findFloatTop(
          floats,
          std::max(
              {blockOffset + (marginsCollapseThroughTop ? 0.0f : margin.size()),
               lastFloatTop,
               clearedBottom}),
          childOuterWidth,
          outerHeight,
          availableFloatWidth);
      const float bottom = top + outerHeight;
      const float intrusion = floatIntrusion(floats, floatSide, top, bottom);
      const float oppositeIntrusion = floatIntrusion(
          floats,
          floatSide == FloatSide::Left ? FloatSide::Right : FloatSide::Left,
          top,
          bottom);
      floats.push_back({top, bottom, intrusion + childOuterWidth, floatSide});
      lastFloatTop = top;
      childTop = top + childMarginTop;
      inlineOffset =
          floatSide == resolveFloatSide(FloatSide::InlineStart, direction)
          ? intrusion
          : availableInnerWidth - intrusion - childOuterWidth;
      maxChildOuterWidth = yoga::maxOrDefined(
          maxChildOuterWidth, intrusion + childOuterWidth + oppositeIntrusion);
    } else {
      // The space the child leaves in the containing block goes to its auto
      // inline margins: all to one, or split between two, which centers the
      // child. A child that overflows has none to give (CSS 2.1 §10.3.3).
      const float freeSpace = availableInnerWidth - childOuterWidth;
      if (freeSpace > 0.0f &&
          child->style().inlineStartMarginIsAuto(
              FlexDirection::Row, direction)) {
        inlineOffset =
            child->style().inlineEndMarginIsAuto(FlexDirection::Row, direction)
            ? freeSpace / 2.0f
            : freeSpace;
      }
      const auto contentInset = [&](const PhysicalEdge edge) {
        const float marginBoxInset = edge == inlineStartEdge
            ? inlineOffset
            : availableInnerWidth - inlineOffset - childOuterWidth;
        return (yoga::isDefined(marginBoxInset) ? marginBoxInset : 0.0f) +
            child->getLayout().margin(edge) + child->getLayout().border(edge) +
            child->getLayout().padding(edge);
      };

      // Where the child's layout puts it: below the margins that adjoin its
      // top, which include those that collapse through its top edge. A box
      // with `clear` that its margins leave above the bottom of a float gets
      // clearance: it moves down to that bottom, and its top margin takes no
      // further space (CSS 2.1 §9.5.2).
      CollapsedMargin marginAbove;
      bool hasClearance = false;
      ContentBoxOffset contentBox{};
      const auto place = [&]() {
        marginAbove = margin;
        marginAbove.fold(childMarginTop);
        foldMarginsThroughEdge(child, PhysicalEdge::Top, marginAbove);
        childTop = blockOffset +
            (marginsCollapseThroughTop ? 0.0f : marginAbove.size());
        hasClearance = childTop < clearedBottom ||
            (marginsCollapseThroughTop &&
             childTop + hypotheticalTop < clearedPassedDownBottom);
        if (hasClearance) {
          childTop = clearedBottom;
        }
        contentBox = {
            childTop + child->getLayout().border(PhysicalEdge::Top) +
                child->getLayout().padding(PhysicalEdge::Top),
            contentInset(PhysicalEdge::Left),
            contentInset(PhysicalEdge::Right)};
      };
      place();

      // The first layout placed the child as if no float came before it,
      // which is where `clear` at its top is judged from (CSS 2.1 §9.5.2). If a
      // float could move something in the child, lay it out again among the
      // floats, now that its position says where they are. That can move the
      // child, because clearance on a box at its top keeps that box's margin
      // from collapsing through the top. One more layout then puts the floats
      // where the child is. It gives the same clearance, being judged from the
      // same position, so the child does not move again.
      //
      // While this container's width is being found the child keeps its first
      // layout, because floats outside a box do not add to its max-content
      // width in Chrome. The layout at the width found passes them down.
      if (childSharesFloats && child->getLayout().sharesFloats()) {
        readsPassedDownFloats = true;
        if (!isWidthDefinite) {
          passesFloatsDownAtWidthFound = !floats.empty();
        }
        const float floatlessContentTop = contentBox.top;
        for (int pass = 0; pass < 2 && isWidthDefinite && !floats.empty();
             pass++) {
          const ContentBoxOffset passedDown = contentBox;
          // If margins still collapse through this box's top, the child's top
          // is as far from where no clearance would put it as this box's is.
          layOutChild(
              PassedDownFloats{
                  passedDown,
                  floatlessContentTop - passedDown.top +
                      (marginsCollapseThroughTop ? hypotheticalTop : 0.0f)});
          place();
          if (contentBox == passedDown) {
            break;
          }
        }
      }
      readsPassedDownFloats =
          readsPassedDownFloats || child->style().clear() != Clear::None;

      margin = marginAbove;
      child->getLayout().setHasClearance(hasClearance);
      if (hasClearance) {
        marginsCollapseThroughTop = false;
      }
      if (isSelfCollapsing(child)) {
        if (hasClearance) {
          // The flow goes on from the top of the empty box's margins, which
          // still collapse with each other and with those that follow.
          blockOffset = childTop - childMarginTop;
          margin = {};
          margin.followsClearance = true;
        }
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

      // Take over the floats the child handed up, in this content box's
      // coordinates.
      for (const auto& placed : childFloats) {
        floats.push_back(contentBox.fromChild(placed));
        lastFloatTop = std::max(lastFloatTop, floats.back().top);
      }
    }

    if (layOutChildren) {
      // `setPosition` counted the child's own top margin, which `childTop`
      // accounts for.
      child->setLayoutPosition(
          child->getLayout().position(PhysicalEdge::Top) - childMarginTop +
              node->getLayout().border(PhysicalEdge::Top) +
              node->getLayout().padding(PhysicalEdge::Top) + childTop,
          PhysicalEdge::Top);
      child->setLayoutPosition(
          inlinePosition(child, inlineStartEdge) +
              node->getLayout().border(inlineStartEdge) +
              node->getLayout().padding(inlineStartEdge) + inlineOffset,
          inlineStartEdge);
      if (direction == Direction::RTL) {
        setChildTrailingPosition(node, child, FlexDirection::RowReverse);
      }
    }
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
    if (performLayout || passesFloatsDownAtWidthFound) {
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

  const bool marginsLeaveThroughBottom =
      isOpenAtBottom && !margin.followsClearance;
  float contentHeight = blockOffset +
      (marginsCollapseThroughTop || marginsLeaveThroughBottom ? 0.0f
                                                              : margin.size());
  // A box that establishes a formatting context grows to contain its floats
  // (CSS 2.1 §10.6.7). One that shares its parent's hands up the ones it
  // added instead.
  if (sharesFloatsWithParent) {
    floats.erase(
        floats.begin(),
        floats.begin() + static_cast<std::ptrdiff_t>(passedDownFloatCount));
    node->getLayout().setSharesFloats(!floats.empty() || readsPassedDownFloats);
    FloatExchange::handUp(node, std::move(floats));
  } else {
    node->getLayout().setSharesFloats(false);
    for (const auto& placed : floats) {
      contentHeight = yoga::maxOrDefined(contentHeight, placed.bottom);
    }
  }
  node->setLayoutMeasuredDimension(
      boundAxis(
          node,
          FlexDirection::Column,
          direction,
          heightSizingMode == SizingMode::StretchFit
              ? availableHeight - marginAxisColumn
              : contentHeight + paddingAndBorderAxisColumn,
          ownerHeight,
          ownerWidth),
      Dimension::Height);
  node->getLayout().setMarginsCollapseThroughBottom(
      marginsLeaveThroughBottom &&
      node->getLayout().measuredDimension(Dimension::Height) ==
          blockOffset + paddingAndBorderAxisColumn);

  if (performLayout) {
    alignContent(
        node,
        node->getLayout().measuredDimension(Dimension::Height) -
            paddingAndBorderAxisColumn - contentHeight);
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
