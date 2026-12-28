/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

// gentest does not emit `min-height: 0`, which like `overflow: hidden` leaves
// an item with no automatic minimum size.
TEST(YogaTest, grid_zero_fr_row_of_item_with_zero_min_height) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypeFr, 0);

  YGNodeRef item = YGNodeNew();
  YGNodeStyleSetMinHeight(item, 0);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef content = YGNodeNew();
  YGNodeStyleSetHeight(content, 50);
  YGNodeInsertChild(item, content, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetHeight(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetHeight(item));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(content));

  YGNodeFreeRecursive(root);
}
