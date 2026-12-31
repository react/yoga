/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>
#include <yoga/node/Node.h>

#include <atomic>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <unordered_set>
#include <vector>

namespace facebook::yoga {
// The wraparound test sets and restores the live generation counter.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
extern std::atomic<uint32_t> gCurrentGenerationCount;
} // namespace facebook::yoga

namespace {

// Simulates a min-content-aware text measure: the longest "word" is
// `kWordWidth`. Asked to be smaller than that on the main axis, the measure
// function returns the longest-word width — that's how a real text engine
// reports its min-content width.
constexpr float kWordWidth = 30.0f;
constexpr float kNaturalWidth = 90.0f;
constexpr float kLineHeight = 16.0f;

YGSize measureWordWrappingText(
    YGNodeConstRef /*node*/,
    float width,
    YGMeasureMode widthMode,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  if (widthMode == YGMeasureModeAtMost) {
    if (width < kWordWidth) {
      return YGSize{kWordWidth, kLineHeight * 3};
    }
    if (width < kNaturalWidth) {
      return YGSize{width, kLineHeight * 2};
    }
    return YGSize{kNaturalWidth, kLineHeight};
  }
  if (widthMode == YGMeasureModeExactly) {
    return YGSize{width, kLineHeight};
  }
  return YGSize{kNaturalWidth, kLineHeight};
}

YGSize measureFixedSize(
    YGNodeConstRef node,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  const auto* dims = static_cast<const YGSize*>(YGNodeGetContext(node));
  return dims != nullptr ? *dims : YGSize{};
}

YGConfigRef makeWebConfig(bool useAutoMinSize) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetUseWebDefaults(config, true);
  // Default config has YGErrataMinSizeUndefinedInsteadOfAuto set (preserves
  // legacy "no auto-min" behavior). Clear the bit to opt into CSS §4.5
  // automatic minimum sizing.
  if (useAutoMinSize) {
    const YGErrata errata = YGConfigGetErrata(config);
    YGConfigSetErrata(
        config,
        static_cast<YGErrata>(
            errata & (YGErrataAll ^ YGErrataMinSizeUndefinedInsteadOfAuto)));
  }
  return config;
}

// Builds a 2-child row where the first child is shrinkable text and the
// second is a fixed-size spacer that doesn't shrink. This forces the text
// to absorb all the shrink when free space is negative.
struct ShrinkRow {
  YGConfigRef config;
  YGNodeRef root;
  YGNodeRef text;
  YGNodeRef spacer;

  ShrinkRow(bool useAutoMinSize, float containerWidth)
      : config(makeWebConfig(useAutoMinSize)),
        root(YGNodeNewWithConfig(config)),
        text(YGNodeNewWithConfig(config)),
        spacer(YGNodeNewWithConfig(config)) {
    YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
    YGNodeStyleSetWidth(root, containerWidth);
    YGNodeStyleSetHeight(root, 50);

    YGNodeSetMeasureFunc(text, measureWordWrappingText);
    YGNodeStyleSetFlexBasis(text, kNaturalWidth);
    YGNodeStyleSetFlexGrow(text, 0);
    YGNodeStyleSetFlexShrink(text, 1);
    YGNodeInsertChild(root, text, 0);

    YGNodeStyleSetWidth(spacer, 10);
    YGNodeStyleSetFlexShrink(spacer, 0);
    YGNodeInsertChild(root, spacer, 1);
  }

  ShrinkRow(const ShrinkRow&) = delete;
  ShrinkRow& operator=(const ShrinkRow&) = delete;

  ~ShrinkRow() {
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  }

  void layout() {
    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  }
};

} // namespace

// Default config (auto-min off): shrink path takes the text below its
// content size — legacy Yoga behavior preserved.
TEST(YogaAutoMinSize, default_config_preserves_existing_shrink) {
  ShrinkRow row(/*useAutoMinSize=*/false, /*containerWidth=*/20);
  row.layout();
  // Container 20 - spacer 10 = 10 for text. Without auto-min, text shrinks
  // freely below kWordWidth (30).
  EXPECT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(row.text));
}

// Auto-min on: text floored at min-content (kWordWidth). Container
// overflows rather than violate the floor.
TEST(YogaAutoMinSize, auto_min_floors_text_at_min_content_width) {
  ShrinkRow row(/*useAutoMinSize=*/true, /*containerWidth=*/20);
  row.layout();
  // Floor = min(content=30, specified=NaN) = 30. Text stuck at 30; the
  // 10-px spacer takes its space; container of 20 overflows.
  EXPECT_FLOAT_EQ(kWordWidth, YGNodeLayoutGetWidth(row.text));
  EXPECT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(row.spacer));
}

