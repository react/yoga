#!/usr/bin/env fbpython
# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# This source code is licensed under the MIT license found in the
# LICENSE file in the root directory of this source tree.

import os

ENUMS = {
    "Direction": ["Inherit", "LTR", "RTL"],
    "Unit": [
        "Undefined",
        "Point",
        "Percent",
        "Auto",
        "MaxContent",
        "FitContent",
        "Stretch",
    ],
    "FlexDirection": ["Column", "ColumnReverse", "Row", "RowReverse"],
    "Justify": [
        "Auto",
        "FlexStart",
        "Center",
        "FlexEnd",
        "SpaceBetween",
        "SpaceAround",
        "SpaceEvenly",
        "Stretch",
        "Start",
        "End",
    ],
    "Overflow": ["Visible", "Hidden", "Scroll", "Clip"],
    "Align": [
        "Auto",
        "FlexStart",
        "Center",
        "FlexEnd",
        "Stretch",
        "Baseline",
        "SpaceBetween",
        "SpaceAround",
        "SpaceEvenly",
        "Start",
        "End",
    ],
    "PositionType": ["Static", "Relative", "Absolute"],
    "Display": ["Flex", "None", "Contents", "Grid", "GridLanes"],
    "Wrap": ["NoWrap", "Wrap", "WrapReverse"],
    "BoxSizing": ["BorderBox", "ContentBox"],
    "MeasureMode": ["Undefined", "Exactly", "AtMost"],
    "Dimension": ["Width", "Height"],
    "Edge": [
        "Left",
        "Top",
        "Right",
        "Bottom",
        "Start",
        "End",
        "Horizontal",
        "Vertical",
        "All",
    ],
    "NodeType": ["Default", "Text"],
    "LogLevel": ["Error", "Warn", "Info", "Debug", "Verbose", "Fatal"],
    "ExperimentalFeature": [
        # Mimic web flex-basis behavior (experiment may be broken)
        "WebFlexBasis",
        # Fix flex basis computation to not apply FitContent constraint in the
        # main axis for non-measure container nodes
        "FixFlexBasisFitContent",
        # Lay out `display: grid-lanes` as css-grid-3, an Editor's Draft,
        # describes. Without it the value lays out as `display: flex`, except
        # that in a column `align-items: baseline` is not treated as
        # `flex-start`.
        "GridLanes",
    ],
    "Gutter": ["Column", "Row", "All"],
    "GridTrackType": [
        "Auto",
        "Points",
        "Percent",
        "Fr",
        "Minmax",
        "MaxContent",
        # Takes the limit, in points
        "FitContent",
    ],
    "GridAutoFlow": ["Row", "RowDense", "Column", "ColumnDense"],
    "GridAutoRepeat": ["None", "AutoFill", "AutoFit"],
    # Known incorrect behavior which can be enabled for compatibility
    "Errata": [
        # Default: Standards conformant mode
        ("None", 0),
        # Allows main-axis flex basis to be stretched without flexGrow being
        # set (previously referred to as "UseLegacyStretchBehaviour")
        ("StretchFlexBasis", 1 << 0),
        # Absolute position in a given axis will be relative to the padding
        # edge of the parent container instead of the content edge when a
        # specific inset (top/bottom/left/right) is not set.
        ("AbsolutePositionWithoutInsetsExcludesPadding", 1 << 1),
        # Absolute nodes will resolve percentages against the inner size of
        # their containing node, not the padding box
        ("AbsolutePercentAgainstInnerSize", 1 << 2),
        # Treat main-axis `min-{width,height}: undefined` as "no floor"
        # instead of the CSS §4.5 automatic minimum (which derives a
        # content-based floor from the item's min-content size). Set by
        # default on new configs to preserve pre-§4.5 Yoga shrink behavior.
        # Clear this bit to opt into the spec-correct CSS §4.5 floor.
        ("MinSizeUndefinedInsteadOfAuto", 1 << 3),
        # In the first free-space distribution pass, size each item against
        # the running flex totals, which shrink as earlier items freeze,
        # rather than against the totals captured before the pass began. This
        # inflates the share offered to later items so they freeze
        # spuriously, and makes the pass depend on child order. Set by
        # default on new configs to preserve the pre-fix geometry. Clear this
        # bit to opt into the spec-correct single distribution.
        ("FlexFirstPassUsesRunningTotals", 1 << 4),
        # Keep a row that is sized to fit its content at its max-content
        # width when that is wider than the space available, so its items
        # overflow instead of shrinking. Set by default on new configs to
        # preserve existing layouts. Clear this bit to give the row the
        # available width, or its min-content width if that is larger, and
        # shrink its items to fit (CSS Sizing 3 §2.1). A row that is an item of
        # a row then has its max-content width as its flex base size.
        ("FitContentRowKeepsMaxContentWidth", 1 << 5),
        # Resolve a child's percentage height, min-height, max-height or
        # column flex basis against the height available to its owner even
        # when the owner's height is indefinite, where CSS has the percentage
        # behave as `auto` (CSS 2.1 §10.5, §10.7). The owner's config decides. Set by
        # default on new configs to preserve the previous geometry. Clear this
        # bit to resolve these percentages only against a definite height.
        ("PercentHeightAgainstIndefiniteOwner", 1 << 6),
        # Grow and shrink every flex item from its flex basis clamped by its
        # minimum and maximum main sizes, where CSS starts an item that can
        # flex from its unclamped flex base size and applies the minimum and
        # maximum to the result (css-flexbox-1 §9.7). Set by default on new
        # configs to preserve the previous geometry. Clear this bit to flex
        # from the flex base size.
        ("FlexFromClampedFlexBasis", 1 << 8),
        # Leave the percentage widths, margins, paddings and offsets of the
        # children of a box sized by its content unresolved, or resolved against
        # the width available to the box, instead of against the width its
        # content gives it (CSS Sizing 3 §5.2.1). Set by default on new configs
        # to preserve existing layouts. Clearing it currently fixes a root that
        # has no definite width: it is measured first and then laid out at that
        # width.
        ("ContentSizedPercentWidthUnresolved", 1 << 9),
        # Resolve the percentages in a flex item's minimum and maximum main
        # sizes against the size of its container's owner, where CSS resolves
        # them against the container (CSS 2.1 §10.4, §10.7). Set by default on
        # new configs to preserve the previous geometry. Clear this bit to
        # resolve them against the container.
        ("FlexItemPercentMinMaxAgainstContainerOwner", 1 << 7),
        # Transfer a flex item's aspect ratio using its border box for either box
        # sizing mode. Set by default to preserve existing layouts.
        ("FlexAspectRatioUsesBorderBox", 1 << 10),
        # Let the flex item's aspect ratio override definite and stretched cross
        # sizes. Set by default to preserve existing layouts.
        ("FlexAspectRatioOverridesCrossSize", 1 << 11),
        # Keep Yoga's legacy distribution of free space, which floors a line's
        # total grow factor to one, and the zero flex basis of a sole flexible
        # item in a container with an exact main size. CSS gives the items that
        # can still flex only the fraction of the initial free space that their
        # flex factors give when those sum below one (css-flexbox-1 §9.7). Set
        # by default on new configs to preserve existing layouts. Clear this bit
        # to apply that fraction in each distribution pass, with the first pass
        # dividing by one snapshot of the line's totals.
        ("FlexFactorSumBelowOneIgnored", 1 << 12),
        # Weight the flex shrink factors of a line's items by their flex bases
        # including padding and border, where CSS weights them by the inner flex
        # base sizes (css-flexbox-1 §9.7). Set by default on new configs to
        # preserve existing layouts. Clear this bit to leave out padding and
        # border. On a line that then shrinks an item with padding or border in
        # the main axis, the first distribution pass divides by one snapshot of
        # the line's total, and the second keeps the items that the first froze
        # at their bounds.
        ("FlexShrinkUsesBorderBox", 1 << 13),
        # Enable all incorrect behavior (preserve compatibility)
        ("All", 0x7FFFFFFF),
        # Enable all errata except for "StretchFlexBasis" (Defaults behavior
        # before Yoga 2.0)
        ("Classic", 0x7FFFFFFF & (~(1 << 0))),
    ],
}

