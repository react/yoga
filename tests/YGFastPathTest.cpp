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

#include <cmath>
#include <random>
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
  YGFastPathSetEnabled(false);
  YGNodeCalculateLayout(fresh, YGUndefined, YGUndefined, YGDirectionLTR);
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
    YGFastPathSetEnabled(false);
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
