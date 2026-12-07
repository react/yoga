/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// Differential tests for the two-sweep fast path (yoga/YGFastPath.h): every
// layout is computed twice, once by stock Yoga and once with the fast path
// enabled, and the results must be identical.

#include <gtest/gtest.h>
#include <yoga/YGFastPath.h>
#include <yoga/Yoga.h>
#include <yoga/event/event.h>

#include <cmath>
#include <random>
#include <string>
#include <vector>

namespace {

struct Rng {
  std::mt19937 g;
  explicit Rng(uint32_t seed) : g(seed) {}
  int range(int lo, int hi) {
    return std::uniform_int_distribution<int>(lo, hi)(g);
  }
  bool chance(int percent) {
    return range(0, 99) < percent;
  }
};

// Deterministic fake text: `len` glyphs of 7pt, 16pt lines, greedy wrapping.
YGSize measureText(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  const float len = *static_cast<const float*>(YGNodeGetContext(node));
  const float total = len * 7.0f;
  constexpr float lineHeight = 16.0f;
  if (widthMode == YGMeasureModeUndefined || total <= width) {
    return {widthMode == YGMeasureModeExactly ? width : total, lineHeight};
  }
  const float perLine = std::max(7.0f, std::floor(width / 7.0f) * 7.0f);
  const float lines = std::ceil(total / perLine);
  return {
      widthMode == YGMeasureModeExactly ? width : std::min(width, perLine),
      lines * lineHeight};
}

// A card-list screen similar to typical app UIs (only supported features).
struct Screen {
  YGConfigRef config;
  YGNodeRef root;
  std::vector<YGNodeRef> nodes; // all nodes, root first
  std::vector<float> text; // glyph counts for text nodes (stable storage)

  Screen(uint32_t seed, int cards, float pointScale, bool withText) {
    Rng r(seed);
    config = YGConfigNew();
    YGConfigSetPointScaleFactor(config, pointScale);
    text.reserve(4096);
    root = node();
    YGNodeStyleSetWidth(root, 390);
    YGNodeStyleSetHeight(root, 844);
    YGNodeRef header = add(root);
    YGNodeStyleSetFlexDirection(header, YGFlexDirectionRow);
    YGNodeStyleSetHeight(header, 56);
    YGNodeStyleSetAlignItems(header, YGAlignCenter);
    YGNodeStyleSetJustifyContent(header, YGJustifySpaceBetween);
    YGNodeStyleSetPadding(header, YGEdgeAll, 12);
    leaf(header, 24, 24, r, false);
    leaf(header, 120, 20, r, withText);
    leaf(header, 24, 24, r, false);
    YGNodeRef list = add(root);
    YGNodeStyleSetFlexGrow(list, 1);
    YGNodeStyleSetFlexShrink(list, 1);
    YGNodeStyleSetPadding(list, YGEdgeHorizontal, 12);
    YGNodeStyleSetGap(list, YGGutterAll, 8);
    for (int c = 0; c < cards; ++c) {
      YGNodeRef card = add(list);
      YGNodeStyleSetFlexDirection(card, YGFlexDirectionRow);
      YGNodeStyleSetPadding(card, YGEdgeAll, 10);
      YGNodeStyleSetGap(card, YGGutterAll, 10);
      if (r.chance(20)) {
        YGNodeStyleSetMaxHeight(card, static_cast<float>(r.range(40, 120)));
      }
      leaf(card, 48, 48, r, false);
      YGNodeRef body = add(card);
      YGNodeStyleSetFlexGrow(body, 1);
      YGNodeStyleSetFlexShrink(body, 1);
      YGNodeStyleSetGap(body, YGGutterAll, 4);
      YGNodeRef title = add(body);
      YGNodeStyleSetFlexDirection(title, YGFlexDirectionRow);
      YGNodeStyleSetJustifyContent(
          title,
          static_cast<YGJustify>(
              r.range(YGJustifyFlexStart, YGJustifySpaceEvenly)));
      YGNodeStyleSetAlignItems(title, YGAlignCenter);
      leaf(title, static_cast<float>(r.range(80, 200)), 18, r, withText);
      leaf(title, 40, 14, r, withText);
      leaf(body, static_cast<float>(r.range(150, 300)), 16, r, withText);
      YGNodeRef actions = add(body);
      YGNodeStyleSetFlexDirection(
          actions,
          r.chance(80) ? YGFlexDirectionRow : YGFlexDirectionRowReverse);
      YGNodeStyleSetJustifyContent(actions, YGJustifySpaceAround);
      YGNodeStyleSetMargin(actions, YGEdgeTop, 6);
      for (int k = 0; k < 3; ++k) {
        YGNodeRef button = add(actions);
        YGNodeStyleSetFlexDirection(button, YGFlexDirectionRow);
        YGNodeStyleSetAlignItems(button, YGAlignCenter);
        YGNodeStyleSetGap(button, YGGutterAll, 4);
        YGNodeStyleSetPadding(button, YGEdgeHorizontal, 6);
        if (r.chance(30)) {
          YGNodeStyleSetFlexShrink(button, 1);
        }
        leaf(button, 16, 16, r, false);
        leaf(button, static_cast<float>(r.range(20, 40)), 14, r, withText);
      }
      YGNodeRef chevron = add(card);
      YGNodeStyleSetWidth(chevron, 12);
      YGNodeStyleSetHeight(chevron, 12);
      YGNodeStyleSetAlignSelf(chevron, YGAlignCenter);
    }
    YGNodeRef tabs = add(root);
    YGNodeStyleSetFlexDirection(tabs, YGFlexDirectionRow);
    YGNodeStyleSetHeight(tabs, 64);
    YGNodeStyleSetJustifyContent(tabs, YGJustifySpaceEvenly);
    YGNodeStyleSetAlignItems(tabs, YGAlignCenter);
    for (int k = 0; k < 5; ++k) {
      YGNodeRef tab = add(tabs);
      YGNodeStyleSetAlignItems(tab, YGAlignCenter);
      leaf(tab, 24, 24, r, false);
      leaf(tab, 36, 10, r, withText);
    }
  }
  ~Screen() {
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }
  YGNodeRef node() {
    YGNodeRef n = YGNodeNewWithConfig(config);
    nodes.push_back(n);
    return n;
  }
  YGNodeRef add(YGNodeRef parent) {
    YGNodeRef n = node();
    YGNodeInsertChild(parent, n, YGNodeGetChildCount(parent));
    return n;
  }
  void leaf(YGNodeRef parent, float w, float h, Rng& r, bool asText) {
    YGNodeRef n = add(parent);
    YGNodeStyleSetFlexShrink(n, 1);
    if (asText) {
      text.push_back(
          std::round(w / 7.0f * static_cast<float>(r.range(5, 40)) / 10.0f));
      YGNodeSetContext(n, &text.back());
      YGNodeSetMeasureFunc(n, measureText);
      YGNodeSetNodeType(n, YGNodeTypeText);
    } else {
      YGNodeStyleSetWidth(n, w);
      YGNodeStyleSetHeight(n, h);
    }
  }
};

struct Rect {
  float left, top, width, height;
};

std::vector<Rect> layoutOf(YGNodeRef root) {
  std::vector<YGNodeRef> queue{root};
  for (size_t i = 0; i < queue.size(); ++i) {
    for (size_t k = 0; k < YGNodeGetChildCount(queue[i]); ++k) {
      queue.push_back(YGNodeGetChild(queue[i], k));
    }
  }
  std::vector<Rect> out;
  out.reserve(queue.size());
  for (YGNodeRef n : queue) {
    out.push_back(
        {YGNodeLayoutGetLeft(n),
         YGNodeLayoutGetTop(n),
         YGNodeLayoutGetWidth(n),
         YGNodeLayoutGetHeight(n)});
  }
  return out;
}

// Copy of a tree with clean caches, laid out from scratch by stock Yoga.
YGNodeRef cloneTree(YGNodeRef n, YGConfigConstRef config) {
  YGNodeRef c = YGNodeNewWithConfig(config);
  YGNodeCopyStyle(c, n);
  YGNodeSetContext(c, YGNodeGetContext(n));
  if (YGNodeHasMeasureFunc(n)) {
    YGNodeSetMeasureFunc(c, measureText);
  }
  // After the measure function, which resets the type to Text.
  YGNodeSetNodeType(c, YGNodeGetNodeType(n));
  for (size_t i = 0; i < YGNodeGetChildCount(n); ++i) {
    YGNodeInsertChild(c, cloneTree(YGNodeGetChild(n, i), config), i);
  }
  return c;
}

std::vector<Rect> stockLayoutOfClone(YGNodeRef root, YGConfigConstRef config) {
  YGNodeRef fresh = cloneTree(root, config);
  const bool enabled = YGFastPathIsEnabled();
  YGFastPathSetEnabled(false);
  YGNodeCalculateLayout(fresh, YGUndefined, YGUndefined, YGDirectionLTR);
  YGFastPathSetEnabled(enabled);
  auto out = layoutOf(fresh);
  YGNodeFreeRecursive(fresh);
  return out;
}

void expectSame(const std::vector<Rect>& a, const std::vector<Rect>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (size_t i = 0; i < a.size(); ++i) {
    EXPECT_NEAR(a[i].left, b[i].left, 0.01f) << "node " << i;
    EXPECT_NEAR(a[i].top, b[i].top, 0.01f) << "node " << i;
    EXPECT_NEAR(a[i].width, b[i].width, 0.01f) << "node " << i;
    EXPECT_NEAR(a[i].height, b[i].height, 0.01f) << "node " << i;
  }
}

class YGFastPathTest : public ::testing::Test {
 protected:
  void TearDown() override {
    YGFastPathSetEnabled(true); // the default
  }
};

} // namespace

TEST_F(YGFastPathTest, full_layout_matches_stock) {
  for (uint32_t seed = 1; seed <= 40; ++seed) {
    for (float scale : {0.0f, 1.0f, 3.0f}) {
      for (bool withText : {false, true}) {
        Screen fast(seed, 2 + static_cast<int>(seed % 25), scale, withText);
        Screen stock(seed, 2 + static_cast<int>(seed % 25), scale, withText);
        YGFastPathSetEnabled(false);
        YGNodeCalculateLayout(
            stock.root, YGUndefined, YGUndefined, YGDirectionLTR);
        const uint64_t hits = YGFastPathHits();
        YGFastPathSetEnabled(true);
        YGNodeCalculateLayout(
            fast.root, YGUndefined, YGUndefined, YGDirectionLTR);
        EXPECT_EQ(YGFastPathHits(), hits + 1)
            << "fast path not taken: " << YGFastPathLastFallbackReason();
        expectSame(layoutOf(fast.root), layoutOf(stock.root));
      }
    }
  }
}

TEST_F(YGFastPathTest, incremental_edits_match_fresh_stock_layout) {
  for (uint32_t seed = 1; seed <= 20; ++seed) {
    for (bool withText : {false, true}) {
      Screen s(seed, 10, 3.0f, withText);
      Rng r(seed * 7919);
      YGFastPathSetEnabled(true);
      YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
      for (int step = 0; step < 30; ++step) {
        YGNodeRef n = s.nodes[static_cast<size_t>(
            r.range(1, static_cast<int>(s.nodes.size()) - 1))];
        switch (r.range(0, 6)) {
          case 0:
            YGNodeStyleSetFlexGrow(n, static_cast<float>(r.range(0, 2)));
            break;
          case 1:
            YGNodeStyleSetPadding(
                n, YGEdgeLeft, static_cast<float>(r.range(0, 12)));
            break;
          case 2:
            YGNodeStyleSetMargin(
                n, YGEdgeBottom, static_cast<float>(r.range(0, 8)));
            break;
          case 3:
            YGNodeStyleSetDisplay(
                n,
                YGNodeStyleGetDisplay(n) == YGDisplayNone ? YGDisplayFlex
                                                          : YGDisplayNone);
            break;
          case 4:
            if (YGNodeHasMeasureFunc(n)) {
              *static_cast<float*>(YGNodeGetContext(n)) =
                  static_cast<float>(r.range(1, 80));
              YGNodeMarkDirty(n);
            }
            break;
          case 5: { // structural edit: move the last child to the front
            const size_t count = YGNodeGetChildCount(n);
            if (count > 1) {
              YGNodeRef c = YGNodeGetChild(n, count - 1);
              YGNodeRemoveChild(n, c);
              YGNodeInsertChild(n, c, 0);
            }
            break;
          }
          default:
            YGNodeStyleSetAlignSelf(
                n, static_cast<YGAlign>(r.range(YGAlignAuto, YGAlignStretch)));
            break;
        }
        YGFastPathSetEnabled(true);
        YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
        expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
        if (HasFailure()) {
          return;
        }
      }
    }
  }
}

