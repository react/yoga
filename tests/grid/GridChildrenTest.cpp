/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>
#include <vector>

// A child that becomes display: none loses its layout whatever the grid's
// position is: only an absolutely positioned child depends on which ancestor
// is its containing block
TEST(YogaTest, grid_child_hidden_after_layout_is_zeroed) {
  for (const auto gridPosition :
       {YGPositionTypeRelative, YGPositionTypeStatic}) {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetWidth(root, 300);
    YGNodeStyleSetHeight(root, 300);

    YGNodeRef grid = YGNodeNew();
    YGNodeStyleSetDisplay(grid, YGDisplayGrid);
    YGNodeStyleSetPositionType(grid, gridPosition);
    YGNodeInsertChild(root, grid, 0);

    YGNodeRef child = YGNodeNew();
    YGNodeStyleSetWidth(child, 50);
    YGNodeStyleSetHeight(child, 50);
    YGNodeInsertChild(grid, child, 0);

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(child));

    YGNodeStyleSetDisplay(child, YGDisplayNone);
    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

    ASSERT_FLOAT_EQ(0, YGNodeLayoutGetWidth(child));
    ASSERT_FALSE(YGNodeIsDirty(child));

    YGNodeFreeRecursive(root);
  }
}

// A grid that is the root is the containing block of its absolute children
// even when it is position: static, and must lay them out itself
TEST(YogaTest, grid_static_root_lays_out_absolute_child) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetPositionType(root, YGPositionTypeStatic);
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 100);

  YGNodeRef child = YGNodeNew();
  YGNodeStyleSetPositionType(child, YGPositionTypeAbsolute);
  YGNodeStyleSetWidth(child, 40);
  YGNodeStyleSetHeight(child, 50);
  YGNodeInsertChild(root, child, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetWidth(child));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(child));

  YGNodeFreeRecursive(root);
}

// With the AbsolutePercentAgainstInnerSize erratum a percentage size of an
// absolute child resolves against the grid's content box: its width against
// the inner width and its height against the inner height
TEST(YogaTest, grid_absolute_child_percentage_against_inner_size) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataAbsolutePercentAgainstInnerSize);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 100);
  YGNodeStyleSetPadding(root, YGEdgeHorizontal, 10);
  YGNodeStyleSetPadding(root, YGEdgeVertical, 20);

  YGNodeRef child = YGNodeNewWithConfig(config);
  YGNodeStyleSetPositionType(child, YGPositionTypeAbsolute);
  YGNodeStyleSetWidthPercent(child, 50);
  YGNodeStyleSetHeightPercent(child, 50);
  YGNodeInsertChild(root, child, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(90, YGNodeLayoutGetWidth(child));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(child));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// A position: static grid is not the containing block of its absolute child,
// and leaves the child to the ancestor that is: the child is measured once, at
// half the ancestor's width, and never at half the grid's
TEST(YogaTest, grid_static_leaves_absolute_child_to_containing_block) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 100);

  YGNodeRef grid = YGNodeNew();
  YGNodeStyleSetDisplay(grid, YGDisplayGrid);
  YGNodeStyleSetPositionType(grid, YGPositionTypeStatic);
  YGNodeStyleSetWidth(grid, 100);
  YGNodeStyleSetHeight(grid, 60);
  YGNodeInsertChild(root, grid, 0);

  std::vector<float> measuredWidths;
  YGNodeRef child = YGNodeNew();
  YGNodeStyleSetPositionType(child, YGPositionTypeAbsolute);
  YGNodeStyleSetWidthPercent(child, 50);
  YGNodeSetContext(child, &measuredWidths);
  YGNodeSetMeasureFunc(
      child,
      [](YGNodeConstRef node,
         float width,
         YGMeasureMode /*widthMode*/,
         float /*height*/,
         YGMeasureMode /*heightMode*/) {
        static_cast<std::vector<float>*>(YGNodeGetContext(node))
            ->push_back(width);
        return YGSize{20, 10};
      });
  YGNodeInsertChild(grid, child, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_EQ(measuredWidths, std::vector<float>{100});
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(child));

  YGNodeFreeRecursive(root);
}
