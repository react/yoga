/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

// Text 140 wide on one line that wraps to any narrower width it is given
static YGSize measureWrappingText(
    YGNodeConstRef /*node*/,
    float width,
    YGMeasureMode widthMode,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  const bool wraps = widthMode != YGMeasureModeUndefined && width < 140;
  return YGSize{
      .width = wraps ? width : 140.0f, .height = wraps ? 30.0f : 10.0f};
}

TEST(YogaTest, fit_content_row_shrinks_only_without_errata) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);

  YGNodeRef row = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeInsertChild(root, row, 0);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexShrink(text, 1);
  YGNodeSetMeasureFunc(text, measureWrappingText);
  YGNodeInsertChild(row, text, 0);

  YGNodeRef box = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(box, 40);
  YGNodeStyleSetHeight(box, 10);
  YGNodeInsertChild(row, box, 1);

  // A new config keeps the row at its max-content width: the text, which Yoga
  // measures within the 100 available, and the box
  ASSERT_NE(
      0, YGConfigGetErrata(config) & YGErrataFitContentRowKeepsMaxContentWidth);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(140, YGNodeLayoutGetWidth(row));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(text));

  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGConfigGetErrata(config) &
          ~YGErrataFitContentRowKeepsMaxContentWidth));
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(row));
  ASSERT_FLOAT_EQ(60, YGNodeLayoutGetWidth(text));

  // `YGErrataClassic` includes the bit, and keeps the old layout
  YGConfigSetErrata(config, YGErrataClassic);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(140, YGNodeLayoutGetWidth(row));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(text));

  YGNodeFreeRecursive(root);

  YGConfigFree(config);
}