TEST_F(YGFastPathTest, unsupported_feature_falls_back_to_stock) {
  Screen fast(3, 8, 3.0f, false);
  Screen stock(3, 8, 3.0f, false);
  for (Screen* s : {&fast, &stock}) {
    YGNodeStyleSetPositionType(s->nodes[2], YGPositionTypeAbsolute);
    YGNodeStyleSetWidthPercent(s->nodes.back(), 50);
  }
  YGFastPathSetEnabled(false);
  YGNodeCalculateLayout(stock.root, YGUndefined, YGUndefined, YGDirectionLTR);
  const uint64_t hits = YGFastPathHits();
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(fast.root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(YGFastPathHits(), hits);
  expectSame(layoutOf(fast.root), layoutOf(stock.root));
}

TEST_F(YGFastPathTest, becomes_eligible_again_after_fallback) {
  Screen s(5, 6, 3.0f, true);
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
  for (int i = 0; i < 6; ++i) {
    YGNodeStyleSetPositionType(
        s.nodes[2], i % 2 ? YGPositionTypeRelative : YGPositionTypeAbsolute);
    YGNodeStyleSetFlexGrow(s.nodes[5], static_cast<float>(i % 2));
    YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
    expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
  }
}

TEST_F(YGFastPathTest, stock_layout_in_between_keeps_results_consistent) {
  Screen s(9, 6, 3.0f, true);
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
  for (int i = 0; i < 6; ++i) {
    YGNodeStyleSetMargin(s.nodes[8], YGEdgeTop, static_cast<float>(i));
    YGFastPathSetEnabled(i % 2 == 0);
    YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
    expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
  }
}

TEST_F(YGFastPathTest, hidden_subtree_is_zeroed) {
  Screen s(11, 4, 0.0f, false);
  YGNodeRef list = s.nodes[5];
  YGNodeRef card = YGNodeGetChild(list, 1);
  YGNodeStyleSetDisplay(card, YGDisplayNone);
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(YGNodeLayoutGetWidth(card), 0);
  EXPECT_EQ(YGNodeLayoutGetHeight(card), 0);
  EXPECT_EQ(YGNodeLayoutGetWidth(YGNodeGetChild(card, 0)), 0);
  expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
}

namespace {

YGNodeRef textNode(YGConfigConstRef config, float* glyphs) {
  YGNodeRef t = YGNodeNewWithConfig(config);
  YGNodeSetContext(t, glyphs);
  YGNodeSetMeasureFunc(t, measureText);
  YGNodeSetNodeType(t, YGNodeTypeText);
  return t;
}

// Lays out `build()` once with stock Yoga and once with the fast path; returns
// whether the fast path served it.
template <typename Build>
bool compareWithStock(Build build, float ownerWidth, float ownerHeight) {
  YGConfigRef config = YGConfigNew();
  YGNodeRef stock = build(config);
  YGNodeRef fast = build(config);
  YGFastPathSetEnabled(false);
  YGNodeCalculateLayout(stock, ownerWidth, ownerHeight, YGDirectionLTR);
  const uint64_t hits = YGFastPathHits();
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(fast, ownerWidth, ownerHeight, YGDirectionLTR);
  const bool served = YGFastPathHits() != hits;
  expectSame(layoutOf(fast), layoutOf(stock));
  YGNodeFreeRecursive(stock);
  YGNodeFreeRecursive(fast);
  YGConfigFree(config);
  return served;
}

} // namespace

TEST_F(YGFastPathTest, text_is_measured_before_its_min_width_applies) {
  // Yoga measures a sized text at its style width (capped by max only) and
  // applies the min width to the result.
  static float glyphs = 10;
  EXPECT_TRUE(compareWithStock(
      [](YGConfigConstRef config) {
        YGNodeRef root = YGNodeNewWithConfig(config);
        YGNodeStyleSetWidth(root, 169);
        YGNodeRef t = textNode(config, &glyphs);
        YGNodeStyleSetWidth(t, 62);
        YGNodeStyleSetMinWidth(t, 145);
        YGNodeInsertChild(root, t, 0);
        return root;
      },
      YGUndefined,
      900));
}

TEST_F(YGFastPathTest, single_flexible_text_in_column_is_measured_for_width) {
  static float glyphs = 8;
  EXPECT_TRUE(compareWithStock(
      [](YGConfigConstRef config) {
        YGNodeRef root = YGNodeNewWithConfig(config);
        YGNodeStyleSetWidth(root, 502);
        YGNodeStyleSetHeight(root, 678);
        YGNodeStyleSetAlignItems(root, YGAlignFlexEnd);
        YGNodeRef t = textNode(config, &glyphs);
        YGNodeStyleSetFlex(t, 1);
        YGNodeInsertChild(root, t, 0);
        return root;
      },
      YGUndefined,
      YGUndefined));
}

TEST_F(YGFastPathTest, max_size_below_padding_falls_back) {
  EXPECT_FALSE(compareWithStock(
      [](YGConfigConstRef config) {
        YGNodeRef root = YGNodeNewWithConfig(config);
        YGNodeStyleSetWidth(root, 300);
        YGNodeStyleSetHeight(root, 400);
        YGNodeRef wrapper = YGNodeNewWithConfig(config);
        YGNodeRef child = YGNodeNewWithConfig(config);
        YGNodeStyleSetMaxHeight(child, 1);
        YGNodeStyleSetPadding(child, YGEdgeTop, 6);
        YGNodeInsertChild(wrapper, child, 0);
        YGNodeInsertChild(root, wrapper, 0);
        return root;
      },
      YGUndefined,
      YGUndefined));
}

TEST_F(YGFastPathTest, degenerate_content_box_falls_back) {
  // A text in a node whose padding exceeds its size: stock Yoga's result
  // depends on its measurement order, so the regular algorithm lays it out.
  static float glyphs = 12;
  EXPECT_FALSE(compareWithStock(
      [](YGConfigConstRef config) {
        YGNodeRef root = YGNodeNewWithConfig(config);
        YGNodeStyleSetWidth(root, 320);
        YGNodeRef box = YGNodeNewWithConfig(config);
        YGNodeStyleSetWidth(box, 13);
        YGNodeStyleSetHeight(box, 14);
        YGNodeStyleSetPadding(box, YGEdgeAll, 15.5f);
        YGNodeRef t = textNode(config, &glyphs);
        YGNodeStyleSetWidth(t, 55);
        YGNodeInsertChild(box, t, 0);
        YGNodeInsertChild(root, box, 0);
        return root;
      },
      YGUndefined,
      YGUndefined));
}

TEST_F(YGFastPathTest, structural_edits_after_degenerate_fallback) {
  // An incremental layout that turns degenerate is abandoned; the following
  // layouts (structural edits included) must not reuse any of its state.
  Screen s(13, 6, 3.0f, true);
  YGNodeRef list = s.nodes[5];
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
  for (int round = 0; round < 3; ++round) {
    YGNodeRef card = YGNodeGetChild(list, 0);
    YGNodeStyleSetHeight(card, 0); // padding > height: degenerate
    YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
    expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
    // Move the card's first child to the end of the list, then restore the
    // card.
    YGNodeRef moved = YGNodeGetChild(card, 0);
    YGNodeRemoveChild(card, moved);
    YGNodeInsertChild(list, moved, YGNodeGetChildCount(list));
    YGNodeStyleSetHeightAuto(card);
    YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
    expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
    YGNodeRemoveChild(list, card);
    YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
    expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
    YGNodeFreeRecursive(card);
    if (HasFailure()) {
      return;
    }
  }
}

TEST_F(YGFastPathTest, remounted_subtrees_match_stock) {
  // Removing a laid-out subtree and inserting it again (possibly elsewhere,
  // possibly edited while detached) reuses its cached state.
  Screen s(17, 8, 3.0f, true);
  YGNodeRef list = s.nodes[5];
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
  for (int round = 0; round < 8; ++round) {
    YGNodeRef card = YGNodeGetChild(list, 2);
    YGNodeRemoveChild(list, card);
    YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
    expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
    YGNodeRef body = YGNodeGetChild(card, 1);
    switch (round % 4) {
      case 1: // edit inside the detached subtree
        YGNodeStyleSetPadding(body, YGEdgeTop, static_cast<float>(round));
        break;
      case 2: { // structural edit inside the detached subtree
        YGNodeRef c = YGNodeGetChild(body, 0);
        YGNodeRemoveChild(body, c);
        YGNodeInsertChild(body, c, YGNodeGetChildCount(body));
        break;
      }
      default:
        break;
    }
    // Re-insert, at another position every other round.
    YGNodeInsertChild(list, card, round % 2 ? 0 : 2);
    YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
    expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
    if (HasFailure()) {
      return;
    }
  }
}

namespace {

// Text measured like React Native does on iOS: the size is rounded up to the
// pixel grid (1/3 pt) and clamped to the at-most width. Sizes are then thirds,
// so float noise in offered widths and in running sums matters.
YGSize measurePixelText(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  const float len = *static_cast<const float*>(YGNodeGetContext(node));
  const double total = len * 6.37;
  double w = total;
  double lines = 1;
  if (widthMode != YGMeasureModeUndefined && total > width) {
    const double perLine = std::max(6.37, std::floor(width / 6.37) * 6.37);
    w = perLine;
    lines = std::ceil(total / perLine);
  }
  YGSize out{
      static_cast<float>(std::ceil(w * 3.0 - 1e-6) / 3.0),
      static_cast<float>(std::ceil(lines * 17.9 * 3.0 - 1e-6) / 3.0)};
  if (widthMode == YGMeasureModeExactly) {
    out.width = width;
  } else if (widthMode == YGMeasureModeAtMost) {
    out.width = std::min(out.width, width);
  }
  return out;
}

struct PixelScreen {
  YGConfigRef config;
  YGNodeRef root;
  std::vector<float> glyphs;

  PixelScreen(uint32_t seed, float pointScale) {
    Rng r(seed);
    config = YGConfigNew();
    YGConfigSetPointScaleFactor(config, pointScale);
    glyphs.reserve(1024);
    root = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(root, 390);
    YGNodeStyleSetHeight(root, 844);
    for (int c = 0; c < 12; ++c) {
      YGNodeRef card = add(root);
      YGNodeStyleSetFlexDirection(card, YGFlexDirectionRow);
      YGNodeStyleSetPadding(card, YGEdgeAll, 12);
      YGNodeRef avatar = add(card);
      YGNodeStyleSetWidth(avatar, 40);
      YGNodeStyleSetHeight(avatar, 40);
      YGNodeRef col = add(card);
      YGNodeStyleSetFlexGrow(col, 1);
      YGNodeStyleSetFlexShrink(col, 1);
      YGNodeStyleSetMargin(col, YGEdgeLeft, 10);
      text(col, r.range(4, 30));
      text(col, r.range(10, 90));
      YGNodeRef chips = add(col);
      YGNodeStyleSetFlexDirection(chips, YGFlexDirectionRow);
      YGNodeStyleSetGap(chips, YGGutterColumn, 6);
      for (int k = 0, n = r.range(2, 4); k < n; ++k) {
        YGNodeRef chip = add(chips);
        YGNodeStyleSetPadding(chip, YGEdgeHorizontal, 8);
        YGNodeStyleSetPadding(chip, YGEdgeVertical, 4);
        YGNodeStyleSetBorder(chip, YGEdgeAll, 1);
        text(chip, r.range(2, 11));
      }
    }
    YGNodeRef tabs = add(root);
    YGNodeStyleSetFlexDirection(tabs, YGFlexDirectionRow);
    YGNodeStyleSetJustifyContent(tabs, YGJustifySpaceAround);
    YGNodeStyleSetPadding(tabs, YGEdgeVertical, 14);
    for (int k = 0; k < 5; ++k) {
      YGNodeRef item = add(tabs);
      YGNodeStyleSetAlignItems(item, YGAlignCenter);
      YGNodeRef icon = add(item);
      YGNodeStyleSetWidth(icon, 24);
      YGNodeStyleSetHeight(icon, 24);
      text(item, r.range(3, 9));
    }
  }
  ~PixelScreen() {
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }
  YGNodeRef add(YGNodeRef parent) {
    YGNodeRef n = YGNodeNewWithConfig(config);
    YGNodeInsertChild(parent, n, YGNodeGetChildCount(parent));
    return n;
  }
  void text(YGNodeRef parent, int len) {
    glyphs.push_back(static_cast<float>(len));
    YGNodeRef t = add(parent);
    YGNodeSetContext(t, &glyphs.back());
    YGNodeSetMeasureFunc(t, measurePixelText);
  }
};

YGNodeRef clonePixelTree(YGNodeRef n, YGConfigConstRef config) {
  YGNodeRef c = YGNodeNewWithConfig(config);
  YGNodeCopyStyle(c, n);
  YGNodeSetContext(c, YGNodeGetContext(n));
  if (YGNodeHasMeasureFunc(n)) {
    YGNodeSetMeasureFunc(c, measurePixelText);
  }
  for (size_t i = 0; i < YGNodeGetChildCount(n); ++i) {
    YGNodeInsertChild(c, clonePixelTree(YGNodeGetChild(n, i), config), i);
  }
  return c;
}

// Bit-for-bit comparison with a fresh stock layout of a clone.
void expectIdenticalToFreshStock(YGNodeRef root, YGConfigConstRef config) {
  YGNodeRef fresh = clonePixelTree(root, config);
  const bool enabled = YGFastPathIsEnabled();
  YGFastPathSetEnabled(false);
  YGNodeCalculateLayout(fresh, YGUndefined, YGUndefined, YGDirectionLTR);
  YGFastPathSetEnabled(enabled);
  const auto a = layoutOf(root);
  const auto b = layoutOf(fresh);
  ASSERT_EQ(a.size(), b.size());
  for (size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(a[i].left, b[i].left) << "node " << i;
    EXPECT_EQ(a[i].top, b[i].top) << "node " << i;
    EXPECT_EQ(a[i].width, b[i].width) << "node " << i;
    EXPECT_EQ(a[i].height, b[i].height) << "node " << i;
  }
  YGNodeFreeRecursive(fresh);
}

} // namespace

TEST_F(YGFastPathTest, pixel_snapped_text_matches_stock_exactly) {
  // Measured sizes on the pixel grid: a cached measurement reused for an
  // at-most width a few ULPs smaller is not an overflow, a stretched text
  // keeps its cached width, and sizes and positions are summed in Yoga's
  // order. The fast path must serve these trees and match stock exactly.
  for (uint32_t seed = 1; seed <= 12; ++seed) {
    for (float scale : {0.0f, 3.0f}) {
      PixelScreen s(seed, scale);
      YGFastPathSetEnabled(true);
      for (float width : {390.0f, 844.0f, 375.0f}) {
        YGNodeStyleSetWidth(s.root, width);
        const uint64_t hits = YGFastPathHits();
        YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
        EXPECT_EQ(YGFastPathHits(), hits + 1)
            << "seed " << seed << " scale " << scale << " width " << width
            << ": " << YGFastPathLastFallbackReason();
        expectIdenticalToFreshStock(s.root, s.config);
      }
    }
  }
}

TEST_F(YGFastPathTest, text_is_measured_again_when_parent_height_becomes_auto) {
  // A text stretched across a row of fixed height is measured with that
  // exact height. When the row's height becomes auto, the text must be
  // measured again even though its own constraints did not change.
  static float glyphs = 40;
  YGConfigRef config = YGConfigNew();
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 25);
  YGNodeRef row = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetHeight(row, 192.5f);
  YGNodeRef t = textNode(config, &glyphs);
  YGNodeStyleSetWidth(t, 54);
  YGNodeStyleSetPadding(t, YGEdgeVertical, 11);
  YGNodeInsertChild(row, t, 0);
  YGNodeRef box = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(box, 80);
  YGNodeStyleSetHeight(box, 60);
  YGNodeInsertChild(row, box, 1);
  YGNodeInsertChild(root, row, 0);
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  YGNodeStyleSetHeightAuto(row);
  const uint64_t hits = YGFastPathHits();
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(YGFastPathHits(), hits + 1) << YGFastPathLastFallbackReason();
  expectSame(layoutOf(root), stockLayoutOfClone(root, config));
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST_F(YGFastPathTest, node_type_change_is_rounded_again) {
  // Pixel-grid rounding depends on the node type, which can change without
  // dirtying the node.
  static float glyphs = 3;
  YGConfigRef config = YGConfigNew();
  YGConfigSetPointScaleFactor(config, 3.0f);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 100);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeRef t = textNode(config, &glyphs);
  // Right edge at 21.1pt = 63.3px: rounded to 63px, or up to 64px as text.
  YGNodeStyleSetPadding(t, YGEdgeLeft, 0.1f);
  YGNodeInsertChild(root, t, 0);
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  const float textWidth = YGNodeLayoutGetWidth(t);
  YGNodeSetNodeType(t, YGNodeTypeDefault);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  const auto fresh = stockLayoutOfClone(root, config);
  EXPECT_NE(textWidth, fresh[1].width) << "test needs a type-dependent width";
  const auto a = layoutOf(root);
  ASSERT_EQ(a.size(), fresh.size());
  for (size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(a[i].width, fresh[i].width) << "node " << i;
    EXPECT_EQ(a[i].left, fresh[i].left) << "node " << i;
  }
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

namespace {

// Word-wrapping text of the differential fuzzer (verification/correctness):
// kind 1 wraps words, kind 2 has a fixed size, kind 3 also clamps its height
// to the offered height.
struct Words {
  int kind = 1;
  std::vector<float> words;
  float space = 4.0f;
  float lineH = 17.0f;
  float fixedW = 10.0f, fixedH = 10.0f;
  float snapScale = 0.0f; // > 0: sizes rounded up to the 1/snapScale grid
  bool snapClamp = false; // widths clamped to the at-most width
};

YGSize measureWords(
    YGNodeConstRef node,
    float w,
    YGMeasureMode wm,
    float h,
    YGMeasureMode hm) {
  const Words* c = static_cast<const Words*>(YGNodeGetContext(node));
  const auto snap = [c](float v) {
    return c->snapScale > 0.0f ? std::ceil(v * c->snapScale) / c->snapScale : v;
  };
  if (c->kind == 2) {
    float fw = snap(c->fixedW);
    if (c->snapClamp && wm == YGMeasureModeAtMost && fw > w) {
      fw = w;
    }
    return YGSize{fw, snap(c->fixedH)};
  }
  const float maxW =
      (wm == YGMeasureModeUndefined || std::isnan(w)) ? INFINITY : w;
  float lineW = 0.0f, widest = 0.0f;
  int lines = c->words.empty() ? 0 : 1;
  for (const float ww : c->words) {
    const float cand = lineW + c->space + ww;
    if (lineW == 0.0f) {
      lineW = ww;
    } else if (cand <= maxW) {
      lineW = cand;
    } else {
      widest = std::max(widest, lineW);
      lineW = ww;
      ++lines;
    }
  }
  widest = std::max(widest, lineW);
  float rw = wm == YGMeasureModeExactly ? w : snap(widest);
  float rh = snap(static_cast<float>(lines) * c->lineH);
  if (c->kind == 3) {
    if (hm == YGMeasureModeExactly) {
      rh = h;
    } else if (hm == YGMeasureModeAtMost) {
      rh = std::min(rh, h);
    }
  }
  if (c->snapClamp && wm == YGMeasureModeAtMost && rw > w) {
    rw = w;
  }
  return YGSize{rw, rh};
}

YGNodeRef cloneWith(YGNodeRef n, YGConfigConstRef config, YGMeasureFunc f) {
  YGNodeRef c = YGNodeNewWithConfig(config);
  YGNodeCopyStyle(c, n);
  YGNodeSetContext(c, YGNodeGetContext(n));
  if (YGNodeHasMeasureFunc(n)) {
    YGNodeSetMeasureFunc(c, f);
  }
  YGNodeSetNodeType(c, YGNodeGetNodeType(n));
  for (size_t i = 0; i < YGNodeGetChildCount(n); ++i) {
    YGNodeInsertChild(c, cloneWith(YGNodeGetChild(n, i), config, f), i);
  }
  return c;
}

// Bit-for-bit comparison with a fresh stock layout of a clone.
void expectIdenticalToFreshStock(
    YGNodeRef root,
    YGConfigConstRef config,
    YGMeasureFunc f,
    float ownerWidth = YGUndefined,
    float ownerHeight = YGUndefined) {
  YGNodeRef fresh = cloneWith(root, config, f);
  const bool enabled = YGFastPathIsEnabled();
  YGFastPathSetEnabled(false);
  YGNodeCalculateLayout(fresh, ownerWidth, ownerHeight, YGDirectionLTR);
  YGFastPathSetEnabled(enabled);
  const auto a = layoutOf(root);
  const auto b = layoutOf(fresh);
  ASSERT_EQ(a.size(), b.size());
  for (size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(a[i].left, b[i].left) << "node " << i;
    EXPECT_EQ(a[i].top, b[i].top) << "node " << i;
    EXPECT_EQ(a[i].width, b[i].width) << "node " << i;
    EXPECT_EQ(a[i].height, b[i].height) << "node " << i;
  }
  YGNodeFreeRecursive(fresh);
}

// Lays root out with the fast path; true if it served the layout.
bool layoutFast(YGNodeRef root, float ownerWidth, float ownerHeight) {
  YGFastPathSetEnabled(true);
  const uint64_t hits = YGFastPathHits();
  YGNodeCalculateLayout(root, ownerWidth, ownerHeight, YGDirectionLTR);
  return YGFastPathHits() == hits + 1;
}

} // namespace

TEST_F(
    YGFastPathTest,
    stretched_text_keeps_exact_size_with_fractional_padding) {
  // The final size of an exactly sized text is the size offered, not the
  // cached content size plus padding (49.9999962 instead of 50).
  for (float scale : {0.0f, 3.0f}) {
    static Words w;
    w.kind = 2;
    w.fixedW = 20.0f;
    w.fixedH = 10.0f;
    YGConfigRef config = YGConfigNew();
    YGConfigSetPointScaleFactor(config, scale);
    YGNodeRef root = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(root, 50.0f);
    YGNodeStyleSetHeight(root, 100.0f);
    YGNodeRef t = YGNodeNewWithConfig(config);
    YGNodeStyleSetPadding(t, YGEdgeLeft, 0.1f);
    YGNodeStyleSetPadding(t, YGEdgeRight, 0.1f);
    YGNodeSetContext(t, &w);
    YGNodeSetMeasureFunc(t, measureWords);
    YGNodeInsertChild(root, t, 0);
    EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined))
        << YGFastPathLastFallbackReason();
    expectIdenticalToFreshStock(root, config, measureWords);
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }
}

