/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>
#include <yoga/algorithm/MeasureTraits.h>
#include <yoga/node/Node.h>

#include <algorithm>
#include <cmath>
#include <thread>

namespace {

struct Text {
  float width;
  float lineHeight;
  int measureCount = 0;
};

YGSize measureText(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float height,
    YGMeasureMode heightMode) {
  auto* text = static_cast<Text*>(YGNodeGetContext(node));
  text->measureCount++;
  const float available = widthMode == YGMeasureModeUndefined ? 1e6f : width;
  const float lines = available <= 0 || available >= text->width
      ? 1
      : std::ceil(text->width / available);
  const float measuredWidth = widthMode == YGMeasureModeExactly
      ? width
      : std::min(text->width, available);
  float measuredHeight = lines * text->lineHeight;
  if (heightMode == YGMeasureModeExactly) {
    measuredHeight = height;
  } else if (heightMode == YGMeasureModeAtMost) {
    measuredHeight = std::min(measuredHeight, height);
  }
  return {measuredWidth, measuredHeight};
}

YGNodeRef addNode(YGNodeRef owner, YGConfigRef config = nullptr) {
  auto node = config != nullptr ? YGNodeNewWithConfig(config) : YGNodeNew();
  if (owner != nullptr) {
    YGNodeInsertChild(owner, node, YGNodeGetChildCount(owner));
  }
  return node;
}

YGNodeRef addText(YGNodeRef owner, Text& text, YGConfigRef config = nullptr) {
  auto node = addNode(owner, config);
  YGNodeSetContext(node, &text);
  YGNodeSetMeasureFunc(node, measureText);
  return node;
}

// A column with rows that each hold one text
struct List {
  explicit List(float rowPadding = 0) {
    root = addNode(nullptr);
    for (size_t i = 0; i < 3; i++) {
      rows[i] = addNode(root);
      YGNodeStyleSetFlexDirection(rows[i], YGFlexDirectionRow);
      YGNodeStyleSetPadding(rows[i], YGEdgeAll, rowPadding);
      texts[i] = addText(rows[i], content[i]);
    }
  }
  ~List() {
    YGNodeFreeRecursive(root);
  }
  void layout() {
    YGNodeCalculateLayout(root, 100, YGUndefined, YGDirectionLTR);
  }

  Text content[3] = {{50, 10}, {150, 10}, {20, 10}};
  YGNodeRef root;
  YGNodeRef rows[3];
  YGNodeRef texts[3];
};

} // namespace

TEST(MeasureReuseTest, change_of_the_size_moves_the_nodes_that_follow) {
  List list(1.3f);
  list.layout();
  EXPECT_EQ(YGNodeLayoutGetHeight(list.rows[1]), 22);

  list.content[1].lineHeight = 15.4f;
  YGNodeMarkDirty(list.texts[1]);
  list.layout();

  List fresh(1.3f);
  fresh.content[1].lineHeight = 15.4f;
  fresh.layout();

  EXPECT_EQ(
      YGNodeLayoutGetHeight(list.root), YGNodeLayoutGetHeight(fresh.root));
  for (size_t i = 0; i < 3; i++) {
    EXPECT_EQ(
        YGNodeLayoutGetTop(list.rows[i]), YGNodeLayoutGetTop(fresh.rows[i]));
    EXPECT_EQ(
        YGNodeLayoutGetHeight(list.rows[i]),
        YGNodeLayoutGetHeight(fresh.rows[i]));
    EXPECT_EQ(
        YGNodeLayoutGetHeight(list.texts[i]),
        YGNodeLayoutGetHeight(fresh.texts[i]));
  }
}

TEST(MeasureReuseTest, style_change_reaches_the_owner_when_the_size_stays) {
  List list;
  list.layout();

  // The margin does not have an effect on the size that the text measures
  YGNodeStyleSetMargin(list.texts[0], YGEdgeTop, 7);
  list.layout();

  EXPECT_EQ(YGNodeLayoutGetTop(list.texts[0]), 7);
  EXPECT_EQ(YGNodeLayoutGetHeight(list.rows[0]), 17);
  EXPECT_EQ(YGNodeLayoutGetTop(list.rows[1]), 17);
}

