/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "util/TestUtil.h"

TEST(YogaTest, dont_cache_computed_flex_basis_between_layouts) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeightPercent(root, 100);
  YGNodeStyleSetWidthPercent(root, 100);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasisPercent(root_child0, 100);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeCalculateLayout(root, 100, YGUndefined, YGDirectionLTR);
  YGNodeCalculateLayout(root, 100, 100, YGDirectionLTR);

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(root_child0));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// The second layout of each tree is answered from the root's cached layout
TEST(YogaTest, relayout_of_unchanged_tree_keeps_rounded_root_size) {
  for (const float pointScaleFactor : {1.0f, 2.0f}) {
    YGConfigRef config = YGConfigNew();
    YGConfigSetPointScaleFactor(config, pointScaleFactor);

    YGNodeRef root = YGNodeNewWithConfig(config);
    YGNodeStyleSetMargin(root, YGEdgeLeft, 0.4f);

    YGNodeRef root_child0 = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(root_child0, 80.4f);
    YGNodeStyleSetHeight(root_child0, 33.4f);
    YGNodeInsertChild(root, root_child0, 0);

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    const float width = YGNodeLayoutGetWidth(root);
    const float height = YGNodeLayoutGetHeight(root);
    const float left = YGNodeLayoutGetLeft(root);
    // A size on the pixel grid, unlike the child's 80.4 by 33.4
    ASSERT_FLOAT_EQ(pointScaleFactor == 1.0f ? 33.0f : 33.5f, height);

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    ASSERT_FLOAT_EQ(width, YGNodeLayoutGetWidth(root));
    ASSERT_FLOAT_EQ(height, YGNodeLayoutGetHeight(root));
    ASSERT_FLOAT_EQ(left, YGNodeLayoutGetLeft(root));
    ASSERT_FLOAT_EQ(height, YGNodeLayoutGetHeight(root_child0));

    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }
}

TEST(YogaTest, relayout_of_unchanged_tree_keeps_rounded_descendants) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetPointScaleFactor(config, 3.0f);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeRef child = YGNodeNewWithConfig(config);
  YGNodeSetNodeType(child, YGNodeTypeText);
  YGNodeStyleSetMargin(child, YGEdgeLeft, 1024.7f);
  YGNodeStyleSetWidth(child, 1024.3f);
  YGNodeStyleSetHeight(child, 20.0f);
  YGNodeInsertChild(root, child, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  const float left = YGNodeLayoutGetLeft(child);
  const float width = YGNodeLayoutGetWidth(child);
  ASSERT_FLOAT_EQ(3074.0f / 3.0f, left);
  ASSERT_FLOAT_EQ(3073.0f / 3.0f, width);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(left, YGNodeLayoutGetLeft(child));
  ASSERT_FLOAT_EQ(width, YGNodeLayoutGetWidth(child));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaTest, layout_of_unchanged_child_keeps_its_position_in_owner) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetPadding(root, YGEdgeLeft, 50.3f);
  YGNodeStyleSetPadding(root, YGEdgeTop, 20.4f);

  YGNodeRef root_child0 = YGNodeNew();
  YGNodeStyleSetWidth(root_child0, 40.4f);
  YGNodeStyleSetHeight(root_child0, 30.3f);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(root_child0));

  // Neither call has anything to lay out
  YGNodeCalculateLayout(root_child0, YGUndefined, YGUndefined, YGDirectionLTR);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(root_child0));

  YGNodeFreeRecursive(root);
}

TEST(YogaTest, recalculate_resolvedDimension_onchange) {
  YGNodeRef root = YGNodeNew();

  YGNodeRef root_child0 = YGNodeNew();
  YGNodeStyleSetMinHeight(root_child0, 10);
  YGNodeStyleSetMaxHeight(root_child0, 10);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetHeight(root_child0));

  YGNodeStyleSetMinHeight(root_child0, YGUndefined);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetHeight(root_child0));

  YGNodeFreeRecursive(root);
}

