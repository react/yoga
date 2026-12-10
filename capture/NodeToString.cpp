/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <memory>
#include <vector>

#include <capture/NodeToString.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

using namespace nlohmann;

static void appendFloatIfNotDefault(
    json& j,
    std::string_view key,
    float num,
    float defaultNum) {
  if (num != defaultNum && !YGFloatIsUndefined(num)) {
    j[key] = num;
  }
}

static void
appendIntIfNotDefault(json& j, std::string_view key, int num, int defaultNum) {
  if (num != defaultNum) {
    j[key] = num;
  }
}

static void appendYGValueIfNotDefault(
    json& j,
    std::string_view key,
    const YGValue& value,
    const YGValue& defaultValue) {
  if (value != defaultValue) {
    if (value.unit == YGUnitAuto) {
      j[key] = "auto";
    } else if (value.unit == YGUnitUndefined) {
      j[key] = "undefined";
    } else {
      std::string unit = value.unit == YGUnitPoint ? "px" : "pct";
      j[key]["value"] = value.value;
      j[key]["unit"] = unit;
    }
  }
}

// Writes a calc length as its two terms, which a YGValue cannot hold
template <typename Length>
static void appendLengthIfNotDefault(
    json& j,
    std::string_view key,
    const Length& length,
    const Length& defaultLength) {
  if (length.isCalc()) {
    j[key]["points"] = length.calcPoints();
    j[key]["percent"] = length.calcPercent();
    j[key]["unit"] = "calc";
  } else {
    appendYGValueIfNotDefault(
        j,
        key,
        static_cast<YGValue>(length),
        static_cast<YGValue>(defaultLength));
  }
}

static void appendEnumValueIfNotDefault(
    json& j,
    std::string_view key,
    std::string_view value,
    std::string_view defaultValue) {
  if (value != defaultValue) {
    j[key] = value;
  }
}

static void appendBoolIfNotDefault(
    json& j,
    std::string_view key,
    bool value,
    bool defaultValue) {
  if (value != defaultValue) {
    j[key] = value;
  }
}

template <auto Field>
static void appendEdges(
    json& j,
    const std::string& key,
    const Style& style,
    const Style& defaultStyle) {
  appendLengthIfNotDefault(
      j["style"],
      key + "-left",
      (style.*Field)(Edge::Left),
      (defaultStyle.*Field)(Edge::Left));
  appendLengthIfNotDefault(
      j["style"],
      key + "-right",
      (style.*Field)(Edge::Right),
      (defaultStyle.*Field)(Edge::Right));
  appendLengthIfNotDefault(
      j["style"],
      key + "-top",
      (style.*Field)(Edge::Top),
      (defaultStyle.*Field)(Edge::Top));
  appendLengthIfNotDefault(
      j["style"],
      key + "-bottom",
      (style.*Field)(Edge::Bottom),
      (defaultStyle.*Field)(Edge::Bottom));
  appendLengthIfNotDefault(
      j["style"],
      key + "-all",
      (style.*Field)(Edge::All),
      (defaultStyle.*Field)(Edge::All));
  appendLengthIfNotDefault(
      j["style"],
      key + "-start",
      (style.*Field)(Edge::Start),
      (defaultStyle.*Field)(Edge::Start));
  appendLengthIfNotDefault(
      j["style"],
      key + "-end",
      (style.*Field)(Edge::End),
      (defaultStyle.*Field)(Edge::End));
  appendLengthIfNotDefault(
      j["style"],
      key + "-vertical",
      (style.*Field)(Edge::Vertical),
      (defaultStyle.*Field)(Edge::Vertical));
  appendLengthIfNotDefault(
      j["style"],
      key + "-horizontal",
      (style.*Field)(Edge::Horizontal),
      (defaultStyle.*Field)(Edge::Horizontal));
}

static void serializeMeasureFuncResults(
    json& j,
    std::vector<SerializedMeasureFunc>& measureFuncs) {
  for (auto measureFunc : measureFuncs) {
    j["measure-funcs"].push_back(
        {{"width", measureFunc.inputWidth},
         {"width-mode", YGMeasureModeToString(measureFunc.widthMode)},
         {"height", measureFunc.inputHeight},
         {"height-mode", YGMeasureModeToString(measureFunc.heightMode)},
         {"output-width", measureFunc.outputWidth},
         {"output-height", measureFunc.outputHeight},
         {"duration-ns", measureFunc.durationNs}});
  }
}