TEST_F(YGFastPathTest, stretched_text_keeps_measured_size_with_border) {
  // A text stretched across a parent sized to it keeps the size it was
  // measured at (Yoga reuses the measurement), with padding and border added
  // in Yoga's order.
  static float glyphs[] = {7, 13, 22};
  for (float scale : {0.0f, 3.0f}) {
    for (float& g : glyphs) {
      YGConfigRef config = YGConfigNew();
      YGConfigSetPointScaleFactor(config, scale);
      YGNodeRef root = YGNodeNewWithConfig(config);
      YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
      YGNodeStyleSetWidth(root, 390.0f);
      YGNodeStyleSetHeight(root, 100.0f);
      YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
      YGNodeRef col = YGNodeNewWithConfig(config);
      YGNodeStyleSetPadding(col, YGEdgeHorizontal, 0.7f);
      YGNodeStyleSetBorder(col, YGEdgeLeft, 0.3f);
      YGNodeInsertChild(root, col, 0);
      YGNodeRef t = YGNodeNewWithConfig(config);
      YGNodeStyleSetPadding(t, YGEdgeLeft, 0.1f);
      YGNodeStyleSetPadding(t, YGEdgeRight, 0.2f);
      YGNodeStyleSetBorder(t, YGEdgeLeft, 0.3f);
      YGNodeStyleSetBorder(t, YGEdgeRight, 0.7f);
      YGNodeSetContext(t, &g);
      YGNodeSetMeasureFunc(t, measurePixelText);
      YGNodeInsertChild(col, t, 0);
      EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined))
          << YGFastPathLastFallbackReason();
      expectIdenticalToFreshStock(root, config, measurePixelText);
      YGNodeFreeRecursive(root);
      YGConfigFree(config);
    }
  }
}

