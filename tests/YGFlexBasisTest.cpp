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

// The second item is a row sized by its content whose only child is absolute,
// under `justify-content: space-around`. Its flex basis used to be infinite
// (https://github.com/react/yoga/issues/2220). It now grows to fill the row, as
// it does in Chrome.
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
  ASSERT_FLOAT_EQ(333, YGNodeLayoutGetWidth(root_child1));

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

// The row's config and the item's must both turn the feature on.
TEST(
    YogaTest,
    flex_basis_length_flexes_in_fit_content_row_needs_web_flex_basis) {
  YGConfigRef config = YGConfigNew();
  YGConfigRef itemConfig = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetWidth(root, 200);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child0, YGFlexDirectionRow);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(itemConfig);
  YGNodeStyleSetFlexBasis(root_child0_child0, 0);
  YGNodeStyleSetFlexGrow(root_child0_child0, 1);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeRef root_child0_child0_child0 = YGNodeNewWithConfig(itemConfig);
  YGNodeStyleSetWidth(root_child0_child0_child0, 60);
  YGNodeStyleSetHeight(root_child0_child0_child0, 10);
  YGNodeInsertChild(root_child0_child0, root_child0_child0_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetWidth(root_child0));

  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetWidth(root_child0));
  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, false);

  // Change a style as well, so that the row is laid out again
  YGConfigSetExperimentalFeatureEnabled(
      itemConfig, YGExperimentalFeatureWebFlexBasis, true);
  YGNodeStyleSetFlexGrow(root_child0_child0, 2);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetWidth(root_child0));

  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(60, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(60, YGNodeLayoutGetWidth(root_child0_child0));

  YGNodeFreeRecursive(root);

  YGConfigFree(itemConfig);
  YGConfigFree(config);
}

TEST(YogaTest, web_defaults_keep_legacy_fit_content_row_sizing_with_erratum) {
  for (const bool keepLegacyRowSizing : {false, true}) {
    SCOPED_TRACE(keepLegacyRowSizing);
    YGConfigRef config = YGConfigNew();
    YGConfigSetUseWebDefaults(config, true);
    YGConfigSetExperimentalFeatureEnabled(
        config, YGExperimentalFeatureWebFlexBasis, true);
    YGConfigSetErrata(
        config,
        keepLegacyRowSizing ? YGErrataFitContentRowKeepsMaxContentWidth
                            : YGErrataNone);

    YGNodeRef root = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);
    YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
    YGNodeStyleSetWidth(root, 200);

    YGNodeRef row = YGNodeNewWithConfig(config);
    YGNodeInsertChild(root, row, 0);

    YGNodeRef text = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasis(text, 0);
    YGNodeStyleSetFlexGrow(text, 1);
    YGNodeStyleSetWidth(text, 160);
    YGNodeStyleSetHeight(text, 10);
    YGNodeInsertChild(row, text, 0);

    YGNodeRef action = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(action, 40);
    YGNodeStyleSetHeight(action, 10);
    YGNodeInsertChild(row, action, 1);

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(keepLegacyRowSizing ? 40 : 200, YGNodeLayoutGetWidth(row));
    EXPECT_FLOAT_EQ(keepLegacyRowSizing ? 0 : 160, YGNodeLayoutGetLeft(action));
    EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(action));

    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }
}

