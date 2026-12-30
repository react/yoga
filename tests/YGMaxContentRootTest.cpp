/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>

// These tests lay out a root with an owner size, which gentest cannot pass to
// YGNodeCalculateLayout. With no owner size, `max-content` on a root sizes it
// as `auto` does, which YGMaxContentTest.html covers. Each test gives the
// fixture it corresponds to.

// <div style="flex-direction: row; width: max-content;">
//   <div style="width: 50px; height: 50px;"></div>
//   <div style="width: 100px; height: 50px;"></div>
//   <div style="width: 25px; height: 50px;"></div>
// </div>
TEST(MaxContentRoot, width_max_content_with_definite_owner_size) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidthMaxContent(root);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 50);
  YGNodeStyleSetHeight(root_child0, 50);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child1, 100);
  YGNodeStyleSetHeight(root_child1, 50);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child2 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child2, 25);
  YGNodeStyleSetHeight(root_child2, 50);
  YGNodeInsertChild(root, root_child2, 2);

  YGNodeCalculateLayout(root, 500, 500, YGDirectionLTR);

  // The max-content axis takes its content's size, and the auto axis still
  // fills the owner
  ASSERT_FLOAT_EQ(175, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(150, YGNodeLayoutGetLeft(root_child2));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// <div style="height: max-content;">
//   <div style="width: 50px; height: 50px;"></div>
//   <div style="width: 50px; height: 100px;"></div>
//   <div style="width: 50px; height: 25px;"></div>
// </div>
TEST(MaxContentRoot, height_max_content_with_definite_owner_size) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeightMaxContent(root);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 50);
  YGNodeStyleSetHeight(root_child0, 50);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child1, 50);
  YGNodeStyleSetHeight(root_child1, 100);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeRef root_child2 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child2, 50);
  YGNodeStyleSetHeight(root_child2, 25);
  YGNodeInsertChild(root, root_child2, 2);

  YGNodeCalculateLayout(root, 500, 500, YGDirectionLTR);

  ASSERT_FLOAT_EQ(500, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(175, YGNodeLayoutGetHeight(root));

  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetTop(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetTop(root_child1));
  ASSERT_FLOAT_EQ(150, YGNodeLayoutGetTop(root_child2));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// The content wraps within the maximum width, and the height is the wrapped
// content's.
//
// <div style="flex-direction: row; flex-wrap: wrap; width: max-content;
//             height: max-content; max-width: 100px;">
//   <div style="width: 80px; height: 10px;"></div>
//   <div style="width: 80px; height: 10px;"></div>
// </div>
TEST(MaxContentRoot, both_axes_max_content_wrap_within_max_width) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetFlexWrap(root, YGWrapWrap);
  YGNodeStyleSetWidthMaxContent(root);
  YGNodeStyleSetHeightMaxContent(root);
  YGNodeStyleSetMaxWidth(root, 100);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 80);
  YGNodeStyleSetHeight(root_child0, 10);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child1, 80);
  YGNodeStyleSetHeight(root_child1, 10);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeCalculateLayout(root, 500, 500, YGDirectionLTR);

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(20, YGNodeLayoutGetHeight(root));
  ASSERT_FLOAT_EQ(0, YGNodeLayoutGetLeft(root_child1));
  ASSERT_FLOAT_EQ(10, YGNodeLayoutGetTop(root_child1));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// The item grows to the minimum width, and its aspect ratio gives the height.
//
// <div style="flex-direction: row; width: max-content; height: max-content;
//             min-width: 200px;">
//   <div style="width: 50px; flex-grow: 1; aspect-ratio: 4;"></div>
// </div>
TEST(MaxContentRoot, both_axes_max_content_height_follows_min_width) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetWidthMaxContent(root);
  YGNodeStyleSetHeightMaxContent(root);
  YGNodeStyleSetMinWidth(root, 200);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 50);
  YGNodeStyleSetFlexGrow(root_child0, 1);
  YGNodeStyleSetAspectRatio(root_child0, 4);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeCalculateLayout(root, 500, 500, YGDirectionLTR);

  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root));
  ASSERT_FLOAT_EQ(200, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root_child0));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// A percentage contributes nothing to the max-content width, then resolves
