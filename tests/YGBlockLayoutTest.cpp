/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

static YGNodeRef newBox(YGNodeRef parent, YGDisplay display) {
  YGNodeRef node = YGNodeNew();
  YGNodeStyleSetDisplay(node, display);
  YGNodeInsertChild(parent, node, YGNodeGetChildCount(parent));
  return node;
}

// Whether a child's margin collapses through its parent's edge depends on the
// display of the parent's owner, which is not a constraint the layout cache
// keys on.
TEST(YogaTest, block_lays_out_again_when_its_owner_changes_display) {
  // A row lays `parent` out as a block container does: at its definite width
  // and the height of its content.
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeRef parent = newBox(root, YGDisplayBlock);
  YGNodeStyleSetWidth(parent, 100);
  YGNodeRef child = newBox(parent, YGDisplayFlex);
  YGNodeStyleSetHeight(child, 10);
  YGNodeStyleSetMargin(child, YGEdgeTop, 20);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(parent));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(parent));
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(child));

  YGNodeStyleSetDisplay(root, YGDisplayBlock);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(parent));
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetHeight(parent));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(child));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(root));

  YGNodeStyleSetDisplay(root, YGDisplayFlex);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(parent));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(parent));
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(child));

  YGNodeFreeRecursive(root);
}

static YGSize measureNothing(
    YGNodeConstRef /*node*/,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  return YGSize{0, 0};
}

// A measured leaf is the box its display says: margins collapse through an
// empty block, and not through an empty flex container.
TEST(YogaTest, block_margins_collapse_through_empty_measured_block) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayBlock);
  YGNodeStyleSetWidth(root, 100);
  YGNodeRef leaf = newBox(root, YGDisplayBlock);
  YGNodeSetMeasureFunc(leaf, measureNothing);
  YGNodeStyleSetMargin(leaf, YGEdgeTop, 20);
  YGNodeStyleSetMargin(leaf, YGEdgeBottom, 30);
  YGNodeRef last = newBox(root, YGDisplayFlex);
  YGNodeStyleSetHeight(last, 10);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetTop(last));

  YGNodeStyleSetDisplay(leaf, YGDisplayFlex);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetTop(last));

  YGNodeFreeRecursive(root);
}

static YGSize measureAndCount(
    YGNodeConstRef node,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  (*static_cast<int*>(YGNodeGetContext(node)))++;
  return YGSize{30, 10};
}

// A measured leaf that is a block keeps its cached measurements, as any other
// leaf does.
TEST(YogaTest, block_measured_leaf_is_measured_once) {
  int measureCount = 0;
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 300);
  YGNodeRef container = newBox(root, YGDisplayBlock);
  YGNodeRef leaf = newBox(container, YGDisplayBlock);
  YGNodeSetContext(leaf, &measureCount);
  YGNodeSetMeasureFunc(leaf, measureAndCount);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_EQ(1, measureCount);

  YGNodeFreeRecursive(root);
}

// Laid out on its own, a block is the root of its formatting context even when
// its owner is a block container.
TEST(YogaTest, block_laid_out_as_a_root_contains_its_margins) {
  YGNodeRef owner = YGNodeNew();
  YGNodeStyleSetDisplay(owner, YGDisplayBlock);
  YGNodeRef root = newBox(owner, YGDisplayBlock);
  YGNodeStyleSetWidth(root, 100);
  YGNodeRef child = newBox(root, YGDisplayFlex);
  YGNodeStyleSetHeight(child, 10);
  YGNodeStyleSetMargin(child, YGEdgeTop, 20);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(child));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(root));

  YGNodeFreeRecursive(owner);
}

// With web defaults `align-content` is `stretch`, which on a block container
// stands for `normal` as `flex-start` does without them: the block still shares
// its parent's formatting context.
TEST(YogaTest, block_margins_collapse_through_parent_with_web_defaults) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetUseWebDefaults(config, true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetDisplay(root, YGDisplayBlock);
  YGNodeStyleSetWidth(root, 100);
  YGNodeRef parent = YGNodeNewWithConfig(config);
  YGNodeStyleSetDisplay(parent, YGDisplayBlock);
  YGNodeInsertChild(root, parent, 0);
  YGNodeRef child = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(child, 10);
  YGNodeStyleSetMargin(child, YGEdgeTop, 20);
  YGNodeInsertChild(parent, child, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(parent));
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetHeight(parent));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(child));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

static YGSize measureFixed(
    YGNodeConstRef /*node*/,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  return YGSize{30, 80};
}

