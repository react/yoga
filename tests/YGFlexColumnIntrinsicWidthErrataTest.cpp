/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <algorithm>
#include <functional>
#include <vector>

#include <gtest/gtest.h>
#include <yoga/Yoga.h>
#include <yoga/algorithm/CalculateLayout.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>

namespace {

using namespace facebook;

// A config with no errata and one with only this erratum, so that layouts with
// the two differ only by it
struct Configs {
  YGConfigRef cleared = YGConfigNew();
  YGConfigRef legacy = YGConfigNew();

  Configs() {
    YGConfigSetErrata(cleared, YGErrataNone);
    YGConfigSetErrata(legacy, YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight);
  }
  ~Configs() {
    YGConfigFree(cleared);
    YGConfigFree(legacy);
  }
};

struct Measurement {
  float width;
  YGMeasureMode widthMode;
  float height;
  YGMeasureMode heightMode;

  bool operator==(const Measurement& other) const {
    const auto same = [](float a, float b) {
      return a == b || (YGFloatIsUndefined(a) && YGFloatIsUndefined(b));
    };
    return same(width, other.width) && widthMode == other.widthMode &&
        same(height, other.height) && heightMode == other.heightMode;
  }
};

using MeasureLog = std::vector<Measurement>;

// Text 60px wide on one 10px line, which wraps to two lines below that width
YGSize measureText(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float height,
    YGMeasureMode heightMode) {
  static_cast<MeasureLog*>(YGNodeGetContext(node))
      ->push_back({width, widthMode, height, heightMode});
  if (widthMode != YGMeasureModeUndefined && width < 60) {
    return {std::max(width, 30.0f), 20};
  }
  return {60, 10};
}

YGNodeRef text(YGConfigRef config, MeasureLog& log) {
  const auto node = YGNodeNewWithConfig(config);
  YGNodeSetContext(node, &log);
  YGNodeSetMeasureFunc(node, measureText);
  return node;
}

YGNodeRef box(YGConfigRef config, float width, float height) {
  const auto node = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(node, width);
  YGNodeStyleSetHeight(node, height);
  return node;
}

YGNodeRef growingRatioItem(YGConfigRef config) {
  const auto node = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(node, 1);
  YGNodeStyleSetAspectRatio(node, 2);
  return node;
}

YGNodeRef flexStartColumn(
    YGConfigRef config,
    float height,
    std::initializer_list<YGNodeRef> children) {
  const auto node = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(node, height);
  YGNodeStyleSetAlignItems(node, YGAlignFlexStart);
  for (const auto child : children) {
    YGNodeInsertChild(node, child, YGNodeGetChildCount(node));
  }
  return node;
}

void appendLayout(YGNodeRef node, std::vector<float>& out) {
  out.insert(
      out.end(),
      {YGNodeLayoutGetLeft(node),
       YGNodeLayoutGetTop(node),
       YGNodeLayoutGetWidth(node),
       YGNodeLayoutGetHeight(node)});
  for (size_t i = 0; i < YGNodeGetChildCount(node); i++) {
    appendLayout(YGNodeGetChild(node, i), out);
  }
}

std::vector<float> layoutOf(YGNodeRef node) {
  std::vector<float> out;
  appendLayout(node, out);
  return out;
}

// Lays out the tree that `build` makes with each config, in both directions,
// and expects the same geometry and measure calls: the erratum does not reach
// this tree
void expectErratumHasNoEffect(
    const std::function<YGNodeRef(YGConfigRef, MeasureLog&)>& build) {
  Configs configs;
  for (const auto direction : {YGDirectionLTR, YGDirectionRTL}) {
    MeasureLog clearedLog;
    MeasureLog legacyLog;
    const auto cleared = build(configs.cleared, clearedLog);
    const auto legacy = build(configs.legacy, legacyLog);
    YGNodeCalculateLayout(cleared, YGUndefined, YGUndefined, direction);
    YGNodeCalculateLayout(legacy, YGUndefined, YGUndefined, direction);
    EXPECT_EQ(layoutOf(cleared), layoutOf(legacy));
    EXPECT_EQ(clearedLog, legacyLog);
    YGNodeFreeRecursive(cleared);
    YGNodeFreeRecursive(legacy);
  }
}

} // namespace

TEST(YogaTest, intrinsic_column_width_uses_the_columns_config) {
  const auto legacy = YGConfigNew();
  const auto intrinsic = YGConfigNew();
  YGConfigSetErrata(
      intrinsic,
      static_cast<YGErrata>(
          YGConfigGetErrata(legacy) &
          ~YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight));

  const auto column = YGNodeNewWithConfig(legacy);
  YGNodeStyleSetHeight(column, 80);
  const auto ratioItem = YGNodeNewWithConfig(intrinsic);
  YGNodeStyleSetAspectRatio(ratioItem, 2);
  YGNodeStyleSetFlexGrow(ratioItem, 1);
  const auto sibling = YGNodeNewWithConfig(legacy);
  YGNodeStyleSetWidth(sibling, 40);
  YGNodeStyleSetHeight(sibling, 20);
  YGNodeInsertChild(column, ratioItem, 0);
  YGNodeInsertChild(column, sibling, 1);

  YGNodeCalculateLayout(column, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(column));

  YGNodeSetConfig(column, intrinsic);
  YGNodeCalculateLayout(column, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(column));
  EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(ratioItem));

  YGNodeSetConfig(column, legacy);
  YGNodeCalculateLayout(column, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(column));

  YGNodeFreeRecursive(column);
  YGConfigFree(intrinsic);
  YGConfigFree(legacy);
}

