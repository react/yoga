/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

TEST(YogaTest, order_change_lays_out_again) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);

  YGNodeRef root_child0 = YGNodeNew();
  YGNodeStyleSetWidth(root_child0, 10);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNew();
  YGNodeStyleSetWidth(root_child1, 20);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_EQ(0, YGNodeStyleGetOrder(root_child1));
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetLeft(root_child1));

  YGNodeStyleSetOrder(root_child1, 0);
  ASSERT_FALSE(YGNodeIsDirty(root));

  YGNodeStyleSetOrder(root_child1, -1);
  ASSERT_EQ(-1, YGNodeStyleGetOrder(root_child1));
  ASSERT_TRUE(YGNodeIsDirty(root));

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetLeft(root_child0));
  ASSERT_EQ(root_child0, YGNodeGetChild(root, 0));

  // YGNodeCopyStyle only copies a style that compares unequal, and these
  // differ in nothing but order
  YGNodeStyleSetWidth(root_child0, 20);
  YGNodeCopyStyle(root_child0, root_child1);
  ASSERT_EQ(-1, YGNodeStyleGetOrder(root_child0));

  YGNodeFreeRecursive(root);
}
