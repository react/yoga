/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/algorithm/grid/GridLanesLayout.h>

#include <yoga/algorithm/Align.h>
#include <yoga/algorithm/BoundAxis.h>
#include <yoga/algorithm/CalculateLayout.h>
#include <yoga/algorithm/OrderedChildren.h>
#include <yoga/algorithm/grid/GridLayout.h>
#include <yoga/algorithm/grid/LinePlacement.h>
#include <yoga/algorithm/grid/TrackSizing.h>
#include <yoga/numeric/Comparison.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace facebook::yoga {

namespace {

// An item's placement in the grid axis. `start` counts tracks from the first
// one of the implicit grid.
struct LaneItem {
  yoga::Node* node;
  size_t start;
  size_t span;
  bool isAutoPlaced;
};

} // namespace

void calculateGridLanesLayoutInternal(
    Node* node,
    float availableWidth,
    float availableHeight,
    Direction ownerDirection,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    float ownerWidth,
    float ownerHeight,
    bool performLayout,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount) {
  const auto& style = node->style();
  const Direction direction = node->resolveDirection(ownerDirection);
  const float paddingAndBorderInline =
      paddingAndBorderForAxis(node, FlexDirection::Row, direction, ownerWidth);
  const float paddingAndBorderBlock = paddingAndBorderForAxis(
      node, FlexDirection::Column, direction, ownerWidth);
  const float availableInnerWidth = calculateAvailableInnerDimension(
      node,
      direction,
      Dimension::Width,
      availableWidth -
          style.computeMarginForAxis(FlexDirection::Row, ownerWidth),
      paddingAndBorderInline,
      ownerWidth,
      ownerWidth);
  const float availableInnerHeight = calculateAvailableInnerDimension(
      node,
      direction,
      Dimension::Height,
      availableHeight -
          style.computeMarginForAxis(FlexDirection::Column, ownerWidth),
      paddingAndBorderBlock,
      ownerHeight,
      ownerWidth);
  const bool widthIsDefinite = widthSizingMode == SizingMode::StretchFit &&
      yoga::isDefined(availableWidth);
  const bool heightIsDefinite = heightSizingMode == SizingMode::StretchFit &&
      yoga::isDefined(availableHeight);

  // The grid axis has the tracks, and items stack along the other axis. The
  // tracks are columns unless only rows are given.
  const bool lanesAreColumns =
      !style.gridTemplateColumns().empty() || style.gridTemplateRows().empty();
  const Dimension gridDimension =
      lanesAreColumns ? Dimension::Width : Dimension::Height;
  const Dimension stackingDimension =
      lanesAreColumns ? Dimension::Height : Dimension::Width;

  // Step 1: Place the items in the grid axis by their lines, as far as those
  // say, and create the tracks.
  const GridTrackList explicitTracks = lanesAreColumns
      ? explicitGridTracks(
            node,
            direction,
            Dimension::Width,
            widthIsDefinite,
            availableInnerWidth,
            paddingAndBorderInline,
            ownerWidth,
            ownerWidth)
      : explicitGridTracks(
            node,
            direction,
            Dimension::Height,
            heightIsDefinite,
            availableInnerHeight,
            paddingAndBorderBlock,
            ownerHeight,
            ownerWidth);
  const auto explicitLineCount =
      static_cast<int32_t>(explicitTracks.size() + 1);

  struct ItemLinePlacement {
    yoga::Node* node;
    LinePlacement placement;
    bool isAutoPlaced;
  };
  std::vector<ItemLinePlacement> linePlacements;
  linePlacements.reserve(node->getChildCount());
  int32_t minStart = 0;
  auto maxEnd = explicitLineCount - 1;
  int32_t largestAutoPlacedSpan = 1;
  // Items are placed in order-modified document order (css-grid-3 §4.4)
  for (auto child : OrderedChildren{node}) {
    child->processDimensions();
    const auto& childStyle = child->style();
    if (childStyle.display() == Display::None ||
        childStyle.positionType() == PositionType::Absolute) {
      continue;
    }
    const GridLine& startLine = lanesAreColumns ? childStyle.gridColumnStart()
                                                : childStyle.gridRowStart();
    const GridLine& endLine =
        lanesAreColumns ? childStyle.gridColumnEnd() : childStyle.gridRowEnd();
    const auto placement =
        resolveLinePlacement(startLine, endLine, explicitLineCount);
    const bool isAutoPlaced =
        !isDefiniteLine(startLine) && !isDefiniteLine(endLine);
    if (isAutoPlaced) {
      largestAutoPlacedSpan = std::max(largestAutoPlacedSpan, placement.span);
    } else {
      minStart = std::min(minStart, placement.start);
      maxEnd = std::max(maxEnd, placement.end);
    }
    linePlacements.push_back({child, placement, isAutoPlaced});
  }
  maxEnd = std::max(maxEnd, minStart + largestAutoPlacedSpan);
  const auto trackCount = static_cast<size_t>(maxEnd - minStart);

  std::vector<LaneItem> items;
  items.reserve(linePlacements.size());
  for (const auto& [child, placement, isAutoPlaced] : linePlacements) {
    items.push_back(
        {child,
         isAutoPlaced ? 0 : static_cast<size_t>(placement.start - minStart),
         static_cast<size_t>(placement.span),
         isAutoPlaced});
  }

  // createGridTracks() makes the implicit tracks around the explicit ones.
  // The stacking axis gets one `auto` track, which is never sized.
  ResolvedAutoPlacement gridBounds{};
  (lanesAreColumns ? gridBounds.minColumnStart : gridBounds.minRowStart) =
      minStart;
  (lanesAreColumns ? gridBounds.maxColumnEnd : gridBounds.maxRowEnd) = maxEnd;
  (lanesAreColumns ? gridBounds.maxRowEnd : gridBounds.maxColumnEnd) = 1;
  auto gridTracks = lanesAreColumns
      ? createGridTracks(node, gridBounds, explicitTracks, {})
      : createGridTracks(node, gridBounds, {}, explicitTracks);
  auto& laneTracks =
      lanesAreColumns ? gridTracks.columnTracks : gridTracks.rowTracks;

  // Step 2: Size the tracks, as grid layout does. An item that is not placed
  // yet contributes to every track it could be placed in.
  std::vector<GridItem> sizingItems;
  sizingItems.reserve(items.size());
  const auto addSizingItem = [&](const LaneItem& item, size_t start) {
    lanesAreColumns
        ? sizingItems.emplace_back(start, start + item.span, 0, 1, item.node)
        : sizingItems.emplace_back(0, 1, start, start + item.span, item.node);
  };
  for (const auto& item : items) {
    if (item.isAutoPlaced) {
      for (size_t start = 0; start + item.span <= trackCount; start++) {
        addSizingItem(item, start);
      }
    } else {
      addSizingItem(item, item.start);
    }
  }

  float containerInnerWidth =
      widthIsDefinite ? availableInnerWidth : YGUndefined;
  float containerInnerHeight =
      heightIsDefinite ? availableInnerHeight : YGUndefined;
  auto trackSizing = TrackSizing(
      node,
      gridTracks.columnTracks,
      gridTracks.rowTracks,
      containerInnerWidth,
      containerInnerHeight,
      sizingItems,
      widthSizingMode,
      heightSizingMode,
      direction,
      layoutMarkerData,
      depth,
      generationCount);
  // An item's size in the stacking axis is not known while the tracks are
  // sized
  trackSizing.runTrackSizingInOneAxis(gridDimension);

  float& containerGridAxisSize =
      lanesAreColumns ? containerInnerWidth : containerInnerHeight;
  if (yoga::isUndefined(containerGridAxisSize)) {
    const float tracksSize = trackSizing.getTotalBaseSize(gridDimension);
    containerGridAxisSize = lanesAreColumns ? boundContentBoxAxis(
                                                  node,
                                                  FlexDirection::Row,
                                                  direction,
                                                  tracksSize,
                                                  paddingAndBorderInline,
                                                  ownerWidth,
                                                  ownerWidth)
                                            : boundContentBoxAxis(
                                                  node,
                                                  FlexDirection::Column,
                                                  direction,
                                                  tracksSize,
                                                  paddingAndBorderBlock,
                                                  ownerHeight,
                                                  ownerWidth);
    if (lanesAreColumns) {
      trackSizing.setContainerInnerWidth(containerGridAxisSize);
    } else {
      trackSizing.setContainerInnerHeight(containerGridAxisSize);
    }
    // Size the tracks again, as grid layout does, when a minimum or maximum
    // size changed the container's size, and when there are percentage
    // tracks, which were sized as `auto` to find it
    if (containerGridAxisSize != tracksSize ||
        trackSizing.hasPercentageTracks(gridDimension)) {
      trackSizing.runTrackSizingInOneAxis(gridDimension);
    }
  }

  const auto distribution = trackSizing.calculateContentDistribution(
      gridDimension,
      containerGridAxisSize - trackSizing.getTotalBaseSize(gridDimension));
  std::vector<float> trackOffsets(trackCount);
  float trackOffset = distribution.startOffset;
  for (size_t i = 0; i < trackCount; i++) {
    trackOffsets[i] = trackOffset;
    trackOffset += laneTracks[i].baseSize + distribution.effectiveGap;
  }
  // The size of the grid area that `span` tracks from `start` make
  const auto areaSize = [&](size_t start, size_t span) {
    const size_t last = start + span - 1;
    return trackOffsets[last] + laneTracks[last].baseSize - trackOffsets[start];
  };

  // Step 3: Place the items along the stacking axis. Each track has a
  // running position, where its last item ends. An item goes at the largest
  // running position of the tracks it spans, and one that is not placed in
  // the grid axis takes the tracks where that is smallest. Among tracks
  // that are equally good it takes the first after the item before it, so
  // that items fill a row of equal tracks in order.
  const float stackingGap = style.computeGapForDimension(
      stackingDimension,
      lanesAreColumns ? containerInnerHeight : containerInnerWidth);
  std::vector<float> runningPositions(trackCount, 0.0f);
  std::vector<float> itemPositions;
  itemPositions.reserve(items.size());
  std::vector<float> itemEnds;
  itemEnds.reserve(items.size());
  size_t cursor = 0;
  float stackingSize = 0.0f;
  const auto positionAt = [&](size_t start, size_t span) {
    return *std::max_element(
        runningPositions.begin() + static_cast<ptrdiff_t>(start),
        runningPositions.begin() + static_cast<ptrdiff_t>(start + span));
  };
  for (auto& item : items) {
    if (item.isAutoPlaced) {
      float smallest = positionAt(0, item.span);
      for (size_t start = 1; start + item.span <= trackCount; start++) {
        smallest = std::min(smallest, positionAt(start, item.span));
      }
      const auto isTied = [&](size_t start) {
        return start + item.span <= trackCount &&
            yoga::inexactEquals(positionAt(start, item.span), smallest);
      };
      item.start = cursor;
      // One of the starts is tied. The count bounds the search all the same,
      // against a position that is not a number.
      for (size_t i = 0; i < trackCount && !isTied(item.start); i++) {
        // Past the last track, look from the first one
        item.start = item.start + item.span >= trackCount ? 0 : item.start + 1;
      }
      if (item.start + item.span > trackCount) {
        item.start = 0;
      }
      cursor = item.start + item.span;
    }
    const float position = positionAt(item.start, item.span);
    itemPositions.push_back(position);

    const float gridAxisAreaSize = areaSize(item.start, item.span);
    const auto constraints = trackSizing.calculateItemConstraints(
        GridItem(0, 1, 0, 1, item.node),
        lanesAreColumns ? gridAxisAreaSize : YGUndefined,
        lanesAreColumns ? YGUndefined : gridAxisAreaSize);
    calculateLayoutInternal(
        item.node,
        constraints.width,
        constraints.height,
        direction,
        constraints.widthSizingMode,
        constraints.heightSizingMode,
        constraints.containingBlockWidth,
        constraints.containingBlockHeight,
        false,
        LayoutPassReason::kMeasureChild,
        layoutMarkerData,
        depth + 1,
        generationCount);
    const float itemEnd = position +
        item.node->getLayout().measuredDimension(stackingDimension) +
        item.node->style().computeMarginForAxis(
            lanesAreColumns ? FlexDirection::Column : FlexDirection::Row,
            constraints.containingBlockWidth);
    std::fill(
        runningPositions.begin() + static_cast<ptrdiff_t>(item.start),
        runningPositions.begin() +
            static_cast<ptrdiff_t>(item.start + item.span),
        itemEnd + stackingGap);
    itemEnds.push_back(itemEnd);
    stackingSize = std::max(stackingSize, itemEnd);
  }

  // A container sized by its content has no definite block size while its
  // items are aligned, whatever its min-height and max-height. Its inline
  // size is resolved first, with min-width and max-width.
  float& containerStackingAxisSize =
      lanesAreColumns ? containerInnerHeight : containerInnerWidth;
  if (yoga::isUndefined(containerStackingAxisSize)) {
    containerStackingAxisSize = lanesAreColumns ? stackingSize
                                                : boundContentBoxAxis(
                                                      node,
                                                      FlexDirection::Row,
                                                      direction,
                                                      stackingSize,
                                                      paddingAndBorderInline,
                                                      ownerWidth,
                                                      ownerWidth);
  }

  node->setLayoutMeasuredDimension(
      boundAxis(
          node,
          FlexDirection::Row,
          direction,
          containerInnerWidth + paddingAndBorderInline,
          ownerWidth,
          ownerWidth),
      Dimension::Width);
  node->setLayoutMeasuredDimension(
      boundAxis(
          node,
          FlexDirection::Column,
          direction,
          containerInnerHeight + paddingAndBorderBlock,
          ownerHeight,
          ownerWidth),
      Dimension::Height);

  if (!performLayout) {
    return;
  }

  // Step 4: Align the items in the stacking axis. An item's alignment
  // container is its margin box and the empty space after it: up to the next
  // item in each of its tracks, less the container's gap. For the last item
  // of a track it is up to the end of the container's content box when the
  // size in the stacking axis is definite, and otherwise up to the end of the
  // longest track. The draft says the longest track in both cases; Chrome and
  // web-platform-tests (grid-lanes/alignment/column-align-items-003.html,
  // whose last item stretches to the end of the content box) differ for a
  // definite size. `center` and `end` move
  // the item into that space. Yoga's `stretch` is also CSS's default,
  // `normal`, which leaves the item at the start.
  std::vector<float> nextPositions(
      trackCount, containerStackingAxisSize + stackingGap);
  for (size_t i = items.size(); i-- > 0;) {
    const auto& item = items[i];
    const auto tracksBegin =
        nextPositions.begin() + static_cast<ptrdiff_t>(item.start);
    const auto tracksEnd = tracksBegin + static_cast<ptrdiff_t>(item.span);
    const float spaceAfter = std::max(
        0.0f,
        *std::min_element(tracksBegin, tracksEnd) - stackingGap - itemEnds[i]);
    std::fill(tracksBegin, tracksEnd, itemPositions[i]);

    const auto& itemStyle = item.node->style();
    const FlexDirection stackingAxis =
        lanesAreColumns ? FlexDirection::Column : FlexDirection::Row;
    const bool startMarginIsAuto =
        itemStyle.inlineStartMarginIsAuto(stackingAxis, direction);
    const bool endMarginIsAuto =
        itemStyle.inlineEndMarginIsAuto(stackingAxis, direction);
    // Auto margins take the space before alignment does
    bool isCentered = startMarginIsAuto && endMarginIsAuto;
    bool isAtEnd = startMarginIsAuto && !endMarginIsAuto;
    const bool hasAutoMargin = startMarginIsAuto || endMarginIsAuto;
    if (!hasAutoMargin && lanesAreColumns) {
      const Align align = resolveChildAlignment(node, item.node);
      isCentered = align == Align::Center;
      isAtEnd = align == Align::FlexEnd || align == Align::End;
    } else if (!hasAutoMargin) {
      const Justify justify = resolveChildJustification(node, item.node);
      isCentered = justify == Justify::Center;
      isAtEnd = justify == Justify::FlexEnd || justify == Justify::End;
    }
    if (isCentered) {
      itemPositions[i] += spaceAfter / 2.0f;
    } else if (isAtEnd) {
      itemPositions[i] += spaceAfter;
    }
  }

  // Step 5: Lay out each item in its grid area, which in the stacking axis
  // starts at the item's position and has no definite size.
  const float leadingPaddingAndBorderInline =
      style.computeInlineStartPaddingAndBorder(
          FlexDirection::Row, direction, ownerWidth);
  const float leadingPaddingAndBorderBlock =
      style.computeInlineStartPaddingAndBorder(
          FlexDirection::Column, direction, ownerWidth);
  for (size_t i = 0; i < items.size(); i++) {
    const auto& item = items[i];
    const float gridAxisStart = trackOffsets[item.start];
    const float gridAxisAreaSize = areaSize(item.start, item.span);
    layoutGridItemInArea(
        node,
        GridItem(0, 1, 0, 1, item.node),
        trackSizing,
        direction,
        leadingPaddingAndBorderInline +
            (lanesAreColumns ? gridAxisStart : itemPositions[i]),
        leadingPaddingAndBorderBlock +
            (lanesAreColumns ? itemPositions[i] : gridAxisStart),
        lanesAreColumns ? gridAxisAreaSize : YGUndefined,
        lanesAreColumns ? YGUndefined : gridAxisAreaSize,
        layoutMarkerData,
        depth,
        generationCount);
  }

  layoutGridAbsoluteDescendants(
      node,
      direction,
      widthSizingMode,
      availableInnerWidth,
      availableInnerHeight,
      layoutMarkerData,
      depth,
      generationCount);
}

} // namespace facebook::yoga