TEST(YogaTest, row_contributions_use_config_after_child_cloning) {
  for (const bool initiallyEnabled : {false, true}) {
    SCOPED_TRACE(initiallyEnabled);
    YGConfigRef rowConfig = YGConfigNew();
    YGConfigSetExperimentalFeatureEnabled(
        rowConfig, YGExperimentalFeatureWebFlexBasis, initiallyEnabled);
    YGConfigSetCloneNodeFunc(
        rowConfig,
        [](YGNodeConstRef item, YGNodeConstRef, size_t) -> YGNodeRef {
          auto config = static_cast<YGConfigRef>(YGNodeGetContext(item));
          YGConfigSetExperimentalFeatureEnabled(
              config,
              YGExperimentalFeatureWebFlexBasis,
              !YGConfigIsExperimentalFeatureEnabled(
                  config, YGExperimentalFeatureWebFlexBasis));
          return YGNodeClone(item);
        });
    YGConfigRef itemConfig = YGConfigNew();
    YGConfigSetExperimentalFeatureEnabled(
        itemConfig, YGExperimentalFeatureWebFlexBasis, true);

    YGNodeRef row = YGNodeNewWithConfig(rowConfig);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeStyleSetMaxWidth(row, 200);
    YGNodeRef item = YGNodeNewWithConfig(itemConfig);
    YGNodeSetContext(item, rowConfig);
    YGNodeStyleSetFlexBasis(item, 0);
    YGNodeStyleSetFlexGrow(item, 1);
    YGNodeStyleSetWidth(item, 60);
    YGNodeStyleSetHeight(item, 10);
    YGNodeInsertChild(row, item, 0);

    YGNodeRef clone = YGNodeClone(row);
    const float expectedWidth = initiallyEnabled ? 0 : 60;
    for (int pass = 0; pass < 2; pass++) {
      YGNodeCalculateLayout(clone, YGUndefined, YGUndefined, YGDirectionLTR);
      EXPECT_FLOAT_EQ(expectedWidth, YGNodeLayoutGetWidth(clone));
      EXPECT_FLOAT_EQ(
          expectedWidth, YGNodeLayoutGetWidth(YGNodeGetChild(clone, 0)));
    }
    YGNodeFreeRecursive(clone);
    YGNodeFreeRecursive(row);
    YGConfigFree(itemConfig);
    YGConfigFree(rowConfig);
  }
}

TEST(
    YogaTest,
    flex_basis_length_in_fit_content_row_keeps_flex_basis_with_stretch_flex_basis) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);
  YGConfigSetErrata(config, YGErrataStretchFlexBasis);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetWidth(root, 200);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child0, YGFlexDirectionRow);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child0_child0, 50);
  YGNodeStyleSetFlexShrink(root_child0_child0, 1);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeRef root_child0_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0_child0_child0, 10);
  YGNodeStyleSetHeight(root_child0_child0_child0, 10);
  YGNodeInsertChild(root_child0_child0, root_child0_child0_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child0_child0));

  // A wrapping column lays the row out at its measured width
  YGNodeStyleSetAlignItems(root, YGAlignStretch);
  YGNodeStyleSetFlexWrap(root, YGWrapWrap);
  YGNodeStyleSetHeight(root, 100);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child0_child0));

  YGConfigSetErrata(config, YGErrataNone);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetWidth(root_child0));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// Once a row sized by its content has its width, its items are laid out as
// Yoga lays them out in a row with that width set, including where that
// differs from a browser.
TEST(
    YogaTest,
    flex_basis_length_flexes_in_content_sized_row_as_in_row_of_that_width) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetWidth(root, 200);

  YGNodeRef items[2];
  for (size_t i = 0; i < 2; i++) {
    YGNodeRef row = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeInsertChild(root, row, i);

    items[i] = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasis(items[i], 40);
    YGNodeStyleSetFlexGrow(items[i], 0.5f);
    YGNodeStyleSetFlexShrink(items[i], 1);
    YGNodeStyleSetMinWidth(items[i], 0);
    YGNodeInsertChild(row, items[i], 0);

    YGNodeRef content = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(content, 20);
    YGNodeStyleSetHeight(content, 10);
    YGNodeInsertChild(items[i], content, 0);

    YGNodeRef sibling = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(sibling, 40);
    YGNodeStyleSetHeight(sibling, 10);
    YGNodeInsertChild(row, sibling, 1);
  }
  YGNodeStyleSetWidth(YGNodeGetChild(root, 1), 60);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(60, YGNodeLayoutGetWidth(YGNodeGetChild(root, 0)));
  ASSERT_FLOAT_EQ(
      YGNodeLayoutGetWidth(items[1]), YGNodeLayoutGetWidth(items[0]));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// A row whose minimum width is above its maximum width keeps its items' flex