TEST(MeasureReuseTest, content_that_overflowed_is_measured_in_its_own_size) {
  Text content{97, 24};
  auto root = addNode(nullptr);
  YGNodeStyleSetWidth(root, 19);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetJustifyContent(root, YGJustifyCenter);
  auto container = addNode(root);
  YGNodeStyleSetPadding(container, YGEdgeHorizontal, 14);
  auto text = addText(container, content);
  auto item = addNode(container);
  YGNodeStyleSetWidth(item, 4);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetWidth(container), 32);
  EXPECT_EQ(YGNodeLayoutGetWidth(text), 4);
  EXPECT_EQ(YGNodeLayoutGetHeight(text), 600);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, minimum_size_above_the_maximum_size) {
  Text content{263, 18};
  auto root = addNode(nullptr);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  auto container = addNode(root);
  auto item = addNode(container);
  YGNodeStyleSetMinHeight(item, 73);
  YGNodeStyleSetMaxHeight(item, 14);
  YGNodeStyleSetFlexShrink(item, 1);
  auto text = addText(item, content);
  YGNodeStyleSetHeight(text, 52);

  YGNodeCalculateLayout(root, 385, 523, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetHeight(item), 73);
  EXPECT_EQ(YGNodeLayoutGetHeight(container), 73);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, item_that_grows_to_fill_a_part_of_a_fit_size) {
  auto config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataStretchFlexBasis);
  Text content{50, 20};
  auto root = addNode(nullptr, config);
  auto container = addNode(root, config);
  auto inner = addNode(container, config);
  YGNodeStyleSetAlignSelf(inner, YGAlignFlexStart);
  auto text = addText(inner, content, config);
  YGNodeStyleSetFlexGrow(text, 0.5f);

  YGNodeCalculateLayout(root, 100, 100, YGDirectionLTR);
  const float height = YGNodeLayoutGetHeight(inner);
  YGNodeFreeRecursive(root);

  // The text takes half of the free space in 100, and again in the answer, 60
  EXPECT_EQ(height, 40);
  YGConfigFree(config);
}

