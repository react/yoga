/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// The fast path keeps pointers to the nodes of the trees it laid out. These
// tests do what makes such a pointer dangle, or what it cached stale, without
// marking the root dirty. Each runs the same steps with and without the fast
// path and compares the layouts; run them with AddressSanitizer too.

#include <gtest/gtest.h>
#include <yoga/YGFastPath.h>
#include <yoga/Yoga.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using Log = std::vector<float>;

YGNodeRef add(YGNodeRef owner, float height = YGUndefined) {
  YGNodeRef node = YGNodeNew();
  YGNodeStyleSetHeight(node, height);
  if (owner != nullptr) {
    YGNodeInsertChild(owner, node, YGNodeGetChildCount(owner));
  }
  return node;
}

void record(YGNodeRef node, Log& log) {
  log.push_back(YGNodeLayoutGetLeft(node));
  log.push_back(YGNodeLayoutGetTop(node));
  log.push_back(YGNodeLayoutGetWidth(node));
  log.push_back(YGNodeLayoutGetHeight(node));
  for (size_t i = 0; i < YGNodeGetChildCount(node); ++i) {
    record(YGNodeGetChild(node, i), log);
  }
}

void layout(YGNodeRef root, float width, float height) {
  YGNodeCalculateLayout(root, width, height, YGDirectionLTR);
}

void onOtherThread(const std::function<void()>& f) {
  std::thread(f).join();
}

class YGFastPathLifetimeTest : public ::testing::Test {
 protected:
  void TearDown() override {
    YGFastPathSetEnabled(true); // the default
  }

  // `steps` records the layouts to compare.
  static void expectSameAsRegular(const std::function<void(Log&)>& steps) {
    Log fast;
    Log regular;
    YGFastPathReleaseCaches();
    YGFastPathSetEnabled(true);
    const uint64_t hits = YGFastPathHits();
    steps(fast);
    EXPECT_NE(YGFastPathHits(), hits); // it had something cached
    YGFastPathSetEnabled(false);
    steps(regular);
    ASSERT_EQ(fast.size(), regular.size());
    for (size_t i = 0; i < fast.size(); ++i) {
      if (!std::isnan(fast[i]) || !std::isnan(regular[i])) {
        EXPECT_EQ(fast[i], regular[i]) << "value " << i;
      }
    }
  }
};

YGSize measureWrapping(
    YGNodeConstRef /*node*/,
    float width,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  return {30.0f, width < 150.0f ? 20.0f : 10.0f};
}

} // namespace

TEST_F(YGFastPathLifetimeTest, root_mounted_edited_and_unmounted) {
  // Layouts of "parent" clear the dirty flags that would tell of the changes
  for (const bool freeNode : {false, true}) {
    for (const bool removeFirst : {false, true}) {
      expectSameAsRegular([&](Log& log) {
        YGNodeRef root = add(nullptr);
        YGNodeRef a = add(root);
        YGNodeRef x = add(a, 10);
        layout(root, 100, 100);
        YGNodeRef parent = add(nullptr);
        YGNodeInsertChild(parent, root, 0);
        if (freeNode) {
          YGNodeFree(x);
        } else {
          YGNodeStyleSetHeight(x, 30);
        }
        layout(parent, 100, 100);
        if (removeFirst) {
          YGNodeRemoveChild(parent, root);
        }
        YGNodeFree(parent);
        layout(root, 120, 200);
        record(root, log);
        layout(root, 120, YGUndefined);
        record(root, log);
        YGNodeFreeRecursive(root);
      });
    }
  }
}

TEST_F(YGFastPathLifetimeTest, tree_laid_out_by_another_thread) {
  for (const bool freeNode : {false, true}) {
    for (const bool fastThere : {false, true}) {
      expectSameAsRegular([&](Log& log) {
        const bool enabled = YGFastPathIsEnabled();
        YGNodeRef root = add(nullptr);
        YGNodeRef a = add(root);
        YGNodeRef x = add(a, 10);
        layout(root, 100, 100);
        onOtherThread([&] {
          YGFastPathSetEnabled(enabled && fastThere);
          if (freeNode) {
            YGNodeRemoveChild(a, x);
            YGNodeFree(x);
          } else {
            YGNodeStyleSetHeight(x, 30);
          }
          layout(root, 100, 100);
        });
        YGFastPathSetEnabled(enabled);
        layout(root, 120, 100);
        record(root, log);
        add(root, 3);
        layout(root, 100, 100);
        record(root, log);
        YGNodeFreeRecursive(root);
      });
    }
  }
}

