/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

using namespace ::testing;

class YogaTest_HadOverflowTests : public Test {
 protected:
  YogaTest_HadOverflowTests() : config(YGConfigNew()) {
    root = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(root, 200);
    YGNodeStyleSetHeight(root, 100);
    YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);
    YGNodeStyleSetFlexWrap(root, YGWrapNoWrap);
  }

  ~YogaTest_HadOverflowTests() override {
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }

  YGNodeRef root;
  YGConfigRef config;
};

TEST_F(
    YogaTest_HadOverflowTests,
    children_overflow_no_wrap_and_no_flex_children) {
  YGNodeRef child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child0, 80);
  YGNodeStyleSetHeight(child0, 40);
  YGNodeStyleSetMargin(child0, YGEdgeTop, 10);
  YGNodeStyleSetMargin(child0, YGEdgeBottom, 15);
  YGNodeInsertChild(root, child0, 0);
  YGNodeRef child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child1, 80);
  YGNodeStyleSetHeight(child1, 40);
  YGNodeStyleSetMargin(child1, YGEdgeBottom, 5);
  YGNodeInsertChild(root, child1, 1);

  YGNodeCalculateLayout(root, 200, 100, YGDirectionLTR);

  ASSERT_TRUE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(
    YogaTest_HadOverflowTests,
    spacing_overflow_no_wrap_and_no_flex_children) {
  YGNodeRef child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child0, 80);
  YGNodeStyleSetHeight(child0, 40);
  YGNodeStyleSetMargin(child0, YGEdgeTop, 10);
  YGNodeStyleSetMargin(child0, YGEdgeBottom, 10);
  YGNodeInsertChild(root, child0, 0);
  YGNodeRef child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child1, 80);
  YGNodeStyleSetHeight(child1, 40);
  YGNodeStyleSetMargin(child1, YGEdgeBottom, 5);
  YGNodeInsertChild(root, child1, 1);

  YGNodeCalculateLayout(root, 200, 100, YGDirectionLTR);

  ASSERT_TRUE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, flex_line_overflow_tolerates_rounding) {
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 2999.7f);

  for (size_t i = 0; i < 9; i++) {
    YGNodeRef child = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(child, 333.3f);
    YGNodeInsertChild(root, child, i);
  }

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FALSE(YGNodeLayoutGetHadOverflow(root));

  YGConfigSetErrata(config, YGErrataNone);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FALSE(YGNodeLayoutGetHadOverflow(root));

  YGNodeStyleSetGap(root, YGGutterColumn, 0.0001f);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_TRUE(YGNodeLayoutGetHadOverflow(root));

  YGNodeStyleSetGap(root, YGGutterColumn, 0.0f);
  YGNodeStyleSetMargin(YGNodeGetChild(root, 0), YGEdgeLeft, 0.0008f);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_TRUE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, flex_line_tolerates_rounding_in_long_lines) {
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 1665.0f);

  for (size_t i = 0; i < 50; ++i) {
    YGNodeRef child = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(child, 33.3f);
    YGNodeInsertChild(root, child, i);
  }

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FALSE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, flex_line_tolerates_rounded_inputs) {
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 0.45f);

  for (size_t i = 0; i < 3; ++i) {
    YGNodeRef child = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(child, 0.15f);
    YGNodeInsertChild(root, child, i);
  }

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FALSE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, flex_line_overflow_beyond_rounding) {
  YGNodeRef column = YGNodeNewWithConfig(config);
  YGNodeStyleSetJustifyContent(column, YGJustifyCenter);
  YGNodeInsertChild(root, column, 0);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(item, YGFlexDirectionRow);
  YGNodeStyleSetHeightPercent(item, 150);
  YGNodeStyleSetMaxHeightPercent(item, 60);
  YGNodeInsertChild(column, item, 0);

  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(content, 20);
  YGNodeInsertChild(item, content, 0);

  YGNodeStyleSetHeightAuto(root);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_EQ(20, YGNodeLayoutGetHeight(column));
  ASSERT_EQ(-5, YGNodeLayoutGetTop(item));
  EXPECT_TRUE(YGNodeLayoutGetHadOverflow(column));
}

