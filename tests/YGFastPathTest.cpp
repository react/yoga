/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// Differential tests for the fast path (yoga/YGFastPath.h): every
// layout is computed twice, once by stock Yoga and once with the fast path
// enabled, and the results must be identical.

#include <gtest/gtest.h>
#include <yoga/YGFastPath.h>
#include <yoga/Yoga.h>
#include <yoga/event/event.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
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

TEST_F(YGFastPathTest, incremental_edits_match_stock_layout) {
  for (uint32_t seed = 1; seed <= 20; ++seed) {
    for (bool withText : {false, true}) {
      Screen s(seed, 10, 3.0f, withText);
      // The same tree and edits, laid out only by the regular algorithm. A
      // layout from scratch can differ from it by a pixel: it rounds nodes it
      // does not visit again from their rounded frames.
      Screen stock(seed, 10, 3.0f, withText);
      Rng r(seed * 7919);
      const auto layoutBoth = [&]() {
        YGFastPathSetEnabled(true);
        YGNodeCalculateLayout(s.root, YGUndefined, YGUndefined, YGDirectionLTR);
        YGFastPathSetEnabled(false);
        YGNodeCalculateLayout(
            stock.root, YGUndefined, YGUndefined, YGDirectionLTR);
      };
      layoutBoth();
      for (int step = 0; step < 30; ++step) {
        const auto i = static_cast<size_t>(
            r.range(1, static_cast<int>(s.nodes.size()) - 1));
        const int kind = r.range(0, 6);
        const int value = r.range(0, 1 << 16);
        const auto pick = [&](int lo, int hi) {
          return lo + value % (hi - lo + 1);
        };
        for (YGNodeRef n : {s.nodes[i], stock.nodes[i]}) {
          switch (kind) {
            case 0:
              YGNodeStyleSetFlexGrow(n, static_cast<float>(pick(0, 2)));
              break;
            case 1:
              YGNodeStyleSetPadding(
                  n, YGEdgeLeft, static_cast<float>(pick(0, 12)));
              break;
            case 2:
              YGNodeStyleSetMargin(
                  n, YGEdgeBottom, static_cast<float>(pick(0, 8)));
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
                    static_cast<float>(pick(1, 80));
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
                  n, static_cast<YGAlign>(pick(YGAlignAuto, YGAlignStretch)));
              break;
          }
        }
        layoutBoth();
        expectSame(layoutOf(s.root), layoutOf(stock.root));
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
    YGNodeStyleSetAspectRatio(s->nodes[2], 2.0f);
    YGNodeStyleSetMarginPercent(s->nodes.back(), YGEdgeLeft, 5.0f);
  }
  YGFastPathSetEnabled(false);
  YGNodeCalculateLayout(stock.root, YGUndefined, YGUndefined, YGDirectionLTR);
  const uint64_t hits = YGFastPathHits();
  YGFastPathSetEnabled(true);
  YGNodeCalculateLayout(fast.root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(YGFastPathHits(), hits);
  expectSame(layoutOf(fast.root), layoutOf(stock.root));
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

TEST_F(YGFastPathTest, max_size_below_padding_matches_stock) {
  EXPECT_TRUE(compareWithStock(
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

TEST_F(YGFastPathTest, degenerate_content_box_matches_stock) {
  // A text in a node whose padding exceeds its size: stock Yoga's result
  // depends on its measurement order.
  static float glyphs = 12;
  EXPECT_TRUE(compareWithStock(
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

TEST_F(YGFastPathTest, structural_edits_after_degenerate_layout) {
  // An incremental layout turns degenerate, and structural edits follow.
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
  // Nothing to lay out: like the regular algorithm, keep the layout.
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_EQ(textWidth, YGNodeLayoutGetWidth(t));
  YGNodeStyleSetHeight(root, 101);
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

TEST_F(YGFastPathTest, becomes_eligible_again_after_fallback) {
  Screen s(5, 6, 3.0f, true);
  EXPECT_TRUE(layoutFast(s.root, YGUndefined, YGUndefined));
  for (int i = 0; i < 6; ++i) {
    for (const bool supported : {false, true}) {
      YGNodeStyleSetAspectRatio(s.nodes[2], supported ? YGUndefined : 2.0f);
      YGNodeStyleSetFlexGrow(s.nodes[5], static_cast<float>(i % 2));
      EXPECT_EQ(layoutFast(s.root, YGUndefined, YGUndefined), supported);
    }
    expectSame(layoutOf(s.root), stockLayoutOfClone(s.root, s.config));
  }
}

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

TEST_F(YGFastPathTest, narrow_text_measurement_is_not_reused) {
  // A text overflows the width offered in the first layout. That measurement
  // (more lines) must not be reused later (height 224 instead of 179).
  // Minimised by the fuzzer.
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
  EXPECT_TRUE(layoutFast(root, 419, 756));
  expectIdenticalToFreshStock(root, cfg, measureWords, 419, 756);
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
  // A clean tree, only the type changes: like the regular algorithm, the next
  // layout that has something to lay out rounds the node again.
  const float width = YGNodeLayoutGetWidth(t);
  YGNodeSetNodeType(t, YGNodeTypeDefault);
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  EXPECT_EQ(width, YGNodeLayoutGetWidth(t));
  YGNodeStyleSetWidth(box, 12.0f);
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

TEST_F(YGFastPathTest, text_wider_than_offered_matches_stock) {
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
    EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined))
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
  // width is not exact.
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
    EXPECT_EQ(calls[0], calls[1]) << "align " << align;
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

TEST_F(YGFastPathTest, measurements_made_with_an_older_config_are_not_reused) {
  // The errata change in place, which marks no node dirty, and the regular
  // algorithm measures the column with the changed config. Once the errata are
  // back, the fast path must not make those measurements valid again for the
  // next regular layout.
  YGConfigRef config = YGConfigNew();
  const YGErrata errata = YGConfigGetErrata(config);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 100);
  YGNodeRef column = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(column, 100);
  YGNodeInsertChild(root, column, 0);
  YGNodeRef row = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
  YGNodeStyleSetFlexGrow(row, 0.5f);
  YGNodeStyleSetMaxWidth(row, 60);
  YGNodeInsertChild(column, row, 0);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(row, item, 0);
  YGNodeRef box = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(box, 0.5f);
  YGNodeStyleSetFlexBasis(box, 10);
  YGNodeStyleSetWidth(box, 40);
  YGNodeStyleSetHeight(box, 60);
  YGNodeInsertChild(item, box, 0);
  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(sibling, 20);
  YGNodeInsertChild(root, sibling, 1);

  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  expectIdenticalToFreshStock(root, config, measureWords);

  YGConfigSetErrata(config, YGErrataNone);
  YGNodeStyleSetHeight(sibling, 21);
  EXPECT_FALSE(layoutFast(root, YGUndefined, YGUndefined));

  YGConfigSetErrata(config, errata);
  YGNodeStyleSetHeight(sibling, 22);
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  expectIdenticalToFreshStock(root, config, measureWords);

  YGNodeStyleSetHeight(sibling, 23);
  YGFastPathSetEnabled(false);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  expectIdenticalToFreshStock(root, config, measureWords);

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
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

namespace {

struct HeightOffer {
  float height;
  YGMeasureMode mode;
  bool operator==(const HeightOffer& o) const {
    return mode == o.mode &&
        (height == o.height ||
         (YGFloatIsUndefined(height) && YGFloatIsUndefined(o.height)));
  }
};
std::vector<HeightOffer> gHeightOffers;

// measureWords, recording the heights offered.
YGSize measureWordsRecordingHeights(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float height,
    YGMeasureMode heightMode) {
  gHeightOffers.push_back({height, heightMode});
  return measureWords(node, width, widthMode, height, heightMode);
}

// A text that clips its height to the space it is offered.
YGNodeRef
clippedText(YGConfigConstRef config, Words& w, int lines, float lineH) {
  w.kind = 3;
  w.lineH = lineH;
  w.words.assign(static_cast<size_t>(lines), 200.0f); // one word per line
  YGNodeRef n = YGNodeNewWithConfig(config);
  YGNodeSetContext(n, &w);
  YGNodeSetMeasureFunc(n, measureWordsRecordingHeights);
  return n;
}

} // namespace

TEST_F(YGFastPathTest, clipped_text_is_offered_the_same_heights_as_in_stock) {
  // The content of a container is measured with the space the container is
  // offered, not with the container's own (not yet known) height.
  for (const YGFlexDirection dir :
       {YGFlexDirectionColumn, YGFlexDirectionRow}) {
    for (const YGAlign align : {YGAlignStretch, YGAlignCenter}) {
      for (const int lines : {1, 3, 40}) {
        std::vector<HeightOffer> offers[2];
        std::vector<Rect> layouts[2];
        for (const bool fast : {false, true}) {
          Words w;
          YGConfigRef config = YGConfigNew();
          YGNodeRef root = YGNodeNewWithConfig(config);
          YGNodeStyleSetWidth(root, 300.0f);
          YGNodeStyleSetHeight(root, 400.0f);
          YGNodeRef outer = YGNodeNewWithConfig(config);
          YGNodeStyleSetPadding(outer, YGEdgeAll, 10.0f);
          YGNodeInsertChild(root, outer, 0);
          YGNodeRef card = YGNodeNewWithConfig(config);
          YGNodeStyleSetFlexDirection(card, dir);
          YGNodeStyleSetAlignItems(card, align);
          YGNodeStyleSetMargin(card, YGEdgeTop, 5.0f);
          YGNodeInsertChild(outer, card, 0);
          YGNodeInsertChild(card, clippedText(config, w, lines, 20.0f), 0);
          gHeightOffers.clear();
          YGFastPathSetEnabled(fast);
          const uint64_t hits = YGFastPathHits();
          YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
          EXPECT_EQ(YGFastPathHits(), hits + (fast ? 1 : 0))
              << YGFastPathLastFallbackReason();
          offers[fast] = gHeightOffers;
          layouts[fast] = layoutOf(root);
          YGNodeFreeRecursive(root);
          YGConfigFree(config);
        }
        EXPECT_GT(layouts[0].back().height, 0.0f);
        expectSame(layouts[1], layouts[0]);
        EXPECT_TRUE(offers[1] == offers[0])
            << "dir " << dir << " align " << align << " lines " << lines;
      }
    }
  }
}

TEST_F(YGFastPathTest, clipped_text_height_does_not_depend_on_earlier_layouts) {
  // header (text) + flexible body with cards of clipped texts. Every edit
  // changes the height that is left for the body.
  YGConfigRef config = YGConfigNew();
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 300.0f);
  YGNodeStyleSetHeight(root, 400.0f);
  Words header;
  YGNodeRef headerText = clippedText(config, header, 2, 20.0f);
  YGNodeInsertChild(root, headerText, 0);
  YGNodeRef body = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlex(body, 1.0f);
  YGNodeInsertChild(root, body, 1);
  std::vector<std::unique_ptr<Words>> words;
  for (int i = 0; i < 3; ++i) {
    YGNodeRef card = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(card, YGFlexDirectionRow);
    YGNodeStyleSetAlignItems(card, YGAlignCenter);
    words.push_back(std::make_unique<Words>());
    YGNodeInsertChild(
        card, clippedText(config, *words.back(), 5 * i + 2, 20.0f), 0);
    YGNodeInsertChild(body, card, static_cast<size_t>(i));
  }
  EXPECT_TRUE(layoutFast(root, YGUndefined, YGUndefined));
  expectIdenticalToFreshStock(root, config, measureWords);
  for (const int lines : {5, 12, 16, 1, 19, 3, 14, 2}) {
    header.words.assign(static_cast<size_t>(lines), 200.0f);
    YGNodeMarkDirty(headerText);
    layoutFast(root, YGUndefined, YGUndefined);
    expectIdenticalToFreshStock(root, config, measureWords);
  }
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST_F(YGFastPathTest, clipped_text_offered_different_heights_matches_stock) {
  // The row's content is measured with the 28 its parent has left, but the
  // box makes the row 42 high, and the row is then laid out with that height:
  // the text gets 12 in the first pass and 26 in the second.
  Words w;
  YGConfigRef config = YGConfigNew();
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 400.0f);
  YGNodeStyleSetHeight(root, 28.0f);
  YGNodeRef row = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(row, YGAlignFlexEnd);
  YGNodeInsertChild(root, row, 0);
  YGNodeRef text = clippedText(config, w, 2, 16.0f);
  YGNodeStyleSetMargin(text, YGEdgeTop, 16.0f);
  YGNodeInsertChild(row, text, 0);
  YGNodeRef box = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(box, 50.0f);
  YGNodeStyleSetHeight(box, 42.0f);
  YGNodeInsertChild(row, box, 1);
  for (const YGFlexDirection dir :
       {YGFlexDirectionRow, YGFlexDirectionColumn, YGFlexDirectionRow}) {
    YGNodeStyleSetFlexDirection(row, dir);
    const bool served = layoutFast(root, YGUndefined, YGUndefined);
    EXPECT_TRUE(served);
    if (dir == YGFlexDirectionRow) {
      EXPECT_FLOAT_EQ(YGNodeLayoutGetHeight(text), 26.0f);
    }
    expectIdenticalToFreshStock(root, config, measureWords);
  }
  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// ---------------------------------------------------------------------------
// First layouts whose passes offer a node different sizes. Each tree is one
// that the fast path once laid out differently from the regular algorithm.
// ---------------------------------------------------------------------------
namespace {

// Owns the nodes' config and texts of a small tree.
struct Tree {
  YGConfigRef config = YGConfigNew();
  std::vector<std::unique_ptr<Words>> words;
  YGNodeRef root;

  Tree(float width, float height) {
    root = YGNodeNewWithConfig(config);
    YGNodeStyleSetWidth(root, width);
    YGNodeStyleSetHeight(root, height);
  }
  Tree(const Tree&) = delete;
  Tree& operator=(const Tree&) = delete;
  ~Tree() {
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }
  YGNodeRef add(YGNodeRef parent, YGFlexDirection dir = YGFlexDirectionColumn) {
    YGNodeRef n = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(n, dir);
    YGNodeInsertChild(parent, n, YGNodeGetChildCount(parent));
    return n;
  }
  YGNodeRef box(YGNodeRef parent, float width, float height) {
    YGNodeRef n = add(parent);
    YGNodeStyleSetWidth(n, width);
    YGNodeStyleSetHeight(n, height);
    return n;
  }
  YGNodeRef text(YGNodeRef parent, std::vector<float> widths) {
    YGNodeRef n = add(parent);
    words.push_back(std::make_unique<Words>());
    words.back()->words = std::move(widths);
    YGNodeSetContext(n, words.back().get());
    YGNodeSetMeasureFunc(n, measureWords);
    return n;
  }
  // Lays the tree out and compares it with a fresh stock layout of it.
  bool layout(float ownerWidth = YGUndefined, float ownerHeight = YGUndefined) {
    const bool served = layoutFast(root, ownerWidth, ownerHeight);
    expectIdenticalToFreshStock(
        root, config, measureWords, ownerWidth, ownerHeight);
    return served;
  }
};

void setFlex(YGNodeRef n, float grow, float shrink, float basis) {
  YGNodeStyleSetFlexGrow(n, grow);
  YGNodeStyleSetFlexShrink(n, shrink);
  YGNodeStyleSetFlexBasis(n, basis);
}

} // namespace

TEST_F(YGFastPathTest, text_beside_overflowing_sibling_matches_stock) {
  // The column is measured with 105, where the text takes 3 lines, and then
  // becomes 125 wide, where 2 would do.
  Tree t(105.0f, 200.0f);
  YGNodeStyleSetAlignItems(t.root, YGAlignCenter);
  YGNodeRef column = t.add(t.root);
  YGNodeRef text = t.text(column, {50.0f, 60.0f, 34.0f, 75.0f});
  YGNodeRef box = t.box(column, 125.0f, 10.0f);
  EXPECT_TRUE(t.layout());
  EXPECT_FLOAT_EQ(YGNodeLayoutGetHeight(text), 51.0f);
  EXPECT_FLOAT_EQ(YGNodeLayoutGetWidth(text), 125.0f);
  // The same after edits that change only the widths.
  for (const float width : {60.0f, 150.0f, 100.0f, 130.0f}) {
    YGNodeStyleSetWidth(box, width);
    t.layout();
  }
  for (const float width : {120.0f, 200.0f, 90.0f, 105.0f}) {
    YGNodeStyleSetWidth(t.root, width);
    t.layout();
  }
}

TEST_F(YGFastPathTest, nested_text_beside_overflowing_sibling_matches_stock) {
  // As above, but one level deeper: the height of the inner column differs
  // between the passes.
  Tree t(225.0f, 612.0f);
  YGNodeRef outer = t.add(t.root);
  YGNodeStyleSetAlignItems(outer, YGAlignCenter);
  YGNodeStyleSetPadding(outer, YGEdgeLeft, 15.0f);
  YGNodeRef column = t.add(outer);
  YGNodeRef box = t.box(column, 290.0f, 10.0f);
  YGNodeRef inner = t.add(column);
  YGNodeStyleSetAlignItems(inner, YGAlignFlexStart);
  t.text(inner, {46.0f, 46.0f, 16.0f, 79.0f, 26.0f, 41.0f, 77.0f, 59.0f});
  EXPECT_TRUE(t.layout());
  // Without the overflow, and with a smaller one.
  YGNodeStyleSetWidth(box, 200.0f);
  EXPECT_TRUE(t.layout());
  YGNodeStyleSetWidth(box, 212.0f);
  EXPECT_TRUE(t.layout());
}

TEST_F(YGFastPathTest, row_with_flexible_text_sized_by_content_matches_stock) {
  // The row is measured with its content's width, in which the text gets a
  // width of 0, but the paragraph below makes the column wider.
  Tree t(314.0f, 216.0f);
  YGNodeStyleSetAlignItems(t.root, YGAlignCenter);
  YGNodeRef column = t.add(t.root);
  YGNodeRef row = t.add(column, YGFlexDirectionRow);
  YGNodeRef text = t.text(row, {49.0f, 49.0f});
  YGNodeStyleSetFlex(text, 1.0f);
  t.text(column, {33.0f, 24.0f, 75.0f});
  EXPECT_TRUE(t.layout());
  EXPECT_FLOAT_EQ(YGNodeLayoutGetHeight(row), 34.0f);
  // A text that only shrinks has its own width in both passes.
  setFlex(text, 0.0f, 1.0f, YGUndefined);
  EXPECT_TRUE(t.layout());
}

TEST_F(YGFastPathTest, text_measured_below_its_min_width_matches_stock) {
  // Yoga compares an exact width with the size it cached, to which the min
  // size applies: it keeps the height measured with 88.
  Tree t(400.0f, 400.0f);
  YGNodeRef row = t.add(t.root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(row, 88.0f);
  YGNodeRef text = t.text(row, {27.0f, 52.0f, 65.0f, 73.0f, 38.0f});
  YGNodeStyleSetMinWidth(text, 136.0f);
  EXPECT_TRUE(t.layout());
  EXPECT_FLOAT_EQ(YGNodeLayoutGetHeight(text), 68.0f);
  // It does not measure a text for its width if it has a flex basis.
  YGNodeStyleSetFlexBasis(text, 25.0f);
  EXPECT_TRUE(t.layout());
  EXPECT_FLOAT_EQ(YGNodeLayoutGetHeight(text), 51.0f);
}

TEST_F(YGFastPathTest, text_laid_out_at_its_own_width_is_not_wrapped) {
  // The row is as wide as its text and padding, so the text is offered its own
  // width again, less a rounding error. It is not measured again only if it
  // was measured with the same kind of height before.
  {
    Tree t(409.0f, 724.0f);
    YGNodeStyleSetFlexDirection(t.root, YGFlexDirectionRow);
    YGNodeRef row = t.add(t.root, YGFlexDirectionRow);
    YGNodeStyleSetHeight(row, 101.333336f);
    YGNodeStyleSetPadding(row, YGEdgeHorizontal, 11.8f);
    YGNodeRef text = t.text(row, {10.0f, 36.0f, 27.0f, 53.0f, 64.0f, 73.0f});
    EXPECT_TRUE(t.layout());
    EXPECT_FLOAT_EQ(YGNodeLayoutGetWidth(text), 283.0f);
  }
  for (const float basis : {0.0f, 95.0f}) {
    Tree t(364.0f, 720.0f);
    YGNodeStyleSetFlexDirection(t.root, YGFlexDirectionRow);
    YGNodeRef column = t.add(t.root);
    YGNodeStyleSetAlignItems(column, YGAlignFlexEnd);
    YGNodeStyleSetPadding(column, YGEdgeRight, 5.0f);
    YGNodeRef text = t.text(column, {78.8f, 21.1f});
    YGNodeStyleSetMargin(text, YGEdgeAll, 11.0f);
    setFlex(text, 1.0f, 0.0f, basis);
    EXPECT_TRUE(t.layout());
    EXPECT_FLOAT_EQ(YGNodeLayoutGetWidth(text), 104.0f);
  }
}

TEST_F(YGFastPathTest, offers_that_round_to_the_same_pixel_match_stock) {
  // The text is measured with 144.5, where it wraps, and offered 145, which
  // rounds to the same pixel, in the second pass.
  Tree t(445.0f, 400.0f);
  YGNodeRef row = t.add(t.root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(row, 162.5f);
  YGNodeRef column = t.add(row);
  YGNodeStyleSetAlignItems(column, YGAlignCenter);
  YGNodeStyleSetPadding(column, YGEdgeStart, 12.0f);
  YGNodeStyleSetMargin(column, YGEdgeHorizontal, 3.0f);
  YGNodeRef text = t.text(column, {65.0f, 30.0f, 42.0f});
  t.box(column, 145.0f, 0.0f);
  EXPECT_TRUE(t.layout());
  EXPECT_FLOAT_EQ(YGNodeLayoutGetHeight(text), 34.0f);

  // A text keeps the exact width of an earlier pass (99), if its final one
  // (99.25) rounds to the same pixel.
  Tree u(949.0f, 783.0f);
  YGNodeStyleSetAlignItems(u.root, YGAlignFlexStart);
  column = u.add(u.root);
  row = u.add(column, YGFlexDirectionRow);
  text = u.text(row, {30.0f, 66.0f});
  setFlex(text, 1.0f, 0.0f, 99.0f);
  YGNodeRef box = u.box(row, 50.0f, 10.0f);
  YGNodeStyleSetFlexGrow(box, 3.0f);
  u.box(column, 150.0f, 10.0f);
  u.layout();
  EXPECT_FLOAT_EQ(YGNodeLayoutGetWidth(text), 99.0f);
}

TEST_F(YGFastPathTest, sizes_are_rounded_like_in_stock) {
  // Yoga adds the margins to the sizes it passes down, and subtracts them
  // again: here that decides whether the last word fits.
  Tree t(363.0f, 744.0f);
  YGConfigSetPointScaleFactor(t.config, 0.0f);
  YGNodeRef outer = t.add(t.root);
  YGNodeStyleSetWidth(outer, 125.2f);
  YGNodeStyleSetMargin(outer, YGEdgeLeft, 5.6f);
  YGNodeRef column = t.add(outer);
  YGNodeStyleSetPadding(column, YGEdgeAll, 2.0f);
  YGNodeStyleSetMargin(column, YGEdgeRight, 2.5f);
  YGNodeRef text = t.text(column, {37.0f, 53.5f, 36.4f});
  YGNodeStyleSetBorder(text, YGEdgeAll, 3.9f);
  YGNodeStyleSetPadding(text, YGEdgeEnd, 3.0f);
  YGNodeStyleSetMargin(text, YGEdgeLeft, 14.0f);
  EXPECT_TRUE(t.layout());
}

TEST_F(YGFastPathTest, container_without_room_for_its_content_matches_stock) {
  // The outer column is offered 21 and the inner one, less its margins, -1:
  // Yoga then sizes it without its content. The outer column's final height
  // does not show that.
  for (const bool row : {false, true}) {
    Tree t(200.0f, 200.0f);
    YGNodeStyleSetFlexDirection(
        t.root, row ? YGFlexDirectionRow : YGFlexDirectionColumn);
    (row ? YGNodeStyleSetWidth : YGNodeStyleSetHeight)(t.root, 35.0f);
    YGNodeStyleSetPadding(t.root, YGEdgeAll, 7.0f);
    YGNodeRef outer = t.add(t.root);
    YGNodeRef inner = t.add(outer);
    YGNodeStyleSetMargin(inner, YGEdgeAll, 11.0f);
    YGNodeRef box = t.box(inner, 85.0f, 85.0f);
    EXPECT_TRUE(t.layout());
    EXPECT_FLOAT_EQ(
        row ? YGNodeLayoutGetWidth(outer) : YGNodeLayoutGetHeight(outer),
        22.0f);
    // It has some room: its content overflows, the same in every pass.
    YGNodeStyleSetMargin(inner, YGEdgeAll, 5.0f);
    EXPECT_TRUE(t.layout());
    YGNodeStyleSetMargin(inner, YGEdgeAll, 11.0f);
    EXPECT_TRUE(t.layout());
    // Or no content to lose.
    YGNodeStyleSetWidth(box, 0.0f);
    YGNodeStyleSetHeight(box, 0.0f);
    t.layout();
  }
}

TEST_F(YGFastPathTest, flex_basis_lost_between_passes_matches_stock) {
  // The inner row is laid out with an exact width, which makes the flex basis
  // of its only flexible child 0, and then measured by its content again.
  Tree t(284.0f, 894.0f);
  YGNodeStyleSetAlignItems(t.root, YGAlignFlexStart);
  YGNodeRef row = t.add(t.root, YGFlexDirectionRow);
  t.box(row, 18.0f, 18.0f);
  YGNodeRef inner = t.add(row, YGFlexDirectionRow);
  YGNodeRef child = t.add(inner);
  setFlex(child, 1.0f, 1.0f, 61.0f);
  EXPECT_TRUE(t.layout());

  // Nothing is lost without a flex basis and padding,
  setFlex(child, 1.0f, 1.0f, 0.0f);
  EXPECT_TRUE(t.layout());
  // or if another child is flexible too,
  setFlex(child, 1.0f, 1.0f, 61.0f);
  YGNodeRef second = t.box(inner, 5.0f, 5.0f);
  YGNodeStyleSetFlexShrink(second, 1.0f);
  EXPECT_TRUE(t.layout());

  // or if the row's parent is laid out only once, as it has a flex basis,
  YGNodeFreeRecursive(second);
  setFlex(row, 1.0f, 1.0f, 0.0f);
  EXPECT_TRUE(t.layout());
  setFlex(row, 0.0f, 0.0f, YGUndefined);
  EXPECT_TRUE(t.layout());

  // or if the passes know the width: the usual list of cards.
  Tree u(390.0f, 844.0f);
  YGNodeRef list = u.add(u.root);
  for (int i = 0; i < 3; ++i) {
    YGNodeRef card = u.add(list, YGFlexDirectionRow);
    YGNodeStyleSetPadding(card, YGEdgeAll, 10.0f);
    u.box(card, 48.0f, 48.0f);
    YGNodeRef body = u.add(card);
    setFlex(body, 1.0f, 1.0f, 0.0f);
    YGNodeStyleSetPadding(body, YGEdgeHorizontal, 8.0f);
    u.text(body, {90.0f, 120.0f, 60.0f, 80.0f});
  }
  EXPECT_TRUE(u.layout());
}

TEST_F(YGFastPathTest, negative_content_size_matches_stock) {
  // The content is -35 high, the container 0: Yoga aligns the child at the end
  // of the former.
  Tree t(300.0f, YGUndefined);
  YGNodeStyleSetMaxHeight(t.root, 374.0f);
  YGNodeStyleSetJustifyContent(t.root, YGJustifyFlexEnd);
  YGNodeRef child = t.add(t.root);
  YGNodeStyleSetMargin(child, YGEdgeTop, -35.0f);
  t.layout();
  EXPECT_FLOAT_EQ(YGNodeLayoutGetTop(child), -35.0f);
}

namespace {

// Expects everything a host can read from a node's layout to be the same in
// both.
void expectSameGetters(YGNodeRef a, YGNodeRef b, float tolerance, size_t i) {
  const auto expectNear = [&](float (*get)(YGNodeConstRef), const char* name) {
    if (!(std::isnan(get(a)) && std::isnan(get(b)))) {
      EXPECT_NEAR(get(a), get(b), tolerance) << name << " of " << i;
    }
  };
  expectNear(YGNodeLayoutGetLeft, "left");
  expectNear(YGNodeLayoutGetTop, "top");
  expectNear(YGNodeLayoutGetRight, "right");
  expectNear(YGNodeLayoutGetBottom, "bottom");
  expectNear(YGNodeLayoutGetWidth, "width");
  expectNear(YGNodeLayoutGetHeight, "height");
  expectNear(YGNodeLayoutGetRawWidth, "raw width");
  expectNear(YGNodeLayoutGetRawHeight, "raw height");
  for (const YGEdge edge :
       {YGEdgeLeft, YGEdgeTop, YGEdgeRight, YGEdgeBottom, YGEdgeStart}) {
    EXPECT_EQ(YGNodeLayoutGetMargin(a, edge), YGNodeLayoutGetMargin(b, edge))
        << i;
    EXPECT_EQ(YGNodeLayoutGetBorder(a, edge), YGNodeLayoutGetBorder(b, edge))
        << i;
    EXPECT_EQ(YGNodeLayoutGetPadding(a, edge), YGNodeLayoutGetPadding(b, edge))
        << i;
  }
  EXPECT_EQ(YGNodeLayoutGetDirection(a), YGNodeLayoutGetDirection(b)) << i;
  EXPECT_EQ(YGNodeLayoutGetHadOverflow(a), YGNodeLayoutGetHadOverflow(b)) << i;
  EXPECT_EQ(YGNodeGetHasNewLayout(a), YGNodeGetHasNewLayout(b)) << i;
  EXPECT_EQ(YGNodeIsDirty(a), YGNodeIsDirty(b)) << i;
}

// Two trees with the same edit history, one of which only ever runs the
// regular algorithm. `nodes` holds both copies of each node.
struct Twins {
  using Node = std::pair<YGNodeRef, YGNodeRef>;
  std::vector<Node> nodes;
  YGConfigRef config = YGConfigNew();
  float tolerance = 0.0f;
  YGDirection direction = YGDirectionLTR;

  explicit Twins(float pointScale = 1.0f) {
    YGConfigSetPointScaleFactor(config, pointScale);
  }
  Twins(const Twins&) = delete;
  Twins& operator=(const Twins&) = delete;

  Node add(int parent) {
    const Node n{YGNodeNewWithConfig(config), YGNodeNewWithConfig(config)};
    if (parent >= 0) {
      const Node& p = nodes[static_cast<size_t>(parent)];
      YGNodeInsertChild(p.first, n.first, YGNodeGetChildCount(p.first));
      YGNodeInsertChild(p.second, n.second, YGNodeGetChildCount(p.second));
    }
    nodes.push_back(n);
    return n;
  }

  template <typename F>
  void edit(size_t i, F f) {
    f(nodes[i].first);
    f(nodes[i].second);
  }

  // Returns whether the fast path served the first tree.
  bool layout(float width, float height, bool fast = true) {
    const uint64_t hits = YGFastPathHits();
    YGFastPathSetEnabled(fast);
    for (const auto& [a, b] : nodes) {
      YGNodeSetHasNewLayout(a, false);
      YGNodeSetHasNewLayout(b, false);
    }
    YGNodeCalculateLayout(nodes[0].first, width, height, direction);
    const bool served = YGFastPathHits() != hits;
    YGFastPathSetEnabled(false);
    YGNodeCalculateLayout(nodes[0].second, width, height, direction);
    YGFastPathSetEnabled(true);
    for (size_t i = 0; i < nodes.size(); ++i) {
      expectSameGetters(nodes[i].first, nodes[i].second, tolerance, i);
    }
    return served;
  }

  float height(size_t i) const {
    return YGNodeLayoutGetHeight(nodes[i].first);
  }

  ~Twins() {
    YGNodeFreeRecursive(nodes[0].first);
    YGNodeFreeRecursive(nodes[0].second);
    YGConfigFree(config);
  }
};

void setFlexible(YGNodeRef n, float basis) {
  YGNodeStyleSetFlexGrow(n, 1);
  YGNodeStyleSetFlexShrink(n, 1);
  YGNodeStyleSetFlexBasis(n, basis);
}

} // namespace

TEST_F(YGFastPathTest, keeps_flex_basis_from_content) {
  // An item measured with no main size to flex in keeps its content size as its
  // flex basis until it is dirty, also once its container has a height.
  Twins t;
  t.add(-1); // 0
  t.add(0); // 1: flexible, with content
  t.add(0); // 2: flexible
  t.add(1); // 3
  t.edit(1, [](YGNodeRef n) { setFlexible(n, 0); });
  t.edit(2, [](YGNodeRef n) { setFlexible(n, 0); });
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 50); });
  EXPECT_TRUE(t.layout(100, 200));
  EXPECT_EQ(100, t.height(1));
  EXPECT_TRUE(t.layout(100, YGUndefined));
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetMaxWidth(n, 60); });
  EXPECT_TRUE(t.layout(100, 200));
  EXPECT_EQ(125, t.height(1));
  // Still there in a later fast layout, and in one of the regular algorithm.
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetMaxWidth(n, 70); });
  EXPECT_TRUE(t.layout(100, 200));
  EXPECT_EQ(125, t.height(1));
  t.layout(100, 220, false);
  // Gone once the item is dirty.
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 40); });
  EXPECT_TRUE(t.layout(100, 200));
  EXPECT_EQ(100, t.height(1));
}

TEST_F(YGFastPathTest, keeps_zero_flex_basis_of_sole_flexible_item) {
  Twins t;
  t.add(-1); // 0
  t.add(0); // 1
  t.add(0); // 2
  t.edit(1, [](YGNodeRef n) { setFlexible(n, 100); });
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 20); });
  EXPECT_TRUE(t.layout(100, 200));
  EXPECT_EQ(180, t.height(1));
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetFlexGrow(n, 1); });
  EXPECT_TRUE(t.layout(100, 200));
  EXPECT_EQ(90, t.height(1));
  t.layout(100, 240, false);
  EXPECT_TRUE(t.layout(100, 260));
}

