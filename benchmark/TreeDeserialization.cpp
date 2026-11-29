/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <limits>
#include <memory>
#include <optional>
#include <vector>

#include <benchmark/TreeDeserialization.h>
#include <capture/CaptureTree.h>
#include <nlohmann/json.hpp>
#include <yoga/Yoga.h>

namespace facebook::yoga {

using namespace nlohmann;

static inline bool isAuto(json& j) {
  return j.is_string() && j == "auto";
}

static inline bool isUndefined(json& j) {
  return j.is_string() && j == "undefined";
}

static inline std::string invalidArgumentMessage(
    const std::string& arg,
    const std::string& enumName) {
  return arg + " does not represent any " + enumName + " values";
}

static inline float floatFromJson(json& j) {
  float result = YGUndefined;
  if (!j.is_null()) {
    result = j;
  }

  return result;
}

YGFlexDirection flexDirectionFromString(const std::string& str) {
  if (str == "row") {
    return YGFlexDirectionRow;
  } else if (str == "row-reverse") {
    return YGFlexDirectionRowReverse;
  } else if (str == "column") {
    return YGFlexDirectionColumn;
  } else if (str == "column-reverse") {
    return YGFlexDirectionColumnReverse;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGFlexDirection"));
  }
}

YGJustify justifyContentFromString(const std::string& str) {
  if (str == "auto") {
    return YGJustifyAuto;
  } else if (str == "flex-start") {
    return YGJustifyFlexStart;
  } else if (str == "center") {
    return YGJustifyCenter;
  } else if (str == "flex-end") {
    return YGJustifyFlexEnd;
  } else if (str == "stretch") {
    return YGJustifyStretch;
  } else if (str == "start") {
    return YGJustifyStart;
  } else if (str == "end") {
    return YGJustifyEnd;
  } else if (str == "space-between") {
    return YGJustifySpaceBetween;
  } else if (str == "space-around") {
    return YGJustifySpaceAround;
  } else if (str == "space-evenly") {
    return YGJustifySpaceEvenly;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGJustify"));
  }
}

YGAlign alignFromString(const std::string& str) {
  if (str == "auto") {
    return YGAlignAuto;
  } else if (str == "flex-start") {
    return YGAlignFlexStart;
  } else if (str == "center") {
    return YGAlignCenter;
  } else if (str == "flex-end") {
    return YGAlignFlexEnd;
  } else if (str == "stretch") {
    return YGAlignStretch;
  } else if (str == "baseline") {
    return YGAlignBaseline;
  } else if (str == "start") {
    return YGAlignStart;
  } else if (str == "end") {
    return YGAlignEnd;
  } else if (str == "space-between") {
    return YGAlignSpaceBetween;
  } else if (str == "space-around") {
    return YGAlignSpaceAround;
  } else if (str == "space-evenly") {
    return YGAlignSpaceEvenly;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGAlign"));
  }
}

YGWrap wrapFromString(const std::string& str) {
  if (str == "no-wrap") {
    return YGWrapNoWrap;
  } else if (str == "wrap") {
    return YGWrapWrap;
  } else if (str == "wrap-reverse") {
    return YGWrapWrapReverse;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGAlign"));
  }
}

YGOverflow overflowFromString(const std::string& str) {
  if (str == "visible") {
    return YGOverflowVisible;
  } else if (str == "hidden") {
    return YGOverflowHidden;
  } else if (str == "scroll") {
    return YGOverflowScroll;
  } else if (str == "clip") {
    return YGOverflowClip;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGOverflow"));
  }
}

YGDisplay displayFromString(const std::string& str) {
  if (str == "flex") {
    return YGDisplayFlex;
  } else if (str == "none") {
    return YGDisplayNone;
  } else if (str == "grid") {
    return YGDisplayGrid;
  } else if (str == "block") {
    return YGDisplayBlock;
  } else if (str == "flow-root") {
    return YGDisplayFlowRoot;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGDisplay"));
  }
}

YGPositionType positionTypeFromString(const std::string& str) {
  if (str == "static") {
    return YGPositionTypeStatic;
  } else if (str == "relative") {
    return YGPositionTypeRelative;
  } else if (str == "absolute") {
    return YGPositionTypeAbsolute;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGAlign"));
  }
}

YGUnit unitFromJson(json& j) {
  if (isAuto(j)) {
    return YGUnitAuto;
  }
  if (isUndefined(j)) {
    return YGUnitUndefined;
  }

  std::string unit = j["unit"];
  if (unit == "px") {
    return YGUnitPoint;
  } else if (unit == "pct") {
    return YGUnitPercent;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(unit, "YGUnit"));
  }
}