TEST(YogaTest, intrinsic_width_is_stable_after_ancestor_alignment_changes) {
  Configs configs;
  const auto build = [&](YGAlign align) {
    const auto inner = flexStartColumn(
        configs.cleared,
        80,
        {growingRatioItem(configs.cleared), box(configs.cleared, 40, 20)});
    const auto middle = YGNodeNewWithConfig(configs.cleared);
    YGNodeStyleSetHeight(middle, 100);
    YGNodeInsertChild(middle, inner, 0);
    const auto root = YGNodeNewWithConfig(configs.cleared);
    YGNodeStyleSetHeight(root, 150);
    YGNodeStyleSetAlignItems(root, align);
    YGNodeInsertChild(root, middle, 0);
    return root;
  };
  for (const auto initial : {YGAlignFlexStart, YGAlignStretch}) {
    SCOPED_TRACE(initial);
    const auto changed =
        initial == YGAlignFlexStart ? YGAlignStretch : YGAlignFlexStart;
    const auto fresh = build(changed);
    const auto warm = build(initial);
    const auto layout = [](YGNodeRef root) {
      YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    };
    layout(fresh);
    layout(warm);
    const auto clone = YGNodeClone(warm);
    YGNodeStyleSetAlignItems(clone, changed);
    layout(clone);
    EXPECT_EQ(layoutOf(fresh), layoutOf(clone));
    YGNodeStyleSetAlignItems(warm, changed);
    layout(warm);
    EXPECT_EQ(layoutOf(fresh), layoutOf(warm));
    EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(warm));
    const auto inner = YGNodeGetChild(YGNodeGetChild(warm, 0), 0);
    layout(inner);
    EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(inner));

    YGNodeFreeRecursive(clone);
    YGNodeFreeRecursive(warm);
    YGNodeFreeRecursive(fresh);
  }
}

TEST(YogaTest, intrinsic_width_uses_config_after_child_cloning) {
  constexpr auto bit = YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight;
  for (const bool initiallyCleared : {false, true}) {
    for (const bool percentSibling : {false, true}) {
      SCOPED_TRACE(initiallyCleared);
      SCOPED_TRACE(percentSibling);
      const auto config = YGConfigNew();
      YGConfigSetErrata(config, initiallyCleared ? YGErrataNone : bit);
      YGConfigSetCloneNodeFunc(
          config,
          [](YGNodeConstRef child,
             YGNodeConstRef owner,
             size_t index) -> YGNodeRef {
            if (index == 0) {
              const auto config =
                  static_cast<YGConfigRef>(YGNodeGetContext(owner));
              YGConfigSetErrata(
                  config,
                  static_cast<YGErrata>(YGConfigGetErrata(config) ^ bit));
            }
            return YGNodeClone(child);
          });
      const auto sibling = box(config, 40, 20);
      const auto root =
          flexStartColumn(config, 80, {growingRatioItem(config), sibling});
      YGNodeSetContext(root, config);
      if (percentSibling) {
        YGNodeStyleSetMaxWidth(root, 200);
        YGNodeStyleSetWidthPercent(sibling, 50);
      }

      const auto clone = YGNodeClone(root);
      // Lay out a fresh tree after the callback has selected its config
      YGNodeCalculateLayout(clone, YGUndefined, YGUndefined, YGDirectionLTR);
      const auto fresh = flexStartColumn(
          config, 80, {growingRatioItem(config), box(config, 40, 20)});
      if (percentSibling) {
        YGNodeStyleSetMaxWidth(fresh, 200);
        YGNodeStyleSetWidthPercent(YGNodeGetChild(fresh, 1), 50);
      }
      YGNodeCalculateLayout(fresh, YGUndefined, YGUndefined, YGDirectionLTR);
      ASSERT_EQ(
          initiallyCleared ? bit : YGErrataNone, YGConfigGetErrata(config));
      EXPECT_EQ(layoutOf(fresh), layoutOf(clone));
      YGNodeCalculateLayout(clone, YGUndefined, YGUndefined, YGDirectionLTR);
      EXPECT_EQ(layoutOf(fresh), layoutOf(clone));

      YGNodeFreeRecursive(fresh);
      YGNodeFreeRecursive(clone);
      YGNodeFreeRecursive(root);
      YGConfigFree(config);
    }
  }
}