TEST_F(YGFastPathTest, content_size_counts_sole_item_at_its_own_flex_basis) {
  // The container (1) is measured with its item (2) at its flex basis of 30,
  // and then leaves it the flex basis 0. That counts only once the container
  // is measured again: not when a sibling changes, but when it is offered
  // another height.
  for (const bool fastSecond : {true, false}) {
    Twins t;
    t.add(-1); // 0
    t.add(0); // 1
    t.add(1); // 2
    t.add(0); // 3
    t.edit(2, [](YGNodeRef n) { setFlexible(n, 30); });
    t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 10); });
    EXPECT_TRUE(t.layout(100, 400));
    EXPECT_EQ(30, t.height(1));
    t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 20); });
    EXPECT_EQ(fastSecond, t.layout(100, 400, fastSecond));
    EXPECT_EQ(30, t.height(1));
    t.layout(100, 350);
    EXPECT_EQ(0, t.height(1));
    t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 30); });
    EXPECT_TRUE(t.layout(100, 350));
    EXPECT_EQ(0, t.height(1));
  }
}

TEST_F(YGFastPathTest, counts_kept_flex_basis_below_padding_as_stock) {
  Twins t;
  t.add(-1); // 0: row
  t.add(0); // 1: row
  t.add(1); // 2
  t.add(0); // 3
  t.edit(0, [](YGNodeRef n) {
    YGNodeStyleSetFlexDirection(n, YGFlexDirectionRow);
  });
  t.edit(1, [](YGNodeRef n) {
    YGNodeStyleSetFlexDirection(n, YGFlexDirectionRow);
  });
  t.edit(2, [](YGNodeRef n) {
    setFlexible(n, 0);
    YGNodeStyleSetPadding(n, YGEdgeLeft, 14);
  });
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetWidth(n, 50); });
  EXPECT_TRUE(t.layout(300, 100));
  EXPECT_EQ(14, YGNodeLayoutGetWidth(t.nodes[1].first));
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetMinHeight(n, 5); });
  t.layout(300, 100);
  EXPECT_EQ(0, YGNodeLayoutGetWidth(t.nodes[1].first));
}