TEST_F(YGFastPathLifetimeTest, removed_subtree_freed_by_another_thread) {
  // The first thread still has slots for the removed subtree, and a new node
  // may have the address of a freed one.
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef a = add(root);
    add(a, 10);
    YGNodeRef sibling = add(root, 5);
    layout(root, 100, 100);
    YGNodeRemoveChild(root, a);
    layout(root, 100, 100);
    onOtherThread([&] { YGNodeFreeRecursive(a); });
    for (int i = 0; i < 8; ++i) {
      add(add(root), static_cast<float>(i));
      YGNodeStyleSetHeight(sibling, static_cast<float>(6 + i));
      layout(root, 100, 100);
      record(root, log);
    }
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, swapped_child_is_finalized) {
  // YGNodeSwapChild does not mark the owner dirty
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef parent = add(root);
    YGNodeRef a = add(parent, 10);
    YGNodeRef sibling = add(root, 5);
    layout(root, 100, 100);
    YGNodeSwapChild(parent, add(nullptr, 20), 0);
    YGNodeFinalize(a);
    layout(root, 200, 100);
    record(root, log);
    for (int i = 0; i < 4; ++i) {
      YGNodeStyleSetHeight(sibling, static_cast<float>(6 + i));
      layout(root, 200, 100);
      record(root, log);
    }
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, swapped_in_child_waits_for_its_owner) {
  // The regular algorithm lays the new child out with its owner, which is
  // clean, however often the tree is laid out until then.
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef parent = add(root, 40);
    YGNodeRef a = add(parent, 10);
    YGNodeRef sibling = add(root, 5);
    layout(root, 100, 100);
    YGNodeSwapChild(parent, add(nullptr, 20), 0);
    for (int i = 0; i < 6; ++i) {
      YGNodeStyleSetHeight(sibling, static_cast<float>(6 + i));
      layout(root, 100, 100);
      record(root, log);
    }
    YGNodeStyleSetPadding(parent, YGEdgeTop, 1);
    layout(root, 100, 100);
    record(root, log);
    YGNodeFree(a);
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, finalized_tree_and_new_tree_at_its_addresses) {
  expectSameAsRegular([](Log& log) {
    for (int i = 0; i < 20; ++i) {
      YGNodeRef root = add(nullptr);
      YGNodeRef a = add(root);
      YGNodeRef x = add(a, static_cast<float>(10 + i));
      layout(root, 100, 100);
      record(root, log);
      // In the order a garbage collector may choose
      YGNodeFinalize(root);
      YGNodeFinalize(x);
      YGNodeFinalize(a);
    }
  });
}

TEST_F(YGFastPathLifetimeTest, children_taken_over_by_another_tree) {
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef parent = add(root);
    YGNodeRef a = add(parent, 10);
    layout(root, 100, 100);
    YGNodeRef other = add(nullptr);
    YGNodeRef taker = add(other);
    YGNodeSetChildren(taker, &a, 1);
    layout(other, 50, 100);
    record(other, log);
    layout(root, 200, 100); // clones "a"
    record(root, log);
    record(other, log);
    YGNodeFreeRecursive(other);
    for (int i = 0; i < 4; ++i) {
      YGNodeStyleSetPadding(root, YGEdgeTop, static_cast<float>(i));
      layout(root, 200, 100);
      record(root, log);
    }
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, children_taken_over_from_a_hidden_node) {
  // Nothing below a hidden node is tracked, and the nodes there may be dirty
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef hidden = add(root);
    YGNodeStyleSetDisplay(hidden, YGDisplayNone);
    YGNodeRef inner = add(hidden);
    std::vector<YGNodeRef> kids{add(inner, 10), add(inner, 20)};
    YGNodeRef taker = add(root);
    layout(root, 100, 100);
    YGNodeSetChildren(taker, kids.data(), kids.size());
    for (int i = 0; i < 4; ++i) {
      layout(root, 100, static_cast<float>(101 + i));
      record(root, log);
      std::vector<YGNodeRef> stack{root};
      while (!stack.empty()) {
        YGNodeRef n = stack.back();
        stack.pop_back();
        log.push_back(YGNodeIsDirty(n) ? 1.0f : 0.0f);
        for (size_t k = 0; k < YGNodeGetChildCount(n); ++k) {
          stack.push_back(YGNodeGetChild(n, k));
        }
      }
      YGNodeStyleSetPadding(root, YGEdgeTop, static_cast<float>(i + 1));
    }
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, old_revision_of_a_persistent_tree_is_freed) {
  // Without a clone callback. The regular algorithm replaces the shared
  // children it visits with clones, and does not mark their owner dirty.
  expectSameAsRegular([](Log& log) {
    YGNodeRef first = add(nullptr);
    YGNodeRef list = add(first);
    for (int i = 0; i < 3; ++i) {
      add(add(list), 10);
    }
    layout(first, 100, 300);
    YGNodeRef second = YGNodeClone(first);
    for (int i = 0; i < 3; ++i) {
      add(second, 3);
      layout(second, 100, 300);
    }
    layout(second, 100, 320);
    YGNodeFreeRecursive(first);
    for (int i = 0; i < 4; ++i) {
      YGNodeStyleSetPadding(second, YGEdgeAll, static_cast<float>(i));
      layout(second, 100, static_cast<float>(320 + i));
      record(second, log);
    }
    YGNodeFreeRecursive(second);
  });
}