static void serializeTreeImpl(
    json& j,
    SerializedMeasureFuncMap& nodesToMeasureFuncs,
    YGNodeRef node,
    PrintOptions options) {
  if ((options & PrintOptions::Layout) == PrintOptions::Layout) {
    j["layout"]["width"] = YGNodeStyleGetWidth(node).value;
    j["layout"]["height"] = YGNodeStyleGetHeight(node).value;
    j["layout"]["top"] = YGNodeStyleGetPosition(node, YGEdgeTop).value;
    j["layout"]["left"] = YGNodeStyleGetPosition(node, YGEdgeLeft).value;
  }
  std::unique_ptr<YGNode, decltype(&YGNodeFree)> defaultNode(
      YGNodeNew(), YGNodeFree);

  if ((options & PrintOptions::Style) == PrintOptions::Style) {
    const Style& style = resolveRef(node)->style();
    const Style& defaultStyle = resolveRef(defaultNode.get())->style();
    appendEnumValueIfNotDefault(
        j["style"],
        "flex-direction",
        YGFlexDirectionToString(YGNodeStyleGetFlexDirection(node)),
        YGFlexDirectionToString(
            YGNodeStyleGetFlexDirection(defaultNode.get())));
    appendEnumValueIfNotDefault(
        j["style"],
        "justify-content",
        YGJustifyToString(YGNodeStyleGetJustifyContent(node)),
        YGJustifyToString(YGNodeStyleGetJustifyContent(defaultNode.get())));
    appendEnumValueIfNotDefault(
        j["style"],
        "align-items",
        YGAlignToString(YGNodeStyleGetAlignItems(node)),
        YGAlignToString(YGNodeStyleGetAlignItems(defaultNode.get())));
    appendEnumValueIfNotDefault(
        j["style"],
        "align-content",
        YGAlignToString(YGNodeStyleGetAlignContent(node)),
        YGAlignToString(YGNodeStyleGetAlignContent(defaultNode.get())));
    appendEnumValueIfNotDefault(
        j["style"],
        "align-self",
        YGAlignToString(YGNodeStyleGetAlignSelf(node)),
        YGAlignToString(YGNodeStyleGetAlignSelf(defaultNode.get())));
    appendEnumValueIfNotDefault(
        j["style"],
        "flex-wrap",
        YGWrapToString(YGNodeStyleGetFlexWrap(node)),
        YGWrapToString(YGNodeStyleGetFlexWrap(defaultNode.get())));
    appendEnumValueIfNotDefault(
        j["style"],
        "overflow",
        YGOverflowToString(YGNodeStyleGetOverflow(node)),
        YGOverflowToString(YGNodeStyleGetOverflow(defaultNode.get())));
    appendEnumValueIfNotDefault(
        j["style"],
        "display",
        YGDisplayToString(YGNodeStyleGetDisplay(node)),
        YGDisplayToString(YGNodeStyleGetDisplay(defaultNode.get())));
    appendEnumValueIfNotDefault(
        j["style"],
        "position-type",
        YGPositionTypeToString(YGNodeStyleGetPositionType(node)),
        YGPositionTypeToString(YGNodeStyleGetPositionType(defaultNode.get())));

    appendFloatIfNotDefault(
        j["style"],
        "flex-grow",
        YGNodeStyleGetFlexGrow(node),
        YGNodeStyleGetFlexGrow(defaultNode.get()));
    appendFloatIfNotDefault(
        j["style"],
        "flex-shrink",
        YGNodeStyleGetFlexShrink(node),
        YGNodeStyleGetFlexShrink(defaultNode.get()));
    appendFloatIfNotDefault(
        j["style"],
        "flex",
        YGNodeStyleGetFlex(node),
        YGNodeStyleGetFlex(defaultNode.get()));
    appendIntIfNotDefault(
        j["style"],
        "order",
        YGNodeStyleGetOrder(node),
        YGNodeStyleGetOrder(defaultNode.get()));
    appendLengthIfNotDefault(
        j["style"], "flex-basis", style.flexBasis(), defaultStyle.flexBasis());

    appendEdges<&Style::margin>(j, "margin", style, defaultStyle);
    appendEdges<&Style::padding>(j, "padding", style, defaultStyle);
    appendEdges<&Style::border>(j, "border", style, defaultStyle);
    appendEdges<&Style::position>(j, "position", style, defaultStyle);

    appendLengthIfNotDefault(
        j["style"],
        "gap",
        style.gap(Gutter::All),
        defaultStyle.gap(Gutter::All));
    appendLengthIfNotDefault(
        j["style"],
        "column-gap",
        style.gap(Gutter::Column),
        defaultStyle.gap(Gutter::Column));
    appendLengthIfNotDefault(
        j["style"],
        "row-gap",
        style.gap(Gutter::Row),
        defaultStyle.gap(Gutter::Row));

    appendLengthIfNotDefault(
        j["style"],
        "width",
        style.dimension(Dimension::Width),
        defaultStyle.dimension(Dimension::Width));
    appendLengthIfNotDefault(
        j["style"],
        "height",
        style.dimension(Dimension::Height),
        defaultStyle.dimension(Dimension::Height));
    appendLengthIfNotDefault(
        j["style"],
        "max-width",
        style.maxDimension(Dimension::Width),
        defaultStyle.maxDimension(Dimension::Width));
    appendLengthIfNotDefault(
        j["style"],
        "max-height",
        style.maxDimension(Dimension::Height),
        defaultStyle.maxDimension(Dimension::Height));
    appendLengthIfNotDefault(
        j["style"],
        "min-width",
        style.minDimension(Dimension::Width),
        defaultStyle.minDimension(Dimension::Width));
    appendLengthIfNotDefault(
        j["style"],
        "min-height",
        style.minDimension(Dimension::Height),
        defaultStyle.minDimension(Dimension::Height));
  }

  if ((options & PrintOptions::Config) == PrintOptions::Config) {
    YGConfigConstRef config = YGNodeGetConfig(node);
    YGConfigConstRef defaultConfig = YGConfigGetDefault();

    appendBoolIfNotDefault(
        j["config"],
        "use-web-defaults",
        YGConfigGetUseWebDefaults(config),
        YGConfigGetUseWebDefaults(defaultConfig));
    appendFloatIfNotDefault(
        j["config"],
        "point-scale-factor",
        YGConfigGetPointScaleFactor(config),
        YGConfigGetPointScaleFactor(defaultConfig));
    YGErrata errata = YGConfigGetErrata(config);
    if (errata == YGErrataNone || errata == YGErrataAll ||
        errata == YGErrataClassic) {
      appendEnumValueIfNotDefault(
          j["config"],
          "errata",
          YGErrataToString(errata),
          YGErrataToString(YGConfigGetErrata(defaultConfig)));
    }

    if (YGConfigIsExperimentalFeatureEnabled(
            config, YGExperimentalFeatureWebFlexBasis) !=
        YGConfigIsExperimentalFeatureEnabled(
            defaultConfig, YGExperimentalFeatureWebFlexBasis)) {
      j["config"]["experimental-features"].push_back(
          YGExperimentalFeatureToString(YGExperimentalFeatureWebFlexBasis));
    }
  }

  if ((options & PrintOptions::Node) == PrintOptions::Node) {
    appendBoolIfNotDefault(
        j["node"],
        "always-forms-containing-block",
        YGNodeGetAlwaysFormsContainingBlock(node),
        YGNodeGetAlwaysFormsContainingBlock(defaultNode.get()));
    if (YGNodeHasMeasureFunc(node)) {
      auto measureFuncIt = nodesToMeasureFuncs.find(node);
      if (measureFuncIt == nodesToMeasureFuncs.end()) {
        j["node"]["measure-funcs"];
      } else {
        serializeMeasureFuncResults(j["node"], measureFuncIt->second);
      }
    }
  }

  const size_t childCount = YGNodeGetChildCount(node);
  if ((options & PrintOptions::Children) == PrintOptions::Children &&
      childCount > 0) {
    for (size_t i = 0; i < childCount; i++) {
      j["children"].push_back({});
      serializeTreeImpl(
          j["children"][i],
          nodesToMeasureFuncs,
          YGNodeGetChild(node, i),
          options);
    }
  }
}

void serializeTree(
    json& j,
    SerializedMeasureFuncMap& nodesToMeasureFuncs,
    YGNodeRef node,
    PrintOptions options) {
  serializeTreeImpl(j["tree"], nodesToMeasureFuncs, node, options);
}

void serializeLayoutInputs(
    json& j,
    float availableWidth,
    float availableHeight,
    YGDirection ownerDirection) {
  j["layout-inputs"] = {
      {"available-width", availableWidth},
      {"available-height", availableHeight},
      {"owner-direction", YGDirectionToString(ownerDirection)},
  };
}

} // namespace facebook::yoga
