/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

// The space an item needs beyond the growth limits of the tracks it spans
// goes, in one pass, to the tracks that can grow past their limits: here the
// auto column alone, which gets all 80.25. Shared among both columns in
// repeated passes, it stops a fraction short, which rounds to 80 at a point
// scale of 2 where 80.25 rounds to 80.5.
TEST(YogaTest, grid_spanning_item_beyond_limits_reaches_exact_size) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetPointScaleFactor(config, 2);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetJustifyContent(root, YGJustifyFlexStart);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumnMinMax(
      root, 0, YGGridTrackTypeAuto, 0, YGGridTrackTypePoints, 20);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypeAuto, 0);
  YGNodeStyleSetGridTemplateRowsCount(root, 2);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypePoints, 20);
  YGNodeStyleSetGridTemplateRow(root, 1, YGGridTrackTypePoints, 20);

  YGNodeRef spanning = YGNodeNewWithConfig(config);
  YGNodeStyleSetGridColumnStartSpan(spanning, 2);
  YGNodeStyleSetMinWidth(spanning, 100.25f);
  YGNodeInsertChild(root, spanning, 0);

  YGNodeRef first = YGNodeNewWithConfig(config);
  YGNodeInsertChild(root, first, 1);
  YGNodeRef second = YGNodeNewWithConfig(config);
  YGNodeInsertChild(root, second, 2);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetWidth(first));
  ASSERT_FLOAT_EQ(80.5f, YGNodeLayoutGetWidth(second));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}