TEST_F(YGFastPathTest, text_measured_at_noisy_exact_width_keeps_its_size) {
  // A growing text is measured at an exact width with float noise
  // (122.000038). Yoga measures it at 122 too, earlier in the same layout,
  // and later reuses that measurement: the noisy size must not come back
  // (122.333 after rounding instead of 122). Minimised by the fuzzer.
  YGConfigRef cfg = YGConfigNew();
  YGConfigSetPointScaleFactor(cfg, 3.0f);
  YGNodeRef root = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetAlignContent(root, (YGAlign)0);
  YGNodeStyleSetWidth(root, 1161.0f);
  YGNodeStyleSetHeight(root, 1741.0f);
  YGNodeStyleSetBorder(root, YGEdgeAll, 1.66666675f);
  YGNodeRef root_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_0, (YGFlexDirection)3);
  YGNodeStyleSetAlignSelf(root_0, (YGAlign)4);
  YGNodeStyleSetGap(root_0, YGGutterAll, 4.33333349f);
  YGNodeRef root_0_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlex(root_0_0, 1.0f);
  YGNodeStyleSetPadding(root_0_0, YGEdgeLeft, 0.0f);
  YGNodeStyleSetPadding(root_0_0, YGEdgeHorizontal, 11.8999996f);
  YGNodeStyleSetPadding(root_0_0, YGEdgeAll, 8.0f);
  YGNodeRef root_0_0_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_0_0_0, YGFlexDirectionRow);
  YGNodeStyleSetDisplay(root_0_0_0, (YGDisplay)1);
  YGNodeStyleSetWidth(root_0_0_0, 206.5f);
  YGNodeStyleSetHeight(root_0_0_0, 127.0f);
  YGNodeInsertChild(root_0_0, root_0_0_0, 0);
  YGNodeInsertChild(root_0, root_0_0, 0);
  YGNodeRef root_0_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_0_1, YGFlexDirectionRow);
  YGNodeStyleSetJustifyContent(root_0_1, (YGJustify)5);
  YGNodeStyleSetGap(root_0_1, YGGutterAll, 10.666667f);
  YGNodeRef root_0_1_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root_0_1_0, (YGJustify)6);
  YGNodeStyleSetFlex(root_0_1_0, 1.0f);
  YGNodeStyleSetFlexShrink(root_0_1_0, 1.0f);
  YGNodeStyleSetMargin(root_0_1_0, YGEdgeTop, 15.333333f);
  YGNodeStyleSetBorder(root_0_1_0, YGEdgeTop, 1.66666675f);
  YGNodeStyleSetBorder(root_0_1_0, YGEdgeRight, 0.400000006f);
  YGNodeStyleSetGap(root_0_1_0, YGGutterAll, 4.33333349f);
  static Words t0;
  t0.kind = 1;
  t0.space = 4.0f;
  t0.lineH = 17.0f;
  t0.fixedW = 64.0999985f;
  t0.fixedH = 26.2000008f;
  t0.words = {26.2999992f, 61.0f};
  YGNodeSetContext(root_0_1_0, &t0);
  YGNodeSetMeasureFunc(root_0_1_0, measureWords);
  YGNodeInsertChild(root_0_1, root_0_1_0, 0);
  YGNodeRef root_0_1_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root_0_1_1, (YGJustify)2);
  YGNodeStyleSetAlignContent(root_0_1_1, (YGAlign)0);
  YGNodeStyleSetFlexShrink(root_0_1_1, 1.0f);
  YGNodeStyleSetWidth(root_0_1_1, 278.0f);
  YGNodeStyleSetHeight(root_0_1_1, 34.6666679f);
  YGNodeStyleSetBorder(root_0_1_1, YGEdgeBottom, 2.0f);
  YGNodeStyleSetBorder(root_0_1_1, YGEdgeHorizontal, 3.20000005f);
  YGNodeInsertChild(root_0_1, root_0_1_1, 1);
  YGNodeRef root_0_1_2 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_0_1_2, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root_0_1_2, (YGAlign)2);
  YGNodeStyleSetDisplay(root_0_1_2, (YGDisplay)1);
  YGNodeStyleSetFlexShrink(root_0_1_2, 1.0f);
  YGNodeStyleSetWidth(root_0_1_2, 27.333334f);
  YGNodeStyleSetHeight(root_0_1_2, 47.0f);
  YGNodeStyleSetMaxHeight(root_0_1_2, 91.6666641f);
  YGNodeStyleSetBorder(root_0_1_2, YGEdgeTop, 3.20000005f);
  YGNodeInsertChild(root_0_1, root_0_1_2, 2);
  YGNodeRef root_0_1_3 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetAlignItems(root_0_1_3, (YGAlign)3);
  YGNodeStyleSetAlignSelf(root_0_1_3, (YGAlign)3);
  YGNodeStyleSetWidth(root_0_1_3, 116.5f);
  YGNodeStyleSetHeight(root_0_1_3, 15.1000004f);
  YGNodeStyleSetMinWidth(root_0_1_3, 14.0f);
  YGNodeStyleSetMaxWidth(root_0_1_3, 302.333344f);
  YGNodeInsertChild(root_0_1, root_0_1_3, 3);
  YGNodeRef root_0_1_4 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexGrow(root_0_1_4, 2.0f);
  YGNodeStyleSetWidth(root_0_1_4, 122.0f);
  YGNodeStyleSetMinHeight(root_0_1_4, 40.3333321f);
  YGNodeStyleSetMaxWidth(root_0_1_4, 241.899994f);
  static Words t1;
  t1.kind = 1;
  t1.space = 4.0f;
  t1.lineH = 14.0f;
  t1.fixedW = 49.9000015f;
  t1.fixedH = 16.333334f;
  t1.words = {74.4000015f, 18.7999992f, 20.6000004f, 43.0f, 53.0f, 45.7000008f};
  YGNodeSetContext(root_0_1_4, &t1);
  YGNodeSetMeasureFunc(root_0_1_4, measureWords);
  YGNodeInsertChild(root_0_1, root_0_1_4, 4);
  YGNodeInsertChild(root, root_0, 0);
  YGNodeRef root_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetWidth(root_1, 271.666656f);
  YGNodeStyleSetPadding(root_1, YGEdgeTop, 14.0f);
  YGNodeStyleSetBorder(root_1, YGEdgeRight, 0.400000006f);
  YGNodeStyleSetMargin(root_1, YGEdgeStart, 14.8999996f);
  static Words t2;
  t2.kind = 1;
  t2.space = 4.0f;
  t2.lineH = 15.0f;
  t2.fixedW = 108.0f;
  t2.fixedH = 6.0f;
  t2.words = {38.0f, 11.6999998f, 24.0f};
  YGNodeSetContext(root_1, &t2);
  YGNodeSetMeasureFunc(root_1, measureWords);
  YGNodeInsertChild(root, root_1, 1);
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  YGNodeInsertChild(root_0, root_0_1, 1);
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  YGNodeRemoveChild(root_0_1, root_0_1_1);
  YGNodeFree(root_0_1_1);
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  YGNodeStyleSetAlignItems(root_0_1, YGAlignFlexStart);
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  expectIdenticalToFreshStock(root, cfg, measureWords);
  YGNodeFreeRecursive(root);
  YGConfigFree(cfg);
}

TEST_F(YGFastPathTest, aborted_layout_leaves_no_text_measurements) {
  // The first layout is abandoned (a text overflows the width offered) after
  // measuring a text at a narrow width. That measurement (more lines) must
  // not be reused later (height 224 instead of 179). Minimised by the fuzzer.
  YGConfigRef cfg = YGConfigNew();
  YGConfigSetPointScaleFactor(cfg, 1.0f);
  YGNodeRef root = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root, (YGJustify)6);
  YGNodeStyleSetWidth(root, 860.0f);
  YGNodeStyleSetHeight(root, 427.0f);
  YGNodeStyleSetBorder(root, YGEdgeLeft, 1.0f);
  YGNodeStyleSetMargin(root, YGEdgeRight, 2.0f);
  YGNodeStyleSetPadding(root, YGEdgeBottom, 8.0f);
  YGNodeStyleSetBorder(root, YGEdgeVertical, 2.0f);
  YGNodeRef root_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root_0, (YGJustify)4);
  YGNodeStyleSetAlignItems(root_0, (YGAlign)3);
  YGNodeStyleSetAlignSelf(root_0, (YGAlign)4);
  YGNodeRef root_0_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetAlignItems(root_0_0, (YGAlign)2);
  YGNodeStyleSetFlex(root_0_0, 1.0f);
  YGNodeStyleSetWidth(root_0_0, 59.0f);
  YGNodeStyleSetHeight(root_0_0, 50.0f);
  YGNodeStyleSetMaxWidth(root_0_0, 229.0f);
  YGNodeStyleSetMargin(root_0_0, YGEdgeLeft, 12.0f);
  YGNodeRef root_0_0_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlex(root_0_0_0, 1.0f);
  YGNodeStyleSetWidth(root_0_0_0, 55.0f);
  YGNodeStyleSetHeight(root_0_0_0, 5.0f);
  YGNodeStyleSetMaxHeight(root_0_0_0, 299.5f);
  YGNodeInsertChild(root_0_0, root_0_0_0, 0);
  YGNodeRef root_0_0_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_0_0_1, YGFlexDirectionRow);
  YGNodeStyleSetJustifyContent(root_0_0_1, (YGJustify)2);
  YGNodeStyleSetAlignContent(root_0_0_1, (YGAlign)8);
  YGNodeStyleSetBorder(root_0_0_1, YGEdgeLeft, 0.0f);
  YGNodeStyleSetMargin(root_0_0_1, YGEdgeTop, 0.0f);
  YGNodeRef root_0_0_1_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_0_0_1_0, YGFlexDirectionRow);
  YGNodeStyleSetJustifyContent(root_0_0_1_0, (YGJustify)4);
  YGNodeStyleSetWidth(root_0_0_1_0, 227.0f);
  YGNodeStyleSetHeight(root_0_0_1_0, 161.0f);
  YGNodeInsertChild(root_0_0_1, root_0_0_1_0, 0);
  YGNodeRef root_0_0_1_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_0_0_1_1, YGFlexDirectionRow);
  YGNodeStyleSetDirection(root_0_0_1_1, (YGDirection)1);
  YGNodeStyleSetWidth(root_0_0_1_1, 249.0f);
  YGNodeStyleSetHeight(root_0_0_1_1, 70.5f);
  YGNodeInsertChild(root_0_0_1, root_0_0_1_1, 1);
  YGNodeRef root_0_0_1_2 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root_0_0_1_2, (YGJustify)5);
  YGNodeStyleSetMargin(root_0_0_1_2, YGEdgeRight, 0.0f);
  static Words t0;
  t0.kind = 1;
  t0.space = 4.0f;
  t0.lineH = 22.3999996f;
  t0.fixedW = 1.0f;
  t0.fixedH = 29.0f;
  t0.words = {
      44.2000008f,
      22.6000004f,
      74.8000031f,
      21.0f,
      78.0f,
      65.0f,
      20.6000004f,
      38.0f,
      55.0f,
      79.0f};
  YGNodeSetContext(root_0_0_1_2, &t0);
  YGNodeSetMeasureFunc(root_0_0_1_2, measureWords);
  YGNodeInsertChild(root_0_0_1, root_0_0_1_2, 2);
  YGNodeInsertChild(root_0_0, root_0_0_1, 1);
  YGNodeInsertChild(root_0, root_0_0, 0);
  YGNodeRef root_0_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root_0_1, (YGJustify)4);
  YGNodeStyleSetAlignSelf(root_0_1, (YGAlign)2);
  YGNodeStyleSetFlexGrow(root_0_1, 2.0f);
  YGNodeStyleSetMinWidth(root_0_1, 115.0f);
  YGNodeStyleSetPadding(root_0_1, YGEdgeLeft, 7.0f);
  YGNodeStyleSetPadding(root_0_1, YGEdgeStart, 12.0f);
  YGNodeStyleSetPadding(root_0_1, YGEdgeEnd, 12.0f);
  YGNodeStyleSetGap(root_0_1, YGGutterAll, 10.5f);
  YGNodeRef root_0_1_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_0_1_0, YGFlexDirectionRow);
  YGNodeStyleSetFlex(root_0_1_0, 1.0f);
  YGNodeStyleSetWidth(root_0_1_0, 202.0f);
  YGNodeStyleSetHeight(root_0_1_0, 124.0f);
  YGNodeStyleSetMinWidth(root_0_1_0, 114.5f);
  YGNodeStyleSetMargin(root_0_1_0, YGEdgeRight, 16.0f);
  YGNodeStyleSetBorder(root_0_1_0, YGEdgeHorizontal, 0.0f);
  YGNodeStyleSetPadding(root_0_1_0, YGEdgeAll, 14.0f);
  YGNodeInsertChild(root_0_1, root_0_1_0, 0);
  YGNodeInsertChild(root_0, root_0_1, 1);
  YGNodeInsertChild(root, root_0, 0);
  EXPECT_FALSE(layoutFast(root, 419, 756));
  YGNodeStyleSetFlexDirection(root_0, YGFlexDirectionRow);
  static Words t1;
  t1.lineH = 19.3999996f;
  t1.words = {
      43.2999992f, 80.0f, 61.5999985f, 45.9000015f, 68.1999969f, 18.2000008f};
  YGNodeRef tx = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(tx, YGFlexDirectionRow);
  YGNodeStyleSetAlignSelf(tx, YGAlignCenter);
  YGNodeStyleSetHeight(tx, 18.0f);
  YGNodeStyleSetMaxHeight(tx, 247.0f);
  YGNodeSetContext(tx, &t1);
  YGNodeSetMeasureFunc(tx, measureWords);
  YGNodeInsertChild(root_0, tx, 1);
  EXPECT_TRUE(layoutFast(root, 419, 756)) << YGFastPathLastFallbackReason();
  expectIdenticalToFreshStock(root, cfg, measureWords, 419, 756);
  YGNodeFreeRecursive(root);
  YGConfigFree(cfg);
}