TEST_F(YGFastPathLifetimeTest, measure_function_changes_without_dirtying) {
  for (const bool had : {false, true}) {
    for (const bool dirty : {false, true}) {
      expectSameAsRegular([&](Log& log) {
        YGNodeRef root = add(nullptr);
        YGNodeRef text = add(root);
        if (had) {
          YGNodeSetMeasureFunc(text, measureWrapping);
        }
        YGNodeRef sibling = add(root, 5);
        layout(root, 100, 100);
        YGNodeSetMeasureFunc(text, had ? nullptr : measureWrapping);
        if (dirty) {
          YGNodeStyleSetMargin(text, YGEdgeTop, 1);
        }
        layout(root, 200, 100);
        record(root, log);
        YGNodeStyleSetHeight(sibling, 6);
        layout(root, 200, 100);
        record(root, log);
        YGNodeFreeRecursive(root);
      });
    }
  }
}

TEST_F(YGFastPathLifetimeTest, removed_subtree_gets_a_measure_function) {
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef parent = add(root);
    YGNodeRef removed = add(parent);
    YGNodeRef leaf = add(add(removed));
    layout(root, 226, 580);
    YGNodeRemoveChild(parent, removed);
    YGNodeSetMeasureFunc(leaf, measureWrapping); // leaves it clean
    YGNodeStyleSetBorder(root, YGEdgeAll, 1);
    layout(root, 226, 580);
    YGNodeInsertChild(root, removed, 0);
    layout(root, 226, 580);
    record(root, log);
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, child_given_to_another_owner_as_well) {
  // Both nodes have it as a child, the regular algorithm gives the first one a
  // copy.
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef child = add(root, 10);
    YGNodeRef other = add(nullptr);
    layout(root, 100, 100);
    YGNodeRemoveChild(root, child);
    YGNodeInsertChild(other, child, 0);
    YGNodeRef list[] = {child};
    YGNodeSetChildren(root, list, 1);
    YGNodeSetChildren(other, list, 1);
    layout(root, 100, 100);
    record(root, log);
    log.push_back(YGNodeGetChild(root, 0) == child ? 1.0f : 0.0f);
    if (YGNodeGetChild(root, 0) != child) {
      YGNodeFreeRecursive(root);
    } else {
      YGNodeFree(root);
    }
    YGNodeFreeRecursive(other);
  });
}

TEST_F(YGFastPathLifetimeTest, config_replaced_and_freed) {
  expectSameAsRegular([](Log& log) {
    YGConfigRef config = YGConfigNew();
    YGNodeRef root = YGNodeNewWithConfig(config);
    YGNodeRef a = YGNodeNewWithConfig(config);
    YGNodeInsertChild(root, a, 0);
    YGNodeStyleSetHeight(a, 10);
    layout(root, 100, 100);
    for (int i = 0; i < 3; ++i) {
      YGConfigRef next = YGConfigNew();
      YGNodeSetConfig(root, next);
      YGNodeSetConfig(a, next);
      YGConfigFree(config);
      config = next;
      layout(root, static_cast<float>(200 + i), 100);
      record(root, log);
    }
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  });
}

TEST_F(YGFastPathLifetimeTest, config_of_a_child_changes_in_place) {
  expectSameAsRegular([](Log& log) {
    YGConfigRef config = YGConfigNew();
    YGNodeRef root = add(nullptr);
    YGNodeRef a = YGNodeNewWithConfig(config);
    YGNodeInsertChild(root, a, 0);
    YGNodeStyleSetHeight(a, 10.3f);
    YGNodeRef sibling = add(root, 10);
    layout(root, 100, 100);
    YGConfigSetPointScaleFactor(config, 4);
    YGNodeStyleSetHeight(sibling, 11);
    layout(root, 100, 100);
    record(root, log);
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  });
}