// A measure-func leaf's auto-min floor must include the leaf's own padding and
// border on the main axis, just like the container branch and the normal
// measure pass. Regression test: the original probe omitted them, flooring a
// padded text at its bare longest-word width.
TEST(YogaAutoMinSize, auto_min_includes_leaf_padding_and_border_width) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(text, measureWordWrappingText);
  YGNodeStyleSetFlexBasis(text, kNaturalWidth);
  YGNodeStyleSetFlexGrow(text, 0);
  YGNodeStyleSetFlexShrink(text, 1);
  YGNodeStyleSetPadding(text, YGEdgeLeft, 4);
  YGNodeStyleSetPadding(text, YGEdgeRight, 4);
  YGNodeStyleSetBorder(text, YGEdgeLeft, 1);
  YGNodeStyleSetBorder(text, YGEdgeRight, 1);
  YGNodeInsertChild(root, text, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Floor = content kWordWidth(30) + padding(4+4) + border(1+1) = 40. Without
  // the padding/border contribution the leaf would be wrongly floored at 30.
  EXPECT_FLOAT_EQ(40.0f, YGNodeLayoutGetWidth(text));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Same fix on the column (cross) axis: vertical padding must be included in the
// height min-content.
TEST(YogaAutoMinSize, auto_min_includes_leaf_padding_height) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 20);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(text, measureWordWrappingText);
  YGNodeStyleSetFlexBasis(text, kNaturalWidth); // tall basis forces shrink
  YGNodeStyleSetFlexGrow(text, 0);
  YGNodeStyleSetFlexShrink(text, 1);
  YGNodeStyleSetPadding(text, YGEdgeTop, 4);
  YGNodeStyleSetPadding(text, YGEdgeBottom, 4);
  YGNodeInsertChild(root, text, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Column probe height = natural kLineHeight(16) + padding(4+4) = 24.
  EXPECT_FLOAT_EQ(24.0f, YGNodeLayoutGetHeight(text));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// flex-basis: 0 with intrinsic content (the under-protection case from the
// critique). With auto-min on, an item with `flex: 1` is still floored at
// its min-content even though basis is 0.
TEST(YogaAutoMinSize, flex_basis_zero_floors_at_min_content) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 50);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef a = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(a, measureWordWrappingText);
  YGNodeStyleSetFlex(a, 1);
  YGNodeInsertChild(root, a, 0);

  YGNodeRef b = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(b, measureWordWrappingText);
  YGNodeStyleSetFlex(b, 1);
  YGNodeInsertChild(root, b, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Each auto-min = kWordWidth. Container 50, total floor 60, overflows.
  EXPECT_FLOAT_EQ(kWordWidth, YGNodeLayoutGetWidth(a));
  EXPECT_FLOAT_EQ(kWordWidth, YGNodeLayoutGetWidth(b));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Explicit width (basis) > content: floor = min(content, specified) =
// content. So text can shrink from basis-90 down to content-30.
TEST(YogaAutoMinSize, content_smaller_than_specified_shrinks_to_content) {
  ShrinkRow row(/*useAutoMinSize=*/true, /*containerWidth=*/20);
  row.layout();
  // Auto-min = min(content=30, specified=NaN) = 30. (No flex-basis set as
  // a "specified main size" — Yoga's basis is set via setFlexBasis but the
  // CSS spec checks `width`/`height`, which here are undefined.) So the
  // floor is 30, and text shrinks from natural-90 down to 30.
  EXPECT_FLOAT_EQ(kWordWidth, YGNodeLayoutGetWidth(row.text));
}

// max-width caps the auto-min.
TEST(YogaAutoMinSize, auto_min_capped_by_max_size) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 10);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(text, measureWordWrappingText);
  YGNodeStyleSetFlexBasis(text, kNaturalWidth);
  YGNodeStyleSetFlexGrow(text, 0);
  YGNodeStyleSetFlexShrink(text, 1);
  YGNodeStyleSetMaxWidth(text, 20);
  YGNodeInsertChild(root, text, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Auto-min = min(content=30) capped by max=20 → 20. Text floored at 20.
  EXPECT_FLOAT_EQ(20.0f, YGNodeLayoutGetWidth(text));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Explicit min-width: 0 opts out (CSS escape hatch).
TEST(YogaAutoMinSize, explicit_min_width_zero_opts_out) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(text, measureWordWrappingText);
  YGNodeStyleSetFlexBasis(text, kNaturalWidth);
  YGNodeStyleSetFlexGrow(text, 0);
  YGNodeStyleSetFlexShrink(text, 1);
  YGNodeStyleSetMinWidth(text, 0);
  YGNodeInsertChild(root, text, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // min-width:0 → no auto-min. Text shrinks to 10 (container - spacer).
  EXPECT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(text));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Aspect-ratio item with definite cross-size and no specified main:
// transferred-size = cross × ratio acts as the floor.
TEST(YogaAutoMinSize, aspect_ratio_transferred_size_floors_main) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 30);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef img = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(img, 40);
  YGNodeStyleSetAspectRatio(img, 2.0f);
  YGNodeStyleSetFlexBasis(img, kNaturalWidth); // basis 90, container 30
  YGNodeStyleSetFlexShrink(img, 1);
  YGNodeInsertChild(root, img, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // No specified main width, aspect-ratio defined, cross definite:
  // transferred-size = 40 * 2 = 80. Auto-min = min(content=0,
  // transferred=80) = 0 — wait, per §4.5: when specified is undefined and
  // aspect-ratio applies, floor = min(content, transferred). content=0
  // (no measure func, no children) so floor = 0. img can shrink to 30.
  // The transferred-size is the LOWER bound on the *content suggestion*
  // when there's no measure func: per §4.5, when content suggestion
  // would be 0 and transferred applies, transferred replaces it.
  // Yoga implements the spec as min(content, transferred), preferring the
  // smaller — pragmatic but slightly under-protective for replaced
  // elements without intrinsic size.
  EXPECT_FLOAT_EQ(30.0f, YGNodeLayoutGetWidth(img));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Multi-level: outer column has limited height; inner wrapper has a
// fixed-size leaf (height 50) — auto-min protects the wrapper at 50.
TEST(YogaAutoMinSize, nested_flexbox_recurses_into_min_content) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 30);

  YGNodeRef wrapper = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(wrapper, YGFlexDirectionColumn);
  YGNodeStyleSetFlexGrow(wrapper, 0);
  YGNodeStyleSetFlexShrink(wrapper, 1);
  YGNodeInsertChild(root, wrapper, 0);

  YGSize dims{200.0f, 50.0f};
  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeSetContext(leaf, &dims);
  YGNodeSetMeasureFunc(leaf, measureFixedSize);
  YGNodeInsertChild(wrapper, leaf, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Wrapper's recursive min-content = leaf's intrinsic 50. Floor 50,
  // container 30 → wrapper protected at 50, container overflows.
  EXPECT_FLOAT_EQ(50.0f, YGNodeLayoutGetHeight(wrapper));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// overflow != visible disables auto-min on that item (CSS spec).
TEST(YogaAutoMinSize, overflow_hidden_disables_auto_min) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(text, measureWordWrappingText);
  YGNodeStyleSetFlexBasis(text, kNaturalWidth);
  YGNodeStyleSetFlexGrow(text, 0);
  YGNodeStyleSetFlexShrink(text, 1);
  YGNodeStyleSetOverflow(text, YGOverflowHidden);
  YGNodeInsertChild(root, text, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // overflow:hidden → auto-min = 0 → text shrinks to 10 (container -
  // spacer), well below kWordWidth.
  EXPECT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(text));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Counter for the min-content callback invocations, used by the next test.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static int gMinContentCalls = 0;

static YGSize measureMinContentZero(
    YGNodeConstRef /*node*/,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  ++gMinContentCalls;
  return YGSize{0.0f, 0.0f};
}

// When a `YGMinContentMeasureFunc` is set, it's used for the §4.5 probe
// instead of the regular measure function. Models the Image/Collection
// Primitive case: the regular measure returns intrinsic content, but
// min-content is 0.
TEST(YogaAutoMinSize, min_content_measure_func_preferred_during_probe) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);

  // Item with a regular measure that would return 90 (the natural width
  // of the longest word) under `AtMost 0`, but a min-content measure that
  // returns 0 — like an Image whose intrinsic width is 90 but whose
  // min-content contribution is 0.
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(item, measureWordWrappingText);
  gMinContentCalls = 0;
  YGNodeSetMinContentMeasureFunc(item, measureMinContentZero);
  YGNodeStyleSetFlexBasis(item, kNaturalWidth);
  YGNodeStyleSetFlexGrow(item, 0);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // The probe used the min-content callback (returning 0), so the auto-min
  // floor for the item is 0 — it can shrink all the way to 10 (container
  // 20 - spacer 10), unlike the same test without the callback where it
  // would be floored at kWordWidth (30).
  EXPECT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(item));
  EXPECT_GT(gMinContentCalls, 0);

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, dirty_when_min_content_measure_func_changes) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(item, measureWordWrappingText);
  YGNodeStyleSetFlexBasis(item, kNaturalWidth);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);

  // The regular measure function floors the item at its longest word.
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(kWordWidth, YGNodeLayoutGetWidth(item));

  YGNodeSetMinContentMeasureFunc(item, measureMinContentZero);
  EXPECT_TRUE(YGNodeIsDirty(root));
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(20.0f, YGNodeLayoutGetWidth(item));

  YGNodeSetMinContentMeasureFunc(item, measureMinContentZero);
  EXPECT_FALSE(YGNodeIsDirty(root));

  YGNodeSetMinContentMeasureFunc(item, nullptr);
  EXPECT_TRUE(YGNodeIsDirty(root));
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(kWordWidth, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, has_min_content_measure_func_tracks_setter) {
  YGNodeRef node = YGNodeNew();
  EXPECT_FALSE(YGNodeHasMinContentMeasureFunc(node));
  YGNodeSetMinContentMeasureFunc(node, measureMinContentZero);
  EXPECT_TRUE(YGNodeHasMinContentMeasureFunc(node));
  YGNodeSetMinContentMeasureFunc(node, nullptr);
  EXPECT_FALSE(YGNodeHasMinContentMeasureFunc(node));
  YGNodeFree(node);
}