TEST_F(YogaTest_HadOverflowTests, flex_line_overflow_past_float_range) {
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);

  for (size_t i = 0; i < 2; ++i) {
    YGNodeRef child = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(child, 3e38f);
    YGNodeInsertChild(root, child, i);
  }

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_TRUE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, flex_line_tolerates_rounding_when_shrinking) {
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 25);

  for (const float basis : {10.0f, 100.0f}) {
    YGNodeRef child = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasis(child, basis);
    YGNodeStyleSetFlexShrink(child, 1);
    YGNodeInsertChild(root, child, YGNodeGetChildCount(root));
  }

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FALSE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, no_overflow_no_wrap_and_flex_children) {
  YGNodeRef child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child0, 80);
  YGNodeStyleSetHeight(child0, 40);
  YGNodeStyleSetMargin(child0, YGEdgeTop, 10);
  YGNodeStyleSetMargin(child0, YGEdgeBottom, 10);
  YGNodeInsertChild(root, child0, 0);
  YGNodeRef child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child1, 80);
  YGNodeStyleSetHeight(child1, 40);
  YGNodeStyleSetMargin(child1, YGEdgeBottom, 5);
  YGNodeStyleSetFlexShrink(child1, 1);
  YGNodeInsertChild(root, child1, 1);

  YGNodeCalculateLayout(root, 200, 100, YGDirectionLTR);

  ASSERT_FALSE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, hadOverflow_gets_reset_if_not_logger_valid) {
  YGNodeRef child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child0, 80);
  YGNodeStyleSetHeight(child0, 40);
  YGNodeStyleSetMargin(child0, YGEdgeTop, 10);
  YGNodeStyleSetMargin(child0, YGEdgeBottom, 10);
  YGNodeInsertChild(root, child0, 0);
  YGNodeRef child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child1, 80);
  YGNodeStyleSetHeight(child1, 40);
  YGNodeStyleSetMargin(child1, YGEdgeBottom, 5);
  YGNodeInsertChild(root, child1, 1);

  YGNodeCalculateLayout(root, 200, 100, YGDirectionLTR);

  ASSERT_TRUE(YGNodeLayoutGetHadOverflow(root));

  YGNodeStyleSetFlexShrink(child1, 1);

  YGNodeCalculateLayout(root, 200, 100, YGDirectionLTR);

  ASSERT_FALSE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, spacing_overflow_in_nested_nodes) {
  YGNodeRef child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child0, 80);
  YGNodeStyleSetHeight(child0, 40);
  YGNodeStyleSetMargin(child0, YGEdgeTop, 10);
  YGNodeStyleSetMargin(child0, YGEdgeBottom, 10);
  YGNodeInsertChild(root, child0, 0);
  YGNodeRef child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child1, 80);
  YGNodeStyleSetHeight(child1, 40);
  YGNodeInsertChild(root, child1, 1);
  YGNodeRef child1_1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(child1_1, 80);
  YGNodeStyleSetHeight(child1_1, 40);
  YGNodeStyleSetMargin(child1_1, YGEdgeBottom, 5);
  YGNodeInsertChild(child1, child1_1, 0);

  YGNodeCalculateLayout(root, 200, 100, YGDirectionLTR);

  ASSERT_TRUE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, grid_tracks_larger_than_container) {
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetGridTemplateColumnsCount(root, 1);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 150);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 150);
  YGNodeInsertChild(root, YGNodeNewWithConfig(config), 0);

  // The row is taller than the container
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_TRUE(YGNodeLayoutGetHadOverflow(root));

  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 100);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FALSE(YGNodeLayoutGetHadOverflow(root));

  // The column is wider than the container
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 250);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_TRUE(YGNodeLayoutGetHadOverflow(root));
}

// A grid container reports the overflow of an item, as a flex container does
TEST_F(YogaTest_HadOverflowTests, grid_item_overflow_reaches_container) {
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(item, 100);
  YGNodeStyleSetHeight(item, 50);
  YGNodeInsertChild(root, item, 0);
  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(content, 100);
  YGNodeStyleSetHeight(content, 80);
  YGNodeInsertChild(item, content, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_TRUE(YGNodeLayoutGetHadOverflow(item));
  ASSERT_TRUE(YGNodeLayoutGetHadOverflow(root));
}

TEST(YogaTest, grid_sized_by_its_tracks_with_padding_has_no_overflow) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetPadding(root, YGEdgeAll, 40);
  YGNodeStyleSetGridTemplateColumnsCount(root, 3);
  for (size_t i = 0; i < 3; i++) {
    YGNodeStyleSetGridTemplateColumn(root, i, YGGridTrackTypePoints, 11.1111f);
  }
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 33.3333f);
  for (size_t i = 0; i < 3; i++) {
    YGNodeInsertChild(root, YGNodeNew(), i);
  }

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FALSE(YGNodeLayoutGetHadOverflow(root));

  YGNodeFreeRecursive(root);
}

// A grid of `columnCount` `minmax(1px, <width>)` columns, which share its
// width.
static bool gridOfSharedColumnsHadOverflow(float width, size_t columnCount) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetWidth(root, width);
  YGNodeStyleSetGridTemplateColumnsCount(root, columnCount);
  for (size_t i = 0; i < columnCount; i++) {
    YGNodeStyleSetGridTemplateColumnMinMax(
        root, i, YGGridTrackTypePoints, 1, YGGridTrackTypePoints, width);
    YGNodeInsertChild(root, YGNodeNew(), i);
  }
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  const bool hadOverflow = YGNodeLayoutGetHadOverflow(root);
  YGNodeFreeRecursive(root);
  return hadOverflow;
}

TEST(YogaTest, grid_filled_by_its_tracks_has_no_overflow) {
  for (float width :
       {33.3f, 100.0f, 101.0f, 1000.0f, 1234.5f, 4096.0f, 10000.0f, 30000.0f}) {
    for (size_t columnCount = 2; columnCount <= 12; columnCount++) {
      ASSERT_FALSE(gridOfSharedColumnsHadOverflow(width, columnCount))
          << columnCount << " columns in " << width;
    }
  }

  // Six columns of at least 1px do not fit
  ASSERT_TRUE(gridOfSharedColumnsHadOverflow(5.0f, 6));
}

TEST_F(YogaTest_HadOverflowTests, grid_stretched_auto_tracks_have_no_overflow) {
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetWidth(root, 110.0f);
  YGNodeStyleSetGridTemplateColumnsCount(root, 6);
  for (size_t i = 0; i < 6; ++i) {
    YGNodeStyleSetGridTemplateColumn(root, i, YGGridTrackTypeAuto, 0);
    YGNodeInsertChild(root, YGNodeNewWithConfig(config), i);
  }

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_FALSE(YGNodeLayoutGetHadOverflow(root));
}

TEST_F(YogaTest_HadOverflowTests, grid_bounded_aspect_ratio_has_no_overflow) {
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetWidth(root, 100.0f);

  YGNodeRef child = YGNodeNewWithConfig(config);
  YGNodeStyleSetMaxHeight(child, 20.0f);
  YGNodeStyleSetAspectRatio(child, 2.0f);
  YGNodeInsertChild(root, child, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_FALSE(YGNodeLayoutGetHadOverflow(root));
}