# Temporary filter enums to not upgrade all enums at once
KOTLIN_ENUM_NAMES = {
    "Direction",
    "Align",
    "BoxSizing",
    "Dimension",
    "Display",
    "Edge",
    "Errata",
    "ExperimentalFeature",
    "FlexDirection",
    "GridAutoFlow",
    "GridAutoRepeat",
    "GridTrackType",
    "Gutter",
    "Justify",
    "LogLevel",
    "MeasureMode",
    "NodeType",
    "Overflow",
    "PositionType",
    "Unit",
    "Wrap",
}

ENUMS_KOTLIN = {name: ENUMS[name] for name in KOTLIN_ENUM_NAMES}
ENUMS_JAVA = {
    name: values for name, values in ENUMS.items() if name not in KOTLIN_ENUM_NAMES
}

DO_NOT_STRIP = ["LogLevel"]

BITSET_ENUMS = ["Errata"]


def get_license(ext):
    return f"""{"/**" if ext == "js" else "/*"}
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// @{"generated"} by enums.py
{"// clang-format off" if ext == "cpp" else ""}
"""


def _format_name(symbol, delimiter=None, transform=None):
    symbol = str(symbol)
    out = ""
    for i in range(0, len(symbol)):
        c = symbol[i]
        if str.istitle(c) and i != 0 and not str.istitle(symbol[i - 1]):
            out += delimiter or ""
        if transform is None:
            out += c
        else:
            out += getattr(c, transform)()
    return out