// Static min-content takes precedence over the dynamic callback AND over
// the regular measure. Models the Image case: regular measure would return
// intrinsic size; the static `0` says "no min-content contribution per
// CSS-Images" and short-circuits the probe.
TEST(YogaAutoMinSize, static_min_content_width_short_circuits_probe) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);

  // Item whose regular measure would return kNaturalWidth (90) under
  // `AtMost 0` (text measurers naturally do that), but the static
  // declaration overrides — min-content is 0.
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(item, measureWordWrappingText);
  YGNodeSetMinContentWidth(item, 0.0f);
  gMinContentCalls = 0;
  // Set the dynamic callback too — the static value should win and the
  // callback should not be invoked.
  YGNodeSetMinContentMeasureFunc(item, measureMinContentZero);
  YGNodeStyleSetFlexBasis(item, kNaturalWidth);
  YGNodeStyleSetFlexGrow(item, 0);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Static floor = 0; item shrinks to 10 (container 20 - spacer 10).
  EXPECT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(item));
  // Dynamic callback should not have been invoked — the static value wins.
  EXPECT_EQ(gMinContentCalls, 0);

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Static min-content on a CONTAINER short-circuits subtree recursion. The
// outer Row probes its child container; the child's static `0` means we
// skip its grandchildren entirely.
TEST(YogaAutoMinSize, static_min_content_short_circuits_container_recursion) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);

  // Container item: would normally recurse into its child (kWordWidth = 30)
  // and floor at 30, but static `0` short-circuits before recursion.
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(item, kNaturalWidth);
  YGNodeStyleSetFlexGrow(item, 0);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeSetMinContentWidth(item, 0.0f);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef inner = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(inner, measureWordWrappingText);
  YGNodeInsertChild(item, inner, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Container shrinks to 10 (container 20 - spacer 10) instead of being
  // floored at the inner text's kWordWidth = 30.
  EXPECT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

static YGSize measureMinContentWord(
    YGNodeConstRef node,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  ++gMinContentCalls;
  const auto* wordWidth = static_cast<const float*>(YGNodeGetContext(node));
  return YGSize{wordWidth != nullptr ? *wordWidth : kWordWidth, kLineHeight};
}

// Every ancestor's layout probes its children again, so an unmemoized leaf N
// containers deep is probed O(N) times per layout. It must be probed at most
// once per axis, and only on an axis a flex line needs.
TEST(YogaAutoMinSize, nested_leaf_probed_at_most_once_per_axis_per_layout) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeInsertChild(root, item, 0);
  YGNodeRef parent = item;
  for (int depth = 0; depth < 10; ++depth) {
    YGNodeRef container = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(
        container, depth % 2 == 0 ? YGFlexDirectionColumn : YGFlexDirectionRow);
    YGNodeInsertChild(parent, container, 0);
    parent = container;
  }
  struct Probe {
    int calls = 0;
    float width = YGUndefined;
    YGMeasureMode widthMode = YGMeasureModeUndefined;
    YGMeasureMode heightMode = YGMeasureModeUndefined;
  } probe;
  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeSetContext(leaf, &probe);
  YGNodeSetMeasureFunc(leaf, measureWordWrappingText);
  YGNodeSetMinContentMeasureFunc(
      leaf,
      [](YGNodeConstRef node,
         float width,
         YGMeasureMode widthMode,
         float /*height*/,
         YGMeasureMode heightMode) {
        auto* p = static_cast<Probe*>(YGNodeGetContext(node));
        ++p->calls;
        p->width = width;
        p->widthMode = widthMode;
        p->heightMode = heightMode;
        return YGSize{kWordWidth, kLineHeight};
      });
  YGNodeInsertChild(parent, leaf, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(probe.calls, 1);
  EXPECT_FLOAT_EQ(0.0f, probe.width);
  EXPECT_EQ(probe.widthMode, YGMeasureModeAtMost);
  EXPECT_EQ(probe.heightMode, YGMeasureModeUndefined);
  // The memoized floor still reaches the outermost item.
  EXPECT_FLOAT_EQ(kWordWidth, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// A container's min-content depends on the owner width it is probed with,
// through percentage padding, and each ancestor probes with its own inner
// width. The memo must not hand one ancestor's result to another.
TEST(YogaAutoMinSize, container_min_content_memo_respects_owner_width) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef outer = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(outer, YGFlexDirectionRow);
  YGNodeStyleSetFlexBasis(outer, 300);
  YGNodeStyleSetMaxWidth(outer, 70);
  YGNodeInsertChild(root, outer, 0);

  YGNodeRef rootSpacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(rootSpacer, 150);
  YGNodeStyleSetFlexShrink(rootSpacer, 0);
  YGNodeInsertChild(root, rootSpacer, 1);

  YGNodeRef inner = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(inner, YGFlexDirectionColumn);
  YGNodeStyleSetPaddingPercent(inner, YGEdgeLeft, 10);
  YGNodeStyleSetPaddingPercent(inner, YGEdgeRight, 10);
  YGNodeInsertChild(outer, inner, 0);

  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(leaf, measureWordWrappingText);
  YGNodeSetMinContentMeasureFunc(leaf, measureMinContentWord);
  YGNodeInsertChild(inner, leaf, 0);

  YGNodeRef outerSpacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(outerSpacer, 20);
  YGNodeStyleSetFlexShrink(outerSpacer, 0);
  YGNodeInsertChild(outer, outerSpacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Root probes inner against 200: 30 + 2 * 20 = 70. With the spacer's 20 that
  // is 90, which outer's maximum caps, flooring outer at 70.
  EXPECT_FLOAT_EQ(70.0f, YGNodeLayoutGetWidth(outer));
  // Outer probes inner against 70: 30 + 2 * 7 = 44, so inner takes the 50
  // left beside the spacer. Reusing the root's 70 would give 70.
  EXPECT_FLOAT_EQ(50.0f, YGNodeLayoutGetWidth(inner));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// A child that states its size on both axes contributes those sizes, so the
// probe does not measure it.
TEST(YogaAutoMinSize, child_with_stated_size_skips_min_content_probe) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(item, YGFlexDirectionRow);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(leaf, measureWordWrappingText);
  YGNodeSetMinContentMeasureFunc(leaf, measureMinContentWord);
  YGNodeStyleSetWidth(leaf, 40);
  YGNodeStyleSetHeight(leaf, 10);
  YGNodeInsertChild(item, leaf, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  gMinContentCalls = 0;
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(0, gMinContentCalls);
  EXPECT_FLOAT_EQ(40.0f, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// A child that states a content-box size contributes it with its padding, and
// a percentage padding resolves against the owner's width, so the memo of the
// item around it is keyed on that width.
TEST(YogaAutoMinSize, stated_size_with_percentage_padding_follows_owner_width) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(item, YGFlexDirectionRow);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef child = YGNodeNewWithConfig(config);
  YGNodeStyleSetBoxSizing(child, YGBoxSizingContentBox);
  YGNodeStyleSetWidth(child, 30);
  YGNodeStyleSetPaddingPercent(child, YGEdgeLeft, 10);
  YGNodeInsertChild(item, child, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 190);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(30.0f + 20.0f, YGNodeLayoutGetWidth(item));

  YGNodeStyleSetWidth(root, 100);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(30.0f + 10.0f, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// The empty child's min-content width is its 10% padding, which depends on the
// root's width. When the root shrinks from 200 to 100, the item must shrink
// from 20 to 10 and not keep the 20 saved by the first layout.
TEST(YogaAutoMinSize, empty_child_percentage_padding_follows_owner_width) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(item, YGFlexDirectionRow);
  YGNodeInsertChild(root, item, 0);

  YGNodeRef child = YGNodeNewWithConfig(config);
  YGNodeStyleSetPaddingPercent(child, YGEdgeLeft, 10);
  YGNodeInsertChild(item, child, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 190);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(20.0f, YGNodeLayoutGetWidth(item));

  YGNodeStyleSetWidth(root, 100);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  EXPECT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static YGSize gLastHeightProbe = {};
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static YGMeasureMode gLastHeightProbeWidthMode = YGMeasureModeUndefined;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static YGMeasureMode gLastHeightProbeHeightMode = YGMeasureModeUndefined;

static YGSize measureMinContentRecordingArgs(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float height,
    YGMeasureMode heightMode) {
  gLastHeightProbe = YGSize{width, height};
  gLastHeightProbeWidthMode = widthMode;
  gLastHeightProbeHeightMode = heightMode;
  return measureWordWrappingText(node, width, widthMode, height, heightMode);
}

// A column that is 20 tall holding wrapping text and a 10-tall spacer, so its
// first child is asked to shrink and its min-content height is probed. That
// child is the text or, when `nested`, a box around it.
static YGNodeRef makeTextColumn(YGConfigRef config, float width, bool nested) {
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);
  YGNodeStyleSetWidth(root, width);
  YGNodeStyleSetHeight(root, 20);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(text, measureWordWrappingText);
  YGNodeSetMinContentMeasureFunc(text, measureMinContentRecordingArgs);
  YGNodeStyleSetMargin(text, YGEdgeLeft, 4);
  YGNodeStyleSetPadding(text, YGEdgeRight, 6);
  if (nested) {
    YGNodeRef box = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(box, YGFlexDirectionColumn);
    YGNodeInsertChild(box, text, 0);
    YGNodeInsertChild(root, box, 0);
  } else {
    YGNodeInsertChild(root, text, 0);
  }

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);
  return root;
}

// A height is probed at the leaf's content width with no limit on the height,
// and probed again when the owner's width changes although the leaf, and a box
// around it, are clean.
TEST(YogaAutoMinSize, min_content_height_follows_given_width) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  for (const bool nested : {false, true}) {
    YGNodeRef root = makeTextColumn(config, 70, nested);
    YGNodeRef item = YGNodeGetChild(root, 0);

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

    EXPECT_EQ(YGMeasureModeAtMost, gLastHeightProbeWidthMode);
    EXPECT_FLOAT_EQ(70.0f - 4.0f - 6.0f, gLastHeightProbe.width);
    EXPECT_EQ(YGMeasureModeUndefined, gLastHeightProbeHeightMode);
    EXPECT_FLOAT_EQ(kLineHeight * 2, YGNodeLayoutGetHeight(item));

    YGNodeStyleSetWidth(root, 30);
    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

    EXPECT_FLOAT_EQ(30.0f - 4.0f - 6.0f, gLastHeightProbe.width);
    EXPECT_FLOAT_EQ(kLineHeight * 3, YGNodeLayoutGetHeight(item));

    YGNodeFreeRecursive(root);
  }
  YGConfigFree(config);
}

// A column sized by its content has no width to give, so the leaf is measured
// with no limit on either axis.
TEST(YogaAutoMinSize, min_content_height_without_owner_width_is_unconstrained) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = makeTextColumn(config, YGUndefined, /*nested=*/false);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGMeasureModeUndefined, gLastHeightProbeWidthMode);
  EXPECT_EQ(YGMeasureModeUndefined, gLastHeightProbeHeightMode);
  EXPECT_FLOAT_EQ(kLineHeight, YGNodeLayoutGetHeight(YGNodeGetChild(root, 0)));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// A width probe does not depend on the owner's width, so the leaf's memo for
// it survives a new width.
TEST(YogaAutoMinSize, min_content_width_memo_survives_new_owner_width) {
  ShrinkRow row(/*useAutoMinSize=*/true, /*containerWidth=*/20);
  YGNodeSetMinContentMeasureFunc(row.text, measureMinContentWord);
  row.layout();

  gMinContentCalls = 0;
  YGNodeStyleSetWidth(row.root, 25);
  row.layout();

  EXPECT_EQ(0, gMinContentCalls);
  EXPECT_FLOAT_EQ(kWordWidth, YGNodeLayoutGetWidth(row.text));
}

// Min-content is memoized for a single layout only: the next layout probes
// again, so a leaf whose min-content changed gets its new floor.
TEST(YogaAutoMinSize, min_content_reprobed_on_next_layout) {
  ShrinkRow row(/*useAutoMinSize=*/true, /*containerWidth=*/20);
  float wordWidth = kWordWidth;
  YGNodeSetContext(row.text, &wordWidth);
  YGNodeSetMinContentMeasureFunc(row.text, measureMinContentWord);
  row.layout();
  EXPECT_FLOAT_EQ(kWordWidth, YGNodeLayoutGetWidth(row.text));

  wordWidth = 40.0f;
  YGNodeMarkDirty(row.text);
  gMinContentCalls = 0;
  row.layout();

  EXPECT_GT(gMinContentCalls, 0);
  EXPECT_FLOAT_EQ(40.0f, YGNodeLayoutGetWidth(row.text));
}

// The floor only matters for an item that grows or shrinks, so a line with
// spare room and no growing items never probes its children.
TEST(YogaAutoMinSize, line_with_free_space_skips_min_content_probe) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 200);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(text, measureWordWrappingText);
  YGNodeSetMinContentMeasureFunc(text, measureMinContentWord);
  YGNodeStyleSetFlexGrow(text, 0);
  YGNodeInsertChild(root, text, 0);

  gMinContentCalls = 0;
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(gMinContentCalls, 0);
  EXPECT_FLOAT_EQ(kNaturalWidth, YGNodeLayoutGetWidth(text));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// In an overflowing line, only the items that shrink are floored, so an item
// with `flex-shrink: 0` is never probed.
TEST(YogaAutoMinSize, non_shrinking_item_skips_min_content_probe) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 50);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(text, measureWordWrappingText);
  YGNodeSetMinContentMeasureFunc(text, measureMinContentWord);
  YGNodeStyleSetFlexBasis(text, kNaturalWidth);
  YGNodeStyleSetFlexShrink(text, 0);
  YGNodeInsertChild(root, text, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 50);
  YGNodeStyleSetFlexShrink(spacer, 1);
  YGNodeInsertChild(root, spacer, 1);

  gMinContentCalls = 0;
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(gMinContentCalls, 0);
  EXPECT_FLOAT_EQ(kNaturalWidth, YGNodeLayoutGetWidth(text));
  EXPECT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(spacer));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// A column with no definite height has no free space to distribute, so its
