/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

/*
 * Two-sweep fast path for YGNodeCalculateLayout (see YGFastPath.h).
 *
 * For trees that only use the supported subset, Yoga's recursive measure and
 * layout is equivalent to two sweeps over the tree (see TwoSweep.h):
 *   1. bottom-up: intrinsic size of every node from its children's
 *   2. top-down:  flex resolution of each parent's children
 *
 * Nodes with a measure function (text) are handled "widths first, then
 * heights": during the top-down sweep a text-containing child gets the
 * fit-content width Yoga would measure against the width offered to its
 * parent (measureX, recursive over text-containing subtrees only, memoised);
 * then every text is measured at its final width and heights are propagated.
 * Measurements go through a per-node cache with Yoga's reuse rules.
 *
 * A flattened copy of each laid-out root is cached ("slots"; the children of
 * a node occupy a contiguous slot block, blocks are relocatable so structural
 * edits cost O(changed block)). A layout re-reads only nodes Yoga marked
 * dirty, re-lays out only what changed (depth-ordered work queues), rounds to
 * the pixel grid on the arrays and writes back only changed values. Every node
 * the fast path lays out has its Yoga layout cache marked stale, so a later
 * layout by the regular algorithm recomputes it.
 */

#include <yoga/YGFastPath.h>
#include <yoga/algorithm/FastPath.h>
#include <yoga/algorithm/PixelGrid.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#include <yoga/config/Config.h>
#include <yoga/enums/MeasureMode.h>
#include <yoga/node/Node.h>
#include <yoga/numeric/Comparison.h>

#include <yoga/algorithm/TwoSweep.h>

