/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

TEST(YogaTest, percent_min_height_of_item_resolves_against_owner_by_default) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 300);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(root_child0, 200);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetMinHeightPercent(root_child0_child0, 25);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeRef root_child0_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(root_child0_child1, 1);
  YGNodeInsertChild(root_child0, root_child0_child1, 1);

  // 25% of the root's height
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(75, YGNodeLayoutGetHeight(root_child0_child0));
  ASSERT_FLOAT_EQ(125, YGNodeLayoutGetHeight(root_child0_child1));

  // 25% of the height of the item's container
  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGConfigGetErrata(config) &
          ~YGErrataFlexItemPercentMinMaxAgainstContainerOwner));
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root_child0_child0));
  ASSERT_FLOAT_EQ(150, YGNodeLayoutGetHeight(root_child0_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, content_sized_root_resolves_width_and_height_bounds) {
  YGConfigRef config = YGConfigNew();
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetMaxHeight(root, 200);

  YGNodeRef capped = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidthPercent(capped, 50);
  YGNodeStyleSetMaxHeightPercent(capped, 10);
  YGNodeInsertChild(root, capped, 0);

  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(content, 20);
  YGNodeStyleSetHeight(content, 40);
  YGNodeInsertChild(capped, content, 0);

  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(sibling, 100);
  YGNodeStyleSetHeight(sibling, 20);
  YGNodeInsertChild(root, sibling, 1);

  struct HeightCase {
    YGErrata errata;
    float height;
  };
  const HeightCase heightCases[] = {
      {YGErrataNone, 40},
      {YGErrataPercentHeightAgainstIndefiniteOwner, 20},
      {YGErrataFlexItemPercentMinMaxAgainstContainerOwner, 40},
      {YGErrataPercentHeightAgainstIndefiniteOwner |
           YGErrataFlexItemPercentMinMaxAgainstContainerOwner,
       4},
  };

  for (auto widthErrata :
       {YGErrataNone, YGErrataContentSizedPercentWidthUnresolved}) {
    for (const auto& heightCase : heightCases) {
      const auto errata = widthErrata | heightCase.errata;
      SCOPED_TRACE(errata);
      YGConfigSetErrata(config, errata);
      YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

      EXPECT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
      EXPECT_FLOAT_EQ(
          widthErrata == YGErrataNone ? 50 : 100, YGNodeLayoutGetWidth(capped));
      EXPECT_FLOAT_EQ(heightCase.height, YGNodeLayoutGetHeight(capped));
      EXPECT_FLOAT_EQ(heightCase.height, YGNodeLayoutGetTop(sibling));
    }
  }

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}
