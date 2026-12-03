/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>
#include <yoga/algorithm/grid/AutoPlacement.h>
#include <yoga/algorithm/grid/LinePlacement.h>
#include <limits>
#include <memory>

namespace facebook::yoga {

constexpr int intMax = std::numeric_limits<int>::max();
constexpr int intMin = std::numeric_limits<int>::min();

TEST(GridLineLimits, setters_clamp_lines_and_spans) {
  const std::unique_ptr<YGNode, decltype(&YGNodeFree)> item(
      YGNodeNew(), YGNodeFree);
  const auto& style = resolveRef(item.get())->style();

  YGNodeStyleSetGridColumnStart(item.get(), intMax);
  YGNodeStyleSetGridColumnEnd(item.get(), intMin);
  YGNodeStyleSetGridRowStart(item.get(), intMin);
  YGNodeStyleSetGridRowEnd(item.get(), intMax);
  EXPECT_EQ(YGNodeStyleGetGridColumnStart(item.get()), 10000);
  EXPECT_EQ(YGNodeStyleGetGridColumnEnd(item.get()), -10000);
  EXPECT_EQ(YGNodeStyleGetGridRowStart(item.get()), -10000);
  EXPECT_EQ(YGNodeStyleGetGridRowEnd(item.get()), 10000);

  YGNodeStyleSetGridColumnStartSpan(item.get(), intMin);
  YGNodeStyleSetGridColumnEndSpan(item.get(), intMax);
  YGNodeStyleSetGridRowStartSpan(item.get(), intMax);
  YGNodeStyleSetGridRowEndSpan(item.get(), intMin);
  EXPECT_EQ(style.gridColumnStart().integer, -10000);
  EXPECT_EQ(style.gridColumnEnd().integer, 10000);
  EXPECT_EQ(style.gridRowStart().integer, 10000);
  EXPECT_EQ(style.gridRowEnd().integer, -10000);
}

TEST(GridLineLimits, extreme_line_numbers_resolve_without_overflow) {
  const std::unique_ptr<YGNode, decltype(&YGNodeFree)> item(
      YGNodeNew(), YGNodeFree);
  const auto& style = resolveRef(item.get())->style();

  YGNodeStyleSetGridColumnStart(item.get(), intMax);
  const auto withAutoEnd =
      resolveLinePlacement(style.gridColumnStart(), style.gridColumnEnd(), 2);
  EXPECT_EQ(withAutoEnd.start, 9999);
  EXPECT_EQ(withAutoEnd.end, 10000);

  YGNodeStyleSetGridColumnEnd(item.get(), intMin);
  const auto placement =
      resolveLinePlacement(style.gridColumnStart(), style.gridColumnEnd(), 2);
  EXPECT_EQ(placement.start, -9998);
  EXPECT_EQ(placement.end, 9999);
  EXPECT_EQ(placement.span, 19997);
}

TEST(GridLineLimits, extreme_auto_placement_span_is_bounded) {
  const std::unique_ptr<YGNode, decltype(&YGNodeFreeRecursive)> grid(
      YGNodeNew(), YGNodeFreeRecursive);
  YGNodeStyleSetDisplay(grid.get(), YGDisplayGrid);

  const auto blocker = YGNodeNew();
  YGNodeStyleSetGridRowStart(blocker, 1);
  YGNodeStyleSetGridColumnStart(blocker, 1);
  YGNodeInsertChild(grid.get(), blocker, 0);

  const auto item = YGNodeNew();
  YGNodeStyleSetGridRowStart(item, 1);
  YGNodeStyleSetGridColumnEndSpan(item, intMax);
  YGNodeInsertChild(grid.get(), item, 1);

  const auto placement =
      AutoPlacement::performAutoPlacement(resolveRef(grid.get()), 0, 0);
  ASSERT_EQ(placement.gridItems.size(), 2u);
  EXPECT_EQ(placement.gridItems[1].columnStart, 1);
  EXPECT_EQ(placement.gridItems[1].columnEnd, 10001);

  // A span below 1 places the item in one track
  YGNodeStyleSetGridColumnEndSpan(item, intMin);
  const auto withNegativeSpan =
      AutoPlacement::performAutoPlacement(resolveRef(grid.get()), 0, 0);
  ASSERT_EQ(withNegativeSpan.gridItems.size(), 2u);
  EXPECT_EQ(withNegativeSpan.gridItems[1].columnStart, 1);
  EXPECT_EQ(withNegativeSpan.gridItems[1].columnEnd, 2);
}

} // namespace facebook::yoga