YGEdge edgeFromString(const std::string& str) {
  if (str == "left") {
    return YGEdgeLeft;
  } else if (str == "top") {
    return YGEdgeTop;
  } else if (str == "right") {
    return YGEdgeRight;
  } else if (str == "bottom") {
    return YGEdgeBottom;
  } else if (str == "start") {
    return YGEdgeStart;
  } else if (str == "end") {
    return YGEdgeEnd;
  } else if (str == "horizontal") {
    return YGEdgeHorizontal;
  } else if (str == "vertical") {
    return YGEdgeVertical;
  } else if (str == "all") {
    return YGEdgeAll;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGEdge"));
  }
}

YGErrata errataFromString(const std::string& str) {
  if (str == "none") {
    return YGErrataNone;
  } else if (str == "all") {
    return YGErrataAll;
  } else if (str == "classic") {
    return YGErrataClassic;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGErrata"));
  }
}

YGExperimentalFeature experimentalFeatureFromString(const std::string& str) {
  if (str == "web-flex-basis") {
    return YGExperimentalFeatureWebFlexBasis;
  } else {
    throw std::invalid_argument(
        invalidArgumentMessage(str, "YGExperimentalFeature"));
  }
}

std::string edgeStringFromPropertyName(
    const json::iterator& it,
    const std::string& propertyName) {
  return it.key().substr(propertyName.length() + 1);
}

YGDirection directionFromString(const std::string& str) {
  if (str == "ltr") {
    return YGDirectionLTR;
  } else if (str == "rtl") {
    return YGDirectionRTL;
  } else if (str == "inherit") {
    return YGDirectionInherit;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGDirection"));
  }
}

YGMeasureMode measureModeFromString(const std::string& str) {
  if (str == "at-most") {
    return YGMeasureModeAtMost;
  } else if (str == "exactly") {
    return YGMeasureModeExactly;
  } else if (str == "undefined") {
    return YGMeasureModeUndefined;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGMeasureMode"));
  }
}

SerializedMeasureFunc serializedMeasureFuncFromJson(json& j) {
  return SerializedMeasureFunc{
      .inputWidth = floatFromJson(j["width"]),
      .widthMode = measureModeFromString(j["width-mode"]),
      .inputHeight = floatFromJson(j["height"]),
      .heightMode = measureModeFromString(j["height-mode"]),
      .outputWidth = floatFromJson(j["output-width"]),
      .outputHeight = floatFromJson(j["output-height"]),
      .durationNs = j["duration-ns"]};
}

// Reads a required field of a grid style's JSON object
static const json& gridFieldFromJson(
    const std::string& key,
    const json& object,
    const std::string& field) {
  if (!object.is_object() || !object.contains(field)) {
    throw std::invalid_argument(
        key + " needs the \"" + field + "\" field in " + object.dump() + ".");
  }
  return object.at(field);
}

// A grid track size as the C API takes it, a type and a value
struct GridTrackBreadth {
  YGGridTrackType type;
  float value;
};