TEST_F(YGFastPathTest, drops_kept_flex_basis_when_hidden_and_keeps_it_moved) {
  Twins t;
  t.add(-1); // 0
  t.add(0); // 1
  t.add(1); // 2
  t.add(1); // 3
  t.add(2); // 4
  t.add(0); // 5
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 100); });
  t.edit(2, [](YGNodeRef n) { setFlexible(n, 0); });
  t.edit(3, [](YGNodeRef n) { setFlexible(n, 0); });
  t.edit(4, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 40); });
  EXPECT_TRUE(t.layout(100, 300));
  EXPECT_EQ(50, t.height(2));
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetHeightAuto(n); });
  EXPECT_TRUE(t.layout(100, YGUndefined));
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 100); });
  EXPECT_TRUE(t.layout(100, 300));
  EXPECT_EQ(70, t.height(2));
  // Moved with its container
  const auto move = [](YGNodeRef root, YGNodeRef n) {
    YGNodeRemoveChild(root, n);
    YGNodeInsertChild(root, n, 1);
  };
  move(t.nodes[0].first, t.nodes[1].first);
  move(t.nodes[0].second, t.nodes[1].second);
  EXPECT_TRUE(t.layout(100, 300));
  EXPECT_EQ(70, t.height(2));
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetDisplay(n, YGDisplayNone); });
  EXPECT_TRUE(t.layout(100, 300));
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetDisplay(n, YGDisplayFlex); });
  EXPECT_TRUE(t.layout(100, 300));
  EXPECT_EQ(50, t.height(2));
}

TEST_F(YGFastPathTest, sibling_edit_in_content_sized_root_keeps_flex_basis) {
  Twins t;
  t.add(-1); // 0
  t.add(0); // 1
  t.add(1); // 2
  t.add(0); // 3
  t.edit(2, [](YGNodeRef n) {
    YGNodeStyleSetFlexGrow(n, 1);
    YGNodeStyleSetFlexBasis(n, 20);
  });
  t.edit(3, [](YGNodeRef n) {
    YGNodeStyleSetWidth(n, 200);
    YGNodeStyleSetHeight(n, 20);
  });
  t.layout(YGUndefined, YGUndefined);
  EXPECT_EQ(0, t.height(2));
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetWidth(n, 150); });
  t.layout(YGUndefined, YGUndefined);
  EXPECT_EQ(0, t.height(2));
}

namespace {

// Two equal trees that get the same edits. One is laid out with the fast path
// enabled, the other only by the regular algorithm, and both must be in the
// same state after every layout: the fast path has to leave hidden subtrees as
// the regular algorithm does, including layouts it never computed and nodes it
// left dirty.
struct HiddenTwins {
  using Nodes = std::vector<YGNodeRef>;

  YGConfigRef config = YGConfigNew();
  Nodes fast, stock; // by creation order; null once freed
  bool keepFlagsBelowHidden = false;

  explicit HiddenTwins(float pointScale = 1.0f) {
    YGConfigSetPointScaleFactor(config, pointScale);
    add(-1); // the root
    edit([](Nodes& n) {
      YGNodeStyleSetWidth(n[0], 100.0f);
      YGNodeStyleSetHeight(n[0], 100.0f);
    });
  }
  ~HiddenTwins() {
    Nodes roots;
    for (const Nodes* n : {&fast, &stock}) {
      std::copy_if(
          n->begin(), n->end(), std::back_inserter(roots), [](YGNodeRef node) {
            return node != nullptr && YGNodeGetOwner(node) == nullptr;
          });
    }
    for (YGNodeRef node : roots) {
      YGNodeFreeRecursive(node);
    }
    YGConfigFree(config);
  }
  HiddenTwins(const HiddenTwins&) = delete;
  HiddenTwins& operator=(const HiddenTwins&) = delete;

  template <typename Edit>
  void edit(Edit e) {
    e(fast);
    e(stock);
  }
  // A new 20x10 node, the last child of `parent`.
  size_t add(int parent) {
    edit([&](Nodes& n) {
      YGNodeRef node = YGNodeNewWithConfig(config);
      if (parent >= 0) {
        YGNodeRef p = n[static_cast<size_t>(parent)];
        YGNodeStyleSetWidth(node, 20.0f);
        YGNodeStyleSetHeight(node, 10.0f);
        YGNodeInsertChild(p, node, YGNodeGetChildCount(p));
      }
      n.push_back(node);
    });
    return fast.size() - 1;
  }
  void setDisplay(size_t i, YGDisplay display) {
    edit([&](Nodes& n) { YGNodeStyleSetDisplay(n[i], display); });
  }
  void move(size_t i, size_t parent) {
    edit([&](Nodes& n) {
      if (YGNodeRef owner = YGNodeGetOwner(n[i])) {
        YGNodeRemoveChild(owner, n[i]);
      }
      YGNodeInsertChild(n[parent], n[i], 0);
    });
  }

  // Lays out both trees; returns whether the fast path served the first one.
  bool layout(bool fastPathEnabled = true) {
    const uint64_t hits = YGFastPathHits();
    YGFastPathSetEnabled(fastPathEnabled);
    YGNodeCalculateLayout(fast[0], YGUndefined, YGUndefined, YGDirectionLTR);
    const bool served = YGFastPathHits() != hits;
    YGFastPathSetEnabled(false);
    YGNodeCalculateLayout(stock[0], YGUndefined, YGUndefined, YGDirectionLTR);
    YGFastPathSetEnabled(true);
    expectSameState(fast[0], stock[0], false);
    consume(fast[0], false);
    consume(stock[0], false);
    return served;
  }

 private:
  void consume(YGNodeRef n, bool hidden) {
    if (hidden && keepFlagsBelowHidden) {
      return; // like an embedder that skips display: none subtrees
    }
    YGNodeSetHasNewLayout(n, false);
    hidden |= YGNodeStyleGetDisplay(n) == YGDisplayNone;
    for (size_t i = 0; i < YGNodeGetChildCount(n); ++i) {
      consume(YGNodeGetChild(n, i), hidden);
    }
  }
  void expectSameState(YGNodeRef a, YGNodeRef b, bool hidden) {
    const auto same = [](float x, float y) {
      return x == y || (std::isnan(x) && std::isnan(y));
    };
    EXPECT_PRED2(same, YGNodeLayoutGetLeft(a), YGNodeLayoutGetLeft(b));
    EXPECT_PRED2(same, YGNodeLayoutGetTop(a), YGNodeLayoutGetTop(b));
    EXPECT_PRED2(same, YGNodeLayoutGetWidth(a), YGNodeLayoutGetWidth(b));
    EXPECT_PRED2(same, YGNodeLayoutGetHeight(a), YGNodeLayoutGetHeight(b));
    EXPECT_PRED2(
        same,
        YGNodeLayoutGetMargin(a, YGEdgeRight),
        YGNodeLayoutGetMargin(b, YGEdgeRight));
    EXPECT_EQ(YGNodeIsDirty(a), YGNodeIsDirty(b));
    EXPECT_EQ(YGNodeGetHasNewLayout(a), YGNodeGetHasNewLayout(b));
    hidden |= YGNodeStyleGetDisplay(a) == YGDisplayNone;
    ASSERT_EQ(YGNodeGetChildCount(a), YGNodeGetChildCount(b));
    for (size_t i = 0; i < YGNodeGetChildCount(a); ++i) {
      expectSameState(YGNodeGetChild(a, i), YGNodeGetChild(b, i), hidden);
    }
  }
};

} // namespace

TEST_F(YGFastPathTest, node_inserted_below_hidden_node_like_stock) {
  // The regular algorithm leaves the nodes below a hidden one dirty, so a node
  // inserted there does not dirty the root and gets no layout until the parent
  // of the hidden node is laid out again.
  for (const bool keepFlags : {false, true}) {
    for (const bool styleChange : {false, true}) {
      HiddenTwins t;
      t.keepFlagsBelowHidden = keepFlags;
      const size_t hidden = t.add(0);
      t.setDisplay(hidden, YGDisplayNone);
      const size_t a = t.add(static_cast<int>(hidden));
      const size_t sibling = t.add(0);
      EXPECT_TRUE(t.layout());
      if (styleChange) {
        // Layouts that are still zeroed out are skipped, if the embedder left
        // their hasNewLayout set
        t.edit([&](auto& n) { YGNodeStyleSetMargin(n[a], YGEdgeLeft, 1.0f); });
        t.edit([&](auto& n) { YGNodeStyleSetHeight(n[sibling], 11.0f); });
        EXPECT_TRUE(t.layout());
      }
      const size_t inserted = t.add(static_cast<int>(a));
      EXPECT_FALSE(YGNodeIsDirty(t.fast[0]));
      EXPECT_TRUE(t.layout());
      EXPECT_TRUE(YGFloatIsUndefined(YGNodeLayoutGetWidth(t.fast[inserted])));

      t.edit([&](auto& n) { YGNodeStyleSetHeight(n[sibling], 12.0f); });
      EXPECT_TRUE(t.layout());
      EXPECT_EQ(YGNodeLayoutGetWidth(t.fast[inserted]), 0.0f);

      t.setDisplay(hidden, YGDisplayFlex);
      EXPECT_TRUE(t.layout());
      EXPECT_EQ(YGNodeLayoutGetWidth(t.fast[inserted]), 20.0f);
    }
  }
}

TEST_F(YGFastPathTest, nodes_freed_below_hidden_node_unseen) {
  // Nothing tells the fast path about changes below dirty hidden nodes. It must
  // not keep pointers to them, and find the subtree as it is when it is shown.
  HiddenTwins t;
  const size_t hidden = t.add(0);
  const size_t a = t.add(static_cast<int>(hidden));
  const size_t b = t.add(static_cast<int>(a));
  t.add(static_cast<int>(b));
  const size_t sibling = t.add(0);
  EXPECT_TRUE(t.layout());
  t.setDisplay(hidden, YGDisplayNone);
  EXPECT_TRUE(t.layout());
  t.add(static_cast<int>(a)); // leaves "a" dirty, but not "hidden"
  t.setDisplay(hidden, YGDisplayNone);
  EXPECT_TRUE(t.layout());
  t.edit([&](auto& n) {
    YGNodeFreeRecursive(n[b]);
    n[b] = n[b + 1] = nullptr;
  });
  EXPECT_TRUE(t.layout());
  t.add(static_cast<int>(a));
  t.edit([&](auto& n) { YGNodeStyleSetHeight(n[sibling], 11.0f); });
  EXPECT_TRUE(t.layout());
  t.setDisplay(hidden, YGDisplayFlex);
  EXPECT_TRUE(t.layout());
  EXPECT_EQ(YGNodeLayoutGetWidth(t.fast.back()), 20.0f);
}

TEST_F(YGFastPathTest, laid_out_subtree_moved_below_hidden_node_and_back) {
  // A subtree moved below a dirty hidden node keeps the layouts of its nodes,
  // which are rounded to the pixel grid with the rest of the tree, until the
  // parent of the hidden node is laid out.
  for (const bool zeroed : {false, true}) {
    HiddenTwins t(2.0f);
    const size_t holder = t.add(0);
    t.edit([&](auto& n) {
      YGNodeStyleSetMargin(n[holder], YGEdgeLeft, 0.3f);
      YGNodeStyleSetWidth(n[holder], 60.0f);
    });
    const size_t hidden = t.add(static_cast<int>(holder));
    t.setDisplay(hidden, YGDisplayNone);
    const size_t a = t.add(static_cast<int>(hidden));
    const size_t moved = t.add(0);
    const size_t child = t.add(static_cast<int>(moved));
    t.edit([&](auto& n) {
      YGNodeStyleSetWidth(n[child], 7.4f);
      YGNodeStyleSetMargin(n[child], YGEdgeLeft, 3.3f);
    });
    EXPECT_TRUE(t.layout());
    t.move(moved, a);
    EXPECT_TRUE(t.layout());
    EXPECT_GT(YGNodeLayoutGetWidth(t.fast[child]), 0.0f);
    if (zeroed) {
      t.edit([&](auto& n) { YGNodeStyleSetPadding(n[holder], YGEdgeTop, 2); });
      EXPECT_TRUE(t.layout());
      EXPECT_EQ(YGNodeLayoutGetWidth(t.fast[child]), 0.0f);
    }
    t.move(moved, 0);
    EXPECT_TRUE(t.layout());
    EXPECT_GT(YGNodeLayoutGetWidth(t.fast[child]), 0.0f);
    t.move(child, a);
    EXPECT_TRUE(t.layout());
    t.setDisplay(hidden, YGDisplayFlex);
    EXPECT_TRUE(t.layout());
  }
}

