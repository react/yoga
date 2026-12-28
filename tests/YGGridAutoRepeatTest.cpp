/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

// A grid of `repeat(auto-fill, <trackWidth>)` columns with one item in its last
// explicit column, which shows how many columns there are.
static YGNodeRef autoFillGrid(float width, float trackWidth) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetWidth(root, width);
  YGNodeStyleSetGridTemplateColumnsCount(root, 1);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, trackWidth);
  YGNodeStyleSetGridTemplateColumnsAutoRepeat(
      root, YGGridAutoRepeatAutoFill, 0, 1);

  YGNodeRef item = YGNodeNew();
  YGNodeStyleSetGridColumnStart(item, -2);
  YGNodeInsertChild(root, item, 0);
  return root;
}

TEST(YogaTest, grid_auto_fill_repetitions_are_bounded) {
  YGNodeRef root = autoFillGrid(1000000, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(9999, YGNodeLayoutGetLeft(YGNodeGetChild(root, 0)));

  YGNodeFreeRecursive(root);
}

TEST(YogaTest, grid_auto_repeat_outside_the_track_list_is_ignored) {
  YGNodeRef root = autoFillGrid(300, 100);
  YGNodeStyleSetGridTemplateColumnsAutoRepeat(
      root, YGGridAutoRepeatAutoFill, 1, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(YGNodeGetChild(root, 0)));

  // A range whose end overflows
  YGNodeStyleSetGridTemplateColumnsAutoRepeat(
      root, YGGridAutoRepeatAutoFill, SIZE_MAX, 2);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(YGNodeGetChild(root, 0)));

  YGNodeStyleSetGridTemplateColumnsAutoRepeat(
      root, YGGridAutoRepeatAutoFill, 0, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetLeft(YGNodeGetChild(root, 0)));

  YGNodeFreeRecursive(root);
}

TEST(YogaTest, grid_auto_fit_outside_the_track_list_collapses_nothing) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 100);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypePoints, 100);
  YGNodeStyleSetGridTemplateColumnsAutoRepeat(
      root, YGGridAutoRepeatAutoFit, 1, 2);
  YGNodeInsertChild(root, YGNodeNew(), 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root));

  YGNodeFreeRecursive(root);
}
