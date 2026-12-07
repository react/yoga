/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/node/Node.h>

namespace facebook::yoga {

#ifdef __clang__
#define YOGA_NODE_SIZE_TEST_ASAN __has_feature(address_sanitizer)
#else
#define YOGA_NODE_SIZE_TEST_ASAN 0
#endif

// ASan field padding can change object sizes
#if defined(__LP64__) && !YOGA_NODE_SIZE_TEST_ASAN
static_assert(
    sizeof(CachedMeasurement) == 28,
    "CachedMeasurement changed size. Was this intended?");
static_assert(
    sizeof(LayoutResults) == 396,
    "LayoutResults changed size. Was this intended?");
// The debug libstdc++ vector has a different layout
#if !defined(_GLIBCXX_DEBUG)
static_assert(sizeof(Node) == 688, "Node changed size. Was this intended?");
#endif
#endif

#undef YOGA_NODE_SIZE_TEST_ASAN

} // namespace facebook::yoga