TEST_F(YGFastPathLifetimeTest, text_is_measured_again_at_another_scale) {
  // As when the display density changes, which dirties no node
  static float textHeight;
  expectSameAsRegular([](Log& log) {
    textHeight = 20.0f;
    YGConfigRef config = YGConfigNew();
    YGNodeRef root = YGNodeNewWithConfig(config);
    YGNodeRef parent = YGNodeNewWithConfig(config);
    YGNodeInsertChild(root, parent, 0);
    YGNodeRef text = YGNodeNewWithConfig(config);
    YGNodeSetMeasureFunc(
        text, [](YGNodeConstRef, float, YGMeasureMode, float, YGMeasureMode) {
          return YGSize{50.0f, textHeight};
        });
    YGNodeInsertChild(parent, text, 0);
    layout(root, 300, 300);
    textHeight = 24.0f;
    YGConfigSetPointScaleFactor(config, 2);
    layout(root, 300, 300);
    record(root, log);
    textHeight = 30.0f;
    YGConfigSetPointScaleFactor(config, 3);
    YGNodeStyleSetPadding(root, YGEdgeTop, 1);
    layout(root, 300, 300);
    record(root, log);
    YGNodeFreeRecursive(root);
    YGConfigFree(config);
  });
}

TEST_F(YGFastPathLifetimeTest, measure_functions_lay_out_other_trees) {
  // More of them than there are caches
  static std::vector<YGNodeRef> kept;
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    std::vector<YGNodeRef> texts;
    for (int i = 0; i < 40; ++i) {
      texts.push_back(add(add(root)));
      YGNodeSetMeasureFunc(
          texts.back(),
          [](YGNodeConstRef, float width, YGMeasureMode, float, YGMeasureMode) {
            YGNodeRef inner = add(nullptr);
            YGNodeRef box = add(inner, 10);
            YGNodeStyleSetWidth(box, 40);
            layout(inner, width, 100);
            kept.push_back(inner);
            return YGSize{
                YGNodeLayoutGetWidth(box), YGNodeLayoutGetHeight(box)};
          });
    }
    for (int i = 0; i < 3; ++i) {
      layout(root, 100, 1000);
      record(root, log);
      for (YGNodeRef text : texts) {
        YGNodeMarkDirty(text);
      }
    }
    YGNodeFreeRecursive(root);
    for (YGNodeRef inner : kept) {
      YGNodeFreeRecursive(inner);
    }
    kept.clear();
  });
}

