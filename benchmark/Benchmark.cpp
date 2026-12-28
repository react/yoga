/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <thread>

#include <benchmark/Benchmark.h>
#include <benchmark/TreeDeserialization.h>
#include <capture/CaptureTree.h>
#include <nlohmann/json.hpp>
#include <yoga/node/Node.h>

namespace facebook::yoga {

using namespace nlohmann;
using namespace std::chrono;

using SteadyClockDurations = std::vector<steady_clock::duration>;

struct BenchmarkOptions {
  uint32_t repetitions = 100;
  // Replaces the errata each capture was recorded with.
  std::optional<YGErrata> errata;
  // Lays each tree out again after the first layout, as an app would after a
  // change. See relayout().
  bool relayout = false;
  // Waits in each measure call for as long as the call took when the capture
  // was recorded. Turn it off to time only Yoga: the wait is not Yoga's work,
  // and its length varies with the operating system's timer.
  bool measureDelay = true;
};

static BenchmarkOptions gOptions;

static bool inputsMatch(
    float actualWidth,
    float expectedWidth,
    float actualHeight,
    float expectedHeight,
    YGMeasureMode actualWidthMode,
    YGMeasureMode expectedWidthMode,
    YGMeasureMode actualHeightMode,
    YGMeasureMode expectedHeightMode) {
  bool widthsAreUndefined =
      YGFloatIsUndefined(actualWidth) && YGFloatIsUndefined(expectedWidth);
  bool widthsAreEqual = widthsAreUndefined || actualWidth == expectedWidth;
  bool heightsAreUndefined =
      YGFloatIsUndefined(actualHeight) && YGFloatIsUndefined(expectedHeight);
  bool heightsAreEqual = heightsAreUndefined || actualHeight == expectedHeight;

  return widthsAreEqual && heightsAreEqual &&
      actualWidthMode == expectedWidthMode &&
      actualHeightMode == expectedHeightMode;
}

// All measure calls in the first layout and in the relayouts, and those that
// the capture did not record. They are counted rather than
// printed, so that printing does not add to the measured layout time. In an
// app, a measure call can cost more than the layout itself, for example to lay
// out text, so the count matters on its own.
static uint32_t gMeasureCalls = 0;
static uint32_t gRelayoutMeasureCalls = 0;
static uint32_t gUnrecordedMeasureCalls = 0;
static uint32_t gRelayoutUnrecordedMeasureCalls = 0;
static bool gInRelayout = false;

// The size of a measure call that the capture did not record. A relayout at
// another width asks for such sizes, and so can a change that measures with
// other constraints. Layouts that use this size are not those of the app.
YGSize defaultMeasureFunctionResult() {
  (gInRelayout ? gRelayoutUnrecordedMeasureCalls : gUnrecordedMeasureCalls)++;
  return {10.0, 10.0};
}

YGSize mockMeasureFunc(
    YGNodeConstRef node,
    float availableWidth,
    YGMeasureMode widthMode,
    float availableHeight,
    YGMeasureMode heightMode) {
  (gInRelayout ? gRelayoutMeasureCalls : gMeasureCalls)++;
  auto fnsPtr = static_cast<SerializedMeasureFuncMap*>(YGNodeGetContext(node));

  if (fnsPtr == nullptr) {
    return defaultMeasureFunctionResult();
  }

  auto fnsIt = fnsPtr->find(node);
  if (fnsIt == fnsPtr->end()) {
    return defaultMeasureFunctionResult();
  }

  for (auto measureFunc : fnsIt->second) {
    if (inputsMatch(
            availableWidth,
            measureFunc.inputWidth,
            availableHeight,
            measureFunc.inputHeight,
            widthMode,
            measureFunc.widthMode,
            heightMode,
            measureFunc.heightMode)) {
      if (gOptions.measureDelay) {
        std::this_thread::sleep_for(
            std::chrono::nanoseconds(measureFunc.durationNs));
      }
      return {measureFunc.outputWidth, measureFunc.outputHeight};
    }
  }

  return defaultMeasureFunctionResult();
}

std::shared_ptr<const YGConfig> buildConfigFromJson(const json& j) {
  json jsonConfig = j["config"];
  std::shared_ptr<YGConfig> config(YGConfigNew(), YGConfigFree);
  for (json::iterator it = jsonConfig.begin(); it != jsonConfig.end(); it++) {
    if (it.key() == "use-web-defaults") {
      YGConfigSetUseWebDefaults(config.get(), it.value());
    } else if (it.key() == "point-scale-factor") {
      YGConfigSetPointScaleFactor(config.get(), it.value());
    } else if (it.key() == "errata") {
      YGConfigSetErrata(config.get(), errataFromString(it.value()));
    } else if (it.key() == "experimental-features") {
      // Experimental features is serialized into an array where the values
      // present indicate that that feature is enabled
      for (json::iterator efIt = it.value().begin(); efIt != it.value().end();
           efIt++) {
        YGConfigSetExperimentalFeatureEnabled(
            config.get(), experimentalFeatureFromString(efIt.value()), true);
      }
    }
  }

  if (gOptions.errata.has_value()) {
    YGConfigSetErrata(config.get(), *gOptions.errata);
  }

  return config;
}

std::string edgeStringFromPropertyName(
    const std::string& key,
    const std::string& propertyName) {
  return key.substr(propertyName.length() + 1);
}

void setStylesFromJson(const json& j, YGNodeRef node) {
  json style = j["style"];
  for (const auto& [key, value] : style.items()) {
    if (key == "flex-direction") {
      YGNodeStyleSetFlexDirection(node, flexDirectionFromString(value));
    } else if (key == "justify-content") {
      YGNodeStyleSetJustifyContent(node, justifyContentFromString(value));
    } else if (key == "align-items") {
      YGNodeStyleSetAlignItems(node, alignFromString(value));
    } else if (key == "align-content") {
      YGNodeStyleSetAlignContent(node, alignFromString(value));
    } else if (key == "align-self") {
      YGNodeStyleSetAlignSelf(node, alignFromString(value));
    } else if (key == "flex-wrap") {
      YGNodeStyleSetFlexWrap(node, wrapFromString(value));
    } else if (key == "overflow") {
      YGNodeStyleSetOverflow(node, overflowFromString(value));
    } else if (key == "display") {
      YGNodeStyleSetDisplay(node, displayFromString(value));
    } else if (key == "position-type") {
      YGNodeStyleSetPositionType(node, positionTypeFromString(value));
    } else if (key == "flex-grow") {
      YGNodeStyleSetFlexGrow(node, value);
    } else if (key == "flex-shrink") {
      YGNodeStyleSetFlexShrink(node, value);
    } else if (key == "flex") {
      YGNodeStyleSetFlex(node, value);
    } else if (key == "order") {
      YGNodeStyleSetOrder(node, value);
    } else if (key == "flex-basis") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitAuto) {
        YGNodeStyleSetFlexBasisAuto(node);
      } else if (unit == YGUnitPoint) {
        YGNodeStyleSetFlexBasis(node, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetFlexBasisPercent(node, value["value"]);
      }
    } else if (key.starts_with("position")) {
      YGEdge edge = edgeFromString(edgeStringFromPropertyName(key, "position"));
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetPosition(node, edge, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetPositionPercent(node, edge, value["value"]);
      }
    } else if (key.starts_with("padding")) {
      YGEdge edge = edgeFromString(edgeStringFromPropertyName(key, "padding"));
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetPadding(node, edge, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetPaddingPercent(node, edge, value["value"]);
      }
    } else if (key.starts_with("border")) {
      YGEdge edge = edgeFromString(edgeStringFromPropertyName(key, "border"));
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetBorder(node, edge, value["value"]);
      }
    } else if (key.starts_with("margin")) {
      YGEdge edge = edgeFromString(edgeStringFromPropertyName(key, "margin"));
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetMargin(node, edge, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetMarginPercent(node, edge, value["value"]);
      } else if (unit == YGUnitAuto) {
        YGNodeStyleSetMarginAuto(node, edge);
      }
    } else if (key == "gap") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetGap(node, YGGutterAll, value["value"]);
      }
    } else if (key == "column-gap") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetGap(node, YGGutterColumn, value["value"]);
      }
    } else if (key == "row-gap") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetGap(node, YGGutterRow, value["value"]);
      }
    } else if (key == "height") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitAuto) {
        YGNodeStyleSetHeightAuto(node);
      } else if (unit == YGUnitPoint) {
        YGNodeStyleSetHeight(node, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetHeightPercent(node, value["value"]);
      }
    } else if (key == "width") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitAuto) {
        YGNodeStyleSetWidthAuto(node);
      } else if (unit == YGUnitPoint) {
        YGNodeStyleSetWidth(node, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetWidthPercent(node, value["value"]);
      }
    } else if (key == "min-height") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetMinHeight(node, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetMinHeightPercent(node, value["value"]);
      }
    } else if (key == "min-width") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetMinWidth(node, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetMinWidthPercent(node, value["value"]);
      }
    } else if (key == "max-height") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetMaxHeight(node, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetMaxHeightPercent(node, value["value"]);
      }
    } else if (key == "max-width") {
      YGUnit unit = unitFromJson(value);
      if (unit == YGUnitPoint) {
        YGNodeStyleSetMaxWidth(node, value["value"]);
      } else if (unit == YGUnitPercent) {
        YGNodeStyleSetMaxWidthPercent(node, value["value"]);
      }
    } else {
      setGridStyleFromJson(node, key, value);
    }
  }
}