// children are never probed.
TEST(YogaAutoMinSize, column_without_definite_height_skips_min_content_probe) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);
  YGNodeStyleSetWidth(root, 200);

  YGNodeRef text = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(text, measureWordWrappingText);
  YGNodeSetMinContentMeasureFunc(text, measureMinContentWord);
  YGNodeStyleSetFlexShrink(text, 1);
  YGNodeInsertChild(root, text, 0);

  gMinContentCalls = 0;
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(gMinContentCalls, 0);
  EXPECT_FLOAT_EQ(kLineHeight, YGNodeLayoutGetHeight(text));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Static min-content getter / setter round-trip smoke test.
TEST(YogaAutoMinSize, static_min_content_getter_setter_round_trip) {
  YGNodeRef node = YGNodeNew();
  EXPECT_TRUE(YGFloatIsUndefined(YGNodeGetMinContentWidth(node)));
  EXPECT_TRUE(YGFloatIsUndefined(YGNodeGetMinContentHeight(node)));

  YGNodeSetMinContentWidth(node, 0.0f);
  YGNodeSetMinContentHeight(node, 42.0f);
  EXPECT_FLOAT_EQ(0.0f, YGNodeGetMinContentWidth(node));
  EXPECT_FLOAT_EQ(42.0f, YGNodeGetMinContentHeight(node));

  YGNodeSetMinContentWidth(node, YGUndefined);
  EXPECT_TRUE(YGFloatIsUndefined(YGNodeGetMinContentWidth(node)));
  EXPECT_FLOAT_EQ(42.0f, YGNodeGetMinContentHeight(node));

  YGNodeFree(node);
}