// The automatic minimum size of a flex item that is a block container is the
// height of its stacked children, whatever its `flex-direction`.
TEST(YogaTest, block_min_content_is_measured_along_the_block_axis) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGConfigGetErrata(config) & ~YGErrataMinSizeUndefinedInsteadOfAuto));
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetDisplay(item, YGDisplayBlock);
  YGNodeStyleSetFlexDirection(item, YGFlexDirectionRow);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);
  for (uint32_t i = 0; i < 2; i++) {
    YGNodeRef child = YGNodeNewWithConfig(config);
    YGNodeSetMeasureFunc(child, measureFixed);
    YGNodeInsertChild(item, child, i);
  }

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(160, YGNodeLayoutGetHeight(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaTest, float_side_and_clear_are_styles) {
  YGNodeRef node = YGNodeNew();
  ASSERT_EQ(YGFloatSideNone, YGNodeStyleGetFloatSide(node));
  ASSERT_EQ(YGClearNone, YGNodeStyleGetClear(node));
  YGNodeCalculateLayout(node, YGUndefined, YGUndefined, YGDirectionLTR);

  YGNodeStyleSetFloatSide(node, YGFloatSideInlineEnd);
  ASSERT_EQ(YGFloatSideInlineEnd, YGNodeStyleGetFloatSide(node));
  ASSERT_TRUE(YGNodeIsDirty(node));
  YGNodeCalculateLayout(node, YGUndefined, YGUndefined, YGDirectionLTR);

  YGNodeStyleSetClear(node, YGClearBoth);
  ASSERT_EQ(YGClearBoth, YGNodeStyleGetClear(node));
  ASSERT_TRUE(YGNodeIsDirty(node));

  YGNodeRef copy = YGNodeClone(node);
  ASSERT_EQ(YGFloatSideInlineEnd, YGNodeStyleGetFloatSide(copy));
  ASSERT_EQ(YGClearBoth, YGNodeStyleGetClear(copy));

  YGNodeFree(copy);
  YGNodeFree(node);
}

// With no width on offer floats line up side by side, and the container is as
// wide as the row of them. (A fixture's root gets its min-content width from
// Chrome, so it cannot show this.)
TEST(YogaTest, float_max_content_width_is_the_row_of_floats) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayBlock);
  const struct {
    YGFloatSide side;
    float width;
    float height;
  } floats[] = {
      {YGFloatSideLeft, 50, 20},
      {YGFloatSideLeft, 30, 10},
      {YGFloatSideRight, 20, 30}};
  for (const auto& style : floats) {
    YGNodeRef child = newBox(root, YGDisplayFlex);
    YGNodeStyleSetFloatSide(child, style.side);
    YGNodeStyleSetWidth(child, style.width);
    YGNodeStyleSetHeight(child, style.height);
  }

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(root));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetLeft(YGNodeGetChild(root, 1)));
  ASSERT_FLOAT_EQ(80, YGNodeLayoutGetLeft(YGNodeGetChild(root, 2)));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(YGNodeGetChild(root, 2)));

  YGNodeFreeRecursive(root);
}

// A block that hands its floats up has to be laid out again for its owner to
// get them, even when nothing about the block changed.
TEST(YogaTest, float_handed_up_again_when_only_a_sibling_changes) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayBlock);
  YGNodeStyleSetWidth(root, 100);
  YGNodeRef parent = newBox(root, YGDisplayBlock);
  YGNodeRef floated = newBox(parent, YGDisplayFlex);
  YGNodeStyleSetFloatSide(floated, YGFloatSideLeft);
  YGNodeStyleSetWidth(floated, 50);
  YGNodeStyleSetHeight(floated, 40);
  YGNodeRef sibling = newBox(root, YGDisplayBlock);
  YGNodeStyleSetHeight(sibling, 10);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetHeight(root));

  YGNodeStyleSetHeight(sibling, 20);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetHeight(root));

  YGNodeFreeRecursive(root);
}

// A measure-only pass over a block with a definite size still finds the floats
// it hands up: here the pass that gives `container` its flex basis.
TEST(YogaTest, float_handed_up_by_a_block_with_a_definite_size) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 100);
  YGNodeRef container = newBox(root, YGDisplayBlock);
  YGNodeRef parent = newBox(container, YGDisplayBlock);
  YGNodeStyleSetWidth(parent, 100);
  YGNodeStyleSetHeight(parent, 10);
  YGNodeRef floated = newBox(parent, YGDisplayFlex);
  YGNodeStyleSetFloatSide(floated, YGFloatSideLeft);
  YGNodeStyleSetWidth(floated, 50);
  YGNodeStyleSetHeight(floated, 40);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetHeight(container));
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetHeight(root));

  YGNodeFreeRecursive(root);
}

// A block that enters a block container's flow because its owner changed
// display has floats to hand up that it contained before.
TEST(YogaTest, float_handed_up_after_the_owner_becomes_a_block) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 100);
  YGNodeRef container = newBox(root, YGDisplayFlex);
  YGNodeRef parent = newBox(container, YGDisplayBlock);
  YGNodeStyleSetWidth(parent, 100);
  YGNodeStyleSetHeight(parent, 10);
  YGNodeRef floated = newBox(parent, YGDisplayFlex);
  YGNodeStyleSetFloatSide(floated, YGFloatSideLeft);
  YGNodeStyleSetWidth(floated, 50);
  YGNodeStyleSetHeight(floated, 40);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetHeight(container));

  YGNodeStyleSetDisplay(container, YGDisplayBlock);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetHeight(container));

  YGNodeFreeRecursive(root);
}

// A box with `clear` two blocks down reads the floats passed down to it, which
// are not among the constraints the layout cache keys on: the blocks are laid
// out again when only the float changed.
TEST(YogaTest, floats_passed_down_again_when_only_the_float_changes) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayBlock);
  YGNodeStyleSetWidth(root, 100);
  YGNodeRef floated = newBox(root, YGDisplayFlex);
  YGNodeStyleSetFloatSide(floated, YGFloatSideLeft);
  YGNodeStyleSetWidth(floated, 50);
  YGNodeStyleSetHeight(floated, 20);
  YGNodeRef outer = newBox(root, YGDisplayBlock);
  YGNodeRef inner = newBox(outer, YGDisplayBlock);
  YGNodeRef cleared = newBox(inner, YGDisplayBlock);
  YGNodeStyleSetClear(cleared, YGClearLeft);
  YGNodeStyleSetHeight(cleared, 10);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetTop(cleared));
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(root));

  YGNodeStyleSetHeight(floated, 40);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40, YGNodeLayoutGetTop(cleared));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root));

  YGNodeFreeRecursive(root);
}
