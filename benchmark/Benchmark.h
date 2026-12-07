/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <yoga/Yoga.h>

namespace facebook::yoga {

struct YogaNodeAndConfig {
  YogaNodeAndConfig(
      std::shared_ptr<YGNode> node,
      std::shared_ptr<const YGConfig> config,
      std::vector<std::shared_ptr<YogaNodeAndConfig>> children)
      : node_(std::move(node)),
        config_(std::move(config)),
        children_(std::move(children)) {}

  std::shared_ptr<YGNode> node_;
  std::shared_ptr<const YGConfig> config_;
  std::vector<std::shared_ptr<YogaNodeAndConfig>> children_;
};

struct BenchmarkResult {
  std::chrono::steady_clock::duration treeCreationDuration;
  std::chrono::steady_clock::duration layoutDuration;
  // Zero unless relayouts are enabled
  std::chrono::steady_clock::duration relayoutDuration{};
  // Hashes of the layouts of all nodes, to compare two builds
  uint64_t layoutHash = 0;
  uint64_t relayoutHash = 0;
};

} // namespace facebook::yoga
