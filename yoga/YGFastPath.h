/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

/*
 * Fast path for YGNodeCalculateLayout (enabled by default).
 *
 * YGNodeCalculateLayout first checks whether the whole tree only uses features
 * the fast path supports (see FastPath.cpp). If so it makes the steps of the
 * normal Yoga algorithm on a flattened copy of the tree, which it keeps for the
 * next layout, and writes the results back into the nodes. Otherwise it falls
 * back to the normal Yoga algorithm, with the same results. It also steps aside
 * while layout events have subscribers.
 *
 * Containers that wrap, are a grid or align to the baseline do not stop it: the
 * normal algorithm lays out just these subtrees. Trees whose config has a clone
 * callback (persistent trees) are flattened for one layout only.
 *
 * YGFastPathSetEnabled(false) turns it off for the whole process.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <yoga/YGMacros.h>

YG_EXTERN_C_BEGIN

YG_EXPORT void YGFastPathSetEnabled(bool enabled);
YG_EXPORT bool YGFastPathIsEnabled(void);
// 0 = incremental (default), 1 = write every visited node again, 2 = always
// flatten the tree again.
YG_EXPORT void YGFastPathSetMode(int mode);
// Frees the calling thread's cached state (flattened trees). Trees are laid
// out correctly afterwards; their next fast layout is a cold one.
YG_EXPORT void YGFastPathReleaseCaches(void);
// Number of YGNodeCalculateLayout calls served by the fast path / fallen back.
YG_EXPORT uint64_t YGFastPathHits(void);
YG_EXPORT uint64_t YGFastPathFallbacks(void);
// Number of full re-flattens of the cached tree (cold path).
YG_EXPORT uint64_t YGFastPathRebuilds(void);
// Total time (ns) the fast path spent on layouts that stock Yoga then
// performed.
YG_EXPORT uint64_t YGFastPathFallbackOverheadNs(void);
// Reason of the most recent fallback (static string).
YG_EXPORT const char* YGFastPathLastFallbackReason(void);

YG_EXTERN_C_END