// A breadth is "auto", "max-content" or {"unit": "px" | "pct" | "fr",
// "value": <number>}
static GridTrackBreadth gridTrackBreadthFromJson(
    const std::string& key,
    const json& breadth) {
  if (breadth == "auto") {
    return {YGGridTrackTypeAuto, 0};
  }
  if (breadth == "max-content") {
    return {YGGridTrackTypeMaxContent, 0};
  }
  if (breadth.is_object() && breadth.contains("unit") &&
      breadth.contains("value") && breadth.at("value").is_number()) {
    const auto& unit = breadth.at("unit");
    const auto value = breadth.at("value").get<float>();
    if (unit == "px") {
      return {YGGridTrackTypePoints, value};
    } else if (unit == "pct") {
      return {YGGridTrackTypePercent, value};
    } else if (unit == "fr") {
      return {YGGridTrackTypeFr, value};
    }
  }
  throw std::invalid_argument(
      "Unsupported track size " + breadth.dump() + " in " + key +
      ". Use \"auto\", \"max-content\" or {\"unit\": \"px\" | \"pct\" | "
      "\"fr\", \"value\": <number>}.");
}

// A track list is an array of breadths, {"minmax": {"min": <breadth>, "max":
// <breadth>}} and {"fit-content": {"unit": "px", "value": <number>}}. One
// element of a template list may be {"repeat": "auto-fill" | "auto-fit",
// "tracks": [...]}.
static void setGridTrackList(
    YGNodeRef node,
    const std::string& key,
    const json& list,
    decltype(YGNodeStyleSetGridTemplateColumnsCount)* setCount,
    decltype(YGNodeStyleSetGridTemplateColumn)* setTrack,
    decltype(YGNodeStyleSetGridTemplateColumnMinMax)* setMinMax,
    decltype(YGNodeStyleSetGridTemplateColumnsAutoRepeat)* setAutoRepeat) {
  if (!list.is_array()) {
    throw std::invalid_argument(
        key + " must be an array of tracks, not " + list.dump() + ".");
  }
  std::vector<json> tracks;
  std::optional<YGGridAutoRepeat> autoRepeat;
  size_t repeatStart = 0;
  size_t repeatCount = 0;
  for (const auto& track : list) {
    if (!track.is_object() || !track.contains("repeat")) {
      tracks.push_back(track);
      continue;
    }
    const auto& type = track.at("repeat");
    if (setAutoRepeat == nullptr || autoRepeat.has_value() ||
        (type != "auto-fill" && type != "auto-fit") ||
        !track.contains("tracks") || !track.at("tracks").is_array()) {
      throw std::invalid_argument(
          "Unsupported repeat " + track.dump() + " in " + key +
          ". A template track list may have one {\"repeat\": \"auto-fill\" | "
          "\"auto-fit\", \"tracks\": [...]}.");
    }
    autoRepeat = type == "auto-fill" ? YGGridAutoRepeatAutoFill
                                     : YGGridAutoRepeatAutoFit;
    repeatStart = tracks.size();
    repeatCount = track.at("tracks").size();
    for (const auto& repeated : track.at("tracks")) {
      tracks.push_back(repeated);
    }
  }

  setCount(node, tracks.size());
  for (size_t index = 0; index < tracks.size(); index++) {
    const auto& track = tracks[index];
    if (track.is_object() && track.contains("minmax")) {
      const auto& minmax = track.at("minmax");
      const auto min =
          gridTrackBreadthFromJson(key, gridFieldFromJson(key, minmax, "min"));
      const auto max =
          gridTrackBreadthFromJson(key, gridFieldFromJson(key, minmax, "max"));
      setMinMax(node, index, min.type, min.value, max.type, max.value);
    } else if (track.is_object() && track.contains("fit-content")) {
      const auto limit = gridTrackBreadthFromJson(key, track.at("fit-content"));
      if (limit.type != YGGridTrackTypePoints) {
        throw std::invalid_argument(
            "The fit-content() limit " + track.dump() + " in " + key +
            " must be in px.");
      }
      setTrack(node, index, YGGridTrackTypeFitContent, limit.value);
    } else {
      const auto breadth = gridTrackBreadthFromJson(key, track);
      setTrack(node, index, breadth.type, breadth.value);
    }
  }
  if (autoRepeat.has_value()) {
    setAutoRepeat(node, *autoRepeat, repeatStart, repeatCount);
  }
}

