/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/Yoga.h>
#include <yoga/node/Node.h>
#include "util/TestUtil.h"

#include <atomic>
#include <thread>

using facebook::yoga::Node;
using facebook::yoga::resolveRef;

TEST(YogaTest, owner_is_read_while_another_thread_sets_it) {
  YGNodeRef first = YGNodeNew();
  YGNodeRef second = YGNodeNew();
  YGNodeRef shared = YGNodeNew();
  constexpr int iterations = 100000;
  std::atomic<bool> unexpectedOwner{false};

  std::thread writer([&] {
    for (int i = 0; i < iterations; ++i) {
      resolveRef(shared)->setOwner(resolveRef(i % 2 == 0 ? first : second));
    }
  });
  std::thread reader([&] {
    for (int i = 0; i < iterations; ++i) {
      YGNodeConstRef owner = YGNodeGetOwner(shared);
      if (owner != nullptr && owner != first && owner != second) {
        unexpectedOwner = true;
      }
    }
  });
  writer.join();
  reader.join();

  ASSERT_FALSE(unexpectedOwner);
  resolveRef(shared)->setOwner(nullptr);
  YGNodeFree(shared);
  YGNodeFree(first);
  YGNodeFree(second);
}

TEST(YogaTest, copied_node_keeps_owner) {
  YGNodeRef parent = YGNodeNew();
  YGNodeRef child = YGNodeNew();
  YGNodeInsertChild(parent, child, 0);

  Node copy{*resolveRef(child)};

  ASSERT_EQ(resolveRef(parent), copy.getOwner());

  copy.setOwner(nullptr);
  ASSERT_EQ(parent, YGNodeGetOwner(child));
  YGNodeFreeRecursive(parent);
}

TEST(YogaTest, moved_node_keeps_owner_and_owns_moved_children) {
  YGNodeRef parent = YGNodeNew();
  YGNodeRef node = YGNodeNew();
  YGNodeRef child = YGNodeNew();
  YGNodeInsertChild(parent, node, 0);
  YGNodeInsertChild(node, child, 0);

  Node moved{std::move(*resolveRef(node))};

  ASSERT_EQ(resolveRef(parent), moved.getOwner());
  ASSERT_EQ(&moved, YGNodeGetOwner(child));

  moved.setOwner(nullptr);
  moved.setChildren({});
  resolveRef(child)->setOwner(nullptr);
  YGNodeFree(child);
  YGNodeRemoveChild(parent, node);
  YGNodeFree(node);
  YGNodeFree(parent);
}

TEST(YogaTest, cloned_parent_keeps_shared_child_owner) {
  facebook::yoga::test::TestUtil::startCountingNodes();
  YGNodeRef parent = YGNodeNew();
  YGNodeRef child = YGNodeNew();
  YGNodeInsertChild(parent, child, 0);

  YGNodeRef clone = YGNodeClone(parent);

  ASSERT_EQ(parent, YGNodeGetOwner(child));
  ASSERT_EQ(child, YGNodeGetChild(clone, 0));

  YGNodeFreeRecursive(clone);
  ASSERT_EQ(parent, YGNodeGetOwner(child));

  YGNodeFreeRecursive(parent);
  ASSERT_EQ(0, facebook::yoga::test::TestUtil::stopCountingNodes());
}

TEST(YogaTest, freed_clone_releases_only_children_it_owns) {
  facebook::yoga::test::TestUtil::startCountingNodes();
  YGNodeRef parent = YGNodeNew();
  YGNodeRef shared = YGNodeNew();
  YGNodeInsertChild(parent, shared, 0);

  YGNodeRef clone = YGNodeClone(parent);
  YGNodeRef owned = YGNodeNew();
  YGNodeInsertChild(clone, owned, 1);

  YGNodeFree(clone);
  ASSERT_EQ(nullptr, YGNodeGetOwner(owned));
  ASSERT_EQ(parent, YGNodeGetOwner(shared));

  YGNodeFree(owned);
  YGNodeFreeRecursive(parent);
  ASSERT_EQ(0, facebook::yoga::test::TestUtil::stopCountingNodes());
}

TEST(YogaTest, reset_node_has_no_owner) {
  YGNodeRef parent = YGNodeNew();
  YGNodeRef child = YGNodeNew();
  YGNodeInsertChild(parent, child, 0);
  YGNodeRemoveChild(parent, child);

  YGNodeReset(child);

  ASSERT_EQ(nullptr, YGNodeGetOwner(child));
  YGNodeFree(child);
  YGNodeFree(parent);
}
