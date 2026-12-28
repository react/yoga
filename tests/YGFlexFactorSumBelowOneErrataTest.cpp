/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <vector>

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

namespace {

struct ShrinkItem {
  float flexShrink;
  float minWidth;
  float flexBasis = 100;
  float maxWidth = YGUndefined;
};

YGErrata defaultErrata() {
  const YGConfigRef config = YGConfigNew();
  const YGErrata errata = YGConfigGetErrata(config);
  YGConfigFree(config);
  return errata;
}

const YGErrata kDefaultErrataWithoutSum = static_cast<YGErrata>(
    defaultErrata() & ~YGErrataFlexFactorSumBelowOneIgnored);

// Lays out a row of the given width and returns its items' widths
std::vector<float> shrinkRow(
    YGErrata errata,
    float width,
    const std::vector<ShrinkItem>& items,
    float pointScaleFactor = 1) {
  const YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, errata);
  YGConfigSetPointScaleFactor(config, pointScaleFactor);
  const YGNodeRef row = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetWidth(row, width);
  for (size_t i = 0; i < items.size(); i++) {
    const YGNodeRef item = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasis(item, items[i].flexBasis);
    YGNodeStyleSetFlexShrink(item, items[i].flexShrink);
    YGNodeStyleSetMinWidth(item, items[i].minWidth);
    YGNodeStyleSetMaxWidth(item, items[i].maxWidth);
    YGNodeInsertChild(row, item, i);
  }
  YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
  std::vector<float> widths;
  for (size_t i = 0; i < items.size(); i++) {
    widths.push_back(YGNodeLayoutGetWidth(YGNodeGetChild(row, i)));
  }
  YGNodeFreeRecursive(row);
  YGConfigFree(config);
  return widths;
}

} // namespace

// FlexFirstPassUsesRunningTotals, set by default, divides each item's share in
// the first pass by the totals left after earlier items froze. Clearing only
// FlexFactorSumBelowOneIgnored makes the first pass divide against one
// snapshot of the totals instead, so these rows match Chrome in either order.
TEST(YogaTest, fractional_shrink_with_running_totals_matches_chrome) {
  const auto widths = [](float width, const std::vector<ShrinkItem>& items) {
    return shrinkRow(kDefaultErrataWithoutSum, width, items);
  };
  EXPECT_EQ(
      (std::vector<float>{90, 75}), widths(100, {{0.25f, 90}, {0.25f, 60}}));
  EXPECT_EQ(
      (std::vector<float>{75, 90}), widths(100, {{0.25f, 60}, {0.25f, 90}}));
  // The factors sum to one until the first item freezes
  EXPECT_EQ(
      (std::vector<float>{90, 80, 80}),
      widths(220, {{0.5f, 90}, {0.25f, 70}, {0.25f, 0}}));
  EXPECT_EQ(
      (std::vector<float>{60, 275}),
      widths(300, {{0.75f, 60}, {0.25f, 0, 300}}));
  EXPECT_EQ(
      (std::vector<float>{275, 60}),
      widths(300, {{0.25f, 0, 300}, {0.75f, 60}}));
}

// Under FlexFromClampedFlexBasis an item flexes from its flex basis clamped to
// its bounds, and its shrink share is weighted by that clamped basis over the
// line's total of unclamped bases. Clearing only FlexFactorSumBelowOneIgnored
// takes half of the deficit with that weighting.
TEST(YogaTest, fractional_shrink_composes_with_clamped_flex_basis) {
  const std::vector<ShrinkItem> items = {
      {.flexShrink = 0.5f, .minWidth = 0, .maxWidth = 60}};
  EXPECT_FLOAT_EQ(48, shrinkRow(defaultErrata(), 40, items)[0]);
  EXPECT_FLOAT_EQ(54, shrinkRow(kDefaultErrataWithoutSum, 40, items)[0]);
  EXPECT_FLOAT_EQ(60, shrinkRow(YGErrataNone, 40, items)[0]);

  // Items with zero bases start from their minimums, so their scaled shrink
  // factors sum to zero over the line while each item's own is nonzero. They
  // stay at their minimums, as in Chrome.
  const struct {
    float flexShrink;
    float maxWidth;
  } zeroBasisRows[] = {{0.25f, YGUndefined}, {0.25f, 100}, {0.5f, 100}};
  for (const auto& row : zeroBasisRows) {
    EXPECT_EQ(
        (std::vector<float>{40, 40}),
        shrinkRow(
            kDefaultErrataWithoutSum,
            50,
            {{.flexShrink = row.flexShrink,
              .minWidth = 40,
              .flexBasis = 0,
              .maxWidth = row.maxWidth},
             {.flexShrink = row.flexShrink, .minWidth = 40, .flexBasis = 0}}))
        << "flex-shrink " << row.flexShrink << ", max-width " << row.maxWidth;
  }
}

// Freezing the first item at its maximum leaves the second item's scaled
// shrink factor, which a running total that held the first item's 2048 loses
// to rounding. The second item absorbs the initial free space times its
// factor: 0.39965 for a factor of 0.0001, and 0.00039965 for 1e-7, whose
// scaled factor is small enough to pass for such a rounding residual.
TEST(YogaTest, fractional_shrink_keeps_small_scaled_factor) {
  const auto widths = [](float flexShrink) {
    return shrinkRow(
        YGErrataNone,
        100.5f,
        {{.flexShrink = 0.5f,
          .minWidth = 0,
          .flexBasis = 4096,
          .maxWidth = 100},
         {.flexShrink = flexShrink, .minWidth = 0, .flexBasis = 1}},
        0);
  };
  EXPECT_FLOAT_EQ(100, widths(0.0001f)[0]);
  EXPECT_NEAR(0.60035f, widths(0.0001f)[1], 1e-5f);
  EXPECT_NEAR(0.99960035f, widths(1e-7f)[1], 1e-7f);
}

// Clearing FlexFactorSumBelowOneIgnored leaves a line alone when its factors
// do not sum below one before the first pass and that pass freezes every item,
// which leaves no factor to sum. These shrink factors sum to one before the
// first pass freezes both items at their minimum widths.
TEST(YogaTest, all_frozen_line_keeps_layout_without_erratum) {
  const std::vector<ShrinkItem> items = {{0.5f, 40}, {0.5f, 40}};
  EXPECT_EQ(
      shrinkRow(YGErrataFlexFactorSumBelowOneIgnored, 50, items),
      shrinkRow(YGErrataNone, 50, items));
}