// bases, as it does without this handling of contributions.
TEST(
    YogaTest,
    flex_basis_length_in_row_with_conflicting_bounds_keeps_flex_basis) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetWidth(root, 200);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child0, YGFlexDirectionRow);
  YGNodeStyleSetMinWidth(root_child0, 80);
  YGNodeStyleSetMaxWidth(root_child0, 40);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child0_child0, 0);
  YGNodeStyleSetFlexGrow(root_child0_child0, 1);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeRef root_child0_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0_child0_child0, 60);
  YGNodeStyleSetHeight(root_child0_child0_child0, 10);
  YGNodeInsertChild(root_child0_child0, root_child0_child0_child0, 0);

  YGNodeRef root_child0_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child0_child1, 0);
  YGNodeStyleSetFlexGrow(root_child0_child1, 1);
  YGNodeInsertChild(root_child0, root_child0_child1, 1);

  YGNodeRef root_child0_child1_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0_child1_child0, 20);
  YGNodeStyleSetHeight(root_child0_child1_child0, 10);
  YGNodeInsertChild(root_child0_child1, root_child0_child1_child0, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetWidth(root_child0));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

// A row with a display: contents child keeps its items' flex bases, because
// its min-content width does not come from its flattened items.
TEST(YogaTest, flex_basis_length_in_row_with_contents_child_keeps_flex_basis) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetExperimentalFeatureEnabled(
      config, YGExperimentalFeatureWebFlexBasis, true);
  YGConfigSetErrata(config, YGErrataNone);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetWidth(root, 100);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root_child0, YGFlexDirectionRow);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child0_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child0_child0, 150);
  YGNodeStyleSetHeight(root_child0_child0, 10);
  YGNodeInsertChild(root_child0, root_child0_child0, 0);

  YGNodeRef root_child0_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(root_child0_child1, 0);
  YGNodeStyleSetFlexGrow(root_child0_child1, 1);
  YGNodeStyleSetMinWidth(root_child0_child1, 0);
  YGNodeInsertChild(root_child0, root_child0_child1, 1);

  YGNodeRef root_child0_child1_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0_child1_child0, 40);
  YGNodeStyleSetHeight(root_child0_child1_child0, 10);
  YGNodeInsertChild(root_child0_child1, root_child0_child1_child0, 0);

  YGNodeRef root_child0_child2 = YGNodeNewWithConfig(config);
  YGNodeStyleSetDisplay(root_child0_child2, YGDisplayContents);
  YGNodeInsertChild(root_child0, root_child0_child2, 2);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(150, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetWidth(root_child0_child1));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}

TEST(YogaTest, sole_flexible_item_uses_real_basis_after_clearing_erratum) {
  const auto config = YGConfigNew();
  const auto legacyErrata = YGConfigGetErrata(config);
  const auto row = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetWidth(row, 100);

  const auto item = YGNodeNew();
  YGNodeStyleSetFlexBasis(item, 20);
  YGNodeStyleSetFlexGrow(item, 0.5f);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(row, item, 0);

  const auto sibling = YGNodeNew();
  YGNodeStyleSetWidth(sibling, 40);
  YGNodeInsertChild(row, sibling, 1);

  YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(30, YGNodeLayoutGetWidth(item));

  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          legacyErrata & ~YGErrataFlexFactorSumBelowOneIgnored));
  YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(item));

  YGConfigSetErrata(config, legacyErrata);
  YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(30, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(row);
  YGConfigFree(config);
}