TEST_F(YGFastPathTest, hidden_subtree_is_zeroed_only_with_its_parents_layout) {
  // "box" is offered another width by its resized parent, and is laid out again
  // (which zeroes "inserted" out) only if that is below its maximum width.
  for (const float maxWidth : {30.0f, 90.0f}) {
    HiddenTwins t;
    const size_t parent = t.add(0);
    const size_t box = t.add(static_cast<int>(parent));
    t.edit([&](auto& n) {
      YGNodeStyleSetWidth(n[parent], 80.0f);
      YGNodeStyleSetAlignItems(n[parent], YGAlignFlexStart);
      YGNodeStyleSetWidthAuto(n[box]);
      YGNodeStyleSetMaxWidth(n[box], maxWidth);
    });
    t.add(static_cast<int>(box));
    const size_t hidden = t.add(static_cast<int>(box));
    t.setDisplay(hidden, YGDisplayNone);
    const size_t a = t.add(static_cast<int>(hidden));
    EXPECT_TRUE(t.layout());
    const size_t inserted = t.add(static_cast<int>(a));
    t.edit([&](auto& n) { YGNodeStyleSetWidth(n[parent], 70.0f); });
    EXPECT_TRUE(t.layout());
    EXPECT_EQ(
        YGFloatIsUndefined(YGNodeLayoutGetWidth(t.fast[inserted])),
        maxWidth == 30.0f);
    t.edit([&](auto& n) { YGNodeStyleSetWidth(n[parent], 80.0f); });
    EXPECT_TRUE(t.layout());
  }
}

TEST_F(YGFastPathTest, hidden_subtree_does_not_affect_the_fast_path) {
  // What the fast path does not support is fine where nothing is laid out, and
  // texts are not measured there.
  HiddenTwins t;
  const size_t hidden = t.add(0);
  t.setDisplay(hidden, YGDisplayNone);
  const size_t a = t.add(static_cast<int>(hidden));
  const size_t text = t.add(static_cast<int>(a));
  t.add(0);
  static int calls;
  calls = 0;
  t.edit([&](auto& n) {
    YGNodeStyleSetAspectRatio(n[a], 2.0f);
    YGNodeStyleSetWidthAuto(n[text]);
    YGNodeStyleSetHeightAuto(n[text]);
    YGNodeSetMeasureFunc(
        n[text],
        [](YGNodeConstRef, float, YGMeasureMode, float, YGMeasureMode) {
          ++calls;
          return YGSize{500.0f, 10.0f};
        });
  });
  EXPECT_TRUE(t.layout());
  EXPECT_EQ(calls, 0);
  t.setDisplay(hidden, YGDisplayFlex);
  EXPECT_FALSE(t.layout());
  EXPECT_GT(calls, 0);
}

TEST_F(YGFastPathTest, layouts_below_hidden_node_are_rounded_like_stock) {
  // A subtree laid out at another scale is inserted unseen below a hidden node.
  // The regular algorithm rounds it with the rest of the tree.
  for (const bool stockBefore : {false, true}) {
    HiddenTwins t(2.0f);
    const size_t holder = t.add(0);
    const size_t hidden = t.add(static_cast<int>(holder));
    const size_t a = t.add(static_cast<int>(hidden));
    const size_t moved = t.add(0);
    const size_t child = t.add(static_cast<int>(moved));
    const size_t sibling = t.add(0);
    t.edit([&](auto& n) {
      YGNodeStyleSetWidth(n[child], 7.5f);
      YGNodeStyleSetMargin(n[child], YGEdgeLeft, 3.5f);
    });
    EXPECT_TRUE(t.layout());
    t.edit([&](auto& n) { YGNodeRemoveChild(n[0], n[moved]); });
    YGConfigSetPointScaleFactor(t.config, 1.0f);
    t.setDisplay(hidden, YGDisplayNone);
    EXPECT_TRUE(t.layout());
    // Every node below "hidden" is clean now. The new one is left dirty, by
    // whichever algorithm lays the tree out.
    const size_t b = t.add(static_cast<int>(a));
    EXPECT_TRUE(YGNodeIsDirty(t.fast[0]));
    EXPECT_EQ(t.layout(!stockBefore), !stockBefore);

    t.move(moved, b);
    EXPECT_FALSE(YGNodeIsDirty(t.fast[0]));
    EXPECT_TRUE(t.layout());
    EXPECT_EQ(YGNodeLayoutGetWidth(t.fast[child]), 7.5f);
    t.edit([&](auto& n) { YGNodeStyleSetHeight(n[sibling], 11.0f); });
    EXPECT_TRUE(t.layout());
    EXPECT_EQ(YGNodeLayoutGetLeft(t.fast[child]), 4.0f);
  }
}

TEST_F(YGFastPathTest, nothing_is_kept_of_a_subtree_zeroed_out_below_hidden) {
  // Zeroing a subtree out drops its measurements and box model, also if it is
  // back where it was afterwards.
  static float textWidth;
  for (const bool hideInPlace : {false, true}) {
    textWidth = 10.0f;
    HiddenTwins t;
    const size_t hidden = t.add(0);
    t.setDisplay(hidden, YGDisplayNone);
    const size_t box = t.add(0);
    const size_t text = t.add(static_cast<int>(box));
    const size_t emptyBox = t.add(0);
    const size_t empty = t.add(static_cast<int>(emptyBox));
    t.edit([&](auto& n) {
      YGNodeStyleSetAlignItems(n[box], YGAlignFlexStart);
      YGNodeStyleSetWidth(n[box], 40.0f);
      YGNodeStyleSetHeight(n[box], 0.0f);
      YGNodeStyleSetWidth(n[empty], 0.0f);
      YGNodeStyleSetHeight(n[empty], 0.0f);
      YGNodeStyleSetMargin(n[empty], YGEdgeRight, 5.0f);
      YGNodeStyleSetWidthAuto(n[text]);
      YGNodeStyleSetHeightAuto(n[text]);
      YGNodeSetMeasureFunc(
          n[text],
          [](YGNodeConstRef, float, YGMeasureMode, float, YGMeasureMode) {
            return YGSize{textWidth, 0.0f};
          });
    });
    t.layout();
    EXPECT_EQ(YGNodeLayoutGetWidth(t.fast[text]), 10.0f);
    for (const size_t i : {box, emptyBox}) {
      if (hideInPlace) {
        t.setDisplay(i, YGDisplayNone);
      } else {
        t.move(i, hidden);
      }
    }
    t.layout();
    textWidth = 12.0f; // only seen if the text is measured again
    for (const size_t i : {box, emptyBox}) {
      if (hideInPlace) {
        t.setDisplay(i, YGDisplayFlex);
      } else {
        t.move(i, 0);
      }
    }
    t.layout();
    EXPECT_EQ(YGNodeLayoutGetWidth(t.fast[text]), 12.0f);
    EXPECT_EQ(YGNodeLayoutGetMargin(t.fast[empty], YGEdgeRight), 5.0f);
  }
}

TEST_F(YGFastPathTest, random_edits_around_hidden_nodes_like_stock) {
  for (uint32_t seed = 1; seed <= 150; ++seed) {
    SCOPED_TRACE(seed);
    Rng r(seed);
    HiddenTwins t(seed % 2 == 0 ? 1.0f : 2.0f);
    t.keepFlagsBelowHidden = r.chance(50);
    const auto pick = [&]() {
      for (;;) {
        const auto i = static_cast<size_t>(
            r.range(0, static_cast<int>(t.fast.size()) - 1));
        if (t.fast[i] != nullptr) {
          return i;
        }
      }
    };
    const auto below = [&](size_t node, size_t ancestor) {
      for (YGNodeRef n = t.fast[node]; n != nullptr; n = YGNodeGetOwner(n)) {
        if (n == t.fast[ancestor]) {
          return true;
        }
      }
      return false;
    };
    for (int i = 0; i < 12; ++i) {
      const size_t n = t.add(static_cast<int>(pick()));
      if (r.chance(30)) {
        t.setDisplay(n, YGDisplayNone);
      }
    }
    for (int step = 0; step < 40; ++step) {
      for (int k = r.range(1, 2); k > 0; --k) {
        const size_t i = pick();
        const size_t to = pick();
        switch (r.range(0, 6)) {
          case 0:
          case 1:
            t.add(static_cast<int>(i));
            break;
          case 2:
            if (i != 0) {
              t.setDisplay(
                  i,
                  YGNodeStyleGetDisplay(t.fast[i]) == YGDisplayNone
                      ? YGDisplayFlex
                      : YGDisplayNone);
            }
            break;
          case 3:
            if (i != 0 && !below(to, i)) {
              t.move(i, to);
            }
            break;
          case 4:
            if (i != 0 && t.fast.size() > 6) {
              t.edit([&](auto& n) {
                YGNodeFree(n[i]); // leaves its children without an owner
                n[i] = nullptr;
              });
            }
            break;
          default: {
            const auto v = static_cast<float>(r.range(4, 60));
            const int kind = r.range(0, 3);
            t.edit([&](auto& n) {
              if (kind == 0) {
                YGNodeStyleSetHeight(n[i], v);
              } else if (kind == 1) {
                YGNodeStyleSetMinHeight(n[i], v);
              } else if (kind == 2) {
                YGNodeStyleSetMargin(n[i], YGEdgeLeft, v);
              } else {
                YGNodeStyleSetPadding(n[i], YGEdgeTop, v);
              }
            });
          }
        }
      }
      t.layout();
      if (HasFailure()) {
        return;
      }
    }
  }
}

TEST_F(YGFastPathTest, node_laid_out_on_its_own_keeps_that_layout) {
  // A layout of node 2 on its own leaves what is cached for its ancestors. The
  // next layout of the tree visits node 2 only if it lays out node 1 again.
  Twins t;
  t.add(-1); // 0
  t.add(0); // 1
  t.add(1); // 2
  t.add(0); // 3
  t.add(2); // 4
  t.edit(4, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 10); });
  EXPECT_TRUE(t.layout(300, 300));
  t.edit(2, [](YGNodeRef n) {
    YGNodeCalculateLayout(n, 50, YGUndefined, YGDirectionLTR);
  });
  for (float height : {5.0f, 6.0f, 7.0f}) {
    t.edit(3, [&](YGNodeRef n) { YGNodeStyleSetHeight(n, height); });
    t.layout(300, 300);
    EXPECT_EQ(50, YGNodeLayoutGetWidth(t.nodes[2].first));
  }
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetWidth(n, 200); });
  t.layout(300, 300);
  EXPECT_EQ(200, YGNodeLayoutGetWidth(t.nodes[2].first));
  // Nothing is left of it: the fast path serves the tree again.
  bool served = false;
  for (float height : {8.0f, 9.0f, 10.0f}) {
    t.edit(3, [&](YGNodeRef n) { YGNodeStyleSetHeight(n, height); });
    served = t.layout(300, 300);
  }
  EXPECT_TRUE(served);
}

TEST_F(YGFastPathTest, node_with_max_size_is_cached_under_it) {
  // Laid out on its own under the constraints of its last layout, which its
  // maximum height capped, node 2 keeps its position in node 1.
  Twins t;
  t.add(-1); // 0
  t.add(0); // 1: row
  t.add(1); // 2
  t.add(1); // 3
  t.edit(1, [](YGNodeRef n) {
    YGNodeStyleSetFlexDirection(n, YGFlexDirectionRow);
    YGNodeStyleSetAlignItems(n, YGAlignFlexStart);
  });
  t.edit(2, [](YGNodeRef n) {
    YGNodeStyleSetWidth(n, 60);
    YGNodeStyleSetMaxHeight(n, 40);
    YGNodeStyleSetMargin(n, YGEdgeLeft, 3);
  });
  t.edit(1, [](YGNodeRef n) {
    YGNodeStyleSetJustifyContent(n, YGJustifyFlexEnd);
  });
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 20); });
  EXPECT_TRUE(t.layout(300, 300));
  EXPECT_EQ(240, YGNodeLayoutGetLeft(t.nodes[2].first));
  t.edit(2, [](YGNodeRef n) {
    YGNodeCalculateLayout(n, YGUndefined, YGUndefined, YGDirectionLTR);
  });
  t.layout(300, 300);
}

TEST_F(YGFastPathTest, stock_finds_content_size_measured_with_older_basis) {
  // Node 2 is flexible in an auto-height column (1), which is measured at a
  // flex basis of 10. Laid out with no height to flex in, node 2 takes its
  // content height as its basis, but the column keeps the size it was measured
  // at under the first height.
  Twins t;
  t.add(-1); // 0
  t.add(0); // 1
  t.add(1); // 2
  t.add(2); // 3
  t.add(0); // 4
  t.edit(2, [](YGNodeRef n) {
    YGNodeStyleSetFlexGrow(n, 1);
    YGNodeStyleSetFlexBasis(n, 10);
  });
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 70); });
  t.edit(4, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 5); });
  EXPECT_TRUE(t.layout(100, 300));
  EXPECT_EQ(10, t.height(1));
  EXPECT_TRUE(t.layout(100, YGUndefined));
  EXPECT_EQ(70, t.height(1));
  t.edit(4, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 6); });
  t.layout(100, 300, false);
  t.edit(4, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 7); });
  t.layout(100, 300);
  t.edit(4, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 8); });
  t.layout(100, 320);
}

TEST_F(YGFastPathTest, text_laid_out_before_it_is_mounted_is_not_remeasured) {
  // Measured on its own at its width, 100, and then bounded by its maximum, the
  // text still matches its maximum width when it is mounted: the regular
  // algorithm reuses that measurement.
  static Words w;
  w.words = {30.0f, 30.0f, 30.0f, 30.0f};
  Twins t;
  t.add(-1); // 0
  t.add(0); // 1
  EXPECT_TRUE(t.layout(300, 300));
  t.nodes.emplace_back(YGNodeNew(), YGNodeNew()); // 2
  t.edit(2, [](YGNodeRef n) {
    YGNodeSetContext(n, &w);
    YGNodeSetMeasureFunc(n, measureWords);
    YGNodeStyleSetWidth(n, 100);
    YGNodeStyleSetMaxWidth(n, 64);
    YGNodeCalculateLayout(n, YGUndefined, YGUndefined, YGDirectionLTR);
  });
  const float height = t.height(2);
  YGNodeInsertChild(t.nodes[0].first, t.nodes[2].first, 1);
  YGNodeInsertChild(t.nodes[0].second, t.nodes[2].second, 1);
  EXPECT_TRUE(t.layout(300, 300));
  EXPECT_EQ(height, t.height(2));
}

TEST_F(YGFastPathTest, measures_again_after_config_change_with_kept_basis) {
  for (const bool fastBetween : {false, true}) {
    const std::unique_ptr<YGConfig, decltype(&YGConfigFree)> owned(
        YGConfigNew(), YGConfigFree);
    const YGConfigRef config = owned.get();
    Twins t; // freed before the config
    const auto add = [&](int parent) {
      t.add(parent);
      YGNodeSetConfig(t.nodes.back().first, config);
      YGNodeSetConfig(t.nodes.back().second, config);
    };
    add(-1); // 0
    add(0); // 1
    add(1); // 2
    add(0); // 3
    t.edit(2, [](YGNodeRef n) { setFlexible(n, 30); });
    t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 10); });
    EXPECT_TRUE(t.layout(100, 400));
    EXPECT_EQ(30, t.height(1));
    if (fastBetween) {
      t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 15); });
      EXPECT_TRUE(t.layout(100, 400));
    }
    // The config changes in place, which marks no node dirty.
    YGConfigSetPointScaleFactor(config, 2.0f);
    t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 20); });
    t.layout(100, 400);
    EXPECT_EQ(0, t.height(1));
    t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 25); });
    t.layout(100, 400, false);
  }
}

namespace {

// A root with a spacer, above a box with a child at a fraction of a pixel
struct RoundingTwins : Twins {
  static constexpr size_t kSpacer = 1, kBox = 2, kChild = 3;

  explicit RoundingTwins(float pointScale) : Twins(pointScale) {
    add(-1);
    add(0);
    add(0);
    add(2);
    edit(0, [](YGNodeRef n) {
      YGNodeStyleSetWidth(n, 100.0f);
      YGNodeStyleSetHeight(n, 4000.0f);
    });
    edit(kSpacer, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 10.0f); });
    edit(kBox, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 20.0f); });
    edit(kChild, [](YGNodeRef n) {
      YGNodeStyleSetMargin(n, YGEdgeTop, 0.3f);
      YGNodeStyleSetHeight(n, 10.4f);
    });
  }

  bool layoutAt(float spacerHeight, bool fast = true) {
    edit(kSpacer, [=](YGNodeRef n) { YGNodeStyleSetHeight(n, spacerHeight); });
    return layout(YGUndefined, YGUndefined, fast);
  }
};

} // namespace