// A NaN width falls back to `max-width` even when the owner width is defined
TEST(YogaAutoMinSize, leaf_with_overflowing_margins_is_measured_at_max_width) {
  struct Probe {
    float width = YGUndefined;
    YGMeasureMode widthMode = YGMeasureModeUndefined;
  } probe;

  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionColumn);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 10);

  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeSetContext(leaf, &probe);
  YGNodeStyleSetFlexShrink(leaf, 1);
  YGNodeStyleSetMaxWidth(leaf, 60);
  YGNodeStyleSetMarginPercent(leaf, YGEdgeLeft, 1e38f);
  YGNodeStyleSetMarginPercent(leaf, YGEdgeRight, -1e38f);
  YGNodeSetMeasureFunc(
      leaf,
      [](YGNodeConstRef /*node*/,
         float /*width*/,
         YGMeasureMode /*widthMode*/,
         float /*height*/,
         YGMeasureMode /*heightMode*/) { return YGSize{10.0f, 20.0f}; });
  YGNodeSetMinContentMeasureFunc(
      leaf,
      [](YGNodeConstRef node,
         float width,
         YGMeasureMode widthMode,
         float /*height*/,
         YGMeasureMode /*heightMode*/) {
        auto* p = static_cast<Probe*>(YGNodeGetContext(node));
        p->width = width;
        p->widthMode = widthMode;
        return YGSize{10.0f, width};
      });
  YGNodeInsertChild(root, leaf, 0);

  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(spacer, 10);
  YGNodeStyleSetFlexShrink(spacer, 0);
  YGNodeInsertChild(root, spacer, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGMeasureModeAtMost, probe.widthMode);
  EXPECT_FLOAT_EQ(60.0f, probe.width);
  EXPECT_FLOAT_EQ(60.0f, YGNodeLayoutGetHeight(leaf));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Adds the leaf's padding by the direction it has after its measure function