TEST(YogaTest, intrinsic_column_preserves_legacy_clone_callback_order) {
  struct Trace {
    int calls = 0;
    YGDirection direction = YGDirectionInherit;
  };
  Trace trace;
  const auto config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataAll);
  YGConfigSetCloneNodeFunc(
      config,
      [](YGNodeConstRef child, YGNodeConstRef owner, size_t) -> YGNodeRef {
        auto* trace = static_cast<Trace*>(YGNodeGetContext(owner));
        trace->calls++;
        trace->direction = YGNodeLayoutGetDirection(owner);
        const auto clone = YGNodeClone(child);
        YGNodeStyleSetWidth(
            clone, trace->direction == YGDirectionRTL ? 80 : 40);
        return clone;
      });

  const auto root = flexStartColumn(config, 80, {box(config, 30, 20)});
  YGNodeSetContext(root, &trace);
  const auto clone = YGNodeClone(root);
  YGNodeCalculateLayout(clone, YGUndefined, YGUndefined, YGDirectionRTL);
  EXPECT_EQ(YGDirectionRTL, trace.direction);
  EXPECT_EQ(1, trace.calls);
  EXPECT_FLOAT_EQ(80, YGNodeLayoutGetWidth(clone));
  EXPECT_FLOAT_EQ(80, YGNodeLayoutGetWidth(YGNodeGetChild(clone, 0)));

  const auto bounded = flexStartColumn(config, 80, {box(config, 40, 20)});
  YGNodeSetContext(bounded, &trace);
  YGNodeStyleSetMaxWidth(bounded, 100);
  YGNodeCalculateLayout(bounded, YGUndefined, YGUndefined, YGDirectionRTL);
  const auto cached = YGNodeClone(bounded);
  YGNodeCalculateLayout(cached, YGUndefined, YGUndefined, YGDirectionRTL);
  EXPECT_EQ(1, trace.calls);
  EXPECT_EQ(YGNodeGetChild(bounded, 0), YGNodeGetChild(cached, 0));
  EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(cached));

  const auto fixedMeasurement = YGNodeClone(bounded);
  yoga::LayoutData data{};
  yoga::calculateLayoutInternal(
      yoga::resolveRef(fixedMeasurement),
      0,
      50,
      yoga::Direction::RTL,
      yoga::SizingMode::FitContent,
      yoga::SizingMode::StretchFit,
      YGUndefined,
      YGUndefined,
      false,
      yoga::LayoutPassReason::kMeasureChild,
      data,
      0,
      1000);
  EXPECT_EQ(1, trace.calls);

  YGNodeFreeRecursive(fixedMeasurement);
  YGNodeFreeRecursive(cached);
  YGNodeFreeRecursive(bounded);
  YGNodeFreeRecursive(clone);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(
    YogaTest,
    intrinsic_column_preserves_the_erratum_with_cloning_or_contents) {
  Configs configs;
  for (const bool contents : {false, true}) {
    SCOPED_TRACE(contents);
    int cloneCalls = 0;
    const auto ratio = growingRatioItem(configs.legacy);
    auto item = ratio;
    if (contents) {
      item = YGNodeNewWithConfig(configs.legacy);
      YGNodeStyleSetDisplay(item, YGDisplayContents);
      YGNodeInsertChild(item, ratio, 0);
    } else {
      YGConfigSetCloneNodeFunc(
          configs.legacy,
          [](YGNodeConstRef child, YGNodeConstRef owner, size_t) {
            ++*static_cast<int*>(YGNodeGetContext(owner));
            return YGNodeClone(child);
          });
    }

    MeasureLog log;
    const auto sibling = YGNodeNewWithConfig(configs.legacy);
    YGNodeSetContext(sibling, &log);
    YGNodeSetMeasureFunc(
        sibling,
        [](YGNodeConstRef node,
           float width,
           YGMeasureMode widthMode,
           float height,
           YGMeasureMode heightMode) {
          static_cast<MeasureLog*>(YGNodeGetContext(node))
              ->push_back({width, widthMode, height, heightMode});
          return YGSize{40, 20};
        });
    const auto root = flexStartColumn(configs.legacy, 80, {item, sibling});
    YGNodeSetContext(root, &cloneCalls);
    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(root));
    EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(ratio));
    EXPECT_EQ(0, cloneCalls);
    EXPECT_EQ(
        (MeasureLog{
            {YGUndefined, YGMeasureModeUndefined, 80, YGMeasureModeAtMost}}),
        log);

    if (!contents) {
      const auto clone = YGNodeClone(root);
      yoga::LayoutData data{};
      auto* node = yoga::resolveRef(clone);
      yoga::calculateLayoutInternal(
          node,
          0,
          50,
          yoga::Direction::LTR,
          yoga::SizingMode::FitContent,
          yoga::SizingMode::StretchFit,
          YGUndefined,
          YGUndefined,
          false,
          yoga::LayoutPassReason::kMeasureChild,
          data,
          0,
          1000);
      EXPECT_FLOAT_EQ(
          0, node->getLayout().measuredDimension(yoga::Dimension::Width));
      EXPECT_EQ(0, cloneCalls);
      YGNodeFreeRecursive(clone);
    }
    YGNodeFreeRecursive(root);
    YGConfigSetCloneNodeFunc(configs.legacy, nullptr);
  }
}

TEST(YogaTest, intrinsic_column_respects_erratum_changed_by_descendant_clone) {
  for (const bool definiteWidthChild : {false, true}) {
    SCOPED_TRACE(definiteWidthChild);
    Configs configs;
    // A descendant that shares the owner's config can change the bit mid-probe
    YGConfigSetCloneNodeFunc(
        configs.cleared,
        [](YGNodeConstRef child, YGNodeConstRef owner, size_t) {
          if (auto* config =
                  static_cast<YGConfigRef>(YGNodeGetContext(owner))) {
            YGConfigSetErrata(
                config, YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight);
          }
          return YGNodeClone(child);
        });
    const auto inner =
        flexStartColumn(configs.cleared, 40, {box(configs.cleared, 40, 20)});
    YGNodeSetContext(inner, configs.cleared);
    if (definiteWidthChild) {
      YGNodeStyleSetWidth(inner, 40);
    }
    const auto root = flexStartColumn(
        configs.cleared, 120, {growingRatioItem(configs.cleared), inner});
    const auto clone = YGNodeClone(root);
    for (int pass = 0; pass < 2; pass++) {
      YGNodeCalculateLayout(clone, YGUndefined, YGUndefined, YGDirectionLTR);
      EXPECT_FLOAT_EQ(160, YGNodeLayoutGetWidth(clone));
    }
    EXPECT_EQ(
        YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight,
        YGConfigGetErrata(configs.cleared));
    YGNodeFreeRecursive(clone);
    YGNodeFreeRecursive(root);
  }
}

