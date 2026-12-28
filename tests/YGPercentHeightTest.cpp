/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

// On the web `flex: 1` has a flex basis of `0%`, which a column of indefinite
// height cannot resolve, so the item's height is not definite. A fixture cannot
// express Yoga's `flex`: gentest sets the three longhands instead.
TEST(YogaTest, percent_height_of_flex_number_item_in_auto_height_column) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(
      config,
      YGConfigGetErrata(config) & ~YGErrataPercentHeightAgainstIndefiniteOwner);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlex(item, 1);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef half = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeightPercent(half, 50);
  YGNodeInsertChild(item, half, 0);

  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(content, 40);
  YGNodeInsertChild(half, content, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetHeight(item));
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetHeight(half));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// With the errata, an item whose percentage height cannot resolve is stretched
// like an item with no height.
TEST(YogaTest, percent_height_of_item_in_row_of_unknown_height_by_default) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 200);

  YGNodeRef tall = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(tall, 50);
  YGNodeStyleSetHeight(tall, 100);
  YGNodeInsertChild(root, tall, 0);

  YGNodeRef half = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(half, 50);
  YGNodeStyleSetHeightPercent(half, 50);
  YGNodeInsertChild(root, half, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(half));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// With the errata, a percentage `max-height` in the main axis resolves against
// the size the column's items consume, when the column's height is not known.
TEST(YogaTest, percent_max_height_of_growing_item_by_default) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(item, 1);
  YGNodeStyleSetMaxHeightPercent(item, 50);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(content, 100);
  YGNodeInsertChild(item, content, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(item));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// Keep the legacy flex start sizes and resolve the bounds against the column
// owner, whose height is unknown. Neither percentage bound affects the bases.
// The first pass freezes one item at its maximum and the other at its
// minimum, leaving free space and no grow factor to divide by.
TEST(YogaTest, percent_bounds_freeze_every_growing_item) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGErrataFlexFromClampedFlexBasis |
          YGErrataFlexItemPercentMinMaxAgainstContainerOwner));

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);

  YGNodeRef column = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(column, 100);
  YGNodeInsertChild(root, column, 0);

  YGNodeRef capped = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(capped, 1);
  YGNodeStyleSetHeightPercent(capped, 20);
  YGNodeStyleSetMaxHeightPercent(capped, 10);
  YGNodeInsertChild(column, capped, 0);

  YGNodeRef floored = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(floored, 1);
  YGNodeStyleSetHeightPercent(floored, 30);
  YGNodeStyleSetMinHeightPercent(floored, 70);
  YGNodeInsertChild(column, floored, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetHeight(capped));
  ASSERT_FLOAT_EQ(70, YGNodeLayoutGetHeight(floored));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, percent_max_height_keeps_initially_frozen_grower) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataFlexItemPercentMinMaxAgainstContainerOwner);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 300);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);

  YGNodeRef column = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(column, 100);
  YGNodeStyleSetMinHeight(column, 200);
  YGNodeInsertChild(root, column, 0);

  YGNodeRef capped = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(capped, 100);
  YGNodeStyleSetMaxHeightPercent(capped, 25);
  YGNodeStyleSetFlexGrow(capped, 1);
  YGNodeInsertChild(column, capped, 0);

  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(sibling, 50);
  YGNodeStyleSetFlexGrow(sibling, 1);
  YGNodeInsertChild(column, sibling, 1);

  // Line collection resolves the cap against the outer height and freezes the
  // item. The cap is unresolved during distribution in the indefinite column.
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetHeight(column));
  ASSERT_FLOAT_EQ(75, YGNodeLayoutGetHeight(capped));
  ASSERT_FLOAT_EQ(125, YGNodeLayoutGetHeight(sibling));

  // Removing the sibling leaves no grow factor for the second pass
  YGNodeRemoveChild(column, sibling);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetHeight(column));
  ASSERT_FLOAT_EQ(75, YGNodeLayoutGetHeight(capped));

  YGNodeFree(sibling);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaTest, content_sized_root_resolves_width_and_height_independently) {
  YGConfigRef config = YGConfigNew();
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetMaxHeight(root, 200);

  YGNodeRef half = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidthPercent(half, 50);
  YGNodeStyleSetHeightPercent(half, 50);
  YGNodeInsertChild(root, half, 0);

  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(content, 20);
  YGNodeStyleSetHeight(content, 40);
  YGNodeInsertChild(half, content, 0);

  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(sibling, 100);
  YGNodeStyleSetHeight(sibling, 50);
  YGNodeInsertChild(root, sibling, 1);

  for (auto widthErrata :
       {YGErrataNone, YGErrataContentSizedPercentWidthUnresolved}) {
    for (auto heightErrata :
         {YGErrataNone, YGErrataPercentHeightAgainstIndefiniteOwner}) {
      const auto errata = widthErrata | heightErrata;
      SCOPED_TRACE(errata);
      YGConfigSetErrata(config, errata);
      YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

      // The maximum bounds the root's height without making it definite
      const float height = heightErrata == YGErrataNone ? 40 : 100;
      EXPECT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
      EXPECT_FLOAT_EQ(height + 50, YGNodeLayoutGetHeight(root));
      EXPECT_FLOAT_EQ(
          widthErrata == YGErrataNone ? 50 : 100, YGNodeLayoutGetWidth(half));
      EXPECT_FLOAT_EQ(height, YGNodeLayoutGetHeight(half));
    }
  }

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}
