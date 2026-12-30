/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <vector>

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

namespace {

struct FlexItem {
  float width = YGUndefined;
  float flexGrow = 0;
  float flexShrink = 1;
  float paddingRight = 0;
  float minWidth = YGUndefined;
  float maxWidth = YGUndefined;
  float maxWidthPercent = YGUndefined;
};

YGErrata defaultErrata() {
  const YGConfigRef config = YGConfigNew();
  const YGErrata errata = YGConfigGetErrata(config);
  YGConfigFree(config);
  return errata;
}

const YGErrata kDefaultErrataWithContentBox =
    static_cast<YGErrata>(defaultErrata() & ~YGErrataFlexShrinkUsesBorderBox);

std::vector<float>
rowWidths(YGErrata errata, float width, const std::vector<FlexItem>& items) {
  const YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, errata);
  const YGNodeRef row = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetWidth(row, width);
  for (size_t i = 0; i < items.size(); i++) {
    const YGNodeRef item = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(item, items[i].width);
    YGNodeStyleSetFlexGrow(item, items[i].flexGrow);
    YGNodeStyleSetFlexShrink(item, items[i].flexShrink);
    YGNodeStyleSetPadding(item, YGEdgeRight, items[i].paddingRight);
    YGNodeStyleSetMinWidth(item, items[i].minWidth);
    if (YGFloatIsUndefined(items[i].maxWidthPercent)) {
      YGNodeStyleSetMaxWidth(item, items[i].maxWidth);
    } else {
      YGNodeStyleSetMaxWidthPercent(item, items[i].maxWidthPercent);
    }
    YGNodeInsertChild(row, item, i);
  }
  YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
  std::vector<float> widths;
  for (size_t i = 0; i < items.size(); i++) {
    widths.push_back(YGNodeLayoutGetWidth(YGNodeGetChild(row, i)));
  }
  YGNodeFreeRecursive(row);
  YGConfigFree(config);
  return widths;
}

} // namespace

TEST(YogaTest, flex_shrink_uses_border_box_by_default) {
  const YGConfigRef rowConfig = YGConfigNew();

  const YGNodeRef row = YGNodeNewWithConfig(rowConfig);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetWidth(row, 200);

  const YGNodeRef child0 = YGNodeNew();
  YGNodeStyleSetFlexShrink(child0, 1);
  YGNodeStyleSetWidth(child0, 100);
  YGNodeInsertChild(row, child0, 0);

  const YGNodeRef child1 = YGNodeNew();
  YGNodeStyleSetFlexShrink(child1, 1);
  YGNodeStyleSetWidth(child1, 130);
  YGNodeStyleSetPadding(child1, YGEdgeRight, 30);
  YGNodeInsertChild(row, child1, 1);

  YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(87, YGNodeLayoutGetWidth(child0));
  EXPECT_EQ(113, YGNodeLayoutGetWidth(child1));

  YGConfigSetErrata(
      rowConfig,
      static_cast<YGErrata>(
          YGConfigGetErrata(rowConfig) & ~YGErrataFlexShrinkUsesBorderBox));
  YGNodeCalculateLayout(row, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(85, YGNodeLayoutGetWidth(child0));
  EXPECT_EQ(115, YGNodeLayoutGetWidth(child1));

  YGNodeFreeRecursive(row);
  YGConfigFree(rowConfig);
}

TEST(YogaTest, flex_shrink_with_padding_grown_past_flex_basis_on_relayout) {
  const YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataNone);

  const YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);

  const YGNodeRef child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexShrink(child0, 4);
  YGNodeStyleSetFlexBasis(child0, 20);
  YGNodeStyleSetPaddingPercent(child0, YGEdgeBottom, 10);
  YGNodeInsertChild(root, child0, 0);

  const YGNodeRef child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexShrink(child1, 1);
  YGNodeStyleSetFlexBasis(child1, 100);
  YGNodeInsertChild(root, child1, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(14, YGNodeLayoutGetHeight(child0));
  EXPECT_EQ(86, YGNodeLayoutGetHeight(child1));

  YGNodeStyleSetWidth(root, 400);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(40, YGNodeLayoutGetHeight(child0));
  EXPECT_EQ(60, YGNodeLayoutGetHeight(child1));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaTest, flex_shrink_by_content_box_in_either_item_order) {
  const FlexItem item{.width = 100, .flexShrink = 2};
  const FlexItem paddedItem{.width = 150, .paddingRight = 50};
  EXPECT_EQ(
      (std::vector<float>{0, 80}),
      rowWidths(kDefaultErrataWithContentBox, 80, {item, paddedItem}));
  EXPECT_EQ(
      (std::vector<float>{80, 0}),
      rowWidths(kDefaultErrataWithContentBox, 80, {paddedItem, item}));
}

TEST(YogaTest, flex_shrink_by_content_box_from_clamped_flex_basis) {
  EXPECT_EQ(
      (std::vector<float>{40, 60}),
      rowWidths(
          kDefaultErrataWithContentBox,
          100,
          {{.width = 200, .maxWidth = 60}, {.width = 80, .paddingRight = 20}}));
  EXPECT_EQ(
      (std::vector<float>{50, 70}),
      rowWidths(
          static_cast<YGErrata>(
              kDefaultErrataWithContentBox &
              ~YGErrataFlexFactorSumBelowOneIgnored),
          100,
          {{.width = 200, .flexShrink = 0.25f, .maxWidth = 60},
           {.width = 80, .flexShrink = 0.25f, .paddingRight = 20}}));
}

TEST(YogaTest, flex_shrink_by_content_box_to_percent_maximum) {
  EXPECT_EQ(
      (std::vector<float>{30, 100}),
      rowWidths(
          kDefaultErrataWithContentBox,
          120,
          {{.width = 150, .paddingRight = 30, .maxWidthPercent = 50},
           {.width = 40, .minWidth = 100}}));
}

TEST(YogaTest, flex_shrink_erratum_keeps_line_without_padding_or_border) {
  for (const YGErrata errata :
       {defaultErrata(), kDefaultErrataWithContentBox}) {
    EXPECT_EQ(
        (std::vector<float>{47, 62}),
        rowWidths(
            errata, 100, {{.width = 100, .maxWidth = 60}, {.width = 80}}));
    EXPECT_EQ(
        (std::vector<float>{25, 150}),
        rowWidths(
            errata,
            50,
            {{.width = 200, .flexShrink = 0.5f, .maxWidthPercent = 50},
             {.width = 150, .flexShrink = 0, .paddingRight = 20}}));
  }
}

TEST(YogaTest, flex_shrink_erratum_keeps_growing_line) {
  for (const YGErrata errata :
       {defaultErrata(), kDefaultErrataWithContentBox}) {
    EXPECT_EQ(
        (std::vector<float>{110, 40}),
        rowWidths(
            errata,
            150,
            {{.flexGrow = 1, .minWidth = 40},
             {.flexGrow = 2, .paddingRight = 10, .maxWidth = 40}}));
  }
}
