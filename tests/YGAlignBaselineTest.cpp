/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>
#include <yoga/algorithm/Baseline.h>
#include <yoga/node/Node.h>

static float _baselineFunc(
    YGNodeConstRef /*node*/,
    const float /*width*/,
    const float height) {
  return height / 2;
}

static YGSize _measure1(
    YGNodeConstRef /*node*/,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  return YGSize{42, 50};
}

static YGSize _measure2(
    YGNodeConstRef /*node*/,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  return YGSize{279, 126};
}

static YGNodeRef createYGNode(
    YGConfigRef config,
    YGFlexDirection direction,
    int width,
    int height,
    bool alignBaseline) {
  YGNodeRef node = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(node, direction);
  if (alignBaseline) {
    YGNodeStyleSetAlignItems(node, YGAlignBaseline);
  }
  YGNodeStyleSetWidth(node, (float)width);
  YGNodeStyleSetHeight(node, (float)height);
  return node;
}

// Test case for bug in T32999822
TEST(YogaTest, align_baseline_parent_ht_not_specified) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignContent(root, YGAlignStretch);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetWidth(root, 340);
  YGNodeStyleSetMaxHeight(root, 170);
  YGNodeStyleSetMinHeight(root, 0);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(root_child0, 0);
  YGNodeStyleSetFlexShrink(root_child0, 1);
  YGNodeSetMeasureFunc(root_child0, _measure1);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(root_child1, 0);
  YGNodeStyleSetFlexShrink(root_child1, 1);
  YGNodeSetMeasureFunc(root_child1, _measure2);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(340, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(126, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(42, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root_child0));
  ASSERT_FLOAT_EQ(76, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(42, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(279, YGNodeLayoutGetWidth(root_child1));
  ASSERT_FLOAT_EQ(126, YGNodeLayoutGetHeight(root_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, align_baseline_with_no_parent_ht) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetWidth(root, 150);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 50);
  YGNodeStyleSetHeight(root_child0, 50);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child1, 50);
  YGNodeStyleSetHeight(root_child1, 40);
  YGNodeSetBaselineFunc(root_child1, _baselineFunc);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(150, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(70, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root_child0));

  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child1));
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetHeight(root_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, align_baseline_with_no_baseline_func_and_no_parent_ht) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetWidth(root, 150);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 50);
  YGNodeStyleSetHeight(root_child0, 80);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child1, 50);
  YGNodeStyleSetHeight(root_child1, 50);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(150, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(80, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(80, YGNodeLayoutGetHeight(root_child0));

  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child1));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, align_baseline_parent_using_child_in_column_as_reference) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 800, false);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 300, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_with_padding_in_column_as_reference) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 800, false);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 300, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeStyleSetPadding(root_child1_child1, YGEdgeLeft, 100);
  YGNodeStyleSetPadding(root_child1_child1, YGEdgeRight, 100);
  YGNodeStyleSetPadding(root_child1_child1, YGEdgeTop, 100);
  YGNodeStyleSetPadding(root_child1_child1, YGEdgeBottom, 100);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_with_padding_using_child_in_column_as_reference) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 800, false);
  YGNodeStyleSetPadding(root_child1, YGEdgeLeft, 100);
  YGNodeStyleSetPadding(root_child1, YGEdgeRight, 100);
  YGNodeStyleSetPadding(root_child1, YGEdgeTop, 100);
  YGNodeStyleSetPadding(root_child1, YGEdgeBottom, 100);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 300, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(400, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_with_margin_using_child_in_column_as_reference) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 800, false);
  YGNodeStyleSetMargin(root_child1, YGEdgeLeft, 100);
  YGNodeStyleSetMargin(root_child1, YGEdgeRight, 100);
  YGNodeStyleSetMargin(root_child1, YGEdgeTop, 100);
  YGNodeStyleSetMargin(root_child1, YGEdgeBottom, 100);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 300, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(600, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_with_margin_in_column_as_reference) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 800, false);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 300, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeStyleSetMargin(root_child1_child1, YGEdgeLeft, 100);
  YGNodeStyleSetMargin(root_child1_child1, YGEdgeRight, 100);
  YGNodeStyleSetMargin(root_child1_child1, YGEdgeTop, 100);
  YGNodeStyleSetMargin(root_child1_child1, YGEdgeBottom, 100);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(400, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, align_baseline_parent_using_child_in_row_as_reference) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionRow, 500, 800, true);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 500, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_with_padding_in_row_as_reference) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionRow, 500, 800, true);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 500, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeStyleSetPadding(root_child1_child1, YGEdgeLeft, 100);
  YGNodeStyleSetPadding(root_child1_child1, YGEdgeRight, 100);
  YGNodeStyleSetPadding(root_child1_child1, YGEdgeTop, 100);
  YGNodeStyleSetPadding(root_child1_child1, YGEdgeBottom, 100);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_with_margin_in_row_as_reference) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionRow, 500, 800, true);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 500, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeStyleSetMargin(root_child1_child1, YGEdgeLeft, 100);
  YGNodeStyleSetMargin(root_child1_child1, YGEdgeRight, 100);
  YGNodeStyleSetMargin(root_child1_child1, YGEdgeTop, 100);
  YGNodeStyleSetMargin(root_child1_child1, YGEdgeBottom, 100);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(600, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_in_column_as_reference_with_no_baseline_func) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 800, false);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 300, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_in_row_as_reference_with_no_baseline_func) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 1000, 1000, true);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 =
      createYGNode(config, YGFlexDirectionRow, 500, 800, true);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 500, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_in_column_as_reference_with_height_not_specified) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetWidth(root, 1000);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child1, YGFlexDirectionColumn);
  YGNodeStyleSetWidth(root_child1, 500);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 300, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(800, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(700, YGNodeLayoutGetHeight(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_in_row_as_reference_with_height_not_specified) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetWidth(root, 1000);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child1, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root_child1, 500);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 500, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetBaselineFunc(root_child1_child1, _baselineFunc);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(900, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(400, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetHeight(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_in_column_as_reference_with_no_baseline_func_and_height_not_specified) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetWidth(root, 1000);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child1, YGFlexDirectionColumn);
  YGNodeStyleSetWidth(root_child1, 500);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 300, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(700, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(700, YGNodeLayoutGetHeight(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(
    YogaTest,
    align_baseline_parent_using_child_in_row_as_reference_with_no_baseline_func_and_height_not_specified) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetWidth(root, 1000);

  YGNodeRef root_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 600, false);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child1, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root_child1, 500);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 =
      createYGNode(config, YGFlexDirectionColumn, 500, 500, false);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeRef root_child1_child1 =
      createYGNode(config, YGFlexDirectionColumn, 500, 400, false);
  YGNodeSetIsReferenceBaseline(root_child1_child1, true);
  YGNodeInsertChild(root_child1, root_child1_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(700, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetHeight(root_child1));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child0));

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetLeft(root_child1_child1));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child1_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// Only flex items are assigned to a flex line, so a child that stops being one
// keeps the line index of an earlier layout. Lays out a wrapping container
// whose second child is on the second line, then leaves its third child as the
// only flex item, after the second, and returns the `top` of a sibling aligned
// to the container's baseline.
static float topOfSiblingAfterSecondChildLeavesFlow(
    void (*removeFromFlow)(YGNodeRef)) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = createYGNode(config, YGFlexDirectionRow, 100, 100, true);

  YGNodeRef container =
      createYGNode(config, YGFlexDirectionRow, 50, 100, false);
  YGNodeStyleSetFlexWrap(container, YGWrapWrap);
  YGNodeStyleSetAlignContent(container, YGAlignFlexStart);
  YGNodeInsertChild(root, container, 0);

  YGNodeRef first = createYGNode(config, YGFlexDirectionColumn, 50, 10, false);
  YGNodeInsertChild(container, first, 0);
  YGNodeRef second = createYGNode(config, YGFlexDirectionColumn, 50, 10, false);
  YGNodeInsertChild(container, second, 1);
  YGNodeRef third = createYGNode(config, YGFlexDirectionColumn, 50, 40, false);
  YGNodeInsertChild(container, third, 2);

  YGNodeRef sibling =
      createYGNode(config, YGFlexDirectionColumn, 50, 10, false);
  YGNodeInsertChild(root, sibling, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(10, YGNodeLayoutGetTop(second));

  YGNodeRemoveChild(container, first);
  YGNodeFree(first);
  removeFromFlow(second);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  const float top = YGNodeLayoutGetTop(sibling);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
  return top;
}

// The container's baseline is the bottom of its third child, 40, and the
// sibling is 10 high.
TEST(YogaTest, align_baseline_ignores_stale_line_index_of_display_none) {
  ASSERT_FLOAT_EQ(
      30, topOfSiblingAfterSecondChildLeavesFlow([](YGNodeRef node) {
        YGNodeStyleSetDisplay(node, YGDisplayNone);
      }));
}

TEST(YogaTest, align_baseline_ignores_stale_line_index_of_absolute) {
  ASSERT_FLOAT_EQ(
      30, topOfSiblingAfterSecondChildLeavesFlow([](YGNodeRef node) {
        YGNodeStyleSetPositionType(node, YGPositionTypeAbsolute);
      }));
}

// Widening the root measures the clean column again, and the baseline row in
// it, at the new available width. The column's cached layout then still holds,
// so the row gets no layout pass, and its item must keep the layout it has: a
// layout from the measurement would set hasNewLayout on the item under a row
// that gets none, and resolve the item's padding against the wrong width.
// Nothing would lay the item out again.
TEST(YogaTest, measuring_clean_baseline_row_keeps_layout_of_its_items) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 200);

  YGNodeRef column = YGNodeNew();
  YGNodeInsertChild(root, column, 0);

  YGNodeRef row = YGNodeNew();
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(row, YGAlignBaseline);
  YGNodeInsertChild(column, row, 0);

  YGNodeRef item = YGNodeNew();
  YGNodeStyleSetWidth(item, 50);
  YGNodeStyleSetHeight(item, 50);
  YGNodeStyleSetPaddingPercent(item, YGEdgeTop, 10);
  YGNodeInsertChild(row, item, 0);

  YGNodeRef content = YGNodeNew();
  YGNodeStyleSetHeight(content, 10);
  YGNodeInsertChild(item, content, 0);

  YGNodeRef sibling = YGNodeNew();
  YGNodeStyleSetWidth(sibling, 50);
  YGNodeStyleSetHeight(sibling, 50);
  YGNodeInsertChild(row, sibling, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(80, YGNodeLayoutGetHeight(row));
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetTop(content));

  YGNodeSetHasNewLayout(row, false);
  YGNodeSetHasNewLayout(item, false);
  YGNodeStyleSetWidth(root, 400);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FALSE(YGNodeGetHasNewLayout(row));
  ASSERT_FALSE(YGNodeGetHasNewLayout(item));
  ASSERT_FLOAT_EQ(80, YGNodeLayoutGetHeight(row));
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetTop(content));

  YGNodeFreeRecursive(root);
}

