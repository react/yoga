/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

TEST(YogaTest, root_percent_width_resolves_only_without_errata) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(root, 200);

  YGNodeRef half = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidthPercent(half, 50);
  YGNodeStyleSetHeight(half, 50);
  YGNodeInsertChild(root, half, 0);

  YGNodeRef box = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(box, 100);
  YGNodeStyleSetHeight(box, 50);
  YGNodeInsertChild(root, box, 1);

  // A new config lays the root out once with no width, so the percentage has
  // nothing to resolve against and the child stretches to the root's width
  ASSERT_NE(
      0,
      YGConfigGetErrata(config) & YGErrataContentSizedPercentWidthUnresolved);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(half));

  // Without the erratum the root is measured first, and the percentage
  // resolves against its content-based width
  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGConfigGetErrata(config) &
          ~YGErrataContentSizedPercentWidthUnresolved));
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(half));

  // `YGErrataClassic` includes the bit, and keeps the old layout
  YGConfigSetErrata(config, YGErrataClassic);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(half));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}