std::shared_ptr<YGNode> buildNodeFromJson(
    const json& j,
    std::shared_ptr<const YGConfig> config,
    std::shared_ptr<SerializedMeasureFuncMap> fns) {
  std::shared_ptr<YGNode> node(YGNodeNewWithConfig(config.get()), YGNodeFree);

  if (!j.contains("node") || j["node"].is_null()) {
    return node;
  }

  json nodeState = j["node"];
  for (json::iterator it = nodeState.begin(); it != nodeState.end(); it++) {
    if (it.key() == "always-forms-containing-block") {
      YGNodeSetAlwaysFormsContainingBlock(node.get(), it.value());
    } else if (it.key() == "measure-funcs") {
      std::vector<SerializedMeasureFunc> vec{};
      for (auto measureFuncJson : it.value()) {
        vec.push_back(serializedMeasureFuncFromJson(measureFuncJson));
      }
      fns->insert(std::make_pair(node.get(), vec));
      YGNodeSetContext(node.get(), it.value().is_null() ? nullptr : fns.get());
      YGNodeSetMeasureFunc(node.get(), mockMeasureFunc);
    }
  }

  return node;
}

std::shared_ptr<YogaNodeAndConfig> buildTreeFromJson(
    const json& j,
    std::shared_ptr<SerializedMeasureFuncMap> fns,
    std::shared_ptr<YogaNodeAndConfig> parent,
    size_t index) {
  auto config = buildConfigFromJson(j);
  auto node = buildNodeFromJson(j, config, fns);
  auto wrapper = std::make_shared<YogaNodeAndConfig>(
      node, config, std::vector<std::shared_ptr<YogaNodeAndConfig>>{});

  if (parent != nullptr) {
    YGNodeInsertChild(parent->node_.get(), node.get(), index);
    parent->children_.push_back(wrapper);
  }

  setStylesFromJson(j, node.get());

  if (j.contains("children")) {
    json children = j["children"];
    size_t childIndex = 0;
    for (const json& child : children) {
      buildTreeFromJson(child, fns, wrapper, childIndex);
      childIndex++;
    }
  }

  return wrapper;
}