TEST_F(YGFastPathLifetimeTest, measure_function_releases_the_caches) {
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef text = add(add(root));
    YGNodeSetMeasureFunc(
        text, [](YGNodeConstRef, float, YGMeasureMode, float, YGMeasureMode) {
          YGFastPathReleaseCaches();
          return YGSize{30.0f, 10.0f};
        });
    for (int i = 0; i < 4; ++i) {
      YGNodeMarkDirty(text);
      layout(root, 100, 100);
      record(root, log);
    }
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, measure_function_throws) {
  static bool throws;
  expectSameAsRegular([](Log& log) {
    throws = false;
    YGNodeRef root = add(nullptr);
    YGNodeRef parent = add(root);
    std::vector<YGNodeRef> texts;
    for (int i = 0; i < 3; ++i) {
      texts.push_back(add(parent));
      YGNodeSetMeasureFunc(
          texts.back(),
          [](YGNodeConstRef, float width, YGMeasureMode, float, YGMeasureMode) {
            if (throws && width < 90.0f) {
              throw std::runtime_error("measure");
            }
            return YGSize{30.0f, width < 95.0f ? 20.0f : 10.0f};
          });
    }
    layout(root, 100, 100);
    for (int i = 0; i < 3; ++i) {
      throws = true;
      YGNodeStyleSetPadding(parent, YGEdgeLeft, static_cast<float>(12 + i));
      YGNodeMarkDirty(texts[static_cast<size_t>(i)]);
      EXPECT_THROW(layout(root, 100, 100), std::runtime_error);
      throws = false;
      layout(root, 100, 100);
      record(root, log);
    }
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, measure_function_throws_in_any_pass) {
  // A clean subtree that the abandoned layout gave another size keeps the old
  // layout, and must not pass for laid out when it gets that size again.
  static int callsLeft;
  expectSameAsRegular([](Log& log) {
    for (int calls = 0; calls < 12; ++calls) {
      callsLeft = -1;
      YGNodeRef root = add(nullptr);
      YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
      YGNodeStyleSetAlignItems(root, YGAlignFlexStart);
      YGNodeRef clean = add(root);
      YGNodeStyleSetFlex(clean, 1);
      add(clean, 10); // as wide as its owner
      YGNodeRef text = add(root);
      YGNodeStyleSetFlex(text, 1);
      YGNodeSetMeasureFunc(
          text,
          [](YGNodeConstRef, float width, YGMeasureMode, float, YGMeasureMode) {
            if (callsLeft == 0) {
              throw std::runtime_error("measure");
            }
            --callsLeft;
            return YGSize{
                std::fmin(width, 150.0f), width < 150 ? 20.0f : 10.0f};
          });
      layout(root, 200, 100);
      callsLeft = calls;
      YGNodeMarkDirty(text);
      try {
        layout(root, 100, 100);
      } catch (const std::runtime_error&) {
      }
      callsLeft = -1;
      for (int i = 0; i < 3; ++i) {
        YGNodeStyleSetPadding(text, YGEdgeTop, static_cast<float>(i));
        layout(root, 100, 100);
        record(root, log);
      }
      YGNodeFreeRecursive(root);
    }
  });
}

TEST_F(YGFastPathLifetimeTest, measure_function_frees_a_node_of_the_tree) {
  // The fast path leaves such a layout to the regular algorithm, without using
  // any node after that. (The regular algorithm still counts what it measured
  // of the node before, so only the next layouts are the same.)
  static YGNodeRef toFree;
  expectSameAsRegular([](Log& log) {
    for (int when = 0; when < 2; ++when) {
      YGNodeRef root = add(nullptr);
      YGNodeRef parent = add(root);
      add(add(parent), 10);
      YGNodeRef text = add(root);
      YGNodeSetMeasureFunc(
          text,
          [](YGNodeConstRef, float width, YGMeasureMode, float, YGMeasureMode) {
            if (toFree != nullptr) {
              YGNodeFreeRecursive(std::exchange(toFree, nullptr));
            }
            return YGSize{std::fmin(width, 50.0f), 20.0f};
          });
      toFree = when == 0 ? YGNodeGetChild(parent, 0) : nullptr;
      layout(root, 100, 100);
      YGNodeMarkDirty(text);
      // Yoga cannot cope if it was clean: that resets its flex basis.
      YGNodeStyleSetPadding(parent, YGEdgeTop, 7);
      toFree = when == 1 ? YGNodeGetChild(parent, 0) : nullptr;
      layout(root, 100, 100);
      for (int i = 1; i < 4; ++i) {
        YGNodeMarkDirty(text);
        YGNodeStyleSetPadding(parent, YGEdgeTop, static_cast<float>(i));
        layout(root, 100, 100);
        record(root, log);
      }
      YGNodeFreeRecursive(root);
    }
  });
}

TEST_F(YGFastPathLifetimeTest, subtree_laid_out_on_its_own) {
  // The regular algorithm keeps that layout until it visits the parent, on
  // whichever thread it was made
  for (const bool otherThread : {false, true}) {
    expectSameAsRegular([&](Log& log) {
      YGNodeRef root = add(nullptr);
      YGNodeRef parent = add(root);
      YGNodeRef a = add(parent);
      add(a, 10);
      YGNodeRef sibling = add(root, 5);
      layout(root, 100, 100);
      const auto alone = [&] { layout(a, 60, 70); };
      if (otherThread) {
        onOtherThread(alone);
      } else {
        alone();
      }
      for (int i = 0; i < 5; ++i) {
        YGNodeStyleSetHeight(sibling, static_cast<float>(6 + i));
        layout(root, 100, 100);
        record(root, log);
      }
      YGNodeStyleSetPadding(parent, YGEdgeTop, 1);
      for (int i = 0; i < 5; ++i) {
        layout(root, 100, 100);
        record(root, log);
        YGNodeStyleSetHeight(sibling, static_cast<float>(20 + i));
      }
      YGNodeFreeRecursive(root);
    });
  }
}

TEST_F(YGFastPathLifetimeTest, node_types_and_clones_do_not_follow_owners) {
  // The owner of "a" is gone, as a garbage collector may leave it
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef parent = add(root);
    YGNodeRef a = add(parent, 10);
    layout(root, 100, 100);
    YGNodeFinalize(root);
    YGNodeFinalize(parent);
    YGNodeSetNodeType(a, YGNodeTypeText);
    YGNodeRef clone = YGNodeClone(a);
    layout(clone, 50, 50);
    record(clone, log);
    YGNodeFree(clone);
    YGNodeFinalize(a);
  });
}

