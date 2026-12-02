/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>
#include <yoga/algorithm/grid/AutoPlacement.h>
#include <yoga/algorithm/grid/GridLayout.h>
#include <yoga/node/Node.h>
#include <yoga/style/GridTrackSize.h>
#include <yoga/style/StyleLength.h>

using namespace facebook::yoga;

class GridCreateTracksTest : public ::testing::Test {
 protected:
  void SetUp() override {
    gridContainer = new Node();
    gridContainer->style().setDisplay(Display::Grid);
  }

  void TearDown() override {
    delete gridContainer;
  }

  Node* gridContainer{nullptr};

  Node* createGridItem(
      GridLine columnStart = GridLine::auto_(),
      GridLine columnEnd = GridLine::auto_(),
      GridLine rowStart = GridLine::auto_(),
      GridLine rowEnd = GridLine::auto_()) {
    auto item = new Node();
    item->style().setGridColumnStart(columnStart);
    item->style().setGridColumnEnd(columnEnd);
    item->style().setGridRowStart(rowStart);
    item->style().setGridRowEnd(rowEnd);
    gridContainer->insertChild(item, gridContainer->getChildren().size());
    return item;
  }
};

TEST_F(GridCreateTracksTest, only_explicit_tracks) {
  std::vector<GridTrackSize> columns = {
      GridTrackSize::length(100.0f), GridTrackSize::length(150.0f)};
  std::vector<GridTrackSize> rows = {
      GridTrackSize::length(80.0f), GridTrackSize::fr(1.0f)};

  gridContainer->style().setGridTemplateColumns(std::move(columns));
  gridContainer->style().setGridTemplateRows(std::move(rows));

  createGridItem(
      GridLine::fromInteger(1),
      GridLine::fromInteger(2),
      GridLine::fromInteger(1),
      GridLine::fromInteger(2));
  createGridItem(
      GridLine::fromInteger(2),
      GridLine::fromInteger(3),
      GridLine::fromInteger(2),
      GridLine::fromInteger(3));

  auto autoPlacementResult =
      ResolvedAutoPlacement::resolveGridItemPlacements(gridContainer);
  GridTracks tracks = createGridTracks(gridContainer, autoPlacementResult);

  EXPECT_EQ(tracks.columnTracks.size(), 2);
  EXPECT_TRUE(tracks.columnTracks[0].trackSize.minSizingFunction.isPoints());
  EXPECT_TRUE(tracks.columnTracks[1].trackSize.minSizingFunction.isPoints());

  EXPECT_EQ(tracks.rowTracks.size(), 2);
  EXPECT_TRUE(tracks.rowTracks[0].trackSize.minSizingFunction.isPoints());
  EXPECT_TRUE(tracks.rowTracks[1].trackSize.maxSizingFunction.isStretch());
}

TEST_F(GridCreateTracksTest, implicit_tracks_after_explicit_grid) {
  std::vector<GridTrackSize> columns = {
      GridTrackSize::length(100.0f), GridTrackSize::length(150.0f)};

  gridContainer->style().setGridTemplateColumns(std::move(columns));

  createGridItem(
      GridLine::fromInteger(1),
      GridLine::fromInteger(5),
      GridLine::fromInteger(1),
      GridLine::fromInteger(2));

  auto autoPlacementResult =
      ResolvedAutoPlacement::resolveGridItemPlacements(gridContainer);
  GridTracks tracks = createGridTracks(gridContainer, autoPlacementResult);

  EXPECT_EQ(tracks.columnTracks.size(), 4);

  EXPECT_TRUE(tracks.columnTracks[0].trackSize.minSizingFunction.isPoints());
  EXPECT_TRUE(tracks.columnTracks[1].trackSize.minSizingFunction.isPoints());

  EXPECT_TRUE(tracks.columnTracks[2].trackSize.minSizingFunction.isAuto());
  EXPECT_TRUE(tracks.columnTracks[3].trackSize.minSizingFunction.isAuto());
}