TEST(YogaTest, intrinsic_column_resolves_percent_height_after_cloning) {
  const auto config = YGConfigNew();
  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight |
          YGErrataPercentHeightAgainstIndefiniteOwner));
  YGConfigSetCloneNodeFunc(
      config,
      [](YGNodeConstRef child, YGNodeConstRef owner, size_t) -> YGNodeRef {
        YGConfigSetErrata(
            static_cast<YGConfigRef>(YGNodeGetContext(owner)), YGErrataNone);
        return YGNodeClone(child);
      });
  const auto ratioItem = growingRatioItem(config);
  YGNodeStyleSetHeightPercent(ratioItem, 50);
  const auto root =
      flexStartColumn(config, YGUndefined, {ratioItem, box(config, 40, 20)});
  YGNodeStyleSetMaxHeight(root, 100);
  YGNodeSetContext(root, config);
  const auto clone = YGNodeClone(root);
  for (int pass = 0; pass < 2; pass++) {
    YGNodeCalculateLayout(clone, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(clone));
    EXPECT_FLOAT_EQ(20, YGNodeLayoutGetHeight(clone));
    EXPECT_FLOAT_EQ(0, YGNodeLayoutGetHeight(YGNodeGetChild(clone, 0)));
  }
  YGNodeFreeRecursive(clone);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(
    YogaTest,
    intrinsic_width_transfer_is_local_to_the_pass_that_sized_the_column) {
  Configs configs;
  const auto ratioItem = YGNodeNewWithConfig(configs.cleared);
  YGNodeStyleSetHeight(ratioItem, 100);
  YGNodeStyleSetMinHeight(ratioItem, 80);
  YGNodeStyleSetMaxHeight(ratioItem, 60);
  YGNodeStyleSetAspectRatio(ratioItem, 2);
  const auto inner = flexStartColumn(
      configs.cleared, 200, {ratioItem, box(configs.cleared, 40, 20)});
  const auto root = YGNodeNewWithConfig(configs.cleared);
  YGNodeStyleSetHeight(root, 250);
  YGNodeInsertChild(root, inner, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(160, YGNodeLayoutGetWidth(root));
  EXPECT_FLOAT_EQ(160, YGNodeLayoutGetWidth(inner));
  EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(ratioItem));
  EXPECT_FLOAT_EQ(80, YGNodeLayoutGetHeight(ratioItem));
  YGNodeFreeRecursive(root);
}

TEST(YogaTest, intrinsic_width_keeps_ratio_transfer_in_definite_width_column) {
  expectErratumHasNoEffect([](YGConfigRef config, MeasureLog&) {
    const auto ratioItem = YGNodeNewWithConfig(config);
    YGNodeStyleSetHeight(ratioItem, 100);
    YGNodeStyleSetMinHeight(ratioItem, 80);
    YGNodeStyleSetMaxHeight(ratioItem, 60);
    YGNodeStyleSetAspectRatio(ratioItem, 2);
    const auto root =
        flexStartColumn(config, 200, {ratioItem, box(config, 40, 20)});
    YGNodeStyleSetWidth(root, 200);
    return root;
  });
}

// A static min-content width counts as an empty ratio item's content, whether
// the item is in the column or in a wrapping column inside it
TEST(YogaTest, intrinsic_width_keeps_static_min_content_width_of_ratio_item) {
  Configs configs;
  for (const bool directItem : {true, false}) {
    for (const bool hasStaticWidth : {false, true}) {
      SCOPED_TRACE(directItem);
      SCOPED_TRACE(hasStaticWidth);
      MeasureLog log;
      const auto ratioItem = YGNodeNewWithConfig(configs.cleared);
      YGNodeStyleSetAspectRatio(ratioItem, 2);
      YGNodeStyleSetHeight(ratioItem, 10);
      if (hasStaticWidth) {
        YGNodeSetMinContentWidth(ratioItem, 50);
      }
      const auto zeroHeightRatioItem = YGNodeNewWithConfig(configs.cleared);
      YGNodeStyleSetAspectRatio(zeroHeightRatioItem, 2);
      YGNodeStyleSetHeight(zeroHeightRatioItem, 0);
      const auto column =
          flexStartColumn(configs.cleared, 150, {zeroHeightRatioItem});
      auto parent = column;
      if (!directItem) {
        parent = flexStartColumn(configs.cleared, 100, {});
        YGNodeStyleSetFlexWrap(parent, YGWrapWrap);
        YGNodeInsertChild(column, parent, 1);
      }
      YGNodeInsertChild(parent, ratioItem, YGNodeGetChildCount(parent));
      YGNodeInsertChild(
          parent, text(configs.cleared, log), YGNodeGetChildCount(parent));
      const auto root = flexStartColumn(configs.cleared, 200, {column});
      YGNodeStyleSetWidth(root, 25);
      YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
      EXPECT_FLOAT_EQ(hasStaticWidth ? 50 : 30, YGNodeLayoutGetWidth(column));
      YGNodeFreeRecursive(root);
    }
  }
}

TEST(YogaTest, intrinsic_column_keeps_explicit_container_min_content_width) {
  Configs configs;
  const auto layout = [](YGNodeRef root) {
    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  };
  for (const bool wrapped : {false, true}) {
    SCOPED_TRACE(wrapped);
    const auto overridden =
        flexStartColumn(configs.cleared, 80, {box(configs.cleared, 80, 20)});
    YGNodeSetMinContentWidth(overridden, 30);
    auto contribution = overridden;
    if (wrapped) {
      contribution = flexStartColumn(configs.cleared, 100, {overridden});
    }
    const auto trigger = box(configs.cleared, YGUndefined, 0);
    YGNodeStyleSetAspectRatio(trigger, 2);
    const auto column =
        flexStartColumn(configs.cleared, 150, {trigger, contribution});
    const auto root = flexStartColumn(configs.cleared, 200, {column});
    YGNodeStyleSetWidth(root, 25);
    layout(root);
    EXPECT_FLOAT_EQ(30, YGNodeLayoutGetWidth(column));
    YGNodeFreeRecursive(root);
  }

  const auto ratio =
      flexStartColumn(configs.cleared, 30, {box(configs.cleared, 100, 20)});
  YGNodeStyleSetAspectRatio(ratio, 2);
  YGNodeStyleSetFlexGrow(ratio, 1);
  YGNodeSetMinContentWidth(ratio, 0);
  const auto column = flexStartColumn(
      configs.cleared, 100, {ratio, box(configs.cleared, 40, 20)});
  layout(column);
  EXPECT_FLOAT_EQ(60, YGNodeLayoutGetWidth(column));
  YGNodeFreeRecursive(column);
}