TEST(YogaTest, sole_fractional_item_refreshes_basis_after_earlier_measure) {
  const auto config = YGConfigNew();
  const auto root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);

  const auto item = YGNodeNew();
  YGNodeStyleSetFlexBasis(item, 20);
  YGNodeStyleSetFlexGrow(item, 0.5f);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeStyleSetHeight(item, 10);
  YGNodeInsertChild(root, item, 0);
  YGNodeCalculateLayout(root, 100, YGUndefined, YGDirectionLTR);

  const auto measured = YGNodeNew();
  struct Context {
    YGNodeRef item;
    YGNodeRef clone{nullptr};
  } context{item};
  YGNodeSetContext(measured, &context);
  YGNodeSetMeasureFunc(
      measured,
      [](YGNodeConstRef node, float, YGMeasureMode, float, YGMeasureMode) {
        auto& data = *static_cast<Context*>(YGNodeGetContext(node));
        if (data.clone == nullptr) {
          data.clone = YGNodeClone(data.item);
        }
        return YGSize{40, 10};
      });
  YGNodeInsertChild(root, measured, 0);
  YGConfigSetErrata(
      config,
      YGConfigGetErrata(config) & ~YGErrataFlexFactorSumBelowOneIgnored);
  YGNodeCalculateLayout(root, 100, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(item));
  ASSERT_NE(nullptr, context.clone);

  // Two flexible children keep the clone's cached basis in use
  const auto cloneOwner = YGNodeNew();
  YGNodeStyleSetFlexDirection(cloneOwner, YGFlexDirectionRow);
  const auto peer = YGNodeNew();
  YGNodeStyleSetFlexBasis(peer, 20);
  YGNodeStyleSetFlexGrow(peer, 0.5f);
  YGNodeInsertChild(cloneOwner, context.clone, 0);
  YGNodeInsertChild(cloneOwner, peer, 1);
  YGNodeCalculateLayout(cloneOwner, 100, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(context.clone));

  YGNodeFreeRecursive(cloneOwner);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaTest, wrapping_row_breaks_line_using_single_flex_child_basis) {
  const auto config = YGConfigNew();

  // Single flexible item before a fixed sibling overflows 300 (200 + 150).
  {
    const auto row = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(row, 300);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeStyleSetFlexWrap(row, YGWrapWrap);

    const auto first = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexGrow(first, 1);
    YGNodeStyleSetFlexShrink(first, 1);
    YGNodeStyleSetFlexBasis(first, 200);
    YGNodeStyleSetHeight(first, 20);
    YGNodeInsertChild(row, first, 0);

    const auto second = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(second, 150);
    YGNodeStyleSetHeight(second, 20);
    YGNodeInsertChild(row, second, 1);

    YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetLeft(first));
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetTop(first));
    EXPECT_FLOAT_EQ(300, YGNodeLayoutGetWidth(first));
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetLeft(second));
    EXPECT_FLOAT_EQ(20, YGNodeLayoutGetTop(second));
    EXPECT_FLOAT_EQ(150, YGNodeLayoutGetWidth(second));

    YGNodeFreeRecursive(row);
  }

  // Fixed sibling before the single flexible item overflows 300 (150 + 200).
  {
    const auto row = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(row, 300);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeStyleSetFlexWrap(row, YGWrapWrap);

    const auto first = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(first, 150);
    YGNodeStyleSetHeight(first, 20);
    YGNodeInsertChild(row, first, 0);

    const auto second = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexGrow(second, 1);
    YGNodeStyleSetFlexShrink(second, 1);
    YGNodeStyleSetFlexBasis(second, 200);
    YGNodeStyleSetHeight(second, 20);
    YGNodeInsertChild(row, second, 1);

    YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetLeft(first));
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetTop(first));
    EXPECT_FLOAT_EQ(150, YGNodeLayoutGetWidth(first));
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetLeft(second));
    EXPECT_FLOAT_EQ(20, YGNodeLayoutGetTop(second));
    EXPECT_FLOAT_EQ(300, YGNodeLayoutGetWidth(second));

    YGNodeFreeRecursive(row);
  }

  // Definite width with auto flexBasis still breaks the line.
  {
    const auto row = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(row, 300);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeStyleSetFlexWrap(row, YGWrapWrap);

    const auto first = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexGrow(first, 1);
    YGNodeStyleSetFlexShrink(first, 1);
    YGNodeStyleSetWidth(first, 200);
    YGNodeStyleSetHeight(first, 20);
    YGNodeInsertChild(row, first, 0);

    const auto second = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(second, 150);
    YGNodeStyleSetHeight(second, 20);
    YGNodeInsertChild(row, second, 1);

    YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetTop(first));
    EXPECT_FLOAT_EQ(300, YGNodeLayoutGetWidth(first));
    EXPECT_FLOAT_EQ(20, YGNodeLayoutGetTop(second));
    EXPECT_FLOAT_EQ(150, YGNodeLayoutGetWidth(second));

    YGNodeFreeRecursive(row);
  }

  // Items that fit on one line stay together and the flexible item grows.
  {
    const auto row = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(row, 300);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeStyleSetFlexWrap(row, YGWrapWrap);

    const auto first = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexGrow(first, 1);
    YGNodeStyleSetFlexShrink(first, 1);
    YGNodeStyleSetFlexBasis(first, 100);
    YGNodeStyleSetHeight(first, 20);
    YGNodeInsertChild(row, first, 0);

    const auto second = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(second, 150);
    YGNodeStyleSetHeight(second, 20);
    YGNodeInsertChild(row, second, 1);

    YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetTop(first));
    EXPECT_FLOAT_EQ(150, YGNodeLayoutGetWidth(first));
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetTop(second));
    EXPECT_FLOAT_EQ(150, YGNodeLayoutGetLeft(second));
    EXPECT_FLOAT_EQ(150, YGNodeLayoutGetWidth(second));

    YGNodeFreeRecursive(row);
  }

  // wrap-reverse also breaks using the flexible item's real basis.
  {
    const auto row = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(row, 300);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeStyleSetFlexWrap(row, YGWrapWrapReverse);

    const auto first = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexGrow(first, 1);
    YGNodeStyleSetFlexShrink(first, 1);
    YGNodeStyleSetFlexBasis(first, 200);
    YGNodeStyleSetHeight(first, 20);
    YGNodeInsertChild(row, first, 0);

    const auto second = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(second, 150);
    YGNodeStyleSetHeight(second, 20);
    YGNodeInsertChild(row, second, 1);

    YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetLeft(first));
    EXPECT_FLOAT_EQ(20, YGNodeLayoutGetTop(first));
    EXPECT_FLOAT_EQ(300, YGNodeLayoutGetWidth(first));
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetLeft(second));
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetTop(second));
    EXPECT_FLOAT_EQ(150, YGNodeLayoutGetWidth(second));

    YGNodeFreeRecursive(row);
  }

  YGConfigFree(config);
}

