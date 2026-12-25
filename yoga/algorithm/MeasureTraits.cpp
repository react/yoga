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

  size_t inFlowCount = 0;
  for (const auto child : node->getLayoutChildren()) {
    if (child->style().display() == Display::None ||
        child->style().positionType() == PositionType::Absolute) {
      continue;
    }
    inFlowCount++;
    const Style& childStyle = child->style();
    const auto flexBasis = child->processFlexBasis();
    const float flexGrow = child->resolveFlexGrow();
    const bool hasLengthBasis = flexBasis.isPoints() || flexBasis.isPercent();
    // Keywords read the available size, and a type of value that is not known
    // here can do the same
    if (childStyle.hasOtherSizeType() || childStyle.hasOtherSpacingType()) {
      traits |= kDependsOnAll;
    }
    if (childStyle.resolvesAgainstOwnerHeight() ||
        // The offset of the item can be a part of the baseline of the node
        childStyle.hasPercentPosition() ||
        // Each measurement of the node can leave another flex base size in the
        // item, which later measurements and the layout read
        (hasLengthBasis &&
         (!isMainAxisRow || child->getConfig()->useWebFlexBasis()))) {
      traits |= kDependsOnHeightLimit;
    }
    if (childStyle.aspectRatio().isDefined() ||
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
    const bool stretches = resolveChildAlignment(node, child) == Align::Stretch;
    if (isMainAxisRow ? flexes : stretches) {
      traits |= childTraits & (kHasContentOfWidth | kStretchesContentWidth);
    }
    if (isMainAxisRow ? stretches : flexes) {
      traits |= childTraits & (kHasContentOfHeight | kStretchesContentHeight);
    }
    if ((traits & kDependsOnAll) == kDependsOnAll) {
      return traits;
    }
  }

  // The node can be larger than such a child
  if ((traits & kHasContentOfWidth) != 0 &&
      (inFlowCount > 1 || style.minDimension(Dimension::Width).isDefined())) {
    traits |= kStretchesContentWidth;
  }
  if ((traits & kHasContentOfHeight) != 0 &&
      (inFlowCount > 1 || style.minDimension(Dimension::Height).isDefined())) {
    traits |= kStretchesContentHeight;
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
