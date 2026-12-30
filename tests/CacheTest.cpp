/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>

#include <yoga/Yoga.h>
#include <yoga/algorithm/Cache.h>
#include <yoga/algorithm/SizingMode.h>
#include <yoga/config/Config.h>

namespace facebook::yoga {

class CacheTest : public ::testing::Test {
 protected:
  void SetUp() override {
    config_ = static_cast<yoga::Config*>(YGConfigNew());
  }

  void TearDown() override {
    YGConfigFree(config_);
  }

  bool canReuseWidthAtExactSize(
      SizingMode lastWidthMode,
      float lastAvailableWidth,
      float lastComputedWidth,
      float margin = 0.0f) {
    return canUseCachedMeasurement(
        SizingMode::StretchFit,
        lastComputedWidth + margin,
        SizingMode::StretchFit,
        50.0f,
        lastWidthMode,
        lastAvailableWidth,
        SizingMode::StretchFit,
        50.0f,
        lastComputedWidth,
        50.0f,
        margin,
        0.0f,
        config_);
  }

  yoga::Config* config_ = nullptr;
};

TEST_F(CacheTest, negativeCachedMeasurementDisablesCache) {
  // Cached values with defined-but-negative extents are treated as invalid;
  // both axes must independently invalidate the cache.
  const bool negativeWidth = canUseCachedMeasurement(
      SizingMode::StretchFit,
      100.0f,
      SizingMode::StretchFit,
      50.0f,
      SizingMode::StretchFit,
      100.0f,
      SizingMode::StretchFit,
      50.0f,
      /*lastComputedWidth=*/-1.0f,
      /*lastComputedHeight=*/50.0f,
      0.0f,
      0.0f,
      config_);
  EXPECT_FALSE(negativeWidth);

  const bool negativeHeight = canUseCachedMeasurement(
      SizingMode::StretchFit,
      100.0f,
      SizingMode::StretchFit,
      50.0f,
      SizingMode::StretchFit,
      100.0f,
      SizingMode::StretchFit,
      50.0f,
      /*lastComputedWidth=*/100.0f,
      /*lastComputedHeight=*/-0.5f,
      0.0f,
      0.0f,
      config_);
  EXPECT_FALSE(negativeHeight);
}

TEST_F(CacheTest, identicalSpecsAllowCacheReuse) {
  // Primary cache-hit path: identical mode + available size on both axes
  // means the previously computed measurement can be reused verbatim.
  const bool canUse = canUseCachedMeasurement(
      SizingMode::StretchFit,
      100.0f,
      SizingMode::FitContent,
      50.0f,
      SizingMode::StretchFit,
      100.0f,
      SizingMode::FitContent,
      50.0f,
      /*lastComputedWidth=*/95.0f,
      /*lastComputedHeight=*/45.0f,
      0.0f,
      0.0f,
      config_);

  EXPECT_TRUE(canUse);
}

TEST_F(CacheTest, incompatibleSpecsDisableCache) {
  // Previous run used MaxContent with a computed size of 95; the new run
  // stretches to 200. StretchFit only reuses a cached size when the new
  // inner extent equals the last computed size, which does not hold here,
  // so no compatibility branch applies.
  const bool canUse = canUseCachedMeasurement(
      SizingMode::StretchFit,
      200.0f,
      SizingMode::StretchFit,
      200.0f,
      SizingMode::MaxContent,
      YGUndefined,
      SizingMode::MaxContent,
      YGUndefined,
      /*lastComputedWidth=*/95.0f,
      /*lastComputedHeight=*/95.0f,
      0.0f,
      0.0f,
      config_);

  EXPECT_FALSE(canUse);
}

TEST_F(CacheTest, stretchFitRejectsOverflowingFitContentWidth) {
  EXPECT_FALSE(canReuseWidthAtExactSize(SizingMode::FitContent, 15.0f, 56.0f));
}

TEST_F(CacheTest, stretchFitReusesOverflowingFitContentHeight) {
  EXPECT_TRUE(canUseCachedMeasurement(
      SizingMode::FitContent,
      /*availableWidth=*/60.0f,
      SizingMode::StretchFit,
      /*availableHeight=*/30.0f,
      SizingMode::FitContent,
      /*lastAvailableWidth=*/60.0f,
      SizingMode::FitContent,
      /*lastAvailableHeight=*/20.0f,
      /*lastComputedWidth=*/56.0f,
      /*lastComputedHeight=*/30.0f,
      /*marginRow=*/0.0f,
      /*marginColumn=*/0.0f,
      config_));
}

TEST_F(CacheTest, stretchFitReusesFittingFitContentWidth) {
  EXPECT_TRUE(canReuseWidthAtExactSize(SizingMode::FitContent, 60.0f, 56.0f));
}

TEST_F(CacheTest, stretchFitReusesMatchingMaxContentWidth) {
  EXPECT_TRUE(
      canReuseWidthAtExactSize(SizingMode::MaxContent, YGUndefined, 56.0f));
}

TEST_F(CacheTest, stretchFitMatchingComputedSizeAccountsForMargin) {
  EXPECT_TRUE(
      canReuseWidthAtExactSize(SizingMode::FitContent, 100.0f, 90.0f, 10.0f));
  EXPECT_FALSE(
      canReuseWidthAtExactSize(SizingMode::FitContent, 95.0f, 90.0f, 10.0f));
}

TEST_F(CacheTest, stretchFitReusesFitContentWidthWithinFloatTolerance) {
  EXPECT_TRUE(
      canReuseWidthAtExactSize(SizingMode::FitContent, 56.0f, 56.00005f));
}

TEST_F(CacheTest, maxContentResultStillFitsFitContentRequest) {
  // Cached MaxContent width of 80 fits inside a FitContent request with 120
  // available space, so the previous result remains valid (the max-content
  // size cannot overflow the looser constraint).
  const bool canUse = canUseCachedMeasurement(
      SizingMode::FitContent,
      /*availableWidth=*/120.0f,
      SizingMode::StretchFit,
      /*availableHeight=*/50.0f,
      SizingMode::MaxContent,
      /*lastAvailableWidth=*/YGUndefined,
      SizingMode::StretchFit,
      /*lastAvailableHeight=*/50.0f,
      /*lastComputedWidth=*/80.0f,
      /*lastComputedHeight=*/50.0f,
      0.0f,
      0.0f,
      config_);

  EXPECT_TRUE(canUse);
}

TEST_F(CacheTest, tighterFitContentReusesCacheWhenPreviousResultStillFits) {
  // The 110-point limit excludes the negative margin, so the 80-point
  // measurement from the previous 115-point limit still fits
  const bool canUse = canUseCachedMeasurement(
      SizingMode::FitContent,
      /*availableWidth=*/100.0f,
      SizingMode::StretchFit,
      /*availableHeight=*/50.0f,
      SizingMode::FitContent,
      /*lastAvailableWidth=*/105.0f,
      SizingMode::StretchFit,
      /*lastAvailableHeight=*/50.0f,
      /*lastComputedWidth=*/80.0f,
      /*lastComputedHeight=*/50.0f,
      /*marginRow=*/-10.0f,
      0.0f,
      config_);

  EXPECT_TRUE(canUse);
}

TEST_F(CacheTest, tighterFitContentUsesOuterConstraintsForOrdering) {
  config_->setPointScaleFactor(0.0f);

  EXPECT_TRUE(canUseCachedMeasurement(
      SizingMode::FitContent,
      /*availableWidth=*/100.0f,
      SizingMode::StretchFit,
      /*availableHeight=*/50.0f,
      SizingMode::FitContent,
      /*lastAvailableWidth=*/101.0f,
      SizingMode::StretchFit,
      /*lastAvailableHeight=*/50.0f,
      /*lastComputedWidth=*/10.0f,
      /*lastComputedHeight=*/50.0f,
      /*marginRow=*/-1000000000.0f,
      /*marginColumn=*/0.0f,
      config_));
}

TEST_F(
    CacheTest,
    tighterFitContentInvalidatesCacheWhenPreviousResultOverflows) {
  // Same shape as the previous test but the cached width (120) is larger
  // than the tightened constraint (100). Reusing the measurement would
  // silently overflow the container, so the cache must be discarded.
  const bool canUse = canUseCachedMeasurement(
      SizingMode::FitContent,
      /*availableWidth=*/100.0f,
      SizingMode::StretchFit,
      /*availableHeight=*/50.0f,
      SizingMode::FitContent,
      /*lastAvailableWidth=*/150.0f,
      SizingMode::StretchFit,
      /*lastAvailableHeight=*/50.0f,
      /*lastComputedWidth=*/120.0f,
      /*lastComputedHeight=*/50.0f,
      0.0f,
      0.0f,
      config_);

  EXPECT_FALSE(canUse);
}

TEST_F(CacheTest, pixelGridRoundingMakesSubPixelSpecsEquivalent) {
  // At a point scale factor of 2, both 10.25 and 10.5 snap to 10.5 on the
  // physical pixel grid. Specs that differ by less than one device pixel
  // must be treated as identical so we can reuse the cache; without grid
  // rounding, inexactEquals(10.25, 10.5) is false and the cache would miss.
  config_->setPointScaleFactor(2.0f);

  const bool canUse = canUseCachedMeasurement(
      SizingMode::StretchFit,
      /*availableWidth=*/10.25f,
      SizingMode::StretchFit,
      /*availableHeight=*/20.0f,
      SizingMode::StretchFit,
      /*lastAvailableWidth=*/10.5f,
      SizingMode::StretchFit,
      /*lastAvailableHeight=*/20.0f,
      /*lastComputedWidth=*/10.5f,
      /*lastComputedHeight=*/20.0f,
      0.0f,
      0.0f,
      config_);

  EXPECT_TRUE(canUse);
}

} // namespace facebook::yoga