TEST_F(YGFastPathLifetimeTest, usual_changes_keep_the_cache) {
  // None of the above may make the fast path forget trees that are changed the
  // usual way: every layout is served.
  YGNodeRef root = add(nullptr);
  std::vector<YGNodeRef> rows;
  for (int i = 0; i < 10; ++i) {
    rows.push_back(add(root));
    add(rows.back(), 10);
  }
  layout(root, 100, 1000);
  YGNodeRef detached = nullptr;
  for (int i = 0; i < 60; ++i) {
    const auto row = static_cast<size_t>(i % 10);
    switch (i % 6) {
      case 0:
        YGNodeStyleSetHeight(
            YGNodeGetChild(rows[row], 0), static_cast<float>(11 + i));
        break;
      case 1: {
        YGNodeRef old = YGNodeGetChild(rows[row], 0);
        YGNodeRemoveChild(rows[row], old);
        YGNodeFreeRecursive(old);
        add(rows[row], 12);
        break;
      }
      case 2:
        YGNodeFreeRecursive(rows[row]);
        rows[row] = add(root);
        add(add(rows[row]), 7);
        break;
      case 3:
        detached = rows[row];
        YGNodeRemoveChild(root, detached);
        break;
      case 4:
        YGNodeInsertChild(root, detached, 0);
        break;
      default: { // other trees come and go
        YGNodeRef other = add(nullptr);
        add(other, 5);
        layout(other, 50, 50);
        YGNodeSetChildren(root, rows.data(), rows.size());
        YGNodeFreeRecursive(other);
      }
    }
    const uint64_t hits = YGFastPathHits();
    layout(root, 100, 1000);
    EXPECT_EQ(YGFastPathHits(), hits + 1)
        << "step " << i << ": " << YGFastPathLastFallbackReason();
  }
  YGNodeFreeRecursive(root);
}

// ---------------------------------------------------------------------------
// Nodes that left the tree
// ---------------------------------------------------------------------------
namespace {

// The fast path does not support absolute nodes: the regular algorithm lays
// this tree out.
YGNodeRef addUnsupportedRoot() {
  YGNodeRef root = add(nullptr);
  YGNodeStyleSetPositionType(add(root, 5), YGPositionTypeAbsolute);
  return root;
}

int measureCalls = 0;

YGSize measureCounted(
    YGNodeConstRef /*node*/,
    float /*width*/,
    YGMeasureMode /*widthMode*/,
    float /*height*/,
    YGMeasureMode /*heightMode*/) {
  ++measureCalls;
  return {50.0f, 20.0f};
}

// A tree whose layout depends on what an interrupted one leaves: an item keeps
// the flex basis of its last pass, and the row has another height with it.
struct Interruptible {
  YGNodeRef root = add(nullptr);
  YGNodeRef row = add(root);
  YGNodeRef item;
  YGNodeRef text = add(root);

  explicit Interruptible(YGMeasureFunc measure) {
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    YGNodeStyleSetAlignSelf(row, YGAlignFlexStart);
    YGNodeRef column = add(row);
    item = add(column);
    YGNodeStyleSetFlexGrow(item, 1);
    YGNodeStyleSetFlexShrink(item, 1);
    YGNodeStyleSetFlexBasis(item, 50);
    YGNodeStyleSetWidth(add(column, 10), 30);
    YGNodeSetMeasureFunc(text, measure);
    YGNodeStyleSetFlexGrow(text, 1);
    YGNodeStyleSetAlignSelf(text, YGAlignFlexStart);
  }

  void change(int step) const {
    YGNodeStyleSetMaxWidth(item, static_cast<float>(500 + step % 2));
    YGNodeMarkDirty(text);
  }
};

} // namespace

TEST_F(YGFastPathLifetimeTest, removed_subtree_changes_in_another_tree) {
  // What is below node `cell` changes in a tree that the regular algorithm lays
  // out, which leaves everything clean, before the cell is put back.
  for (const bool laidOutWithout : {false, true}) {
    for (const bool replaced : {false, true}) {
      expectSameAsRegular([=](Log& log) {
        YGNodeRef root = add(nullptr);
        YGNodeRef owner = add(root);
        YGNodeRef cell = add(owner);
        YGNodeRef inner = add(cell, 50);
        YGNodeRef leaf = add(inner, 10);
        YGNodeStyleSetMaxWidth(inner, 500);
        YGNodeRef other = addUnsupportedRoot();
        layout(root, 100, 100);
        for (int i = 0; i < 3; ++i) {
          YGNodeRemoveChild(owner, cell);
          if (laidOutWithout) {
            layout(root, 100, 100);
          }
          YGNodeInsertChild(other, cell, 1);
          YGNodeStyleSetMaxWidth(inner, static_cast<float>(120 + i));
          if (replaced) {
            YGNodeFree(leaf);
            leaf = add(inner, static_cast<float>(20 + i));
          }
          layout(other, 100, 100);
          YGNodeRemoveChild(other, cell);
          YGNodeInsertChild(owner, cell, 0);
          layout(root, 100, 100);
          record(root, log);
          layout(root, 200, 100);
          record(root, log);
          layout(root, 100, 100);
        }
        YGNodeFreeRecursive(root);
        YGNodeFreeRecursive(other);
      });
    }
  }
}

