/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>

#include <capture/NodeToString.h>

namespace facebook::yoga {

using nlohmann::json;

TEST(NodeToString, calc_lengths_keep_both_terms) {
  YGNodeRef node = YGNodeNew();
  YGNodeStyleSetFlexBasisCalc(node, 1, 10);
  YGNodeStyleSetMarginCalc(node, YGEdgeLeft, 2, 20);
  YGNodeStyleSetPaddingCalc(node, YGEdgeTop, 3, 30);
  YGNodeStyleSetPositionCalc(node, YGEdgeRight, -4, 40);
  YGNodeStyleSetGapCalc(node, YGGutterRow, 5, 50);
  YGNodeStyleSetWidthCalc(node, -6, 60);
  YGNodeStyleSetHeightCalc(node, 7, 70);
  YGNodeStyleSetMinWidthCalc(node, 8, 80);
  YGNodeStyleSetMinHeightCalc(node, 9, 90);
  YGNodeStyleSetMaxWidthCalc(node, 10, 100);
  YGNodeStyleSetMaxHeightCalc(node, 11, 110);
  YGNodeStyleSetMarginPercent(node, YGEdgeRight, 12);
  YGNodeStyleSetBorder(node, YGEdgeBottom, 13);

  json j;
  SerializedMeasureFuncMap measureFuncs;
  serializeTree(j, measureFuncs, node, PrintOptions::Style);

  const auto calc = [](float points, float percent) {
    return json{{"points", points}, {"percent", percent}, {"unit", "calc"}};
  };
  EXPECT_EQ(
      (json{
          {"flex-basis", calc(1, 10)},
          {"margin-left", calc(2, 20)},
          {"padding-top", calc(3, 30)},
          {"position-right", calc(-4, 40)},
          {"row-gap", calc(5, 50)},
          {"width", calc(-6, 60)},
          {"height", calc(7, 70)},
          {"min-width", calc(8, 80)},
          {"min-height", calc(9, 90)},
          {"max-width", calc(10, 100)},
          {"max-height", calc(11, 110)},
          {"margin-right", {{"value", 12}, {"unit", "pct"}}},
          {"border-bottom", {{"value", 13}, {"unit", "px"}}},
      }),
      j["tree"]["style"]);

  YGNodeFree(node);
}

} // namespace facebook::yoga