TEST_F(YGFastPathTest, rounds_nodes_that_are_not_visited_from_rounded_frames) {
  for (const bool mixed : {false, true}) {
    RoundingTwins t(1.0f);
    EXPECT_TRUE(t.layoutAt(10.0f));
    // From 10.3 to 20.7
    EXPECT_EQ(11, t.height(t.kChild));
    // From 10.7 to 21.1, or 10 in a layout from scratch. The regular algorithm
    // does not visit the box, and rounds its child from {0, 11} again.
    EXPECT_EQ(!mixed, t.layoutAt(10.4f, !mixed));
    EXPECT_EQ(11, t.height(t.kChild));
    // Visited again
    t.edit(t.kBox, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 21.0f); });
    EXPECT_TRUE(t.layout(YGUndefined, YGUndefined));
    EXPECT_EQ(10, t.height(t.kChild));
    EXPECT_TRUE(t.layoutAt(10.0f));
    EXPECT_EQ(10, t.height(t.kChild));
  }
}

TEST_F(YGFastPathTest, repeated_rounding_of_far_text_like_stock) {
  // At this offset a third of a point is too inexact as a float, and a text's
  // position is rounded down: every layout that does not visit the box moves
  // the text up by a pixel, until its position is a whole number of points.
  RoundingTwins t(3.0f);
  t.edit(t.kChild, [](YGNodeRef n) {
    YGNodeSetNodeType(n, YGNodeTypeText);
    YGNodeStyleSetMargin(n, YGEdgeTop, 1024.7f);
  });
  t.edit(t.kBox, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 1100.0f); });
  EXPECT_TRUE(t.layoutAt(10.0f));
  const float top = YGNodeLayoutGetTop(t.nodes[t.kChild].first);
  for (int i = 1; i <= 8; ++i) {
    EXPECT_TRUE(t.layoutAt(10.0f + static_cast<float>(i)));
  }
  EXPECT_LT(YGNodeLayoutGetTop(t.nodes[t.kChild].first), top);
}

TEST_F(YGFastPathTest, node_offered_more_than_its_maximum_is_not_visited) {
  // The box is offered another width, but is as wide as its maximum both times.
  for (const float maxWidth : {50.0f, 150.0f}) {
    RoundingTwins t(1.0f);
    t.edit(t.kBox, [=](YGNodeRef n) { YGNodeStyleSetMaxWidth(n, maxWidth); });
    EXPECT_TRUE(t.layoutAt(10.0f));
    t.edit(0, [](YGNodeRef n) { YGNodeStyleSetWidth(n, 90.0f); });
    EXPECT_TRUE(t.layoutAt(10.4f));
    EXPECT_EQ(maxWidth == 50.0f ? 11 : 10, t.height(t.kChild));
  }
}

TEST_F(YGFastPathTest, laid_out_nodes_have_new_layout) {
  // The regular algorithm sets it on all children of each node it lays out,
  // and hosts do not look below nodes without it.
  RoundingTwins t(1.0f);
  t.add(static_cast<int>(t.kSpacer)); // below a node that is not laid out
  EXPECT_TRUE(t.layoutAt(10.0f));
  t.edit(t.kChild, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 13.0f); });
  EXPECT_TRUE(t.layout(YGUndefined, YGUndefined));
  for (const size_t i : {t.kChild, t.kBox, t.kSpacer, size_t{0}}) {
    EXPECT_TRUE(YGNodeGetHasNewLayout(t.nodes[i].first)) << i;
  }
  EXPECT_FALSE(YGNodeGetHasNewLayout(t.nodes[4].first));
  // Only the root if nothing changed.
  EXPECT_TRUE(t.layout(YGUndefined, YGUndefined));
  EXPECT_TRUE(YGNodeGetHasNewLayout(t.nodes[0].first));
  EXPECT_FALSE(YGNodeGetHasNewLayout(t.nodes[t.kBox].first));
}

TEST_F(YGFastPathTest, trailing_positions_of_nodes_that_stay_in_place) {
  for (const YGFlexDirection direction :
       {YGFlexDirectionColumnReverse, YGFlexDirectionRowReverse}) {
    Twins t;
    t.add(-1); // 0
    t.add(0); // 1: reverse, sized by its content
    t.add(1); // 2
    t.add(1); // 3: always at the start
    t.edit(1, [=](YGNodeRef n) {
      YGNodeStyleSetFlexDirection(n, direction);
      YGNodeStyleSetAlignSelf(n, YGAlignFlexStart);
    });
    const auto resize = [&](size_t i, float size) {
      t.edit(i, [=](YGNodeRef n) {
        YGNodeStyleSetWidth(n, size);
        YGNodeStyleSetHeight(n, size);
      });
    };
    resize(2, 10.0f);
    resize(3, 10.0f);
    t.edit(3, [](YGNodeRef n) { YGNodeStyleSetMargin(n, YGEdgeAll, 2.0f); });
    EXPECT_TRUE(t.layout(100, 100));
    resize(2, 30.0f);
    EXPECT_TRUE(t.layout(100, 100));
    const YGNodeRef last = t.nodes[3].first;
    EXPECT_EQ(
        32.0f,
        direction == YGFlexDirectionColumnReverse ? YGNodeLayoutGetBottom(last)
                                                  : YGNodeLayoutGetRight(last));
    // Its margins again once the container is no longer a reverse one.
    t.edit(1, [](YGNodeRef n) {
      YGNodeStyleSetFlexDirection(n, YGFlexDirectionColumn);
    });
    EXPECT_TRUE(t.layout(100, 100));
    EXPECT_EQ(2.0f, YGNodeLayoutGetBottom(last));
    EXPECT_EQ(2.0f, YGNodeLayoutGetRight(last));
  }
}

TEST_F(YGFastPathTest, raw_size_of_nodes_that_keep_their_rounded_size) {
  Twins t;
  t.add(-1); // 0
  t.add(0); // 1
  t.add(1); // 2: as wide
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetWidth(n, 10.2f); });
  EXPECT_TRUE(t.layout(100, 100));
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetWidth(n, 10.4f); });
  EXPECT_TRUE(t.layout(100, 100));
  EXPECT_EQ(10.4f, YGNodeLayoutGetRawWidth(t.nodes[2].first));
  EXPECT_EQ(10.0f, YGNodeLayoutGetWidth(t.nodes[2].first));
}

TEST_F(YGFastPathTest, box_model_after_a_layout_from_right_to_left) {
  for (const bool edited : {false, true}) {
    Twins t;
    t.add(-1); // 0
    t.add(0); // 1
    t.add(1); // 2
    t.edit(1, [](YGNodeRef n) {
      YGNodeStyleSetPadding(n, YGEdgeStart, 3.0f);
      YGNodeStyleSetPadding(n, YGEdgeEnd, 3.0f);
      YGNodeStyleSetBorder(n, YGEdgeStart, 2.0f);
      YGNodeStyleSetBorder(n, YGEdgeEnd, 2.0f);
      YGNodeStyleSetHeight(n, 20.0f);
    });
    t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 5.0f); });
    for (const YGDirection direction :
         {YGDirectionLTR, YGDirectionRTL, YGDirectionLTR}) {
      t.direction = direction;
      if (edited) {
        t.edit(2, [=](YGNodeRef n) {
          YGNodeStyleSetHeight(n, 5.0f + static_cast<float>(direction));
        });
      }
      EXPECT_EQ(direction == YGDirectionLTR, t.layout(100, 100));
      EXPECT_EQ(direction, YGNodeLayoutGetDirection(t.nodes[2].first));
    }
  }
}

TEST_F(YGFastPathTest, text_offered_a_width_on_the_same_pixel_keeps_its_size) {
  // The regular algorithm reuses a text's layout if the offered sizes round to
  // the same pixel, with the size it had.
  static Words words;
  words.words = {30.0f, 30.0f};
  Twins t(1.0f);
  t.add(-1);
  t.add(0);
  t.add(0);
  t.edit(1, [](YGNodeRef n) {
    YGNodeSetContext(n, &words);
    YGNodeSetMeasureFunc(n, measureWords);
    YGNodeSetNodeType(n, YGNodeTypeDefault);
    YGNodeStyleSetMargin(n, YGEdgeLeft, 0.3f);
  });
  const auto layoutAt = [&](float width) {
    t.edit(0, [=](YGNodeRef n) {
      YGNodeStyleSetWidth(n, width);
      YGNodeStyleSetHeight(n, 100.0f);
    });
    EXPECT_TRUE(t.layout(YGUndefined, YGUndefined));
    const auto [a, b] = t.nodes[1];
    EXPECT_EQ(YGNodeLayoutGetRawWidth(a), YGNodeLayoutGetRawWidth(b));
    return YGNodeLayoutGetRawWidth(a);
  };
  const float width = layoutAt(80.1f);
  EXPECT_EQ(width, layoutAt(80.4f));
  EXPECT_LT(width, layoutAt(80.6f));
}

TEST_F(YGFastPathTest, random_edits_like_stock) {
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    const bool withText = seed > 150;
    SCOPED_TRACE(seed);
    Rng r(seed);
    constexpr float scales[] = {1.0f, 2.0f, 3.0f, 2.625f, 0.0f};
    Twins t(scales[seed % 5]);
    std::vector<std::unique_ptr<Words>> texts;
    const auto fraction = [&](int lo, int hi) {
      return static_cast<float>(r.range(lo * 10, hi * 10)) / 10.0f;
    };
    const auto change = [&](size_t i) {
      const float v = fraction(1, 60);
      const int kind = r.range(0, 8);
      t.edit(i, [&](YGNodeRef n) {
        switch (kind) {
          case 0:
            YGNodeStyleSetHeight(n, v);
            break;
          case 1:
            YGNodeStyleSetWidth(n, v);
            break;
          case 2:
            YGNodeStyleSetMargin(n, YGEdgeTop, v / 4);
            break;
          case 3:
            YGNodeStyleSetPadding(n, YGEdgeLeft, v / 8);
            break;
          case 4:
            YGNodeStyleSetMaxWidth(n, 60.0f + v);
            break;
          case 5:
            YGNodeStyleSetFlexDirection(
                n, static_cast<YGFlexDirection>(static_cast<int>(v * 10) % 4));
            break;
          case 6:
            YGNodeStyleSetJustifyContent(
                n, v < 30 ? YGJustifyCenter : YGJustifyFlexStart);
            break;
          case 7:
            YGNodeStyleSetAlignItems(
                n, v < 30 ? YGAlignCenter : YGAlignStretch);
            break;
          default:
            YGNodeSetNodeType(n, v < 30 ? YGNodeTypeText : YGNodeTypeDefault);
        }
      });
    };
    t.add(-1);
    t.edit(0, [](YGNodeRef n) {
      YGNodeStyleSetWidth(n, 200.3f);
      YGNodeStyleSetHeight(n, 301.7f);
    });
    for (int i = 1; i < 40; ++i) {
      int parent = 0;
      do {
        parent = r.range(0, i - 1);
      } while (
          YGNodeHasMeasureFunc(t.nodes[static_cast<size_t>(parent)].first));
      t.add(parent);
      if (withText && r.chance(35)) {
        texts.push_back(std::make_unique<Words>());
        Words* const words = texts.back().get();
        words->words.resize(static_cast<size_t>(r.range(1, 4)));
        for (float& word : words->words) {
          word = fraction(5, 40);
        }
        words->lineH = fraction(8, 20);
        t.edit(static_cast<size_t>(i), [=](YGNodeRef n) {
          YGNodeSetContext(n, words);
          YGNodeSetMeasureFunc(n, measureWords);
        });
      }
      change(static_cast<size_t>(i));
    }
    for (int step = 0; step < 40; ++step) {
      change(static_cast<size_t>(r.range(1, 39)));
      t.layout(YGUndefined, YGUndefined, !r.chance(15));
      if (HasFailure()) {
        return;
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Measure functions of all kinds, and hadOverflow
// ---------------------------------------------------------------------------
namespace {

// What a measure function may do with its constraints.
enum class ContentKind {
  Picture, // width from the height, at most 90 high
  PictureByWidth, // height from the width
  Clipped, // both sizes clipped to the offers
  Fixed, // ignores the offers
  Filling, // as high as offered
  Text, // wraps, at most 3 lines
  Count
};

struct Content {
  ContentKind kind = ContentKind::Picture;
  float width = 160.0f, height = 90.0f;
};

YGSize measureContent(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float height,
    YGMeasureMode heightMode) {
  const auto& c = *static_cast<const Content*>(YGNodeGetContext(node));
  const auto fit = [](float size, float offer, YGMeasureMode mode) {
    return mode == YGMeasureModeExactly ? offer
        : mode == YGMeasureModeAtMost   ? std::min(size, offer)
                                        : size;
  };
  const float w = fit(c.width, width, widthMode);
  const float h = fit(c.height, height, heightMode);
  switch (c.kind) {
    case ContentKind::Picture:
      return {fit(h * c.width / c.height, width, widthMode), h};
    case ContentKind::PictureByWidth:
      return {w, fit(w * c.height / c.width, height, heightMode)};
    case ContentKind::Clipped:
      return {w, h};
    case ContentKind::Filling:
      return {w, heightMode == YGMeasureModeUndefined ? c.height : height};
    case ContentKind::Text: {
      const float lines =
          std::min(3.0f, std::ceil(c.width / std::max(w, 7.0f) - 1e-3f));
      return {w, std::max(lines, 1.0f) * c.height};
    }
    default:
      return {c.width, c.height};
  }
}

void setContent(YGNodeRef n, Content& content) {
  YGNodeSetContext(n, &content);
  YGNodeSetMeasureFunc(n, measureContent);
}

} // namespace

TEST_F(YGFastPathTest, growing_picture_is_as_wide_as_in_stock) {
  // Its width comes from the height it grows to, not from its content height.
  for (int kind = 0; kind < static_cast<int>(ContentKind::Count); ++kind) {
    SCOPED_TRACE(kind);
    Content picture{static_cast<ContentKind>(kind)};
    Twins t;
    t.add(-1);
    t.add(0);
    t.edit(0, [](YGNodeRef n) { YGNodeStyleSetAlignItems(n, YGAlignCenter); });
    t.edit(1, [&](YGNodeRef n) {
      setContent(n, picture);
      YGNodeStyleSetFlexGrow(n, 1);
    });
    EXPECT_TRUE(t.layout(400, 180));
    if (picture.kind == ContentKind::Picture) {
      EXPECT_EQ(YGNodeLayoutGetWidth(t.nodes[1].first), 320.0f);
    }
    EXPECT_TRUE(t.layout(400, 100));
    EXPECT_TRUE(t.layout(100, 300));
  }
}

TEST_F(YGFastPathTest, measure_calls_are_the_ones_of_stock) {
  // The same constraints in the same order, also in layouts of changed trees.
  struct Call {
    float w, h;
    YGMeasureMode wm, hm;
    bool operator==(const Call& o) const {
      const auto same = [](float a, float b) {
        return a == b || (std::isnan(a) && std::isnan(b));
      };
      return same(w, o.w) && same(h, o.h) && wm == o.wm && hm == o.hm;
    }
  };
  static std::vector<Call> calls;
  const YGMeasureFunc record = [](YGNodeConstRef n,
                                  float w,
                                  YGMeasureMode wm,
                                  float h,
                                  YGMeasureMode hm) {
    calls.push_back({w, h, wm, hm});
    return measureContent(n, w, wm, h, hm);
  };
  Content contents[3] = {
      {ContentKind::Text, 500.0f, 18.0f},
      {ContentKind::Picture},
      {ContentKind::PictureByWidth}};
  std::vector<Call> expected;
  for (const bool fast : {false, true}) {
    calls.clear();
    YGNodeRef root = YGNodeNew();
    YGNodeRef row = YGNodeNew();
    YGNodeInsertChild(root, row, 0);
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeStyleSetPadding(row, YGEdgeAll, 8);
    YGNodeRef column = YGNodeNew();
    YGNodeStyleSetAlignItems(column, YGAlignFlexStart);
    YGNodeStyleSetFlexShrink(column, 1);
    YGNodeInsertChild(row, column, 0);
    for (size_t i = 0; i < 3; ++i) {
      YGNodeRef leaf = YGNodeNew();
      YGNodeSetContext(leaf, &contents[i]);
      YGNodeSetMeasureFunc(leaf, record);
      YGNodeInsertChild(i == 2 ? row : column, leaf, i == 2 ? 1 : i);
    }
    YGFastPathSetEnabled(fast);
    for (const float width : {300.0f, 250.0f, 600.0f}) {
      YGNodeCalculateLayout(root, width, 500, YGDirectionLTR);
      YGNodeMarkDirty(YGNodeGetChild(column, 0));
      YGNodeCalculateLayout(root, width, 500, YGDirectionLTR);
    }
    YGNodeFreeRecursive(root);
    if (!fast) {
      expected = calls;
    }
  }
  EXPECT_GT(expected.size(), 6u);
  EXPECT_TRUE(calls == expected);
}

TEST_F(YGFastPathTest, text_in_content_sized_row_matches_stock) {
  // A text is measured once with the width of the screen, and then shares it
  // with a wide text beside it.
  Content wide{ContentKind::Clipped, 669.0f, 18.0f};
  Content shrunk{ContentKind::Text, 561.0f, 28.0f};
  Twins t;
  t.add(-1);
  t.add(0); // 1: column
  t.add(1); // 2: row
  t.add(2); // 3: wide
  t.add(2); // 4: shrinks
  t.add(4); // 5: text
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetAlignSelf(n, YGAlignFlexEnd); });
  t.edit(2, [](YGNodeRef n) {
    YGNodeStyleSetFlexDirection(n, YGFlexDirectionRow);
  });
  t.edit(3, [&](YGNodeRef n) { setContent(n, wide); });
  t.edit(4, [](YGNodeRef n) {
    YGNodeStyleSetAlignItems(n, YGAlignFlexStart);
    YGNodeStyleSetFlexShrink(n, 1);
  });
  t.edit(5, [&](YGNodeRef n) { setContent(n, shrunk); });
  EXPECT_TRUE(t.layout(412, 619));
  EXPECT_TRUE(t.layout(800, 619));
}

TEST_F(YGFastPathTest, negative_and_huge_sizes_match_stock) {
  for (const float basis : {-3.0f, 0.0f, 1e30f, 3e38f}) {
    SCOPED_TRACE(basis);
    Twins t;
    t.add(-1);
    t.add(0);
    t.add(1);
    t.edit(1, [=](YGNodeRef n) { YGNodeStyleSetFlexBasis(n, basis); });
    t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 20); });
    // Sizes that large are left to the regular algorithm.
    EXPECT_EQ(t.layout(100, 100), basis < 1e15f);
    t.edit(2, [](YGNodeRef n) { YGNodeStyleSetMaxHeight(n, 3e38f); });
    EXPECT_FALSE(t.layout(100, 100));
    t.edit(1, [](YGNodeRef n) { YGNodeStyleSetFlexBasisAuto(n); });
    t.edit(2, [](YGNodeRef n) { YGNodeStyleSetMaxHeight(n, YGUndefined); });
    t.layout(100, 100);
  }
}