TEST_F(YGFastPathTest, node_type_change_through_measure_func_is_rounded_again) {
  // YGNodeSetMeasureFunc changes the node type (Text, or Default when the
  // function is removed), which changes the node's pixel rounding.
  static Words w;
  w.words = {33.4f};
  YGConfigRef config = YGConfigNew();
  YGConfigSetPointScaleFactor(config, 3.0f);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100.0f);
  YGNodeStyleSetHeight(root, 100.0f);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeRef t = YGNodeNewWithConfig(config);
  YGNodeSetContext(t, &w);
  YGNodeSetMeasureFunc(t, measureWords);
  YGNodeInsertChild(root, t, 0);
  YGNodeRef box = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(box, 10.0f);
  YGNodeStyleSetHeight(box, 10.0f);
  YGNodeInsertChild(root, box, 1);
  YGNodeSetNodeType(t, YGNodeTypeDefault);
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  const float defaultWidth = YGNodeLayoutGetWidth(t);
  YGNodeSetMeasureFunc(t, measureWords); // type -> Text
  YGNodeStyleSetWidth(box, 11.0f); // an unrelated edit
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  EXPECT_NE(defaultWidth, YGNodeLayoutGetWidth(t))
      << "test needs a type-dependent width";
  expectIdenticalToFreshStock(root, config, measureWords);
  // A clean tree: only the type changes.
  YGNodeSetNodeType(t, YGNodeTypeDefault);
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  EXPECT_EQ(defaultWidth, YGNodeLayoutGetWidth(t));
  expectIdenticalToFreshStock(root, config, measureWords);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST_F(YGFastPathTest, removed_measure_func_clears_text_size) {
  // A node that is no longer a text has no measured content size.
  for (bool addChild : {false, true}) {
    static Words w;
    w.words = {40.0f, 50.0f, 60.0f};
    w.lineH = 20.0f;
    YGConfigRef config = YGConfigNew();
    YGConfigSetPointScaleFactor(config, 3.0f);
    YGNodeRef root = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(root, 300.0f);
    YGNodeStyleSetHeight(root, 400.0f);
    YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
    YGNodeRef t = YGNodeNewWithConfig(config);
    YGNodeSetContext(t, &w);
    YGNodeSetMeasureFunc(t, measureWords);
    YGNodeInsertChild(root, t, 0);
    EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
    YGNodeSetMeasureFunc(t, nullptr);
    YGNodeStyleSetPadding(t, YGEdgeAll, 1.0f);
    if (addChild) {
      YGNodeRef c = YGNodeNewWithConfig(config);
      YGNodeStyleSetWidth(c, 10.0f);
      YGNodeStyleSetHeight(c, 10.0f);
      YGNodeInsertChild(t, c, 0);
    }
    EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
    expectIdenticalToFreshStock(root, config, measureWords);
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }
}

TEST_F(
    YGFastPathTest,
    height_sensitive_text_is_measured_again_when_parent_shrinks) {
  // The text is measured against its parent's fixed height. When a new
  // sibling shrinks the parent to 0, the text must be measured again
  // although its own constraints did not change.
  static Words w;
  w.kind = 3;
  w.lineH = 22.4f;
  w.words = {14.2f};
  YGConfigRef config = YGConfigNew();
  YGConfigSetPointScaleFactor(config, 3.0f);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 958.0f);
  YGNodeRef col = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(col, YGAlignCenter);
  YGNodeStyleSetFlexShrink(col, 1.0f);
  YGNodeStyleSetFlexBasis(col, 97.0f);
  YGNodeStyleSetMaxWidth(col, 399.0f);
  YGNodeStyleSetGap(col, YGGutterAll, 9.0f);
  YGNodeRef p = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlex(p, 1.0f);
  YGNodeStyleSetFlexGrow(p, 1.0f);
  YGNodeStyleSetWidth(p, 199.0f);
  YGNodeStyleSetHeight(p, 143.0f);
  YGNodeStyleSetPadding(p, YGEdgeEnd, 14.0f);
  YGNodeStyleSetMargin(p, YGEdgeAll, 8.0f);
  YGNodeRef t = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignSelf(t, YGAlignFlexEnd);
  YGNodeStyleSetWidth(t, 53.0f);
  YGNodeSetContext(t, &w);
  YGNodeSetMeasureFunc(t, measureWords);
  YGNodeInsertChild(p, t, 0);
  YGNodeInsertChild(col, p, 0);
  YGNodeInsertChild(root, col, 0);
  EXPECT_TRUE(layoutFast(root, 363.0f, 676.0f));
  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetJustifyContent(sibling, YGJustifySpaceEvenly);
  YGNodeStyleSetFlexGrow(sibling, 1.0f);
  YGNodeStyleSetFlexBasis(sibling, 159.0f);
  YGNodeStyleSetWidth(sibling, 99.5f);
  YGNodeStyleSetHeight(sibling, 93.0f);
  YGNodeInsertChild(col, sibling, 0);
  EXPECT_TRUE(layoutFast(root, 363.0f, 676.0f));
  expectIdenticalToFreshStock(root, config, measureWords, 363.0f, 676.0f);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST_F(YGFastPathTest, reordering_many_children_compacts_and_matches_stock) {
  // Reordering children leaves unused slots behind; past a threshold the
  // cache is compacted (slots renumbered, text caches moved). Removed
  // subtrees are mounted again after the compaction.
  Rng r(7);
  YGConfigRef config = YGConfigNew();
  YGConfigSetPointScaleFactor(config, 3.0f);
  std::vector<float> glyphs(160);
  std::vector<YGNodeRef> texts;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 390.0f);
  YGNodeStyleSetHeight(root, 844.0f);
  YGNodeRef list = YGNodeNewWithConfig(config);
  YGNodeInsertChild(root, list, 0);
  for (int i = 0; i < 160; ++i) {
    YGNodeRef row = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeStyleSetPadding(row, YGEdgeAll, 2.5f);
    YGNodeStyleSetGap(row, YGGutterColumn, 4.0f);
    glyphs[i] = static_cast<float>(r.range(2, 60));
    YGNodeRef t = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexShrink(t, 1.0f);
    YGNodeSetContext(t, &glyphs[i]);
    YGNodeSetMeasureFunc(t, measurePixelText);
    YGNodeInsertChild(row, t, 0);
    texts.push_back(t);
    YGNodeRef icon = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(icon, 20.0f);
    YGNodeStyleSetHeight(icon, 20.0f);
    YGNodeInsertChild(row, icon, 1);
    YGNodeInsertChild(list, row, static_cast<size_t>(i));
  }
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  std::vector<YGNodeRef> unmounted;
  for (int round = 0; round < 24; ++round) {
    // Move a block of rows to the front, unmount one and remount another.
    std::vector<YGNodeRef> kids;
    for (size_t k = 0; k < YGNodeGetChildCount(list); ++k) {
      kids.push_back(YGNodeGetChild(list, k));
    }
    const size_t cut = static_cast<size_t>(r.range(1, 100));
    std::rotate(
        kids.begin(), kids.begin() + static_cast<long>(cut), kids.end());
    YGNodeSetChildren(list, kids.data(), kids.size());
    YGNodeRef gone = YGNodeGetChild(list, static_cast<size_t>(r.range(0, 120)));
    YGNodeRemoveChild(list, gone);
    unmounted.push_back(gone);
    if (round % 3 == 2) {
      YGNodeRef back = unmounted.front();
      unmounted.erase(unmounted.begin());
      YGNodeInsertChild(list, back, static_cast<size_t>(r.range(0, 100)));
    }
    const size_t edited = static_cast<size_t>(r.range(0, 159));
    glyphs[edited] += 3.0f;
    YGNodeMarkDirty(texts[edited]);
    EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined))
        << "round " << round << ": " << YGFastPathLastFallbackReason();
    expectIdenticalToFreshStock(root, config, measurePixelText);
  }
  for (YGNodeRef n : unmounted) {
    YGNodeFreeRecursive(n);
  }
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST_F(YGFastPathTest, set_children_and_remove_all_children_match_stock) {
  Screen s(11, 12, 3.0f, true);
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
  std::vector<YGNodeRef> kids;
  for (size_t k = 0; k < YGNodeGetChildCount(s.root); ++k) {
    kids.push_back(YGNodeGetChild(s.root, k));
  }
  std::reverse(kids.begin(), kids.end());
  YGNodeSetChildren(s.root, kids.data(), kids.size());
  EXPECT_TRUE(layoutFast(s.root, YGUndefined, YGUndefined));
  expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
  YGNodeRef first = YGNodeGetChild(s.root, 0);
  std::vector<YGNodeRef> grand;
  for (size_t k = 0; k < YGNodeGetChildCount(first); ++k) {
    grand.push_back(YGNodeGetChild(first, k));
  }
  YGNodeRemoveAllChildren(first);
  EXPECT_TRUE(layoutFast(s.root, YGUndefined, YGUndefined));
  expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
  YGNodeSetChildren(first, grand.data(), grand.size());
  EXPECT_TRUE(layoutFast(s.root, YGUndefined, YGUndefined));
  expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
}

TEST_F(YGFastPathTest, releasing_caches_between_layouts_keeps_results) {
  Screen s(5, 10, 3.0f, true);
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
  const auto before = layoutOf(s.root);
  YGFastPathReleaseCaches();
  s.text[0] += 5.0f;
  YGNodeMarkDirty(s.nodes[s.nodes.size() - 1]);
  YGNodeStyleSetWidth(s.root, 360.0f);
  YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
  expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
  YGNodeStyleSetWidth(s.root, 390.0f);
  YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
  expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
  EXPECT_EQ(before.size(), layoutOf(s.root).size());
}

TEST_F(YGFastPathTest, reverse_directions_with_gaps_match_stock_exactly) {
  // Sizes and positions summed in Yoga's order (leading padding first,
  // a gap before every item but the first) give bit-identical results with
  // fractional values.
  for (YGFlexDirection dir :
       {YGFlexDirectionRow,
        YGFlexDirectionRowReverse,
        YGFlexDirectionColumn,
        YGFlexDirectionColumnReverse}) {
    for (float scale : {0.0f, 3.0f}) {
      YGConfigRef config = YGConfigNew();
      YGConfigSetPointScaleFactor(config, scale);
      static float glyphs[] = {3, 9, 14, 5};
      YGNodeRef root = YGNodeNewWithConfig(config);
      YGNodeStyleSetWidth(root, 391.7f);
      YGNodeStyleSetHeight(root, 600.3f);
      YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
      YGNodeRef box = YGNodeNewWithConfig(config);
      YGNodeStyleSetFlexDirection(box, dir);
      YGNodeStyleSetPadding(box, YGEdgeLeft, 1.3f);
      YGNodeStyleSetPadding(box, YGEdgeRight, 2.9f);
      YGNodeStyleSetPadding(box, YGEdgeTop, 0.7f);
      YGNodeStyleSetPadding(box, YGEdgeBottom, 3.1f);
      YGNodeStyleSetGap(box, YGGutterAll, 6.1f);
      YGNodeInsertChild(root, box, 0);
      for (size_t k = 0; k < 4; ++k) {
        YGNodeRef c = YGNodeNewWithConfig(config);
        YGNodeStyleSetMargin(c, YGEdgeLeft, 0.1f * static_cast<float>(k));
        YGNodeStyleSetMargin(c, YGEdgeBottom, 0.3f);
        if (k % 2 == 0) {
          YGNodeSetContext(c, &glyphs[k]);
          YGNodeSetMeasureFunc(c, measurePixelText);
        } else {
          YGNodeStyleSetWidth(c, 10.1f * static_cast<float>(k));
          YGNodeStyleSetHeight(c, 7.7f);
        }
        YGNodeInsertChild(box, c, k);
      }
      EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined))
          << YGFastPathLastFallbackReason();
      expectIdenticalToFreshStock(root, config, measurePixelText);
      YGNodeFreeRecursive(root);
      YGConfigFree(config);
    }
  }
}