TEST(
    YogaTest,
    intrinsic_column_resolves_nested_percentage_heights_against_inner_height) {
  Configs configs;
  for (const bool padding : {false, true}) {
    SCOPED_TRACE(padding);
    const auto ratio = YGNodeNewWithConfig(configs.cleared);
    YGNodeStyleSetHeightPercent(ratio, 50);
    YGNodeStyleSetAspectRatio(ratio, 2);
    const auto measured = YGNodeNewWithConfig(configs.cleared);
    YGNodeSetMeasureFunc(
        measured,
        [](YGNodeConstRef,
           float width,
           YGMeasureMode mode,
           float,
           YGMeasureMode) {
          return YGSize{
              mode == YGMeasureModeUndefined ? 110.0f
                                             : std::clamp(width, 20.0f, 110.0f),
              20};
        });
    const auto inner =
        flexStartColumn(configs.cleared, YGUndefined, {ratio, measured});
    YGNodeStyleSetHeightPercent(inner, 100);
    const auto row = flexStartColumn(configs.cleared, 100, {inner});
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    if (padding) {
      YGNodeStyleSetPadding(row, YGEdgeVertical, 20);
    } else {
      YGNodeStyleSetMaxHeight(row, 60);
    }
    const auto trigger = box(configs.cleared, YGUndefined, 0);
    YGNodeStyleSetAspectRatio(trigger, 2);
    const auto column = flexStartColumn(configs.cleared, 150, {trigger, row});
    const auto root = flexStartColumn(configs.cleared, 200, {column});
    YGNodeStyleSetWidth(root, 50);

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(60, YGNodeLayoutGetWidth(column));
    EXPECT_FLOAT_EQ(60, YGNodeLayoutGetWidth(ratio));
    EXPECT_FLOAT_EQ(30, YGNodeLayoutGetHeight(ratio));
    YGNodeFreeRecursive(root);
  }
}

// The min-content walk behind a ratio item's content floor counts a
// display: contents box as a box, so such a column lays out as before
TEST(YogaTest, intrinsic_width_skips_ratio_item_holding_display_contents) {
  expectErratumHasNoEffect([](YGConfigRef config, MeasureLog&) {
    const auto contents = YGNodeNewWithConfig(config);
    YGNodeStyleSetDisplay(contents, YGDisplayContents);
    YGNodeInsertChild(contents, box(config, 60, 10), 0);
    YGNodeInsertChild(contents, box(config, 50, 10), 1);
    const auto ratioItem = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(ratioItem, YGFlexDirectionRow);
    YGNodeStyleSetHeight(ratioItem, 30);
    YGNodeStyleSetFlexGrow(ratioItem, 1);
    YGNodeStyleSetAspectRatio(ratioItem, 2);
    YGNodeInsertChild(ratioItem, contents, 0);
    return flexStartColumn(config, 100, {ratioItem, box(config, 40, 20)});
  });
}

TEST(
    YogaTest,
    intrinsic_width_keeps_conflicting_rtl_item_margins_on_legacy_path) {
  Configs configs;
  for (const auto edge : {YGEdgeStart, YGEdgeEnd}) {
    const auto makeColumn = [edge](YGConfigRef config) {
      const auto item = box(config, 40, 20);
      YGNodeStyleSetAspectRatio(item, 2);
      YGNodeStyleSetMargin(item, YGEdgeLeft, 30);
      YGNodeStyleSetMargin(item, YGEdgeRight, 10);
      YGNodeStyleSetMargin(item, edge, 5);
      return flexStartColumn(config, 80, {item, box(config, 30, 20)});
    };
    const auto column = makeColumn(configs.cleared);
    const auto legacy = makeColumn(configs.legacy);
    YGNodeCalculateLayout(column, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(
        edge == YGEdgeStart ? 55 : 75, YGNodeLayoutGetWidth(column));
    EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(YGNodeGetChild(column, 0)));

    YGNodeCalculateLayout(column, YGUndefined, YGUndefined, YGDirectionRTL);
    YGNodeCalculateLayout(legacy, YGUndefined, YGUndefined, YGDirectionRTL);
    EXPECT_EQ(layoutOf(legacy), layoutOf(column));
    YGNodeFreeRecursive(column);
    YGNodeFreeRecursive(legacy);
  }
}

TEST(YogaTest, intrinsic_width_resolves_column_margins_in_its_direction) {
  Configs configs;
  const auto column = flexStartColumn(
      configs.cleared,
      80,
      {growingRatioItem(configs.cleared), box(configs.cleared, 40, 20)});
  YGNodeStyleSetMargin(column, YGEdgeLeft, 30);
  YGNodeStyleSetMargin(column, YGEdgeRight, 10);
  YGNodeStyleSetMargin(column, YGEdgeStart, 5);
  for (const auto direction : {YGDirectionLTR, YGDirectionRTL}) {
    YGNodeCalculateLayout(column, YGUndefined, YGUndefined, direction);
    EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(column));
  }
  YGNodeFreeRecursive(column);
}

// Yoga does not size a root by its own aspect ratio, so such a column lays out
// as before
TEST(YogaTest, intrinsic_width_skips_column_with_aspect_ratio) {
  expectErratumHasNoEffect([](YGConfigRef config, MeasureLog&) {
    const auto root = flexStartColumn(
        config, 80, {growingRatioItem(config), box(config, 40, 20)});
    YGNodeStyleSetAspectRatio(root, 2);
    return root;
  });
}

TEST(YogaTest, intrinsic_width_skips_wrapping_columns) {
  for (const auto wrap : {YGWrapWrap, YGWrapWrapReverse}) {
    expectErratumHasNoEffect([wrap](YGConfigRef config, MeasureLog& log) {
      const auto root = flexStartColumn(
          config,
          150,
          {growingRatioItem(config), box(config, 40, 60), text(config, log)});
      YGNodeStyleSetFlexWrap(root, wrap);
      return root;
    });
  }
}

TEST(YogaTest, intrinsic_width_skips_rows) {
  expectErratumHasNoEffect([](YGConfigRef config, MeasureLog& log) {
    const auto root = flexStartColumn(
        config,
        80,
        {growingRatioItem(config), box(config, 40, 20), text(config, log)});
    YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
    return root;
  });
}

