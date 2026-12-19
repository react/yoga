/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <bit>
#include <cmath>
#include <cstdint>

#include <gtest/gtest.h>
#include <yoga/style/Style.h>

namespace facebook::yoga {

#if defined(__LP64__) || defined(_WIN64)
static_assert(sizeof(Style) <= 160, "Style grew. Was this intended?");
#endif

TEST(Style, computed_padding_is_floored) {
  yoga::Style style;
  style.setPadding(Edge::All, StyleLength::points(-1.0f));
  auto paddingStart = style.computeInlineStartPadding(
      FlexDirection::Row, Direction::LTR, 0.0f /*widthSize*/);
  ASSERT_EQ(paddingStart, 0.0f);
}

TEST(Style, computed_border_is_floored) {
  yoga::Style style;
  style.setBorder(Edge::All, StyleLength::points(-1.0f));
  auto borderStart =
      style.computeInlineStartBorder(FlexDirection::Row, Direction::LTR);
  ASSERT_EQ(borderStart, 0.0f);
}

TEST(Style, computed_gap_is_floored) {
  yoga::Style style;
  style.setGap(Gutter::Column, StyleLength::points(-1.0f));
  auto gapBetweenColumns = style.computeGapForAxis(FlexDirection::Row, 0.0);
  ASSERT_EQ(gapBetweenColumns, 0.0f);
}

TEST(Style, clearing_one_edge_keeps_the_others) {
  yoga::Style style;
  style.setPadding(Edge::Left, StyleLength::points(5.0f));
  style.setPadding(Edge::Top, StyleLength::points(3.0f));
  style.setBorder(Edge::Left, StyleLength::points(2.0f));
  style.setBorder(Edge::Top, StyleLength::points(1.0f));
  style.setPosition(Edge::Left, StyleLength::points(4.0f));
  style.setPosition(Edge::Top, StyleLength::points(6.0f));
  style.setPadding(Edge::Left, StyleLength::undefined());
  style.setBorder(Edge::Left, StyleLength::undefined());
  style.setPosition(Edge::Left, StyleLength::undefined());

  EXPECT_EQ(
      style.computeFlexStartPadding(
          FlexDirection::Column, Direction::LTR, 0.0f),
      3.0f);
  EXPECT_EQ(
      style.computeFlexStartBorder(FlexDirection::Column, Direction::LTR),
      1.0f);
  EXPECT_EQ(
      style.computeFlexStartPosition(
          FlexDirection::Column, Direction::LTR, 0.0f),
      6.0f);
  EXPECT_FALSE(style.horizontalInsetsDefined());
  EXPECT_TRUE(style.verticalInsetsDefined());
  EXPECT_EQ(
      style.computeFlexStartPaddingAndBorder(
          FlexDirection::Row, Direction::LTR, 0.0f),
      0.0f);

  style.setPadding(Edge::Top, StyleLength::undefined());
  style.setBorder(Edge::Top, StyleLength::undefined());
  style.setPosition(Edge::Top, StyleLength::undefined());

  EXPECT_FALSE(style.hasPaddingOrBorder());
  EXPECT_FALSE(style.verticalInsetsDefined());
  EXPECT_EQ(
      style.computeFlexStartPaddingAndBorder(
          FlexDirection::Column, Direction::LTR, 0.0f),
      0.0f);
}

TEST(Style, each_kind_of_edge_applies_alone) {
  yoga::Style paddingOnly;
  paddingOnly.setPadding(Edge::Left, StyleLength::points(5.0f));
  EXPECT_TRUE(paddingOnly.hasPaddingOrBorder());
  EXPECT_EQ(
      paddingOnly.computeFlexStartPaddingAndBorder(
          FlexDirection::Row, Direction::LTR, 0.0f),
      5.0f);

  yoga::Style borderOnly;
  borderOnly.setBorder(Edge::Left, StyleLength::points(2.0f));
  EXPECT_TRUE(borderOnly.hasPaddingOrBorder());
  EXPECT_EQ(
      borderOnly.computeFlexStartPaddingAndBorder(
          FlexDirection::Row, Direction::LTR, 0.0f),
      2.0f);
  EXPECT_EQ(borderOnly.computeBorderForAxis(FlexDirection::Row), 2.0f);

  yoga::Style autoPositionOnly;
  autoPositionOnly.setPosition(Edge::Start, StyleLength::ofAuto());
  EXPECT_TRUE(autoPositionOnly.isInlineStartPositionAuto(
      FlexDirection::Row, Direction::LTR));
  EXPECT_TRUE(autoPositionOnly.isInlineStartPositionDefined(
      FlexDirection::Row, Direction::LTR));

  yoga::Style autoMarginOnly;
  autoMarginOnly.setMargin(Edge::Start, StyleLength::ofAuto());
  EXPECT_TRUE(autoMarginOnly.inlineStartMarginIsAuto(
      FlexDirection::Row, Direction::LTR));
  EXPECT_TRUE(
      autoMarginOnly.flexStartMarginIsAuto(FlexDirection::Row, Direction::LTR));
  EXPECT_FALSE(
      autoMarginOnly.inlineEndMarginIsAuto(FlexDirection::Row, Direction::LTR));
  EXPECT_FALSE(
      autoMarginOnly.flexEndMarginIsAuto(FlexDirection::Row, Direction::LTR));

  yoga::Style percentMarginOnly;
  percentMarginOnly.setMargin(Edge::Top, StyleLength::percent(10.0f));
  EXPECT_TRUE(percentMarginOnly.hasPercentMargin());
  EXPECT_TRUE(percentMarginOnly.resolvesAgainstOwnerWidth());
}

TEST(Style, computed_margin_is_not_floored) {
  yoga::Style style;
  style.setMargin(Edge::All, StyleLength::points(-1.0f));
  auto marginStart = style.computeInlineStartMargin(
      FlexDirection::Row, Direction::LTR, 0.0f /*widthSize*/);
  ASSERT_EQ(marginStart, -1.0f);
}

TEST(Style, calc_resolves_to_points_plus_percentage) {
  ASSERT_EQ(StyleLength::calc(5.0f, 50.0f).resolve(200.0f), FloatOptional{105});
  ASSERT_EQ(
      StyleLength::calc(-180.0f, 50.0f).resolve(200.0f), FloatOptional{-80});
  ASSERT_EQ(
      StyleSizeLength::calc(5.0f, 50.0f).resolve(200.0f), FloatOptional{105});
  ASSERT_TRUE(StyleLength::calc(5.0f, 0.0f).resolve(YGUndefined).isUndefined());
}

TEST(Style, calc_size_is_floored) {
  ASSERT_EQ(
      StyleSizeLength::calc(-180.0f, 50.0f).resolve(200.0f), FloatOptional{0});
}

TEST(Style, calc_has_two_terms_and_no_single_value) {
  const auto length = StyleLength::calc(5.0f, 50.0f);
  ASSERT_EQ(length.calcPoints(), 5.0f);
  ASSERT_EQ(length.calcPercent(), 50.0f);
  ASSERT_TRUE(length.value().isUndefined());
  ASSERT_TRUE(length.hasPercentage());
  ASSERT_FALSE(length.isPercent());
}

TEST(Style, calc_preserves_negative_zero_percentage) {
  const auto length = StyleLength::calc(5.0f, -0.0f);
  const auto size = StyleSizeLength::calc(5.0f, -0.0f);

  EXPECT_TRUE(std::signbit(length.calcPercent()));
  EXPECT_TRUE(std::signbit(size.calcPercent()));
  EXPECT_EQ(length, StyleLength::calc(5.0f, 0.0f));
  EXPECT_EQ(size, StyleSizeLength::calc(5.0f, 0.0f));
}

TEST(Style, calc_rejects_nan_with_unit_tag_payload) {
  const float nan = std::bit_cast<float>(uint32_t{0xFFFF'FFF9});
  EXPECT_TRUE(StyleLength::calc(5.0f, nan).isUndefined());
  EXPECT_TRUE(StyleSizeLength::calc(5.0f, nan).isUndefined());
}

TEST(Style, calc_equality_compares_both_terms) {
  ASSERT_NE(StyleLength::calc(5.0f, 50.0f), StyleLength::calc(5.0f, 60.0f));
  ASSERT_NE(StyleLength::calc(5.0f, 50.0f), StyleLength::calc(6.0f, 50.0f));
  ASSERT_FALSE(inexactEquals(
      StyleLength::calc(5.0f, 50.0f), StyleLength::calc(5.0f, 60.0f)));
  ASSERT_TRUE(inexactEquals(
      StyleLength::calc(5.0f, 50.0f), StyleLength::calc(5.0f, 50.0f)));
}

TEST(Style, length_stored_over_calc_reads_and_resolves_as_itself) {
  yoga::Style style;
  // Non-integer values are stored in the buffer, where the calc was
  style.setMargin(Edge::Left, StyleLength::calc(5.0f, 50.0f));
  style.setMargin(Edge::Left, StyleLength::percent(12.5f));
  style.setMinDimension(Dimension::Width, StyleSizeLength::calc(5.0f, 50.0f));
  style.setMinDimension(Dimension::Width, StyleSizeLength::points(2.5f));

  ASSERT_EQ(style.margin(Edge::Left), StyleLength::percent(12.5f));
  ASSERT_EQ(
      style.computeInlineStartMargin(FlexDirection::Row, Direction::LTR, 200),
      25.0f);
  ASSERT_EQ(
      style.minDimension(Dimension::Width), StyleSizeLength::points(2.5f));
  ASSERT_EQ(
      style.resolvedMinDimension(
          Direction::LTR, Dimension::Width, 200.0f, 200.0f),
      FloatOptional{2.5f});
}

} // namespace facebook::yoga