// FNV-1a hash of the position and size of `node` and all its descendants
static uint64_t hashLayout(
    YGNodeRef node,
    uint64_t hash = 14695981039346656037ull) {
  for (float value :
       {YGNodeLayoutGetLeft(node),
        YGNodeLayoutGetTop(node),
        YGNodeLayoutGetWidth(node),
        YGNodeLayoutGetHeight(node)}) {
    // All NaNs hash the same, and so do 0 and -0
    uint32_t bits = 0;
    if (std::isnan(value)) {
      bits = 0x7fc00000;
    } else if (value != 0.0f) {
      std::memcpy(&bits, &value, sizeof(bits));
    }
    for (int i = 0; i < 4; i++) {
      hash ^= (bits >> (8 * i)) & 0xff;
      hash *= 1099511628211ull;
    }
  }
  for (size_t i = 0; i < YGNodeGetChildCount(node); i++) {
    hash = hashLayout(YGNodeGetChild(node, i), hash);
  }
  return hash;
}

static void collectMeasuredNodes(YGNodeRef node, std::vector<YGNodeRef>& out) {
  if (YGNodeHasMeasureFunc(node)) {
    out.push_back(node);
  }
  for (size_t i = 0; i < YGNodeGetChildCount(node); i++) {
    collectMeasuredNodes(YGNodeGetChild(node, i), out);
  }
}

