/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// Two-sweep flexbox layout used by the fast path (see FastPath.cpp).
//
// For the supported subset (flex, no wrap, points/auto lengths, no
// percentages, no aspect ratio, no absolute positioning) the two axes are
// independent and Yoga's recursive measure + layout is equivalent to exactly
// two sweeps over the tree:
//
//   1. bottom-up : S(n) = intrinsic (max-content) border-box size per axis,
//                  from the children's S
//   2. top-down  : given a parent's final size, resolve the flexible lengths
//                  of its children (Yoga's two-pass algorithm incl. running
//                  totals), cross sizes, justification and alignment
//
// Nodes are stored in flat arrays; the children of a node occupy a contiguous
// range [first, first + count). The functions below operate on those arrays
// and intentionally mirror the corresponding parts of CalculateLayout.cpp
// (comments reference the Yoga behaviour they reproduce).

#pragma once

#include <cmath>
#include <cstdint>

namespace facebook::yoga::twosweep {

using uint = uint32_t;

struct float2 {
  float x = 0.0f;
  float y = 0.0f;
  float& operator[](uint i) {
    return i != 0 ? y : x;
  }
  float operator[](uint i) const {
    return i != 0 ? y : x;
  }
};

struct float4 {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
  float w = 0.0f;
};

#define GL_DEV
#define GL_INL inline
#define GL_FMAX(a, b) std::fmax((a), (b))
#define GL_FMIN(a, b) std::fmin((a), (b))
#define GL_FABS(a) std::fabs(a)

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

#define GL_MAX_UNDEF 1.0e30f
#define GL_MIN_UNDEF -1.0e30f
// flags bit 11: display:none. A hidden node and its whole subtree get a zero
// layout; A.x of such nodes holds this marker.
#define GL_FLAG_HIDDEN (1u << 11)
#define GL_FLAG_MEASURE (1u << 12) // has a measure function (text)
#define GL_HIDDEN_A -3.0e30f

// GPU-friendly style: no NaNs (fast-math safe). auto/undefined encodings:
//   size/basis < 0 → auto;  min undefined → -1e30;  max undefined → 1e30.
// flags: [0:2) dir, [2:5) justify, [5:8) align_items, [8:11) align_self
struct GLPacked {
  float size[2];
  float minv[2];
  float maxv[2];
  float basis;
  float grow;
  float shrink;
  float gap;
  float margin[4]; // l t r b
  float padding[4]; // l t r b
  uint flags;
  float content[2]; // leaf content size (e.g. measured text); 0 otherwise
  uint _pad;
}; // 88 bytes

GL_INL uint gl_dir(uint f) {
  return f & 3u;
}
GL_INL uint gl_justify(uint f) {
  return (f >> 2) & 7u;
}
GL_INL uint gl_align_items(uint f) {
  return (f >> 5) & 7u;
}
GL_INL uint gl_align_self(uint f) {
  return (f >> 8) & 7u;
}
GL_INL float4 gl_zero4() {
  float4 z;
  z.x = 0.0f;
  z.y = 0.0f;
  z.z = 0.0f;
  z.w = 0.0f;
  return z;
}
GL_INL bool gl_hidden(uint f) {
  return (f & GL_FLAG_HIDDEN) != 0u;
}

// boundAxisWithinMinAndMax: max is checked first and wins over min.
GL_INL float gl_bound_mm(GL_DEV const GLPacked& s, uint a, float v) {
  if (v > s.maxv[a])
    return s.maxv[a];
  if (v < s.minv[a])
    return s.minv[a];
  return v;
}
GL_INL float gl_pb(GL_DEV const GLPacked& s, uint a) {
  return s.padding[a] + s.padding[a + 2];
}
GL_INL float gl_mg(GL_DEV const GLPacked& s, uint a) {
  return s.margin[a] + s.margin[a + 2];
}
GL_INL float gl_bound(GL_DEV const GLPacked& s, uint a, float v) {
  return GL_FMAX(gl_bound_mm(s, a, v), gl_pb(s, a));
}
// gl_bound for Yoga's first flex pass. Without a max size Yoga keeps an
// infinite share infinite, so it equals its proposed size and the item is not
// frozen; gl_bound would clamp it to the 1e30 "no max" sentinel.
GL_INL float gl_bound_share(GL_DEV const GLPacked& s, uint a, float v) {
  if (v > 3.0e38f && s.maxv[a] > 1.0e29f)
    return v;
  return gl_bound(s, a, v);
}
// Yoga calculateAvailableInnerDimension: content-box size from available size.
GL_INL float gl_inner(GL_DEV const GLPacked& s, uint a, float avail) {
  const float pb = gl_pb(s, a);
  const float lo = s.minv[a] > -1.0e29f ? s.minv[a] - pb : 0.0f;
  return GL_FMAX(GL_FMIN(avail - pb, s.maxv[a] - pb), lo);
}
// Flex base size ("computedFlexBasis") of a child along its parent's main axis.
GL_INL float gl_basis(GL_DEV const GLPacked& c, uint a, float S) {
  if (c.basis >= 0.0f)
    return GL_FMAX(c.basis, gl_pb(c, a));
  if (c.size[a] >= 0.0f)
    return GL_FMAX(c.size[a], gl_pb(c, a));
  return S;
}

// Basis as seen by a parent with definite inner sizes (top-down). Yoga treats a
// FitContent measurement of a container with available <= 0 in both axes as a
// fixed size (nodes with a measure function are always measured).
GL_INL float gl_basis_td(
    GL_DEV const GLPacked& c,
    uint ma,
    float S,
    float innerMain,
    float innerCross,
    uint al) {
  if (c.basis >= 0.0f)
    return GL_FMAX(c.basis, gl_pb(c, ma));
  if (c.size[ma] >= 0.0f)
    return GL_FMAX(c.size[ma], gl_pb(c, ma));
  // Yoga measureNodeWithFixedSize: a FitContent measurement with available
  // size <= 0 in both axes is treated as a fixed size.
  const uint ca = 1u - ma;
  const float am = innerMain - gl_mg(c, ma);
  const bool crossFixed =
      c.size[ca] >= 0.0f || al == 4u || innerCross - gl_mg(c, ca) <= 0.0f;
  if (am <= 0.0f && crossFixed && (c.flags & GL_FLAG_MEASURE) == 0u)
    return gl_bound(c, ma, am);
  return S;
}

// ---------------------------------------------------------------------------
// Sweep 1: intrinsic size of node n from its children's intrinsic sizes.
// ---------------------------------------------------------------------------
GL_INL float gl_measure_axis(
    GL_DEV const GLPacked* st,
    GL_DEV const float2* S,
    uint n,
    uint first,
    uint count,
    uint a) {
  GL_DEV const GLPacked& s = st[n];
  if (s.size[a] >= 0.0f)
    return gl_bound(s, a, s.size[a]);
  const uint main = gl_dir(s.flags) & 1u;
  float acc = s.content[a];
  if (a == main && count != 0) {
    // Yoga's fit-content main size is the line's running total from
    // justifyMainAxis, in its order: leading padding+border, then per item
    // the gap (all but the last) and its size with margins (laid-out sizes,
    // floored at their padding+border), then trailing padding+border.
    const bool rev = gl_dir(s.flags) >= 2u;
    acc = s.padding[rev ? a + 2u : a];
    uint last = count;
    for (uint i = count; i-- > 0;) {
      if (!gl_hidden(st[first + i].flags)) {
        last = i;
        break;
      }
    }
    for (uint i = 0; i < count; ++i) {
      GL_DEV const GLPacked& c = st[first + i];
      if (gl_hidden(c.flags))
        continue;
      if (i != last)
        acc += s.gap;
      acc += gl_bound(c, a, gl_basis(c, a, S[first + i][a])) + gl_mg(c, a);
    }
    return gl_bound(s, a, acc + s.padding[rev ? a : a + 2u]);
  } else if (a != main) {
    for (uint i = 0; i < count; ++i) {
      if (gl_hidden(st[first + i].flags))
        continue;
      acc = GL_FMAX(acc, S[first + i][a] + gl_mg(st[first + i], a));
    }
  }
  return gl_bound(s, a, acc + gl_pb(s, a));
}

GL_INL float2 gl_measure(
    GL_DEV const GLPacked* st,
    GL_DEV const float2* S,
    uint n,
    uint first,
    uint count) {
  float2 r;
  r.x = gl_measure_axis(st, S, n, first, count, 0);
  r.y = gl_measure_axis(st, S, n, first, count, 1);
  return r;
}

// ---------------------------------------------------------------------------
// Sweep 2: given parent p's final size (rect[p].zw), lay out its children.
// Writes rect[c] = (x, y, w, h) relative to p's border box.
// Mirrors Yoga's default config (errata: running totals in first pass).
// ---------------------------------------------------------------------------
// A[n] = the size the parent made available to n (Yoga's availableDim minus
// margin). n's inner (content-box) size used to lay out its children derives
// from it (gl_inner), while n's own border-box size is floored at padding.
// mainExact: the parent's main size is exact (Yoga StretchFit) in its final
// layout. Returns true if the children overflow the main axis (hadOverflow).
// snap(c, r) may adjust child c's final size in r (after A[c] is set) before
// it is positioned; the default leaves it as is.
struct GLNoSnap {
  GL_INL void operator()(uint, float4&) const {}
};

template <typename Snap = GLNoSnap>
GL_INL bool gl_layout_children(
    GL_DEV const GLPacked* st,
    GL_DEV const float2* S,
    GL_DEV float2* A,
    GL_DEV float4* rect,
    uint p,
    uint first,
    uint count,
    bool mainExact,
    const Snap& snap = Snap()) {
  if (count == 0)
    return false;
  GL_DEV const GLPacked& s = st[p];
  if (A[p].x == GL_HIDDEN_A) { // inside a display:none subtree
    for (uint i = 0; i < count; ++i) {
      rect[first + i] = gl_zero4();
      float2 h;
      h.x = GL_HIDDEN_A;
      h.y = 0.0f;
      A[first + i] = h;
    }
    return false;
  }
  const uint dir = gl_dir(s.flags);
  const uint ma = dir & 1u;
  const uint ca = 1u - ma;
  const bool rev = dir >= 2u;
  const float4 pr = rect[p];
  const float psz[2] = {pr.z, pr.w};
  const float2 pa = A[p];
  const float innerMain = gl_inner(s, ma, pa[ma]);
  const float innerCross = gl_inner(s, ca, pa[ca]);

  const uint alignItems = gl_align_items(s.flags);
#define GL_ALIGN_OF(c) \
  (gl_align_self((c).flags) != 0u ? gl_align_self((c).flags) : alignItems)
  // Yoga computeFlexBasisForChildren: if the parent's main size is exact and
  // exactly one item is flexible and it can both grow and shrink, its flex
  // basis is 0.
  uint single = 0xffffffffu;
  for (uint i = 0; mainExact && i < count; ++i) {
    GL_DEV const GLPacked& c = st[first + i];
    if (c.grow != 0.0f || c.shrink != 0.0f) {
      if (single != 0xffffffffu || GL_FABS(c.grow) < 1e-4f ||
          GL_FABS(c.shrink) < 1e-4f) {
        single = 0xffffffffu;
        break;
      }
      single = i;
    }
  }
#define GL_BASIS(i, c, Sm) \
  ((i) == single           \
       ? 0.0f              \
       : gl_basis_td(c, ma, Sm, innerMain, innerCross, GL_ALIGN_OF(c)))
  // Pass A: flex bases, consumed size, flex factor totals.
  float consumed = 0.0f, totalGrow = 0.0f, totalShrink = 0.0f;
  uint inflow = 0;
  for (uint i = 0; i < count; ++i) {
    GL_DEV const GLPacked& c = st[first + i];
    if (gl_hidden(c.flags))
      continue;
    // Yoga calculateFlexLine: (basis + margin) + leading gap, per item.
    const float b = GL_BASIS(i, c, S[first + i][ma]);
    consumed +=
        gl_bound_mm(c, ma, b) + gl_mg(c, ma) + (inflow > 0 ? s.gap : 0.0f);
    ++inflow;
    if (c.grow != 0.0f || c.shrink != 0.0f) {
      totalGrow += c.grow;
      totalShrink += -c.shrink * b;
    }
  }
  if (totalGrow > 0.0f && totalGrow < 1.0f)
    totalGrow = 1.0f;
  if (totalShrink > 0.0f && totalShrink < 1.0f)
    totalShrink = 1.0f;
  const float freeSpace = innerMain - consumed;

  // Pass B (Yoga "first pass"): freeze items whose min/max trigger.
  float delta = 0.0f;
  if (freeSpace != 0.0f) {
    for (uint i = 0; i < count; ++i) {
      GL_DEV const GLPacked& c = st[first + i];
      if (gl_hidden(c.flags))
        continue;
      const float b = GL_BASIS(i, c, S[first + i][ma]);
      const float hyp = gl_bound_mm(c, ma, b);
      if (freeSpace < 0.0f) {
        const float sf = -c.shrink * hyp;
        if (sf != 0.0f) {
          const float base = hyp + freeSpace / totalShrink * sf;
          const float bnd = gl_bound_share(c, ma, base);
          if (base != bnd) {
            delta += bnd - hyp;
            totalShrink -= -c.shrink * b;
          }
        }
      } else if (c.grow != 0.0f) {
        const float base = hyp + freeSpace / totalGrow * c.grow;
        const float bnd = gl_bound_share(c, ma, base);
        if (base != bnd) {
          delta += bnd - hyp;
          totalGrow -= c.grow;
        }
      }
    }
  }
  const float free2 = freeSpace - delta;

  // Pass C (Yoga "second pass"): final main sizes; cross sizes.
  float distributed = 0.0f;
  for (uint i = 0; i < count; ++i) {
    GL_DEV const GLPacked& c = st[first + i];
    if (gl_hidden(c.flags)) {
      rect[first + i] = gl_zero4();
      float2 h;
      h.x = GL_HIDDEN_A;
      h.y = 0.0f;
      A[first + i] = h;
      continue;
    }
    const float2 Sc = S[first + i];
    const float b = GL_BASIS(i, c, Sc[ma]);
    const float hyp = gl_bound_mm(c, ma, b);
    float upd = hyp;
    if (free2 < 0.0f) {
      const float sf = -c.shrink * hyp;
      if (sf != 0.0f) {
        const float mag = GL_FABS(totalShrink);
        const float cs = (mag < 1e-6f || totalShrink > 0.0f)
            ? hyp + sf
            : hyp + (free2 / totalShrink) * sf;
        upd = gl_bound(c, ma, cs);
      }
    } else if (free2 > 0.0f && c.grow != 0.0f) {
      upd = gl_bound(c, ma, hyp + free2 / totalGrow * c.grow);
    }
    distributed += upd - hyp;

    const uint al = GL_ALIGN_OF(c);
    float crossSize, crossAvail;
    if (al == 4u && c.size[ca] < 0.0f) {
      crossAvail = innerCross - gl_mg(c, ca);
      crossSize = gl_bound(c, ca, crossAvail);
    } else {
      crossSize = Sc[ca];
      crossAvail = c.size[ca] >= 0.0f ? c.size[ca] : Sc[ca];
    }
    const float mainSize = gl_bound(c, ma, upd);
    float2 araw;
    araw[ma] = upd;
    araw[ca] = crossAvail;
    A[first + i] = araw;
    float4 r;
    r.x = 0.0f;
    r.y = 0.0f;
    r.z = ma == 0u ? mainSize : crossSize;
    r.w = ma == 0u ? crossSize : mainSize;
    snap(first + i, r);
    // Cross position.
    float cpos = s.padding[ca] + c.margin[ca];
    if (al != 4u) {
      const float rem = innerCross - ((ca == 0u ? r.z : r.w) + gl_mg(c, ca));
      if (al == 2u)
        cpos += rem * 0.5f;
      else if (al == 3u)
        cpos += rem;
    }
    if (ca == 0u)
      r.x = cpos;
    else
      r.y = cpos;
    rect[first + i] = r;
  }
  const float remaining = freeSpace - distributed;

  // Justification along the main axis.
  uint justify = gl_justify(s.flags);
  if (remaining < 0.0f && justify >= 3u)
    justify = 0u;
  if (inflow == 0)
    return remaining < 0.0f;
  float leading = 0.0f;
  float between = s.gap;
  if (justify == 1u)
    leading = remaining * 0.5f;
  else if (justify == 2u)
    leading = remaining;
  else if (justify == 3u) {
    if (inflow > 1)
      between += remaining / float(inflow - 1);
  } else if (justify == 5u) {
    leading = remaining / float(inflow + 1);
    between += leading;
  } else if (justify == 4u) {
    leading = 0.5f * remaining / float(inflow);
    between += leading * 2.0f;
  }

  // Main-axis start edge: left/top, or right/bottom for *-reverse.
  const uint se = rev ? ma + 2u : ma;
  float pos = s.padding[se] + leading;
  const float pmain = psz[ma];
  uint placed = 0;
  for (uint i = 0; i < count; ++i) {
    GL_DEV const GLPacked& c = st[first + i];
    if (gl_hidden(c.flags))
      continue;
    float4 r = rect[first + i];
    const float msz = ma == 0u ? r.z : r.w;
    const float off = pos + c.margin[se];
    const float mpos = rev ? pmain - msz - off : off;
    if (ma == 0u)
      r.x = mpos;
    else
      r.y = mpos;
    rect[first + i] = r;
    // Yoga justifyMainAxis order: the gap first, then size with margins.
    if (++placed < inflow)
      pos += between;
    pos += msz + gl_mg(c, ma);
  }
  return remaining < 0.0f;
}

#undef GL_DEV
#undef GL_INL
#undef GL_FMAX
#undef GL_FMIN
#undef GL_FABS

} // namespace facebook::yoga::twosweep
