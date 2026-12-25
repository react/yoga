/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/algorithm/Align.h>
#include <yoga/algorithm/FlexDirection.h>
#include <yoga/algorithm/MeasureTraits.h>

namespace facebook::yoga {

static constexpr uint16_t kDependsOnBoth = kDependsOnWidth | kDependsOnHeight;
static constexpr uint16_t kDependsOnAll =
    kDependsOnBoth | kDependsOnHeightLimit;

// The traits that `node` has through a child that gets the size of the node on
// the given axis.
static uint16_t contentTraits(
    const yoga::Node* const node,
    const Dimension dimension,
    const uint16_t childTraits,
    const bool isOnlyChild) {
  const uint16_t hasContent =
      dimension == Dimension::Width ? kHasContentOfWidth : kHasContentOfHeight;
  const uint16_t stretchesContent = dimension == Dimension::Width
      ? kStretchesContentWidth
      : kStretchesContentHeight;
  if ((childTraits & hasContent) == 0) {
    return 0;
  }
  const bool canBeLargerThanChild =
      !isOnlyChild || node->style().minDimension(dimension).isDefined();
  return hasContent |
      (canBeLargerThanChild ? stretchesContent
                            : (childTraits & stretchesContent));
}

static uint16_t computeMeasureTraits(
    const yoga::Node* const node,
    const uint32_t generationCount) {
  if (node->hasMeasureFunc()) {
    return kHasContentOfWidth | kHasContentOfHeight;
  }
  if (node->getChildCount() == 0) {
    return 0;
  }
  const Style& style = node->style();
  const bool isMainAxisRow = isRow(style.flexDirection());
  const bool wraps = style.flexWrap() != Wrap::NoWrap;
  if (style.display() != Display::Flex || (wraps && !isMainAxisRow) ||
      style.gap(Gutter::All).isPercent() ||
      style.gap(Gutter::Column).isPercent() ||
      style.gap(Gutter::Row).isPercent()) {
    return kDependsOnAll;
  }

  uint16_t traits = wraps ? kNeedsExactWidth : 0;
  if (wraps || node->hasContentsChildren() ||
      style.alignItems() == Align::Baseline) {
    traits |= kDependsOnBoth;
  }

  const auto isInFlow = [](const yoga::Node* const child) {
    return child->style().display() != Display::None &&
        child->style().positionType() != PositionType::Absolute;
  };
  size_t inFlowCount = 0;
  for (const auto child : node->getLayoutChildren()) {
    inFlowCount += isInFlow(child) ? 1 : 0;
  }

  for (const auto child : node->getLayoutChildren()) {
    if (!isInFlow(child)) {
      continue;
    }
    const Style& childStyle = child->style();
    const auto flexBasis = child->processFlexBasis();
    const float flexGrow = child->resolveFlexGrow();
    const bool hasLengthBasis = flexBasis.isPoints() || flexBasis.isPercent();
    if (childStyle.hasSizeKeyword() ||
        childStyle.resolvesAgainstOwnerHeight() ||
        // The offset of the item can be a part of the baseline of the node
        childStyle.hasPercentPosition() ||
        // Each measurement of the node can leave another flex base size in the
        // item, which later measurements and the layout read
        (hasLengthBasis &&
         (!isMainAxisRow || child->getConfig()->useWebFlexBasis()))) {
      traits |= kDependsOnHeightLimit;
    }
    if (childStyle.aspectRatio().isDefined() || childStyle.hasSizeKeyword() ||
        childStyle.alignSelf() == Align::Baseline ||
        child->isReferenceBaseline() ||
        // Each measurement leaves the resolved values in the item
        childStyle.hasPercentMarginOrPadding() || hasLengthBasis ||
        // The item can be larger than its maximum size
        childStyle.maxDimension(Dimension::Height).isDefined() ||
        (childStyle.maxDimension(Dimension::Width).isDefined() &&
         childStyle.minDimension(Dimension::Width).isDefined()) ||
        // The item takes only a part of the free space
        (flexGrow > 0 && flexGrow < 1)) {
      traits |= kDependsOnBoth;
    }
    if (childStyle.resolvesAgainstOwnerWidth()) {
      traits |= kDependsOnWidth;
    }
    if (childStyle.resolvesAgainstOwnerHeight()) {
      traits |= kDependsOnHeight;
    }
    const bool flexes = flexGrow != 0 || child->resolveFlexShrink() != 0;
    if (flexes) {
      traits |= isMainAxisRow ? kFlexesWidth : kFlexesHeight;
    }

    uint16_t childTraits = measureTraits(child, generationCount);
    // The content of an item with a fixed size sees only that size
    const auto width = childStyle.dimension(Dimension::Width);
    if (width.isPoints()) {
      childTraits &= ~kDependsOnWidth;
    }
    if (childStyle.dimension(Dimension::Height).isPoints() ||
        (childStyle.aspectRatio().isDefined() &&
         (width.isPoints() || width.isPercent()))) {
      childTraits &= ~(kDependsOnHeight | kDependsOnHeightLimit);
    }
    traits |= childTraits & (kDependsOnAll | kFlexesWidth | kFlexesHeight);
    if ((childTraits & kNeedsExactWidth) != 0) {
      const bool hasExactWidth =
          childStyle.dimension(Dimension::Width).isPoints() ||
          (isMainAxisRow
               ? flexBasis.isPoints()
               : resolveChildAlignment(node, child) == Align::Stretch);
      // The baseline reads what the last measurement left in the item
      const bool isBaselineItem =
          resolveChildAlignment(node, child) == Align::Baseline;
      traits |= hasExactWidth && !isBaselineItem ? kNeedsExactWidth
                                                 : kDependsOnHeightLimit;
    }
    if (hasLengthBasis ||
        (childStyle.aspectRatio().isDefined() &&
         !childStyle.dimension(Dimension::Width).isPoints() &&
         !childStyle.dimension(Dimension::Height).isPoints())) {
      traits |= kNeedsExactWidth;
    }
    // The node gives its size to a child that it stretches or flexes
    for (const auto dimension : {Dimension::Width, Dimension::Height}) {
      const bool isMainAxis = (dimension == Dimension::Width) == isMainAxisRow;
      if (isMainAxis ? flexes
                     : resolveChildAlignment(node, child) == Align::Stretch) {
        traits |= contentTraits(node, dimension, childTraits, inFlowCount == 1);
      }
    }
    if ((traits & kDependsOnAll) == kDependsOnAll) {
      break;
    }
  }
  return traits;
}

uint16_t measureTraits(
    const yoga::Node* const node,
    const uint32_t generationCount) {
  if (const auto traits = node->getMeasureTraits(generationCount)) {
    return *traits;
  }
  const uint16_t traits = computeMeasureTraits(node, generationCount);
  node->setMeasureTraits(traits, generationCount);
  return traits;
}

} // namespace facebook::yoga