// Lays the tree out again after changes that are common in an app, so that
// the benchmark covers Yoga's caches:
// 1. nothing changed;
// 2. one measured node, such as a text, was marked dirty;
// 3. the root became narrower, as on a rotation or a window resize;
// 4. the root became as wide as before again.
// Measure calls at a width that the capture did not record return 10x10.
// React Native sizes its root with a minimum and maximum width equal to the
// screen width, so a resize changes those too, and so does a fixed width.
static void relayout(
    YGNodeRef root,
    float availableWidth,
    float availableHeight,
    YGDirection direction,
    BenchmarkResult& result) {
  std::vector<YGNodeRef> measuredNodes;
  collectMeasuredNodes(root, measuredNodes);

  const YGValue width = YGNodeStyleGetWidth(root);
  const YGValue minWidth = YGNodeStyleGetMinWidth(root);
  const YGValue maxWidth = YGNodeStyleGetMaxWidth(root);
  const auto layoutAgain = [&](float widthFactor) {
    if (width.unit == YGUnitPoint) {
      YGNodeStyleSetWidth(root, width.value * widthFactor);
    }
    if (minWidth.unit == YGUnitPoint) {
      YGNodeStyleSetMinWidth(root, minWidth.value * widthFactor);
    }
    if (maxWidth.unit == YGUnitPoint) {
      YGNodeStyleSetMaxWidth(root, maxWidth.value * widthFactor);
    }
    gInRelayout = true;
    auto begin = steady_clock::now();
    YGNodeCalculateLayout(
        root, availableWidth * widthFactor, availableHeight, direction);
    result.relayoutDuration += steady_clock::now() - begin;
    gInRelayout = false;
    result.relayoutHash = hashLayout(root, result.relayoutHash);
  };

  result.relayoutHash = 14695981039346656037ull;
  layoutAgain(1.0f);
  if (!measuredNodes.empty()) {
    YGNodeMarkDirty(measuredNodes[measuredNodes.size() / 2]);
    layoutAgain(1.0f);
  }
  layoutAgain(0.8f);
  layoutAgain(1.0f);
}

BenchmarkResult generateBenchmark(json& capture) {
  auto fns = std::make_shared<SerializedMeasureFuncMap>();

  auto treeCreationBegin = steady_clock::now();
  std::shared_ptr<YogaNodeAndConfig> root =
      buildTreeFromJson(capture["tree"], fns, nullptr, 0 /*index*/);
  auto treeCreationEnd = steady_clock::now();

  json layoutInputs = capture["layout-inputs"];
  float availableWidth = layoutInputs["available-width"];
  float availableHeight = layoutInputs["available-height"];
  YGDirection direction = directionFromString(layoutInputs["owner-direction"]);

  auto layoutBegin = steady_clock::now();
  YGNodeCalculateLayout(
      root->node_.get(), availableWidth, availableHeight, direction);
  auto layoutEnd = steady_clock::now();

  BenchmarkResult result{
      treeCreationEnd - treeCreationBegin, layoutEnd - layoutBegin};
  result.layoutHash = hashLayout(root->node_.get());
  if (gOptions.relayout) {
    relayout(
        root->node_.get(), availableWidth, availableHeight, direction, result);
  }
  return result;
}

static void printBenchmarkResult(
    const std::string& name,
    SteadyClockDurations& durations) {
  const size_t count = durations.size();
  std::vector<double> timesInMs(count);
  double mean = 0;
  for (size_t i = 0; i < count; i++) {
    auto ms = duration<double, std::milli>(durations[i]).count();
    timesInMs[i] = ms;
    mean += ms;
  }
  mean /= count;

  std::sort(timesInMs.begin(), timesInMs.end());
  double median = timesInMs[count / 2];

  double variance = 0;
  for (size_t i = 0; i < count; i++) {
    variance += std::pow(timesInMs[i] - mean, 2);
  }
  variance /= count;
  double stddev = std::sqrt(variance);

  printf("%s: median: %lf ms, stddev: %lf ms\n", name.c_str(), median, stddev);
}