TEST(YogaTest, intrinsic_width_skips_grids) {
  expectErratumHasNoEffect([](YGConfigRef config, MeasureLog& log) {
    const auto root = flexStartColumn(
        config,
        80,
        {growingRatioItem(config), box(config, 40, 20), text(config, log)});
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetGridTemplateColumnsCount(root, 1);
    YGNodeStyleSetGridTemplateColumn(root, 0, YGGridTrackTypePoints, 100);
    return root;
  });
}

TEST(YogaTest, intrinsic_width_skips_leaves) {
  expectErratumHasNoEffect([](YGConfigRef config, MeasureLog&) {
    const auto root = YGNodeNewWithConfig(config);
    YGNodeStyleSetMaxWidth(root, 100);
    YGNodeStyleSetHeight(root, 80);
    return root;
  });
  expectErratumHasNoEffect([](YGConfigRef config, MeasureLog& log) {
    const auto root = text(config, log);
    YGNodeStyleSetMaxWidth(root, 100);
    YGNodeStyleSetAspectRatio(root, 2);
    return root;
  });
}

TEST(YogaTest, intrinsic_width_measurements_share_no_cache_entries) {
  constexpr uint32_t generation = 1000;
  Configs configs;
  for (const bool provisionalFirst : {false, true}) {
    SCOPED_TRACE(provisionalFirst);
    const auto item = YGNodeNewWithConfig(configs.legacy);
    YGNodeStyleSetAspectRatio(item, 2);
    YGNodeStyleSetFlexBasis(item, 20);
    YGNodeStyleSetPaddingPercent(item, YGEdgeTop, 50);
    const auto column = flexStartColumn(configs.legacy, 80, {item});
    const auto node = yoga::resolveRef(column);
    yoga::LayoutData data{};
    yoga::calculateLayoutInternal(
        node,
        100,
        200,
        yoga::Direction::LTR,
        yoga::SizingMode::StretchFit,
        yoga::SizingMode::StretchFit,
        100,
        200,
        true,
        yoga::LayoutPassReason::kInitial,
        data,
        0,
        generation);

    const auto measure = [&](bool provisional) {
      return yoga::calculateLayoutInternal(
          node,
          YGUndefined,
          80,
          yoga::Direction::LTR,
          yoga::SizingMode::MaxContent,
          yoga::SizingMode::StretchFit,
          YGUndefined,
          YGUndefined,
          false,
          yoga::LayoutPassReason::kMeasureChild,
          data,
          0,
          provisional ? generation | yoga::provisionalLayoutBit : generation);
    };
    EXPECT_TRUE(measure(provisionalFirst));
    EXPECT_FLOAT_EQ(
        provisionalFirst ? 40 : 100,
        node->getLayout().measuredDimension(yoga::Dimension::Width));
    EXPECT_TRUE(measure(!provisionalFirst));
    // Following a provisional measurement, the ordinary pass resolves the
    // now-provisional 20px basis again. It must still miss the cache.
    EXPECT_FLOAT_EQ(
        40, node->getLayout().measuredDimension(yoga::Dimension::Width));
    YGNodeFreeRecursive(column);
  }
}

TEST(YogaTest, intrinsic_width_relayout_matches_fresh_layout) {
  const auto config = YGConfigNew();
  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGConfigGetErrata(config) &
          ~YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight));
  const auto build = [&] {
    const auto basisItem = YGNodeNewWithConfig(config);
    YGNodeStyleSetMaxWidthPercent(basisItem, 12.7f);
    YGNodeStyleSetFlexBasis(basisItem, 60);
    const auto row = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRowReverse);
    YGNodeStyleSetAspectRatio(row, 0.75);
    YGNodeStyleSetJustifyContent(row, YGJustifyFlexEnd);
    YGNodeInsertChild(row, YGNodeNewWithConfig(config), 0);
    YGNodeInsertChild(row, basisItem, 1);
    const auto root = YGNodeNewWithConfig(config);
    YGNodeStyleSetAlignItems(root, YGAlignSpaceAround);
    YGNodeInsertChild(root, row, 0);
    return root;
  };
  const auto relaidOut = build();
  YGNodeCalculateLayout(relaidOut, 50, 333.3f, YGDirectionLTR);
  YGNodeCalculateLayout(relaidOut, YGUndefined, 100, YGDirectionLTR);
  const auto fresh = build();
  YGNodeCalculateLayout(fresh, YGUndefined, 100, YGDirectionLTR);
  EXPECT_EQ(layoutOf(fresh), layoutOf(relaidOut));
  YGNodeFreeRecursive(fresh);
  YGNodeFreeRecursive(relaidOut);
  YGConfigFree(config);
}

TEST(YogaTest, intrinsic_width_leaves_sole_flexible_item_basis_provisional) {
  constexpr uint32_t generation = 1000;
  Configs configs;
  const auto flexible = YGNodeNewWithConfig(configs.legacy);
  YGNodeStyleSetFlexGrow(flexible, 1);
  YGNodeStyleSetFlexShrink(flexible, 1);
  YGNodeStyleSetFlexBasis(flexible, 30);
  const auto column = flexStartColumn(configs.legacy, 80, {flexible});
  const auto node = yoga::resolveRef(column);
  yoga::LayoutData data{};
  const auto measure = [&](float height, yoga::SizingMode mode, uint32_t pass) {
    yoga::calculateLayoutInternal(
        node,
        YGUndefined,
        height,
        yoga::Direction::LTR,
        yoga::SizingMode::MaxContent,
        mode,
        YGUndefined,
        YGUndefined,
        false,
        yoga::LayoutPassReason::kMeasureChild,
        data,
        0,
        pass);
  };

  measure(
      80,
      yoga::SizingMode::StretchFit,
      generation | yoga::provisionalLayoutBit);
  measure(100, yoga::SizingMode::FitContent, generation);
  EXPECT_FLOAT_EQ(
      30, node->getLayout().measuredDimension(yoga::Dimension::Height));
  YGNodeFreeRecursive(column);
}