TEST(YogaTest, relayout_containing_block_size_changes) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetPositionType(root, YGPositionTypeAbsolute);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetPositionType(root_child0, YGPositionTypeRelative);
  YGNodeStyleSetMargin(root_child0, YGEdgeLeft, 4);
  YGNodeStyleSetMargin(root_child0, YGEdgeTop, 5);
  YGNodeStyleSetMargin(root_child0, YGEdgeRight, 9);
  YGNodeStyleSetMargin(root_child0, YGEdgeBottom, 1);
  YGNodeStyleSetPadding(root_child0, YGEdgeLeft, 2);
  YGNodeStyleSetPadding(root_child0, YGEdgeTop, 9);
  YGNodeStyleSetPadding(root_child0, YGEdgeRight, 11);
  YGNodeStyleSetPadding(root_child0, YGEdgeBottom, 13);
  YGNodeStyleSetBorder(root_child0, YGEdgeLeft, 5);
  YGNodeStyleSetBorder(root_child0, YGEdgeTop, 6);
  YGNodeStyleSetBorder(root_child0, YGEdgeRight, 7);
  YGNodeStyleSetBorder(root_child0, YGEdgeBottom, 8);
  YGNodeStyleSetWidth(root_child0, 500);
  YGNodeStyleSetHeight(root_child0, 500);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetPositionType(root_child0_child0, YGPositionTypeStatic);
  YGNodeStyleSetMargin(root_child0_child0, YGEdgeLeft, 8);
  YGNodeStyleSetMargin(root_child0_child0, YGEdgeTop, 6);
  YGNodeStyleSetMargin(root_child0_child0, YGEdgeRight, 3);
  YGNodeStyleSetMargin(root_child0_child0, YGEdgeBottom, 9);
  YGNodeStyleSetPadding(root_child0_child0, YGEdgeLeft, 1);
  YGNodeStyleSetPadding(root_child0_child0, YGEdgeTop, 7);
  YGNodeStyleSetPadding(root_child0_child0, YGEdgeRight, 9);
  YGNodeStyleSetPadding(root_child0_child0, YGEdgeBottom, 4);
  YGNodeStyleSetBorder(root_child0_child0, YGEdgeLeft, 8);
  YGNodeStyleSetBorder(root_child0_child0, YGEdgeTop, 10);
  YGNodeStyleSetBorder(root_child0_child0, YGEdgeRight, 2);
  YGNodeStyleSetBorder(root_child0_child0, YGEdgeBottom, 1);
  YGNodeStyleSetWidth(root_child0_child0, 200);
  YGNodeStyleSetHeight(root_child0_child0, 200);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeRef root_child0_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetPositionType(root_child0_child0_child0, YGPositionTypeAbsolute);
  YGNodeStyleSetPosition(root_child0_child0_child0, YGEdgeLeft, 2);
  YGNodeStyleSetPosition(root_child0_child0_child0, YGEdgeRight, 12);
  YGNodeStyleSetMargin(root_child0_child0_child0, YGEdgeLeft, 9);
  YGNodeStyleSetMargin(root_child0_child0_child0, YGEdgeTop, 12);
  YGNodeStyleSetMargin(root_child0_child0_child0, YGEdgeRight, 4);
  YGNodeStyleSetMargin(root_child0_child0_child0, YGEdgeBottom, 7);
  YGNodeStyleSetPadding(root_child0_child0_child0, YGEdgeLeft, 5);
  YGNodeStyleSetPadding(root_child0_child0_child0, YGEdgeTop, 3);
  YGNodeStyleSetPadding(root_child0_child0_child0, YGEdgeRight, 8);
  YGNodeStyleSetPadding(root_child0_child0_child0, YGEdgeBottom, 10);
  YGNodeStyleSetBorder(root_child0_child0_child0, YGEdgeLeft, 2);
  YGNodeStyleSetBorder(root_child0_child0_child0, YGEdgeTop, 1);
  YGNodeStyleSetBorder(root_child0_child0_child0, YGEdgeRight, 5);
  YGNodeStyleSetBorder(root_child0_child0_child0, YGEdgeBottom, 9);
  YGNodeStyleSetWidthPercent(root_child0_child0_child0, 41);
  YGNodeStyleSetHeightPercent(root_child0_child0_child0, 63);
  YGNodeInsertChild(root_child0_child0, root_child0_child0_child0, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(513, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(506, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(4, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(5, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetHeight(root_child0));

  ASSERT_FLOAT_EQ(15, YGNodeLayoutGetLeft(root_child0_child0));
  ASSERT_FLOAT_EQ(21, YGNodeLayoutGetTop(root_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetHeight(root_child0_child0));

  ASSERT_FLOAT_EQ(1, YGNodeLayoutGetLeft(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(29, YGNodeLayoutGetTop(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(306, YGNodeLayoutGetHeight(root_child0_child0_child0));

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionRTL);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(513, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(506, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(4, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(5, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetHeight(root_child0));

  ASSERT_FLOAT_EQ(279, YGNodeLayoutGetLeft(root_child0_child0));
  ASSERT_FLOAT_EQ(21, YGNodeLayoutGetTop(root_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetHeight(root_child0_child0));

  ASSERT_FLOAT_EQ(-2, YGNodeLayoutGetLeft(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(29, YGNodeLayoutGetTop(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(306, YGNodeLayoutGetHeight(root_child0_child0_child0));

  // Relayout starts here
  YGNodeStyleSetWidth(root_child0, 456);
  YGNodeStyleSetHeight(root_child0, 432);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(469, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(438, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(4, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(5, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(456, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(432, YGNodeLayoutGetHeight(root_child0));

  ASSERT_FLOAT_EQ(15, YGNodeLayoutGetLeft(root_child0_child0));
  ASSERT_FLOAT_EQ(21, YGNodeLayoutGetTop(root_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetHeight(root_child0_child0));

  ASSERT_FLOAT_EQ(1, YGNodeLayoutGetLeft(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(29, YGNodeLayoutGetTop(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(182, YGNodeLayoutGetWidth(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(263, YGNodeLayoutGetHeight(root_child0_child0_child0));

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionRTL);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(469, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(438, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(4, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(5, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(456, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(432, YGNodeLayoutGetHeight(root_child0));

  ASSERT_FLOAT_EQ(235, YGNodeLayoutGetLeft(root_child0_child0));
  ASSERT_FLOAT_EQ(21, YGNodeLayoutGetTop(root_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root_child0_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetHeight(root_child0_child0));

  ASSERT_FLOAT_EQ(16, YGNodeLayoutGetLeft(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(29, YGNodeLayoutGetTop(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(182, YGNodeLayoutGetWidth(root_child0_child0_child0));
  ASSERT_FLOAT_EQ(263, YGNodeLayoutGetHeight(root_child0_child0_child0));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, has_new_layout_flag_set_static) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);

  YGNodeRef root_child0 = YGNodeNew();
  YGNodeStyleSetPositionType(root_child0, YGPositionTypeStatic);
  YGNodeStyleSetWidth(root_child0, 10);
  YGNodeStyleSetHeight(root_child0, 10);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child1 = YGNodeNew();
  YGNodeStyleSetPositionType(root_child0_child1, YGPositionTypeAbsolute);
  YGNodeStyleSetWidth(root_child0_child1, 5);
  YGNodeStyleSetHeight(root_child0_child1, 5);
  YGNodeInsertChild(root_child0, root_child0_child1, 0);

  YGNodeRef root_child0_child0 = YGNodeNew();
  YGNodeStyleSetPositionType(root_child0_child0, YGPositionTypeStatic);
  YGNodeStyleSetWidth(root_child0_child0, 5);
  YGNodeStyleSetHeight(root_child0_child0, 5);
  YGNodeInsertChild(root_child0, root_child0_child0, 1);

  YGNodeRef root_child0_child0_child0 = YGNodeNew();
  YGNodeStyleSetPositionType(root_child0_child0_child0, YGPositionTypeAbsolute);
  YGNodeStyleSetWidthPercent(root_child0_child0_child0, 1);
  YGNodeStyleSetHeight(root_child0_child0_child0, 1);
  YGNodeInsertChild(root_child0_child0, root_child0_child0_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  YGNodeSetHasNewLayout(root, false);
  YGNodeSetHasNewLayout(root_child0, false);
  YGNodeSetHasNewLayout(root_child0_child0, false);
  YGNodeSetHasNewLayout(root_child0_child0_child0, false);

  YGNodeStyleSetWidth(root, 110);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_TRUE(YGNodeGetHasNewLayout(root));
  ASSERT_TRUE(YGNodeGetHasNewLayout(root_child0));
  ASSERT_TRUE(YGNodeGetHasNewLayout(root_child0_child0));
  ASSERT_TRUE(YGNodeGetHasNewLayout(root_child0_child0_child0));

  YGNodeFreeRecursive(root);
}

TEST(YogaTest, percent_padding_follows_owner_size_on_relayout) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 50);
  YGNodeStyleSetPaddingPercent(root_child0, YGEdgeLeft, 50);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetPadding(root_child0, YGEdgeLeft));

  YGNodeStyleSetWidth(root, 60);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetPadding(root_child0, YGEdgeLeft));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, percent_min_width_follows_owner_size_on_relayout) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 50);
  YGNodeStyleSetMinWidthPercent(root_child0, 100);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(root_child0_child0, 10);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child0_child0));

  YGNodeStyleSetWidth(root, 200);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root_child0_child0));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, percent_min_height_follows_owner_size_on_relayout) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetHeight(root, 100);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(root_child0, 50);
  YGNodeStyleSetMinHeightPercent(root_child0, 100);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(root_child0));

  YGNodeStyleSetHeight(root, 200);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetHeight(root_child0));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, percent_min_height_follows_owner_height_becoming_definite) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(
      config,
      YGConfigGetErrata(config) & ~YGErrataPercentHeightAgainstIndefiniteOwner);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetHeight(root, 300);

  YGNodeRef row = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(row, YGAlignFlexStart);
  YGNodeInsertChild(root, row, 0);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(item, 50);
  YGNodeStyleSetMinHeightPercent(item, 100);
  YGNodeInsertChild(row, item, 0);

  YGNodeRef tallItem = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(tallItem, 120);
  YGNodeInsertChild(row, tallItem, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(120, YGNodeLayoutGetHeight(row));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(item));

  // The row keeps its height, so `item` is offered the same size as before.
  YGNodeStyleSetHeight(row, 120);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(120, YGNodeLayoutGetHeight(item));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, percent_height_follows_owner_main_size_becoming_indefinite) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(
      config,
      YGConfigGetErrata(config) & ~YGErrataPercentHeightAgainstIndefiniteOwner);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetHeight(root, 300);

  YGNodeRef column = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(column, 100);
  YGNodeStyleSetHeight(column, 100);
  YGNodeInsertChild(root, column, 0);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeInsertChild(column, item, 0);

  YGNodeRef half = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeightPercent(half, 50);
  YGNodeInsertChild(item, half, 0);

  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(content, 100);
  YGNodeInsertChild(half, content, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(item));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(half));

  // `item` is laid out at the same size, but that size is no longer definite.
  YGNodeStyleSetHeightAuto(column);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(item));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(half));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, owner_height_becoming_definite_keeps_cached_layout_by_default) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(content, 100);
  YGNodeInsertChild(item, content, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  YGNodeSetHasNewLayout(content, false);

  // With `PercentHeightAgainstIndefiniteOwner`, the root's height becoming
  // definite changes nothing for `item`, so its cached layout is used.
  YGNodeCalculateLayout(root, YGUndefined, 300, YGDirectionLTR);
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetHeight(root));
  ASSERT_FALSE(YGNodeGetHasNewLayout(content));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, percent_height_follows_owner_flex_direction) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(
      config,
      YGConfigGetErrata(config) & ~YGErrataPercentHeightAgainstIndefiniteOwner);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 300);

  YGNodeRef owner = YGNodeNewWithConfig(config);
  YGNodeInsertChild(root, owner, 0);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(item, 50);
  YGNodeInsertChild(owner, item, 0);

  YGNodeRef half = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeightPercent(half, 50);
  YGNodeInsertChild(item, half, 0);

  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(content, 100);
  YGNodeInsertChild(half, content, 0);

  // In a column of indefinite height, the height of `item` is its content's.
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(item));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(half));

  // In a row, `item` is stretched to the same height, which is definite.
  YGNodeStyleSetFlexDirection(owner, YGFlexDirectionRow);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(item));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(half));

  YGNodeStyleSetFlexDirection(owner, YGFlexDirectionColumn);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(half));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, flex_basis_follows_container_width_in_relayout) {
  // Without the erratum, a container laid out again at another width resolves
  // its items' percentage flex bases and percentage paddings against it, as a
  // browser does. With all errata, it reuses the bases it stored.
  for (const auto errata : {YGErrataNone, YGErrataAll}) {
    SCOPED_TRACE(errata == YGErrataNone ? "no errata" : "all errata");
    const bool refreshes = errata == YGErrataNone;
    const auto config = YGConfigNew();
    YGConfigSetErrata(config, errata);

    // A row laid out at the width it is given, beside a column holding a row
    // that stretches to the column's width
    const auto row = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    const auto item = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasisPercent(item, 50);
    YGNodeStyleSetHeight(item, 10);
    YGNodeInsertChild(row, item, 0);
    const auto padded = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasis(padded, 20);
    YGNodeStyleSetBoxSizing(padded, YGBoxSizingContentBox);
    YGNodeStyleSetPaddingPercent(padded, YGEdgeLeft, 10);
    YGNodeStyleSetHeight(padded, 10);
    YGNodeInsertChild(row, padded, 1);

    const auto column = YGNodeNewWithConfig(config);
    const auto nestedRow = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(nestedRow, YGFlexDirectionRow);
    YGNodeInsertChild(column, nestedRow, 0);
    const auto nestedItem = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasisPercent(nestedItem, 50);
    YGNodeStyleSetHeight(nestedItem, 10);
    YGNodeInsertChild(nestedRow, nestedItem, 0);

    YGNodeCalculateLayout(row, 200, YGUndefined, YGDirectionLTR);
    YGNodeCalculateLayout(column, 200, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(100, YGNodeLayoutGetWidth(item));
    EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(padded));
    EXPECT_FLOAT_EQ(100, YGNodeLayoutGetWidth(nestedItem));

    YGNodeCalculateLayout(row, 100, YGUndefined, YGDirectionLTR);
    YGNodeCalculateLayout(column, 100, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(refreshes ? 50 : 100, YGNodeLayoutGetWidth(item));
    EXPECT_FLOAT_EQ(refreshes ? 30 : 40, YGNodeLayoutGetWidth(padded));
    EXPECT_FLOAT_EQ(100, YGNodeLayoutGetWidth(nestedRow));
    EXPECT_FLOAT_EQ(refreshes ? 50 : 100, YGNodeLayoutGetWidth(nestedItem));

    YGNodeFreeRecursive(row);
    YGNodeFreeRecursive(column);
    YGConfigFree(config);
  }
}

static facebook::yoga::test::ScopedEventSubscription recordLayoutTypes(
    YGNodeConstRef root,
    std::vector<facebook::yoga::LayoutType>& layoutTypes) {
  using facebook::yoga::Event;
  return facebook::yoga::test::ScopedEventSubscription{
      [root, &layoutTypes](
          YGNodeConstRef node, Event::Type type, Event::Data data) {
        if (node == root && type == Event::NodeLayout) {
          layoutTypes.push_back(data.get<Event::NodeLayout>().layoutType);
        }
      }};
}

TEST(YogaTest, content_sized_root_shares_cached_layout_with_ordinary_layout) {
  const auto config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataNone);

  const auto root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  const auto item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasisPercent(item, 50);
  YGNodeStyleSetPositionPercent(item, YGEdgeLeft, 10);
  YGNodeInsertChild(root, item, 0);
  const auto content = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(content, 40);
  YGNodeStyleSetHeight(content, 10);
  YGNodeInsertChild(item, content, 0);
  const auto sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(sibling, 100);
  YGNodeStyleSetHeight(sibling, 20);
  YGNodeInsertChild(root, sibling, 1);

  using facebook::yoga::LayoutType;
  std::vector<LayoutType> layoutTypes;
  const auto expectLayout = [&](float width, std::vector<LayoutType> expected) {
    layoutTypes.clear();
    {
      const auto subscription = recordLayoutTypes(root, layoutTypes);
      YGNodeCalculateLayout(root, width, YGUndefined, YGDirectionLTR);
    }
    EXPECT_EQ(expected, layoutTypes);
    EXPECT_FLOAT_EQ(width == 200 ? 100 : 70, YGNodeLayoutGetWidth(item));
    EXPECT_FLOAT_EQ(width == 200 ? 20 : 14, YGNodeLayoutGetLeft(item));
    EXPECT_FLOAT_EQ(width == 200 ? 100 : 70, YGNodeLayoutGetLeft(sibling));
  };

  // The root is measured at 140px and laid out at that width. An ordinary
  // layout at 140px resolves the bases as that layout does, so each reuses the
  // other's cached layout.
  expectLayout(YGUndefined, {LayoutType::kMeasure, LayoutType::kLayout});
  expectLayout(140, {LayoutType::kCachedLayout});
  expectLayout(200, {LayoutType::kLayout});
  expectLayout(140, {LayoutType::kLayout});
  expectLayout(
      YGUndefined, {LayoutType::kCachedMeasure, LayoutType::kCachedLayout});

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaTest, content_sized_root_reuses_measurement_as_flex_item) {
  const auto config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataNone);

  const auto root = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(root, 200);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  const auto item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(item, 20);
  YGNodeStyleSetBoxSizing(item, YGBoxSizingContentBox);
  YGNodeStyleSetPaddingPercent(item, YGEdgeTop, 50);
  // Transfer the item's height to its width, so that a basis resolved against
  // another width would change the root's width
  YGNodeStyleSetAspectRatio(item, 2);
  YGNodeInsertChild(root, item, 0);
  const auto sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(sibling, 100);
  YGNodeStyleSetHeight(sibling, 20);
  YGNodeInsertChild(root, sibling, 1);

  YGNodeCalculateLayout(root, 200, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(120, YGNodeLayoutGetHeight(item));

  // As an item of a row sized by its content, the root is measured with no
  // width, where the percentage padding counts as zero, and the 20px basis is
  // 40px wide through the aspect ratio
  const auto owner = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(owner, YGFlexDirectionRow);
  YGNodeInsertChild(owner, root, 0);
  YGNodeCalculateLayout(owner, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
  EXPECT_FLOAT_EQ(70, YGNodeLayoutGetHeight(item));

  // Laid out as a root sized by its content, it reuses that measurement and
  // layout, which a browser's layout of it equals. Removing the root from its
  // owner would reset its cache.
  using facebook::yoga::LayoutType;
  std::vector<LayoutType> layoutTypes;
  {
    const auto subscription = recordLayoutTypes(root, layoutTypes);
    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  }
  EXPECT_EQ(
      (std::vector{LayoutType::kCachedMeasure, LayoutType::kCachedLayout}),
      layoutTypes);
  EXPECT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
  EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(item));
  EXPECT_FLOAT_EQ(70, YGNodeLayoutGetHeight(item));
  EXPECT_FLOAT_EQ(70, YGNodeLayoutGetTop(sibling));

  YGNodeFreeRecursive(owner);
  YGConfigFree(config);
}

// Records the measure calls of an item and, through a subscription, the
// layout events of its root, in the order they happen
static std::vector<std::string>* layoutTrace = nullptr;
// Runs once, from the next measure call
static std::function<void()> onNextMeasure;

// Reports a 40 x 10 intrinsic size, and a square at an exact width
static YGSize measureSquareAtExactWidth(
    YGNodeConstRef /*node*/,
    float width,
    YGMeasureMode widthMode,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  std::ostringstream entry;
  entry << "measure";
  if (widthMode == YGMeasureModeExactly) {
    entry << " exactly " << width;
  }
  layoutTrace->push_back(entry.str());
  if (onNextMeasure) {
    std::exchange(onNextMeasure, nullptr)();
  }
  return widthMode == YGMeasureModeExactly ? YGSize{width, width}
                                           : YGSize{40, 10};
}

TEST(YogaTest, content_sized_root_refreshes_basis_of_item_with_other_config) {
  // The container's config decides: the item's config has the erratum and no
  // WebFlexBasis
  const auto rootConfig = YGConfigNew();
  YGConfigSetErrata(rootConfig, YGErrataNone);
  YGConfigSetExperimentalFeatureEnabled(
      rootConfig, YGExperimentalFeatureWebFlexBasis, true);
  const auto itemConfig = YGConfigNew();

  const auto root = YGNodeNewWithConfig(rootConfig);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  const auto item = YGNodeNewWithConfig(itemConfig);
  YGNodeStyleSetFlexBasisPercent(item, 50);
  YGNodeStyleSetPositionPercent(item, YGEdgeLeft, 10);
  YGNodeStyleSetPaddingPercent(item, YGEdgeLeft, 10);
  YGNodeSetMeasureFunc(item, measureSquareAtExactWidth);
  YGNodeInsertChild(root, item, 0);
  // Make the measurement lay the row out again at the width its items'
  // contributions give it
  const auto sibling = YGNodeNewWithConfig(rootConfig);
  YGNodeStyleSetWidth(sibling, 100);
  YGNodeStyleSetHeight(sibling, 10);
  YGNodeStyleSetFlexBasis(sibling, 20);
  YGNodeStyleSetFlexGrow(sibling, 1);
  YGNodeInsertChild(root, sibling, 1);

  std::vector<std::string> trace;
  layoutTrace = &trace;
  using facebook::yoga::Event;
  using facebook::yoga::LayoutType;
  const auto layOut = [&] {
    trace.clear();
    const facebook::yoga::test::ScopedEventSubscription subscription{
        [&](YGNodeConstRef node, Event::Type type, Event::Data data) {
          if (node == root && type == Event::NodeLayout) {
            const auto layoutType = data.get<Event::NodeLayout>().layoutType;
            trace.push_back(
                layoutType == LayoutType::kLayout ? "root layout"
                                                  : "root measure");
          }
        }};
    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  };

  // The measurement lays the row out again at 140px, where the item's basis
  // is 70px, 56px wide inside its padding, and the layout at 140px reuses that
  layOut();
  const std::vector<std::string> expected{
      "measure", "measure exactly 56", "root measure", "root layout"};
  EXPECT_EQ(expected, trace);
  EXPECT_FLOAT_EQ(140, YGNodeLayoutGetWidth(root));
  EXPECT_FLOAT_EQ(70, YGNodeLayoutGetWidth(item));
  EXPECT_FLOAT_EQ(56, YGNodeLayoutGetHeight(item));
  EXPECT_FLOAT_EQ(14, YGNodeLayoutGetLeft(item));
  EXPECT_FLOAT_EQ(70, YGNodeLayoutGetLeft(sibling));

  // Measure the item again as the first layout did once it changes
  YGNodeMarkDirty(item);
  layOut();
  EXPECT_EQ(expected, trace);

  layoutTrace = nullptr;
  YGNodeFreeRecursive(root);
  YGConfigFree(rootConfig);
  YGConfigFree(itemConfig);
}

TEST(YogaTest, content_sized_root_clone_resolves_basis_against_its_width) {
  // A clone copies the item's stored basis, taken while the root is measured
  // or after its layout. Laid out 200px wide, it resolves the 50% basis
  // against that width.
  for (const bool cloneWhileMeasuring : {false, true}) {
    SCOPED_TRACE(
        cloneWhileMeasuring ? "cloned while measuring" : "cloned after");
    const auto config = YGConfigNew();
    YGConfigSetErrata(config, YGErrataNone);
    const auto root = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
    YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
    const auto item = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasisPercent(item, 50);
    YGNodeStyleSetPositionPercent(item, YGEdgeLeft, 10);
    YGNodeSetMeasureFunc(item, measureSquareAtExactWidth);
    YGNodeInsertChild(root, item, 0);
    const auto sibling = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(sibling, 100);
    YGNodeStyleSetHeight(sibling, 10);
    YGNodeInsertChild(root, sibling, 1);

    std::vector<std::string> trace;
    layoutTrace = &trace;
    YGNodeRef clone = nullptr;
    if (cloneWhileMeasuring) {
      onNextMeasure = [&] { clone = YGNodeClone(root); };
    }
    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    if (!cloneWhileMeasuring) {
      clone = YGNodeClone(root);
    }
    ASSERT_NE(nullptr, clone);
    EXPECT_FLOAT_EQ(140, YGNodeLayoutGetWidth(root));
    EXPECT_FLOAT_EQ(70, YGNodeLayoutGetWidth(item));

    trace.clear();
    const auto owner = YGNodeNewWithConfig(config);
    YGNodeInsertChild(owner, clone, 0);
    YGNodeCalculateLayout(owner, 200, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(200, YGNodeLayoutGetWidth(clone));
    EXPECT_FLOAT_EQ(100, YGNodeLayoutGetWidth(YGNodeGetChild(clone, 0)));
    EXPECT_FLOAT_EQ(100, YGNodeLayoutGetLeft(YGNodeGetChild(clone, 1)));
    EXPECT_EQ(std::vector<std::string>{"measure exactly 100"}, trace);
    // The clone's layout leaves the children the original still shares as
    // they were
    EXPECT_FLOAT_EQ(70, YGNodeLayoutGetWidth(item));
    EXPECT_FLOAT_EQ(70, YGNodeLayoutGetLeft(sibling));

    layoutTrace = nullptr;
    YGNodeFreeRecursive(owner);
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }
}

TEST(
    YogaTest,
    content_sized_root_keeps_point_basis_from_measurement_as_on_main) {
  // A length basis with no percentage is stored as before: measured with no
  // width, the row stores the item's 10px content as its basis and keeps it
  // in the layout at the measured width. Chrome uses the 50px basis, as Yoga
  // does with WebFlexBasis.
  const auto config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataNone);
  const auto root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  const auto item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(item, 50);
  YGNodeInsertChild(root, item, 0);
  const auto content = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(content, 10);
  YGNodeStyleSetHeight(content, 10);
  YGNodeInsertChild(item, content, 0);
  const auto sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidthPercent(sibling, 20);
  YGNodeInsertChild(root, sibling, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(10, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}