// Reads a JSON integer that fits the C API's int, rather than letting the JSON
// library round a fraction or wrap a large number
static int gridIntegerFromJson(const std::string& key, const json& number) {
  constexpr auto min = std::numeric_limits<int>::min();
  constexpr auto max = std::numeric_limits<int>::max();
  if (number.is_number_unsigned()) {
    if (number.get<uint64_t>() <= static_cast<uint64_t>(max)) {
      return static_cast<int>(number.get<uint64_t>());
    }
  } else if (number.is_number_integer()) {
    const auto value = number.get<int64_t>();
    if (value >= min && value <= max) {
      return static_cast<int>(value);
    }
  }
  throw std::invalid_argument(
      key + " has " + number.dump() + " where it needs an integer from " +
      std::to_string(min) + " to " + std::to_string(max) + ".");
}

// A line is "auto", a line number or {"span": <count>}
static void setGridLine(
    YGNodeRef node,
    const std::string& key,
    const json& line,
    decltype(YGNodeStyleSetGridColumnStart)* setLine,
    decltype(YGNodeStyleSetGridColumnStartSpan)* setSpan,
    decltype(YGNodeStyleSetGridColumnStartAuto)* setAuto) {
  if (line == "auto") {
    setAuto(node);
  } else if (line.is_number()) {
    setLine(node, gridIntegerFromJson(key, line));
  } else if (line.is_object() && line.size() == 1 && line.contains("span")) {
    setSpan(node, gridIntegerFromJson(key, line.at("span")));
  } else {
    throw std::invalid_argument(
        key + " must be \"auto\", an integer or {\"span\": <integer>}, not " +
        line.dump() + ".");
  }
}

static YGGridAutoFlow gridAutoFlowFromString(const std::string& str) {
  if (str == "row") {
    return YGGridAutoFlowRow;
  } else if (str == "row-dense") {
    return YGGridAutoFlowRowDense;
  } else if (str == "column") {
    return YGGridAutoFlowColumn;
  } else if (str == "column-dense") {
    return YGGridAutoFlowColumnDense;
  } else {
    throw std::invalid_argument(invalidArgumentMessage(str, "YGGridAutoFlow"));
  }
}

// The template's size and its named areas, as the C API takes them:
// {"rows": <count>, "columns": <count>, "areas": [{"name": <name>,
// "row-start": <line>, "row-end": <line>, "column-start": <line>,
// "column-end": <line>}]}. The C API leaves it to the caller to keep each area
// within the template. A capture's template has at most 10000 tracks per axis,
// the range css-grid-1 §5.4 asks implementations to support, so that the lines
// placement derives from its size stay far from the int limits.
static void setGridTemplateAreas(YGNodeRef node, const json& areasTemplate) {
  const std::string key = "grid-template-areas";
  constexpr int maxTrackCount = 10000;
  const auto rows = gridIntegerFromJson(
      key + " rows", gridFieldFromJson(key, areasTemplate, "rows"));
  const auto columns = gridIntegerFromJson(
      key + " columns", gridFieldFromJson(key, areasTemplate, "columns"));
  const auto& areas = gridFieldFromJson(key, areasTemplate, "areas");
  if (rows < 0 || columns < 0 || rows > maxTrackCount ||
      columns > maxTrackCount || !areas.is_array()) {
    throw std::invalid_argument(
        key + " needs 0 to " + std::to_string(maxTrackCount) +
        " rows and columns and an array of areas, not " + areasTemplate.dump() +
        ".");
  }
  // Lines are numbered from 1, so the last line of n tracks is n + 1
  const auto spans = [](int start, int end, int trackCount) {
    return start >= 1 && start < end && end <= trackCount + 1;
  };
  YGNodeStyleSetGridTemplateAreasCount(node, rows, columns, areas.size());
  for (size_t index = 0; index < areas.size(); index++) {
    const auto& area = areas[index];
    const auto line = [&](const std::string& field) {
      return gridIntegerFromJson(
          key + " " + field, gridFieldFromJson(key, area, field));
    };
    const auto rowStart = line("row-start");
    const auto rowEnd = line("row-end");
    const auto columnStart = line("column-start");
    const auto columnEnd = line("column-end");
    if (!spans(rowStart, rowEnd, rows) ||
        !spans(columnStart, columnEnd, columns)) {
      throw std::invalid_argument(
          "The area " + area.dump() + " in " + key +
          " must lie within the template's " + std::to_string(rows) +
          " rows and " + std::to_string(columns) +
          " columns, with each end after its start.");
    }
    YGNodeStyleSetGridTemplateArea(
        node,
        index,
        gridFieldFromJson(key, area, "name").get<std::string>().c_str(),
        rowStart,
        rowEnd,
        columnStart,
        columnEnd);
  }
}