TEST(YogaTest, grid_align_baseline_with_margin) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetPositionType(root, YGPositionTypeAbsolute);
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetGridTemplateColumnsCount(root, 3);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 100);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypePoints, 100);
  YGNodeStyleSetGridTemplateColumn(root, 2, YGGridTrackTypePoints, 100);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetMargin(root_child0, YGEdgeTop, 10);
  YGNodeStyleSetWidth(root_child0, 100);
  YGNodeStyleSetHeight(root_child0, 50);
  YGNodeSetBaselineFunc(root_child0, _baselineFunc);
  YGNodeInsertChild(root, root_child0, 0);
  // child0 marginTop (10) + baseline (25) = 35

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child1, 100);
  YGNodeStyleSetHeight(root_child1, 30);
  YGNodeSetBaselineFunc(root_child1, _baselineFunc);
  YGNodeInsertChild(root, root_child1, 1);
  // child1 baseline (15)
  // child1 baselineShim = 35 - 15 = 20

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(60, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root_child0));

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child1));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(root_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, grid_align_baseline_with_padding) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetPositionType(root, YGPositionTypeAbsolute);
  YGNodeStyleSetPadding(root, YGEdgeTop, 20);
  YGNodeStyleSetPadding(root, YGEdgeBottom, 20);
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 100);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypePoints, 100);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 100);
  YGNodeStyleSetHeight(root_child0, 60);
  YGNodeSetBaselineFunc(root_child0, _baselineFunc);
  YGNodeInsertChild(root, root_child0, 0);
  // child0 baseline (30)

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child1, 100);
  YGNodeStyleSetHeight(root_child1, 40);
  YGNodeSetBaselineFunc(root_child1, _baselineFunc);
  YGNodeInsertChild(root, root_child1, 1);
  // child1 baseline (20)
  // child1 baselineShim = 30 - 20 = 10

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  // container padding (20) + child0 baselineShim (0) = 20
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(60, YGNodeLayoutGetHeight(root_child0));

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetLeft(root_child1));
  // container padding (20) + child1 baselineShim (10) = 30
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child1));
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetHeight(root_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, grid_align_baseline_nested_child) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetPositionType(root, YGPositionTypeAbsolute);
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 100);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypePoints, 100);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetMargin(root_child0, YGEdgeTop, 10);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0_child0, 80);
  YGNodeStyleSetHeight(root_child0_child0, 60);
  YGNodeSetBaselineFunc(root_child0_child0, _baselineFunc);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);
  // child0 baseline (30) + marginTop (10) = 40

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child1, 100);
  YGNodeStyleSetHeight(root_child1, 20);
  YGNodeSetBaselineFunc(root_child1, _baselineFunc);
  YGNodeInsertChild(root, root_child1, 1);
  // child1 baseline (10)
  // child1 baselineShim = 40 - 10 = 30

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(70, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(60, YGNodeLayoutGetHeight(root_child0));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0_child0));
  ASSERT_FLOAT_EQ(80, YGNodeLayoutGetWidth(root_child0_child0));
  ASSERT_FLOAT_EQ(60, YGNodeLayoutGetHeight(root_child0_child0));

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetLeft(root_child1));
  // baselineShim (30)
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child1));
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetHeight(root_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// The baseline of an item is taken at the width its column gives it
TEST(YogaTest, grid_align_baseline_of_item_that_wraps_in_its_column) {
  // Text that wraps to three lines of 10 when it is 50 wide or narrower
  const YGMeasureFunc measureWrappingText = [](YGNodeConstRef /*node*/,
                                               float width,
                                               YGMeasureMode widthMode,
                                               float /*height*/,
                                               YGMeasureMode /*heightMode*/) {
    return widthMode != YGMeasureModeUndefined && width <= 50
        ? YGSize{.width = 50, .height = 30}
        : YGSize{.width = 150, .height = 10};
  };
  const YGBaselineFunc baselineAtBottom = [](YGNodeConstRef /*node*/,
                                             float /*width*/,
                                             float height) { return height; };

  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 50);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypePoints, 50);

  YGNodeRef text = YGNodeNew();
  YGNodeSetMeasureFunc(text, measureWrappingText);
  YGNodeSetBaselineFunc(text, baselineAtBottom);
  YGNodeInsertChild(root, text, 0);

  YGNodeRef box = YGNodeNew();
  YGNodeStyleSetHeight(box, 20);
  YGNodeInsertChild(root, box, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // The text is 30 tall with its baseline at its bottom; the box's is at 20
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(text));
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetTop(box));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(root));

  YGNodeFreeRecursive(root);
}

