/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// The arrays' element types in the fast path (see FastPath.cpp).

#pragma once

#include <cstdint>
#include <limits>

namespace facebook::yoga::fastpath {

struct float2 {
  float x = 0.0f;
  float y = 0.0f;
  float& operator[](uint32_t i) {
    return i != 0 ? y : x;
  }
  float operator[](uint32_t i) const {
    return i != 0 ? y : x;
  }
};

struct float4 {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
  float w = 0.0f;
};

enum : uint32_t {
  GL_ROW = 0,
  GL_COLUMN = 1,
  GL_ROW_REVERSE = 2,
  GL_COLUMN_REVERSE = 3
};
enum : uint32_t {
  GL_JUSTIFY_START = 0,
  GL_JUSTIFY_CENTER = 1,
  GL_JUSTIFY_END = 2,
  GL_JUSTIFY_SPACE_BETWEEN = 3,
  GL_JUSTIFY_SPACE_AROUND = 4,
  GL_JUSTIFY_SPACE_EVENLY = 5
};
enum : uint32_t {
  GL_ALIGN_AUTO = 0,
  GL_ALIGN_START = 1,
  GL_ALIGN_CENTER = 2,
  GL_ALIGN_END = 3,
  GL_ALIGN_STRETCH = 4
};

constexpr float GL_MAX_UNDEF = std::numeric_limits<float>::infinity();
constexpr float GL_MIN_UNDEF = -GL_MAX_UNDEF;
constexpr uint32_t GL_FLAG_HIDDEN = 1u << 11; // display:none
constexpr uint32_t GL_FLAG_ABSOLUTE = 1u << 12;
constexpr uint32_t GL_FLAG_OUT_OF_FLOW = GL_FLAG_HIDDEN | GL_FLAG_ABSOLUTE;
constexpr uint32_t GL_FLAG_SCROLL = 1u << 13;
// Percentages are not in the packed values: they are resolved where they are
// used, against the size that the regular algorithm uses there.
constexpr uint32_t GL_FLAG_PERCENT_SIZE = 1u << 14;
constexpr uint32_t GL_FLAG_PERCENT_BOUNDS = 1u << 15;
constexpr uint32_t GL_FLAG_AUTO_MARGIN = 1u
    << 16; // << left, top, right, bottom
constexpr uint32_t GL_FLAG_AUTO_MARGINS = 15u << 16;
constexpr uint32_t GL_FLAG_INSETS = 1u << 20;
// LayoutResults caches depend on the owner's size.
constexpr uint32_t GL_FLAG_OWNER_WIDTH = 1u << 21;
constexpr uint32_t GL_FLAG_OWNER_HEIGHT = 1u << 22;

// Resolved style of a node. Per axis: 0 horizontal, 1 vertical; margin and
// padding: left, top, right, bottom. auto and undefined are size, basis < 0,
// minv = GL_MIN_UNDEF and maxv = GL_MAX_UNDEF.
// flags: [0:2) direction, [2:5) justify, [5:8) align items, [8:11) align self
struct GLPacked {
  float size[2];
  float minv[2];
  float maxv[2];
  float basis;
  float grow;
  float shrink;
  float gap; // along the main axis
  float margin[4];
  float padding[4]; // with the border
  float marginSum[2], paddingSum[2]; // per axis
  uint32_t flags;
  // Nodes without children: padding + border per axis, summed in the order
  // measureNodeWithMeasureFunc and measureNodeWithoutChildren sum them.
  float leafPb[2];
  // Yoga's computedFlexBasis, < 0 if undefined.
  float kept;
};

inline uint32_t gl_dir(uint32_t f) {
  return f & 3u;
}
inline uint32_t gl_justify(uint32_t f) {
  return (f >> 2) & 7u;
}
inline uint32_t gl_align_items(uint32_t f) {
  return (f >> 5) & 7u;
}
inline uint32_t gl_align_self(uint32_t f) {
  return (f >> 8) & 7u;
}
inline bool gl_hidden(uint32_t f) {
  return (f & GL_FLAG_HIDDEN) != 0u;
}
inline float gl_pb(const GLPacked& s, uint32_t a) {
  return s.paddingSum[a];
}
inline float gl_mg(const GLPacked& s, uint32_t a) {
  return s.marginSum[a];
}

} // namespace facebook::yoga::fastpath