namespace facebook::yoga {

using namespace twosweep;

namespace {

std::atomic<bool> gEnabled{true};
std::atomic<int> gMode{0}; // 0 incremental, 1 full sweeps on cache, 2 rebuild
std::atomic<uint64_t> gHits{0};
std::atomic<uint64_t> gFallbacks{0};
std::atomic<uint64_t> gRebuilds{0};
std::atomic<uint64_t> gFallbackNs{0};
std::atomic<const char*> gLastReason{""};

inline uint64_t nowNs() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

constexpr float kUndef = GL_MAX_UNDEF;
constexpr float kNoMemo = -12345.0f;
constexpr uint32_t kNone = UINT32_MAX;
constexpr uint8_t kNoCtx = 0xFF; // ctxF before the first measurement
constexpr size_t kMaxRetyped = 64;

#if defined(__GNUC__) || defined(__clang__)
#define FP_ALWAYS_INLINE inline __attribute__((always_inline))
#else
#define FP_ALWAYS_INLINE inline
#endif

inline bool defined(float v) {
  return v < kUndef * 0.5f && !std::isnan(v);
}

// Work queue ordered by tree depth (parents before children).
struct DepthQ {
  std::vector<std::vector<uint32_t>> b;
  std::vector<uint8_t> in;
  uint32_t lo = kNone;
  void resize(size_t slots) {
    in.resize(slots, 0);
  }
  void push(uint32_t i, uint32_t d) {
    if (in[i]) {
      return;
    }
    in[i] = 1;
    if (d >= b.size()) {
      b.resize(d + 1);
    }
    b[d].push_back(i);
    if (d < lo) {
      lo = d;
    }
  }
  bool pop(uint32_t& out) {
    while (lo < b.size()) {
      if (!b[lo].empty()) {
        out = b[lo].back();
        b[lo].pop_back();
        in[out] = 0;
        return true;
      }
      ++lo;
    }
    lo = kNone;
    return false;
  }
  void clear() {
    uint32_t i;
    while (pop(i)) {
    }
  }
};

// Measurements of one measure-func node, reused with the rules of Yoga's
// canUseCachedMeasurement (content-box sizes).
struct TextCache {
  struct Entry {
    MeasureMode wm, hm;
    float w, h; // offered inner size
    float rw, rh; // measured inner size
    // Border-box size Yoga caches for a measured (not exact) axis, computed
    // as measureNodeWithMeasureFunc does.
    float bw, bh;
  };
  static constexpr uint8_t kSize = 8;
  Entry e[kSize];
  uint8_t n = 0, next = 0;
  uint32_t epoch = 0; // layout attempt that last changed this cache
};

bool axisReusable(MeasureMode m, float v, MeasureMode lm, float lv, float lr) {
  if (m == lm && inexactEquals(v, lv)) {
    return true;
  }
  if (m == MeasureMode::Exactly && inexactEquals(v, lr)) {
    return true; // exact size equals what was measured before
  }
  if (m == MeasureMode::AtMost && lm == MeasureMode::Undefined &&
      (v >= lr || inexactEquals(v, lr))) {
    return true; // max-content result still fits
  }
  if (m == MeasureMode::AtMost && lm == MeasureMode::AtMost && lv > v &&
      (lr <= v || inexactEquals(v, lr))) {
    return true; // stricter constraint, result still valid
  }
  return false;
}

struct Cache {
  bool valid = false;
  bool packed = false; // styles packed (only once the tree is eligible)
  bool haveLayout = false; // arrays hold the last layout of this tree
  bool trusted = false; // every node was clean after our last layout
  bool outStale = false; // the regular algorithm wrote layouts in between
  yoga::Node* root = nullptr;
  const Config* config = nullptr;
  uint32_t configVersion = 0;
  float scale = -1.0f;
  float ownerW = NAN, ownerH = NAN;
  uint64_t lastUse = 0;
  bool degenerate = false; // a content box <= 0 was met in this layout
  std::vector<uint32_t> degCand; // parents re-laid out by this layout
  std::vector<uint32_t> staleOut; // nodes the regular algorithm changed
  // Nodes whose type changed since our last layout (rounded again).
  std::vector<yoga::Node*> retyped;
  uint32_t freq = 0; // recent use count (cache admission)
  uint32_t fallbackStreak = 0;
  float2 lastRootA{};
  float lastOwnerW = NAN, lastOwnerH = NAN;
  // ---- per slot ----
  std::vector<yoga::Node*> nodes;
  std::vector<uint32_t> first, count, parent, depth, tc;
  std::vector<GLPacked> st;
  std::vector<float2> S, A;
  std::vector<float4> rect, out;
  std::vector<double> absX, absY;
  // Size Yoga offers each node (availableSize - margin); children are measured
  // against gl_inner(av), which for fit-content nodes is NOT their final size.
  std::vector<float> avW, avH, memoX, memoS;
  std::vector<uint8_t> memoOv; // a text overflowed while computing memoS
  std::vector<float> memoH; // offered height of memoS (with memoX, the key)
  std::vector<uint8_t> memoEH; // exactH of memoS (part of the key)
  // What the measurements of a parent's text children depend on besides
  // their own constraints (childMeasureInnerH and textCtxFlags), as of the
  // last time they were measured.
  std::vector<float> ctxH;
  std::vector<uint8_t> ctxF;
  std::vector<uint8_t> hasText, isMeasure, fresh, inel, dirtyFlag, live;
  std::vector<uint8_t> exact, ownOv, hadOv, outOv;
  uint32_t liveCount = 0, garbage = 0, inelCount = 0;
  // ---- text measurement caches (by slot via tc; survive detach) ----
  std::vector<TextCache> tcPool;
  // Text caches (by slot) as they were before the current layout attempt
  // changed them, restored if the attempt is abandoned (abortDegenerate).
  uint32_t tcEpoch = 1;
  std::vector<std::pair<uint32_t, TextCache>> tcUndo;
  std::unordered_map<const yoga::Node*, uint32_t> detachedTc;
  // Nodes linked into the tree by the current refresh (see dropSubtree),
  // sorted lazily.
  bool trackAttached = false;
  bool attachedSorted = true;
  std::vector<const yoga::Node*> attachedNow;
  // Incremental layout: fit-content memos of containers are also keyed on
  // the offered height (a full layout recomputes them all anyway).
  bool memoKeyH = false;
  // seedBasisMeasurement: the last parent's available inner sizes (valid
  // during one fastPathNoteNodeCloned call).
  uint32_t seedPar = UINT32_MAX;
  float seedInner[2] = {0.0f, 0.0f};
  uint8_t seedExact = 0;
  // Roots of removed subtrees whose (dead) slots are kept until the next
  // compaction, so that re-attaching them costs O(1) per node.
  std::unordered_map<const yoga::Node*, uint32_t> detachedRoots;
  std::vector<uint32_t> walk; // scratch
  // ---- derived (lazily rebuilt) ----
  std::vector<uint32_t> order; // live slots in BFS order
  std::vector<uint32_t> texts; // live measure-func slots
  bool orderDirty = true;
  // ---- scratch ----
  std::vector<uint32_t> dirtyList, textCand, heightChanged, stack, ovCand;
  std::vector<uint8_t> used;
  DepthQ q, rq;
  std::vector<float4> oldR;
  std::vector<float2> oldA;
  std::vector<float> oldAv, oldAh;
  std::vector<uint8_t> oldEx;
};

constexpr size_t kMaxCaches = 16;
thread_local std::vector<std::unique_ptr<Cache>> tCaches;
thread_local uint64_t tUseClock = 0;
// Use counts of recently seen roots without a cache entry (admission).
struct Seen {
  yoga::Node* root = nullptr;
  uint32_t count = 0;
  uint64_t stamp = 0;
};
constexpr size_t kSeen = 64;
thread_local Seen tSeen[kSeen];
// Root whose fallback to the regular algorithm the fast path just decided.
thread_local yoga::Node* tFallbackRoot = nullptr;

// Trees that keep falling back go dormant: no tracking at all, re-probed with
// exponential backoff (entries only compare root pointers, never dereference;
// a fingerprint guards against a new tree reusing a freed root's address).
struct Dormant {
  yoga::Node* root = nullptr;
  size_t childCount = 0;
  const yoga::Node* firstChild = nullptr;
  uint32_t remaining = 0;
  uint32_t level = 0;
};
constexpr size_t kDormant = 32;
constexpr uint32_t kDormantAfter = 8;
thread_local Dormant tDormant[kDormant];
thread_local size_t tDormantPos = 0;

inline const yoga::Node* firstChildOf(const yoga::Node* n) {
  return n->getChildCount() ? n->getChild(0) : nullptr;
}
Dormant* findDormant(yoga::Node* root) {
  for (auto& d : tDormant) {
    if (d.root == root) {
      if (d.childCount == root->getChildCount() &&
          d.firstChild == firstChildOf(root)) {
        return &d;
      }
      d.root = nullptr;
      return nullptr;
    }
  }
  return nullptr;
}
void makeDormant(yoga::Node* root, uint32_t level) {
  Dormant* d = findDormant(root);
  if (!d) {
    d = &tDormant[tDormantPos];
    tDormantPos = (tDormantPos + 1) % kDormant;
  }
  d->root = root;
  d->childCount = root->getChildCount();
  d->firstChild = firstChildOf(root);
  d->level = std::min<uint32_t>(level, 12);
  d->remaining = 64u << d->level;
}

// The errata the fast path models: Yoga's default (see Config.h). Each of them
// keeps an older behaviour, which is what the fast path reproduces. Any other
// set falls back.
constexpr Errata kModelledErrata = Errata::MinSizeUndefinedInsteadOfAuto |
    Errata::FlexFirstPassUsesRunningTotals |
    Errata::FitContentRowKeepsMaxContentWidth |
    Errata::FlexFromClampedFlexBasis |
    Errata::PercentHeightAgainstIndefiniteOwner |
    Errata::ContentSizedPercentWidthUnresolved |
    Errata::FlexItemPercentMinMaxAgainstContainerOwner |
    Errata::FlexAspectRatioUsesBorderBox |
    Errata::FlexAspectRatioOverridesCrossSize |
    Errata::FlexFactorSumBelowOneIgnored;

bool fail(const char* why) {
  gLastReason.store(why, std::memory_order_relaxed);
  return false;
}

// Configs that lay out identically for the fast path's purposes.
bool configCompatible(const Config* a, const Config* b) {
  return a == b ||
      (a->getErrata() == b->getErrata() &&
       a->getEnabledExperiments() == b->getEnabledExperiments() &&
       a->getPointScaleFactor() == b->getPointScaleFactor());
}

bool eligible(const yoga::Node* n, const Config* rootConfig) {
  const Style& s = n->style();
  if (!configCompatible(n->getConfig(), rootConfig)) {
    return fail("mixed configs");
  }
  if (s.display() != Display::Flex && s.display() != Display::None) {
    return fail("display");
  }
  if (s.positionType() == PositionType::Absolute) {
    return fail("absolute");
  }
  if (s.flexWrap() != Wrap::NoWrap) {
    return fail("wrap");
  }
  if (s.overflow() == Overflow::Scroll) {
    return fail("overflow scroll");
  }
  if (s.boxSizing() != BoxSizing::BorderBox) {
    return fail("boxSizing");
  }
  if (s.direction() == Direction::RTL) {
    return fail("rtl");
  }
  if (s.order() != 0) {
    return fail("order");
  }
  switch (s.justifyContent()) {
    case Justify::Auto: // the default; flex-start in a flex container
    case Justify::FlexStart:
    case Justify::Center:
    case Justify::FlexEnd:
    case Justify::SpaceBetween:
    case Justify::SpaceAround:
    case Justify::SpaceEvenly:
      break;
    default:
      return fail("justify");
  }
  auto alignOk = [](Align a) {
    return a == Align::FlexStart || a == Align::Center || a == Align::FlexEnd ||
        a == Align::Stretch;
  };
  if (!alignOk(s.alignItems())) {
    return fail("alignItems");
  }
  if (s.alignSelf() != Align::Auto && !alignOk(s.alignSelf())) {
    return fail("alignSelf");
  }
  if (!s.fastPathLengthsEligible()) {
    return fail("percent/auto margin/insets/aspect ratio");
  }
  // With a max size below the min size or below padding+border, Yoga's result
  // depends on the measuring context (for example, child sizes are summed with
  // or without the padding floor), so leave such trees to the regular
  // algorithm.
  for (const auto d : {FlexDirection::Row, FlexDirection::Column}) {
    const Dimension dim =
        d == FlexDirection::Row ? Dimension::Width : Dimension::Height;
    const auto& mn = s.minDimension(dim);
    const auto& mx = s.maxDimension(dim);
    if (mn.isPoints() && mx.isPoints() &&
        mn.value().unwrap() > mx.value().unwrap() &&
        mx.value().unwrap() >= 0.0f) {
      return fail("min size > max size");
    }
    if (mx.isPoints() &&
        mx.value().unwrap() <
            s.computeFlexStartPaddingAndBorder(d, Direction::LTR, 0.0f) +
                s.computeFlexEndPaddingAndBorder(d, Direction::LTR, 0.0f)) {
      return fail("max size < padding+border");
    }
  }
  // Persistent trees: children shared with another tree must be cloned by the
  // regular algorithm before their layout can be written.
  for (const yoga::Node* c : n->getChildren()) {
    if (c->getOwner() != n) {
      return fail("shared child (persistent tree)");
    }
  }
  return true;
}

uint32_t dirCode(FlexDirection d) {
  switch (d) {
    case FlexDirection::Row:
      return GL_ROW;
    case FlexDirection::Column:
      return GL_COLUMN;
    case FlexDirection::RowReverse:
      return GL_ROW_REVERSE;
    case FlexDirection::ColumnReverse:
      return GL_COLUMN_REVERSE;
  }
  return GL_COLUMN;
}
uint32_t justifyCode(Justify j) {
  switch (j) {
    case Justify::Center:
      return GL_JUSTIFY_CENTER;
    case Justify::FlexEnd:
      return GL_JUSTIFY_END;
    case Justify::SpaceBetween:
      return GL_JUSTIFY_SPACE_BETWEEN;
    case Justify::SpaceAround:
      return GL_JUSTIFY_SPACE_AROUND;
    case Justify::SpaceEvenly:
      return GL_JUSTIFY_SPACE_EVENLY;
    default:
      return GL_JUSTIFY_START;
  }
}
uint32_t alignCode(Align a) {
  switch (a) {
    case Align::FlexStart:
      return GL_ALIGN_START;
    case Align::Center:
      return GL_ALIGN_CENTER;
    case Align::FlexEnd:
      return GL_ALIGN_END;
    case Align::Stretch:
      return GL_ALIGN_STRETCH;
    default:
      return GL_ALIGN_AUTO;
  }
}

float lengthOr(const Style::SizeLength& l, float fallback) {
  return l.isPoints() ? l.value().unwrap() : fallback;
}

void pack(yoga::Node* n, GLPacked& p) {
  n->processDimensions();
  const Style& s = n->style();
  const auto ltr = Direction::LTR;
  const float c0 = p.content[0], c1 = p.content[1];
  p.size[0] = lengthOr(n->getProcessedDimension(Dimension::Width), -1.0f);
  p.size[1] = lengthOr(n->getProcessedDimension(Dimension::Height), -1.0f);
  if (p.size[0] < 0.0f) {
    p.size[0] = -1.0f;
  }
  if (p.size[1] < 0.0f) {
    p.size[1] = -1.0f;
  }
  p.minv[0] = lengthOr(s.minDimension(Dimension::Width), GL_MIN_UNDEF);
  p.minv[1] = lengthOr(s.minDimension(Dimension::Height), GL_MIN_UNDEF);
  p.maxv[0] = lengthOr(s.maxDimension(Dimension::Width), GL_MAX_UNDEF);
  p.maxv[1] = lengthOr(s.maxDimension(Dimension::Height), GL_MAX_UNDEF);
  // Yoga only applies a max/min that is >= 0.
  for (int a = 0; a < 2; ++a) {
    if (p.maxv[a] < 0.0f) {
      p.maxv[a] = GL_MAX_UNDEF;
    }
    if (p.minv[a] < 0.0f) {
      p.minv[a] = GL_MIN_UNDEF;
    }
  }
  const auto basis = n->processFlexBasis();
  p.basis = basis.isPoints() ? basis.value().unwrap() : -1.0f;
  p.grow = n->resolveFlexGrow();
  p.shrink = n->resolveFlexShrink();
  const FlexDirection dir = s.flexDirection();
  p.gap = s.computeGapForAxis(dir, 0.0f);
  p.margin[0] = s.computeFlexStartMargin(FlexDirection::Row, ltr, 0.0f);
  p.margin[1] = s.computeFlexStartMargin(FlexDirection::Column, ltr, 0.0f);
  p.margin[2] = s.computeFlexEndMargin(FlexDirection::Row, ltr, 0.0f);
  p.margin[3] = s.computeFlexEndMargin(FlexDirection::Column, ltr, 0.0f);
  p.padding[0] =
      s.computeFlexStartPaddingAndBorder(FlexDirection::Row, ltr, 0.0f);
  p.padding[1] =
      s.computeFlexStartPaddingAndBorder(FlexDirection::Column, ltr, 0.0f);
  p.padding[2] =
      s.computeFlexEndPaddingAndBorder(FlexDirection::Row, ltr, 0.0f);
  p.padding[3] =
      s.computeFlexEndPaddingAndBorder(FlexDirection::Column, ltr, 0.0f);
  p.flags = dirCode(dir) | (justifyCode(s.justifyContent()) << 2) |
      (alignCode(s.alignItems()) << 5) | (alignCode(s.alignSelf()) << 8) |
      (s.display() == Display::None ? GL_FLAG_HIDDEN : 0u) |
      (n->hasMeasureFunc() ? GL_FLAG_MEASURE : 0u);
  p.content[0] = c0;
  p.content[1] = c1;
  p._pad = 0;
}

// Margins/border/padding/direction as Yoga stores them in the layout results.
void writeBoxModel(yoga::Node* node, const GLPacked& p) {
  const Style& s = node->style();
  const auto ltr = Direction::LTR;
  node->setLayoutDirection(ltr);
  node->setLayoutLastOwnerDirection(ltr);
  node->setLayoutMargin(p.margin[0], PhysicalEdge::Left);
  node->setLayoutMargin(p.margin[1], PhysicalEdge::Top);
  node->setLayoutMargin(p.margin[2], PhysicalEdge::Right);
  node->setLayoutMargin(p.margin[3], PhysicalEdge::Bottom);
  node->setLayoutBorder(
      s.computeFlexStartBorder(FlexDirection::Row, ltr), PhysicalEdge::Left);
  node->setLayoutBorder(
      s.computeFlexStartBorder(FlexDirection::Column, ltr), PhysicalEdge::Top);
  node->setLayoutBorder(
      s.computeFlexEndBorder(FlexDirection::Row, ltr), PhysicalEdge::Right);
  node->setLayoutBorder(
      s.computeFlexEndBorder(FlexDirection::Column, ltr), PhysicalEdge::Bottom);
  node->setLayoutPadding(
      s.computeFlexStartPadding(FlexDirection::Row, ltr, 0.0f),
      PhysicalEdge::Left);
  node->setLayoutPadding(
      s.computeFlexStartPadding(FlexDirection::Column, ltr, 0.0f),
      PhysicalEdge::Top);
  node->setLayoutPadding(
      s.computeFlexEndPadding(FlexDirection::Row, ltr, 0.0f),
      PhysicalEdge::Right);
  node->setLayoutPadding(
      s.computeFlexEndPadding(FlexDirection::Column, ltr, 0.0f),
      PhysicalEdge::Bottom);
  node->setLayoutComputedFlexBasis(FloatOptional{});
}

inline float marginSum(const GLPacked& p, uint32_t a) {
  return p.margin[a] + p.margin[a + 2];
}

// Marks Yoga's own layout cache of a node stale: the regular algorithm will
// recompute it instead of reusing results from before the fast path ran.
inline void staleYogaCache(Cache& t, yoga::Node* node) {
  node->getLayout().configVersion = ~t.configVersion;
}

// ---------------------------------------------------------------------------
// Slot management
// ---------------------------------------------------------------------------
void growTo(Cache& t, size_t n) {
  t.nodes.resize(n, nullptr);
  t.first.resize(n, 0);
  t.count.resize(n, 0);
  t.parent.resize(n, kNone);
  t.depth.resize(n, 0);
  t.tc.resize(n, kNone);
  t.st.resize(n);
  t.S.resize(n);
  t.A.resize(n);
  t.rect.resize(n);
  t.out.resize(n);
  t.absX.resize(n);
  t.absY.resize(n);
  t.avW.resize(n);
  t.avH.resize(n);
  t.memoX.resize(n);
  t.memoS.resize(n);
  t.memoOv.resize(n, 0);
  t.memoH.resize(n);
  t.memoEH.resize(n, 0);
  t.ctxH.resize(n, 0.0f);
  t.ctxF.resize(n, kNoCtx);
  t.hasText.resize(n, 0);
  t.isMeasure.resize(n, 0);
  t.fresh.resize(n, 0);
  t.inel.resize(n, 0);
  t.dirtyFlag.resize(n, 0);
  t.live.resize(n, 0);
  t.exact.resize(n, 0);
  t.ownOv.resize(n, 0);
  t.hadOv.resize(n, 0);
  t.outOv.resize(n, 2);
  t.q.resize(n);
  t.rq.resize(n);
}

void initSlot(
    Cache& t,
    uint32_t i,
    yoga::Node* node,
    uint32_t parent,
    uint32_t depth) {
  t.nodes[i] = node;
  t.parent[i] = parent;
  t.depth[i] = depth;
  t.first[i] = 0;
  t.count[i] = 0;
  t.st[i].content[0] = t.st[i].content[1] = 0.0f;
  t.S[i] = float2{0.0f, 0.0f};
  t.A[i] = float2{0.0f, 0.0f};
  t.rect[i] = float4{NAN, NAN, NAN, NAN};
  t.out[i] = float4{NAN, NAN, NAN, NAN};
  t.absX[i] = t.absY[i] = NAN;
  t.avW[i] = t.avH[i] = kUndef;
  t.memoX[i] = kNoMemo;
  t.memoS[i] = 0.0f;
  t.memoOv[i] = 0;
  t.memoH[i] = 0.0f;
  t.memoEH[i] = 0;
  t.ctxH[i] = 0.0f;
  t.ctxF[i] = kNoCtx;
  t.hasText[i] = 0;
  t.isMeasure[i] = node->hasMeasureFunc() ? 1 : 0;
  t.fresh[i] = 1;
  t.dirtyFlag[i] = 0;
  t.live[i] = 1;
  t.exact[i] = 0;
  t.ownOv[i] = t.hadOv[i] = 0;
  t.outOv[i] = 2;
  t.tc[i] = kNone;
  if (t.trackAttached) {
    t.attachedNow.push_back(node);
    t.attachedSorted = false;
  }
  if (!t.detachedRoots.empty()) {
    t.detachedRoots.erase(node); // its old slots are stale from now on
  }
  if (t.isMeasure[i]) {
    // A re-attached measure node keeps its measurements if it is unchanged.
    auto it = t.detachedTc.find(node);
    if (it != t.detachedTc.end()) {
      if (!node->isDirty()) {
        t.tc[i] = it->second;
      }
      t.detachedTc.erase(it);
    }
  }
  t.inel[i] = eligible(node, t.config) ? 0 : 1;
  t.inelCount += t.inel[i];
  if (t.packed) {
    pack(node, t.st[i]);
  }
  ++t.liveCount;
}

// Moves `len` consecutive slots src.. to dst.. (non-overlapping).
void moveRun(Cache& t, uint32_t dst, uint32_t src, uint32_t len) {
  auto mv = [&](auto& v) {
    std::copy(v.begin() + src, v.begin() + src + len, v.begin() + dst);
  };
  mv(t.nodes);
  mv(t.first);
  mv(t.count);
  mv(t.depth);
  mv(t.tc);
  mv(t.st);
  mv(t.S);
  mv(t.A);
  mv(t.rect);
  mv(t.out);
  mv(t.absX);
  mv(t.absY);
  mv(t.avW);
  mv(t.avH);
  mv(t.memoX);
  mv(t.memoS);
  mv(t.memoOv);
  mv(t.memoH);
  mv(t.memoEH);
  mv(t.ctxH);
  mv(t.ctxF);
  mv(t.hasText);
  mv(t.isMeasure);
  mv(t.fresh);
  mv(t.inel);
  mv(t.dirtyFlag);
  mv(t.exact);
  mv(t.ownOv);
  mv(t.hadOv);
  mv(t.outOv);
  for (uint32_t k = 0; k < len; ++k) {
    const uint32_t d = dst + k;
    t.live[d] = 1;
    t.live[src + k] = 0;
    if (t.dirtyFlag[d]) {
      t.dirtyList.push_back(d); // the stale src entry is skipped (dead)
    }
    for (uint32_t c = 0; c < t.count[d]; ++c) {
      t.parent[t.first[d] + c] = d;
    }
  }
}

thread_local std::vector<yoga::Node*> tQN;
thread_local std::vector<uint32_t> tQP, tQF, tQC;

// Appends children blocks for the subtree rooted at slot r (whose node is
// already initialised), BFS within the subtree, sizing the arrays once.
void buildSubtree(Cache& t, uint32_t r) {
  tQN.clear();
  tQP.clear();
  tQF.clear();
  tQC.clear();
  const uint32_t base = static_cast<uint32_t>(t.nodes.size());
  const auto& rk = t.nodes[r]->getChildren();
  t.first[r] = base;
  t.count[r] = static_cast<uint32_t>(rk.size());
  for (yoga::Node* k : rk) {
    tQN.push_back(k);
    tQP.push_back(r);
  }
  for (size_t v = 0; v < tQN.size(); ++v) {
    const auto& kids = tQN[v]->getChildren();
    tQF.push_back(base + static_cast<uint32_t>(tQN.size()));
    tQC.push_back(static_cast<uint32_t>(kids.size()));
    for (yoga::Node* k : kids) {
      tQN.push_back(k);
      tQP.push_back(base + static_cast<uint32_t>(v));
    }
  }
  growTo(t, base + tQN.size());
  for (size_t v = 0; v < tQN.size(); ++v) {
    const uint32_t slot = base + static_cast<uint32_t>(v);
    initSlot(t, slot, tQN[v], tQP[v], t.depth[tQP[v]] + 1);
    t.first[slot] = tQF[v];
    t.count[slot] = tQC[v];
  }
}

void subtreeHasText(Cache& t, uint32_t r) {
  std::vector<uint32_t>& st = t.ovCand; // scratch
  st.clear();
  st.push_back(r);
  for (size_t k = 0; k < st.size(); ++k) {
    const uint32_t i = st[k];
    for (uint32_t j = 0; j < t.count[i]; ++j) {
      st.push_back(t.first[i] + j);
    }
  }
  for (size_t k = st.size(); k-- > 0;) {
    const uint32_t i = st[k];
    uint8_t h = t.count[i] == 0 && t.isMeasure[i];
    for (uint32_t j = 0; j < t.count[i] && !h; ++j) {
      h = t.hasText[t.first[i] + j];
    }
    t.hasText[i] = h;
  }
  st.clear();
}

void propagateHasTextUp(Cache& t, uint32_t i) {
  for (;;) {
    uint8_t h = t.count[i] == 0 && t.isMeasure[i];
    for (uint32_t j = 0; j < t.count[i] && !h; ++j) {
      h = t.hasText[t.first[i] + j];
    }
    if (h == t.hasText[i]) {
      return;
    }
    t.hasText[i] = h;
    t.memoX[i] = kNoMemo;
    if (i == 0) {
      return;
    }
    i = t.parent[i];
  }
}

// Live slot of node n found by following its position in the Yoga tree, or
// kNone (also if part of that path is not linked in the arrays yet).
uint32_t liveSlotByPath(const Cache& t, yoga::Node* n) {
  uint32_t path[64];
  uint32_t d = 0;
  for (yoga::Node* v = n; v != t.root;) {
    yoga::Node* o = v->getOwner();
    if (o == nullptr || d == 64) {
      return kNone;
    }
    const auto& kids = o->getChildren();
    const auto it = std::find(kids.begin(), kids.end(), v);
    if (it == kids.end()) {
      return kNone;
    }
    path[d++] = static_cast<uint32_t>(it - kids.begin());
    v = o;
  }
  if (t.nodes.empty()) {
    return kNone;
  }
  uint32_t s = 0;
  while (d > 0 && path[d - 1] < t.count[s]) {
    s = t.first[s] + path[--d];
  }
  return d == 0 && t.nodes[s] == n && t.live[s] ? s : kNone;
}

void dropSubtree(Cache& t, uint32_t r) {
  // A node moved within the tree may already be linked at its new place
  // (when that parent was refreshed first): its old slots are then not a
  // detached subtree, and their text caches are older than the new ones.
  // (Nodes are not dereferenced here: they may have been freed.)
  if (!t.attachedSorted) {
    std::sort(t.attachedNow.begin(), t.attachedNow.end());
    t.attachedSorted = true;
  }
  const auto attached = [&](uint32_t i) {
    return !t.attachedNow.empty() &&
        std::binary_search(
            t.attachedNow.begin(), t.attachedNow.end(), t.nodes[i]);
  };
  if (!attached(r)) {
    t.detachedRoots[t.nodes[r]] = r;
  }
  std::vector<uint32_t>& st = t.ovCand; // scratch
  st.clear();
  st.push_back(r);
  for (size_t k = 0; k < st.size(); ++k) {
    const uint32_t i = st[k];
    for (uint32_t j = 0; j < t.count[i]; ++j) {
      st.push_back(t.first[i] + j);
    }
    if (t.tc[i] != kNone && !attached(i)) {
      t.detachedTc[t.nodes[i]] = t.tc[i];
    }
    t.live[i] = 0;
    t.inelCount -= t.inel[i];
    --t.liveCount;
    ++t.garbage;
  }
  st.clear();
}

void markDirtySlot(Cache& t, uint32_t i) {
  if (t.dirtyFlag[i]) {
    return;
  }
  t.dirtyFlag[i] = 1;
  t.dirtyList.push_back(i);
}

// A clean node whose layout is not the one we last wrote was laid out on its
// own (for example while detached) and may have lost pending changes: its
// cached subtree must be rebuilt. `s` must hold a live node.
bool laidOutElsewhere(const Cache& t, uint32_t s) {
  const yoga::Node* n = t.nodes[s];
  const float4 o = t.out[s];
  if (n->isDirty() || std::isnan(o.x)) {
    return false;
  }
  const LayoutResults& L = n->getLayout();
  return L.position(PhysicalEdge::Left) != o.x ||
      L.position(PhysicalEdge::Top) != o.y ||
      L.dimension(Dimension::Width) != o.z ||
      L.dimension(Dimension::Height) != o.w;
}

// Re-attaches the subtree of `node` (removed earlier, its slots still intact)
// at slot dst under p. Only done if the subtree is unchanged: every node
// reached through Yoga's own child lists matches the cached structure, and
// every written layout is still the one we wrote (it was not laid out
// elsewhere meanwhile). A dirty root is refreshed by the caller as usual.
bool reattach(Cache& t, yoga::Node* node, uint32_t dst, uint32_t p) {
  const auto it = t.detachedRoots.find(node);
  if (it == t.detachedRoots.end()) {
    return false;
  }
  const uint32_t d = it->second;
  t.detachedRoots.erase(it);
  // Removal dirties the root; only a layout elsewhere would have cleaned it.
  if (t.live[d] || t.nodes[d] != node || !node->isDirty()) {
    return false;
  }
  std::vector<uint32_t>& w = t.walk;
  w.clear();
  w.push_back(d);
  for (size_t k = 0; k < w.size(); ++k) {
    const uint32_t i = w[k];
    yoga::Node* n = t.nodes[i]; // reached through live child lists only
    // Only the root may have changed (dirty nodes below it, e.g. left in a
    // display:none subtree, would not propagate later changes).
    if (i != d && n->isDirty()) {
      return false;
    }
    const auto& kids = n->getChildren();
    bool same = kids.size() == t.count[i];
    for (size_t c = 0; same && c < kids.size(); ++c) {
      same = kids[c] == t.nodes[t.first[i] + c];
    }
    if (!same) {
      if (i != d) {
        return false;
      }
      // The root is relinked when it is refreshed; check the children it
      // keeps.
      for (uint32_t c = 0; c < t.count[i]; ++c) {
        const uint32_t cs = t.first[i] + c;
        if (std::find(kids.begin(), kids.end(), t.nodes[cs]) != kids.end()) {
          w.push_back(cs);
        }
      }
      continue;
    }
    if (i != d) { // the (dirty) root is rewritten anyway
      const LayoutResults& L = n->getLayout();
      const float4 o = t.out[i];
      // A slot never written, or still pending (dirty flag left from a
      // refresh that dropped the subtree before laying it out), holds no
      // valid layout.
      if (std::isnan(o.x) || t.dirtyFlag[i] ||
          L.position(PhysicalEdge::Left) != o.x ||
          L.position(PhysicalEdge::Top) != o.y ||
          L.dimension(Dimension::Width) != o.z ||
          L.dimension(Dimension::Height) != o.w) {
        return false;
      }
    }
    for (uint32_t c = 0; c < t.count[i]; ++c) {
      w.push_back(t.first[i] + c);
    }
  }
  moveRun(t, dst, d, 1);
  t.parent[dst] = p;
  w.clear();
  w.push_back(dst);
  for (size_t k = 0; k < w.size(); ++k) {
    const uint32_t i = w[k];
    if (i != dst) {
      t.live[i] = 1;
      --t.garbage;
    }
    ++t.liveCount;
    t.inelCount += t.inel[i];
    t.depth[i] = t.depth[t.parent[i]] + 1;
    if (t.tc[i] != kNone) {
      t.detachedTc.erase(t.nodes[i]);
    }
    for (uint32_t c = 0; c < t.count[i]; ++c) {
      w.push_back(t.first[i] + c);
    }
  }
  return true;
}

// Node p's child list changed: build a new contiguous child block at the end,
// moving reused children (with their subtree links) and creating new ones.
void relink(Cache& t, uint32_t p) {
  const auto& kids = t.nodes[p]->getChildren();
  const uint32_t oldF = t.first[p], oldK = t.count[p];
  const uint32_t newK = static_cast<uint32_t>(kids.size());
  const uint32_t newF = static_cast<uint32_t>(t.nodes.size());
  growTo(t, newF + newK);
  t.used.assign(oldK, 0);
  std::vector<uint32_t>& match = t.heightChanged; // scratch
  match.assign(newK, kNone);
  // used: 0 = free, 1 = kept, 2 = laid out elsewhere (rebuilt).
  for (uint32_t k = 0; k < newK; ++k) {
    if (k < oldK && t.nodes[oldF + k] == kids[k]) {
      if (laidOutElsewhere(t, oldF + k)) {
        t.used[k] = 2;
      } else {
        match[k] = k;
        t.used[k] = 1;
      }
    }
  }
  for (uint32_t k = 0; k < newK; ++k) {
    if (match[k] != kNone) {
      continue;
    }
    uint32_t found = kNone;
    if (k > 0 && match[k - 1] != kNone && match[k - 1] + 1 < oldK &&
        !t.used[match[k - 1] + 1] &&
        t.nodes[oldF + match[k - 1] + 1] == kids[k]) {
      found = match[k - 1] + 1;
    } else {
      for (uint32_t j = 0; j < oldK; ++j) {
        if (!t.used[j] && t.nodes[oldF + j] == kids[k]) {
          found = j;
          break;
        }
      }
    }
    if (found != kNone && laidOutElsewhere(t, oldF + found)) {
      t.used[found] = 2;
      found = kNone;
    }
    if (found != kNone) {
      match[k] = found;
      t.used[found] = 1;
    }
  }
  for (uint32_t j = 0; j < oldK; ++j) {
    if (t.used[j] != 1) {
      dropSubtree(t, oldF + j);
    }
  }
  const size_t stackBase = t.stack.size();
  for (uint32_t k = 0; k < newK;) {
    if (match[k] == kNone) {
      if (reattach(t, kids[k], newF + k, p)) {
        ++k;
        continue;
      }
      initSlot(t, newF + k, kids[k], p, t.depth[p] + 1);
      t.stack.push_back(newF + k); // new subtree root
      ++k;
      continue;
    }
    uint32_t len = 1;
    while (k + len < newK && match[k + len] == match[k] + len) {
      ++len;
    }
    moveRun(t, newF + k, oldF + match[k], len);
    for (uint32_t r = 0; r < len; ++r) {
      t.parent[newF + k + r] = p;
    }
    t.garbage += len;
    k += len;
  }
  t.first[p] = newF;
  t.count[p] = newK;
  const size_t newEnd = t.stack.size();
  for (size_t k = stackBase; k < newEnd; ++k) {
    const uint32_t r = t.stack[k];
    const size_t before = t.nodes.size();
    buildSubtree(t, r);
    markDirtySlot(t, r);
    for (size_t s = before; s < t.nodes.size(); ++s) {
      markDirtySlot(t, static_cast<uint32_t>(s));
    }
    subtreeHasText(t, r);
  }
  t.stack.resize(stackBase);
  propagateHasTextUp(t, p);
  t.orderDirty = true;
}

void rebuildOrder(Cache& t) {
  if (!t.orderDirty) {
    return;
  }
  t.order.clear();
  t.order.push_back(0);
  t.texts.clear();
  for (size_t k = 0; k < t.order.size(); ++k) {
    const uint32_t i = t.order[k];
    if (t.count[i] == 0 && t.isMeasure[i]) {
      t.texts.push_back(i);
    }
    for (uint32_t j = 0; j < t.count[i]; ++j) {
      t.order.push_back(t.first[i] + j);
    }
  }
  t.orderDirty = false;
}

// Full flatten. Topology and eligibility are read first; with
// `abortIfIneligible` the walk stops at the first unsupported node. Styles are
// packed only if the whole tree is eligible.
bool buildFull(
    Cache& t,
    yoga::Node* root,
    const Config* config,
    bool abortIfIneligible) {
  t.valid = false;
  t.root = root;
  t.config = config;
  t.configVersion = config->getVersion();
  t.nodes.clear();
  t.first.clear();
  t.count.clear();
  t.parent.clear();
  t.depth.clear();
  t.inel.clear();
  t.nodes.push_back(root);
  t.parent.push_back(kNone);
  t.depth.push_back(0);
  uint32_t inelCount = 0;
  for (size_t i = 0; i < t.nodes.size(); ++i) {
    yoga::Node* n = t.nodes[i];
    const uint8_t bad = eligible(n, config) ? 0 : 1;
    if (bad && abortIfIneligible) {
      return false;
    }
    t.inel.push_back(bad);
    inelCount += bad;
    const auto& kids = n->getChildren();
    t.first.push_back(static_cast<uint32_t>(t.nodes.size()));
    t.count.push_back(static_cast<uint32_t>(kids.size()));
    const uint32_t d = t.depth[i] + 1;
    for (yoga::Node* k : kids) {
      t.nodes.push_back(k);
      t.parent.push_back(static_cast<uint32_t>(i));
      t.depth.push_back(d);
    }
  }
  gRebuilds.fetch_add(1, std::memory_order_relaxed);
  const uint32_t n = static_cast<uint32_t>(t.nodes.size());
  t.tcPool.clear();
  t.tcUndo.clear();
  t.retyped.clear();
  t.detachedTc.clear();
  t.detachedRoots.clear();
  t.tc.assign(n, kNone);
  growTo(t, n);
  t.inelCount = inelCount;
  t.liveCount = n;
  t.garbage = 0;
  t.packed = inelCount == 0;
  for (uint32_t i = 0; i < n; ++i) {
    yoga::Node* node = t.nodes[i];
    t.st[i].content[0] = t.st[i].content[1] = 0.0f;
    t.S[i] = float2{0.0f, 0.0f};
    t.A[i] = float2{0.0f, 0.0f};
    t.rect[i] = float4{NAN, NAN, NAN, NAN};
    t.out[i] = float4{NAN, NAN, NAN, NAN};
    t.absX[i] = t.absY[i] = NAN;
    t.avW[i] = t.avH[i] = kUndef;
    t.memoX[i] = kNoMemo;
    t.memoS[i] = 0.0f;
    t.memoOv[i] = 0;
    t.memoH[i] = 0.0f;
    t.memoEH[i] = 0;
    t.ctxH[i] = 0.0f;
    t.ctxF[i] = kNoCtx;
    t.isMeasure[i] = t.count[i] == 0 && node->hasMeasureFunc();
    t.fresh[i] = 1;
    t.dirtyFlag[i] = 0;
    t.live[i] = 1;
    t.exact[i] = 0;
    t.ownOv[i] = t.hadOv[i] = 0;
    t.outOv[i] = 2;
    if (t.packed) {
      pack(node, t.st[i]);
    }
  }
  t.hasText.assign(n, 0);
  for (uint32_t i = n; i-- > 0;) {
    if (t.isMeasure[i]) {
      t.hasText[i] = 1;
    }
    if (t.hasText[i] && i != 0) {
      t.hasText[t.parent[i]] = 1;
    }
  }
  t.orderDirty = true;
  rebuildOrder(t);
  t.dirtyList.clear();
  t.haveLayout = false;
  t.trusted = false;
  t.outStale = false;
  t.fallbackStreak = 0;
  t.valid = true;
  return true;
}

void packAll(Cache& t) {
  rebuildOrder(t);
  for (uint32_t i : t.order) {
    pack(t.nodes[i], t.st[i]);
    t.fresh[i] = 1;
    t.out[i] = float4{NAN, NAN, NAN, NAN};
    t.outOv[i] = 2;
    t.memoX[i] = kNoMemo;
  }
  t.packed = true;
  t.haveLayout = false;
}

// Rewrites slots in BFS order once garbage dominates (amortised O(1)).
void compact(Cache& t) {
  rebuildOrder(t);
  const uint32_t n = static_cast<uint32_t>(t.order.size());
  std::vector<uint32_t> newIdx(t.nodes.size(), kNone);
  for (uint32_t k = 0; k < n; ++k) {
    newIdx[t.order[k]] = k;
  }
  auto perm = [&](auto& v) {
    using V = std::remove_reference_t<decltype(v)>;
    V nv(n);
    for (uint32_t k = 0; k < n; ++k) {
      nv[k] = v[t.order[k]];
    }
    v.swap(nv);
  };
  perm(t.nodes);
  perm(t.count);
  perm(t.depth);
  perm(t.tc);
  perm(t.st);
  perm(t.S);
  perm(t.A);
  perm(t.rect);
  perm(t.out);
  perm(t.absX);
  perm(t.absY);
  perm(t.avW);
  perm(t.avH);
  perm(t.memoX);
  perm(t.memoS);
  perm(t.memoOv);
  perm(t.memoH);
  perm(t.memoEH);
  perm(t.ctxH);
  perm(t.ctxF);
  perm(t.hasText);
  perm(t.isMeasure);
  perm(t.fresh);
  perm(t.inel);
  perm(t.dirtyFlag);
  perm(t.exact);
  perm(t.ownOv);
  perm(t.hadOv);
  perm(t.outOv);
  std::vector<uint32_t> nf(n), np(n);
  for (uint32_t k = 0; k < n; ++k) {
    const uint32_t old = t.order[k];
    nf[k] = t.count[k] ? newIdx[t.first[old]] : 0;
    np[k] = k == 0 ? kNone : newIdx[t.parent[old]];
  }
  t.first.swap(nf);
  t.parent.swap(np);
  std::vector<uint32_t> dl;
  for (uint32_t d : t.dirtyList) {
    if (d < newIdx.size() && newIdx[d] != kNone && t.dirtyFlag[newIdx[d]]) {
      dl.push_back(newIdx[d]);
    }
  }
  std::sort(dl.begin(), dl.end());
  dl.erase(std::unique(dl.begin(), dl.end()), dl.end());
  t.dirtyList.swap(dl);
  // Text caches of detached nodes are dropped; live ones are repacked.
  std::vector<TextCache> pool;
  for (uint32_t k = 0; k < n; ++k) {
    if (t.tc[k] != kNone) {
      pool.push_back(t.tcPool[t.tc[k]]);
      t.tc[k] = static_cast<uint32_t>(pool.size() - 1);
    }
  }
  t.tcPool.swap(pool);
  t.detachedTc.clear();
  t.detachedRoots.clear();
  t.live.assign(n, 1);
  t.garbage = 0;
  t.q = DepthQ{};
  t.rq = DepthQ{};
  t.q.resize(n);
  t.rq.resize(n);
  t.orderDirty = true;
  rebuildOrder(t);
}

void processDirtyNode(Cache& t, uint32_t i) {
  yoga::Node* n = t.nodes[i];
  const auto& kids = n->getChildren();
  bool same = kids.size() == t.count[i];
  const uint32_t f = t.first[i];
  for (size_t k = 0; same && k < kids.size(); ++k) {
    same = kids[k] == t.nodes[f + k] && !laidOutElsewhere(t, f + k);
  }
  if (!same) {
    const size_t sp = t.stack.size();
    relink(t, i);
    t.stack.resize(sp);
  }
  const uint8_t meas = n->hasMeasureFunc() && t.count[i] == 0 ? 1 : 0;
  if (meas != t.isMeasure[i]) {
    t.isMeasure[i] = meas;
    t.orderDirty = true;
    propagateHasTextUp(t, i);
  }
  const uint8_t bad = eligible(n, t.config) ? 0 : 1;
  t.inelCount += bad;
  t.inelCount -= t.inel[i];
  t.inel[i] = bad;
  if (t.packed) {
    pack(n, t.st[i]);
    if (!meas) {
      // No longer (or never) a measure leaf: no measured content size.
      t.st[i].content[0] = t.st[i].content[1] = 0.0f;
    }
  }
  if (t.tc[i] != kNone) {
    t.tcPool[t.tc[i]] = TextCache{}; // content may have changed
  }
  t.fresh[i] = 1;
  t.out[i] = float4{NAN, NAN, NAN, NAN}; // may be a new node: force write
  t.outOv[i] = 2;
  t.memoX[i] = kNoMemo;
  markDirtySlot(t, i);
}

// Collects the dirty part of the tree. When trusted, Yoga's dirty flags
// propagate to the root, so only dirty paths are visited. Otherwise (after
// the regular algorithm ran, which can leave nodes dirty and break that
// propagation) every node is visited.
void refresh(Cache& t) {
  t.trackAttached = true;
  struct Untrack {
    Cache& t;
    ~Untrack() {
      t.trackAttached = false;
      t.attachedNow.clear();
      t.attachedSorted = true;
    }
  } untrack{t};
  t.stack.clear();
  t.stack.push_back(0);
  const bool full = !t.trusted;
  while (!t.stack.empty()) {
    const uint32_t i = t.stack.back();
    t.stack.pop_back();
    const bool dirty = t.nodes[i]->isDirty();
    if (!dirty && !full) {
      continue;
    }
    if (dirty) {
      processDirtyNode(t, i);
    }
    for (uint32_t k = 0; k < t.count[i]; ++k) {
      t.stack.push_back(t.first[i] + k);
    }
  }
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

// Measure-function constraints (content box) for border-box sizes
// `availW`/`availH` offered to node p (undefined = max-content); `exactW`/
// `exactH` select StretchFit/Exactly.
struct TextQuery {
  float w, h;
  MeasureMode wm, hm;
};

TextQuery textQuery(
    const GLPacked& p,
    float availW,
    bool exactW,
    float availH,
    bool exactH) {
  const float pbW = p.padding[0] + p.padding[2];
  const float pbH = p.padding[1] + p.padding[3];
  // constrainMaxSizeForMode: the offered size (exact or not) is capped by the
  // max size; the min size is applied only to the result.
  if (p.maxv[0] < kUndef * 0.5f) {
    availW = defined(availW) ? std::min(availW, p.maxv[0]) : p.maxv[0];
  }
  if (p.maxv[1] < kUndef * 0.5f) {
    availH = defined(availH) ? std::min(availH, p.maxv[1]) : p.maxv[1];
  }
  TextQuery q{
      YGUndefined, YGUndefined, MeasureMode::Undefined, MeasureMode::Undefined};
  if (exactW && defined(availW)) {
    q.w = std::max(0.0f, availW - pbW);
    q.wm = MeasureMode::Exactly;
  } else if (p.size[0] >= 0.0f) {
    q.w = std::max(0.0f, std::min(p.size[0], p.maxv[0]) - pbW);
    q.wm = MeasureMode::Exactly;
  } else if (defined(availW)) {
    q.w = std::max(0.0f, availW - pbW);
    q.wm = MeasureMode::AtMost;
  }
  if (exactH && defined(availH)) {
    q.h = std::max(0.0f, availH - pbH);
    q.hm = MeasureMode::Exactly;
  } else if (p.size[1] >= 0.0f) {
    q.h = std::max(0.0f, std::min(p.size[1], p.maxv[1]) - pbH);
    q.hm = MeasureMode::Exactly;
  } else if (defined(availH)) {
    q.h = std::max(0.0f, availH - pbH);
    q.hm = MeasureMode::AtMost;
  }
  return q;
}

// The measurement-cache entry Yoga would reuse for q (canUseCachedMeasurement),
// or nullptr.
const TextCache::Entry*
textCacheFind(const Cache& t, uint32_t i, const TextQuery& q) {
  if (t.tc[i] == kNone) {
    return nullptr;
  }
  const TextCache& c = t.tcPool[t.tc[i]];
  for (uint8_t k = 0; k < c.n; ++k) {
    const TextCache::Entry& e = c.e[k];
    if (axisReusable(q.wm, q.w, e.wm, e.w, e.rw) &&
        axisReusable(q.hm, q.h, e.hm, e.h, e.rh)) {
      return &e;
    }
  }
  return nullptr;
}

// Padding and border along axis a, summed in the order
// measureNodeWithMeasureFunc uses (the packed padding includes the border).
float stockPaddingAndBorder(const yoga::Node* n, uint32_t a) {
  const Style& s = n->style();
  const auto ltr = Direction::LTR;
  const FlexDirection ax = a == 0 ? FlexDirection::Row : FlexDirection::Column;
  return s.computeFlexStartPadding(ax, ltr, 0.0f) +
      s.computeFlexEndPadding(ax, ltr, 0.0f) +
      s.computeFlexStartBorder(ax, ltr) + s.computeFlexEndBorder(ax, ltr);
}

// Calls a node's measure function the way measureNodeWithMeasureFunc would,
// through its measurement cache. `availW`/`availH` are the border-box sizes
// offered (undefined = max-content); `exactW` selects StretchFit/Exactly for
// the width. Returns the content (inner) size.
float2 measureText(
    Cache& t,
    uint32_t i,
    float availW,
    bool exactW,
    float availH,
    bool exactH = false) {
  const TextQuery q = textQuery(t.st[i], availW, exactW, availH, exactH);
  // Exact sizes are the constraint (a stretched or sized text's final size is
  // settled from the cache in gl_layout_children, see CachedTextSize).
  if (const TextCache::Entry* e = textCacheFind(t, i, q)) {
    if (q.wm == MeasureMode::AtMost && e->rw > q.w &&
        !inexactEquals(e->rw, q.w)) {
      t.degenerate = true; // text overflow, see checkDegenerate
    }
    float2 r;
    r.x = q.wm == MeasureMode::Exactly ? q.w : e->rw;
    r.y = q.hm == MeasureMode::Exactly ? q.h : e->rh;
    return r;
  }
  // Both sizes exact: Yoga sizes the node without calling its measure
  // function (measureNodeWithMeasureFunc).
  if (q.wm == MeasureMode::Exactly && q.hm == MeasureMode::Exactly) {
    float2 r;
    r.x = q.w;
    r.y = q.h;
    return r;
  }
  if (t.tc[i] == kNone) {
    t.tcPool.emplace_back();
    t.tc[i] = static_cast<uint32_t>(t.tcPool.size() - 1);
  }
  TextCache& c = t.tcPool[t.tc[i]];
  const GLPacked& p = t.st[i];
  if (c.epoch != t.tcEpoch) {
    t.tcUndo.emplace_back(i, c);
    c.epoch = t.tcEpoch;
  }
  const YGSize m = t.nodes[i]->measure(q.w, q.wm, q.h, q.hm);
  if (q.wm == MeasureMode::AtMost && m.width > q.w &&
      !inexactEquals(m.width, q.w)) {
    t.degenerate = true; // text overflow, see checkDegenerate
  }
  float2 r;
  r.x = q.wm == MeasureMode::Exactly ? q.w : m.width;
  r.y = q.hm == MeasureMode::Exactly ? q.h : m.height;
  TextCache::Entry& e = c.e[c.next];
  e = {q.wm, q.hm, q.w, q.h, r.x, r.y, NAN, NAN};
  if (q.wm != MeasureMode::Exactly) {
    e.bw = gl_bound(p, 0, m.width + stockPaddingAndBorder(t.nodes[i], 0));
  }
  if (q.hm != MeasureMode::Exactly) {
    e.bh = gl_bound(p, 1, m.height + stockPaddingAndBorder(t.nodes[i], 1));
  }
  c.next = static_cast<uint8_t>((c.next + 1) % TextCache::kSize);
  c.n = std::min<uint8_t>(c.n + 1, TextCache::kSize);
  return r;
}

// Fit-content width of node i measured against available border-box width X
// (margins removed). Only text-containing subtrees depend on X; everything
// else uses the bottom-up S. Memoised on the last X (invalidated when dirty).
float measureX(Cache& t, uint32_t i, float X, float H, bool exactH = false) {
  const GLPacked& p = t.st[i];
  if (p.size[0] >= 0.0f) {
    return gl_bound(p, 0, p.size[0]);
  }
  if (!t.hasText[i]) {
    return t.S[i].x;
  }
  // A text's memo is keyed on the offered height too: it is measured with
  // it. So is a container's in incremental layouts (memoKeyH): when an
  // ancestor's height changes, Yoga measures the texts inside again, and
  // that measurement can settle a text's exact size (CachedTextSize).
  if (t.memoX[i] == X &&
      ((t.count[i] != 0 && !t.memoKeyH) ||
       (std::memcmp(&t.memoH[i], &H, sizeof(float)) == 0 &&
        t.memoEH[i] == (exactH ? 1 : 0)))) {
    t.degenerate = t.degenerate || t.memoOv[i] != 0;
    return t.memoS[i];
  }
  // Text overflow (see measureText) is remembered with the memo.
  const bool degenerateBefore = t.degenerate;
  t.degenerate = false;
  float r;
  if (t.count[i] == 0) {
    r = gl_bound(p, 0, measureText(t, i, X, false, H, exactH).x + gl_pb(p, 0));
  } else {
    const float inner = defined(X) ? gl_inner(p, 0, X) : kUndef;
    const float innerH = defined(H) ? gl_inner(p, 1, H) : kUndef;
    const uint32_t main = gl_dir(p.flags) & 1u;
    const bool rev = gl_dir(p.flags) >= 2u;
    const uint32_t f = t.first[i], k = t.count[i];
    // Row: same running total as gl_measure_axis (Yoga justifyMainAxis).
    float acc = main == 0u ? p.padding[rev ? 2 : 0] : 0.0f;
    uint32_t last = k;
    for (uint32_t j = k; j-- > 0;) {
      if (!gl_hidden(t.st[f + j].flags)) {
        last = j;
        break;
      }
    }
    for (uint32_t j = 0; j < k; ++j) {
      const GLPacked& d = t.st[f + j];
      if (gl_hidden(d.flags)) {
        continue;
      }
      if (main == 0u && j != last) {
        acc += p.gap;
      }
      const float sd = measureX(
          t,
          f + j,
          defined(inner) ? inner - gl_mg(d, 0) : kUndef,
          defined(innerH) ? innerH - gl_mg(d, 1) : kUndef);
      if (main == 0u) {
        acc += gl_bound(d, 0, gl_basis(d, 0, sd)) + gl_mg(d, 0);
      } else {
        acc = std::max(acc, sd + gl_mg(d, 0));
      }
    }
    r = main == 0u ? gl_bound(p, 0, acc + p.padding[rev ? 0 : 2])
                   : gl_bound(p, 0, acc + gl_pb(p, 0));
  }
  t.memoX[i] = X;
  t.memoH[i] = H;
  t.memoEH[i] = exactH ? 1 : 0;
  t.memoS[i] = r;
  t.memoOv[i] = t.degenerate ? 1 : 0;
  t.degenerate = t.degenerate || degenerateBefore;
  return r;
}

// Height that children of slot i are measured against: the parent's final
// inner height only when that height does not depend on its content (a
// definite style height, or an exact root); otherwise the offered height.
inline bool heightFixed(const Cache& t, uint32_t i) {
  return t.st[i].size[1] >= 0.0f || (i == 0 && (t.exact[0] & 2u));
}
inline float childMeasureInnerH(const Cache& t, uint32_t i) {
  const GLPacked& s = t.st[i];
  if (heightFixed(t, i)) {
    return gl_inner(s, 1, t.A[i].y);
  }
  return defined(t.avH[i]) ? gl_inner(s, 1, t.avH[i]) : kUndef;
}

inline uint32_t alignOf(const GLPacked& c, const GLPacked& parent) {
  const uint32_t al = gl_align_self(c.flags);
  return al != 0u ? al : gl_align_items(parent.flags);
}

// Sizes Yoga offers each child of p (availableSize - margin), and whether the
// child's size is exact (StretchFit) in its final layout, per axis.
void updateChildAvail(Cache& t, uint32_t p) {
  const GLPacked& ps = t.st[p];
  const uint32_t f = t.first[p], k = t.count[p];
  const uint32_t pma = gl_dir(ps.flags) & 1u;
  const float pInner[2] = {
      defined(t.avW[p]) ? gl_inner(ps, 0, t.avW[p]) : kUndef,
      defined(t.avH[p]) ? gl_inner(ps, 1, t.avH[p]) : kUndef};
  for (uint32_t j = 0; j < k; ++j) {
    const uint32_t c = f + j;
    const GLPacked& cs = t.st[c];
    const bool stretch = alignOf(cs, ps) == GL_ALIGN_STRETCH;
    uint8_t ex = 0;
    for (uint32_t a = 0; a < 2; ++a) {
      const bool isExact = a == pma || cs.size[a] >= 0.0f || stretch;
      if (isExact) {
        ex |= static_cast<uint8_t>(1u << a);
      }
      const float av = isExact ? t.A[c][a]
          : defined(pInner[a]) ? pInner[a] - gl_mg(cs, a)
                               : kUndef;
      if (a == 0) {
        t.avW[c] = av;
      } else {
        t.avH[c] = av;
      }
    }
    t.exact[c] = ex;
  }
}

// Content box offered to a node along axis a (style size or offered size,
// capped by max), as Yoga resolves it before applying padding.
inline float offeredSize(const GLPacked& s, uint32_t a, float av) {
  float o = s.size[a] >= 0.0f ? s.size[a] : av;
  if (s.maxv[a] < kUndef * 0.5f && (!defined(o) || s.maxv[a] < o)) {
    o = s.maxv[a];
  }
  return o;
}

// Yoga's result depends on the order of its measurements and on its
// measurement caches when
//  - a content box is negative (padding, border and margins exceed the size),
//  - a container without a definite size is placed in a zero-sized content
//    box (measureNodeWithFixedSize sizes it without its content in some
//    measurement passes but not in others), or
//  - a measure function returns a width larger than the AtMost width offered
//    (see measureText).
// Such trees are left to the regular algorithm.
void checkDegenerate(Cache& t, uint32_t i) {
  const GLPacked& s = t.st[i];
  if (t.A[i].x == GL_HIDDEN_A) {
    return;
  }
  const float4 r = t.rect[i];
  // Offered (NaN if unbounded) and final content box.
  const float iw = std::fmin(offeredSize(s, 0, t.avW[i]), r.z) - gl_pb(s, 0);
  const float ih = std::fmin(offeredSize(s, 1, t.avH[i]), r.w) - gl_pb(s, 1);
  for (uint32_t j = 0; j < t.count[i]; ++j) {
    const uint32_t c = t.first[i] + j;
    const GLPacked& cs = t.st[c];
    if (gl_hidden(cs.flags)) {
      continue;
    }
    const float w = iw - gl_mg(cs, 0), h = ih - gl_mg(cs, 1);
    if (w < 0.0f || h < 0.0f ||
        (t.count[c] != 0 &&
         ((w == 0.0f && cs.size[0] < 0.0f) ||
          (h == 0.0f && cs.size[1] < 0.0f)))) {
      t.degenerate = true;
      return;
    }
  }
}

// A measure-function child laid out with an exact size reuses a cached
// measurement whose size is inexactly equal to it (canUseCachedMeasurement),
// and keeps the cached size: Yoga's final-layout constraints for child c of p,
// looked up without measuring. Only sizes the measure function returned are
// kept: an exact entry holds the size offered by an earlier pass, which Yoga
// computes in its own order (and sometimes twice, with different rounding),
// so reproducing it would carry that pass's float noise into the result.
struct CachedTextSize {
  Cache& t;
  uint32_t p;
  FP_ALWAYS_INLINE void operator()(uint32_t c, float4& r) const {
    const GLPacked& cs = t.st[c];
    if ((cs.flags & GL_FLAG_MEASURE) == 0u || t.tc[c] == kNone) {
      return;
    }
    const GLPacked& ps = t.st[p];
    const uint32_t pma = gl_dir(ps.flags) & 1u;
    const bool stretch = alignOf(cs, ps) == GL_ALIGN_STRETCH;
    float av[2];
    bool ex[2];
    for (uint32_t a = 0; a < 2; ++a) {
      const float pav = a == 0 ? t.avW[p] : t.avH[p];
      ex[a] = a == pma || cs.size[a] >= 0.0f || stretch;
      av[a] = ex[a]      ? t.A[c][a]
          : defined(pav) ? gl_inner(ps, a, pav) - gl_mg(cs, a)
                         : kUndef;
    }
    const TextQuery q = textQuery(cs, av[0], ex[0], av[1], ex[1]);
    const TextCache::Entry* e = textCacheFind(t, c, q);
    if (e == nullptr) {
      return;
    }
    if (q.wm == MeasureMode::Exactly && e->wm != MeasureMode::Exactly) {
      r.z = e->bw;
    }
    if (q.hm == MeasureMode::Exactly && e->hm != MeasureMode::Exactly) {
      r.w = e->bh;
    }
  }
};

// Yoga computeFlexBasisForChildren: if the main size of slot i is exact and
// exactly one child is flexible and can both grow and shrink, that child's
// flex basis is 0 and its content is not measured for it. Returns the child's
// index among i's children, or kNone.
inline uint32_t singleFlexChild(const Cache& t, uint32_t i) {
  const uint32_t ma = gl_dir(t.st[i].flags) & 1u;
  if (((t.exact[i] >> ma) & 1u) == 0u) {
    return kNone;
  }
  uint32_t single = kNone;
  for (uint32_t j = 0; j < t.count[i]; ++j) {
    const GLPacked& c = t.st[t.first[i] + j];
    if (c.grow != 0.0f || c.shrink != 0.0f) {
      if (single != kNone || std::fabs(c.grow) < 1e-4f ||
          std::fabs(c.shrink) < 1e-4f) {
        return kNone;
      }
      single = j;
    }
  }
  return single;
}

// Whether slot c is that child of its parent p (cheap unless c can both grow
// and shrink: the scan stops at the second flexible child).
inline bool isSingleFlexChild(const Cache& t, uint32_t p, uint32_t c) {
  const GLPacked& cs = t.st[c];
  return std::fabs(cs.grow) >= 1e-4f && std::fabs(cs.shrink) >= 1e-4f &&
      singleFlexChild(t, p) == c - t.first[p];
}

// Lays out the children of slot i (text-aware).
inline void layoutParent(Cache& t, uint32_t i, bool anyText) {
  GLPacked* st = t.st.data();
  const uint32_t k = t.count[i], f = t.first[i];
  const uint32_t ma = gl_dir(st[i].flags) & 1u;
  const bool mainExact = (t.exact[i] >> ma) & 1u;
  if (anyText && t.hasText[i]) {
    const float inner =
        defined(t.avW[i]) ? gl_inner(st[i], 0, t.avW[i]) : kUndef;
    const float innerH = childMeasureInnerH(t, i);
    // The single flexible child of an exact row gets basis 0 and its width is
    // not measured (see gl_layout_children). In a column its width (cross
    // size) still is.
    const uint32_t single = ma == 0u ? singleFlexChild(t, i) : kNone;
    for (uint32_t j = 0; j < k; ++j) {
      const uint32_t c = f + j;
      if (!t.hasText[c] || j == single) {
        continue;
      }
      const bool stretch = alignOf(st[c], st[i]) == GL_ALIGN_STRETCH;
      // A stretched child of a column with an auto width never uses its
      // intrinsic width here: skip measuring it.
      if (ma == 1u && st[c].size[0] < 0.0f && stretch) {
        continue;
      }
      // In a row whose height is exact, a stretched child is measured with
      // its stretched height (Yoga computeFlexBasisForChild).
      const bool exactH =
          ma == 0u && stretch && st[c].size[1] < 0.0f && heightFixed(t, i);
      t.S[c].x = measureX(
          t,
          c,
          defined(inner) ? inner - gl_mg(st[c], 0) : kUndef,
          defined(innerH) ? innerH - gl_mg(st[c], 1) : kUndef,
          exactH);
    }
  }
  t.ownOv[i] = gl_layout_children(
                   st,
                   t.S.data(),
                   t.A.data(),
                   t.rect.data(),
                   i,
                   f,
                   k,
                   mainExact,
                   CachedTextSize{t, i})
      ? 1
      : 0;
}

void setRootRect(
    Cache& t,
    const float2& rootA,
    const float2& rootAv,
    uint8_t rootExact) {
  const GLPacked& rs = t.st[0];
  float2 a = rootA;
  if (t.hasText[0] && !defined(a.x)) {
    t.S[0].x = measureX(t, 0, rootAv.x, rootAv.y);
  }
  if (!defined(a.x)) {
    a.x = t.S[0].x;
  }
  if (!defined(a.y)) {
    a.y = t.S[0].y;
  }
  t.A[0] = a;
  t.avW[0] = rootAv.x;
  t.avH[0] = rootAv.y;
  t.exact[0] = rootExact;
  float4 r;
  r.x = rs.margin[0];
  r.y = rs.margin[1];
  r.z = gl_bound(rs, 0, a.x);
  r.w = gl_bound(rs, 1, a.y);
  t.rect[0] = r;
}

struct RootInfo {
  float2 A, av;
  uint8_t exact;
};

void runSweeps(Cache& t, const RootInfo& ri, bool anyText) {
  GLPacked* st = t.st.data();
  for (size_t k = t.order.size(); k-- > 0;) {
    const uint32_t i = t.order[k];
    t.S[i] = gl_measure(st, t.S.data(), i, t.first[i], t.count[i]);
  }
  setRootRect(t, ri.A, ri.av, ri.exact);
  for (uint32_t i : t.order) {
    if (!t.count[i]) {
      t.ownOv[i] = 0;
      continue;
    }
    layoutParent(t, i, anyText);
    updateChildAvail(t, i);
  }
}

// Text height at its final width, as Yoga's final pass measures it. Returns
// true if the content height changed.
bool updateTextHeight(Cache& t, uint32_t ti) {
  if (ti == 0 || t.A[ti].x == GL_HIDDEN_A) {
    return false;
  }
  GLPacked& p = t.st[ti];
  const uint32_t par = t.parent[ti];
  const GLPacked& ps = t.st[par];
  const bool exactW = (t.exact[ti] & 1u) != 0;
  // Content height is measured with an exact height only when the text is
  // stretched (or sized) across a row whose height is exact, or when it is
  // the single flexible child of a column whose height does not depend on
  // its content: Yoga then never measures its content height (flex basis 0)
  // and lays it out with its flexed height. Its content height is then not
  // needed either.
  const bool exactH = (gl_dir(ps.flags) & 1u) == 0u
      ? (p.size[1] >= 0.0f ||
         (alignOf(p, ps) == GL_ALIGN_STRETCH && heightFixed(t, par)))
      : (heightFixed(t, par) && isSingleFlexChild(t, par, ti));
  // Exact sizes are the ones Yoga passes down (before the min size applies).
  const float availW = exactW ? t.A[ti].x : t.avW[ti];
  const float innerH = childMeasureInnerH(t, par);
  const float availH = exactH ? t.A[ti].y
      : defined(innerH)       ? innerH - gl_mg(p, 1)
                              : kUndef;
  const float h = measureText(t, ti, availW, exactW, availH, exactH).y;
  if (p.content[1] == h) {
    return false;
  }
  p.content[1] = h;
  return true;
}

// Adds the measurement-cache entry the regular algorithm records when it
// measures slot i for its flex basis in its parent's final layout
// (computeFlexBasisForChild), unless an equal entry exists. Called for nodes
// about to be cloned (fastPathNoteNodeCloned): a regular layout of the clone
// then reuses it as it would its own entry, instead of laying the subtree out
// again and cloning its children. Only for subtrees without measure
// functions, whose content size does not depend on the space offered, and
// only when the result is the content size the sweeps computed (S) or a fixed
// size; otherwise nothing is added, which only costs a recomputation.
void seedBasisMeasurement(Cache& t, uint32_t i, LayoutResults& L) {
  if (i == 0 || t.hasText[i]) {
    return;
  }
  const GLPacked& c = t.st[i];
  const uint32_t par = t.parent[i];
  const GLPacked& ps = t.st[par];
  const uint32_t ma = gl_dir(ps.flags) & 1u, ca = 1u - ma;
  if (c.basis >= 0.0f || c.size[ma] >= 0.0f || isSingleFlexChild(t, par, i)) {
    return; // no measurement
  }
  // The parent's available inner sizes and sizing modes in its final layout
  // (see the cachedLayout entry above).
  if (t.seedPar != par) {
    t.seedPar = par;
    t.seedExact = t.exact[par];
    for (uint32_t a = 0; a < 2; ++a) {
      const float pav = a == 0 ? t.avW[par] : t.avH[par];
      t.seedInner[a] = ((t.exact[par] >> a) & 1u) ? gl_inner(ps, a, t.A[par][a])
          : defined(pav)                          ? gl_inner(ps, a, pav)
                                                  : YGUndefined;
    }
  }
  const float* inner = t.seedInner;
  const bool innerExact[2] = {(t.seedExact & 1u) != 0, (t.seedExact & 2u) != 0};
  float key[2];
  SizingMode mode[2];
  for (uint32_t a = 0; a < 2; ++a) {
    if (c.size[a] >= 0.0f) {
      key[a] = c.size[a] + gl_mg(c, a);
      mode[a] = SizingMode::StretchFit;
    } else if (!std::isnan(inner[a])) {
      key[a] = inner[a];
      mode[a] = SizingMode::FitContent;
    } else {
      key[a] = YGUndefined;
      mode[a] = SizingMode::MaxContent;
    }
  }
  // A stretched child is measured with the exact cross size.
  if (c.size[ca] < 0.0f && innerExact[ca] && !std::isnan(inner[ca]) &&
      alignOf(c, ps) == GL_ALIGN_STRETCH) {
    key[ca] = inner[ca];
    mode[ca] = SizingMode::StretchFit;
  }
  // constrainMaxSizeForMode
  for (uint32_t a = 0; a < 2; ++a) {
    if (c.maxv[a] < kUndef * 0.5f) {
      const float mx = c.maxv[a] + gl_mg(c, a);
      if (mode[a] == SizingMode::MaxContent) {
        mode[a] = SizingMode::FitContent;
        key[a] = mx;
      } else if (!(key[a] < mx)) {
        key[a] = mx;
      }
    }
  }
  float val[2];
  const auto fixedAxis = [&](uint32_t a) {
    return mode[a] == SizingMode::StretchFit ||
        (mode[a] == SizingMode::FitContent && key[a] <= 0.0f);
  };
  if (fixedAxis(0) && fixedAxis(1)) {
    // measureNodeWithFixedSize
    for (uint32_t a = 0; a < 2; ++a) {
      val[a] = gl_bound(
          c,
          a,
          mode[a] == SizingMode::FitContent && key[a] < 0.0f
              ? 0.0f
              : key[a] - gl_mg(c, a));
    }
  } else {
    for (uint32_t a = 0; a < 2; ++a) {
      if (mode[a] == SizingMode::StretchFit) {
        val[a] = gl_bound(c, a, key[a] - gl_mg(c, a));
      } else if (
          mode[a] == SizingMode::MaxContent ||
          (key[a] > 0.0f && t.S[i][a] <= key[a] - gl_mg(c, a))) {
        val[a] = t.S[i][a];
      } else {
        return; // content does not fit: not reproduced here
      }
    }
  }
  for (uint32_t k = 0; k < L.nextCachedMeasurementsIndex; ++k) {
    const CachedMeasurement& m = L.cachedMeasurements[k];
    if (yoga::inexactEquals(m.availableWidth, key[0]) &&
        yoga::inexactEquals(m.availableHeight, key[1]) &&
        m.widthSizingMode == mode[0] && m.heightSizingMode == mode[1]) {
      return;
    }
  }
  if (L.nextCachedMeasurementsIndex == LayoutResults::MaxCachedMeasurements) {
    L.nextCachedMeasurementsIndex = 0;
  }
  CachedMeasurement& m = L.cachedMeasurements[L.nextCachedMeasurementsIndex++];
  m.availableWidth = key[0];
  m.availableHeight = key[1];
  m.widthSizingMode = mode[0];
  m.heightSizingMode = mode[1];
  m.computedWidth = val[0];
  m.computedHeight = val[1];
  m.ownerWidth = inner[0];
  m.ownerHeight = inner[1];
}

// Pixel-grid rounding of one node (same math as roundLayoutResultsToPixelGrid)
// and write-back if the result changed. Returns true if the children must be
// re-rounded too.
bool roundAndWrite(Cache& t, uint32_t i, double scale) {
  const float4 r = t.rect[i];
  const double px = i == 0 ? 0.0 : t.absX[t.parent[i]];
  const double py = i == 0 ? 0.0 : t.absY[t.parent[i]];
  const double ax = px + r.x, ay = py + r.y;
  // Children need re-rounding only if this node moved by a non-whole-pixel
  // amount (rounded relative positions and sizes are invariant under
  // whole-pixel shifts; without rounding nothing depends on absolute
  // positions).
  bool absChanged = false;
  if (scale != 0.0 && (ax != t.absX[i] || ay != t.absY[i])) {
    const double dx = (ax - t.absX[i]) * scale, dy = (ay - t.absY[i]) * scale;
    absChanged =
        !(std::fabs(dx - std::round(dx)) < 1e-9 &&
          std::fabs(dy - std::round(dy)) < 1e-9);
  }
  t.absX[i] = ax;
  t.absY[i] = ay;
  yoga::Node* node = t.nodes[i];
  if (t.A[i].x == GL_HIDDEN_A) {
    staleYogaCache(t, node);
    // display:none subtree: Yoga's zeroOutLayoutRecursively.
    const float4 prev = t.out[i];
    if (prev.x != 0.0f || prev.y != 0.0f || prev.z != 0.0f || prev.w != 0.0f ||
        std::isnan(prev.x) || t.fresh[i]) {
      node->getLayout() = {};
      node->setLayoutDimension(0, Dimension::Width);
      node->setLayoutDimension(0, Dimension::Height);
      node->setHasNewLayout(true);
      staleYogaCache(t, node);
      t.out[i] = float4{0.0f, 0.0f, 0.0f, 0.0f};
      t.outOv[i] = 0;
    }
    t.fresh[i] = 1; // box model must be rewritten once visible again
    return absChanged;
  }
  float4 o = r;
  if (scale != 0.0) {
    const bool txt = node->getNodeType() == NodeType::Text;
    o.x = roundValueToPixelGrid(r.x, scale, false, txt);
    o.y = roundValueToPixelGrid(r.y, scale, false, txt);
    const double sw = double(r.z) * scale, sh = double(r.w) * scale;
    const bool fracW = !yoga::inexactEquals(std::round(sw), sw);
    const bool fracH = !yoga::inexactEquals(std::round(sh), sh);
    o.z = txt && !fracW
        ? float(std::round(sw) / scale)
        : float(
              roundValueToPixelGridD(ax + r.z, scale, txt, false) -
              roundValueToPixelGridD(ax, scale, false, txt));
    o.w = txt && !fracH
        ? float(std::round(sh) / scale)
        : float(
              roundValueToPixelGridD(ay + r.w, scale, txt, false) -
              roundValueToPixelGridD(ay, scale, false, txt));
  }
  if (t.fresh[i]) {
    writeBoxModel(node, t.st[i]);
    t.fresh[i] = 0;
  }
  const float4 prev = t.out[i];
  if (o.x != prev.x || o.y != prev.y || o.z != prev.z || o.w != prev.w) {
    LayoutResults& L = node->getLayout();
    node->setLayoutPosition(o.x, PhysicalEdge::Left);
    node->setLayoutPosition(o.y, PhysicalEdge::Top);
    // Trailing positions: reverse containers place children from the end.
    float right = t.st[i].margin[2], bottom = t.st[i].margin[3];
    if (i != 0) {
      const uint32_t pd = gl_dir(t.st[t.parent[i]].flags);
      const float4 pr = t.rect[t.parent[i]];
      if (pd == GL_ROW_REVERSE) {
        right = pr.z - r.z - r.x;
      } else if (pd == GL_COLUMN_REVERSE) {
        bottom = pr.w - r.w - r.y;
      }
    }
    node->setLayoutPosition(right, PhysicalEdge::Right);
    node->setLayoutPosition(bottom, PhysicalEdge::Bottom);
    node->setLayoutMeasuredDimension(r.z, Dimension::Width);
    node->setLayoutMeasuredDimension(r.w, Dimension::Height);
    node->setLayoutDimension(r.z, Dimension::Width); // also the raw size
    node->setLayoutDimension(r.w, Dimension::Height);
    L.setDimension(Dimension::Width, o.z);
    L.setDimension(Dimension::Height, o.w);
    node->setHasNewLayout(true);
    t.out[i] = o;
  }
  if (t.outOv[i] != t.hadOv[i]) {
    node->setLayoutHadOverflow(t.hadOv[i] != 0);
    t.outOv[i] = t.hadOv[i];
  }
  // Yoga's layout cache entry for the final-layout call the regular algorithm
  // would make for this node, so that a later regular layout can reuse this
  // result (a mismatch only means it recomputes).
  LayoutResults& L = node->getLayout();
  const GLPacked& p = t.st[i];
  float avail[2];
  SizingMode modes[2];
  for (uint32_t a = 0; a < 2; ++a) {
    const float av = a == 0 ? t.avW[i] : t.avH[i];
    if ((t.exact[i] >> a) & 1u) {
      avail[a] = t.A[i][a] + marginSum(p, a);
      modes[a] = SizingMode::StretchFit;
    } else if (defined(av)) {
      avail[a] = av + marginSum(p, a);
      modes[a] = SizingMode::FitContent;
    } else {
      avail[a] = YGUndefined;
      modes[a] = SizingMode::MaxContent;
    }
  }
  float ownerSize[2] = {t.ownerW, t.ownerH};
  if (i == 0) {
    // calculateLayout passes the owner size (or the max size) without adding
    // the margin when the root has no definite size.
    for (uint32_t a = 0; a < 2; ++a) {
      if (p.size[a] < 0.0f) {
        avail[a] =
            modes[a] == SizingMode::FitContent ? p.maxv[a] : ownerSize[a];
      }
    }
  } else {
    const uint32_t par = t.parent[i];
    const GLPacked& ps = t.st[par];
    for (uint32_t a = 0; a < 2; ++a) {
      const float pav = a == 0 ? t.avW[par] : t.avH[par];
      ownerSize[a] = ((t.exact[par] >> a) & 1u) ? gl_inner(ps, a, t.A[par][a])
          : defined(pav)                        ? gl_inner(ps, a, pav)
                                                : YGUndefined;
    }
  }
  L.cachedLayout.availableWidth = avail[0];
  L.cachedLayout.availableHeight = avail[1];
  L.cachedLayout.widthSizingMode = modes[0];
  L.cachedLayout.heightSizingMode = modes[1];
  L.cachedLayout.computedWidth = r.z;
  L.cachedLayout.computedHeight = r.w;
  L.cachedLayout.ownerWidth = ownerSize[0];
  L.cachedLayout.ownerHeight = ownerSize[1];
  // Measurements depend only on the subtree and the constraints: like the
  // regular algorithm, drop them only if the subtree changed (dirty node).
  if (node->isDirty()) {
    L.nextCachedMeasurementsIndex = 0;
  }
  L.configVersion = t.configVersion;
  L.lastOwnerDirection = Direction::LTR;
  return absChanged;
}

// What a text child's measurement depends on in its parent p (see
// updateTextHeight), besides its own constraints.
inline uint8_t textCtxFlags(const Cache& t, uint32_t p) {
  const GLPacked& ps = t.st[p];
  const bool fixed = heightFixed(t, p);
  const uint32_t ma = gl_dir(ps.flags) & 1u;
  // The single flexible child of such a column is measured with its flexed
  // height, any other child with the offered one.
  const bool single = fixed && ma == 1u && singleFlexChild(t, p) != kNone;
  return static_cast<uint8_t>(
      (fixed ? 1u : 0u) | (ma << 1) | (gl_align_items(ps.flags) << 2) |
      (single ? 0x80u : 0u));
}

// Records the text context of parent p; true if it changed.
inline bool noteTextCtx(Cache& t, uint32_t p) {
  const float h = childMeasureInnerH(t, p);
  const uint8_t f = textCtxFlags(t, p);
  if (std::memcmp(&h, &t.ctxH[p], sizeof(float)) == 0 && f == t.ctxF[p]) {
    return false;
  }
  t.ctxH[p] = h;
  t.ctxF[p] = f;
  return true;
}

// Re-lays out the children of every queued parent (in depth order) and
// queues children whose size/offered size/exactness changed or are dirty.
void drainLayoutQueue(Cache& t, bool anyText) {
  uint32_t i;
  while (t.q.pop(i)) {
    const uint32_t k = t.count[i], f = t.first[i];
    if (!k) {
      continue;
    }
    t.oldR.assign(t.rect.begin() + f, t.rect.begin() + f + k);
    t.oldA.assign(t.A.begin() + f, t.A.begin() + f + k);
    t.oldAv.assign(t.avW.begin() + f, t.avW.begin() + f + k);
    t.oldAh.assign(t.avH.begin() + f, t.avH.begin() + f + k);
    t.oldEx.assign(t.exact.begin() + f, t.exact.begin() + f + k);
    const uint8_t oldOwn = t.ownOv[i];
    layoutParent(t, i, anyText);
    updateChildAvail(t, i);
    if (anyText && t.hasText[i] && noteTextCtx(t, i)) {
      // Its text children are measured against another height (or with
      // another exactness): measure them again.
      for (uint32_t j = 0; j < k; ++j) {
        const uint32_t c = f + j;
        if (t.count[c] == 0 && t.hasText[c]) {
          t.memoX[c] = kNoMemo;
          t.textCand.push_back(c);
        }
      }
    }
    t.degCand.push_back(i);
    t.rq.push(i, t.depth[i]);
    if (oldOwn != t.ownOv[i]) {
      t.ovCand.push_back(i);
    }
    const uint32_t cd = t.depth[i] + 1;
    for (uint32_t j = 0; j < k; ++j) {
      const uint32_t c = f + j;
      const float4 r = t.rect[c], o = t.oldR[j];
      const bool moved = r.x != o.x || r.y != o.y;
      const bool resized = r.z != o.z || r.w != o.w ||
          t.A[c].x != t.oldA[j].x || t.A[c].y != t.oldA[j].y ||
          t.exact[c] != t.oldEx[j];
      const bool avChanged = t.oldAv[j] != t.avW[c] || t.oldAh[j] != t.avH[c];
      if (moved || resized) {
        t.rq.push(c, cd);
      }
      if (t.count[c] &&
          (resized || t.dirtyFlag[c] || (t.hasText[c] && avChanged))) {
        t.q.push(c, cd);
      }
      if (t.count[c] == 0 && t.hasText[c] &&
          (resized || avChanged || t.dirtyFlag[c])) {
        t.textCand.push_back(c);
      }
    }
  }
}

// hadOverflow = own main-axis overflow or any child's hadOverflow.
void propagateOverflowUp(Cache& t, uint32_t i) {
  for (;;) {
    uint8_t h = t.ownOv[i];
    for (uint32_t j = 0; j < t.count[i] && !h; ++j) {
      h = t.hadOv[t.first[i] + j];
    }
    if (h == t.hadOv[i]) {
      return;
    }
    t.hadOv[i] = h;
    t.rq.push(i, t.depth[i]);
    if (i == 0) {
      return;
    }
    i = t.parent[i];
  }
}

// Incremental relayout after only the nodes in dirtyList changed.
void incrementalLayout(Cache& t, const RootInfo& ri, bool anyText) {
  GLPacked* st = t.st.data();
  t.dirtyList.erase(
      std::remove_if(
          t.dirtyList.begin(),
          t.dirtyList.end(),
          [&](uint32_t i) { return !t.live[i] || !t.dirtyFlag[i]; }),
      t.dirtyList.end());
  std::sort(
      t.dirtyList.begin(), t.dirtyList.end(), [&](uint32_t a, uint32_t b) {
        return t.depth[a] > t.depth[b];
      });
  t.dirtyList.erase(
      std::unique(t.dirtyList.begin(), t.dirtyList.end()), t.dirtyList.end());
  // Bottom-up: intrinsic sizes of dirty nodes (all ancestors of changes).
  for (uint32_t i : t.dirtyList) {
    t.S[i] = gl_measure(st, t.S.data(), i, t.first[i], t.count[i]);
  }
  setRootRect(t, ri.A, ri.av, ri.exact);
  t.rq.push(0, 0);
  t.textCand.clear();
  t.ovCand.clear();
  for (uint32_t i : t.dirtyList) {
    t.q.push(i, t.depth[i]);
    t.rq.push(i, t.depth[i]);
    if (t.count[i] == 0 && t.hasText[i]) {
      t.textCand.push_back(i);
    }
    t.ovCand.push_back(i);
  }
  drainLayoutQueue(t, anyText);
  // Heights of texts whose width/context may have changed; propagate S.y up.
  for (int iter = 0; iter < 8 && !t.textCand.empty(); ++iter) {
    t.heightChanged.clear();
    bool resnap = false;
    for (uint32_t ti : t.textCand) {
      if (updateTextHeight(t, ti)) {
        t.heightChanged.push_back(ti);
      } else if (ti != 0 && t.A[ti].x != GL_HIDDEN_A) {
        // Measuring may have added the cache entry that settles the text's
        // exact final size (CachedTextSize): lay its parent out again if
        // that changes the size.
        float4 r = t.rect[ti];
        CachedTextSize{t, t.parent[ti]}(ti, r);
        if (r.z != t.rect[ti].z || r.w != t.rect[ti].w) {
          t.q.push(t.parent[ti], t.depth[t.parent[ti]]);
          resnap = true;
        }
      }
    }
    t.textCand.clear();
    if (t.heightChanged.empty() && !resnap) {
      break;
    }
    for (uint32_t ti : t.heightChanged) {
      uint32_t v = ti;
      for (;;) {
        const float sy =
            gl_measure(st, t.S.data(), v, t.first[v], t.count[v]).y;
        if (sy == t.S[v].y && v != ti) {
          break;
        }
        t.S[v].y = sy;
        if (v == 0) {
          setRootRect(t, ri.A, ri.av, ri.exact);
          t.q.push(0, 0);
          t.rq.push(0, 0);
          break;
        }
        v = t.parent[v];
        t.q.push(v, t.depth[v]);
      }
    }
    drainLayoutQueue(t, anyText);
  }
  for (uint32_t i : t.ovCand) {
    if (t.live[i]) {
      propagateOverflowUp(t, i);
    }
  }
}

// Slot of node n in t, or kNone if n is not in the tree (as of the arrays).
uint32_t slotOf(const Cache& t, yoga::Node* n) {
  const uint32_t s = liveSlotByPath(t, n);
  if (s != kNone) {
    return s;
  }
  for (uint32_t i = 0; i < t.nodes.size(); ++i) {
    if (t.nodes[i] == n && t.live[i]) {
      return i;
    }
  }
  return kNone;
}

// A degenerate layout was computed but not written: hand the tree to the
// regular algorithm. The arrays no longer match the nodes' layouts, so the
// next fast layout is a full one.
bool abortDegenerate(Cache& t, yoga::Node* root) {
  // Measurements made for this layout were not used: forget them, and the
  // fit-content memos computed from them, as the regular algorithm will not
  // make them all (e.g. a text measured against a width it overflows).
  for (size_t k = t.tcUndo.size(); k-- > 0;) {
    const uint32_t i = t.tcUndo[k].first;
    t.tcPool[t.tc[i]] = t.tcUndo[k].second;
    t.memoX[i] = kNoMemo;
  }
  t.tcUndo.clear();
  t.q.clear();
  t.rq.clear();
  t.textCand.clear();
  t.ovCand.clear();
  t.degCand.clear();
  for (uint32_t d : t.dirtyList) {
    t.dirtyFlag[d] = 0;
  }
  t.dirtyList.clear();
  t.haveLayout = false;
  t.outStale = true;
  t.trusted = false;
  tFallbackRoot = root;
  if (++t.fallbackStreak >= kDormantAfter) {
    makeDormant(root, 0);
    t.valid = false;
  }
  return fail("layout depends on measurement order (degenerate sizes)");
}

Cache* findCache(yoga::Node* root) {
  for (auto& c : tCaches) {
    if (c->valid && c->root == root) {
      return c.get();
    }
  }
  return nullptr;
}

void invalidateCacheFor(yoga::Node* root) {
  for (auto& c : tCaches) {
    if (c->valid && c->root == root) {
      c->valid = false;
    }
  }
}

thread_local uint64_t tLayoutClock = 0;
void decayCounts() {
  if ((++tLayoutClock & 4095u) != 0) {
    return;
  }
  for (auto& c : tCaches) {
    c->freq >>= 1;
  }
  for (auto& s : tSeen) {
    s.count >>= 1;
  }
}

// Use count of a root that has no cache entry (bumped on every sighting).
uint32_t bumpSeen(yoga::Node* root) {
  Seen* oldest = &tSeen[0];
  for (auto& s : tSeen) {
    if (s.root == root) {
      s.stamp = tLayoutClock;
      return ++s.count;
    }
    if (s.stamp < oldest->stamp) {
      oldest = &s;
    }
  }
  *oldest = {root, 1, tLayoutClock};
  return 1;
}

void forgetSeen(yoga::Node* root) {
  for (auto& s : tSeen) {
    if (s.root == root) {
      s = {};
    }
  }
}

// Cache entry for a root without one, or nullptr when the regular algorithm
// should serve it. Fresh trees always get one (their first layout is the
// biggest win); trees laid out before only when used more often than the
// least recently used entry (frequency-based admission avoids thrashing when
// more roots are live than there are entries).
Cache* admit(yoga::Node* root, bool laidOutBefore) {
  Cache* victim = nullptr;
  if (tCaches.size() < kMaxCaches) {
    tCaches.push_back(std::make_unique<Cache>());
    victim = tCaches.back().get();
  } else {
    for (auto& c : tCaches) {
      if (!c->valid) {
        victim = c.get();
        break;
      }
    }
    if (!victim) {
      victim = tCaches[0].get();
      for (auto& c : tCaches) {
        if (c->lastUse < victim->lastUse) {
          victim = c.get();
        }
      }
    }
  }
  if (laidOutBefore) {
    const uint32_t seen = bumpSeen(root);
    const bool free = !victim->valid;
    if (free ? seen < 2 : seen <= victim->freq + 1) {
      return nullptr;
    }
  }
  forgetSeen(root);
  victim->valid = false;
  return victim;
}

} // namespace

bool fastPathEnabled() {
  return gEnabled.load(std::memory_order_relaxed);
}

void fastPathNoteNodeFreed(const yoga::Node* node) {
  for (auto& c : tCaches) {
    if (!c->detachedRoots.empty()) {
      c->detachedRoots.erase(node);
    }
    if (!c->detachedTc.empty()) {
      c->detachedTc.erase(node);
    }
    if (c->root == node) {
      c->valid = false;
    }
    if (!c->retyped.empty()) {
      c->retyped.erase(
          std::remove(c->retyped.begin(), c->retyped.end(), node),
          c->retyped.end());
    }
  }
}

void fastPathNoteNodeTypeChanged(yoga::Node* node) {
  if (tCaches.empty()) {
    return;
  }
  yoga::Node* root = node;
  while (root->getOwner() != nullptr) {
    root = root->getOwner();
  }
  // The node's pixel rounding depends on its type (and nothing else does):
  // round it again in the next layout, also if the tree is clean.
  if (Cache* c = findCache(root)) {
    if (c->retyped.size() < kMaxRetyped) {
      c->retyped.push_back(node);
    } else {
      c->haveLayout = false; // many changes: lay out (and round) everything
    }
  }
  // A detached subtree is re-attached only if it is unchanged.
  for (auto& c : tCaches) {
    if (!c->detachedRoots.empty()) {
      c->detachedRoots.erase(root);
    }
  }
}

void fastPathNoteNodeCloned(const yoga::Node* node) {
  if (tCaches.empty() || node->isDirty()) {
    return;
  }
  // The clone shares this node's children and copies its layout caches:
  // record the measurements a regular layout of the clone would otherwise
  // redo (for the node and the children it shares), from the last fast
  // layout if the cache is still in sync with the tree.
  auto* n = const_cast<yoga::Node*>(node);
  yoga::Node* root = n;
  while (root->getOwner() != nullptr) {
    root = root->getOwner();
  }
  Cache* c = findCache(root);
  if (c == nullptr || !c->haveLayout || !c->trusted || c->outStale) {
    return;
  }
  const uint32_t i = liveSlotByPath(*c, n);
  if (i == kNone || c->A[i].x == GL_HIDDEN_A) {
    return;
  }
  c->seedPar = UINT32_MAX;
  seedBasisMeasurement(*c, i, n->getLayout());
  for (uint32_t j = 0; j < c->count[i]; ++j) {
    const uint32_t k = c->first[i] + j;
    if (c->A[k].x != GL_HIDDEN_A) {
      seedBasisMeasurement(*c, k, c->nodes[k]->getLayout());
    }
  }
}

void fastPathNoteStockLayout(yoga::Node* node) {
  // The regular algorithm is about to lay out (and clear the dirty flags of)
  // this tree. A cached copy we did not just hand over is no longer in sync.
  yoga::Node* const handedOver = tFallbackRoot;
  tFallbackRoot = nullptr;
  if (tCaches.empty() || handedOver == node) {
    return;
  }
  if (node->getOwner() != nullptr) {
    // A subtree of some tree: find its root and drop that tree's cache.
    yoga::Node* root = node;
    while (root->getOwner() != nullptr) {
      root = root->getOwner();
    }
    invalidateCacheFor(root);
    return;
  }
  // The whole tree: record its pending changes while Yoga's dirty flags are
  // still set, so that the next fast layout stays incremental. The regular
  // algorithm then writes every layout and may leave nodes (in display:none
  // subtrees) dirty: rewrite on the next write-back and walk every node on
  // the next refresh.
  Cache* c = findCache(node);
  if (c == nullptr) {
    return;
  }
  if (c->haveLayout && configCompatible(c->config, node->getConfig())) {
    const uint64_t t0 = nowNs();
    refresh(*c);
    c->outStale = true;
    c->trusted = false;
    gFallbackNs.fetch_add(nowNs() - t0, std::memory_order_relaxed);
  } else {
    c->valid = false;
  }
}

static bool tryFastPathLayoutImpl(
    yoga::Node* root,
    float ownerWidth,
    float ownerHeight,
    Direction ownerDirection);

bool tryFastPathLayout(
    yoga::Node* root,
    float ownerWidth,
    float ownerHeight,
    Direction ownerDirection) {
  // A clean root we hold no cache for (unsupported, dormant or uncached
  // tree): nothing to do, the regular algorithm reuses its own caches.
  if (!root->isDirty() && root->getOwner() == nullptr &&
      findCache(root) == nullptr) {
    tFallbackRoot = root;
    gFallbacks.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  const uint64_t t0 = nowNs();
  const bool ok =
      tryFastPathLayoutImpl(root, ownerWidth, ownerHeight, ownerDirection);
  if (!ok) {
    gFallbacks.fetch_add(1, std::memory_order_relaxed);
    gFallbackNs.fetch_add(nowNs() - t0, std::memory_order_relaxed);
  }
  return ok;
}

static bool tryFastPathLayoutImpl(
    yoga::Node* root,
    float ownerWidth,
    float ownerHeight,
    Direction ownerDirection) {
  tFallbackRoot = nullptr;
  decayCounts();
  const Config* config = root->getConfig();
  if (root->getOwner() != nullptr || config->getEnabledExperiments().any() ||
      config->getErrata() != kModelledErrata ||
      root->resolveDirection(ownerDirection) != Direction::LTR) {
    return fail("root/config not supported");
  }
  // A clone callback marks a persistent (copy-on-write) tree: the regular
  // algorithm lays out its commits, cloning only the nodes it visits, and
  // relies on the measurement caches of the nodes it shares.
  if (config->hasCloneNodeCallback()) {
    return fail("clone callback (persistent tree)");
  }
  // A text laid out on its own (for example a detached subtree measured
  // before it is mounted): its height is measured only as a child.
  if (root->hasMeasureFunc()) {
    return fail("measure-function root");
  }

  // Clean tree, same constraints and config, our layout still in place.
  if (!root->isDirty()) {
    if (Cache* c = findCache(root)) {
      if (c->haveLayout && c->trusted && !c->outStale && c->inelCount == 0 &&
          c->retyped.empty() && configCompatible(c->config, config) &&
          c->scale == config->getPointScaleFactor() &&
          std::memcmp(&c->lastOwnerW, &ownerWidth, sizeof(float)) == 0 &&
          std::memcmp(&c->lastOwnerH, &ownerHeight, sizeof(float)) == 0) {
        c->lastUse = ++tUseClock;
        ++c->freq;
        gHits.fetch_add(1, std::memory_order_relaxed);
        return true;
      }
    }
  }

  // Root sizing, as in yoga::calculateLayout. An axis without a definite
  // size (max-content root) is not supported: flex-basis resolution then
  // depends on measurement context.
  root->processDimensions();
  const Style& rstyle = root->style();
  RootInfo ri{};
  ri.exact = 0;
  for (uint32_t a = 0; a < 2; ++a) {
    const Dimension dim = a == 0 ? Dimension::Width : Dimension::Height;
    const float owner = a == 0 ? ownerWidth : ownerHeight;
    const auto size = root->getProcessedDimension(dim);
    const auto maxSize = rstyle.maxDimension(dim);
    const FlexDirection axis =
        a == 0 ? FlexDirection::Row : FlexDirection::Column;
    const float margin = rstyle.computeMarginForAxis(axis, 0.0f);
    if (size.isPoints() && size.value().unwrap() >= 0.0f) {
      ri.A[a] = size.value().unwrap();
      ri.av[a] = ri.A[a];
      ri.exact |= static_cast<uint8_t>(1u << a);
    } else if (maxSize.isPoints() && maxSize.value().unwrap() >= 0.0f) {
      ri.A[a] = kUndef; // FitContent: content-sized, capped by max
      ri.av[a] = maxSize.value().unwrap() - margin;
    } else if (!std::isnan(owner)) {
      ri.A[a] = owner - margin;
      ri.av[a] = ri.A[a];
      ri.exact |= static_cast<uint8_t>(1u << a);
    } else {
      return fail("max-content root");
    }
  }

  // 0. Dormant (persistently unsupported) trees: straight to stock.
  uint32_t dormantLevel = 0;
  bool probing = false;
  const bool laidOutBefore =
      !std::isnan(root->getLayout().dimension(Dimension::Width));
  if (Dormant* d = laidOutBefore ? findDormant(root) : nullptr) {
    if (d->remaining > 0) {
      --d->remaining;
      return fail("dormant (unsupported tree)");
    }
    dormantLevel = d->level + 1;
    probing = true;
    d->root = nullptr;
  }

  // 1. Cached flattened tree for this root.
  const int mode = gMode.load(std::memory_order_relaxed);
  Cache* found = findCache(root);
  if (found &&
      (!configCompatible(found->config, config) || mode == 2 ||
       !laidOutBefore)) {
    found->valid = false;
    found = nullptr;
  }
  if (found) {
    found->config = config;
  }
  if (!found) {
    if (!root->isDirty() && laidOutBefore && !probing && mode != 2) {
      return fail("clean tree without cache (regular algorithm is cheaper)");
    }
    found = (probing || mode == 2) ? admit(root, false)
                                   : admit(root, laidOutBefore);
    if (!found) {
      return fail(
          "cache miss on a laid-out tree (regular algorithm is cheaper)");
    }
    if (!buildFull(
            *found,
            root,
            config,
            /*abortIfIneligible=*/!laidOutBefore || probing)) {
      makeDormant(root, dormantLevel);
      return fail("unsupported feature in tree");
    }
  } else {
    if (found->garbage > 1024 && found->garbage > found->liveCount) {
      compact(*found);
    }
    // Retyped nodes: write them again, also if they leave the tree now (a
    // detached subtree with an unwritten node is not re-attached).
    for (yoga::Node* n : found->retyped) {
      const uint32_t s = slotOf(*found, n);
      if (s != kNone) {
        found->out[s] = float4{NAN, NAN, NAN, NAN};
      }
    }
    refresh(*found);
  }
  Cache& t = *found;
  t.lastUse = ++tUseClock;
  ++t.freq;

  if (t.inelCount > 0) {
    // Unsupported feature somewhere: the regular algorithm lays this tree
    // out. The cache keeps the pending dirty set and its last layout, so once
    // the tree is eligible again it continues incrementally; the regular
    // algorithm may leave nodes dirty, so the next refresh visits all nodes.
    t.outStale = true;
    t.trusted = false;
    tFallbackRoot = root;
    if (++t.fallbackStreak >= kDormantAfter) {
      makeDormant(root, 0);
      t.valid = false;
    }
    return fail("unsupported feature in tree");
  }
  if (!t.packed) {
    packAll(t);
  }
  rebuildOrder(t);
  t.staleOut.clear();
  if (t.outStale) {
    // The regular algorithm laid this tree out since our last write (possibly
    // in intermediate states): rewrite every node whose layout is no longer
    // the one we wrote.
    for (uint32_t i : t.order) {
      const LayoutResults& L = t.nodes[i]->getLayout();
      const float4 o = t.out[i];
      if (!(L.position(PhysicalEdge::Left) == o.x &&
            L.position(PhysicalEdge::Top) == o.y &&
            L.dimension(Dimension::Width) == o.z &&
            L.dimension(Dimension::Height) == o.w) ||
          t.outOv[i] != (L.hadOverflow() ? 1 : 0)) {
        t.out[i] = float4{NAN, NAN, NAN, NAN};
        t.fresh[i] = 1;
        t.outOv[i] = 2;
        t.staleOut.push_back(i);
      }
    }
    t.outStale = false;
  }
  for (yoga::Node* n : t.retyped) {
    const uint32_t s = slotOf(t, n);
    if (s != kNone) {
      t.out[s] = float4{NAN, NAN, NAN, NAN};
      t.staleOut.push_back(s);
    }
  }
  t.retyped.clear();

  const bool anyText = !t.texts.empty();
  const double scale = config->getPointScaleFactor();
  const bool incremental = mode == 0 && t.haveLayout &&
      t.scale == config->getPointScaleFactor() &&
      std::memcmp(&ri.A, &t.lastRootA, sizeof(ri.A)) == 0 &&
      std::memcmp(&t.lastOwnerW, &ownerWidth, sizeof(float)) == 0 &&
      std::memcmp(&t.lastOwnerH, &ownerHeight, sizeof(float)) == 0;
  t.configVersion = config->getVersion();
  t.scale = config->getPointScaleFactor();
  t.ownerW = ownerWidth;
  t.ownerH = ownerHeight;

  t.degenerate = false;
  t.tcUndo.clear();
  if (++t.tcEpoch == 0) {
    t.tcEpoch = 1;
  }
  if (incremental) {
    // Only the dirty path and what changed because of it.
    t.degCand.clear();
    t.memoKeyH = true;
    incrementalLayout(t, ri, anyText);
    t.memoKeyH = false;
    for (uint32_t i : t.degCand) {
      if (t.live[i] && !t.degenerate) {
        checkDegenerate(t, i);
      }
    }
    if (t.degenerate) {
      return abortDegenerate(t, root);
    }
    for (uint32_t s : t.staleOut) {
      t.rq.push(s, t.depth[s]);
    }
    uint32_t i;
    while (t.rq.pop(i)) {
      if (!t.live[i]) {
        continue;
      }
      if (roundAndWrite(t, i, scale)) {
        for (uint32_t j = 0; j < t.count[i]; ++j) {
          t.rq.push(t.first[i] + j, t.depth[i] + 1);
        }
      }
    }
    for (uint32_t d : t.dirtyList) {
      if (t.live[d]) {
        t.nodes[d]->setDirty(false);
      }
      t.dirtyFlag[d] = 0;
    }
  } else {
    // Detached subtrees kept their state for the previous parameters (scale,
    // config, owner size): do not re-attach them.
    t.detachedRoots.clear();
    // Fit-content memos of containers hold for the previous offered heights
    // (owner or root size changed): compute them again. A text's memo is
    // keyed on its offered height.
    for (uint32_t i : t.order) {
      if (t.count[i] != 0) {
        t.memoX[i] = kNoMemo;
      }
    }
    // Widths (and provisional heights).
    runSweeps(t, ri, anyText);
    // Heights: measure texts at their final widths, as Yoga's final pass
    // does, then re-run.
    if (anyText) {
      bool changed = false;
      for (uint32_t ti : t.texts) {
        changed |= updateTextHeight(t, ti);
      }
      if (changed) {
        runSweeps(t, ri, anyText);
      }
      for (uint32_t i : t.order) {
        if (t.count[i] != 0 && t.hasText[i]) {
          noteTextCtx(t, i);
        }
      }
    }
    for (uint32_t i : t.order) {
      if (t.count[i] != 0 && !t.degenerate) {
        checkDegenerate(t, i);
      }
    }
    if (t.degenerate) {
      return abortDegenerate(t, root);
    }
    for (size_t k = t.order.size(); k-- > 0;) {
      const uint32_t i = t.order[k];
      uint8_t h = t.ownOv[i];
      for (uint32_t j = 0; j < t.count[i] && !h; ++j) {
        h = t.hadOv[t.first[i] + j];
      }
      t.hadOv[i] = h;
    }
    // Pixel-grid rounding on the arrays + write back what changed.
    for (uint32_t i : t.order) {
      t.absX[i] = NAN;
      roundAndWrite(t, i, scale);
      t.nodes[i]->setDirty(false);
    }
    for (uint32_t d : t.dirtyList) {
      t.dirtyFlag[d] = 0;
    }
    std::fill(t.dirtyFlag.begin(), t.dirtyFlag.end(), 0);
  }
  t.dirtyList.clear();
  t.fallbackStreak = 0;
  t.trusted = true;
  t.haveLayout = true;
  t.lastRootA = ri.A;
  t.lastOwnerW = ownerWidth;
  t.lastOwnerH = ownerHeight;
  return gHits.fetch_add(1, std::memory_order_relaxed), true;
}

} // namespace facebook::yoga

using namespace facebook::yoga;

void YGFastPathSetMode(int mode) {
  gMode.store(mode, std::memory_order_relaxed);
}
void YGFastPathSetEnabled(bool enabled) {
  gEnabled.store(enabled, std::memory_order_relaxed);
}
bool YGFastPathIsEnabled(void) {
  return gEnabled.load(std::memory_order_relaxed);
}
void YGFastPathReleaseCaches(void) {
  tCaches.clear();
  for (auto& s : tSeen) {
    s = {};
  }
  for (auto& d : tDormant) {
    d = {};
  }
}
uint64_t YGFastPathHits(void) {
  return gHits.load(std::memory_order_relaxed);
}
uint64_t YGFastPathRebuilds(void) {
  return gRebuilds.load(std::memory_order_relaxed);
}
uint64_t YGFastPathFallbackOverheadNs(void) {
  return gFallbackNs.load(std::memory_order_relaxed);
}
uint64_t YGFastPathFallbacks(void) {
  return gFallbacks.load(std::memory_order_relaxed);
}
const char* YGFastPathLastFallbackReason(void) {
  return gLastReason.load(std::memory_order_relaxed);
}
