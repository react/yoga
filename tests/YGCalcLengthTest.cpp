/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

// What an HTML fixture cannot express about a calc length. Its layout against
// Chrome is in generated/YGCalcTest.cpp.

TEST(YogaTest, calc_reads_back_as_calc_unit) {
  YGNodeRef node = YGNodeNew();

  YGNodeStyleSetWidthCalc(node, -20, 100);
  YGNodeStyleSetMarginCalc(node, YGEdgeLeft, 2, 10);

  // A YGValue holds one number, so it names the unit and neither term
  ASSERT_EQ(YGUnitCalc, YGNodeStyleGetWidth(node).unit);
  ASSERT_TRUE(YGFloatIsUndefined(YGNodeStyleGetWidth(node).value));
  ASSERT_EQ(YGUnitCalc, YGNodeStyleGetMargin(node, YGEdgeLeft).unit);
  ASSERT_TRUE(YGFloatIsUndefined(YGNodeStyleGetMargin(node, YGEdgeLeft).value));

  YGNodeStyleSetWidthCalc(node, YGUndefined, 100);
  ASSERT_EQ(YGUnitUndefined, YGNodeStyleGetWidth(node).unit);
  YGNodeStyleSetMarginCalc(node, YGEdgeLeft, 2, YGUndefined);
  ASSERT_EQ(YGUnitUndefined, YGNodeStyleGetMargin(node, YGEdgeLeft).unit);

  YGNodeFree(node);
}

TEST(YogaTest, calc_dirties_only_if_a_term_changed) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidthCalc(root, -20, 100);
  YGNodeCalculateLayout(root, 100, 100, YGDirectionLTR);

  YGNodeStyleSetWidthCalc(root, -20, 100);
  ASSERT_FALSE(YGNodeIsDirty(root));

  YGNodeStyleSetWidthCalc(root, -20, 50);
  ASSERT_TRUE(YGNodeIsDirty(root));
  YGNodeCalculateLayout(root, 100, 100, YGDirectionLTR);
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetWidth(root));

  YGNodeStyleSetWidthCalc(root, -10, 50);
  ASSERT_TRUE(YGNodeIsDirty(root));

  YGNodeFreeRecursive(root);
}

// A calc resolves against the owner's size as a percentage does, so a clean
// node with a definite size is laid out again when its owner resizes.
TEST(YogaTest, calc_follows_owner_size_on_relayout) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);

  YGNodeRef padded = YGNodeNew();
  YGNodeStyleSetWidth(padded, 50);
  YGNodeStyleSetHeight(padded, 10);
  YGNodeStyleSetPaddingCalc(padded, YGEdgeLeft, 5, 10);
  YGNodeInsertChild(root, padded, 0);

  YGNodeRef minWidth = YGNodeNew();
  YGNodeStyleSetWidth(minWidth, 50);
  YGNodeStyleSetHeight(minWidth, 10);
  YGNodeStyleSetMinWidthCalc(minWidth, -10, 100);
  YGNodeInsertChild(root, minWidth, 1);

  YGNodeRef minHeight = YGNodeNew();
  YGNodeStyleSetWidth(minHeight, 50);
  YGNodeStyleSetHeight(minHeight, 10);
  YGNodeStyleSetMinHeightCalc(minHeight, -50, 100);
  YGNodeInsertChild(root, minHeight, 2);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(15, YGNodeLayoutGetPadding(padded, YGEdgeLeft));
  ASSERT_FLOAT_EQ(90, YGNodeLayoutGetWidth(minWidth));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(minHeight));

  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 200);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(25, YGNodeLayoutGetPadding(padded, YGEdgeLeft));
  ASSERT_FLOAT_EQ(190, YGNodeLayoutGetWidth(minWidth));
  ASSERT_FLOAT_EQ(150, YGNodeLayoutGetHeight(minHeight));

  YGNodeFreeRecursive(root);
}

// A cross size that depends on a shrink-to-fit owner's width does not
// contribute to that width (css-sizing-3 §5.2.1), as for a percentage. Only
// the owner is checked: Yoga does not resolve the item's size again once the
// owner has its width, for a percentage either.
TEST(YogaTest, calc_cross_size_does_not_widen_shrink_to_fit_owner) {
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetMaxWidth(root, 60);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef child = YGNodeNew();
  YGNodeStyleSetWidthCalc(child, 5, 50);
  YGNodeStyleSetHeight(child, 20);
  YGNodeInsertChild(root, child, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetWidth(root));

  YGNodeFreeRecursive(root);
}