static void benchmarkCapture(const std::filesystem::path& capturePath) {
  const uint32_t repetitions = gOptions.repetitions;
  SteadyClockDurations treeCreationDurations(repetitions);
  SteadyClockDurations layoutDurations(repetitions);
  SteadyClockDurations relayoutDurations(repetitions);
  SteadyClockDurations totalDurations(repetitions);
  BenchmarkResult result{};

  std::ifstream captureFile(capturePath);
  json j = json::parse(captureFile);
  std::string captureName = capturePath.stem().string();

  std::cout << "Starting benchmark for " << captureName << std::endl;
  for (uint32_t i = 0; i < repetitions; i++) {
    result = generateBenchmark(j);
    treeCreationDurations[i] = result.treeCreationDuration;
    layoutDurations[i] = result.layoutDuration;
    relayoutDurations[i] = result.relayoutDuration;
    totalDurations[i] = result.treeCreationDuration + result.layoutDuration +
        result.relayoutDuration;
  }

  printBenchmarkResult(captureName + " tree creation", treeCreationDurations);
  printBenchmarkResult(captureName + " layout", layoutDurations);
  if (gOptions.relayout) {
    printBenchmarkResult(captureName + " relayout", relayoutDurations);
  }
  printBenchmarkResult(captureName + " total", totalDurations);

  // Each repetition builds a new tree, so all repetitions give the same layouts
  printf(
      "Layout hash: %016llx\n",
      static_cast<unsigned long long>(result.layoutHash));
  std::cout << "Measure calls: " << gMeasureCalls / repetitions << " per run"
            << std::endl;
  std::cout << "Measure calls not in the capture: "
            << gUnrecordedMeasureCalls / repetitions
            << " per run (they return 10x10)" << std::endl;
  gMeasureCalls = 0;
  gUnrecordedMeasureCalls = 0;
  if (gOptions.relayout) {
    printf(
        "Relayout hash: %016llx\n",
        static_cast<unsigned long long>(result.relayoutHash));
    std::cout << "Relayout measure calls: "
              << gRelayoutMeasureCalls / repetitions << " per run" << std::endl;
    std::cout << "Relayout measure calls not in the capture: "
              << gRelayoutUnrecordedMeasureCalls / repetitions
              << " per run (they return 10x10)" << std::endl;
    gRelayoutMeasureCalls = 0;
  }
  gRelayoutUnrecordedMeasureCalls = 0;

  std::cout << std::endl;
}

// Benchmarks a single capture, or every capture in a directory.
void benchmark(const std::filesystem::path& path) {
  // Larger nodes take more memory and cause more cache misses
  std::cout << "Node size: " << sizeof(Node) << " bytes" << std::endl;
  std::cout << "Style size: " << sizeof(Style) << " bytes" << std::endl;
  std::cout << "Layout results size: " << sizeof(LayoutResults) << " bytes"
            << std::endl
            << std::endl;
  if (!std::filesystem::is_directory(path)) {
    benchmarkCapture(path);
    return;
  }
  for (auto& capture : std::filesystem::directory_iterator(path)) {
    if (capture.is_directory() || capture.path().extension() != ".json") {
      continue;
    }
    benchmarkCapture(capture.path());
  }
}

} // namespace facebook::yoga

// Usage: benchmark [--errata none|all|classic] [--repetitions N] [--relayout]
//   [--no-measure-delay] <path>
//
// <path> is a capture, or a directory of captures.
int main(int argc, char* argv[]) {
  using namespace facebook::yoga;

  std::optional<std::filesystem::path> path;
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    if (arg == "--errata" && i + 1 < argc) {
      gOptions.errata = errataFromString(argv[++i]);
    } else if (arg == "--relayout") {
      gOptions.relayout = true;
    } else if (arg == "--no-measure-delay") {
      gOptions.measureDelay = false;
    } else if (arg == "--repetitions" && i + 1 < argc) {
      gOptions.repetitions = static_cast<uint32_t>(std::stoul(argv[++i]));
    } else if (!path.has_value()) {
      path = arg;
    } else {
      throw std::invalid_argument("Unexpected argument: " + arg);
    }
  }

  if (!path.has_value() || gOptions.repetitions == 0) {
    throw std::invalid_argument(
        "Usage: benchmark [--errata none|all|classic] [--repetitions N] "
        "[--relayout] [--no-measure-delay] <path>");
  }

  benchmark(*path);
  return 0;
}