TEST(MeasureReuseTest, no_space_hides_the_size_of_the_content) {
  auto root = addNode(nullptr);
  YGNodeStyleSetWidth(root, 0);
  YGNodeStyleSetAlignItems(root, YGAlignCenter);
  auto container = addNode(root);
  auto row = addNode(container);
  YGNodeStyleSetAlignItems(row, YGAlignFlexStart);
  auto item = addNode(row);
  YGNodeStyleSetWidth(item, 268);
  YGNodeStyleSetHeight(item, 23);
  auto wide = addNode(container);
  YGNodeStyleSetWidth(wide, 38);
  YGNodeStyleSetHeight(wide, 10);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetWidth(container), 38);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, growing_item_with_an_exact_and_an_inexact_cross_size) {
  auto config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataStretchFlexBasis);
  Text content{60, 20};
  auto root = addNode(nullptr, config);
  auto row = addNode(root, config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  auto outer = addNode(row, config);
  auto inner = addNode(outer, config);
  auto growing = addNode(inner, config);
  YGNodeStyleSetFlexGrow(growing, 1);
  addText(growing, content, config);

  YGNodeCalculateLayout(root, 440, 800, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetHeight(outer), 20);
  EXPECT_EQ(YGNodeLayoutGetHeight(inner), 20);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(MeasureReuseTest, flex_basis_of_an_item_that_grows_in_an_exact_size) {
  Text first{21, 22};
  Text second{139, 17};
  auto root = addNode(nullptr);
  auto outer = addNode(root);
  YGNodeStyleSetPositionType(outer, YGPositionTypeAbsolute);
  YGNodeStyleSetMaxWidth(outer, 9);
  auto inner = addNode(outer);
  addText(inner, first);
  auto growing = addText(inner, second);
  YGNodeStyleSetFlex(growing, 1);
  YGNodeStyleSetFlexShrink(growing, 1);

  YGNodeCalculateLayout(root, 66, 150, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetHeight(inner), 66);
  EXPECT_EQ(YGNodeLayoutGetHeight(growing), 0);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, two_trees_read_the_traits_of_a_shared_node) {
  using namespace facebook::yoga;
  for (uint32_t i = 1; i <= 100; i++) {
    auto root = YGNodeNew();
    auto shared = addNode(root);
    auto item = addNode(shared);
    YGNodeStyleSetWidthPercent(item, 50);
    YGNodeCalculateLayout(root, 100, 100, YGDirectionLTR);
    auto clone = YGNodeClone(root);

    uint8_t traits = 0;
    uint8_t cloneTraits = 0;
    std::thread first([&] { traits = measureTraits(resolveRef(root), i); });
    std::thread second(
        [&] { cloneTraits = measureTraits(resolveRef(clone), i + 1000); });
    first.join();
    second.join();

    EXPECT_EQ(traits, kDependsOnWidth);
    EXPECT_EQ(cloneTraits, kDependsOnWidth);
    YGNodeFree(clone);
    YGNodeFreeRecursive(root);
  }
}

namespace {

// Keeps its aspect ratio, so a larger width also makes it higher
YGSize measureImage(
    YGNodeConstRef /*node*/,
    float width,
    YGMeasureMode widthMode,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  const float imageWidth = widthMode == YGMeasureModeExactly ? width
      : widthMode == YGMeasureModeAtMost ? std::min(width, 50.0f)
                                         : 50.0f;
  return {imageWidth, imageWidth};
}

} // namespace

TEST(MeasureReuseTest, image_stretched_to_the_width_of_a_sibling) {
  auto root = addNode(nullptr);
  auto outer = addNode(root);
  YGNodeStyleSetPositionType(outer, YGPositionTypeAbsolute);
  auto container = addNode(outer);
  auto image = addNode(container);
  YGNodeSetMeasureFunc(image, measureImage);
  auto wide = addNode(container);
  YGNodeStyleSetWidth(wide, 200);
  YGNodeStyleSetHeight(wide, 10);

  YGNodeCalculateLayout(root, 300, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetWidth(image), 200);
  EXPECT_EQ(YGNodeLayoutGetHeight(image), 200);
  EXPECT_EQ(YGNodeLayoutGetTop(wide), 200);
  EXPECT_EQ(YGNodeLayoutGetHeight(container), 210);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, traits_of_a_clean_node_are_from_after_its_last_change) {
  using namespace facebook::yoga;
  auto root = addNode(nullptr);
  // Has a fixed size, so that layout does not ask for its traits
  auto container = addNode(root);
  YGNodeStyleSetWidth(container, 50);
  YGNodeStyleSetHeight(container, 50);
  auto item = addNode(container);
  YGNodeStyleSetWidth(item, 10);
  YGNodeCalculateLayout(root, 100, 100, YGDirectionLTR);
  EXPECT_EQ(measureTraits(resolveRef(container), 1), 0);

  YGNodeStyleSetWidthPercent(item, 50);
  YGNodeCalculateLayout(root, 100, 100, YGDirectionLTR);
  EXPECT_FALSE(YGNodeIsDirty(container));
  EXPECT_EQ(measureTraits(resolveRef(container), 2), kDependsOnWidth);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, text_that_flexes_from_a_basis_in_nested_containers) {
  auto config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataAll);
  Text content{44, 10};
  Text sibling{271, 12};
  auto root = addNode(nullptr, config);
  auto row = addNode(root, config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  auto column = addNode(row, config);
  auto inner = addNode(column, config);
  auto text = addText(inner, content, config);
  YGNodeStyleSetFlex(text, 1);
  YGNodeStyleSetFlexShrink(text, 0.5f);
  addText(row, sibling, config);

  YGNodeCalculateLayout(root, 354, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetHeight(row), 12);
  EXPECT_EQ(YGNodeLayoutGetHeight(inner), 0);
  EXPECT_EQ(YGNodeLayoutGetHeight(text), 0);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(MeasureReuseTest, flex_basis_in_a_row_that_is_sized_by_its_content) {
  Text content{200, 10};
  auto root = addNode(nullptr);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  auto outer = addNode(root);
  YGNodeStyleSetPositionType(outer, YGPositionTypeAbsolute);
  auto row = addNode(outer);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  auto inner = addNode(row);
  YGNodeStyleSetFlexDirection(inner, YGFlexDirectionRow);
  auto text = addText(inner, content);
  YGNodeStyleSetFlex(text, 1);
  YGNodeStyleSetFlexShrink(text, 0.5f);

  YGNodeCalculateLayout(root, 425, 675, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetWidth(outer), 200);
  EXPECT_EQ(YGNodeLayoutGetWidth(inner), 0);
  EXPECT_EQ(YGNodeLayoutGetWidth(text), 0);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, aspect_ratio_in_a_box_that_is_sized_by_its_content) {
  Text content{258, 11};
  Text sibling{33, 5};
  auto root = addNode(nullptr);
  auto list = addNode(root);
  auto row = addNode(list);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetWidth(row, 33);
  auto box = addNode(row);
  auto item = addText(box, content);
  YGNodeStyleSetAlignSelf(item, YGAlignFlexStart);
  YGNodeStyleSetAspectRatio(item, 1.5f);
  auto second = addText(list, sibling);

  YGNodeCalculateLayout(root, 259, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetHeight(item), 27);
  EXPECT_EQ(YGNodeLayoutGetTop(second), 27);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, percent_offset_in_the_baseline_of_a_row) {
  Text first{10, 16};
  Text second{168, 10};
  auto root = addNode(nullptr);
  auto list = addNode(root);
  auto row = addNode(list);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(row, YGAlignBaseline);
  addText(row, first);
  auto box = addNode(row);
  auto moved = addText(box, second);
  YGNodeStyleSetPositionPercent(moved, YGEdgeBottom, 50);

  YGNodeCalculateLayout(root, 498, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetHeight(row), 24);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, baseline_of_an_item_in_display_contents) {
  Text first{76, 24};
  Text second{114, 21};
  auto root = addNode(nullptr);
  auto list = addNode(root);
  auto row = addNode(list);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(row, YGAlignBaseline);
  auto contents = addNode(row);
  YGNodeStyleSetDisplay(contents, YGDisplayContents);
  YGNodeStyleSetAlignSelf(contents, YGAlignFlexStart);
  auto box = addNode(contents);
  auto inner = addNode(box);
  YGNodeStyleSetFlexDirection(inner, YGFlexDirectionRow);
  addNode(inner);
  addText(inner, first);
  auto sibling = addText(row, second);

  YGNodeCalculateLayout(root, 483, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetTop(box), 21);
  EXPECT_EQ(YGNodeLayoutGetTop(sibling), 0);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, baseline_of_an_item_that_wraps) {
  Text first{100, 20};
  Text second{100, 17};
  auto root = addNode(nullptr);
  auto list = addNode(root);
  auto row = addNode(list);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(row, YGAlignBaseline);
  auto item = addNode(row);
  YGNodeStyleSetFlexDirection(item, YGFlexDirectionRow);
  YGNodeStyleSetFlex(item, 1);
  YGNodeStyleSetFlexWrap(item, YGWrapWrap);
  auto wide = addText(item, first);
  YGNodeStyleSetMinWidth(wide, 165);
  addText(row, second);

  YGNodeCalculateLayout(root, 150, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetHeight(row), 20);
  YGNodeFreeRecursive(root);
}

TEST(MeasureReuseTest, content_that_filled_its_space_gets_more_space) {
  Text content{300, 20};
  auto root = addNode(nullptr);
  auto body = addNode(root);
  auto row = addNode(body);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  auto item = addNode(row);
  YGNodeStyleSetFlex(item, 1);
  addText(item, content);

  YGNodeCalculateLayout(root, 100, 40, YGDirectionLTR);
  EXPECT_EQ(YGNodeLayoutGetHeight(body), 40);

  YGNodeCalculateLayout(root, 100, 200, YGDirectionLTR);
  EXPECT_EQ(YGNodeLayoutGetHeight(body), 60);
  YGNodeFreeRecursive(root);
}