namespace {

float gOverflow = 0.0f;

// A text a little wider than the at-most width it is offered.
YGSize measureOverflowing(
    YGNodeConstRef /*node*/,
    float width,
    YGMeasureMode widthMode,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  if (widthMode == YGMeasureModeUndefined) {
    return {100.0f, 20.0f};
  }
  if (widthMode == YGMeasureModeExactly) {
    return {width, 20.0f};
  }
  return {std::min(100.0f, width) + gOverflow, 20.0f};
}

} // namespace

TEST_F(YGFastPathTest, text_overflow_within_tolerance_is_served) {
  // A measured width within 1e-4 of the at-most width is not an overflow
  // (Yoga compares sizes inexactly); a larger one depends on measurement
  // order and is left to the regular algorithm.
  for (float overflow : {1e-5f, 2e-3f}) {
    gOverflow = overflow;
    YGConfigRef config = YGConfigNew();
    YGNodeRef root = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(root, 60.0f);
    YGNodeStyleSetHeight(root, 100.0f);
    YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
    YGNodeRef t = YGNodeNewWithConfig(config);
    YGNodeSetMeasureFunc(t, measureOverflowing);
    YGNodeInsertChild(root, t, 0);
    EXPECT_EQ(layoutFast(root, YGUndefined, YGUndefined), overflow < 1e-4f)
        << YGFastPathLastFallbackReason();
    expectIdenticalToFreshStock(root, config, measureOverflowing);
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }
}

TEST_F(
    YGFastPathTest,
    moved_subtree_does_not_bring_back_old_text_measurements) {
  // A subtree moved to a parent that is refreshed before its old parent is
  // already linked at its new place when the old place is dropped. Its text
  // measurements must not be kept as those of a detached subtree: after the
  // text changes, a later move would reuse them. Parents are refreshed in
  // tree order, so every combination of places is tried.
  for (int from = 0; from < 7; ++from) {
    for (int via = 0; via < 7; ++via) {
      for (int to = 0; to < 7; ++to) {
        if (via == from || to == via) {
          continue;
        }
        static Words w;
        w.words = {68.0f, 42.6f, 67.1f};
        w.lineH = 16.4f;
        YGConfigRef config = YGConfigNew();
        YGConfigSetPointScaleFactor(config, 2.0f);
        YGNodeRef root = YGNodeNewWithConfig(config);
        YGNodeStyleSetWidth(root, 300.0f);
        YGNodeStyleSetHeight(root, 400.0f);
        // root, two children and two grandchildren under each.
        YGNodeRef places[7] = {root};
        for (size_t k = 1; k < 7; ++k) {
          places[k] = YGNodeNewWithConfig(config);
          YGNodeRef parent = k < 3 ? root : places[1 + (k - 3) / 2];
          YGNodeInsertChild(parent, places[k], YGNodeGetChildCount(parent));
        }
        YGNodeRef s = YGNodeNewWithConfig(config);
        YGNodeStyleSetFlexDirection(s, YGFlexDirectionRow);
        YGNodeStyleSetWidth(s, 97.5f);
        YGNodeRef t = YGNodeNewWithConfig(config);
        YGNodeSetContext(t, &w);
        YGNodeSetMeasureFunc(t, measureWords);
        YGNodeInsertChild(s, t, 0);
        YGNodeInsertChild(places[from], s, 0);
        EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
        YGNodeRemoveChild(places[from], s);
        YGNodeInsertChild(places[via], s, 0);
        EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
        w.words[0] = 69.8f;
        YGNodeMarkDirty(t);
        EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
        YGNodeRemoveChild(places[via], s);
        YGNodeInsertChild(places[to], s, 0);
        EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
        SCOPED_TRACE(
            "from " + std::to_string(from) + " via " + std::to_string(via) +
            " to " + std::to_string(to));
        expectIdenticalToFreshStock(root, config, measureWords);
        YGNodeFreeRecursive(root);
        YGConfigFree(config);
      }
    }
  }
}