TEST_F(YGFastPathTest, infinite_owner_width_is_left_to_stock) {
  YGNodeRef root = YGNodeNew();
  YGNodeInsertChild(root, YGNodeNew(), 0);
  EXPECT_FALSE(layoutFast(root, std::numeric_limits<float>::infinity(), 100));
  YGNodeFreeRecursive(root);
}

TEST_F(YGFastPathTest, had_overflow_matches_stock) {
  // A node takes over the flags of its children before it stretches them, so
  // an overflow below may never reach it.
  Twins t;
  t.add(-1);
  t.add(0);
  t.add(1); // 2: flexible, with padding
  t.add(2);
  t.edit(2, [](YGNodeRef n) {
    YGNodeStyleSetFlex(n, 1);
    YGNodeStyleSetPadding(n, YGEdgeAll, 16);
  });
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 32); });
  EXPECT_TRUE(t.layout(1024, 825));
  EXPECT_TRUE(YGNodeLayoutGetHadOverflow(t.nodes[2].first));
  // Clean subtrees keep their flags, and a layout by the regular algorithm
  // goes on from them.
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 10); });
  t.layout(1024, 825);
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 500); });
  t.layout(1024, 400, false);
  t.layout(1024, 300);
}

TEST_F(YGFastPathTest, had_overflow_of_grown_children_matches_stock) {
  // The sizes the children grow to add up to more than the 796 by a rounding
  // error.
  Twins t;
  t.add(-1);
  t.add(0);
  t.add(0);
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetFlexGrow(n, 1); });
  t.edit(2, [](YGNodeRef n) {
    YGNodeStyleSetFlexGrow(n, 2);
    YGNodeStyleSetPadding(n, YGEdgeAll, 100);
  });
  EXPECT_TRUE(t.layout(444, 796));
  EXPECT_TRUE(YGNodeLayoutGetHadOverflow(t.nodes[0].first));
}

TEST_F(YGFastPathTest, owner_direction_change_visits_the_root_like_stock) {
  YGNodeRef roots[2];
  for (const bool fast : {true, false}) {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetHeight(root, 0);
    YGNodeRef child = YGNodeNew();
    YGNodeInsertChild(root, child, 0);
    YGNodeRef box = YGNodeNew();
    YGNodeStyleSetHeight(box, 1);
    YGNodeInsertChild(child, box, 0);
    YGFastPathSetEnabled(fast);
    YGNodeCalculateLayout(root, 85, 100, YGDirectionInherit);
    YGNodeCalculateLayout(root, 85, 100, YGDirectionLTR);
    roots[fast ? 0 : 1] = root;
  }
  EXPECT_EQ(
      YGNodeLayoutGetHadOverflow(roots[0]),
      YGNodeLayoutGetHadOverflow(roots[1]));
  YGNodeFreeRecursive(roots[0]);
  YGNodeFreeRecursive(roots[1]);
}

TEST_F(YGFastPathTest, child_config_changed_in_place_matches_stock) {
  YGConfigRef own = YGConfigNew();
  Twins t;
  t.add(-1);
  t.add(0);
  t.add(0);
  t.edit(1, [=](YGNodeRef n) {
    YGNodeSetConfig(n, own);
    YGNodeStyleSetHeight(n, 10.3f);
  });
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 10); });
  EXPECT_TRUE(t.layout(100, 100));
  YGConfigSetPointScaleFactor(own, 4);
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 11); });
  EXPECT_FALSE(t.layout(100, 100));
  YGConfigSetPointScaleFactor(own, 1);
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 12); });
  t.layout(100, 100);
  YGNodeSetConfig(t.nodes[1].first, t.config);
  YGNodeSetConfig(t.nodes[1].second, t.config);
  YGConfigFree(own);
}

TEST_F(YGFastPathTest, roots_sized_by_their_content_match_stock) {
  Content content{ContentKind::Text, 500.0f, 18.0f};
  Twins t;
  t.add(-1);
  t.add(0);
  t.add(1);
  t.add(0);
  t.edit(1, [](YGNodeRef n) {
    YGNodeStyleSetPadding(n, YGEdgeAll, 5);
    YGNodeStyleSetFlexGrow(n, 1);
    YGNodeStyleSetFlexBasis(n, 20);
  });
  t.edit(2, [&](YGNodeRef n) { setContent(n, content); });
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 10); });
  for (const float width : {YGUndefined, 200.0f, 90.0f}) {
    for (const float height : {YGUndefined, 300.0f, YGUndefined}) {
      EXPECT_TRUE(t.layout(width, height));
    }
  }
}

TEST_F(YGFastPathTest, unsupported_size_behind_unsupported_style) {
  // The negative maximum is found only once the baseline alignment is gone.
  Twins t;
  t.add(-1);
  t.add(0);
  t.edit(1, [](YGNodeRef n) {
    YGNodeStyleSetMaxWidth(n, -3);
    YGNodeStyleSetAlignSelf(n, YGAlignBaseline);
  });
  t.layout(100, 100);
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetPadding(n, YGEdgeAll, 1); });
  t.layout(100, 100);
  for (const float padding : {2.0f, 3.0f, 4.0f}) {
    t.edit(1, [=](YGNodeRef n) {
      YGNodeStyleSetAlignSelf(n, YGAlignStretch);
      YGNodeStyleSetPadding(n, YGEdgeAll, padding);
    });
    EXPECT_FALSE(t.layout(1, 100));
  }
}

TEST_F(YGFastPathTest, children_are_rounded_where_their_owner_was) {
  // Node 2 keeps its frame from before the scale changed, and is rounded to the
  // new grid. Its child is rounded at the position it had before that.
  YGConfigRef next = YGConfigNew();
  YGConfigSetPointScaleFactor(next, 2.625f);
  Twins t;
  t.add(-1);
  t.add(0);
  t.add(1);
  t.add(2);
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetPadding(n, YGEdgeAll, 6.3f); });
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetWidth(n, 12); });
  EXPECT_TRUE(t.layout(84, 228));
  // Laid out without a cache once, the next layout makes a new one.
  YGFastPathReleaseCaches();
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 1); });
  t.layout(84, 228);
  YGConfigSetPointScaleFactor(t.config, 2.625f);
  for (size_t i = 0; i < t.nodes.size(); ++i) {
    t.edit(i, [=](YGNodeRef n) { YGNodeSetConfig(n, next); });
  }
  for (const float padding : {2.5f, 3.5f, 4.5f}) {
    t.edit(
        0, [=](YGNodeRef n) { YGNodeStyleSetPadding(n, YGEdgeTop, padding); });
    t.layout(84, 228);
  }
  for (size_t i = 0; i < t.nodes.size(); ++i) {
    t.edit(i, [&](YGNodeRef n) { YGNodeSetConfig(n, t.config); });
  }
  YGConfigFree(next);
}

TEST_F(YGFastPathTest, clean_tree_is_visited_after_a_config_change) {
  // Back at the old scale, but another version: everything is laid out again,
  // and node 2 is then measured only, which leaves the flag of node 1 set.
  Twins t(1.1f);
  t.add(-1);
  t.add(0);
  t.add(1);
  t.add(2);
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 0); });
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetPadding(n, YGEdgeTop, 1); });
  EXPECT_TRUE(t.layout(448, 192));
  YGConfigSetPointScaleFactor(t.config, 0.0f);
  YGConfigSetPointScaleFactor(t.config, 1.1f);
  EXPECT_TRUE(t.layout(448, 192));
}

TEST_F(YGFastPathTest, positions_far_out_round_like_stock) {
  // Doubles are coarse there: the same size is rounded to another float.
  Twins t(3.5f);
  t.add(-1);
  t.add(0); // 1: moves away and back
  t.add(0); // 2
  t.add(2); // 3
  t.add(3); // 4
  for (const size_t i : {2, 3}) {
    t.edit(i, [](YGNodeRef n) { YGNodeStyleSetPadding(n, YGEdgeTop, 1); });
  }
  t.edit(4, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 1); });
  for (const float height : {3.0f, 1.25e9f, 5.0f, 1.25e10f, 1e6f, 7.0f}) {
    t.edit(1, [=](YGNodeRef n) { YGNodeStyleSetHeight(n, height); });
    EXPECT_TRUE(t.layout(177, 100));
  }
}

TEST_F(YGFastPathTest, repeated_rounding_at_half_a_pixel_like_stock) {
  // Nodes 1 to 6 are nested and start at half a pixel, so far out that the
  // floats are off by more than rounding tolerates. The ones that a layout does
  // not write are rounded again from their last frames, and place what is below
  // them by these. Which ones that are depends on where the edit is.
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    SCOPED_TRACE(seed);
    Rng r(seed);
    Twins t(2.625f);
    for (int i = 0; i < 7; ++i) {
      t.add(i - 1);
    }
    for (int i = 0; i < 7; ++i) {
      t.add(i); // 7 + i: to edit
    }
    for (size_t i = 1; i < 7; ++i) {
      const float halves = static_cast<float>(4 * r.range(-700, 700));
      const float height = static_cast<float>(4 * r.range(1, 700));
      t.edit(i, [=](YGNodeRef n) {
        YGNodeStyleSetMargin(n, YGEdgeTop, halves);
        YGNodeStyleSetHeight(n, height);
      });
    }
    for (int step = 0; step < 30; ++step) {
      const size_t i = 7 + static_cast<size_t>(r.range(0, 6));
      t.edit(i, [=](YGNodeRef n) {
        YGNodeStyleSetMaxWidth(n, static_cast<float>(10 + step));
      });
      EXPECT_TRUE(t.layout(400, 300));
    }
    if (HasFailure()) {
      return;
    }
  }
}

TEST_F(YGFastPathTest, rounding_when_the_owner_got_another_slot_like_stock) {
  // The node removed before node 1 gives that another place in the arrays. What
  // is below it keeps its frames, at the rounded position of node 2.
  for (int tops = -900; tops < -800; ++tops) {
    SCOPED_TRACE(tops);
    Twins t(2.625f);
    t.add(-1); // 0
    t.add(0); // 1
    t.add(1); // 2
    t.add(2); // 3
    t.add(3); // 4
    t.add(4); // 5
    t.add(0); // 6
    t.edit(2, [=](YGNodeRef n) {
      YGNodeStyleSetMargin(n, YGEdgeTop, static_cast<float>(tops));
    });
    t.edit(4, [](YGNodeRef n) { YGNodeStyleSetPadding(n, YGEdgeAll, 4); });
    t.edit(5, [=](YGNodeRef n) {
      YGNodeStyleSetHeight(n, static_cast<float>(2800 + tops) + 0.5f);
      YGNodeSetNodeType(n, YGNodeTypeText);
    });
    EXPECT_TRUE(t.layout(375, 923));
    YGNodeRemoveChild(t.nodes[0].first, t.nodes[6].first);
    YGNodeRemoveChild(t.nodes[0].second, t.nodes[6].second);
    EXPECT_TRUE(t.layout(375, 923));
    t.edit(0, [&](YGNodeRef n) {
      YGNodeInsertChild(
          n, n == t.nodes[0].first ? t.nodes[6].first : t.nodes[6].second, 0);
    });
    EXPECT_TRUE(t.layout(375, 923));
    if (HasFailure()) {
      return;
    }
  }
}

TEST_F(YGFastPathTest, subtree_removed_after_a_right_to_left_layout) {
  Twins t;
  t.add(-1);
  t.add(0);
  t.add(1); // 2: moves to the root
  t.add(2);
  EXPECT_TRUE(t.layout(70, 100));
  t.direction = YGDirectionRTL;
  EXPECT_FALSE(t.layout(70, 100));
  t.direction = YGDirectionLTR;
  const auto [a, b] = t.nodes[2];
  YGNodeRemoveChild(t.nodes[1].first, a);
  YGNodeRemoveChild(t.nodes[1].second, b);
  EXPECT_TRUE(t.layout(0, 100));
  YGNodeInsertChild(t.nodes[0].first, a, 0);
  YGNodeInsertChild(t.nodes[0].second, b, 0);
  EXPECT_TRUE(t.layout(0, 100));
}

TEST_F(YGFastPathTest, measure_functions_see_their_box_model) {
  // It is stored in the node before the measure function is called.
  static std::vector<float> seen;
  const YGMeasureFunc measure = [](YGNodeConstRef node,
                                   float width,
                                   YGMeasureMode /*widthMode*/,
                                   float /*height*/,
                                   YGMeasureMode /*heightMode*/) {
    const YGNodeConstRef owner = YGNodeGetOwner(const_cast<YGNodeRef>(node));
    for (const YGNodeConstRef n : {node, owner}) {
      for (const YGEdge edge : {YGEdgeLeft, YGEdgeTop, YGEdgeRight}) {
        seen.push_back(YGNodeLayoutGetPadding(n, edge));
        seen.push_back(YGNodeLayoutGetBorder(n, edge));
        seen.push_back(YGNodeLayoutGetMargin(n, edge));
      }
      seen.push_back(static_cast<float>(YGNodeLayoutGetDirection(n)));
    }
    return YGSize{width - YGNodeLayoutGetPadding(node, YGEdgeLeft), 20.0f};
  };
  std::vector<float> all[2];
  for (const bool fast : {false, true}) {
    YGFastPathSetEnabled(fast);
    seen.clear();
    YGNodeRef root = YGNodeNew();
    YGNodeRef owner = YGNodeNew();
    YGNodeRef node = YGNodeNew();
    YGNodeInsertChild(root, owner, 0);
    YGNodeInsertChild(owner, node, 0);
    YGNodeSetMeasureFunc(node, measure);
    YGNodeStyleSetAlignSelf(node, YGAlignFlexStart);
    for (int i = 0; i < 4; ++i) {
      const auto v = static_cast<float>(i);
      YGNodeStyleSetPadding(node, YGEdgeLeft, 10 + 20 * v);
      YGNodeStyleSetBorder(node, YGEdgeTop, 1 + v);
      YGNodeStyleSetMargin(node, YGEdgeAll, 3 + v);
      YGNodeStyleSetPadding(owner, YGEdgeAll, 2 * v);
      YGNodeCalculateLayout(root, 100, 100, YGDirectionLTR);
      seen.push_back(YGNodeLayoutGetWidth(node));
    }
    all[fast ? 1 : 0] = seen;
    YGNodeFreeRecursive(root);
  }
  EXPECT_EQ(all[0], all[1]);
}