// against it (css-sizing-3 §5.2.1). The default errata leave the percentages in
// a root sized by its content unresolved, as they do for `width: auto` with no
// owner width.
//
// <div style="width: max-content;">
//   <div style="width: 100px; height: 10px;"></div>
//   <div style="width: 50%; height: 10px;"></div>
// </div>
TEST(MaxContentRoot, width_max_content_resolves_percent_child) {
  YGConfigRef config = YGConfigNew();
  YGConfigSetErrata(config, YGErrataNone);

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidthMaxContent(root);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 100);
  YGNodeStyleSetHeight(root_child0, 10);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeRef root_child1 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidthPercent(root_child1, 50);
  YGNodeStyleSetHeight(root_child1, 10);
  YGNodeInsertChild(root, root_child1, 1);

  YGNodeCalculateLayout(root, 500, 500, YGDirectionLTR);

  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root_child0));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetWidth(root_child1));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// The root fills the owner's height, which its aspect ratio transfers to its
// max-content width. The fixture below is the root's style; in a browser its
// auto height does not fill its parent, so the browser layout it matches is
// that of an absolutely positioned box whose insets give it its height
// (max_content_width_with_aspect_ratio_absolute_height_from_insets).
//
// <div style="width: max-content; aspect-ratio: 2;">
//   <div style="width: 100px; height: 10px;"></div>
// </div>
TEST(MaxContentRoot, width_max_content_takes_aspect_ratio_of_owner_height) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidthMaxContent(root);
  YGNodeStyleSetAspectRatio(root, 2);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 100);
  YGNodeStyleSetHeight(root_child0, 10);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeCalculateLayout(root, 500, 300, YGDirectionLTR);

  ASSERT_FLOAT_EQ(600, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(300, YGNodeLayoutGetHeight(root));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// Margins resolve against the owner's width on both axes, and the aspect ratio
// transfers the max-content width, without them, to the height.
//
// <div style="width: max-content; aspect-ratio: 2; margin: 10%;">
//   <div style="width: 100px; height: 10px;"></div>
// </div>
TEST(MaxContentRoot, width_max_content_with_aspect_ratio_and_margins) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidthMaxContent(root);
  YGNodeStyleSetAspectRatio(root, 2);
  YGNodeStyleSetMarginPercent(root, YGEdgeAll, 10);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 100);
  YGNodeStyleSetHeight(root_child0, 10);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeCalculateLayout(root, 500, YGUndefined, YGDirectionLTR);

  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetHeight(root));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}

// <div style="height: max-content; margin: 10%;">
//   <div style="width: 50px; height: 100px;"></div>
// </div>
TEST(MaxContentRoot, height_max_content_with_margins) {
  YGConfigRef config = YGConfigNew();

  YGNodeRef root = YGNodeNewWithConfig(config);
  YGNodeStyleSetHeightMaxContent(root);
  YGNodeStyleSetMarginPercent(root, YGEdgeAll, 10);

  YGNodeRef root_child0 = YGNodeNewWithConfig(config);
  YGNodeStyleSetWidth(root_child0, 50);
  YGNodeStyleSetHeight(root_child0, 100);
  YGNodeInsertChild(root, root_child0, 0);

  YGNodeCalculateLayout(root, 500, 300, YGDirectionLTR);

  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetLeft(root));
  ASSERT_FLOAT_EQ(50, YGNodeLayoutGetTop(root));
  ASSERT_FLOAT_EQ(400, YGNodeLayoutGetWidth(root));
  ASSERT_FLOAT_EQ(100, YGNodeLayoutGetHeight(root));

  YGNodeFreeRecursive(root);
  YGConfigFree(config);
}