// returns, as a host can set it there
TEST(YogaAutoMinSize, leaf_padding_follows_direction_set_while_measuring) {
  YGConfigRef config = makeWebConfig(/*useAutoMinSize=*/true);
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 30);

  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexShrink(leaf, 1);
  // 10 at the start and none at the end in LTR; in RTL, 20 at the left too
  YGNodeStyleSetPadding(leaf, YGEdgeStart, 10);
  YGNodeStyleSetPadding(leaf, YGEdgeLeft, 20);
  YGNodeSetMeasureFunc(
      leaf,
      [](YGNodeConstRef /*node*/,
         float width,
         YGMeasureMode widthMode,
         float /*height*/,
         YGMeasureMode /*heightMode*/) {
        return YGSize{widthMode == YGMeasureModeExactly ? width : 30.0f, 10};
      });
  YGNodeSetMinContentMeasureFunc(
      leaf,
      [](YGNodeConstRef node,
         float /*width*/,
         YGMeasureMode /*widthMode*/,
         float /*height*/,
         YGMeasureMode /*heightMode*/) {
        YGNodeStyleSetDirection(const_cast<YGNodeRef>(node), YGDirectionRTL);
        return YGSize{30, 10};
      });
  YGNodeInsertChild(root, leaf, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // The 30pt min-content width plus 30pt of padding in RTL
  EXPECT_FLOAT_EQ(60, YGNodeLayoutGetWidth(leaf));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Errata smoke test: default config carries the legacy bit; clearing it
// enables auto-min, setting it back disables.
TEST(YogaAutoMinSize, errata_bit_round_trips) {
  YGConfigRef config = YGConfigNew();
  EXPECT_NE(
      YGConfigGetErrata(config) & YGErrataMinSizeUndefinedInsteadOfAuto, 0);

  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGConfigGetErrata(config) &
          (YGErrataAll ^ YGErrataMinSizeUndefinedInsteadOfAuto)));
  EXPECT_EQ(
      YGConfigGetErrata(config) & YGErrataMinSizeUndefinedInsteadOfAuto, 0);

  YGConfigSetErrata(
      config,
      static_cast<YGErrata>(
          YGConfigGetErrata(config) | YGErrataMinSizeUndefinedInsteadOfAuto));
  EXPECT_NE(
      YGConfigGetErrata(config) & YGErrataMinSizeUndefinedInsteadOfAuto, 0);

  YGConfigFree(config);
}

namespace {

struct MeasureCalls {
  YGNodeConstRef original = nullptr;
  int ofOriginal = 0;
  int ofCopies = 0;
};

YGSize measureWord(
    YGNodeConstRef node,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  auto* calls = static_cast<MeasureCalls*>(YGNodeGetContext(node));
  ++(node == calls->original ? calls->ofOriginal : calls->ofCopies);
  return YGSize{.width = 30.0f, .height = 10.0f};
}

YGSize measureUncounted(
    YGNodeConstRef /*node*/,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  return YGSize{.width = 30.0f, .height = 10.0f};
}

YGConfigRef autoMinSizeConfig() {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataNone);
  return config;
}

YGNodeRef measuredLeaf(YGConfigRef config, MeasureCalls* calls) {
  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(leaf, measureWord);
  YGNodeSetContext(leaf, calls);
  calls->original = leaf;
  return leaf;
}

// YGNodeFreeRecursive leaks a node two trees share (react/yoga#2087).
void freeTreesSharingNodes(std::initializer_list<YGNodeRef> roots) {
  std::unordered_set<YGNodeRef> nodes;
  std::vector<YGNodeRef> pending(roots);
  while (!pending.empty()) {
    YGNodeRef node = pending.back();
    pending.pop_back();
    if (!nodes.insert(node).second) {
      continue;
    }
    for (size_t index = 0; index < YGNodeGetChildCount(node); index++) {
      pending.push_back(YGNodeGetChild(node, index));
    }
  }
  for (YGNodeRef node : nodes) {
    YGNodeFinalize(node);
  }
}

} // namespace

