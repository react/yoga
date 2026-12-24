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

static constexpr uint8_t kDependsOnBoth = kDependsOnWidth | kDependsOnHeight;

// The traits that `node` has through a child that gets the size of the node on
// the given axis.
static uint8_t contentTraits(
    const yoga::Node* const node,
    const Dimension dimension,
    const uint8_t childTraits,
    const bool isOnlyChild) {
  const uint8_t hasContent =
      dimension == Dimension::Width ? kHasContentOfWidth : kHasContentOfHeight;
  const uint8_t stretchesContent = dimension == Dimension::Width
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

static uint8_t computeMeasureTraits(
    const yoga::Node* const node,
    const uint32_t generationCount) {
  if (node->hasMeasureFunc()) {
    return kHasContentOfWidth | kHasContentOfHeight;
  }
  if (node->getChildCount() == 0) {
    return 0;
  }
  const Style& style = node->style();
  if (style.display() != Display::Flex || node->hasContentsChildren() ||
      style.flexWrap() != Wrap::NoWrap ||
      style.alignItems() == Align::Baseline) {
    return kDependsOnBoth;
  }

  uint8_t traits = 0;
  if (style.gap(Gutter::All).isPercent() ||
      style.gap(Gutter::Column).isPercent() ||
      style.gap(Gutter::Row).isPercent()) {
    return kDependsOnBoth;
  }

  const bool isMainAxisRow = isRow(style.flexDirection());
  const auto isInFlow = [](const yoga::Node* const child) {
    return child->style().display() != Display::None &&
        child->style().positionType() != PositionType::Absolute;
  };
  size_t inFlowCount = 0;
  for (const auto child : node->getChildren()) {
    inFlowCount += isInFlow(child) ? 1 : 0;
  }

  for (const auto child : node->getChildren()) {
    if (!isInFlow(child)) {
      continue;
    }
    const Style& childStyle = child->style();
    const auto flexBasis = child->processFlexBasis();
    const float flexGrow = child->resolveFlexGrow();
    if (childStyle.aspectRatio().isDefined() || childStyle.hasSizeKeyword() ||
        childStyle.alignSelf() == Align::Baseline ||
        child->isReferenceBaseline() ||
        // Each measurement leaves the resolved values in the item
        childStyle.hasPercentMarginOrPadding() ||
        // Each measurement of the node can leave another flex base size in the
        // item, which later measurements and the layout read
        flexBasis.isPoints() || flexBasis.isPercent() ||
        // The item can be larger than its maximum size
        childStyle.maxDimension(Dimension::Height).isDefined() ||
        (childStyle.maxDimension(Dimension::Width).isDefined() &&
         childStyle.minDimension(Dimension::Width).isDefined()) ||
        // The item takes only a part of the free space
        (flexGrow > 0 && flexGrow < 1)) {
      return kDependsOnBoth;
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

    const uint8_t childTraits = measureTraits(child, generationCount);
    traits |= childTraits & (kDependsOnBoth | kFlexesWidth | kFlexesHeight);
    // The node gives its size to a child that it stretches or flexes
    for (const auto dimension : {Dimension::Width, Dimension::Height}) {
      const bool isMainAxis = (dimension == Dimension::Width) == isMainAxisRow;
      if (isMainAxis ? flexes
                     : resolveChildAlignment(node, child) == Align::Stretch) {
        traits |= contentTraits(node, dimension, childTraits, inFlowCount == 1);
      }
    }
    if ((traits & kDependsOnBoth) == kDependsOnBoth) {
      break;
    }
  }
  return traits;
}

uint8_t measureTraits(
    const yoga::Node* const node,
    const uint32_t generationCount) {
  if (const auto traits = node->getMeasureTraits(generationCount)) {
    return *traits;
  }
  const uint8_t traits = computeMeasureTraits(node, generationCount);
  node->setMeasureTraits(traits, generationCount);
  return traits;
}

} // namespace facebook::yoga