namespace facebook::yoga {
namespace {

void setMeasuredSize(Node& node, float width, float height) {
  node.setLayoutMeasuredDimension(width, Dimension::Width);
  node.setLayoutMeasuredDimension(height, Dimension::Height);
}

float baselineFromContext(
    YGNodeConstRef node,
    float /*width*/,
    float /*height*/) {
  return *static_cast<const float*>(resolveRef(node)->getContext());
}

TEST(YogaTest, calculate_baseline_ignores_children_after_first_line) {
  Node root;
  Node firstLineChild;
  Node secondLineChild;
  float secondLineBaseline = 3.0f;

  setMeasuredSize(firstLineChild, 30.0f, 20.0f);
  setMeasuredSize(secondLineChild, 30.0f, 10.0f);
  firstLineChild.setLayoutPosition(4.0f, PhysicalEdge::Top);
  secondLineChild.setLayoutPosition(100.0f, PhysicalEdge::Top);
  secondLineChild.setLineIndex(1);
  secondLineChild.setContext(&secondLineBaseline);
  secondLineChild.setBaselineFunc(baselineFromContext);
  secondLineChild.setIsReferenceBaseline(true);
  root.setChildren({&firstLineChild, &secondLineChild});

  EXPECT_FLOAT_EQ(24.0f, calculateBaseline(&root));
}

TEST(YogaTest, baseline_layout_requires_row_and_participating_child) {
  Node root;
  Node child;

  root.style().setFlexDirection(FlexDirection::Row);
  child.style().setAlignSelf(Align::Baseline);
  root.setChildren({&child});

  EXPECT_TRUE(isBaselineLayout(&root));

  child.style().setPositionType(PositionType::Absolute);
  EXPECT_FALSE(isBaselineLayout(&root));

  child.style().setPositionType(PositionType::Relative);
  root.style().setFlexDirection(FlexDirection::Column);
  root.style().setAlignItems(Align::Baseline);
  EXPECT_FALSE(isBaselineLayout(&root));
}

} // namespace
} // namespace facebook::yoga