TEST_F(YGFastPathTest, text_is_measured_again_when_ancestor_height_shrinks) {
  // An ancestor's max height shrinks the height offered to a text inside a
  // fit-content container. Yoga measures the text again (its cached
  // measurement no longer fits), and that measurement settles the text's
  // exact width (207.5, not the noisy 207.50008 that rounds to 208). The
  // container's fit-content result must not be reused for the new height.
  // Minimised by the fuzzer.
  YGConfigRef cfg = YGConfigNew();
  YGConfigSetPointScaleFactor(cfg, 2.0f);
  YGNodeRef root = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root, (YGJustify)3);
  YGNodeStyleSetAlignSelf(root, (YGAlign)3);
  YGNodeStyleSetWidth(root, 724.0f);
  YGNodeStyleSetHeight(root, 722.0f);
  YGNodeStyleSetPadding(root, YGEdgeLeft, 14.0f);
  YGNodeStyleSetPadding(root, YGEdgeRight, 1.60000002f);
  YGNodeStyleSetMargin(root, YGEdgeBottom, 3.0f);
  YGNodeStyleSetMargin(root, YGEdgeEnd, 14.5f);
  YGNodeRef root_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_0, (YGFlexDirection)3);
  YGNodeStyleSetFlexBasis(root_0, 0.0f);
  YGNodeStyleSetWidth(root_0, 246.5f);
  YGNodeStyleSetHeight(root_0, 143.5f);
  YGNodeStyleSetGap(root_0, YGGutterAll, 10.0f);
  static Words t0;
  t0.snapScale = 2.0f;
  t0.snapClamp = true;
  t0.kind = 1;
  t0.space = 4.0f;
  t0.lineH = 15.0f;
  t0.fixedW = 71.0f;
  t0.fixedH = 12.8999996f;
  t0.words = {33.0f, 29.6000004f};
  YGNodeSetContext(root_0, &t0);
  YGNodeSetMeasureFunc(root_0, measureWords);
  YGNodeInsertChild(root, root_0, 0);
  YGNodeRef root_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetAlignItems(root_1, (YGAlign)2);
  YGNodeStyleSetBorder(root_1, YGEdgeBottom, 3.0f);
  YGNodeRef root_1_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0, (YGFlexDirection)2);
  YGNodeStyleSetJustifyContent(root_1_0, (YGJustify)5);
  YGNodeStyleSetWidth(root_1_0, 227.666672f);
  YGNodeStyleSetMaxHeight(root_1_0, 243.0f);
  YGNodeRef root_1_0_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_0, (YGFlexDirection)3);
  YGNodeStyleSetDirection(root_1_0_0, (YGDirection)1);
  YGNodeStyleSetHeight(root_1_0_0, 196.0f);
  YGNodeStyleSetPadding(root_1_0_0, YGEdgeLeft, 6.0f);
  YGNodeStyleSetPadding(root_1_0_0, YGEdgeTop, 16.0f);
  static Words t1;
  t1.snapScale = 2.0f;
  t1.snapClamp = true;
  t1.kind = 1;
  t1.space = 4.0f;
  t1.lineH = 20.0f;
  t1.fixedW = 85.0f;
  t1.fixedH = 56.6666679f;
  t1.words = {
      12.6000004f, 27.0f, 49.9000015f, 39.0f, 20.1000004f, 34.4000015f, 41.0f};
  YGNodeSetContext(root_1_0_0, &t1);
  YGNodeSetMeasureFunc(root_1_0_0, measureWords);
  YGNodeInsertChild(root_1_0, root_1_0_0, 0);
  YGNodeRef root_1_0_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_1, (YGFlexDirection)3);
  YGNodeStyleSetAlignItems(root_1_0_1, (YGAlign)1);
  YGNodeStyleSetFlexGrow(root_1_0_1, 2.0f);
  YGNodeStyleSetPadding(root_1_0_1, YGEdgeLeft, 10.6000004f);
  YGNodeStyleSetMargin(root_1_0_1, YGEdgeTop, 2.0f);
  YGNodeStyleSetGap(root_1_0_1, YGGutterAll, 9.0f);
  YGNodeRef root_1_0_1_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root_1_0_1_0, (YGJustify)4);
  YGNodeStyleSetAlignSelf(root_1_0_1_0, (YGAlign)4);
  YGNodeStyleSetFlex(root_1_0_1_0, 1.0f);
  YGNodeStyleSetFlexBasis(root_1_0_1_0, 12.1999998f);
  YGNodeStyleSetWidth(root_1_0_1_0, 83.0f);
  YGNodeStyleSetHeight(root_1_0_1_0, 71.5f);
  YGNodeStyleSetMinWidth(root_1_0_1_0, 32.6666679f);
  YGNodeInsertChild(root_1_0_1, root_1_0_1_0, 0);
  YGNodeRef root_1_0_1_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_1_1, (YGFlexDirection)1);
  YGNodeStyleSetAlignSelf(root_1_0_1_1, (YGAlign)4);
  YGNodeStyleSetWidth(root_1_0_1_1, 59.0f);
  YGNodeStyleSetHeight(root_1_0_1_1, 80.6666641f);
  YGNodeStyleSetMinWidth(root_1_0_1_1, 102.333336f);
  YGNodeStyleSetMaxWidth(root_1_0_1_1, 166.5f);
  YGNodeStyleSetPadding(root_1_0_1_1, YGEdgeLeft, 7.66666651f);
  YGNodeStyleSetMargin(root_1_0_1_1, YGEdgeBottom, 14.0f);
  YGNodeInsertChild(root_1_0_1, root_1_0_1_1, 1);
  YGNodeRef root_1_0_1_2 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_1_2, (YGFlexDirection)1);
  YGNodeStyleSetFlex(root_1_0_1_2, 1.0f);
  YGNodeStyleSetWidth(root_1_0_1_2, 191.0f);
  YGNodeStyleSetBorder(root_1_0_1_2, YGEdgeTop, 3.0f);
  YGNodeStyleSetMargin(root_1_0_1_2, YGEdgeRight, 0.5f);
  YGNodeStyleSetBorder(root_1_0_1_2, YGEdgeVertical, 3.0f);
  YGNodeStyleSetPadding(root_1_0_1_2, YGEdgeAll, 16.666666f);
  YGNodeStyleSetGap(root_1_0_1_2, YGGutterAll, 9.5f);
  YGNodeRef root_1_0_1_2_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_1_2_0, (YGFlexDirection)2);
  YGNodeStyleSetJustifyContent(root_1_0_1_2_0, (YGJustify)6);
  YGNodeStyleSetAlignItems(root_1_0_1_2_0, (YGAlign)1);
  YGNodeStyleSetWidth(root_1_0_1_2_0, 238.600006f);
  YGNodeStyleSetBorder(root_1_0_1_2_0, YGEdgeTop, 3.0f);
  static Words t2;
  t2.snapScale = 2.0f;
  t2.snapClamp = true;
  t2.kind = 1;
  t2.space = 4.0f;
  t2.lineH = 17.0f;
  t2.fixedW = 26.0f;
  t2.fixedH = 21.0f;
  t2.words = {
      80.5f,
      22.7000008f,
      36.9000015f,
      64.0f,
      38.5999985f,
      41.0f,
      30.1000004f,
      13.5f,
      64.9000015f,
      19.0f,
      63.0f,
      68.0f};
  YGNodeSetContext(root_1_0_1_2_0, &t2);
  YGNodeSetMeasureFunc(root_1_0_1_2_0, measureWords);
  YGNodeInsertChild(root_1_0_1_2, root_1_0_1_2_0, 0);
  YGNodeInsertChild(root_1_0_1, root_1_0_1_2, 2);
  YGNodeRef root_1_0_1_3 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_1_3, (YGFlexDirection)2);
  YGNodeStyleSetFlexShrink(root_1_0_1_3, 1.0f);
  YGNodeStyleSetPadding(root_1_0_1_3, YGEdgeLeft, 16.0f);
  YGNodeStyleSetPadding(root_1_0_1_3, YGEdgeTop, 5.33333349f);
  YGNodeStyleSetMargin(root_1_0_1_3, YGEdgeRight, 5.0f);
  YGNodeStyleSetMargin(root_1_0_1_3, YGEdgeHorizontal, 2.0f);
  YGNodeStyleSetBorder(root_1_0_1_3, YGEdgeHorizontal, 3.0f);
  YGNodeStyleSetPadding(root_1_0_1_3, YGEdgeAll, 8.0f);
  YGNodeStyleSetGap(root_1_0_1_3, YGGutterAll, 0.600000024f);
  static Words t3;
  t3.snapScale = 2.0f;
  t3.snapClamp = true;
  t3.kind = 1;
  t3.space = 4.0f;
  t3.lineH = 21.0f;
  t3.fixedW = 81.3333359f;
  t3.fixedH = 54.6666679f;
  t3.words = {
      39.0f,
      57.7999992f,
      19.5f,
      56.5f,
      29.2000008f,
      26.0f,
      36.0f,
      80.6999969f,
      22.5f,
      32.5999985f,
      29.3999996f,
      55.0f};
  YGNodeSetContext(root_1_0_1_3, &t3);
  YGNodeSetMeasureFunc(root_1_0_1_3, measureWords);
  YGNodeInsertChild(root_1_0_1, root_1_0_1_3, 3);
  YGNodeRef root_1_0_1_4 = YGNodeNewWithConfig(cfg);
  YGNodeRef root_1_0_1_4_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_1_4_0, (YGFlexDirection)3);
  YGNodeStyleSetFlexGrow(root_1_0_1_4_0, 1.0f);
  YGNodeStyleSetWidth(root_1_0_1_4_0, 274.0f);
  YGNodeStyleSetHeight(root_1_0_1_4_0, 71.6666641f);
  YGNodeStyleSetBorder(root_1_0_1_4_0, YGEdgeLeft, 2.0f);
  YGNodeStyleSetBorder(root_1_0_1_4_0, YGEdgeRight, 3.5f);
  YGNodeRef root_1_0_1_4_0_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetAlignItems(root_1_0_1_4_0_0, (YGAlign)3);
  YGNodeStyleSetMargin(root_1_0_1_4_0_0, YGEdgeTop, 11.8999996f);
  YGNodeStyleSetBorder(root_1_0_1_4_0_0, YGEdgeBottom, 0.5f);
  YGNodeStyleSetPadding(root_1_0_1_4_0_0, YGEdgeHorizontal, 5.19999981f);
  YGNodeStyleSetBorder(root_1_0_1_4_0_0, YGEdgeHorizontal, 1.0f);
  YGNodeStyleSetMargin(root_1_0_1_4_0_0, YGEdgeVertical, 2.0f);
  YGNodeInsertChild(root_1_0_1_4_0, root_1_0_1_4_0_0, 0);
  YGNodeInsertChild(root_1_0_1_4, root_1_0_1_4_0, 0);
  YGNodeRef root_1_0_1_4_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetAlignSelf(root_1_0_1_4_1, (YGAlign)4);
  YGNodeStyleSetPositionType(root_1_0_1_4_1, (YGPositionType)0);
  YGNodeStyleSetDisplay(root_1_0_1_4_1, (YGDisplay)1);
  YGNodeStyleSetWidth(root_1_0_1_4_1, 113.5f);
  YGNodeStyleSetHeight(root_1_0_1_4_1, 64.6666641f);
  YGNodeStyleSetBorder(root_1_0_1_4_1, YGEdgeRight, 1.0f);
  YGNodeStyleSetGap(root_1_0_1_4_1, YGGutterAll, 6.0f);
  YGNodeInsertChild(root_1_0_1_4, root_1_0_1_4_1, 1);
  YGNodeInsertChild(root_1_0_1, root_1_0_1_4, 4);
  YGNodeInsertChild(root_1_0, root_1_0_1, 1);
  YGNodeRef root_1_0_2 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_2, (YGFlexDirection)3);
  YGNodeStyleSetJustifyContent(root_1_0_2, (YGJustify)5);
  YGNodeStyleSetHeight(root_1_0_2, 74.6666641f);
  YGNodeStyleSetMargin(root_1_0_2, YGEdgeRight, 12.5f);
  YGNodeStyleSetMargin(root_1_0_2, YGEdgeBottom, 5.69999981f);
  static Words t4;
  t4.snapScale = 2.0f;
  t4.snapClamp = true;
  t4.kind = 2;
  t4.space = 4.0f;
  t4.lineH = 20.0f;
  t4.fixedW = 80.5f;
  t4.fixedH = 13.6000004f;
  t4.words = {
      35.0f,
      45.0f,
      18.7000008f,
      41.7999992f,
      44.7999992f,
      30.5f,
      28.0f,
      54.0f,
      23.5f,
      24.8999996f,
      76.0f};
  YGNodeSetContext(root_1_0_2, &t4);
  YGNodeSetMeasureFunc(root_1_0_2, measureWords);
  YGNodeInsertChild(root_1_0, root_1_0_2, 2);
  YGNodeRef root_1_0_3 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetHeight(root_1_0_3, 166.899994f);
  YGNodeStyleSetMaxHeight(root_1_0_3, 221.0f);
  YGNodeRef root_1_0_3_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexShrink(root_1_0_3_0, 1.0f);
  YGNodeStyleSetBorder(root_1_0_3_0, YGEdgeStart, 3.0f);
  YGNodeStyleSetPadding(root_1_0_3_0, YGEdgeEnd, 6.0f);
  YGNodeStyleSetMargin(root_1_0_3_0, YGEdgeVertical, 2.66666675f);
  YGNodeRef root_1_0_3_0_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root_1_0_3_0_0, (YGJustify)3);
  YGNodeStyleSetFlexShrink(root_1_0_3_0_0, 1.0f);
  YGNodeStyleSetFlexBasis(root_1_0_3_0_0, 165.333328f);
  YGNodeStyleSetWidth(root_1_0_3_0_0, 7.5999999f);
  YGNodeStyleSetMargin(root_1_0_3_0_0, YGEdgeBottom, 8.0f);
  YGNodeStyleSetBorder(root_1_0_3_0_0, YGEdgeBottom, 3.9000001f);
  static Words t5;
  t5.snapScale = 2.0f;
  t5.snapClamp = true;
  t5.kind = 1;
  t5.space = 4.0f;
  t5.lineH = 20.0f;
  t5.fixedW = 108.099998f;
  t5.fixedH = 25.3999996f;
  t5.words = {
      66.9000015f, 11.0f, 61.7000008f, 73.9000015f, 60.2000008f, 73.0f, 36.0f};
  YGNodeSetContext(root_1_0_3_0_0, &t5);
  YGNodeSetMeasureFunc(root_1_0_3_0_0, measureWords);
  YGNodeInsertChild(root_1_0_3_0, root_1_0_3_0_0, 0);
  YGNodeRef root_1_0_3_0_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_3_0_1, (YGFlexDirection)1);
  YGNodeStyleSetJustifyContent(root_1_0_3_0_1, (YGJustify)2);
  YGNodeStyleSetWidth(root_1_0_3_0_1, 178.600006f);
  YGNodeStyleSetHeight(root_1_0_3_0_1, 29.6000004f);
  YGNodeStyleSetPadding(root_1_0_3_0_1, YGEdgeRight, 15.666667f);
  YGNodeStyleSetMargin(root_1_0_3_0_1, YGEdgeBottom, 11.0f);
  YGNodeInsertChild(root_1_0_3_0, root_1_0_3_0_1, 1);
  YGNodeRef root_1_0_3_0_2 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_3_0_2, (YGFlexDirection)3);
  YGNodeStyleSetJustifyContent(root_1_0_3_0_2, (YGJustify)6);
  YGNodeStyleSetWidth(root_1_0_3_0_2, 81.5f);
  YGNodeStyleSetHeight(root_1_0_3_0_2, 39.5f);
  YGNodeStyleSetMargin(root_1_0_3_0_2, YGEdgeBottom, 2.66666675f);
  YGNodeInsertChild(root_1_0_3_0, root_1_0_3_0_2, 2);
  YGNodeRef root_1_0_3_0_3 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root_1_0_3_0_3, (YGJustify)5);
  YGNodeStyleSetWidth(root_1_0_3_0_3, 38.3333321f);
  YGNodeStyleSetPadding(root_1_0_3_0_3, YGEdgeRight, 13.333333f);
  YGNodeStyleSetBorder(root_1_0_3_0_3, YGEdgeRight, 2.70000005f);
  static Words t6;
  t6.snapScale = 2.0f;
  t6.snapClamp = true;
  t6.kind = 1;
  t6.space = 4.0f;
  t6.lineH = 14.0f;
  t6.fixedW = 80.1999969f;
  t6.fixedH = 5.5f;
  t6.words = {
      16.0f,
      35.7999992f,
      48.0f,
      78.9000015f,
      56.7000008f,
      69.0f,
      50.0f,
      76.5f,
      79.9000015f};
  YGNodeSetContext(root_1_0_3_0_3, &t6);
  YGNodeSetMeasureFunc(root_1_0_3_0_3, measureWords);
  YGNodeInsertChild(root_1_0_3_0, root_1_0_3_0_3, 3);
  YGNodeInsertChild(root_1_0_3, root_1_0_3_0, 0);
  YGNodeRef root_1_0_3_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_0_3_1, (YGFlexDirection)1);
  YGNodeStyleSetBorder(root_1_0_3_1, YGEdgeTop, 0.666666687f);
  YGNodeStyleSetPadding(root_1_0_3_1, YGEdgeRight, 2.33333325f);
  static Words t7;
  t7.snapScale = 2.0f;
  t7.snapClamp = true;
  t7.kind = 1;
  t7.space = 4.0f;
  t7.lineH = 21.0f;
  t7.fixedW = 58.3333321f;
  t7.fixedH = 44.6666679f;
  t7.words = {
      33.0f,
      30.0f,
      40.7999992f,
      78.4000015f,
      70.5999985f,
      51.2999992f,
      48.0f,
      63.2000008f,
      72.1999969f,
      79.3000031f,
      33.0f};
  YGNodeSetContext(root_1_0_3_1, &t7);
  YGNodeSetMeasureFunc(root_1_0_3_1, measureWords);
  YGNodeInsertChild(root_1_0_3, root_1_0_3_1, 1);
  YGNodeInsertChild(root_1_0, root_1_0_3, 3);
  YGNodeInsertChild(root_1, root_1_0, 0);
  YGNodeRef root_1_1 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_1_1, (YGFlexDirection)1);
  YGNodeStyleSetAlignItems(root_1_1, (YGAlign)2);
  YGNodeStyleSetOverflow(root_1_1, (YGOverflow)1);
  YGNodeStyleSetDirection(root_1_1, (YGDirection)1);
  YGNodeStyleSetFlex(root_1_1, 1.0f);
  YGNodeStyleSetWidth(root_1_1, 47.3333321f);
  YGNodeStyleSetHeight(root_1_1, 1.0f);
  YGNodeStyleSetMinWidth(root_1_1, 14.0f);
  YGNodeStyleSetBorder(root_1_1, YGEdgeLeft, 3.5f);
  YGNodeStyleSetBorder(root_1_1, YGEdgeRight, 2.33333325f);
  YGNodeStyleSetPadding(root_1_1, YGEdgeAll, 14.666667f);
  YGNodeStyleSetGap(root_1_1, YGGutterAll, 0.0f);
  YGNodeInsertChild(root_1, root_1_1, 1);
  YGNodeInsertChild(root, root_1, 1);
  YGNodeRef root_2 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetJustifyContent(root_2, (YGJustify)5);
  YGNodeStyleSetAlignItems(root_2, (YGAlign)3);
  YGNodeStyleSetFlexGrow(root_2, 1.0f);
  YGNodeStyleSetWidth(root_2, 73.3333359f);
  YGNodeStyleSetHeight(root_2, 146.333328f);
  YGNodeInsertChild(root, root_2, 2);
  YGNodeRef root_3 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_3, (YGFlexDirection)3);
  YGNodeStyleSetFlexShrink(root_3, 1.0f);
  YGNodeStyleSetMaxWidth(root_3, 286.0f);
  YGNodeStyleSetBorder(root_3, YGEdgeLeft, 0.666666687f);
  YGNodeRef root_3_0 = YGNodeNewWithConfig(cfg);
  YGNodeStyleSetFlexDirection(root_3_0, (YGFlexDirection)3);
  YGNodeStyleSetJustifyContent(root_3_0, (YGJustify)4);
  YGNodeStyleSetHeight(root_3_0, 88.3333359f);
  YGNodeStyleSetPadding(root_3_0, YGEdgeLeft, 2.70000005f);
  YGNodeStyleSetBorder(root_3_0, YGEdgeRight, 0.0f);
  YGNodeStyleSetGap(root_3_0, YGGutterAll, 5.66666651f);
  static Words t8;
  t8.snapScale = 2.0f;
  t8.snapClamp = true;
  t8.kind = 1;
  t8.space = 4.0f;
  t8.lineH = 22.3999996f;
  t8.fixedW = 114.5f;
  t8.fixedH = 42.2000008f;
  t8.words = {
      27.0f,
      48.0f,
      79.0f,
      41.0f,
      57.7999992f,
      61.7000008f,
      31.7999992f,
      11.6999998f,
      51.4000015f,
      78.8000031f,
      26.0f,
      56.0f};
  YGNodeSetContext(root_3_0, &t8);
  YGNodeSetMeasureFunc(root_3_0, measureWords);
  YGNodeInsertChild(root_3, root_3_0, 0);
  YGNodeInsertChild(root, root_3, 3);
  EXPECT_TRUE(layoutFast(root, 413, 793));
  YGNodeStyleSetMaxHeight(root_1_0, 59.0999985f);
  EXPECT_TRUE(layoutFast(root, 413, 793));
  expectIdenticalToFreshStock(root, cfg, measureWords, 413, 793);
  YGNodeFreeRecursive(root);
  YGConfigFree(cfg);
}