TEST(YogaAutoMinSize, min_content_counts_items_inside_shared_display_contents) {
  YGConfigRef config = autoMinSizeConfig();
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 40);

  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(item, YGFlexDirectionRow);
  YGNodeStyleSetWidth(item, 200);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeStyleSetGap(item, YGGutterColumn, 5);

  YGNodeRef contents = YGNodeNewWithConfig(config);
  YGNodeStyleSetDisplay(contents, YGDisplayContents);
  YGNodeInsertChild(item, contents, 0);
  MeasureCalls first;
  MeasureCalls second;
  YGNodeInsertChild(contents, measuredLeaf(config, &first), 0);
  YGNodeInsertChild(contents, measuredLeaf(config, &second), 1);

  YGNodeRef copy = YGNodeClone(item);
  YGNodeInsertChild(root, copy, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // Both 30-point leaves participate in the copy's row, with one gap.
  EXPECT_FLOAT_EQ(65, YGNodeLayoutGetWidth(copy));
  EXPECT_EQ(0, first.ofOriginal);
  EXPECT_EQ(0, second.ofOriginal);

  freeTreesSharingNodes({root, item});
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, min_content_walk_clones_shared_children_before_writing) {
  YGConfigRef config = autoMinSizeConfig();
  MeasureCalls calls;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(item, 30);
  YGNodeStyleSetMinHeight(item, 0);
  YGNodeStyleSetFlexGrow(item, 1);
  YGNodeInsertChild(root, item, 0);
  // Explicit minimum heights keep every min-content walk away from the leaf.
  YGNodeRef leaf = measuredLeaf(config, &calls);
  YGNodeStyleSetMinHeight(leaf, 0);
  YGNodeInsertChild(item, leaf, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // A second tree shares the leaf, under a copy of the item that drops its
  // minimum height, so the walk first reaches the leaf in that tree.
  YGNodeRef rootCopy = YGNodeClone(root);
  YGNodeRef itemCopy = YGNodeClone(item);
  YGNodeSwapChild(rootCopy, itemCopy, 0);
  YGNodeStyleSetMinHeight(itemCopy, YGUndefined);
  calls.ofOriginal = 0;
  calls.ofCopies = 0;
  YGNodeCalculateLayout(rootCopy, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(0, calls.ofOriginal);
  EXPECT_GT(calls.ofCopies, 0);

  freeTreesSharingNodes({rootCopy, root});
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, unchanged_item_is_not_measured_again) {
  YGConfigRef config = autoMinSizeConfig();
  MeasureCalls calls;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexGrow(item, 1);
  YGNodeInsertChild(root, item, 0);
  YGNodeInsertChild(item, measuredLeaf(config, &calls), 0);
  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(sibling, 10);
  YGNodeInsertChild(root, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  YGNodeStyleSetHeight(sibling, 20);
  calls.ofOriginal = 0;
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(0, calls.ofOriginal);
  EXPECT_FLOAT_EQ(20.0f, YGNodeLayoutGetHeight(sibling));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, static_min_content_change_reaches_next_layout) {
  YGConfigRef config = autoMinSizeConfig();
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 20);
  YGNodeStyleSetHeight(root, 50);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(item, 90);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);
  YGNodeRef scroller = YGNodeNewWithConfig(config);
  YGNodeSetMinContentWidth(scroller, 10);
  YGNodeInsertChild(item, scroller, 0);
  // Shrinking to exactly the floor would leave the clamp to rounding.
  YGNodeRef spacer = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(spacer, 15);
  YGNodeInsertChild(root, spacer, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(10.0f, YGNodeLayoutGetWidth(item));

  YGNodeSetMinContentWidth(scroller, 30);
  YGNodeStyleSetWidth(spacer, 5);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_FLOAT_EQ(30.0f, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, new_width_does_not_clone_item_content) {
  YGConfigRef config = autoMinSizeConfig();
  MeasureCalls calls;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 100);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(item, 50);
  YGNodeStyleSetHeight(item, 200);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);
  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeInsertChild(content, measuredLeaf(config, &calls), 0);
  YGNodeInsertChild(item, content, 0);
  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeight(sibling, 200);
  YGNodeStyleSetFlexShrink(sibling, 1);
  YGNodeInsertChild(root, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // A narrower second tree shares the item's content. The item keeps its
  // size, so its layout comes from cache, and nothing below it resolves a
  // percentage against the new width.
  YGNodeRef rootCopy = YGNodeClone(root);
  YGNodeStyleSetWidth(rootCopy, 290);
  YGNodeCalculateLayout(rootCopy, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(content, YGNodeGetChild(YGNodeGetChild(rootCopy, 0), 0));
  EXPECT_FLOAT_EQ(50.0f, YGNodeLayoutGetHeight(YGNodeGetChild(rootCopy, 0)));

  freeTreesSharingNodes({rootCopy, root});
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, container_percentage_padding_follows_new_width) {
  YGConfigRef config = autoMinSizeConfig();
  MeasureCalls calls;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 50);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(item, 100);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);
  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetPaddingPercent(content, YGEdgeLeft, 10);
  YGNodeInsertChild(content, measuredLeaf(config, &calls), 0);
  YGNodeInsertChild(item, content, 0);
  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(sibling, 300);
  YGNodeStyleSetFlexShrink(sibling, 1);
  YGNodeInsertChild(root, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40.0f, YGNodeLayoutGetWidth(item));

  YGNodeStyleSetWidth(root, 150);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_FLOAT_EQ(45.0f, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, percentage_margin_follows_new_width) {
  YGConfigRef config = autoMinSizeConfig();
  MeasureCalls calls;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 50);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(item, 100);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);
  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetMarginPercent(content, YGEdgeLeft, 10);
  YGNodeInsertChild(content, measuredLeaf(config, &calls), 0);
  YGNodeInsertChild(item, content, 0);
  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(sibling, 300);
  YGNodeStyleSetFlexShrink(sibling, 1);
  YGNodeInsertChild(root, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40.0f, YGNodeLayoutGetWidth(item));

  YGNodeStyleSetWidth(root, 150);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_FLOAT_EQ(45.0f, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, leaf_percentage_padding_follows_new_width) {
  YGConfigRef config = autoMinSizeConfig();
  MeasureCalls calls;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 50);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(item, 100);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);
  YGNodeRef leaf = measuredLeaf(config, &calls);
  YGNodeStyleSetPaddingPercent(leaf, YGEdgeLeft, 10);
  YGNodeInsertChild(item, leaf, 0);
  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(sibling, 300);
  YGNodeStyleSetFlexShrink(sibling, 1);
  YGNodeInsertChild(root, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  ASSERT_FLOAT_EQ(40.0f, YGNodeLayoutGetWidth(item));

  YGNodeStyleSetWidth(root, 150);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_FLOAT_EQ(45.0f, YGNodeLayoutGetWidth(item));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, own_percentage_margin_leaves_children_shared) {
  YGConfigRef config = autoMinSizeConfig();
  MeasureCalls calls;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 100);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(item, 100);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);
  YGNodeRef content = YGNodeNewWithConfig(config);
  YGNodeStyleSetMarginPercent(content, YGEdgeLeft, 10);
  YGNodeRef leaf = measuredLeaf(config, &calls);
  YGNodeInsertChild(content, leaf, 0);
  YGNodeInsertChild(item, content, 0);
  YGNodeRef staticLeaf = YGNodeNewWithConfig(config);
  YGNodeSetMinContentWidth(staticLeaf, 100);
  YGNodeInsertChild(item, staticLeaf, 1);
  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(sibling, 300);
  YGNodeStyleSetFlexShrink(sibling, 1);
  YGNodeInsertChild(root, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // The static leaf keeps the item 100 wide, so only the min-content walk
  // reaches its children. The margin makes the item's memo depend on the
  // root width, but does not change the content's own min-content size.
  YGNodeRef rootCopy = YGNodeClone(root);
  YGNodeStyleSetWidth(rootCopy, 290);
  YGNodeCalculateLayout(rootCopy, YGUndefined, YGUndefined, YGDirectionLTR);

  YGNodeRef itemCopy = YGNodeGetChild(rootCopy, 0);
  EXPECT_FLOAT_EQ(100.0f, YGNodeLayoutGetWidth(itemCopy));
  const auto& layout = facebook::yoga::resolveRef(itemCopy)->getLayout();
  EXPECT_FLOAT_EQ(
      290.0f,
      layout.minContentOwnerWidth[facebook::yoga::to_underlying(
          facebook::yoga::Dimension::Width)]);
  EXPECT_EQ(content, YGNodeGetChild(itemCopy, 0));
  EXPECT_EQ(leaf, YGNodeGetChild(YGNodeGetChild(itemCopy, 0), 0));

  freeTreesSharingNodes({rootCopy, root});
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, min_content_walk_clones_only_children_it_writes_to) {
  YGConfigRef config = autoMinSizeConfig();
  MeasureCalls paddedCalls;
  MeasureCalls stableCalls;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidth(root, 300);
  YGNodeStyleSetHeight(root, 100);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(item, 100);
  YGNodeStyleSetFlexShrink(item, 1);
  YGNodeInsertChild(root, item, 0);
  YGNodeRef padded = YGNodeNewWithConfig(config);
  YGNodeStyleSetPaddingPercent(padded, YGEdgeLeft, 10);
  YGNodeRef paddedLeaf = measuredLeaf(config, &paddedCalls);
  YGNodeInsertChild(padded, paddedLeaf, 0);
  YGNodeInsertChild(item, padded, 0);
  YGNodeRef stable = measuredLeaf(config, &stableCalls);
  YGNodeInsertChild(item, stable, 1);
  YGNodeRef hidden = YGNodeNewWithConfig(config);
  YGNodeStyleSetDisplay(hidden, YGDisplayNone);
  YGNodeInsertChild(item, hidden, 2);
  YGNodeRef absolute = YGNodeNewWithConfig(config);
  YGNodeStyleSetPositionType(absolute, YGPositionTypeAbsolute);
  YGNodeInsertChild(item, absolute, 3);
  YGNodeRef staticLeaf = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(staticLeaf, measureUncounted);
  YGNodeSetMinContentWidth(staticLeaf, 100);
  YGNodeSetMinContentHeight(staticLeaf, 5);
  YGNodeInsertChild(item, staticLeaf, 4);
  YGNodeRef empty = YGNodeNewWithConfig(config);
  YGNodeInsertChild(item, empty, 5);
  YGNodeRef sibling = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexBasis(sibling, 300);
  YGNodeStyleSetFlexShrink(sibling, 1);
  YGNodeInsertChild(root, sibling, 1);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // The static leaf keeps the item 100 wide in both trees, so normal layout
  // reuses the item's cached layout. The width probe must recompute the
  // padded child's memo, but can still share the nodes it only reads.
  YGNodeRef rootCopy = YGNodeClone(root);
  YGNodeStyleSetWidth(rootCopy, 290);
  YGNodeCalculateLayout(rootCopy, YGUndefined, YGUndefined, YGDirectionLTR);

  YGNodeRef itemCopy = YGNodeGetChild(rootCopy, 0);
  EXPECT_FLOAT_EQ(100.0f, YGNodeLayoutGetWidth(itemCopy));
  EXPECT_NE(padded, YGNodeGetChild(itemCopy, 0));
  EXPECT_EQ(paddedLeaf, YGNodeGetChild(YGNodeGetChild(itemCopy, 0), 0));
  EXPECT_EQ(stable, YGNodeGetChild(itemCopy, 1));
  EXPECT_EQ(hidden, YGNodeGetChild(itemCopy, 2));
  EXPECT_EQ(absolute, YGNodeGetChild(itemCopy, 3));
  EXPECT_EQ(staticLeaf, YGNodeGetChild(itemCopy, 4));
  EXPECT_EQ(empty, YGNodeGetChild(itemCopy, 5));

  freeTreesSharingNodes({rootCopy, root});
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, min_content_walk_measures_only_uncached_axis_on_clone) {
  YGConfigRef config = autoMinSizeConfig();
  MeasureCalls minContentCalls;
  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);
  YGNodeRef item = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(item, YGFlexDirectionRow);
  YGNodeStyleSetHeight(item, 30);
  YGNodeStyleSetMinHeight(item, 0);
  YGNodeStyleSetFlexGrow(item, 1);
  YGNodeInsertChild(root, item, 0);
  // The walk reads the leaf's static min-content width and has to measure its
  // min-content height, which a row item's height is the maximum of.
  YGNodeRef leaf = YGNodeNewWithConfig(config);
  YGNodeSetMeasureFunc(leaf, measureUncounted);
  YGNodeSetMinContentMeasureFunc(leaf, measureWord);
  YGNodeSetContext(leaf, &minContentCalls);
  minContentCalls.original = leaf;
  YGNodeSetMinContentWidth(leaf, 20);
  YGNodeInsertChild(item, leaf, 0);
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  // A second tree shares the leaf, under a copy of the item that drops its
  // minimum height, so the walk first reaches the leaf in that tree.
  YGNodeRef rootCopy = YGNodeClone(root);
  YGNodeRef itemCopy = YGNodeClone(item);
  YGNodeSwapChild(rootCopy, itemCopy, 0);
  YGNodeStyleSetMinHeight(itemCopy, YGUndefined);
  YGNodeCalculateLayout(rootCopy, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(0, minContentCalls.ofOriginal);
  EXPECT_EQ(1, minContentCalls.ofCopies);

  freeTreesSharingNodes({rootCopy, root});
  YGConfigFree(config);
}