TEST_F(
    GridCreateTracksTest,
    implicit_tracks_before_explicit_grid_negative_indices) {
  std::vector<GridTrackSize> columns = {
      GridTrackSize::length(20.0f),
      GridTrackSize::length(20.0f),
      GridTrackSize::length(20.0f)};

  gridContainer->style().setGridTemplateColumns(std::move(columns));

  createGridItem(GridLine::fromInteger(-5), GridLine::fromInteger(-4));

  auto autoPlacementResult =
      ResolvedAutoPlacement::resolveGridItemPlacements(gridContainer);
  GridTracks tracks = createGridTracks(gridContainer, autoPlacementResult);

  EXPECT_EQ(tracks.columnTracks.size(), 4);

  EXPECT_TRUE(tracks.columnTracks[0].trackSize.minSizingFunction.isAuto());
}

TEST_F(GridCreateTracksTest, implicit_tracks_before_and_after) {
  std::vector<GridTrackSize> columns = {
      GridTrackSize::length(100.0f), GridTrackSize::fr(1.0f)};

  // creates 3 grid lines 1, 2, 3
  gridContainer->style().setGridTemplateColumns(std::move(columns));
  // -4 index = 0 index. 1 new track before. and 5 index = 1 new track after.
  // total 5 tracks
  createGridItem(GridLine::fromInteger(-4), GridLine::fromInteger(5));

  auto autoPlacementResult =
      ResolvedAutoPlacement::resolveGridItemPlacements(gridContainer);
  GridTracks tracks = createGridTracks(gridContainer, autoPlacementResult);

  EXPECT_EQ(tracks.columnTracks.size(), 5);
  EXPECT_EQ(tracks.columnTracks[0].trackSize, GridTrackSize::auto_());
  EXPECT_TRUE(tracks.columnTracks[1].trackSize.minSizingFunction.isPoints());
  EXPECT_TRUE(tracks.columnTracks[2].trackSize.maxSizingFunction.isStretch());
  EXPECT_EQ(tracks.columnTracks[3].trackSize, GridTrackSize::auto_());
  EXPECT_EQ(tracks.columnTracks[4].trackSize, GridTrackSize::auto_());
}

TEST_F(GridCreateTracksTest, no_explicit_tracks_only_implicit) {
  createGridItem();
  createGridItem();
  createGridItem();

  auto autoPlacementResult =
      ResolvedAutoPlacement::resolveGridItemPlacements(gridContainer);
  GridTracks tracks = createGridTracks(gridContainer, autoPlacementResult);

  for (const auto& track : tracks.columnTracks) {
    EXPECT_TRUE(track.trackSize.minSizingFunction.isAuto());
  }

  for (const auto& track : tracks.rowTracks) {
    EXPECT_TRUE(track.trackSize.minSizingFunction.isAuto());
  }
}

TEST_F(GridCreateTracksTest, empty_grid_no_items) {
  std::vector<GridTrackSize> columns = {
      GridTrackSize::length(100.0f), GridTrackSize::length(150.0f)};

  gridContainer->style().setGridTemplateColumns(std::move(columns));

  auto autoPlacementResult =
      ResolvedAutoPlacement::resolveGridItemPlacements(gridContainer);
  GridTracks tracks = createGridTracks(gridContainer, autoPlacementResult);
  EXPECT_EQ(tracks.columnTracks.size(), 2);
}

TEST_F(GridCreateTracksTest, large_span_creating_many_implicit_tracks) {
  createGridItem(GridLine::auto_(), GridLine::span(10));

  auto autoPlacementResult =
      ResolvedAutoPlacement::resolveGridItemPlacements(gridContainer);
  GridTracks tracks = createGridTracks(gridContainer, autoPlacementResult);

  EXPECT_EQ(tracks.columnTracks.size(), 10);

  for (const auto& track : tracks.columnTracks) {
    EXPECT_TRUE(track.trackSize.minSizingFunction.isAuto());
  }
}
