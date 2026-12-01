/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

static YGSize measureAndCount(
    YGNodeConstRef node,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  (*static_cast<int*>(YGNodeGetContext(node)))++;
  return YGSize{.width = 100, .height = 10};
}

TEST(YogaTest, flex_basis_in_content_sized_row_needs_web_flex_basis) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child0, 300);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0_child0, 100);
  YGNodeStyleSetHeight(root_child0_child0, 10);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child0));

  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetWidth(root_child0));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, flex_from_clamped_flex_basis_by_default) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 200);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(root_child0, 1);
  YGNodeStyleSetFlexBasis(root_child0, 0);
  YGNodeStyleSetMinHeight(root_child0, 50);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(root_child1, 1);
  YGNodeStyleSetFlexBasis(root_child1, 0);
  YGNodeInsertChild(root, root_child1, 1);

  // The first item grows from its minimum height
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(125, YGNodeLayoutGetHeight(root_child0));
  ASSERT_FLOAT_EQ(75, YGNodeLayoutGetHeight(root_child1));

  // It grows from its flex basis
  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGConfigGetErrata(config) & ~YGErrataFlexFromClampedFlexBasis));
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(root_child0));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(root_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// With a default config, the running shrink total reaches zero while the last
// item still has a shrink factor of its own, so its share is infinite before
// and after its bounds are applied. Two infinite sizes are no violation.
TEST(YogaTest, flex_shrink_with_infinite_share_by_default) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 40);
  YGNodeStyleSetHeight(root, 10);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child0, 75);
  YGNodeStyleSetFlexGrow(root_child0, 1);
  YGNodeStyleSetFlexShrink(root_child0, 2);
  YGNodeStyleSetMinWidth(root_child0, 10);
  YGNodeStyleSetMaxWidth(root_child0, 50);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child1, 75);
  YGNodeStyleSetFlexShrink(root_child1, 1);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child2 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child2, 0);
  YGNodeStyleSetFlexGrow(root_child2, 2);
  YGNodeStyleSetFlexShrink(root_child2, 2);
  YGNodeStyleSetMinWidth(root_child2, 25);
  YGNodeInsertChild(root, root_child2, 2);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(75, YGNodeLayoutGetWidth(root_child1));
  ASSERT_FLOAT_EQ(28, YGNodeLayoutGetWidth(root_child2));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// The second item's flex basis is infinite: it is a row sized by its content
// whose only child is absolute, under `justify-content: space-around`. The
// free space must not count the difference of two infinite sizes, which is NaN.
TEST(YogaTest, flex_from_infinite_flex_basis_is_not_nan) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataNone);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexShrink(root_child0, 1);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child1, YGFlexDirectionRow);
  YGNodeStyleSetJustifyContent(root_child1, YGJustifySpaceAround);
  YGNodeStyleSetMinWidthPercent(root_child1, 90);
  YGNodeStyleSetFlexGrow(root_child1, 3);
  YGNodeStyleSetFlexShrink(root_child1, 1);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child1_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetPositionType(root_child1_child0, YGPositionTypeAbsolute);
  YGNodeInsertChild(root_child1, root_child1_child0, 0);

  YGNodeCalculateLayout(root, 333.3f, 200, YGDirectionLTR);

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetWidth(root_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// An item that can neither grow nor shrink takes its flex basis whatever its
// content size, so its content is measured once, at that size, and not also
// for its max-content size.
TEST(YogaTest, flex_basis_in_content_sized_row_skips_inflexible_item_measure) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child0, 300);
  YGNodeInsertChild(root, root_child0, 0);

  int measureCount = 0;
  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeSetContext(root_child0_child0, &measureCount);
  YGNodeSetMeasureFunc(root_child0_child0, measureAndCount);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetWidth(root_child0));
  ASSERT_EQ(1, measureCount);

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// A percentage flex basis in a row sized by its content is the item's content
// size only with WebFlexBasis. Without it, a basis is computed once and kept,
// so it has to be the percentage of the available width, which is the row's
// width if the row then grows or stretches to fill it.
TEST(YogaTest, flex_basis_percent_in_content_sized_row_needs_web_flex_basis) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 200);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child0, YGFlexDirectionRow);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasisPercent(root_child0_child0, 50);
  YGNodeStyleSetFlexGrow(root_child0_child0, 1);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeRef root_child0_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0_child0_child0, 10);
  YGNodeStyleSetHeight(root_child0_child0_child0, 10);
  YGNodeInsertChild(root_child0_child0, root_child0_child0_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child0));

  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetWidth(root_child0));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}
