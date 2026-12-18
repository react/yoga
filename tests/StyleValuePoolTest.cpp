/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/style/StyleValuePool.h>
#include <array>
#include <limits>

namespace facebook::yoga {

TEST(StyleValuePool, undefined_at_init) {
  StyleValuePool pool;
  StyleValueHandle handle;

  EXPECT_TRUE(handle.isUndefined());
  EXPECT_FALSE(handle.isDefined());
  EXPECT_EQ(pool.getLength(handle), StyleLength::undefined());
  EXPECT_EQ(pool.getNumber(handle), FloatOptional{});
}

TEST(StyleValuePool, auto_at_init) {
  StyleValuePool pool;
  auto handle = StyleValueHandle::ofAuto();

  EXPECT_TRUE(handle.isAuto());
  EXPECT_EQ(pool.getLength(handle), StyleLength::ofAuto());
}

TEST(StyleValuePool, store_small_int_points) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, StyleLength::points(10));

  EXPECT_EQ(pool.getLength(handle), StyleLength::points(10));
}

TEST(StyleValuePool, store_small_negative_int_points) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, StyleLength::points(-10));

  EXPECT_EQ(pool.getLength(handle), StyleLength::points(-10));
}

TEST(StyleValuePool, store_small_int_percent) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, StyleLength::percent(10));

  EXPECT_EQ(pool.getLength(handle), StyleLength::percent(10));
}

TEST(StyleValuePool, store_large_int_percent) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, StyleLength::percent(262144));

  EXPECT_EQ(pool.getLength(handle), StyleLength::percent(262144));
}

TEST(StyleValuePool, store_large_int_after_small_int) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, StyleLength::percent(10));
  pool.store(handle, StyleLength::percent(262144));

  EXPECT_EQ(pool.getLength(handle), StyleLength::percent(262144));
}

TEST(StyleValuePool, store_small_int_after_large_int) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, StyleLength::percent(262144));
  pool.store(handle, StyleLength::percent(10));

  EXPECT_EQ(pool.getLength(handle), StyleLength::percent(10));
}

TEST(StyleValuePool, store_small_int_number) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, FloatOptional{10.0f});

  EXPECT_EQ(pool.getNumber(handle), FloatOptional{10.0f});
}

TEST(StyleValuePool, store_undefined) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, StyleLength::undefined());

  EXPECT_TRUE(handle.isUndefined());
  EXPECT_FALSE(handle.isDefined());
  EXPECT_EQ(pool.getLength(handle), StyleLength::undefined());
}

TEST(StyleValuePool, store_undefined_after_small_int) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, StyleLength::points(10));
  pool.store(handle, StyleLength::undefined());

  EXPECT_TRUE(handle.isUndefined());
  EXPECT_FALSE(handle.isDefined());
  EXPECT_EQ(pool.getLength(handle), StyleLength::undefined());
}

TEST(StyleValuePool, store_undefined_after_large_int) {
  StyleValuePool pool;
  StyleValueHandle handle;

  pool.store(handle, StyleLength::points(262144));
  pool.store(handle, StyleLength::undefined());

  EXPECT_TRUE(handle.isUndefined());
  EXPECT_FALSE(handle.isDefined());
  EXPECT_EQ(pool.getLength(handle), StyleLength::undefined());
}

TEST(StyleValuePool, store_keywords) {
  StyleValuePool pool;
  StyleValueHandle handleMaxContent;
  StyleValueHandle handleFitContent;
  StyleValueHandle handleStretch;

  pool.store(handleMaxContent, StyleSizeLength::ofMaxContent());
  pool.store(handleFitContent, StyleSizeLength::ofFitContent());
  pool.store(handleStretch, StyleSizeLength::ofStretch());

  EXPECT_EQ(pool.getSize(handleMaxContent), StyleSizeLength::ofMaxContent());
  EXPECT_EQ(pool.getSize(handleFitContent), StyleSizeLength::ofFitContent());
  EXPECT_EQ(pool.getSize(handleStretch), StyleSizeLength::ofStretch());
}