TEST_F(YGFastPathTest, is_enabled_by_default) {
  EXPECT_TRUE(YGFastPathIsEnabled());
}

TEST_F(YGFastPathTest, layout_events_are_published_while_subscribed) {
  // The fast path publishes no per-node events: the regular algorithm lays
  // out while anyone subscribes to them.
  YGNodeRef root = YGNodeNew();
  YGNodeStyleSetWidth(root, 100.0f);
  YGNodeStyleSetHeight(root, 100.0f);
  YGNodeRef child = YGNodeNew();
  YGNodeStyleSetHeight(child, 10.0f);
  YGNodeInsertChild(root, child, 0);
  int nodeLayouts = 0;
  facebook::yoga::Event::subscribe([&](YGNodeConstRef,
                                       facebook::yoga::Event::Type type,
                                       facebook::yoga::Event::Data) {
    if (type == facebook::yoga::Event::NodeLayout) {
      ++nodeLayouts;
    }
  });
  EXPECT_FALSE(layoutFast(root, YGUndefined, YGUndefined));
  EXPECT_GT(nodeLayouts, 0);
  facebook::yoga::Event::reset();
  YGNodeRef root2 = YGNodeNew();
  YGNodeStyleSetWidth(root2, 100.0f);
  YGNodeStyleSetHeight(root2, 100.0f);
  YGNodeInsertChild(root2, YGNodeNew(), 0);
  EXPECT_TRUE(layoutFast(root2, YGUndefined, YGUndefined));
  YGNodeFreeRecursive(root2);
  YGNodeFreeRecursive(root);
}

TEST_F(YGFastPathTest, trees_with_clone_callback_use_regular_algorithm) {
  // A clone callback marks a persistent tree: the regular algorithm clones
  // only the nodes it visits and reuses the caches of the shared ones.
  YGConfigRef config = YGConfigNew();
  YGConfigSetCloneNodeFunc(
      config, [](YGNodeConstRef node, YGNodeConstRef, size_t) {
        return YGNodeClone(node);
      });
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100.0f);
  YGNodeStyleSetHeight(root, 100.0f);
  YGNodeInsertChild(root, YGNodeNewWithConfig(config), 0);
  EXPECT_FALSE(layoutFast(root, YGUndefined, YGUndefined));
  EXPECT_STREQ(
      "clone callback (persistent tree)", YGFastPathLastFallbackReason());
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST_F(YGFastPathTest, text_laid_out_alone_then_mounted_matches_stock) {
  // A text laid out on its own (here capped by a max height) is measured by
  // the regular algorithm; mounting it afterwards must not reuse a wrong
  // size.
  static Words w;
  w.words = {75.0f, 65.5f, 58.5f, 44.0f, 10.6f, 35.9f, 38.5f, 12.0f};
  w.lineH = 15.0f;
  YGConfigRef config = YGConfigNew();
  YGConfigSetPointScaleFactor(config, 3.0f);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 400.0f);
  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(text, 69.3333359f);
  YGNodeStyleSetMaxHeight(text, 116.333336f);
  YGNodeSetContext(text, &w);
  YGNodeSetMeasureFunc(text, measureWords);
  EXPECT_FALSE(layoutFast(text, YGUndefined, YGUndefined));
  EXPECT_STREQ("measure-function root", YGFastPathLastFallbackReason());
  expectIdenticalToFreshStock(text, config, measureWords);
  YGNodeInsertChild(root, text, 0);
  layoutFast(root, YGUndefined, YGUndefined);
  expectIdenticalToFreshStock(root, config, measureWords);
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

namespace {
int gMeasureCalls = 0;
YGSize countingMeasure(
    YGNodeConstRef node,
    float w,
    YGMeasureMode wm,
    float h,
    YGMeasureMode hm) {
  ++gMeasureCalls;
  return measureWords(node, w, wm, h, hm);
}
} // namespace

TEST_F(YGFastPathTest, single_flexible_text_is_measured_as_often_as_in_stock) {
  // The single flexible child of an exact column gets flex basis 0: Yoga
  // never measures its content height, and measures it at all only if its
  // width is not exact. (When it is not stretched, the fast path measures it
  // once more than Yoga, with the same results; see the PR notes.)
  for (YGAlign align : {YGAlignStretch, YGAlignCenter}) {
    static Words w;
    w.words = {40.0f, 50.0f, 60.0f};
    int calls[2];
    float sizes[2][2];
    for (int fast = 0; fast < 2; ++fast) {
      YGNodeRef root = YGNodeNew();
      YGNodeStyleSetWidth(root, 100.0f);
      YGNodeStyleSetHeight(root, 100.0f);
      YGNodeStyleSetAlignItems(root, align);
      YGNodeRef text = YGNodeNew();
      YGNodeSetContext(text, &w);
      YGNodeSetMeasureFunc(text, countingMeasure);
      YGNodeStyleSetFlexGrow(text, 1.0f);
      YGNodeStyleSetFlexShrink(text, 1.0f);
      YGNodeInsertChild(root, text, 0);
      gMeasureCalls = 0;
      YGFastPathSetEnabled(fast != 0);
      const uint64_t hits = YGFastPathHits();
      YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
      EXPECT_EQ(fast != 0, YGFastPathHits() == hits + 1);
      calls[fast] = gMeasureCalls;
      sizes[fast][0] = YGNodeLayoutGetWidth(text);
      sizes[fast][1] = YGNodeLayoutGetHeight(text);
      YGNodeFreeRecursive(root);
    }
    EXPECT_EQ(calls[0] + (align == YGAlignStretch ? 0 : 1), calls[1])
        << "align " << align;
    EXPECT_EQ(sizes[0][0], sizes[1][0]);
    EXPECT_EQ(sizes[0][1], sizes[1][1]);
  }
}

TEST_F(
    YGFastPathTest,
    regular_layout_after_fast_reuses_flex_basis_measurements) {
  // The fast path records the flex-basis measurements the regular algorithm
  // would make, so that a later regular layout of a clone reuses them as it
  // would its own: it clones (and lays out again) the same nodes.
  for (float growB0 : {0.0f, 1.0f}) {
    bool shared[2];
    for (int fast = 0; fast < 2; ++fast) {
      YGConfigRef config = YGConfigNew();
      YGNodeRef root = YGNodeNewWithConfig(config);
      YGNodeStyleSetWidth(root, 100.0f);
      YGNodeStyleSetHeight(root, 100.0f);
      YGNodeRef a = YGNodeNewWithConfig(config);
      YGNodeStyleSetFlexGrow(a, 1.0f);
      YGNodeStyleSetFlexBasis(a, 15.0f);
      YGNodeInsertChild(root, a, 0);
      YGNodeRef b = YGNodeNewWithConfig(config);
      YGNodeStyleSetFlexGrow(b, 1.0f);
      YGNodeInsertChild(root, b, 1);
      YGNodeRef b0 = YGNodeNewWithConfig(config);
      YGNodeStyleSetFlexBasis(b0, 10.0f);
      YGNodeStyleSetFlexGrow(b0, growB0);
      YGNodeStyleSetMaxWidth(b0, 50.0f);
      YGNodeStyleSetMargin(b0, YGEdgeHorizontal, 2.0f);
      YGNodeInsertChild(b, b0, 0);
      YGNodeRef b1 = YGNodeNewWithConfig(config);
      YGNodeStyleSetFlexBasis(b1, 25.0f);
      YGNodeStyleSetPadding(b1, YGEdgeHorizontal, 3.0f);
      YGNodeInsertChild(b, b1, 1);
      if (fast != 0) {
        EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
      } else {
        YGFastPathSetEnabled(false);
        YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
      }
      YGNodeRef a2 = YGNodeClone(a);
      YGNodeRef b2 = YGNodeClone(b);
      YGNodeRef root2 = YGNodeClone(root);
      YGNodeStyleSetFlexGrow(a2, 0.0f);
      YGNodeStyleSetFlexBasis(a2, 40.0f);
      YGNodeRemoveAllChildren(root2);
      YGNodeInsertChild(root2, a2, 0);
      YGNodeInsertChild(root2, b2, 1);
      // Shared children: the regular algorithm lays this tree out.
      YGFastPathSetEnabled(true);
      EXPECT_FALSE(layoutFast(root2, YGUndefined, YGUndefined));
      shared[fast] = YGNodeGetChild(b2, 0) == b0 && YGNodeGetChild(b2, 1) == b1;
      expectIdenticalToFreshStock(root2, config, measureWords);
      YGNodeFreeRecursive(root2);
      YGNodeFreeRecursive(root);
      YGConfigFree(config);
    }
    EXPECT_EQ(shared[0], shared[1]) << growB0;
  }
}

TEST_F(YGFastPathTest, text_is_measured_again_when_it_stops_being_single_flex) {
  // The single flexible child of a fixed-height column is not measured for
  // its content height; once a flexible sibling joins it, it is.
  for (int edit = 0; edit < 3; ++edit) {
    static Words w;
    w.words = {53.2f, 46.5f, 36.0f, 78.3f, 52.0f, 38.8f, 15.4f, 21.6f};
    w.lineH = 18.0f;
    YGConfigRef config = YGConfigNew();
    YGNodeRef top = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(top, 120.0f);
    YGNodeStyleSetHeight(top, 700.0f);
    YGNodeRef root = YGNodeNewWithConfig(config);
    YGNodeStyleSetHeight(root, 600.0f);
    YGNodeInsertChild(top, root, 0);
    YGNodeRef text = YGNodeNewWithConfig(config);
    YGNodeSetContext(text, &w);
    YGNodeSetMeasureFunc(text, measureWords);
    YGNodeStyleSetFlexGrow(text, 2.0f);
    YGNodeStyleSetFlexShrink(text, 1.0f);
    YGNodeInsertChild(root, text, 0);
    YGNodeRef other = YGNodeNewWithConfig(config);
    YGNodeStyleSetHeight(other, 30.0f);
    YGNodeInsertChild(root, other, 1);
    EXPECT_TRUE(layoutFast(top, YGUndefined, YGUndefined));
    if (edit == 0) {
      YGNodeStyleSetFlexGrow(other, 1.0f); // a second flexible child
    } else if (edit == 1) {
      YGNodeRef sib = YGNodeNewWithConfig(config);
      YGNodeStyleSetFlexGrow(sib, 1.0f);
      YGNodeInsertChild(root, sib, 1);
    } else {
      YGNodeStyleSetHeightAuto(root); // no longer a fixed height
    }
    EXPECT_TRUE(layoutFast(top, YGUndefined, YGUndefined));
    expectIdenticalToFreshStock(top, config, measureWords);
    YGNodeFreeRecursive(top);
    YGConfigFree(config);
  }
}