def to_java_upper(symbol):
    return _format_name(symbol, "_", "upper")


def to_kotlin_upper(symbol):
    return _format_name(symbol, "_", "upper")


def to_hyphenated_lower(symbol):
    return _format_name(symbol, "-", "lower")


root = os.path.dirname(os.path.abspath(__file__))

# write out C & Objective-C headers
with open(root + "/yoga/YGEnums.h", "w") as f:
    f.write(get_license("cpp"))
    f.write("#pragma once\n")
    f.write("#include <yoga/YGMacros.h>\n\n")

    f.write("YG_EXTERN_C_BEGIN\n\n")
    items = sorted(ENUMS.items())
    for name, values in items:
        f.write("YG_ENUM_DECL(\n")

        f.write("    YG%s,\n" % name)
        for value in values:
            if isinstance(value, tuple):
                f.write("    YG%s%s = %d" % (name, value[0], value[1]))
            else:
                f.write("    YG%s%s" % (name, value))
            if value == values[-1]:
                f.write(")\n")
            else:
                f.write(",\n")
        if name in BITSET_ENUMS:
            f.write("YG_DEFINE_ENUM_FLAG_OPERATORS(YG%s)\n" % name)
        f.write("\n")
    f.write("YG_EXTERN_C_END\n")

# Write out C++ scoped enums
for name, values in sorted(ENUMS.items()):
    with open(f"{root}/yoga/enums/{name}.h", "w") as f:
        f.write(get_license("cpp"))
        f.write("#pragma once\n\n")

        f.write("#include <cstdint>\n")
        f.write("#include <yoga/YGEnums.h>\n")
        f.write("#include <yoga/enums/YogaEnums.h>\n\n")

        f.write("namespace facebook::yoga {\n\n")

        width = "uint32_t" if name in BITSET_ENUMS else "uint8_t"
        f.write(f"enum class {name} : {width} {{\n")
        for value in values:
            ordinal = value[0] if isinstance(value, tuple) else value
            f.write(f"  {ordinal} = YG{name}{ordinal},\n")
        f.write("};\n\n")

        if name in BITSET_ENUMS:
            f.write(f"YG_DEFINE_ENUM_FLAG_OPERATORS({name})\n\n")
        else:
            f.write("template <>\n")
            f.write(f"constexpr int32_t ordinalCount<{name}>() {{\n")
            f.write(f"  return {len(values)};\n")
            f.write("}\n\n")

        f.write(f"constexpr {name} scopedEnum(YG{name} unscoped) {{\n")
        f.write(f"  return static_cast<{name}>(unscoped);\n")
        f.write("}\n\n")

        f.write(f"constexpr YG{name} unscopedEnum({name} scoped) {{\n")
        f.write(f"  return static_cast<YG{name}>(scoped);\n")
        f.write("}\n\n")

        f.write(f"inline const char* toString({name} e) {{\n")
        f.write(f"  return YG{name}ToString(unscopedEnum(e));\n")
        f.write("}\n\n")

        f.write("} // namespace facebook::yoga\n")

# write out C body for printing
with open(root + "/yoga/YGEnums.cpp", "w") as f:
    f.write(get_license("cpp"))
    f.write("#include <yoga/YGEnums.h>\n\n")
    items = sorted(ENUMS.items())
    for name, values in items:
        f.write("const char* YG%sToString(const YG%s value) {\n" % (name, name))
        f.write("  switch (value) {\n")
        for value in values:
            if isinstance(value, tuple):
                f.write("    case YG%s%s:\n" % (name, value[0]))
                f.write('      return "%s";\n' % to_hyphenated_lower(value[0]))
            else:
                f.write("    case YG%s%s:\n" % (name, value))
                f.write('      return "%s";\n' % to_hyphenated_lower(value))
        f.write("  }\n")
        f.write('  return "unknown";\n')
        f.write("}\n")
        if name != items[-1][0]:
            f.write("\n")