TEST_F(YGFastPathTest, compaction_keeps_what_was_rounded_like_stock) {
  // Removing the 1100 nodes compacts the arrays.
  Twins t(2.625f);
  const std::pair<int, size_t> places[] = {
      {-1, 0},
      {0, 0},
      {0, 1},
      {2, 0},
      {2, 0},
      {2, 1},
      {5, 0},
      {5, 1},
      {7, 0},
      {7, 1},
      {9, 0}};
  const auto insert = [&](int parent, size_t at) {
    const size_t i = t.nodes.size();
    t.add(-1);
    if (parent >= 0) {
      const auto& p = t.nodes[static_cast<size_t>(parent)];
      YGNodeInsertChild(p.first, t.nodes[i].first, at);
      YGNodeInsertChild(p.second, t.nodes[i].second, at);
    }
  };
  for (const auto& [parent, at] : places) {
    insert(parent, at);
  }
  const auto setHeight = [&](size_t i, float height) {
    t.edit(i, [=](YGNodeRef n) { YGNodeStyleSetHeight(n, height); });
  };
  t.edit(7, [](YGNodeRef n) { YGNodeStyleSetMargin(n, YGEdgeTop, 1); });
  setHeight(9, 0);
  setHeight(10, 10605.1426f);
  setHeight(1, 1523.80957f);
  setHeight(4, 781.142944f);
  EXPECT_TRUE(t.layout(400, 300));
  YGNodeRef big[2];
  for (const bool first : {true, false}) {
    YGNodeRef b = big[first ? 0 : 1] = YGNodeNewWithConfig(t.config);
    for (size_t i = 0; i < 1100; ++i) {
      YGNodeInsertChild(b, YGNodeNewWithConfig(t.config), i);
    }
    YGNodeInsertChild(first ? t.nodes[4].first : t.nodes[4].second, b, 0);
  }
  EXPECT_TRUE(t.layout(400, 300));
  insert(5, 1);
  YGNodeFreeRecursive(big[0]);
  YGNodeFreeRecursive(big[1]);
  setHeight(1, 781.142944f);
  EXPECT_TRUE(t.layout(400, 300));
  setHeight(4, 1067.80957f);
  EXPECT_TRUE(t.layout(400, 300));
}

TEST_F(YGFastPathTest, infinite_content_matches_stock) {
  Content content{ContentKind::Fixed, 50.0f, INFINITY};
  for (int variant = 0; variant < 5; ++variant) {
    for (const float height : {100.0f, YGUndefined}) {
      SCOPED_TRACE(variant);
      Twins t;
      t.add(-1);
      t.add(0);
      t.add(0);
      t.add(2);
      t.edit(1, [&](YGNodeRef n) { setContent(n, content); });
      t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 42); });
      t.edit(variant < 3 ? 2 : 0, [=](YGNodeRef n) {
        switch (variant) {
          case 0:
            YGNodeStyleSetFlexShrink(n, 0.1f);
            YGNodeStyleSetMinHeight(n, 20);
            break;
          case 1:
            YGNodeStyleSetDisplay(n, YGDisplayNone);
            break;
          case 2:
            YGNodeStyleSetFlexGrow(n, 1);
            break;
          case 3:
            YGNodeStyleSetMinHeight(n, 100);
            YGNodeStyleSetJustifyContent(n, YGJustifyCenter);
            break;
          default:
            YGNodeStyleSetMaxHeight(n, 300);
            YGNodeStyleSetFlexDirection(n, YGFlexDirectionColumnReverse);
        }
      });
      for (const float width : {100.0f, 120.0f}) {
        EXPECT_TRUE(t.layout(width, height));
      }
      t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 43); });
      EXPECT_TRUE(t.layout(120, height));
    }
  }
}

TEST_F(YGFastPathTest, very_tall_content_is_rounded_like_stock) {
  // Floats are too coarse for the pixel grid at these sizes.
  Twins t(2.75f);
  for (const int parent : {-1, 0, 0, 2, 3, 3, 5, 5}) {
    t.add(parent);
  }
  const auto setHeight = [&](size_t i, float height) {
    t.edit(i, [=](YGNodeRef n) { YGNodeStyleSetHeight(n, height); });
  };
  setHeight(4, 128187.688f);
  setHeight(6, 174014.141f);
  setHeight(7, 10);
  EXPECT_TRUE(t.layout(400, 300));
  for (const float height : {0.0f, 18344.9199f, 3.3f, 18344.9199f, 0.0f}) {
    setHeight(1, height);
    EXPECT_TRUE(t.layout(400, 300));
  }
}

TEST_F(YGFastPathTest, parts_laid_out_alone_like_stock) {
  // Subtrees laid out on their own, from right to left too, and configs that
  // change what a cached height is good for.
  for (uint32_t seed = 1; seed <= 1500; ++seed) {
    SCOPED_TRACE(seed);
    Rng r(seed);
    Twins t;
    const int count = r.range(4, 12);
    for (int i = 0; i < count; ++i) {
      t.add(i == 0 ? -1 : r.range(std::max(0, i - 3), i - 1));
    }
    for (int step = 0; step < 12; ++step) {
      const auto i = static_cast<size_t>(r.range(0, count - 1));
      const float v = static_cast<float>(10 * r.range(0, 12));
      const int kind = r.range(0, 9);
      t.edit(i, [=](YGNodeRef n) {
        switch (kind) {
          case 0:
            YGNodeStyleSetHeight(n, v);
            break;
          case 1:
            YGNodeStyleSetMinWidth(n, v);
            break;
          case 2:
            YGNodeStyleSetMargin(n, YGEdgeLeft, v);
            break;
          case 3:
            YGNodeStyleSetAlignItems(
                n, v < 60 ? YGAlignStretch : YGAlignCenter);
            break;
          case 4:
            YGNodeStyleSetFlexDirection(
                n, v < 60 ? YGFlexDirectionColumn : YGFlexDirectionRow);
            break;
          case 5:
            YGNodeStyleSetPadding(n, YGEdgeRight, v / 8);
            break;
          default:
            break;
        }
      });
      if (kind == 6) {
        t.edit(i, [=](YGNodeRef n) {
          YGNodeCalculateLayout(
              n, v, YGUndefined, v < 60 ? YGDirectionRTL : YGDirectionLTR);
        });
      } else if (kind == 7) {
        YGConfigSetErrata(
            t.config,
            v < 60 ? YGErrataNone : YGConfigGetErrata(YGConfigGetDefault()));
      }
      t.layout(r.chance(70) ? 100.0f : v, r.chance(50) ? YGUndefined : v);
    }
    if (HasFailure()) {
      return;
    }
  }
}

TEST_F(YGFastPathTest, sizes_cached_for_an_indefinite_height_like_stock) {
  // Laid out without the errata of the default config, containers of unknown
  // height are cached as such. Another config that is equal to the one they
  // have by then makes these results pass for current ones.
  YGConfigRef next = YGConfigNew();
  Twins t;
  t.add(-1);
  t.add(0);
  t.add(1);
  t.add(0);
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 10); });
  t.layout(200, YGUndefined);
  YGFastPathReleaseCaches();
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 19); });
  t.layout(200, YGUndefined); // the next one gets a cache
  const YGErrata errata = YGConfigGetErrata(t.config);
  YGConfigSetErrata(t.config, YGErrataNone);
  t.layout(250, YGUndefined);
  YGConfigSetErrata(t.config, errata);
  for (size_t i = 0; i < t.nodes.size(); ++i) {
    t.edit(i, [=](YGNodeRef n) { YGNodeSetConfig(n, next); });
  }
  for (const float height : {20.0f, 21.0f, 22.0f}) {
    t.edit(3, [=](YGNodeRef n) { YGNodeStyleSetHeight(n, height); });
    t.layout(250, YGUndefined);
  }
  for (size_t i = 0; i < t.nodes.size(); ++i) {
    t.edit(i, [&](YGNodeRef n) { YGNodeSetConfig(n, t.config); });
  }
  YGConfigFree(next);
}

TEST_F(YGFastPathTest, what_follows_huge_content_is_rounded_like_stock) {
  // Node 5 is so far out that moving its owner by whole pixels changes how its
  // edges are rounded.
  for (const float scale : {7.0f, 3.0f, 1.0f}) {
    for (const float content : {1.1e7f, 3.3e9f, 9e14f, 1.1e16f, 3.3e17f}) {
      for (const float height : {20.0f, 7.0f, 100.0f}) {
        SCOPED_TRACE(content);
        Content huge{ContentKind::Fixed, 10.0f, content};
        Twins t(scale);
        t.add(-1);
        t.add(0); // 1: moves node 2
        t.add(0);
        t.add(2); // 3: visited with node 2
        t.add(2); // 4: huge
        t.add(2); // 5
        t.edit(4, [&](YGNodeRef n) { setContent(n, huge); });
        t.edit(5, [=](YGNodeRef n) { YGNodeStyleSetHeight(n, height); });
        for (int i = 0; i < 24; ++i) {
          t.edit(i % 3 == 2 ? 3 : 1, [=](YGNodeRef n) {
            YGNodeStyleSetHeight(n, static_cast<float>(i * i % 37));
          });
          EXPECT_TRUE(t.layout(100, 100));
        }
      }
    }
  }
}

TEST_F(YGFastPathTest, hidden_node_laid_out_on_its_own_is_rounded_like_stock) {
  // It keeps that layout until its owner is laid out again, and every layout of
  // the tree rounds it once more. The floats are coarse at this scale, so that
  // it keeps growing.
  Twins t(1000.0f);
  t.add(-1);
  t.add(0);
  t.add(1); // hidden
  t.add(0);
  t.edit(
      1, [](YGNodeRef n) { YGNodeStyleSetMargin(n, YGEdgeLeft, 42.2148209f); });
  t.edit(2, [](YGNodeRef n) {
    YGNodeStyleSetDisplay(n, YGDisplayNone);
    YGNodeStyleSetWidth(n, 49.9418716f);
    YGNodeStyleSetHeight(n, 20.3337f);
    YGNodeSetNodeType(n, YGNodeTypeText);
  });
  t.layout(150, 100);
  t.edit(2, [](YGNodeRef n) {
    YGNodeCalculateLayout(n, 10, 100, YGDirectionLTR);
  });
  for (int i = 0; i < 8; ++i) {
    t.edit(3, [=](YGNodeRef n) {
      YGNodeStyleSetMaxWidth(n, static_cast<float>(20 + i));
    });
    t.layout(150, 100);
  }
}

// Guards the copy of the regular algorithm's passes in FastPath.cpp: any change
// of the regular algorithm it lacks shows up here.
TEST_F(YGFastPathTest, random_trees_with_content_like_stock) {
  int served = 0;
  for (uint32_t seed = 1; seed <= 400; ++seed) {
    SCOPED_TRACE(seed);
    Rng r(seed);
    constexpr float scales[] = {1.0f, 2.0f, 3.0f, 2.625f, 0.0f};
    Twins t(scales[seed % 5]);
    std::vector<std::unique_ptr<Content>> contents;
    const auto length = [&](int hi) {
      return static_cast<float>(r.range(0, hi * 4)) / 4.0f;
    };
    const auto change = [&](size_t i) {
      const float v = length(120);
      const int kind = r.range(0, 15);
      const int choice = r.range(0, 3);
      t.edit(i, [&](YGNodeRef n) {
        switch (kind) {
          case 0:
            YGNodeStyleSetHeight(n, choice == 0 ? YGUndefined : v);
            break;
          case 1:
            YGNodeStyleSetWidth(n, choice == 0 ? YGUndefined : v);
            break;
          case 2:
            YGNodeStyleSetMargin(
                n, choice == 0 ? YGEdgeAll : YGEdgeTop, v / 8 - 2);
            break;
          case 3:
            YGNodeStyleSetPadding(
                n, choice == 0 ? YGEdgeAll : YGEdgeLeft, v / 8);
            break;
          case 4:
            YGNodeStyleSetMinWidth(n, v / 2);
            break;
          case 5:
            YGNodeStyleSetMaxWidth(n, 60.0f + v);
            break;
          case 6:
            YGNodeStyleSetMinHeight(n, v / 2);
            break;
          case 7:
            YGNodeStyleSetMaxHeight(n, 60.0f + v);
            break;
          case 8:
          case 9:
            YGNodeStyleSetFlexDirection(
                n, static_cast<YGFlexDirection>(choice));
            break;
          case 10:
            YGNodeStyleSetJustifyContent(
                n, static_cast<YGJustify>(YGJustifyFlexStart + choice + 1));
            break;
          case 11:
            YGNodeStyleSetAlignItems(
                n, static_cast<YGAlign>(YGAlignFlexStart + choice));
            break;
          case 12:
            YGNodeStyleSetFlexGrow(n, static_cast<float>(choice));
            break;
          case 13:
            YGNodeStyleSetFlexShrink(n, static_cast<float>(choice));
            break;
          case 14:
            YGNodeStyleSetFlexBasis(n, choice == 0 ? YGUndefined : v / 2);
            break;
          default:
            YGNodeStyleSetGap(n, YGGutterAll, v / 16);
        }
      });
    };
    t.add(-1);
    const int count = r.range(3, 25);
    for (int i = 1; i < count; ++i) {
      int parent = 0;
      do {
        parent = r.range(0, i - 1);
      } while (
          YGNodeHasMeasureFunc(t.nodes[static_cast<size_t>(parent)].first));
      t.add(parent);
      if (r.chance(35)) {
        contents.push_back(
            std::make_unique<Content>(Content{
                static_cast<ContentKind>(
                    r.range(0, static_cast<int>(ContentKind::Count) - 1)),
                length(300) + 1.0f,
                length(60) + 1.0f}));
        t.edit(static_cast<size_t>(i), [&](YGNodeRef n) {
          setContent(n, *contents.back());
        });
      }
      for (int k = r.range(0, 3); k > 0; --k) {
        change(static_cast<size_t>(i));
      }
    }
    float width = 320.0f;
    for (int step = 0; step < 15; ++step) {
      if (step != 0) {
        change(static_cast<size_t>(r.range(0, count - 1)));
      }
      if (r.chance(15)) {
        width = 200.0f + length(300);
      }
      served += t.layout(width, 480.0f, !r.chance(10)) ? 1 : 0;
      if (HasFailure()) {
        return;
      }
    }
  }
  EXPECT_GT(served, 4000);
}