TEST(StyleValuePool, store_keywords_after_large_int) {
  StyleValuePool pool;
  std::array<StyleValueHandle, 4> handles;

  // Each handle takes its own pool slot, from 0 to 3
  for (auto& handle : handles) {
    pool.store(handle, StyleSizeLength::points(262144));
  }

  for (auto keyword :
       {StyleSizeLength::ofMaxContent(),
        StyleSizeLength::ofFitContent(),
        StyleSizeLength::ofStretch()}) {
    for (auto& handle : handles) {
      pool.store(handle, keyword);
      EXPECT_EQ(pool.getSize(handle), keyword);
    }
  }
}

TEST(StyleValuePool, store_large_int_and_keyword_repeatedly) {
  StyleValuePool pool;
  StyleValueHandle handle;

  // The handle keeps its pool slot, so the pool must not grow on each store
  for (int i = 0; i < 5000; i++) {
    pool.store(handle, StyleSizeLength::points(262144));
    pool.store(handle, StyleSizeLength::ofMaxContent());
  }
  pool.store(handle, StyleSizeLength::points(262144));

  EXPECT_EQ(pool.getSize(handle), StyleSizeLength::points(262144));
}

TEST(StyleValuePool, store_calc) {
  StyleValuePool pool;
  std::array<StyleValueHandle, 3> handles;

  // More calcs than the inline buffer holds, so one lives in the overflow
  for (size_t i = 0; i < handles.size(); i++) {
    pool.store(
        handles[i], StyleLength::calc(1.5f + static_cast<float>(i), -50));
  }

  for (size_t i = 0; i < handles.size(); i++) {
    EXPECT_TRUE(handles[i].isCalc());
    EXPECT_TRUE(handles[i].hasPercentage());
    EXPECT_EQ(
        pool.getLength(handles[i]),
        StyleLength::calc(1.5f + static_cast<float>(i), -50));
    EXPECT_EQ(
        pool.getSize(handles[i]),
        StyleSizeLength::calc(1.5f + static_cast<float>(i), -50));
  }
}

TEST(StyleValuePool, store_calc_and_narrower_values_repeatedly) {
  StyleValuePool pool;
  StyleValueHandle handle;

  // A calc takes two chunks where a number or keyword takes one. The handle
  // moves from its one-chunk slot to a wide one once and keeps it, so the pool
  // must not grow on each store; the buffer asserts if it does.
  pool.store(handle, StyleSizeLength::points(2.5f));
  for (int i = 0; i < 5000; i++) {
    pool.store(handle, StyleSizeLength::calc(1.5f, 50));
    EXPECT_EQ(pool.getSize(handle), StyleSizeLength::calc(1.5f, 50));
    pool.store(handle, StyleSizeLength::points(2.5f));
    EXPECT_EQ(pool.getSize(handle), StyleSizeLength::points(2.5f));
    pool.store(handle, StyleSizeLength::ofMaxContent());
    EXPECT_EQ(pool.getSize(handle), StyleSizeLength::ofMaxContent());
  }
}

TEST(StyleValuePool, store_values_outside_int32_range) {
  const auto max = std::numeric_limits<float>::max();
  for (const float value : {2147483648.0f, -4294967296.0f, max, -max}) {
    StyleValuePool pool;
    StyleValueHandle lengthHandle;
    StyleValueHandle sizeHandle;
    StyleValueHandle numberHandle;

    pool.store(lengthHandle, StyleLength::points(value));
    pool.store(sizeHandle, StyleSizeLength::percent(value));
    pool.store(numberHandle, FloatOptional{value});

    EXPECT_EQ(pool.getLength(lengthHandle), StyleLength::points(value));
    EXPECT_EQ(pool.getSize(sizeHandle), StyleSizeLength::percent(value));
    EXPECT_EQ(pool.getNumber(numberHandle), FloatOptional{value});
  }
}

TEST(StyleValuePool, store_infinite_numbers) {
  const auto infinity = std::numeric_limits<float>::infinity();
  for (const float value : {infinity, -infinity}) {
    StyleValuePool pool;
    StyleValueHandle handle;

    pool.store(handle, FloatOptional{value});

    EXPECT_EQ(pool.getNumber(handle), FloatOptional{value});
  }
}

} // namespace facebook::yoga
