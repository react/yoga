/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// Regression test for https://github.com/react/yoga/issues/2220: space-around
// divided a line's free space by its number of items in flow, which is zero
// when every child is absolutely positioned.

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

// The row's width came out infinite, the column stretched to it, and the
// square's percentage margin then gave it a NaN width, which failed the
// assertion that an indefinite available width is laid out as max content.
TEST(YogaTest, space_around_without_items_in_flow_in_stretched_column) {
  YGConfigRef config = YGConfigNew();
  YGNodeRef root = YGNodeNewWithConfig(config);

  YGNodeRef column = YGNodeNewWithConfig(config);
  YGNodeInsertChild(root, column, 0);

  YGNodeRef square = YGNodeNewWithConfig(config);
  YGNodeStyleSetAspectRatio(square, 1);
  YGNodeStyleSetMarginPercent(square, YGEdgeBottom, 2);
  YGNodeInsertChild(column, square, 0);

  YGNodeRef row = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRowReverse);
  YGNodeStyleSetJustifyContent(row, YGJustifySpaceAround);
  YGNodeStyleSetMinWidth(row, 56);
  YGNodeInsertChild(column, row, 1);

  YGNodeRef absolute = YGNodeNewWithConfig(config);
  YGNodeStyleSetPositionType(absolute, YGPositionTypeAbsolute);
  YGNodeInsertChild(row, absolute, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(56, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(56, YGNodeLayoutGetWidth(column));
  ASSERT_FLOAT_EQ(56, YGNodeLayoutGetWidth(row));
  // Only check that the square's size is defined: its percentage margin and
  // aspect ratio in a column sized by its content are a separate case.
  ASSERT_FALSE(YGFloatIsUndefined(YGNodeLayoutGetWidth(square)));
  ASSERT_FALSE(YGFloatIsUndefined(YGNodeLayoutGetHeight(square)));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}