TEST(YogaTest, intrinsic_width_fixed_size_clone_keeps_owners_flex_basis) {
  Configs configs;
  YGConfigSetErrata(configs.legacy, YGErrataAll);

  const auto outer = YGNodeNewWithConfig(configs.cleared);
  YGNodeStyleSetAlignItems(outer, YGAlignFlexStart);
  const auto trigger = YGNodeNewWithConfig(configs.cleared);
  YGNodeStyleSetHeight(trigger, 0);
  YGNodeStyleSetAspectRatio(trigger, 2);
  YGNodeInsertChild(outer, trigger, 0);

  const auto column = YGNodeNewWithConfig(configs.legacy);
  YGNodeStyleSetAlignItems(column, YGAlignFlexStart);
  const auto ratio = YGNodeNewWithConfig(configs.legacy);
  YGNodeStyleSetHeight(ratio, 40);
  YGNodeStyleSetAspectRatio(ratio, 2);
  YGNodeInsertChild(column, ratio, 0);

  const auto clone = YGNodeClone(column);
  YGNodeStyleSetWidth(clone, 20);
  YGNodeStyleSetMaxHeight(clone, 0);
  YGNodeInsertChild(column, clone, 1);
  YGNodeInsertChild(outer, column, 1);

  for (int pass = 0; pass < 2; ++pass) {
    YGNodeCalculateLayout(outer, YGUndefined, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(80, YGNodeLayoutGetWidth(outer));
    EXPECT_FLOAT_EQ(40, YGNodeLayoutGetHeight(outer));
    EXPECT_FLOAT_EQ(80, YGNodeLayoutGetWidth(ratio));
    EXPECT_FLOAT_EQ(40, YGNodeLayoutGetHeight(ratio));
  }
  YGNodeFreeRecursive(outer);
}

// The erratum decides for the column whose config it is on: an opted-in column
// measures legacy items' content, and a legacy column lays out opted-in ones
TEST(YogaTest, intrinsic_width_in_mixed_config_tree) {
  Configs configs;
  MeasureLog log;

  const auto legacyColumn = YGNodeNewWithConfig(configs.legacy);
  YGNodeStyleSetHeight(legacyColumn, 30);
  YGNodeInsertChild(legacyColumn, text(configs.legacy, log), 0);
  const auto optedIn = YGNodeNewWithConfig(configs.cleared);
  YGNodeStyleSetHeight(optedIn, 120);
  YGNodeStyleSetAlignItems(optedIn, YGAlignFlexStart);
  YGNodeInsertChild(optedIn, growingRatioItem(configs.cleared), 0);
  YGNodeInsertChild(optedIn, text(configs.cleared, log), 1);
  YGNodeInsertChild(optedIn, legacyColumn, 2);
  const auto root = YGNodeNewWithConfig(configs.legacy);
  YGNodeStyleSetHeight(root, 200);
  YGNodeInsertChild(root, optedIn, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(
      (std::vector<float>{0, 0,  60, 200, 0, 0,  60, 120, 0, 0, 160, 80,
                          0, 80, 60, 10,  0, 90, 60, 30,  0, 0, 60,  10}),
      layoutOf(root));
  EXPECT_EQ(
      (MeasureLog{
          {YGUndefined,
           YGMeasureModeUndefined,
           YGUndefined,
           YGMeasureModeUndefined},
          {YGUndefined, YGMeasureModeUndefined, 30, YGMeasureModeAtMost},
          {60, YGMeasureModeAtMost, 120, YGMeasureModeAtMost},
          {60, YGMeasureModeAtMost, 30, YGMeasureModeAtMost}}),
      log);

  YGNodeFreeRecursive(root);
}

// Replacing a node's config marks it dirty when the erratum differs, so
// switching a laid-out subtree goes through YGNodeSetConfig. A config changed
// in place does not reach the layout cache of the node's ancestors.
TEST(YogaTest, intrinsic_width_follows_nested_config_replacement) {
  const auto defaults = YGConfigNew();
  const auto optedIn = YGConfigNew();
  YGConfigSetErrata(
      optedIn,
      static_cast<YGErrata>(
          YGConfigGetErrata(defaults) &
          ~YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight));
  const auto inner = flexStartColumn(
      defaults, 80, {growingRatioItem(defaults), box(defaults, 40, 20)});
  const auto root = YGNodeNewWithConfig(defaults);
  YGNodeStyleSetHeight(root, 120);
  YGNodeInsertChild(root, inner, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(root));
  EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(inner));

  YGNodeSetConfig(inner, optedIn);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(root));
  EXPECT_FLOAT_EQ(40, YGNodeLayoutGetWidth(inner));

  YGNodeSetConfig(inner, defaults);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(root));
  EXPECT_FLOAT_EQ(120, YGNodeLayoutGetWidth(inner));

  YGNodeFreeRecursive(root);
  YGConfigFree(optedIn);
  YGConfigFree(defaults);
}

// The legacy percentage bounds erratum resolves an item's percentage minimum
// and maximum heights against the column's owner. The column's width and the
// item's width transferred from a conflicting minimum use the bounds that the
// flex layout uses, so that the two agree.
TEST(YogaTest, intrinsic_width_transfers_legacy_percent_bounds) {
  const auto config = YGConfigNew();
  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGErrataAll & ~YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight));
  for (const bool conflicting : {false, true}) {
    SCOPED_TRACE(conflicting);
    const auto item = YGNodeNewWithConfig(config);
    YGNodeStyleSetAspectRatio(item, 1);
    YGNodeStyleSetMinHeightPercent(item, 25);
    if (conflicting) {
      YGNodeStyleSetFlexBasis(item, 500);
      YGNodeStyleSetMaxHeightPercent(item, 10);
    }
    const auto column = flexStartColumn(config, 300, {item});
    YGNodeStyleSetPadding(column, YGEdgeTop, 100);
    const auto root = flexStartColumn(config, 800, {column});
    YGNodeCalculateLayout(root, 400, YGUndefined, YGDirectionLTR);
    EXPECT_FLOAT_EQ(200, YGNodeLayoutGetWidth(column));
    EXPECT_FLOAT_EQ(200, YGNodeLayoutGetWidth(item));
    YGNodeFreeRecursive(root);
  }
  YGConfigFree(config);
}