void setGridStyleFromJson(
    YGNodeRef node,
    const std::string& key,
    const json& value) {
  if (key == "grid-template-columns") {
    setGridTrackList(
        node,
        key,
        value,
        YGNodeStyleSetGridTemplateColumnsCount,
        YGNodeStyleSetGridTemplateColumn,
        YGNodeStyleSetGridTemplateColumnMinMax,
        YGNodeStyleSetGridTemplateColumnsAutoRepeat);
  } else if (key == "grid-template-rows") {
    setGridTrackList(
        node,
        key,
        value,
        YGNodeStyleSetGridTemplateRowsCount,
        YGNodeStyleSetGridTemplateRow,
        YGNodeStyleSetGridTemplateRowMinMax,
        YGNodeStyleSetGridTemplateRowsAutoRepeat);
  } else if (key == "grid-auto-columns") {
    setGridTrackList(
        node,
        key,
        value,
        YGNodeStyleSetGridAutoColumnsCount,
        YGNodeStyleSetGridAutoColumn,
        YGNodeStyleSetGridAutoColumnMinMax,
        nullptr);
  } else if (key == "grid-auto-rows") {
    setGridTrackList(
        node,
        key,
        value,
        YGNodeStyleSetGridAutoRowsCount,
        YGNodeStyleSetGridAutoRow,
        YGNodeStyleSetGridAutoRowMinMax,
        nullptr);
  } else if (key == "grid-auto-flow") {
    YGNodeStyleSetGridAutoFlow(node, gridAutoFlowFromString(value));
  } else if (key == "grid-template-areas") {
    setGridTemplateAreas(node, value);
  } else if (key == "grid-area") {
    YGNodeStyleSetGridArea(node, value.get<std::string>().c_str());
  } else if (key == "grid-column-start") {
    setGridLine(
        node,
        key,
        value,
        YGNodeStyleSetGridColumnStart,
        YGNodeStyleSetGridColumnStartSpan,
        YGNodeStyleSetGridColumnStartAuto);
  } else if (key == "grid-column-end") {
    setGridLine(
        node,
        key,
        value,
        YGNodeStyleSetGridColumnEnd,
        YGNodeStyleSetGridColumnEndSpan,
        YGNodeStyleSetGridColumnEndAuto);
  } else if (key == "grid-row-start") {
    setGridLine(
        node,
        key,
        value,
        YGNodeStyleSetGridRowStart,
        YGNodeStyleSetGridRowStartSpan,
        YGNodeStyleSetGridRowStartAuto);
  } else if (key == "grid-row-end") {
    setGridLine(
        node,
        key,
        value,
        YGNodeStyleSetGridRowEnd,
        YGNodeStyleSetGridRowEndSpan,
        YGNodeStyleSetGridRowEndAuto);
  } else if (key == "justify-items") {
    YGNodeStyleSetJustifyItems(node, justifyContentFromString(value));
  } else if (key == "justify-self") {
    YGNodeStyleSetJustifySelf(node, justifyContentFromString(value));
  }
}

} // namespace facebook::yoga
