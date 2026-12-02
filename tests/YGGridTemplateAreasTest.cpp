/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

TEST(YogaTest, grid_area_can_be_unset) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetGridTemplateColumnsCount(root, 2);
  YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 40);
  YGNodeStyleSetGridTemplateColumn(root, 1, YGGridTrackTypePoints, 60);
  // grid-template-areas: "a b"
  YGNodeStyleSetGridTemplateAreasCount(root, 1, 2, 2);
  YGNodeStyleSetGridTemplateArea(root, 0, "a", 1, 2, 1, 2);
  YGNodeStyleSetGridTemplateArea(root, 1, "b", 1, 2, 2, 3);

  YGNodeRef item = YGNodeNew();
  YGNodeStyleSetGridArea(item, "b");
  YGNodeInsertChild(root, item, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetLeft(item));

  YGNodeStyleSetGridArea(item, nullptr);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(item));

  YGNodeFreeRecursive(root);
}