// The min-content walk sizes a ratio item in a wrapping column, which is sized
// by its flex layout, from the bounds that layout resolves
TEST(YogaTest, intrinsic_width_walk_transfers_legacy_percent_bounds) {
  const auto config = YGConfigNew();
  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGErrataAll & ~YGErrataFlexColumnIntrinsicWidthUsesFlexedHeight));
  const auto item = YGNodeNewWithConfig(config);
  YGNodeStyleSetAspectRatio(item, 1);
  YGNodeStyleSetMinHeightPercent(item, 25);
  const auto wrapper = flexStartColumn(config, 300, {item});
  YGNodeStyleSetFlexWrap(wrapper, YGWrapWrap);
  YGNodeStyleSetPadding(wrapper, YGEdgeTop, 100);
  const auto zeroHeightRatioItem = YGNodeNewWithConfig(config);
  YGNodeStyleSetAspectRatio(zeroHeightRatioItem, 2);
  YGNodeStyleSetHeight(zeroHeightRatioItem, 0);
  const auto column =
      flexStartColumn(config, 600, {zeroHeightRatioItem, wrapper});
  const auto root = flexStartColumn(config, 800, {column});
  YGNodeCalculateLayout(root, 25, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(150, YGNodeLayoutGetWidth(column));
  EXPECT_FLOAT_EQ(150, YGNodeLayoutGetWidth(wrapper));
  EXPECT_FLOAT_EQ(150, YGNodeLayoutGetWidth(item));
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// A content-sized column around one aspect-ratio leaf whose min-content
// callback sets the leaf's direction to LTR. The leaf's padding resolves in the
// direction the callback leaves, whatever direction the leaf starts in.
static float columnWidthAroundLeafStartingIn(
    YGDirection initialDirection,
    YGBoxSizing boxSizing = YGBoxSizingBorderBox) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataNone);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);

  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeStyleSetDirection(leaf, initialDirection);
  YGNodeStyleSetBoxSizing(leaf, boxSizing);
  YGNodeStyleSetHeight(leaf, 10);
  YGNodeStyleSetAspectRatio(leaf, 1);
  // 10 in LTR, where start sets the left edge; 30 in RTL
  YGNodeStyleSetPadding(leaf, YGEdgeStart, 10);
  YGNodeStyleSetPadding(leaf, YGEdgeLeft, 20);
  YGNodeSetMeasureFunc(
      leaf, [](YGNodeConstRef, float, YGMeasureMode, float, YGMeasureMode) {
        return YGSize{0, 0};
      });
  YGNodeSetMinContentMeasureFunc(
      leaf,
      [](YGNodeConstRef node, float, YGMeasureMode, float, YGMeasureMode) {
        YGNodeStyleSetDirection(const_cast<YGNodeRef>(node), YGDirectionLTR);
        return YGSize{0, 0};
      });
  YGNodeInsertChild(root, leaf, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  const float width = YGNodeLayoutGetWidth(root);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
  return width;
}

TEST(
    YogaTest,
    intrinsic_width_resolves_item_direction_after_min_content_callback) {
  EXPECT_EQ(10, columnWidthAroundLeafStartingIn(YGDirectionLTR));
  EXPECT_EQ(10, columnWidthAroundLeafStartingIn(YGDirectionRTL));
  // A content-box ratio sizes the content box, to which the padding adds
  EXPECT_EQ(
      20,
      columnWidthAroundLeafStartingIn(YGDirectionLTR, YGBoxSizingContentBox));
  EXPECT_EQ(
      20,
      columnWidthAroundLeafStartingIn(YGDirectionRTL, YGBoxSizingContentBox));
}

// A column in a 5px-wide row, which lays the column out at the basis it
// measures at fit-content, around an aspect-ratio item and a leaf whose
// min-content callback sets the leaf's direction to LTR
static float rowItemColumnWidthAroundLeafStartingIn(
    YGDirection initialDirection) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataNone);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 5);

  YGNodeRef column = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(column, YGFlexDirectionColumn);
  YGNodeInsertChild(root, column, 0);

  YGNodeRef ratioItem = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(ratioItem, 1);
  YGNodeStyleSetAspectRatio(ratioItem, 1);
  YGNodeInsertChild(column, ratioItem, 0);

  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeStyleSetDirection(leaf, initialDirection);
  // 10 in LTR, where start sets the left edge; 30 in RTL
  YGNodeStyleSetPadding(leaf, YGEdgeStart, 10);
  YGNodeStyleSetPadding(leaf, YGEdgeLeft, 20);
  YGNodeSetMeasureFunc(
      leaf, [](YGNodeConstRef, float, YGMeasureMode, float, YGMeasureMode) {
        return YGSize{100, 10};
      });
  YGNodeSetMinContentMeasureFunc(
      leaf,
      [](YGNodeConstRef node, float, YGMeasureMode, float, YGMeasureMode) {
        YGNodeStyleSetDirection(const_cast<YGNodeRef>(node), YGDirectionLTR);
        return YGSize{0, 0};
      });
  YGNodeInsertChild(column, leaf, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  const float width = YGNodeLayoutGetWidth(column);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
  return width;
}

TEST(
    YogaTest,
    intrinsic_min_content_width_resolves_item_direction_after_min_content_callback) {
  EXPECT_EQ(10, rowItemColumnWidthAroundLeafStartingIn(YGDirectionLTR));
  EXPECT_EQ(10, rowItemColumnWidthAroundLeafStartingIn(YGDirectionRTL));
}