TEST(YogaTest, wrapping_column_breaks_line_using_single_flex_child_basis) {
  const auto config = YGConfigNew();

  const auto column = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(column, 300);
  YGNodeStyleSetFlexDirection(column, YGFlexDirectionColumn);
  YGNodeStyleSetFlexWrap(column, YGWrapWrap);

  const auto first = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(first, 1);
  YGNodeStyleSetFlexShrink(first, 1);
  YGNodeStyleSetFlexBasis(first, 200);
  YGNodeStyleSetWidth(first, 20);
  YGNodeInsertChild(column, first, 0);

  const auto second = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(second, 150);
  YGNodeStyleSetWidth(second, 20);
  YGNodeInsertChild(column, second, 1);

  YGNodeCalculateLayout(column, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(0, YGNodeLayoutGetLeft(first));
  EXPECT_FLOAT_EQ(0, YGNodeLayoutGetTop(first));
  EXPECT_FLOAT_EQ(300, YGNodeLayoutGetHeight(first));
  EXPECT_FLOAT_EQ(20, YGNodeLayoutGetLeft(second));
  EXPECT_FLOAT_EQ(0, YGNodeLayoutGetTop(second));
  EXPECT_FLOAT_EQ(150, YGNodeLayoutGetHeight(second));

  YGNodeFreeRecursive(column);
  YGConfigFree(config);
}