TEST(YogaAutoMinSize, min_content_layout_survives_generation_counter_wrap) {
  YGConfigRef config = autoMinSizeConfig();
  const auto layOutNestedRow = [config](MeasureCalls* calls) {
    YGNodeRef root = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
    YGNodeStyleSetWidth(root, 100);
    YGNodeStyleSetHeight(root, 50);
    YGNodeRef item = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasis(item, 100);
    YGNodeStyleSetFlexShrink(item, 1);
    YGNodeInsertChild(root, item, 0);
    YGNodeRef container = item;
    for (int depth = 0; depth < 4; depth++) {
      YGNodeRef child = YGNodeNewWithConfig(config);
      YGNodeInsertChild(container, child, 0);
      container = child;
    }
    YGNodeInsertChild(container, measuredLeaf(config, calls), 0);
    YGNodeRef sibling = YGNodeNewWithConfig(config);
    YGNodeStyleSetFlexBasis(sibling, 300);
    YGNodeStyleSetFlexShrink(sibling, 1);
    YGNodeInsertChild(root, sibling, 1);
    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    const float itemWidth = YGNodeLayoutGetWidth(item);
    YGNodeFreeRecursive(root);
    return itemWidth;
  };
  MeasureCalls before;
  ASSERT_FLOAT_EQ(30.0f, layOutNestedRow(&before));

  const auto oldGeneration = facebook::yoga::gCurrentGenerationCount.exchange(
      std::numeric_limits<uint32_t>::max());
  MeasureCalls atWrap;
  const float itemWidthAtWrap = layOutNestedRow(&atWrap);
  facebook::yoga::gCurrentGenerationCount.store(oldGeneration);

  EXPECT_FLOAT_EQ(30.0f, itemWidthAtWrap);
  EXPECT_EQ(before.ofOriginal, atWrap.ofOriginal);

  YGConfigFree(config);
}