# write out java files
for name, values in sorted(ENUMS_JAVA.items()):
    with open(root + "/java/com/facebook/yoga/Yoga%s.java" % name, "w") as f:
        f.write(get_license("java"))
        f.write("package com.facebook.yoga;\n\n")
        if name in DO_NOT_STRIP:
            f.write("import com.facebook.yoga.annotations.DoNotStrip;\n\n")
            f.write("@DoNotStrip\n")
        f.write("public enum Yoga%s {\n" % name)
        if len(values) > 0:
            for value in values:
                if isinstance(value, tuple):
                    f.write("  %s(%d)" % (to_java_upper(value[0]), value[1]))
                else:
                    f.write("  %s(%d)" % (to_java_upper(value), values.index(value)))
                if values.index(value) is len(values) - 1:
                    f.write(";\n")
                else:
                    f.write(",\n")
        else:
            f.write("__EMPTY(-1);")
        f.write("\n")
        f.write("  private final int mIntValue;\n")
        f.write("\n")
        f.write("  Yoga%s(int intValue) {\n" % name)
        f.write("    mIntValue = intValue;\n")
        f.write("  }\n")
        f.write("\n")
        f.write("  public int intValue() {\n")
        f.write("    return mIntValue;\n")
        f.write("  }\n")
        f.write("\n")
        if name in DO_NOT_STRIP:
            f.write("  @DoNotStrip\n")
        f.write("  public static Yoga%s fromInt(int value) {\n" % name)
        f.write("    switch (value) {\n")
        for value in values:
            if isinstance(value, tuple):
                f.write(
                    "      case %d: return %s;\n" % (value[1], to_java_upper(value[0]))
                )
            else:
                f.write(
                    "      case %d: return %s;\n"
                    % (values.index(value), to_java_upper(value))
                )
        f.write(
            '      default: throw new IllegalArgumentException("Unknown enum value: " + value);\n'
        )
        f.write("    }\n")
        f.write("  }\n")
        f.write("}\n")

# write out Kotlin files
for name, values in sorted(ENUMS_KOTLIN.items()):
    with open(root + "/java/com/facebook/yoga/Yoga%s.kt" % name, "w") as f:
        f.write(get_license("kotlin"))
        f.write("package com.facebook.yoga\n\n")
        if name in DO_NOT_STRIP:
            f.write("import com.facebook.yoga.annotations.DoNotStrip\n\n")
            f.write("@DoNotStrip\n")
        f.write("public enum class Yoga%s(public val intValue: Int) {\n" % name)
        if len(values) > 0:
            for value in values:
                if isinstance(value, tuple):
                    f.write("  %s(%d)" % (to_kotlin_upper(value[0]), value[1]))
                else:
                    f.write("  %s(%d)" % (to_kotlin_upper(value), values.index(value)))
                if values.index(value) is len(values) - 1:
                    f.write(";\n")
                else:
                    f.write(",\n")
        else:
            f.write("__EMPTY(-1);")
        f.write("\n")
        f.write("  public fun intValue(): Int = intValue\n")
        f.write("\n")
        f.write("  public companion object {\n")
        if name in DO_NOT_STRIP:
            f.write("    @DoNotStrip\n")
        f.write("    @JvmStatic\n")
        f.write("    public fun fromInt(value: Int): Yoga%s =\n" % name)
        f.write("        when (value) {\n")
        for value in values:
            if isinstance(value, tuple):
                f.write("          %d -> %s\n" % (value[1], to_kotlin_upper(value[0])))
            else:
                f.write(
                    "          %d -> %s\n"
                    % (values.index(value), to_kotlin_upper(value))
                )
        f.write(
            '          else -> throw IllegalArgumentException("Unknown enum value: $value")\n'
        )
        f.write("        }\n")
        f.write("  }\n")
        f.write("}\n")

# write out TypeScript file
with open(root + "/javascript/src/generated/YGEnums.ts", "w") as f:
    f.write(get_license("js"))
    enums = sorted(ENUMS.items())
    for enum_name, ordinals in enums:
        f.write(f"export enum {enum_name} {{\n")
        for ordinal_index, ordinal in enumerate(ordinals):
            ordinal_name = ordinal[0] if isinstance(ordinal, tuple) else ordinal
            ordinal_value = ordinal[1] if isinstance(ordinal, tuple) else ordinal_index
            f.write(f"  {ordinal_name} = {ordinal_value},\n")

        f.write("}\n\n")

    f.write("const constants = {\n")
    for enum_name, ordinals in enums:
        for ordinal in ordinals:
            ordinal_name = ordinal[0] if isinstance(ordinal, tuple) else ordinal
            ordinal_value = ordinal[1] if isinstance(ordinal, tuple) else ordinal_index
            f.write(
                f"  {to_java_upper(enum_name)}_{to_java_upper(ordinal_name)}: {enum_name}.{ordinal_name},\n"
            )

    f.write("}\n")
    f.write("export default constants")