TEST_F(YGFastPathLifetimeTest, removed_subtree_is_hidden_in_another_tree) {
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef owner = add(root);
    YGNodeRef cell = add(owner);
    add(add(cell), 10);
    YGNodeRef other = add(nullptr);
    YGNodeRef hidden = add(other);
    YGNodeStyleSetDisplay(hidden, YGDisplayNone);
    layout(root, 100, 100);
    layout(other, 100, 100);
    YGNodeRemoveChild(owner, cell);
    YGNodeInsertChild(hidden, cell, 0);
    layout(other, 100, 100);
    YGNodeRemoveChild(hidden, cell);
    YGNodeInsertChild(owner, cell, 0);
    layout(root, 100, 100);
    record(root, log);
    YGNodeFreeRecursive(root);
    YGNodeFreeRecursive(other);
  });
}

TEST_F(YGFastPathLifetimeTest, removed_by_set_children_and_set_again) {
  // YGNodeSetChildren resets the layout of what it removes, but does not mark
  // it dirty.
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef child = add(root, 10);
    add(child, 5);
    YGNodeRef both[] = {child, add(root, 20)};
    layout(root, 100, 100);
    YGNodeSetChildren(root, both + 1, 1);
    YGNodeSetChildren(root, both, 2);
    layout(root, 100, 100);
    record(root, log);
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, same_child_twice) {
  expectSameAsRegular([](Log& log) {
    YGNodeRef root = add(nullptr);
    YGNodeRef a = add(root, 10);
    YGNodeRef b = add(root, 7);
    layout(root, 100, 100);
    YGNodeRef children[] = {a, b, a};
    YGNodeSetChildren(root, children, 3);
    for (int i = 0; i < 4; ++i) {
      YGNodeStyleSetHeight(i % 2 == 0 ? b : a, static_cast<float>(20 + i));
      layout(root, 100, 100);
      record(root, log);
    }
    YGNodeSetChildren(root, children, 2);
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, removed_nodes_are_finalized_during_a_layout) {
  // As bindings for garbage collected languages do it, on a thread of their
  // own.
  static std::vector<YGNodeRef> removed;
  expectSameAsRegular([](Log& log) {
    Interruptible tree([](YGNodeConstRef node,
                          float width,
                          YGMeasureMode widthMode,
                          float height,
                          YGMeasureMode heightMode) {
      onOtherThread([] {
        for (YGNodeRef n : std::exchange(removed, {})) {
          YGNodeFinalize(n);
        }
      });
      return measureCounted(node, width, widthMode, height, heightMode);
    });
    YGNodeRef list = add(tree.root);
    for (int i = 0; i < 20; ++i) {
      YGNodeRef row = add(list);
      YGNodeRef cell = add(row, 5);
      tree.change(i);
      layout(tree.root, 100, 300);
      YGNodeRemoveChild(list, row);
      removed = {cell, row};
      tree.change(i);
      measureCalls = 0;
      layout(tree.root, 100, 300);
      record(tree.root, log);
      log.push_back(static_cast<float>(measureCalls));
      EXPECT_TRUE(removed.empty());
    }
    YGNodeFreeRecursive(tree.root);
  });
}

TEST_F(YGFastPathLifetimeTest, measure_function_frees_removed_nodes) {
  static YGNodeRef removed;
  expectSameAsRegular([](Log& log) {
    Interruptible tree([](YGNodeConstRef node,
                          float width,
                          YGMeasureMode widthMode,
                          float height,
                          YGMeasureMode heightMode) {
      if (removed != nullptr) {
        YGNodeFreeRecursive(std::exchange(removed, nullptr));
      }
      return measureCounted(node, width, widthMode, height, heightMode);
    });
    for (int i = 0; i < 5; ++i) {
      YGNodeRef row = add(tree.root);
      add(add(row, 5));
      tree.change(i);
      layout(tree.root, 100, 300);
      YGNodeRemoveChild(tree.root, row);
      removed = row;
      tree.change(i);
      measureCalls = 0;
      const uint64_t hits = YGFastPathHits();
      layout(tree.root, 100, 300);
      EXPECT_EQ(YGFastPathHits() != hits, YGFastPathIsEnabled());
      record(tree.root, log);
      log.push_back(static_cast<float>(measureCalls));
    }
    YGNodeFreeRecursive(tree.root);
  });
}

TEST_F(YGFastPathLifetimeTest, caches_of_other_trees_do_not_revoke_this_one) {
  // Every measurement lays out a tree of its own, and frees it.
  expectSameAsRegular([](Log& log) {
    Interruptible tree([](YGNodeConstRef node,
                          float width,
                          YGMeasureMode widthMode,
                          float height,
                          YGMeasureMode heightMode) {
      YGNodeRef root = add(nullptr);
      add(root, 20);
      layout(root, 10, 10);
      YGNodeFreeRecursive(root);
      return measureCounted(node, width, widthMode, height, heightMode);
    });
    for (int i = 0; i < 9000; ++i) {
      tree.change(i);
      measureCalls = 0;
      layout(tree.root, 100, 300);
      log.push_back(static_cast<float>(measureCalls));
      log.push_back(YGNodeLayoutGetHeight(tree.row));
    }
    YGNodeFreeRecursive(tree.root);
  });
}

TEST_F(YGFastPathLifetimeTest, interrupted_layouts_leave_nothing) {
  // Laying out a part of a removed subtree on its own revokes the cache,
  // because it cannot be told from a part of the tree. Whenever it happens, the
  // regular algorithm must find the nodes as they were before.
  static YGNodeRef alone;
  static int callsLeft;
  expectSameAsRegular([](Log& log) {
    for (int when = 1; when < 10; ++when) {
      const YGMeasureFunc measure = [](YGNodeConstRef /*node*/,
                                       float width,
                                       YGMeasureMode /*widthMode*/,
                                       float /*height*/,
                                       YGMeasureMode /*heightMode*/) {
        if (callsLeft > 0 && --callsLeft == 0) {
          layout(alone, 10, 10);
        }
        return YGSize{50.0f, width < 60.0f ? 20.0f : 10.0f};
      };
      callsLeft = 0;
      Interruptible tree(measure);
      YGNodeRef last = add(tree.root);
      YGNodeStyleSetFlexGrow(last, 1);
      YGNodeStyleSetAlignSelf(last, YGAlignFlexStart);
      YGNodeSetMeasureFunc(last, measure);
      YGNodeRef removed = add(tree.root);
      alone = add(removed);
      layout(tree.root, 100, 300);
      YGNodeRemoveChild(tree.root, removed);
      tree.change(when);
      YGNodeMarkDirty(last);
      callsLeft = when;
      layout(tree.root, 50, 300);
      record(tree.root, log);
      callsLeft = 0;
      tree.change(when + 1);
      layout(tree.root, 100, 300);
      record(tree.root, log);
      YGNodeFreeRecursive(tree.root);
      YGNodeFreeRecursive(removed);
    }
  });
}

TEST_F(YGFastPathLifetimeTest, switched_off_and_on_between_layouts) {
  expectSameAsRegular([](Log& log) {
    const bool enabled = YGFastPathIsEnabled();
    YGNodeRef root = add(nullptr);
    YGNodeRef parent = add(root);
    YGNodeRef leaf = add(parent, 10);
    add(root, 5);
    for (int i = 0; i < 24; ++i) {
      YGFastPathSetEnabled(enabled && i % 5 != 3);
      YGFastPathSetMode(i % 7 < 3 ? 0 : i % 3);
      if (i % 4 == 1) {
        YGNodeRemoveChild(parent, leaf);
      } else if (i % 4 == 3) {
        YGNodeInsertChild(parent, leaf, 0);
      } else {
        YGNodeStyleSetHeight(leaf, static_cast<float>(10 + i));
      }
      layout(root, static_cast<float>(100 + i % 3), 100);
      record(root, log);
    }
    YGFastPathSetMode(0);
    YGFastPathSetEnabled(enabled);
    if (YGNodeGetOwner(leaf) == nullptr) {
      YGNodeFree(leaf);
    }
    YGNodeFreeRecursive(root);
  });
}

TEST_F(YGFastPathLifetimeTest, replacing_many_children_takes_linear_time) {
  // Against the regular algorithm, with room for unoptimized builds.
  constexpr size_t count = 20000;
  const auto time = [](bool enabled) {
    YGFastPathSetEnabled(enabled);
    YGNodeRef root = add(nullptr);
    YGNodeRef list = add(root);
    std::vector<YGNodeRef> children;
    for (size_t i = 0; i < count; ++i) {
      children.push_back(add(list, 10));
    }
    layout(root, 100, 100);
    double best = INFINITY;
    for (int k = 0; k < 3; ++k) {
      YGNodeRemoveAllChildren(list);
      std::reverse(children.begin(), children.end());
      for (size_t i = 0; i < count; ++i) {
        if (i % 2 == 0) {
          YGNodeFree(children[i]);
          children[i] = YGNodeNew();
        }
        YGNodeInsertChild(list, children[i], i);
      }
      const auto start = std::chrono::steady_clock::now();
      layout(root, 100, 100);
      best = std::min(
          best,
          std::chrono::duration<double>(
              std::chrono::steady_clock::now() - start)
              .count());
    }
    YGNodeFreeRecursive(root);
    return best;
  };
  const double regular = time(false);
  EXPECT_LT(time(true), 12 * regular);
}