// ---------------------------------------------------------------------------
// What apps use: absolute nodes, percentages, scroll containers, auto margins,
// subtrees that are left to the regular algorithm, and cloned trees
// ---------------------------------------------------------------------------
namespace {

using Change = std::function<void(YGNodeRef)>;

// A random change of a node's style. The root only gets those that the fast
// path supports there.
Change randomAppStyle(Rng& r, bool isRoot) {
  const float v = static_cast<float>(r.range(0, 480)) / 4.0f;
  const auto percent = static_cast<float>(r.range(0, 12) * 10);
  const int choice = r.range(0, 3);
  const auto edge = static_cast<YGEdge>(r.range(YGEdgeLeft, YGEdgeAll));
  const bool horizontal = r.chance(50);
  const bool isPercent = r.chance(50);
  const auto axis = [=](auto point, auto percentage) -> Change {
    return
        [=](YGNodeRef n) { isPercent ? percentage(n, percent) : point(n, v); };
  };
  switch (r.range(isRoot ? 3 : 0, 17)) {
    case 0:
    case 1:
      return [=](YGNodeRef n) {
        YGNodeStyleSetPositionType(
            n, choice == 0 ? YGPositionTypeRelative : YGPositionTypeAbsolute);
      };
    case 2:
      // Left to the regular algorithm, with everything below.
      return [=](YGNodeRef n) {
        if (choice == 0) {
          YGNodeStyleSetAlignItems(n, YGAlignBaseline);
        } else {
          YGNodeStyleSetFlexWrap(n, choice == 1 ? YGWrapNoWrap : YGWrapWrap);
        }
      };
    case 3:
    case 4:
      return [=](YGNodeRef n) {
        isPercent ? YGNodeStyleSetPositionPercent(n, edge, percent)
                  : YGNodeStyleSetPosition(n, edge, v / 4 - 10);
      };
    case 5:
      return horizontal
          ? axis(YGNodeStyleSetWidth, YGNodeStyleSetWidthPercent)
          : axis(YGNodeStyleSetHeight, YGNodeStyleSetHeightPercent);
    case 6:
      return horizontal
          ? axis(YGNodeStyleSetMinWidth, YGNodeStyleSetMinWidthPercent)
          : axis(YGNodeStyleSetMinHeight, YGNodeStyleSetMinHeightPercent);
    case 7:
      return horizontal
          ? axis(YGNodeStyleSetMaxWidth, YGNodeStyleSetMaxWidthPercent)
          : axis(YGNodeStyleSetMaxHeight, YGNodeStyleSetMaxHeightPercent);
    case 8:
      return [=](YGNodeRef n) {
        horizontal ? YGNodeStyleSetWidthAuto(n) : YGNodeStyleSetHeightAuto(n);
      };
    case 9:
      return [=](YGNodeRef n) { YGNodeStyleSetMarginAuto(n, edge); };
    case 10:
      return [=](YGNodeRef n) { YGNodeStyleSetMargin(n, edge, v / 8 - 2); };
    case 11:
      return [=](YGNodeRef n) { YGNodeStyleSetPadding(n, edge, v / 8); };
    case 12:
      return [=](YGNodeRef n) {
        YGNodeStyleSetOverflow(n, static_cast<YGOverflow>(choice % 3));
      };
    case 13:
      return [=](YGNodeRef n) {
        YGNodeStyleSetFlexDirection(n, static_cast<YGFlexDirection>(choice));
      };
    case 14:
      return [=](YGNodeRef n) {
        YGNodeStyleSetJustifyContent(
            n, static_cast<YGJustify>(YGJustifyFlexStart + choice + 1));
      };
    case 15:
      return [=](YGNodeRef n) {
        YGNodeStyleSetAlignItems(
            n, static_cast<YGAlign>(YGAlignFlexStart + choice));
      };
    case 16:
      return [=](YGNodeRef n) {
        horizontal ? YGNodeStyleSetFlexGrow(n, static_cast<float>(choice))
                   : YGNodeStyleSetFlexShrink(n, static_cast<float>(choice));
      };
    default:
      return [=](YGNodeRef n) {
        YGNodeStyleSetDisplay(n, choice == 0 ? YGDisplayNone : YGDisplayFlex);
      };
  }
}

std::unique_ptr<Content> randomContent(Rng& r) {
  return std::make_unique<Content>(Content{
      static_cast<ContentKind>(
          r.range(0, static_cast<int>(ContentKind::Count) - 1)),
      static_cast<float>(r.range(1, 300)),
      static_cast<float>(r.range(1, 60))});
}

// Revisions of a tree that share the nodes that did not change, as in the new
// architecture of React Native.
struct Revisions {
  YGConfigRef config = YGConfigNew();
  std::vector<YGNodeRef> roots; // the last ones
  std::vector<YGNodeRef> all; // every node, to free them at the end
  std::vector<std::array<float, 2>> offers; // to measure functions
  int clonedInLayout = 0;

  Revisions(float pointScale, YGErrata errata) {
    YGConfigSetPointScaleFactor(config, pointScale);
    YGConfigSetErrata(config, errata);
    YGConfigSetContext(config, this);
    YGConfigSetCloneNodeFunc(
        config, [](YGNodeConstRef node, YGNodeConstRef, size_t) {
          Revisions& r = of(node);
          ++r.clonedInLayout;
          return r.clone(node);
        });
    roots.push_back(create());
  }
  ~Revisions() {
    for (YGNodeRef n : all) {
      YGNodeFinalize(n);
    }
    YGConfigFree(config);
  }
  Revisions(const Revisions&) = delete;
  Revisions& operator=(const Revisions&) = delete;

  static Revisions& of(YGNodeConstRef node) {
    return *static_cast<Revisions*>(
        YGConfigGetContext(YGNodeGetConfig(const_cast<YGNodeRef>(node))));
  }
  YGNodeRef create() {
    all.push_back(YGNodeNewWithConfig(config));
    return all.back();
  }
  YGNodeRef clone(YGNodeConstRef node) {
    all.push_back(YGNodeClone(node));
    return all.back();
  }
  // The node at `path` in a new revision.
  YGNodeRef commit(const std::vector<size_t>& path) {
    YGNodeRef n = clone(roots.back());
    roots.push_back(n);
    if (roots.size() > 3) {
      roots.erase(roots.begin());
    }
    for (size_t i : path) {
      YGNodeRef child = clone(YGNodeGetChild(n, i));
      YGNodeSwapChild(n, child, i);
      n = child;
    }
    return n;
  }
  void setContent(YGNodeRef n, Content& content) {
    YGNodeSetContext(n, &content);
    YGNodeSetMeasureFunc(
        n,
        [](YGNodeConstRef node,
           float w,
           YGMeasureMode wm,
           float h,
           YGMeasureMode hm) {
          of(node).offers.push_back(
              {std::isnan(w) ? -1.0f : w, std::isnan(h) ? -1.0f : h});
          return measureContent(node, w, wm, h, hm);
        });
  }
  void layout(float width, float height) {
    offers.clear();
    clonedInLayout = 0;
    YGNodeCalculateLayout(roots.back(), width, height, YGDirectionLTR);
  }
};

void expectSameTree(YGNodeRef a, YGNodeRef b) {
  expectSameGetters(a, b, 0.0f, 0);
  ASSERT_EQ(YGNodeGetChildCount(a), YGNodeGetChildCount(b));
  for (size_t i = 0; i < YGNodeGetChildCount(a); ++i) {
    YGNodeRef x = YGNodeGetChild(a, i);
    YGNodeRef y = YGNodeGetChild(b, i);
    // The same nodes are shared with other revisions.
    EXPECT_EQ(YGNodeGetOwner(x) == a, YGNodeGetOwner(y) == b);
    expectSameTree(x, y);
  }
}

// Lays out the newest revision of both, the first one with the fast path.
bool layoutBoth(Revisions (&t)[2], float width, float height) {
  const uint64_t hits = YGFastPathHits();
  YGFastPathSetEnabled(true);
  t[0].layout(width, height);
  const bool served = YGFastPathHits() != hits;
  YGFastPathSetEnabled(false);
  t[1].layout(width, height);
  YGFastPathSetEnabled(true);
  EXPECT_EQ(t[0].clonedInLayout, t[1].clonedInLayout);
  EXPECT_TRUE(t[0].offers == t[1].offers);
  for (size_t i = 0; i < t[0].roots.size(); ++i) {
    expectSameTree(t[0].roots[i], t[1].roots[i]);
  }
  return served;
}

} // namespace

TEST_F(YGFastPathTest, absolute_nodes_and_percentages_are_supported) {
  Twins t;
  t.add(-1);
  t.add(0);
  t.add(0);
  t.add(2);
  t.edit(0, [](YGNodeRef n) { YGNodeStyleSetOverflow(n, YGOverflowScroll); });
  t.edit(1, [](YGNodeRef n) {
    YGNodeStyleSetPositionType(n, YGPositionTypeAbsolute);
    YGNodeStyleSetPosition(n, YGEdgeRight, 10);
    YGNodeStyleSetPositionPercent(n, YGEdgeTop, 10);
    YGNodeStyleSetWidthPercent(n, 25);
    YGNodeStyleSetHeight(n, 30);
  });
  t.edit(2, [](YGNodeRef n) {
    YGNodeStyleSetWidthPercent(n, 50);
    YGNodeStyleSetHeight(n, 40);
    YGNodeStyleSetMarginAuto(n, YGEdgeLeft);
  });
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetHeightPercent(n, 50); });
  EXPECT_TRUE(t.layout(200, 100));
  EXPECT_EQ(YGNodeLayoutGetLeft(t.nodes[1].first), 140.0f);
  EXPECT_EQ(YGNodeLayoutGetTop(t.nodes[1].first), 10.0f);
  EXPECT_EQ(YGNodeLayoutGetLeft(t.nodes[2].first), 100.0f);
  EXPECT_EQ(YGNodeLayoutGetHeight(t.nodes[3].first), 20.0f);
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 60); });
  EXPECT_TRUE(t.layout(200, 100));
  EXPECT_TRUE(t.layout(300, 100));
}

TEST_F(YGFastPathTest, wrapping_container_does_not_stop_the_fast_path) {
  // Only the subtree of the container is left to the regular algorithm.
  Twins t;
  t.add(-1);
  t.add(0);
  for (int i = 0; i < 3; ++i) {
    t.add(1);
    t.edit(t.nodes.size() - 1, [](YGNodeRef n) {
      YGNodeStyleSetWidth(n, 40);
      YGNodeStyleSetHeight(n, 10);
    });
  }
  t.add(0);
  t.edit(1, [](YGNodeRef n) {
    YGNodeStyleSetFlexDirection(n, YGFlexDirectionRow);
    YGNodeStyleSetFlexWrap(n, YGWrapWrap);
  });
  t.edit(5, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 5); });
  EXPECT_TRUE(t.layout(100, 100));
  EXPECT_EQ(t.height(1), 20.0f);
  t.edit(3, [](YGNodeRef n) { YGNodeStyleSetWidth(n, 80); });
  EXPECT_TRUE(t.layout(100, 100));
  EXPECT_EQ(t.height(1), 30.0f);
}

TEST_F(YGFastPathTest, wrapping_container_without_a_box_is_left_to_stock) {
  // With display: contents its children belong to its parent.
  Twins t;
  t.add(-1);
  t.add(0);
  t.add(1);
  t.edit(1, [](YGNodeRef n) {
    YGNodeStyleSetFlexWrap(n, YGWrapWrap);
    YGNodeStyleSetDisplay(n, YGDisplayContents);
  });
  t.edit(2, [](YGNodeRef n) { YGNodeStyleSetHeight(n, 10); });
  EXPECT_FALSE(t.layout(100, 100));
  t.edit(1, [](YGNodeRef n) { YGNodeStyleSetDisplay(n, YGDisplayFlex); });
  t.layout(100, 100);
}

TEST_F(YGFastPathTest, random_app_trees_like_stock) {
  int served = 0;
  for (uint32_t seed = 1; seed <= 400; ++seed) {
    SCOPED_TRACE(seed);
    Rng r(seed);
    constexpr float scales[] = {1.0f, 2.0f, 3.0f, 2.625f, 0.0f};
    Twins t(scales[seed % 5]);
    YGConfigSetErrata(
        t.config, seed % 2 == 0 ? YGErrataAll : YGConfigGetErrata(t.config));
    std::vector<std::unique_ptr<Content>> contents;
    const auto change = [&](int i) {
      t.edit(static_cast<size_t>(i), randomAppStyle(r, i == 0));
    };
    t.add(-1);
    const int count = r.range(3, 25);
    for (int i = 1; i < count; ++i) {
      int parent = 0;
      do {
        parent = r.range(0, i - 1);
      } while (
          YGNodeHasMeasureFunc(t.nodes[static_cast<size_t>(parent)].first));
      t.add(parent);
      if (r.chance(35)) {
        contents.push_back(randomContent(r));
        t.edit(static_cast<size_t>(i), [&](YGNodeRef n) {
          setContent(n, *contents.back());
        });
      }
      for (int k = r.range(0, 4); k > 0; --k) {
        change(i);
      }
    }
    float width = 320.0f;
    for (int step = 0; step < 15; ++step) {
      if (step != 0) {
        change(r.range(0, count - 1));
      }
      if (r.chance(15)) {
        width = static_cast<float>(r.range(100, 500));
      }
      served += t.layout(width, 480.0f, !r.chance(10)) ? 1 : 0;
      if (HasFailure()) {
        return;
      }
    }
  }
  EXPECT_GT(served, 3000);
}

TEST_F(YGFastPathTest, cloned_tree_shares_what_did_not_change) {
  Revisions t[2] = {{1.0f, YGErrataAll}, {1.0f, YGErrataAll}};
  Content content{ContentKind::Text, 300.0f, 10.0f};
  for (Revisions& r : t) {
    for (size_t i = 0; i < 3; ++i) {
      YGNodeRef row = r.create();
      YGNodeInsertChild(r.roots[0], row, i);
      YGNodeRef text = r.create();
      r.setContent(text, content);
      YGNodeInsertChild(row, text, 0);
    }
  }
  EXPECT_TRUE(layoutBoth(t, 100, 100));
  EXPECT_EQ(t[0].offers.size(), 3u);
  for (Revisions& r : t) {
    YGNodeStyleSetHeight(r.commit({1, 0}), 25.0f);
  }
  EXPECT_TRUE(layoutBoth(t, 100, 100));
  EXPECT_TRUE(t[0].offers.empty());
  YGNodeRef before = t[0].roots[0];
  YGNodeRef after = t[0].roots[1];
  EXPECT_EQ(YGNodeLayoutGetHeight(YGNodeGetChild(before, 1)), 30.0f);
  EXPECT_EQ(YGNodeLayoutGetHeight(YGNodeGetChild(after, 1)), 25.0f);
  EXPECT_EQ(YGNodeLayoutGetTop(YGNodeGetChild(after, 2)), 55.0f);
  // The other rows got new nodes, their texts did not.
  EXPECT_EQ(
      YGNodeGetChild(YGNodeGetChild(before, 0), 0),
      YGNodeGetChild(YGNodeGetChild(after, 0), 0));
}

TEST_F(YGFastPathTest, random_revisions_of_cloned_trees_like_stock) {
  int served = 0;
  for (uint32_t seed = 1; seed <= 400; ++seed) {
    SCOPED_TRACE(seed);
    Rng r(seed);
    constexpr float scales[] = {1.0f, 2.0f, 3.0f, 2.625f, 0.0f};
    const YGErrata errata = seed % 4 == 0 ? YGErrataNone : YGErrataAll;
    Revisions t[2] = {{scales[seed % 5], errata}, {scales[seed % 5], errata}};
    std::vector<std::unique_ptr<Content>> contents;
    // Inserts the same new node below both.
    const auto insert = [&](YGNodeRef(&parents)[2]) {
      Content* content = nullptr;
      if (r.chance(35)) {
        contents.push_back(randomContent(r));
        content = contents.back().get();
      }
      std::vector<Change> changes;
      for (int k = r.range(0, 4); k > 0; --k) {
        changes.push_back(randomAppStyle(r, false));
      }
      const auto index = static_cast<size_t>(
          r.range(0, static_cast<int>(YGNodeGetChildCount(parents[0]))));
      for (size_t j = 0; j < 2; ++j) {
        YGNodeRef n = t[j].create();
        if (content != nullptr) {
          t[j].setContent(n, *content);
        }
        for (const Change& change : changes) {
          change(n);
        }
        YGNodeInsertChild(parents[j], n, index);
        parents[j] = n;
      }
    };
    const auto randomPath = [&](int stopPercent) {
      std::vector<size_t> path;
      YGNodeRef n = t[0].roots.back();
      while (YGNodeGetChildCount(n) != 0 && !r.chance(stopPercent)) {
        path.push_back(
            static_cast<size_t>(
                r.range(0, static_cast<int>(YGNodeGetChildCount(n)) - 1)));
        n = YGNodeGetChild(n, path.back());
      }
      return path;
    };
    for (int i = r.range(2, 8); i > 0; --i) {
      YGNodeRef parents[2] = {t[0].roots[0], t[1].roots[0]};
      for (int depth = r.range(1, 4); depth > 0; --depth) {
        insert(parents);
        if (YGNodeHasMeasureFunc(parents[0])) {
          break;
        }
      }
    }
    float width = 320.0f;
    for (int step = 0; step < 15; ++step) {
      if (step != 0) {
        const auto path = randomPath(25);
        YGNodeRef nodes[2] = {t[0].commit(path), t[1].commit(path)};
        const int kind = r.range(0, 9);
        if (kind == 0 && YGNodeGetChildCount(nodes[0]) != 0) {
          for (YGNodeRef n : nodes) {
            YGNodeRemoveChild(n, YGNodeGetChild(n, 0));
          }
        } else if (kind <= 2 && !YGNodeHasMeasureFunc(nodes[0])) {
          insert(nodes);
        } else {
          const Change change = randomAppStyle(r, path.empty());
          change(nodes[0]);
          change(nodes[1]);
        }
      }
      if (r.chance(15)) {
        width = static_cast<float>(r.range(100, 500));
      }
      served += layoutBoth(t, width, 480.0f) ? 1 : 0;
      if (HasFailure()) {
        return;
      }
    }
  }
  EXPECT_GT(served, 3000);
}