// The width of an item that an aspect ratio sizes from its flex basis while a
// loose measurement cannot resolve the item's width, as in
// aspect_ratio_provides_cross_size_during_loose_percentage_measure
static float widthDuringLooseMeasure(bool useCalc, bool clearPercentErratum) {
  const auto config = YGConfigNew();
  auto errata = static_cast<YGErrata>(
      YGConfigGetErrata(config) & ~YGErrataFlexAspectRatioOverridesCrossSize);
  if (clearPercentErratum) {
    errata = static_cast<YGErrata>(
        errata & ~YGErrataContentSizedPercentWidthUnresolved);
  }
  YGConfigSetErrata(config, errata);

  const auto column = YGNodeNewWithConfig(config);
  YGNodeStyleSetMaxWidth(column, 100);
  YGNodeStyleSetHeight(column, 100);
  YGNodeStyleSetAlignItems(column, YGAlignFlexStart);
  const auto item = YGNodeNewWithConfig(config);
  if (useCalc) {
    YGNodeStyleSetWidthCalc(item, 10, 40);
  } else {
    YGNodeStyleSetWidthPercent(item, 50);
  }
  YGNodeStyleSetFlexBasis(item, 20);
  YGNodeStyleSetMinHeight(item, 0);
  YGNodeStyleSetAspectRatio(item, 1);
  YGNodeInsertChild(column, item, 0);
  const auto sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(sibling, 100);
  YGNodeStyleSetHeight(sibling, 10);
  YGNodeInsertChild(column, sibling, 1);

  YGNodeCalculateLayout(column, YGUndefined, YGUndefined, YGDirectionLTR);
  const float width = YGNodeLayoutGetWidth(item);
  YGNodeFreeRecursive(column);
  YGConfigFree(config);
  return width;
}

// A calc width of 50 (`calc(40% + 10px)` of 100) is a percentage for the check
// of a definite cross size, so it is sized as `width: 50%` is
TEST(YogaTest, calc_cross_size_during_loose_measure_follows_percentage) {
  EXPECT_FLOAT_EQ(20, widthDuringLooseMeasure(false, false));
  EXPECT_FLOAT_EQ(20, widthDuringLooseMeasure(true, false));
  EXPECT_FLOAT_EQ(50, widthDuringLooseMeasure(false, true));
  EXPECT_FLOAT_EQ(50, widthDuringLooseMeasure(true, true));
}

// With no width to take a percentage of, a margin or padding is its point
// term (css-sizing-3 §5.2.1). A root laid out at no particular size reaches
// the margin and padding paths that the fixture's max-content owner does not.
TEST(YogaTest, calc_margin_and_padding_of_undefined_width_are_their_points) {
  for (const auto flexDirection : {YGFlexDirectionColumn, YGFlexDirectionRow}) {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetFlexDirection(root, flexDirection);
    YGNodeStyleSetPaddingCalc(root, YGEdgeLeft, 5, 10);
    YGNodeStyleSetPaddingCalc(root, YGEdgeTop, 6, 10);
    YGNodeStyleSetPaddingCalc(root, YGEdgeRight, 7, 10);
    YGNodeStyleSetPaddingCalc(root, YGEdgeBottom, 8, 10);

    YGNodeRef child = YGNodeNew();
    YGNodeStyleSetWidth(child, 10);
    YGNodeStyleSetHeight(child, 10);
    YGNodeStyleSetMarginCalc(child, YGEdgeLeft, 1, 10);
    YGNodeStyleSetMarginCalc(child, YGEdgeTop, 2, 10);
    YGNodeStyleSetMarginCalc(child, YGEdgeRight, 3, 10);
    YGNodeStyleSetMarginCalc(child, YGEdgeBottom, 4, 10);
    YGNodeInsertChild(root, child, 0);

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    ASSERT_FLOAT_EQ(26, YGNodeLayoutGetWidth(root));
    ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(root));
    ASSERT_FLOAT_EQ(6, YGNodeLayoutGetLeft(child));
    ASSERT_FLOAT_EQ(8, YGNodeLayoutGetTop(child));

    YGNodeFreeRecursive(root);
  }

  // A wrapping container places each item in its line by the item's margins
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetFlexWrap(root, YGWrapWrap);

  YGNodeRef tall = YGNodeNew();
  YGNodeStyleSetWidth(tall, 10);
  YGNodeStyleSetHeight(tall, 30);
  YGNodeInsertChild(root, tall, 0);

  YGNodeRef stretched = YGNodeNew();
  YGNodeStyleSetWidth(stretched, 10);
  YGNodeStyleSetHeight(stretched, 10);
  YGNodeStyleSetMarginCalc(stretched, YGEdgeTop, 2, 10);
  YGNodeInsertChild(root, stretched, 1);

  YGNodeRef end = YGNodeNew();
  YGNodeStyleSetWidth(end, 10);
  YGNodeStyleSetHeight(end, 10);
  YGNodeStyleSetAlignSelf(end, YGAlignFlexEnd);
  YGNodeStyleSetMarginCalc(end, YGEdgeBottom, 4, 10);
  YGNodeInsertChild(root, end, 2);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(30, YGNodeLayoutGetHeight(root));
  ASSERT_FLOAT_EQ(2, YGNodeLayoutGetTop(stretched));
  ASSERT_FLOAT_EQ(16, YGNodeLayoutGetTop(end));

  YGNodeFreeRecursive(root);
}
