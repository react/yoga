/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

/*
 * Fast path for YGNodeCalculateLayout (see YGFastPath.h).
 *
 * For trees that only use the supported subset, this computes what the regular
 * algorithm computes, by the same steps in the same order (namespace passes),
 * but on a flattened copy of the tree: resolved styles and results in arrays,
 * by slot. It reads and fills the caches in the nodes' own layout results the
 * way the regular algorithm does: which measurements are cached, and what a
 * node is left at by an earlier pass or an earlier layout, decides about
 * results. Either algorithm can so lay out a tree after the other one.
 * Until all passes are made, what they do to these caches is kept aside: a
 * layout that is interrupted leaves no trace (layOutTree).
 *
 * The flattened copy is cached per root. The children of a node occupy a
 * contiguous slot block; blocks are relocatable so structural edits cost
 * O(changed block). A layout re-reads only nodes Yoga marked dirty, rounds to
 * the pixel grid on the arrays and writes back only changed values.
 *
 * Nothing below a display:none node is tracked: such a node is a slot without
 * children. The regular algorithm zeroes a hidden subtree out whenever it lays
 * out the node's parent, but leaves the nodes below the hidden one dirty, so
 * later changes there may not reach the root. Where it would lay the parent
 * out, the fast path zeroes the subtree out with the same function
 * (writeHidden), so that it is in the same state after either algorithm.
 *
 * A container whose layout is not supported (it wraps, is a grid or aligns to
 * the baseline) is an "opaque" slot without children: the regular algorithm
 * lays out and measures that subtree, also for the passes above it.
 *
 * In trees with a clone callback, nodes may be shared with other trees. Nothing
 * is kept of such a tree after its layout (Cache::persistent). Subtrees that
 * are not dirty are "lazy" slots, answered from the caches in their node. Only
 * when these have no answer are its children cloned, as the regular algorithm
 * would, and given slots (passes::expand).
 */

#include <yoga/YGFastPath.h>
#include <yoga/algorithm/Cache.h>
#include <yoga/algorithm/CalculateLayout.h>
#include <yoga/algorithm/FastPath.h>
#include <yoga/algorithm/PixelGrid.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <yoga/config/Config.h>
#include <yoga/enums/MeasureMode.h>
#include <yoga/node/Node.h>
#include <yoga/numeric/Comparison.h>

#include <yoga/algorithm/FastPathTypes.h>

namespace facebook::yoga {

uint32_t fastPathNextGeneration(); // CalculateLayout.cpp

using namespace fastpath;

namespace {

std::atomic<bool> gEnabled{true};
std::atomic<int> gMode{0}; // see YGFastPathSetMode
std::atomic<uint64_t> gHits{0};
std::atomic<uint64_t> gFallbacks{0};
std::atomic<uint64_t> gRebuilds{0};
std::atomic<uint64_t> gFallbackNs{0};
std::atomic<const char*> gLastReason{""};

// ---- which cache relies on a node (see FastPath.h) ----
constexpr uint32_t kDetached = kFastPathDetached;
constexpr uint32_t kRoot = kFastPathRoot;
constexpr uint32_t kIdMask = kRoot - 1;
// Where the counters that may wrap start: tests start close to that.
#ifdef YG_FAST_PATH_TESTS
constexpr uint32_t kFirstEpoch = UINT32_MAX - 5;
constexpr uint32_t kFirstCacheId = kIdMask - 5;
constexpr uint64_t kFirstCount = UINT64_MAX - 5;
#else
constexpr uint32_t kFirstEpoch = 0;
constexpr uint32_t kFirstCacheId = 0;
constexpr uint64_t kFirstCount = 0;
#endif
std::atomic<uint32_t> gLastCacheId{kFirstCacheId};
// The ids of the caches that are alive and not revoked, each at its own place:
// a cache never takes the place of another one. Relaxed: threads that take
// turns with a tree synchronize anyway.
constexpr uint32_t kMaxCacheIds = 4096;
std::array<std::atomic<uint32_t>, kMaxCacheIds> gCacheIds{};
// Changes of the version or web defaults of any config.
std::atomic<uint64_t> gConfigChanges{kFirstCount};
// Layouts by the regular algorithm, of any tree on any thread.
std::atomic<uint64_t> gRegularLayouts{kFirstCount};
// Layouts in progress that use a cache, on any thread.
std::atomic<uint32_t> gLayoutsUsingCache{0};
// Whether there may be nodes with children they do not own.
std::atomic<bool> gSharing{false};

inline bool isHeld(uint32_t id) {
  return gCacheIds[id % kMaxCacheIds].load(std::memory_order_relaxed) == id;
}

void revoke(uint32_t id) {
  gCacheIds[id % kMaxCacheIds].compare_exchange_strong(
      id, 0, std::memory_order_relaxed);
}

// The id of a cache, 0 for none. It ends with the cache.
class CacheId {
 public:
  CacheId() = default;
  CacheId(CacheId&& other) noexcept : value_(std::exchange(other.value_, 0)) {}
  CacheId& operator=(CacheId&& other) noexcept {
    std::swap(value_, other.value_);
    other.release();
    return *this;
  }
  CacheId(const CacheId&) = delete;
  CacheId& operator=(const CacheId&) = delete;
  ~CacheId() {
    release();
  }

  operator uint32_t() const {
    return value_;
  }

  // Returns false if there are too many caches.
  bool renew() {
    release();
    for (uint32_t tries = 0; tries < 2 * kMaxCacheIds; ++tries) {
      const uint32_t id =
          (gLastCacheId.fetch_add(1, std::memory_order_relaxed) + 1) & kIdMask;
      uint32_t none = 0;
      if (id != 0 &&
          gCacheIds[id % kMaxCacheIds].compare_exchange_strong(
              none, id, std::memory_order_relaxed)) {
        value_ = id;
        return true;
      }
    }
    return false;
  }

 private:
  void release() {
    if (value_ != 0) {
      revoke(value_);
      value_ = 0;
    }
  }

  uint32_t value_ = 0;
};

inline uint64_t nowNs() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

constexpr uint32_t kNone = UINT32_MAX;
constexpr size_t kMaxNoted = 64;

// Keeps the stack frame of a rarely taken path out of its caller.
#if defined(__GNUC__) || defined(__clang__)
#define FP_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define FP_NOINLINE __declspec(noinline)
#else
#define FP_NOINLINE
#endif

// Tests interrupt the passes anywhere, as if a node changed meanwhile.
#ifdef YG_FAST_PATH_TESTS
#define FP_TEST_ABORT(t)                                             \
  if (gFastPathTestCallsLeft > 0 && --gFastPathTestCallsLeft == 0) { \
    (t).aborted = true;                                              \
  }                                                                  \
  if ((t).aborted) {                                                 \
    return;                                                          \
  }
#else
#define FP_TEST_ABORT(t)
#endif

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
  bool contains(uint32_t i) const {
    return in[i] != 0;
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

// A measurement made in the current layout, for LayoutResults.
struct NewMeasurement {
  CachedMeasurement entry;
  uint32_t next; // of the same node
};

// What the current layout (epoch) did to a node's cached measurements. The node
// keeps the ones it had until the passes are complete: see commitPasses.
struct Pass {
  uint32_t epoch = 0;
  // In Cache::measured: all of them, the first that still counts, the last
  uint32_t all = kNone, first = kNone, last = kNone;
  uint8_t start = 0; // where in the node the first of all belongs
  uint8_t kept = 0; // the first ones in the node still count
  uint8_t index = 0; // LayoutResults::nextCachedMeasurementsIndex
  bool stale = false; // it changed since it was last visited
  bool changed = false; // in Cache::changed
};

// The arrays with an element per slot: type, name, value in a new slot.
// nodes, first, count, parent, depth: the tree. st: styles.
// inel: not supported. dirtyFlag: in dirtyList. live: in the tree.
// rect: the frame that the last layout of the parent gave the node. out: the
// frame stored in the node, 2 in outOv if its flag is not known.
// opaque: the regular algorithm lays out this subtree. lazy: only as long as
// nothing needs its children, which get slots then: see passes::expand.
// hadOv, outOv: the node's hadOverflow flag as of the last pass over it, and as
// written to the node.
// fresh: the node may not have our last results. box: nor its box model.
// hide: display:none (not the root, which is laid out regardless). openBelow:
// hidden nodes, whether a node below may have been left dirty, so that the
// subtree can change without the root being marked dirty.
// See namespace passes: M: the size the last pass over the node gave it. pos:
// where its parent puts it. laid: the last layout (layoutEpoch) that laid it
// out. real: whether that was not answered from its cache. pass: see Pass.
// layoutCache: for the node's LayoutResults::cachedLayout, if it is visited.
//
// Pixel rounding, as the regular algorithm does it: it rounds the stored frames
// in place, so a node it does not write in a layout is rounded again from its
// rounded frame. It writes the children of the nodes it visits, and visits a
// child only if it changed or its constraints did.
// written: its parent was visited in the last layout. absX, absY: where it was
// last rounded; only the ones of written nodes are kept up to date.
// computedX, computedY: where it was when `out` was last rounded from `rect`,
// NaN if one of them changed since.
// visited: the last layout (passEpoch) that visited it. rounded: the last one
// that rounded it. absX and absY are then the ones it was rounded at, which its
// children are rounded at in that layout.
// again: to be rounded in the next layout whatever else happens.
// coarseBelow: some node below had a frame so large that floats are too coarse
// for the pixel grid there.
// placeX, placeY: see absolutePosition, as of the layout placeEpoch
// (passEpoch). stillEpoch: the last one in which nothing above the node was to
// be rounded before it.
#define FP_SLOT_ARRAYS(X)                                \
  X(yoga::Node*, nodes, nullptr)                         \
  X(uint32_t, first, 0)                                  \
  X(uint32_t, count, 0)                                  \
  X(uint32_t, parent, kNone)                             \
  X(uint32_t, depth, 0)                                  \
  X(uint8_t, inel, 0)                                    \
  X(uint8_t, dirtyFlag, 0)                               \
  X(uint8_t, live, 0)                                    \
  X(uint8_t, isMeasure, 0)                               \
  X(uint8_t, fresh, 1)                                   \
  X(uint8_t, box, 1)                                     \
  X(uint8_t, hide, 0)                                    \
  X(uint8_t, opaque, 0)                                  \
  X(uint8_t, lazy, 0)                                    \
  X(float2, rel, float2{})                               \
  X(uint8_t, openBelow, 1)                               \
  X(uint8_t, hadOv, 0)                                   \
  X(uint8_t, outOv, 2)                                   \
  X(uint8_t, real, 0)                                    \
  X(uint8_t, written, 0)                                 \
  X(uint8_t, coarseBelow, 0)                             \
  X(uint8_t, again, 0)                                   \
  X(GLPacked, st, GLPacked{})                            \
  X(float4, rect, kNoFrame)                              \
  X(float4, out, kNoFrame)                               \
  X(float2, M, float2{})                                 \
  X(float2, pos, float2{})                               \
  X(uint32_t, laid, 0)                                   \
  X(Pass, pass, Pass{})                                  \
  X(CachedMeasurement, layoutCache, CachedMeasurement{}) \
  X(double, absX, NAN)                                   \
  X(double, absY, NAN)                                   \
  X(double, computedX, NAN)                              \
  X(double, computedY, NAN)                              \
  X(double, placeX, NAN)                                 \
  X(double, placeY, NAN)                                 \
  X(uint32_t, placeEpoch, 0)                             \
  X(uint32_t, stillEpoch, 0)                             \
  X(uint32_t, visited, 0)                                \
  X(uint32_t, rounded, 0)

constexpr float4 kNoFrame{NAN, NAN, NAN, NAN};

struct Cache {
#define FP_DECLARE(Type, name, initial) std::vector<Type> name;
  FP_SLOT_ARRAYS(FP_DECLARE)
#undef FP_DECLARE
  bool valid = false;
  bool packed = false; // styles packed (only once the tree is eligible)
  bool haveLayout = false; // arrays hold the last layout of this tree
  bool trusted = false; // every node was clean after our last layout
  bool outStale = false; // the regular algorithm wrote layouts in between
  // The nodes it relies on carry this id, see FastPath.h.
  CacheId id;
  // gRegularLayouts after the last layout of this tree.
  uint64_t regularLayouts = 0;
  // In use by a layout on this thread, whose measure functions may lay out
  // other trees (or this one).
  bool inUse = false;
  // The current refresh met a tree that cannot be cached.
  bool unfit = false;
  // The current layout must not go on: a measure function revoked the cache, so
  // that nodes may be gone, or it met what the passes do not handle.
  bool aborted = false;
  // Errata::StretchFlexBasis, and the ones about absolute nodes
  bool stretchFlexBasis = false, absoluteErrata = false;
  yoga::Node* root = nullptr;
  // The root's, valid during a layout only: it may be freed once no node uses
  // it.
  const Config* config = nullptr;
  bool webDefaults = false;
  // The tree is copy-on-write: its root's config has a clone callback. Such a
  // tree is flattened for one layout only, and without the subtrees that did
  // not change: see `lazy`. Its nodes carry no stamp.
  bool persistent = false;
  // The slots such a tree has room for. More would move the arrays, which the
  // passes refer to.
  uint32_t room = 0, wantedRoom = 256;
  // Some node has another config than the root. If any config changed since
  // `configChanges`, it may be that one.
  bool mixedConfigs = false;
  uint64_t configChanges = 0;
  float scale = -1.0f;
  float ownerW = NAN, ownerH = NAN;
  Direction ownerDirection = Direction::LTR;
  uint64_t lastUse = 0;
  // Nodes whose type changed since our last layout (rounded again).
  std::vector<yoga::Node*> retyped;
  bool manyRetyped = false; // more than fit: round every node again
  // Nodes that got or lost their measure function since then. Only compared,
  // like the ones in `retyped`: they may have been freed.
  std::vector<const yoga::Node*> remeasured;
  uint32_t freq = 0; // recent use count (cache admission)
  uint32_t fallbackStreak = 0;
  uint32_t slots = 0, liveCount = 0, garbage = 0, inelCount = 0;
  // ---- the current or last layout, see the arrays ----
  uint32_t layoutEpoch = 0;
  std::vector<NewMeasurement> measured;
  std::vector<uint32_t> changed; // slots with other measurements
  std::vector<uint32_t> rebased; // slots with another flex basis
  uint32_t passEpoch = 0;
  std::vector<uint32_t> visitedList; // the ones with children
  std::vector<uint32_t> againList;
  bool roundAll = true; // the above does not hold: round every node
  bool rootVisited = false; // in the last layout
  // Since it was built, some node was at a position that is not finite, or too
  // far out for the doubles to be exact on an exact pixel grid.
  // farOut: the same for any pixel grid, see isFar.
  bool notFinite = false, veryFar = false, farOut = false;
  // ---- derived (lazily rebuilt) ----
  std::vector<uint32_t> order; // live slots in BFS order
  std::vector<uint32_t> hidden; // live hidden slots
  std::vector<uint32_t> delegated; // live delegated slots
  uint32_t generation = 0; // for the regular algorithm
  bool mixedScales = false;
  bool orderDirty = true;
  // ---- scratch ----
  std::vector<uint32_t> dirtyList, match, stack, subtree, walk, table;
  std::vector<uint8_t> used;
  DepthQ rq;
};

// Calls f(array, value in a new slot) for every array with an element per slot.
template <typename F>
void eachSlotArray(Cache& t, F f) {
#define FP_VISIT(Type, name, initial) f(t.name, static_cast<Type>(initial));
  FP_SLOT_ARRAYS(FP_VISIT)
#undef FP_VISIT
}

constexpr size_t kMaxCaches = 16;
// A cache whose tree was freed keeps its memory for the next tree if it has no
// more slots than this (some hundred bytes each). Of those with more than
// kSmallSlots, only the last one does.
constexpr size_t kMaxKeptSlots = 8192;
constexpr size_t kSmallSlots = 256;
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
void makeDormant(yoga::Node* root, uint32_t level, uint32_t first = 64) {
  Dormant* d = findDormant(root);
  if (!d) {
    d = &tDormant[tDormantPos];
    tDormantPos = (tDormantPos + 1) % kDormant;
  }
  d->root = root;
  d->childCount = root->getChildCount();
  d->firstChild = firstChildOf(root);
  d->level = std::min<uint32_t>(level, 12);
  d->remaining = first << d->level;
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

bool isModelled(Errata errata) {
  return errata == kModelledErrata || errata == Errata::All;
}

bool fail(const char* why) {
  gLastReason.store(why, std::memory_order_relaxed);
  return false;
}

// Whether a node that c relies on may have changed unnoticed.
inline bool isRevoked(const Cache& c) {
  return !isHeld(c.id);
}

// Starts relying on node n, which a layout on this thread reached through the
// children of its owner, and which does not have this cache's stamp, unless it
// is there twice. Another cache that relied on it has no use for it anymore:
// the node, or one above it, left that tree or is its root now.
inline void claim(Cache& t, yoga::Node* n) {
  t.unfit = t.unfit || (n->getFastPathStamp() & kIdMask) == t.id;
  n->setFastPathStamp(t.id);
}

// Whether a cache can hold child n of `owner`. Not if another tree owns it, and
// may lay it out and free it. Nor if it is dirty and its owner is not (it was
// swapped in): the regular algorithm does not lay it out before the owner.
inline bool canHold(const yoga::Node* n, const yoga::Node* owner) {
  return n->getOwner() == owner && (owner->isDirty() || !n->isDirty());
}

// Configs that lay out identically for the fast path's purposes.
bool configCompatible(const Config* a, const Config* b) {
  return a == b ||
      (a->getErrata() == b->getErrata() &&
       a->getEnabledExperiments() == b->getEnabledExperiments() &&
       a->useWebDefaults() == b->useWebDefaults());
}

// Whether the regular algorithm lays this subtree out when the passes get to
// it: only what is inside the node is unsupported, not what its parent reads.
bool isDelegated(const yoga::Node* n) {
  const Style& s = n->style();
  if (n->getChildCount() == 0 && s.display() != Display::Grid) {
    return false;
  }
  if (s.display() == Display::Grid || s.flexWrap() != Wrap::NoWrap ||
      s.alignItems() == Align::Baseline) {
    return true;
  }
  return false;
}

bool eligible(const yoga::Node* n, const Config* rootConfig, bool isRoot) {
  const Style& s = n->style();
  const bool delegated = isDelegated(n);
  if (delegated && isRoot) {
    return fail("unsupported root");
  }
  if (!configCompatible(n->getConfig(), rootConfig)) {
    return fail("mixed configs");
  }
  // With display: contents the parent lays out the children, whatever else is
  // set.
  if (s.display() != Display::Flex && s.display() != Display::None &&
      s.display() != Display::Grid) {
    return fail("display");
  }
  // Their absolute descendants are laid out by a node above them.
  if (s.positionType() == PositionType::Static && !isRoot &&
      !n->alwaysFormsContainingBlock() && n->getChildCount() != 0) {
    return fail("static");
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
  if (!delegated) {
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
  }
  auto alignOk = [](Align a) {
    return a == Align::FlexStart || a == Align::Center || a == Align::FlexEnd ||
        a == Align::Stretch;
  };
  if (!delegated && !alignOk(s.alignItems()) && n->getChildCount() != 0) {
    return fail("alignItems");
  }
  if (s.alignSelf() != Align::Auto && !alignOk(s.alignSelf())) {
    return fail("alignSelf");
  }
  if (!s.fastPathLengthsEligible()) {
    return fail("percent margin, padding or basis, or aspect ratio");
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

// Padding and border along axis a, summed in the order
// measureNodeWithMeasureFunc and measureNodeWithoutChildren use (the packed
// padding includes the border).
float stockPaddingAndBorder(
    const yoga::Node* n,
    uint32_t a,
    float paddingAndBorder) {
  const Style& s = n->style();
  const auto ltr = Direction::LTR;
  const FlexDirection ax = a == 0 ? FlexDirection::Row : FlexDirection::Column;
  const float start = s.computeFlexStartBorder(ax, ltr);
  const float end = s.computeFlexEndBorder(ax, ltr);
  if (start == 0.0f && end == 0.0f) {
    return paddingAndBorder; // the order makes no difference
  }
  return s.computeFlexStartPadding(ax, ltr, 0.0f) +
      s.computeFlexEndPadding(ax, ltr, 0.0f) + start + end;
}

// The flex basis the regular algorithm would keep for n, < 0 if none.
inline float keptBasis(const yoga::Node* n) {
  const FloatOptional basis = n->getLayout().computedFlexBasis;
  return basis.isDefined() ? basis.unwrap() : -1.0f;
}

void pack(yoga::Node* n, GLPacked& p) {
  n->processDimensions();
  const Style& s = n->style();
  const auto ltr = Direction::LTR;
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
  const auto basis = n->processFlexBasis();
  // Yoga floors a flex basis at the padding and border.
  p.basis = basis.isPoints() ? std::max(basis.value().unwrap(), 0.0f) : -1.0f;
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
      (s.positionType() == PositionType::Absolute ? GL_FLAG_ABSOLUTE : 0u) |
      (s.overflow() == Overflow::Scroll ? GL_FLAG_SCROLL : 0u) |
      (s.fastPathHasInsets() ? GL_FLAG_INSETS : 0u);
  for (const Dimension d : {Dimension::Width, Dimension::Height}) {
    if (!s.fastPathHasPercentSizes()) {
      break;
    }
    const bool bounds =
        s.minDimension(d).isPercent() || s.maxDimension(d).isPercent();
    const bool size = n->getProcessedDimension(d).isPercent();
    p.flags |= (size ? GL_FLAG_PERCENT_SIZE : 0u) |
        (bounds ? GL_FLAG_PERCENT_BOUNDS : 0u);
    // (What the cache depends on is the size in the style, processed or not.)
    if (size || bounds || s.dimension(d).isPercent()) {
      p.flags |=
          d == Dimension::Width ? GL_FLAG_OWNER_WIDTH : GL_FLAG_OWNER_HEIGHT;
    }
  }
  if (s.fastPathHasAutoMargins()) {
    p.flags |= (s.flexStartMarginIsAuto(FlexDirection::Row, ltr) ? 1u : 0u)
        << 16;
    p.flags |= (s.flexStartMarginIsAuto(FlexDirection::Column, ltr) ? 1u : 0u)
        << 17;
    p.flags |= (s.flexEndMarginIsAuto(FlexDirection::Row, ltr) ? 1u : 0u) << 18;
    p.flags |= (s.flexEndMarginIsAuto(FlexDirection::Column, ltr) ? 1u : 0u)
        << 19;
  }
  for (uint32_t a = 0; a < 2; ++a) {
    p.marginSum[a] = p.margin[a] + p.margin[a + 2];
    p.paddingSum[a] = p.padding[a] + p.padding[a + 2];
    const float pb = p.paddingSum[a];
    p.leafPb[a] = pb != 0.0f && n->getChildCount() == 0
        ? stockPaddingAndBorder(n, a, pb)
        : pb;
  }
  p.kept = keptBasis(n);
}

// Sizes that could meet the ones that stand for "none" (GL_MAX_UNDEF).
constexpr float kHugeSize = 1.0e15f;
bool isHuge(float v) {
  return std::fabs(v) >= kHugeSize;
}
// Whether a size is one that the passes do not handle: huge, or negative where
// the regular algorithm ignores that only in some places.
bool hasUnsupportedSize(const GLPacked& p) {
  bool bad = isHuge(p.basis) || isHuge(p.gap) || isHuge(p.grow) ||
      isHuge(p.shrink) || p.grow < 0.0f || p.shrink < 0.0f || p.gap < 0.0f;
  for (uint32_t a = 0; a < 2; ++a) {
    bad = bad || isHuge(p.size[a]) || isHuge(p.margin[a]) ||
        isHuge(p.margin[a + 2]) || isHuge(p.padding[a]) ||
        isHuge(p.padding[a + 2]) ||
        (p.minv[a] != GL_MIN_UNDEF &&
         !(p.minv[a] >= 0.0f && !isHuge(p.minv[a]))) ||
        (p.maxv[a] != GL_MAX_UNDEF &&
         !(p.maxv[a] >= 0.0f && !isHuge(p.maxv[a])));
  }
  return bad;
}

inline void packSlot(Cache& t, uint32_t i) {
  pack(t.nodes[i], t.st[i]);
  if (hasUnsupportedSize(t.st[i]) && !t.inel[i]) {
    t.inel[i] = 1;
    ++t.inelCount;
  }
}

// Margins/border/padding/direction as Yoga stores them in the layout results.
void writeBoxModel(yoga::Node* node, const GLPacked& p) {
  const Style& s = node->style();
  const auto ltr = Direction::LTR;
  node->setLayoutDirection(ltr);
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
}

// ---------------------------------------------------------------------------
// Slot management
// ---------------------------------------------------------------------------

inline bool isHidden(const yoga::Node* n, bool isRoot) {
  return !isRoot && n->style().display() == Display::None;
}

// The children of n that get slots: none below a hidden node.
inline const std::vector<yoga::Node*>& trackedChildren(
    const yoga::Node* n,
    bool hidden) {
  static const std::vector<yoga::Node*> none;
  return hidden || isDelegated(n) ? none : n->getChildren();
}

// In a copy-on-write tree, whether the children of n get no slots until they
// are needed: mostly the node's cache has the answer.
inline bool isKeptWhole(const yoga::Node* n) {
  return !n->isDirty() && n->getChildCount() != 0;
}

// Whether n was zeroed out as a part of a hidden subtree (which resets its
// direction) since it was last laid out.
inline bool wasZeroedOut(const yoga::Node* n) {
  return n->getLayout().direction() == Direction::Inherit;
}

// The frame Yoga stores for a node.
inline float4 storedFrame(const yoga::Node* n) {
  const LayoutResults& L = n->getLayout();
  return {
      L.position(PhysicalEdge::Left),
      L.position(PhysicalEdge::Top),
      L.dimension(Dimension::Width),
      L.dimension(Dimension::Height)};
}

inline bool sameFrame(const float4& a, const float4& b) {
  const auto same = [](float x, float y) {
    return x == y || (std::isnan(x) && std::isnan(y));
  };
  return same(a.x, b.x) && same(a.y, b.y) && same(a.z, b.z) && same(a.w, b.w);
}

inline void roundAgain(Cache& t, uint32_t i) {
  if (!t.again[i]) {
    t.again[i] = 1;
    t.againList.push_back(i);
  }
}

// Adds slots up to n. The arrays are longer: what is after t.slots has its
// initial values.
void growTo(Cache& t, uint32_t n) {
  t.slots = n;
  if (n > t.nodes.size()) {
    const size_t size = n + n / 2 + 16;
    eachSlotArray(
        t, [size](auto& v, const auto& initial) { v.resize(size, initial); });
    t.rq.resize(size);
  }
}

inline void noteScale(Cache& t, const yoga::Node* n) {
  t.mixedScales = t.mixedScales ||
      n->getConfig()->getPointScaleFactor() != t.config->getPointScaleFactor();
}
inline double scaleOf(const Cache& t, uint32_t i) {
  return t.mixedScales ? t.nodes[i]->getConfig()->getPointScaleFactor()
                       : static_cast<double>(t.scale);
}

// Slot i is new.
void initSlot(
    Cache& t,
    uint32_t i,
    yoga::Node* node,
    uint32_t parent,
    uint32_t depth) {
  if (canHold(node, t.nodes[parent])) {
    claim(t, node);
  } else {
    t.unfit = true;
  }
  t.mixedConfigs = t.mixedConfigs || node->getConfig() != t.config;
  noteScale(t, node);
  t.nodes[i] = node;
  t.parent[i] = parent;
  t.depth[i] = depth;
  t.out[i] = storedFrame(node);
  t.isMeasure[i] = node->hasMeasureFunc() ? 1 : 0;
  t.live[i] = 1;
  t.hadOv[i] = node->getLayout().hadOverflow() ? 1 : 0;
  t.hide[i] = isHidden(node, i == 0);
  t.opaque[i] = !t.hide[i] && isDelegated(node);
  roundAgain(t, i);
  t.inel[i] = eligible(node, t.config, i == 0) ? 0 : 1;
  t.inelCount += t.inel[i];
  if (t.packed) {
    packSlot(t, i);
  }
  ++t.liveCount;
}

// Moves `len` consecutive slots src.. to dst.. (non-overlapping), under p.
void moveRun(Cache& t, uint32_t dst, uint32_t src, uint32_t len, uint32_t p) {
  eachSlotArray(t, [&](auto& v, const auto& /*initial*/) {
    std::copy(v.begin() + src, v.begin() + src + len, v.begin() + dst);
  });
  for (uint32_t k = 0; k < len; ++k) {
    const uint32_t d = dst + k;
    t.parent[d] = p;
    t.live[src + k] = 0;
    if (t.dirtyFlag[d]) {
      t.dirtyList.push_back(d); // the stale src entry is skipped (dead)
    }
    if (t.again[d]) {
      t.againList.push_back(d);
    }
    if (t.visited[d] == t.passEpoch) {
      t.visitedList.push_back(d);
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
  const uint32_t base = t.slots;
  const auto& rk = trackedChildren(t.nodes[r], t.hide[r]);
  t.first[r] = base;
  t.count[r] = static_cast<uint32_t>(rk.size());
  for (yoga::Node* k : rk) {
    tQN.push_back(k);
    tQP.push_back(r);
  }
  for (size_t v = 0; v < tQN.size(); ++v) {
    const auto& kids = trackedChildren(tQN[v], isHidden(tQN[v], false));
    tQF.push_back(base + static_cast<uint32_t>(tQN.size()));
    tQC.push_back(static_cast<uint32_t>(kids.size()));
    for (yoga::Node* k : kids) {
      tQN.push_back(k);
      tQP.push_back(base + static_cast<uint32_t>(v));
    }
  }
  growTo(t, base + static_cast<uint32_t>(tQN.size()));
  for (yoga::Node* node : tQN) {
    node->setFastPathStamp(0); // it may have been elsewhere in this tree
  }
  for (size_t v = 0; v < tQN.size(); ++v) {
    const uint32_t slot = base + static_cast<uint32_t>(v);
    initSlot(t, slot, tQN[v], tQP[v], t.depth[tQP[v]] + 1);
    t.first[slot] = tQF[v];
    t.count[slot] = tQC[v];
  }
}

// Forgets the subtree at slot r, which the parent no longer has. Its nodes may
// have been freed, and are not used.
void dropSubtree(Cache& t, uint32_t r) {
  std::vector<uint32_t>& st = t.subtree; // scratch
  st.clear();
  st.push_back(r);
  for (size_t k = 0; k < st.size(); ++k) {
    const uint32_t i = st[k];
    for (uint32_t j = 0; j < t.count[i]; ++j) {
      st.push_back(t.first[i] + j);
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

// Whether slot s, a child of some node, still has what there is to know about
// `node`, which that node has as a child now, and about all nodes below it,
// but for what their dirty flags tell.
//
// If the node was not removed meanwhile, what else could change it would have
// revoked the cache. If it was, and was put back, nothing but a layout of the
// tree it was in meanwhile can hide changes below it: the fast path's claims
// the nodes, and layouts by the regular algorithm are counted. (It is clean
// without a layout if YGNodeSetChildren removed it.)
inline bool holds(const Cache& t, uint32_t s, const yoga::Node* node) {
  if (t.nodes[s] != node) {
    return false;
  }
  const uint32_t stamp = node->getFastPathStamp();
  return stamp == t.id ||
      (stamp == (t.id | kDetached) && node->isDirty() &&
       gRegularLayouts.load(std::memory_order_relaxed) == t.regularLayouts);
}

// Node p's child list changed: build a new contiguous child block at the end,
// moving the children it still has (with their subtree links) and creating
// slots for the others, also if they were elsewhere in the tree.
void relink(Cache& t, uint32_t p) {
  const auto& kids = trackedChildren(t.nodes[p], t.hide[p]);
  const uint32_t oldF = t.first[p], oldK = t.count[p];
  const uint32_t newK = static_cast<uint32_t>(kids.size());
  const uint32_t newF = t.slots;
  growTo(t, newF + newK);
  t.used.assign(oldK, 0);
  std::vector<uint32_t>& match = t.match;
  match.assign(newK, kNone);
  const auto take = [&](uint32_t k, uint32_t j) {
    if (j >= oldK || t.used[j] || !holds(t, oldF + j, kids[k])) {
      return false;
    }
    match[k] = j;
    t.used[j] = 1;
    return true;
  };
  // Most of them are where they were, or still follow the same one.
  uint32_t missing = 0;
  for (uint32_t k = 0; k < newK; ++k) {
    if (!take(k, k) &&
        !(k > 0 && match[k - 1] != kNone && take(k, match[k - 1] + 1))) {
      ++missing;
    }
  }
  if (missing != 0 && oldK != 0) {
    // The old children by address (open addressing; index + 1, 0 for none).
    std::vector<uint32_t>& table = t.table;
    size_t size = 4;
    while (size < 2 * static_cast<size_t>(oldK)) {
      size *= 2;
    }
    table.assign(size, 0);
    const auto place = [&](const yoga::Node* node) {
      return (reinterpret_cast<uintptr_t>(node) / alignof(yoga::Node) *
              static_cast<uintptr_t>(0x9E3779B1u)) >>
          7 &
          (size - 1);
    };
    for (uint32_t j = 0; j < oldK; ++j) {
      if (!t.used[j]) {
        size_t at = place(t.nodes[oldF + j]);
        while (table[at] != 0) {
          at = (at + 1) & (size - 1);
        }
        table[at] = j + 1;
      }
    }
    for (uint32_t k = 0; k < newK; ++k) {
      if (match[k] != kNone) {
        continue;
      }
      for (size_t at = place(kids[k]); table[at] != 0;
           at = (at + 1) & (size - 1)) {
        if (t.nodes[oldF + table[at] - 1] == kids[k]) {
          take(k, table[at] - 1);
          break;
        }
      }
    }
  }
  for (uint32_t j = 0; j < oldK; ++j) {
    if (!t.used[j]) {
      dropSubtree(t, oldF + j);
    }
  }
  for (uint32_t k = 0; k < newK; ++k) {
    if (match[k] == kNone) {
      kids[k]->setFastPathStamp(0);
    }
  }
  for (uint32_t k = 0; k < newK; ++k) {
    if (match[k] != kNone) {
      kids[k]->setFastPathStamp(t.id);
    }
  }
  const size_t stackBase = t.stack.size();
  for (uint32_t k = 0; k < newK;) {
    if (match[k] == kNone) {
      initSlot(t, newF + k, kids[k], p, t.depth[p] + 1);
      t.stack.push_back(newF + k); // new subtree root
      ++k;
      continue;
    }
    uint32_t len = 1;
    while (k + len < newK && match[k + len] == match[k] + len) {
      ++len;
    }
    moveRun(t, newF + k, oldF + match[k], len, p);
    t.garbage += len;
    k += len;
  }
  t.first[p] = newF;
  t.count[p] = newK;
  const size_t newEnd = t.stack.size();
  for (size_t k = stackBase; k < newEnd; ++k) {
    const uint32_t r = t.stack[k];
    const uint32_t before = t.slots;
    buildSubtree(t, r);
    markDirtySlot(t, r);
    for (uint32_t s = before; s < t.slots; ++s) {
      markDirtySlot(t, s);
    }
  }
  t.stack.resize(stackBase);
  t.orderDirty = true;
}

void rebuildOrder(Cache& t) {
  if (!t.orderDirty) {
    return;
  }
  t.order.clear();
  t.order.push_back(0);
  t.hidden.clear();
  t.delegated.clear();
  for (size_t k = 0; k < t.order.size(); ++k) {
    const uint32_t i = t.order[k];
    if (t.hide[i]) {
      t.hidden.push_back(i);
    }
    if (t.opaque[i]) {
      t.delegated.push_back(i);
    }
    for (uint32_t j = 0; j < t.count[i]; ++j) {
      t.order.push_back(t.first[i] + j);
    }
  }
  t.orderDirty = false;
}

// Returns false if a clone callback changed a config: the regular algorithm
// looks at it after cloning.
bool cloneChildren(yoga::Node* n) {
  const uint32_t version = n->getConfig()->getVersion();
  n->cloneChildrenIfNeeded();
  return version == n->getConfig()->getVersion();
}

enum class Build : uint8_t { kDone, kIneligible, kUnfit };

// Full flatten. Topology and eligibility are read first; with
// `abortIfIneligible` the walk stops at the first unsupported node. Styles are
// packed only if the whole tree is eligible.
Build buildFull(
    Cache& t,
    yoga::Node* root,
    const Config* config,
    bool abortIfIneligible) {
  t.valid = false;
  if (!t.id.renew()) {
    return Build::kUnfit;
  }
  t.root = root;
  t.config = config;
  t.webDefaults = config->useWebDefaults();
  t.mixedConfigs = false;
  t.mixedScales = false;
  t.persistent = config->hasCloneNodeCallback();
  t.configChanges = gConfigChanges.load(std::memory_order_relaxed);
  t.unfit = false;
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
    const bool whole = t.persistent && isKeptWhole(n);
    const uint8_t bad = eligible(n, config, i == 0) ? 0 : 1;
    if (bad && abortIfIneligible) {
      return Build::kIneligible;
    }
    t.inel.push_back(bad);
    inelCount += bad;
    const auto& kids = trackedChildren(n, whole || isHidden(n, i == 0));
    if (t.persistent && !kids.empty()) {
      // It is dirty and so are the ones above, so the regular algorithm would
      // lay it out, and begin by doing this.
      if (!cloneChildren(n)) {
        return Build::kUnfit;
      }
    }
    t.first.push_back(static_cast<uint32_t>(t.nodes.size()));
    t.count.push_back(static_cast<uint32_t>(kids.size()));
    const uint32_t d = t.depth[i] + 1;
    for (yoga::Node* k : kids) {
      if (!canHold(k, n)) {
        return Build::kUnfit;
      }
      t.nodes.push_back(k);
      t.parent.push_back(static_cast<uint32_t>(i));
      t.depth.push_back(d);
    }
  }
  gRebuilds.fetch_add(1, std::memory_order_relaxed);
  const uint32_t n = static_cast<uint32_t>(t.nodes.size());
  t.slots = n;
  t.retyped.clear();
  t.manyRetyped = false;
  t.remeasured.clear();
  // The arrays that the walk above did not fill.
  eachSlotArray(t, [&](auto& v, const auto& initial) {
    const auto is = [&](const auto& built) {
      return static_cast<const void*>(&v) == static_cast<const void*>(&built);
    };
    if (!is(t.nodes) && !is(t.first) && !is(t.count) && !is(t.parent) &&
        !is(t.depth) && !is(t.inel)) {
      v.assign(n, initial);
    }
  });
  t.rq.clear();
  t.rq.resize(n);
  if (t.persistent) {
    t.room = n + std::max(n / 2, t.wantedRoom);
    eachSlotArray(
        t, [&](auto& v, const auto& /*initial*/) { v.reserve(t.room); });
    t.rq.in.reserve(t.room);
  }
  t.inelCount = inelCount;
  t.liveCount = n;
  t.garbage = 0;
  t.packed = inelCount == 0;
  t.layoutEpoch = kFirstEpoch;
  fastPathNoteChanged(root); // for a cache of another thread
  for (uint32_t i = 0; i < n; ++i) {
    yoga::Node* node = t.nodes[i];
    if (!t.persistent) {
      claim(t, node);
    }
    t.mixedConfigs = t.mixedConfigs || node->getConfig() != config;
    noteScale(t, node);
    t.live[i] = 1;
    t.out[i] = storedFrame(node);
    t.hadOv[i] = node->getLayout().hadOverflow() ? 1 : 0;
    t.isMeasure[i] = t.count[i] == 0 && node->hasMeasureFunc();
    t.hide[i] = isHidden(node, i == 0);
    t.opaque[i] = !t.hide[i] && isDelegated(node);
    if (t.persistent && !t.hide[i] && !t.opaque[i] && isKeptWhole(node)) {
      t.opaque[i] = t.lazy[i] = 1;
    }
    if (t.packed) {
      packSlot(t, i);
    }
  }
  if (t.unfit) {
    return Build::kUnfit;
  }
  if (!t.persistent) {
    root->setFastPathStamp(t.id | kRoot);
  }
  t.againList.clear();
  t.visitedList.clear();
  t.passEpoch = kFirstEpoch + 1;
  t.roundAll = true;
  t.notFinite = t.veryFar = t.farOut = false;
  t.orderDirty = true;
  rebuildOrder(t);
  t.dirtyList.clear();
  t.haveLayout = false;
  t.trusted = false;
  t.outStale = false;
  t.fallbackStreak = 0;
  t.valid = true;
  return Build::kDone;
}

void packAll(Cache& t) {
  rebuildOrder(t);
  for (uint32_t i : t.order) {
    packSlot(t, i);
    t.fresh[i] = t.box[i] = 1;
    t.out[i] = storedFrame(t.nodes[i]);
    t.outOv[i] = 2;
  }
  t.packed = true;
  t.haveLayout = false;
}

// Rewrites slots in BFS order once garbage dominates (amortised O(1)).
void compact(Cache& t) {
  rebuildOrder(t);
  const uint32_t n = static_cast<uint32_t>(t.order.size());
  std::vector<uint32_t> newIdx(t.slots, kNone);
  for (uint32_t k = 0; k < n; ++k) {
    newIdx[t.order[k]] = k;
  }
  eachSlotArray(t, [&](auto& v, const auto& /*initial*/) {
    std::remove_reference_t<decltype(v)> moved(n);
    for (uint32_t k = 0; k < n; ++k) {
      moved[k] = v[t.order[k]];
    }
    v.swap(moved);
  });
  t.slots = n;
  for (uint32_t k = 0; k < n; ++k) {
    t.first[k] = t.count[k] != 0 ? newIdx[t.first[k]] : 0;
    t.parent[k] = k == 0 ? kNone : newIdx[t.parent[k]];
  }
  t.againList.clear();
  t.visitedList.clear();
  for (uint32_t k = 0; k < n; ++k) {
    if (t.again[k]) {
      t.againList.push_back(k);
    }
    if (t.visited[k] == t.passEpoch && t.count[k] != 0) {
      t.visitedList.push_back(k);
    }
  }
  std::vector<uint32_t> dl;
  for (uint32_t d : t.dirtyList) {
    if (d < newIdx.size() && newIdx[d] != kNone && t.dirtyFlag[newIdx[d]]) {
      dl.push_back(newIdx[d]);
    }
  }
  std::sort(dl.begin(), dl.end());
  dl.erase(std::unique(dl.begin(), dl.end()), dl.end());
  t.dirtyList.swap(dl);
  t.garbage = 0;
  t.rq = DepthQ{};
  t.rq.resize(n);
  t.orderDirty = true;
  rebuildOrder(t);
}

void processDirtyNode(Cache& t, uint32_t i) {
  yoga::Node* n = t.nodes[i];
  const uint8_t hide = isHidden(n, i == 0);
  const uint8_t opaque = !hide && isDelegated(n);
  if (hide != t.hide[i] || opaque != t.opaque[i]) {
    t.hide[i] = hide;
    t.opaque[i] = opaque;
    t.orderDirty = true;
  }
  t.openBelow[i] = 1; // the regular algorithm may lay this change out
  const auto& kids = trackedChildren(n, hide);
  bool same = kids.size() == t.count[i];
  const uint32_t f = t.first[i];
  for (const yoga::Node* kid : kids) {
    t.unfit = t.unfit || kid->getOwner() != n; // shared with another tree
  }
  for (size_t k = 0; same && k < kids.size(); ++k) {
    same = holds(t, f + k, kids[k]);
    if (same) {
      kids[k]->setFastPathStamp(t.id);
    }
  }
  if (!same) {
    const size_t sp = t.stack.size();
    relink(t, i);
    t.stack.resize(sp);
  }
  t.isMeasure[i] = n->hasMeasureFunc() && t.count[i] == 0 ? 1 : 0;
  t.mixedConfigs = t.mixedConfigs || n->getConfig() != t.config;
  noteScale(t, n);
  const uint8_t bad = eligible(n, t.config, i == 0) ? 0 : 1;
  t.inelCount += bad;
  t.inelCount -= t.inel[i];
  t.inel[i] = bad;
  if (t.packed) {
    packSlot(t, i);
  }
  t.fresh[i] = t.box[i] = 1;
  t.out[i] = storedFrame(n);
  t.hadOv[i] = n->getLayout().hadOverflow() ? 1 : 0;
  t.outOv[i] = 2;
  markDirtySlot(t, i);
}

// Collects the dirty part of the tree. When trusted, Yoga's dirty flags
// propagate to the root, so only dirty paths are visited. Otherwise (after
// the regular algorithm ran, which can leave nodes dirty and break that
// propagation) every node is visited. Returns false, and drops the cache, if
// the tree cannot be cached anymore.
bool refresh(Cache& t) {
  t.config = t.root->getConfig();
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
  if (!t.remeasured.empty()) {
    // Those that are dirty were just read again.
    std::sort(t.remeasured.begin(), t.remeasured.end());
    for (uint32_t i = 0; i < t.slots; ++i) {
      t.unfit = t.unfit ||
          (t.live[i] &&
           std::binary_search(
               t.remeasured.begin(), t.remeasured.end(), t.nodes[i]) &&
           !t.nodes[i]->isDirty());
    }
    t.remeasured.clear();
  }
  if (t.unfit) {
    t = Cache{}; // also what is pending
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

inline uint32_t alignOf(const GLPacked& c, const GLPacked& parent) {
  const uint32_t al = gl_align_self(c.flags);
  return al != 0u ? al : gl_align_items(parent.flags);
}

// Yoga computeFlexBasisForChildren: if the main size of slot i is exact and
// exactly one child is flexible and can both grow and shrink, that child's
// flex basis is 0 and its content is not measured for it. Returns the child's
// index among i's children, or kNone.
uint32_t singleFlexChild(const Cache& t, uint32_t i, bool mainExact) {
  if (!mainExact) {
    return kNone;
  }
  uint32_t single = kNone;
  for (uint32_t j = 0; j < t.count[i]; ++j) {
    const GLPacked& c = t.st[t.first[i] + j];
    if ((c.grow != 0.0f || c.shrink != 0.0f) &&
        (c.flags & GL_FLAG_ABSOLUTE) == 0) {
      if (single != kNone || std::fabs(c.grow) < 1e-4f ||
          std::fabs(c.shrink) < 1e-4f) {
        return kNone;
      }
      single = j;
    }
  }
  return single;
}

// Whether the regular algorithm, when it reaches slot i in its final layout,
// visits it instead of reusing its last layout.
inline bool isVisited(const Cache& t, uint32_t i) {
  return t.laid[i] == t.layoutEpoch && t.real[i] != 0;
}

// Whether the pixel grid values are exact floats, at any offset.
inline bool exactGrid(double scale) {
  int exponent = 0;
  return scale == 0.0 || std::frexp(scale, &exponent) == 0.5;
}

// The absolute position of slot i, that its children are rounded at. Keeps the
// ones of nodes that are not written, and not rounded in this layout: the next
// ones that need it are often below the same ones.
std::pair<double, double> absolutePosition(Cache& t, uint32_t i) {
  uint32_t above = i, steps = 0;
  const auto known = [&](uint32_t k) {
    return k == 0 || t.written[k] || t.rounded[k] == t.passEpoch;
  };
  while (!known(above) && t.placeEpoch[above] != t.passEpoch) {
    above = t.parent[above];
    ++steps;
  }
  double x = known(above) ? t.absX[above] : t.placeX[above];
  double y = known(above) ? t.absY[above] : t.placeY[above];
  std::vector<uint32_t>& path = t.subtree; // scratch
  path.clear();
  for (uint32_t k = i; path.size() < steps; k = t.parent[k]) {
    path.push_back(k);
  }
  for (size_t k = path.size(); k-- > 0;) {
    const uint32_t below = path[k];
    x += t.out[below].x;
    y += t.out[below].y;
    t.placeX[below] = x;
    t.placeY[below] = y;
    t.placeEpoch[below] = t.passEpoch;
  }
  return {x, y};
}

// Whether rounding an edge at v could go either way if v was slightly off.
inline bool nearHalfPixel(double v, double scale) {
  v *= scale;
  return !(std::fabs(v - std::floor(v) - 0.5) > 0.02) || std::fabs(v) > 65536.0;
}

// Whether rounding depends on no more than the offset from the pixel grid.
inline bool isExact(const Cache& t, double scale) {
  return exactGrid(scale) && !t.veryFar;
}

// A node is placed there.
inline void notePlace(Cache& t, double x, double y) {
  t.farOut = t.farOut || !(std::fabs(x) <= 1e6 && std::fabs(y) <= 1e6);
  if (!(std::fabs(x) < 1e9 && std::fabs(y) < 1e9)) {
    t.veryFar = true;
    t.notFinite = t.notFinite || !std::isfinite(x) || !std::isfinite(y);
  }
}

// Whether doubles are too coarse at this position to round a frame to the same
// floats as at any other with the same offset from the pixel grid.
inline bool isFar(double x, double y) {
  return std::fabs(x) > 1e6 || std::fabs(y) > 1e6;
}

// Slot i got this rounded frame.
inline void noteFrame(Cache& t, uint32_t i, const float4& r, double scale) {
  const double largest = std::max(
      {std::fabs(r.x), std::fabs(r.y), std::fabs(r.z), std::fabs(r.w)});
  if (largest * scale > 32768.0 &&
      (!exactGrid(scale) || largest * scale > 8388608.0)) {
    while (i != 0 && !t.coarseBelow[t.parent[i]]) {
      i = t.parent[i];
      t.coarseBelow[i] = 1;
    }
  }
}

// Whether a rounded frame is on the pixel grid up to float precision, so that
// rounding it again keeps it, unless its edges are close to half a pixel.
inline bool onPixelGrid(const float4& r, double scale) {
  const auto on = [scale](float v) {
    const double s = v * scale;
    return std::fabs(s - std::nearbyint(s)) < 5e-5;
  };
  return on(r.x) && on(r.y) && on(r.z) && on(r.w);
}

// roundValueToPixelGrid, with the same result for every value, but inline and
// without a branch on the direction, which is as good as random.
inline double
roundToPixelGrid(double value, double scale, bool forceCeil, bool forceFloor) {
  const double scaled = value * scale;
  double fractional = std::copysign(scaled - std::trunc(scaled), scaled);
  if (fractional < 0) {
    ++fractional;
  }
  // `fractional` is at least 0 and at most 1, or NaN, for which every
  // comparison is false. A value within 0.0001 of a whole number rounds to it
  // also when rounding is forced, and a fraction just below 0.5 rounds up.
  constexpr double tolerance = 0.0001;
  const bool up = forceCeil ? fractional >= tolerance
      : forceFloor          ? 1.0 - fractional < tolerance
                            : 0.5 - fractional < tolerance;
  const double rounded = scaled - fractional + static_cast<double>(up);
  return rounded / scale;
}

// Pixel-grid rounding of one node (same math as roundLayoutResultsToPixelGrid)
// at absX, absY from frame r, and write-back if the result changed.
void writeRounded(
    Cache& t,
    uint32_t i,
    double scale,
    const float4& r,
    bool written) {
  yoga::Node* node = t.nodes[i];
  const double ax = t.absX[i], ay = t.absY[i];
  float4 o = r;
  if (scale != 0.0) {
    const bool txt = node->getNodeType() == NodeType::Text;
    o.x = float(roundToPixelGrid(r.x, scale, false, txt));
    o.y = float(roundToPixelGrid(r.y, scale, false, txt));
    const double sw = double(r.z) * scale, sh = double(r.w) * scale;
    const bool fracW = !yoga::inexactEquals(std::round(sw), sw);
    const bool fracH = !yoga::inexactEquals(std::round(sh), sh);
    o.z = txt && !fracW ? float(std::round(sw) / scale)
                        : float(
                              roundToPixelGrid(ax + r.z, scale, txt, false) -
                              roundToPixelGrid(ax, scale, false, txt));
    o.w = txt && !fracH ? float(std::round(sh) / scale)
                        : float(
                              roundToPixelGrid(ay + r.w, scale, txt, false) -
                              roundToPixelGrid(ay, scale, false, txt));
    if (!written && (!sameFrame(o, r) || (txt && (fracW || fracH)))) {
      // Rounding it once more may change it once more: a coordinate that is
      // not a multiple of the pixel size as a float can be off by too much.
      roundAgain(t, i);
    }
  }
  noteFrame(t, i, o, scale);
  if (!written) {
    if (!sameFrame(o, t.out[i])) {
      LayoutResults& L = node->getLayout();
      L.setPosition(PhysicalEdge::Left, o.x);
      L.setPosition(PhysicalEdge::Top, o.y);
      L.setDimension(Dimension::Width, o.z);
      L.setDimension(Dimension::Height, o.w);
      t.out[i] = o;
      t.computedX[i] = NAN;
    }
  } else {
    t.computedX[i] = ax;
    t.computedY[i] = ay;
    const bool force = t.fresh[i] != 0;
    t.fresh[i] = 0;
    if (force || !sameFrame(o, t.out[i])) {
      LayoutResults& L = node->getLayout();
      node->setLayoutPosition(o.x, PhysicalEdge::Left);
      node->setLayoutPosition(o.y, PhysicalEdge::Top);
      L.setDimension(Dimension::Width, o.z);
      L.setDimension(Dimension::Height, o.w);
      t.out[i] = o;
    }
  }
}

inline void writeOverflow(Cache& t, uint32_t i) {
  if (t.outOv[i] != t.hadOv[i]) {
    t.nodes[i]->setLayoutHadOverflow(t.hadOv[i] != 0);
    t.outOv[i] = t.hadOv[i];
  }
}

// Stores what the regular algorithm does for every child of a node it lays out,
// also if its frame stays the same: hasNewLayout, the size before rounding, and
// the trailing positions. Those are its margins, but reverse containers place
// their children from the end.
void writeUnrounded(Cache& t, uint32_t i, bool trailing) {
  const float4 r = t.rect[i];
  t.nodes[i]->setHasNewLayout(true);
  LayoutResults& L = t.nodes[i]->getLayout();
  L.setRawDimension(Dimension::Width, r.z);
  L.setRawDimension(Dimension::Height, r.w);
  L.setMeasuredDimension(Dimension::Width, r.z);
  L.setMeasuredDimension(Dimension::Height, r.w);
  if (!trailing) {
    return;
  }
  float right = t.st[i].margin[2], bottom = t.st[i].margin[3];
  if ((t.st[i].flags & GL_FLAG_INSETS) != 0) {
    right += t.rel[i].x;
    bottom += t.rel[i].y;
  }
  if (i != 0) {
    const uint32_t direction = gl_dir(t.st[t.parent[i]].flags);
    if (direction == GL_ROW_REVERSE) {
      right = t.pos[i].x;
    } else if (direction == GL_COLUMN_REVERSE) {
      bottom = t.pos[i].y;
    }
  }
  L.setPosition(PhysicalEdge::Right, right);
  L.setPosition(PhysicalEdge::Bottom, bottom);
}

// Rounds slot i, unless it is hidden. Returns true if the children must be
// re-rounded too. always: its frame may not come from this pixel grid.
bool roundAndWrite(Cache& t, uint32_t i, double scale, bool always = false) {
  if (t.hide[i]) { // see writeHidden
    t.written[i] = 0;
    t.computedX[i] = NAN;
    t.fresh[i] = t.box[i] = 1; // to be written once it is visible again
    return false;
  }
  const bool written = i == 0 || t.written[i];
  // The regular algorithm stores the computed frame of a node it writes, and
  // rounds the last, already rounded one of any other.
  const float4 r = written ? t.rect[i] : t.out[i];
  double px = 0.0, py = 0.0;
  if (written && i != 0) { // its parent was visited, so written as well
    px = t.absX[t.parent[i]];
    py = t.absY[t.parent[i]];
  } else if (i != 0) {
    std::tie(px, py) = absolutePosition(t, t.parent[i]);
  }
  const double ax = px + r.x, ay = py + r.y;
  notePlace(t, ax, ay);
  const bool exact = isExact(t, scale);
  // Where it is now (or nowhere, if a size is infinite), or was before.
  const bool far = !std::isfinite(ax) || !std::isfinite(ay) ||
      (!exact && (isFar(ax, ay) || isFar(t.absX[i], t.absY[i])));
  // Children need re-rounding only if this node moved by a non-whole-pixel
  // amount (rounded relative positions and sizes are invariant under
  // whole-pixel shifts; without rounding nothing depends on absolute
  // positions).
  bool absChanged = false;
  if (scale != 0.0 && (ax != t.absX[i] || ay != t.absY[i])) {
    const double dx = (ax - t.absX[i]) * scale, dy = (ay - t.absY[i]) * scale;
    absChanged = !(std::fabs(dx - std::round(dx)) < 1e-9 &&
                   std::fabs(dy - std::round(dy)) < 1e-9) ||
        far || (!exact && t.farOut); // what is below may be far out
  }
  const bool roundedLast = t.rounded[i] + 1 >= t.passEpoch;
  t.absX[i] = ax;
  t.absY[i] = ay;
  t.rounded[i] = t.passEpoch;
  const auto nearHalf = [&]() {
    return nearHalfPixel(ax, scale) || nearHalfPixel(ay, scale);
  };
  if (written ? t.fresh[i] || ax != t.computedX[i] || ay != t.computedY[i]
              : scale != 0.0 &&
              (always || far || t.fresh[i] || nearHalf() ||
               !onPixelGrid(r, scale))) {
    writeRounded(t, i, scale, r, written);
  }
  writeOverflow(t, i);
  if (t.visited[i] == t.passEpoch) {
    return absChanged;
  }
  // Its children keep whole-pixel frames: where they are only matters to them
  // if these are not exact floats and some edge is close to half a pixel, or if
  // they are not whole pixels after all. Then each rounding may change them,
  // unless the last layout did it at the same place and changed nothing.
  return (absChanged && (far || (!exact && t.farOut))) ||
      ((absChanged || !roundedLast) &&
       (t.coarseBelow[i] != 0 || (!exact && nearHalf())));
}

// Whether a node below n is dirty, or not owned by its parent here: then the
// subtree can change without the root being marked dirty.
bool isOpenBelow(const yoga::Node* n) {
  for (const yoga::Node* c : n->getChildren()) {
    if (c->isDirty() || c->getOwner() != n || isOpenBelow(c)) {
      return true;
    }
  }
  return false;
}

bool hasSharedBelow(const yoga::Node* n) {
  for (const yoga::Node* c : n->getChildren()) {
    if (c->getOwner() != n || hasSharedBelow(c)) {
      return true;
    }
  }
  return false;
}

// Stamps what is below hidden node n, which has no slots. With the cache's id:
// the cache relies on hearing of changes. With 0: no cache may take it for
// unchanged.
void stampBelow(const yoga::Node* n, uint32_t stamp) {
  for (yoga::Node* c : n->getChildren()) {
    if (c->getOwner() == n) {
      c->setFastPathStamp(stamp);
      stampBelow(c, stamp);
    }
  }
}

// Whether zeroOutLayoutRecursively would leave everything below n as it is: the
// nodes are still zeroed out and have hasNewLayout set. Compares only what any
// layout, and removing a node from its owner, changes; the function itself
// compares all of every layout.
bool isZeroedOutBelow(const yoga::Node* n) {
  for (const yoga::Node* c : n->getChildren()) {
    const LayoutResults& L = c->getLayout();
    if (!c->getHasNewLayout() || !wasZeroedOut(c) ||
        L.dimension(Dimension::Width) != 0.0f ||
        L.dimension(Dimension::Height) != 0.0f ||
        L.computedFlexBasis.isDefined() || !isZeroedOutBelow(c)) {
      return false;
    }
  }
  return true;
}

// Rounds the layouts of hidden node n and below it to the pixel grid, as
// roundLayoutResultsToPixelGrid does. Rounding keeps a zeroed out layout, and
// one that was never computed, as it is. (Others it may change every time: the
// node may have been laid out on its own.)
void roundHidden(yoga::Node* n, double left, double top) {
  const LayoutResults& L = n->getLayout();
  const auto blank = [](float v) { return v == 0.0f || std::isnan(v); };
  if (L.position(PhysicalEdge::Left) != 0.0f ||
      L.position(PhysicalEdge::Top) != 0.0f ||
      !blank(L.dimension(Dimension::Width)) ||
      !blank(L.dimension(Dimension::Height))) {
    roundLayoutResultsToPixelGrid(n, left, top);
    return;
  }
  for (yoga::Node* c : n->getChildren()) {
    if (c->getOwner() == n) {
      roundHidden(c, left, top);
    }
  }
}

// Leaves the hidden subtrees as the regular algorithm does: zeroed out by the
// layout of the hidden node's parent, and otherwise only rounded with the rest
// of the tree.
void writeHidden(Cache& t) {
  if (!t.rootVisited) {
    return; // it reuses the layout of the whole tree
  }
  for (uint32_t h : t.hidden) {
    yoga::Node* n = t.nodes[h];
    const uint32_t p = t.parent[h];
    if (t.visited[p] == t.passEpoch) {
      if (t.persistent) {
        zeroOutLayoutRecursively(n);
        n->setDirty(false);
        t.st[h].kept = -1.0f;
        t.out[h] = {0.0f, 0.0f, 0.0f, 0.0f};
        t.outOv[h] = 0;
        continue;
      }
      if (isZeroedOutBelow(n)) {
        n->getLayout() = {};
        n->setLayoutDimension(0, Dimension::Width);
        n->setLayoutDimension(0, Dimension::Height);
        n->setHasNewLayout(true);
      } else {
        zeroOutLayoutRecursively(n);
      }
      n->setDirty(false);
      t.openBelow[h] = isOpenBelow(n);
      stampBelow(n, t.openBelow[h] ? 0 : uint32_t(t.id));
      t.st[h].kept = -1.0f;
      t.out[h] = {0.0f, 0.0f, 0.0f, 0.0f};
      t.outOv[h] = 0;
    } else if (t.openBelow[h]) {
      stampBelow(n, 0);
    } else if (!t.notFinite) {
      continue;
    }
    if (t.scale != 0.0f) {
      const auto [x, y] = absolutePosition(t, p);
      if (!std::isfinite(x) || !std::isfinite(y)) {
        roundLayoutResultsToPixelGrid(n, x, y); // even a zero becomes NaN
        t.out[h] = storedFrame(n);
      } else if (t.openBelow[h] && t.visited[p] != t.passEpoch) {
        roundHidden(n, x, y);
        t.out[h] = storedFrame(n);
      }
    }
  }
}

// Rounds what is below the nodes that the regular algorithm laid out, at each
// layout, as it does.
void roundDelegated(Cache& t) {
  if (!t.rootVisited) {
    return;
  }
  for (const uint32_t i : t.delegated) {
    if (!t.opaque[i]) {
      continue; // it was expanded
    }
    const auto [x, y] = absolutePosition(t, i);
    for (yoga::Node* c : t.nodes[i]->getChildren()) {
      if (c->getOwner() == t.nodes[i]) {
        roundLayoutResultsToPixelGrid(c, x, y);
      }
    }
  }
}

// Writes the layout in the arrays to the nodes the regular algorithm would
// write, and rounds the nodes that its rounding of the whole tree may change.
void writeLayouts(Cache& t, double scale) {
  // (In a copy-on-write tree a node below a clean one may be dirty. It stays so
  // unless it is laid out.)
  const auto markClean = [&](uint32_t i) {
    if (!t.persistent || t.written[i] || i == 0) {
      t.nodes[i]->setDirty(false);
    }
  };
  const auto visit = [&](uint32_t i) {
    t.visited[i] = t.passEpoch;
    if (t.opaque[i]) {
      return; // its own layout did it
    }
    t.nodes[i]->getLayout().cachedLayout = t.layoutCache[i];
    if (t.count[i] != 0) {
      t.visitedList.push_back(i);
    }
  };
  t.rootVisited = isVisited(t, 0);
  if (!t.rootVisited) {
    // It reuses the layout of the whole tree, and rounds only the root.
    t.rq.clear();
    t.computedX[0] = NAN;
    writeUnrounded(t, 0, true);
    const double x = t.absX[0], y = t.absY[0];
    roundAndWrite(t, 0, scale);
    // What is below was not rounded where the root is now.
    t.roundAll = t.roundAll || x != t.absX[0] || y != t.absY[0];
    for (uint32_t i : t.order) {
      t.nodes[i]->setDirty(false);
    }
    return;
  }
  if (++t.passEpoch == 0) {
    for (auto* epochs :
         {&t.visited, &t.rounded, &t.placeEpoch, &t.stillEpoch}) {
      std::fill(epochs->begin(), epochs->end(), 0);
    }
    t.passEpoch = 2; // none was rounded in the last layout, 1
  }
  if (t.roundAll) {
    t.roundAll = false;
    t.rq.clear();
    for (uint32_t i : t.againList) {
      t.again[i] = 0;
    }
    t.againList.clear();
    t.visitedList.clear();
    for (uint32_t i : t.order) {
      t.computedX[i] = NAN;
      const bool written = i == 0 || t.visited[t.parent[i]] == t.passEpoch;
      t.written[i] = written ? 1 : 0;
      const double own = scaleOf(t, i);
      if (t.hide[i]) {
        markClean(i);
        roundAndWrite(t, i, own);
        continue;
      }
      if (written) {
        if (i == 0 || isVisited(t, i)) {
          visit(i);
        }
      }
      if (written) {
        const uint32_t p = t.parent[i];
        t.absX[i] = (i == 0 ? 0.0 : t.absX[p]) + t.rect[i].x;
        t.absY[i] = (i == 0 ? 0.0 : t.absY[p]) + t.rect[i].y;
        t.rounded[i] = t.passEpoch;
        notePlace(t, t.absX[i], t.absY[i]);
        writeUnrounded(t, i, true);
        writeRounded(t, i, own, t.rect[i], true);
        writeOverflow(t, i);
      } else {
        if (t.persistent && t.pass[i].epoch == t.layoutEpoch) {
          // Only embedders that compare whole layouts see this.
          LayoutResults& L = t.nodes[i]->getLayout();
          L.setMeasuredDimension(Dimension::Width, t.M[i].x);
          L.setMeasuredDimension(Dimension::Height, t.M[i].y);
        }
        roundAndWrite(t, i, own, /*always=*/true);
      }
      markClean(i);
    }
    return;
  }
  writeUnrounded(t, 0, true);
  const bool exact = isExact(t, scale);
  std::vector<uint32_t>& before = t.walk;
  before.swap(t.visitedList);
  t.visitedList.clear();
  visit(0);
  for (size_t k = 0; k < t.visitedList.size(); ++k) {
    const uint32_t p = t.visitedList[k];
    // Its owner was rounded before, in this loop.
    const bool moved = roundAndWrite(t, p, scale);
    // Only changed nodes and children of reverse containers (or of what was
    // one) can have other trailing positions than before.
    const bool trailing = gl_dir(t.st[p].flags) >= 2u || t.dirtyFlag[p] != 0;
    for (uint32_t j = 0; j < t.count[p]; ++j) {
      const uint32_t c = t.first[p] + j;
      if (t.hide[c]) {
        continue;
      }
      writeUnrounded(
          t,
          c,
          trailing || t.fresh[c] != 0 || (t.st[c].flags & GL_FLAG_INSETS) != 0);
      if (!t.written[c]) {
        t.written[c] = 1;
        // Often it is where it was when last rounded like this: then it keeps
        // its frame, and so do the nodes below it (see roundAndWrite).
        const double x = t.absX[p] + t.rect[c].x, y = t.absY[p] + t.rect[c].y;
        const bool stayed =
            x == t.absX[c] && y == t.absY[c] && t.rounded[c] + 1 == t.passEpoch;
        const bool same = x == t.computedX[c] && y == t.computedY[c] &&
            !t.fresh[c] && t.outOv[c] == t.hadOv[c];
        if (same &&
            (stayed || t.count[c] == 0 ||
             (t.coarseBelow[c] == 0 &&
              (exact ||
               !(nearHalfPixel(x, scale) || nearHalfPixel(y, scale)))))) {
          t.absX[c] = x;
          t.absY[c] = y;
          t.rounded[c] = t.passEpoch;
        } else {
          t.rq.push(c, t.depth[c]);
        }
      } else if (moved) {
        t.rq.push(c, t.depth[c]);
      }
      if (isVisited(t, c)) {
        visit(c);
      }
    }
  }
  // The other way round: rounded from now on from their rounded frames. Owners
  // first, which nodes that got other slots meanwhile are not.
  const auto above = [&](uint32_t a, uint32_t b) {
    return t.depth[a] < t.depth[b];
  };
  if (!std::is_sorted(before.begin(), before.end(), above)) {
    std::stable_sort(before.begin(), before.end(), above);
  }
  for (uint32_t p : before) {
    if (!t.live[p] || t.visited[p] == t.passEpoch) {
      continue;
    }
    // Else it may move. (If p was not written now, neither was its parent
    // visited, which was visited in the last layout like p, and came before.)
    const bool known = !exact &&
        (p == 0 || t.written[p] ? !t.rq.contains(p)
                                : t.stillEpoch[t.parent[p]] == t.passEpoch);
    if (known) {
      t.stillEpoch[p] = t.passEpoch;
    }
    const auto [px, py] =
        known ? absolutePosition(t, p) : std::pair<double, double>{};
    for (uint32_t j = 0; j < t.count[p]; ++j) {
      const uint32_t c = t.first[p] + j;
      if (!t.written[c]) {
        continue;
      }
      t.written[c] = 0;
      if (exact) {
        continue;
      }
      const double x = px + t.out[c].x, y = py + t.out[c].y;
      if (known && !nearHalfPixel(x, scale) && !nearHalfPixel(y, scale) &&
          onPixelGrid(t.out[c], scale) && t.coarseBelow[c] == 0 &&
          !isFar(t.absX[c], t.absY[c]) && !t.rq.contains(c)) {
        t.absX[c] = x;
        t.absY[c] = y;
        t.rounded[c] = t.passEpoch;
      } else {
        t.rq.push(c, t.depth[c]);
      }
    }
  }
  before.swap(t.againList);
  t.againList.clear();
  for (uint32_t i : before) {
    if (t.again[i]) {
      t.again[i] = 0;
      if (t.live[i]) {
        t.rq.push(i, t.depth[i]);
      }
    }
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
}

// ---------------------------------------------------------------------------
// The regular algorithm's passes
// ---------------------------------------------------------------------------
// The functions below mirror calculateLayoutInternal, calculateLayoutImpl and
// computeFlexBasisForChildren for the supported subset: no wrapping, no
// percentages, no absolute nodes, left to right, and the default errata. They
// must make the same passes, in the same order: what the regular algorithm
// computes can depend on which measurements it asks a measure function for and
// which it answers from its caches, and on the hadOverflow and the flex basis
// that the last pass over a node left. They use and fill the same caches.
// A change of the regular algorithm has to be repeated here (the test
// random_trees_with_content_like_stock compares both).
namespace passes {

inline float bounded(const GLPacked& p, uint32_t a, float v) {
  // boundAxisWithinMinAndMax. Percentages of a negative size do not count.
  return v > p.maxv[a] && p.maxv[a] >= 0.0f ? p.maxv[a]
      : v < p.minv[a] && p.minv[a] >= 0.0f  ? p.minv[a]
                                            : v;
}
inline float boundedAndPadded(const GLPacked& p, uint32_t a, float v) {
  return yoga::maxOrDefined(bounded(p, a, v), gl_pb(p, a));
}

inline Dimension dimensionOf(uint32_t a) {
  return a == 0 ? Dimension::Width : Dimension::Height;
}

// What makes a container take the general version of `visit`, in its own flags
// or in a child's. The functions below with a parameter `any` are told at
// compile time that there is none of it.
constexpr uint32_t kGeneral = GL_FLAG_ABSOLUTE | GL_FLAG_SCROLL |
    GL_FLAG_PERCENT_SIZE | GL_FLAG_PERCENT_BOUNDS | GL_FLAG_AUTO_MARGINS |
    GL_FLAG_INSETS;

// Minimum and maximum sizes, percentages of the size `of` along that axis.
struct Bounds {
  float lo, hi;
};
template <bool any = true>
inline Bounds boundsOf(const Cache& t, uint32_t i, uint32_t a, float of) {
  const GLPacked& p = t.st[i];
  if (!any || (p.flags & GL_FLAG_PERCENT_BOUNDS) == 0) {
    return {p.minv[a], p.maxv[a]};
  }
  const Style& s = t.nodes[i]->style();
  const FloatOptional lo =
      s.resolvedMinDimension(Direction::LTR, dimensionOf(a), of, NAN);
  const FloatOptional hi =
      s.resolvedMaxDimension(Direction::LTR, dimensionOf(a), of, NAN);
  return {
      lo.isDefined() ? lo.unwrap() : GL_MIN_UNDEF,
      hi.isDefined() ? hi.unwrap() : GL_MAX_UNDEF};
}
template <bool any = true>
inline float within(const Bounds& b, float v) {
  if constexpr (!any) {
    return v > b.hi ? b.hi : v < b.lo ? b.lo : v;
  }
  return v > b.hi && b.hi >= 0.0f ? b.hi : v < b.lo && b.lo >= 0.0f ? b.lo : v;
}
// The size of slot i in its style, < 0 if it is not definite.
template <bool any = true>
inline float sizeOf(const Cache& t, uint32_t i, uint32_t a, float of) {
  const GLPacked& p = t.st[i];
  if (!any || (p.flags & GL_FLAG_PERCENT_SIZE) == 0) {
    return p.size[a];
  }
  const FloatOptional v =
      t.nodes[i]->getProcessedDimension(dimensionOf(a)).resolve(of);
  return v.isDefined() && v.unwrap() >= 0.0f ? v.unwrap() : -1.0f;
}
inline bool isPercentSize(const Cache& t, uint32_t i, uint32_t a) {
  return (t.st[i].flags & GL_FLAG_PERCENT_SIZE) != 0 &&
      t.nodes[i]->getProcessedDimension(dimensionOf(a)).isPercent();
}
inline bool autoMargin(const GLPacked& p, uint32_t edge) {
  return (p.flags & (GL_FLAG_AUTO_MARGIN << edge)) != 0;
}

// calculateAvailableInnerDimension
inline float innerSize(const GLPacked& p, uint32_t a, float avail) {
  const float pb = gl_pb(p, a);
  const float inner = avail - pb;
  if (std::isnan(inner)) {
    return inner;
  }
  const float lo = p.minv[a] != GL_MIN_UNDEF ? p.minv[a] - pb : 0.0f;
  // (A flex item can be infinitely long, see distributeFreeSpaceSecondPass.)
  const float hi = p.maxv[a] != GL_MAX_UNDEF
      ? p.maxv[a] - pb
      : std::numeric_limits<float>::max();
  return std::max(std::min(inner, hi), lo);
}

struct Offer {
  float avail[2]; // with margins
  SizingMode mode[2];
};

// constrainMaxSizeForMode, for both axes; percentages of `of`.
template <bool any = true>
inline void
capToMaxSize(const Cache& t, uint32_t i, Offer& o, const float (&of)[2]) {
  const GLPacked& p = t.st[i];
  for (uint32_t a = 0; a < 2; ++a) {
    const float hi = boundsOf<any>(t, i, a, of[a]).hi;
    if (hi == GL_MAX_UNDEF) {
      continue;
    }
    const float mx = hi + gl_mg(p, a);
    if (o.mode[a] == SizingMode::MaxContent) {
      o.mode[a] = SizingMode::FitContent;
      o.avail[a] = mx;
    } else {
      o.avail[a] = o.avail[a] < mx ? o.avail[a] : mx;
    }
  }
}

inline void setFlag(Cache& t, uint32_t i, bool overflow) {
  if ((t.hadOv[i] != 0) == overflow) {
    return;
  }
  t.hadOv[i] = overflow ? 1 : 0;
  t.rq.push(i, t.depth[i]);
}

inline void setBasis(Cache& t, uint32_t i, float basis) {
  if (t.st[i].kept != basis) {
    t.st[i].kept = basis;
    t.rebased.push_back(i);
  }
}

void call(
    Cache& t,
    uint32_t i,
    const Offer& o,
    const float (&owner)[2],
    bool perform);

// measureNodeWithMeasureFunc
void measureLeaf(Cache& t, uint32_t i, const GLPacked& p, const Offer& o) {
  float size[2], inner[2];
  bool exact[2];
  for (uint32_t a = 0; a < 2; ++a) {
    exact[a] = o.mode[a] == SizingMode::StretchFit;
    size[a] = o.mode[a] == SizingMode::MaxContent ? YGUndefined
                                                  : o.avail[a] - gl_mg(p, a);
    inner[a] =
        std::isnan(size[a]) ? size[a] : std::max(0.0f, size[a] - p.leafPb[a]);
  }
  if (!exact[0] || !exact[1]) {
    const YGSize m = t.nodes[i]->measure(
        inner[0], measureMode(o.mode[0]), inner[1], measureMode(o.mode[1]));
    if (isRevoked(t)) {
      t.aborted = true;
    }
    size[0] = exact[0] ? size[0] : m.width + p.leafPb[0];
    size[1] = exact[1] ? size[1] : m.height + p.leafPb[1];
  }
  t.M[i] =
      float2{boundedAndPadded(p, 0, size[0]), boundedAndPadded(p, 1, size[1])};
}

// computeFlexBasisForChild: child c of a container whose content box offers
// `inner`.
template <bool any>
void computeBasis(
    Cache& t,
    uint32_t p,
    uint32_t c,
    const float (&inner)[2],
    const SizingMode (&mode)[2]) {
  const GLPacked &ps = t.st[p], &cs = t.st[c];
  const uint32_t ma = gl_dir(ps.flags) & 1u, ca = 1u - ma;
  if (cs.basis >= 0.0f && !std::isnan(inner[ma])) {
    if (cs.kept < 0.0f) {
      setBasis(t, c, std::max(cs.basis, gl_pb(cs, ma)));
    }
    return;
  }
  const float size[2] = {
      sizeOf<any>(t, c, 0, inner[0]), sizeOf<any>(t, c, 1, inner[1])};
  if (size[ma] >= 0.0f) {
    setBasis(t, c, std::max(size[ma], gl_pb(cs, ma)));
    return;
  }
  Offer o;
  for (uint32_t a = 0; a < 2; ++a) {
    if (size[a] >= 0.0f) {
      o.avail[a] = size[a] + gl_mg(cs, a);
      o.mode[a] = SizingMode::StretchFit;
    } else {
      // What scrolls offers its items any size along its main axis.
      o.avail[a] = any && a == ma && (ps.flags & GL_FLAG_SCROLL) != 0
          ? YGUndefined
          : inner[a];
      o.mode[a] = std::isnan(o.avail[a]) ? SizingMode::MaxContent
                                         : SizingMode::FitContent;
    }
  }
  if (size[ca] < 0.0f && mode[ca] == SizingMode::StretchFit &&
      !std::isnan(inner[ca]) && alignOf(cs, ps) == GL_ALIGN_STRETCH) {
    o.mode[ca] = SizingMode::StretchFit;
  }
  capToMaxSize<any>(t, c, o, inner);
  call(t, c, o, inner, false);
  if (t.aborted) {
    return;
  }
  setBasis(t, c, yoga::maxOrDefined(t.M[c][ma], gl_pb(cs, ma)));
}

// Slot c gets this frame in the final layout of its parent.
inline void place(Cache& t, uint32_t c, float x, float y) {
  const float4 r{x, y, t.M[c].x, t.M[c].y};
  const float4& o = t.rect[c];
  if (r.x != o.x || r.y != o.y || r.z != o.z || r.w != o.w) {
    t.rect[c] = r;
    t.computedX[c] = NAN;
    t.rq.push(c, t.depth[c]);
  }
}

void hide(Cache& t, uint32_t c) {
  t.rect[c] = float4{0.0f, 0.0f, 0.0f, 0.0f};
  t.st[c].kept = -1.0f;
  t.hadOv[c] = 0;
}

// Node::relativePosition along both axes
float2 relativeOffset(const Cache& t, uint32_t c, const float (&inner)[2]) {
  const yoga::Node* n = t.nodes[c];
  return {
      n->relativePosition(FlexDirection::Row, Direction::LTR, inner[0]),
      n->relativePosition(FlexDirection::Column, Direction::LTR, inner[1])};
}

// layoutAbsoluteChild: child c of i, which is its containing block.
void layOutAbsolute(
    Cache& t,
    uint32_t i,
    uint32_t c,
    const float (&inner)[2],
    SizingMode widthMode) {
  constexpr auto ltr = Direction::LTR;
  const GLPacked &p = t.st[i], &cs = t.st[c];
  const Style &ps = t.nodes[i]->style(), &s = t.nodes[c]->style();
  const uint32_t dir = gl_dir(p.flags), ma = dir & 1u;
  float block[2], borderStart[2], borderEnd[2];
  Offer o;
  for (uint32_t a = 0; a < 2; ++a) {
    const FlexDirection ax =
        a == 0 ? FlexDirection::Row : FlexDirection::Column;
    borderStart[a] = ps.computeFlexStartBorder(ax, ltr);
    borderEnd[a] = ps.computeFlexEndBorder(ax, ltr);
    block[a] = t.absoluteErrata ? inner[a]
                                : t.M[i][a] - (borderStart[a] + borderEnd[a]);
  }
  for (uint32_t a = 0; a < 2; ++a) {
    const FlexDirection ax =
        a == 0 ? FlexDirection::Row : FlexDirection::Column;
    const float size = sizeOf(t, c, a, block[a]);
    o.avail[a] = YGUndefined;
    if (size >= 0.0f) {
      o.avail[a] = size + gl_mg(cs, a);
    } else if (
        s.isFlexStartPositionDefined(ax, ltr) &&
        s.isFlexEndPositionDefined(ax, ltr) &&
        !s.isFlexStartPositionAuto(ax, ltr) &&
        !s.isFlexEndPositionAuto(ax, ltr)) {
      o.avail[a] = yoga::maxOrDefined(
          within(
              boundsOf(t, c, a, block[a]),
              t.M[i][a] - (borderStart[a] + borderEnd[a]) -
                  (s.computeFlexStartPosition(ax, ltr, block[a]) +
                   s.computeFlexEndPosition(ax, ltr, block[a]))),
          gl_pb(cs, a));
    }
  }
  if (std::isnan(o.avail[0]) || std::isnan(o.avail[1])) {
    for (uint32_t a = 0; a < 2; ++a) {
      o.mode[a] = std::isnan(o.avail[a]) ? SizingMode::MaxContent
                                         : SizingMode::StretchFit;
    }
    if (ma == 1 && std::isnan(o.avail[0]) &&
        widthMode != SizingMode::MaxContent && block[0] > 0.0f) {
      o.avail[0] = block[0];
      o.mode[0] = SizingMode::FitContent;
    }
    call(t, c, o, block, false);
    if (t.aborted) {
      return;
    }
    o.avail[0] = t.M[c].x + gl_mg(cs, 0);
    o.avail[1] = t.M[c].y + gl_mg(cs, 1);
  }
  o.mode[0] = o.mode[1] = SizingMode::StretchFit;
  call(t, c, o, block, true);
  if (t.aborted) {
    return;
  }
  float2 at;
  for (uint32_t a = 0; a < 2; ++a) { // positionAbsoluteChild
    const bool rev = a == ma && dir >= 2u;
    const FlexDirection ax =
        a == 0 ? FlexDirection::Row : FlexDirection::Column;
    const auto opposite = [&](float v) { return t.M[i][a] - t.M[c][a] - v; };
    float pos; // from the flex start edge
    if (s.isInlineStartPositionDefined(ax, ltr) &&
        !s.isInlineStartPositionAuto(ax, ltr)) {
      pos = s.computeInlineStartPosition(ax, ltr, block[a]) + borderStart[a] +
          cs.margin[a];
      pos = rev ? opposite(pos) : pos;
    } else if (
        s.isInlineEndPositionDefined(ax, ltr) &&
        !s.isInlineEndPositionAuto(ax, ltr)) {
      pos = t.M[i][a] - t.M[c][a] - borderEnd[a] - cs.margin[a + 2] -
          s.computeInlineEndPosition(ax, ltr, block[a]);
      pos = rev ? opposite(pos) : pos;
    } else {
      // By the alignment of the parent
      const float lead = rev ? cs.margin[a + 2] : cs.margin[a];
      const float trail = rev ? cs.margin[a] : cs.margin[a + 2];
      const float leadBorder = rev ? borderEnd[a] : borderStart[a];
      const float trailBorder = rev ? borderStart[a] : borderEnd[a];
      const bool padded = !t.absoluteErrata;
      const float startPadding = ps.computeFlexStartPadding(ax, ltr, 0.0f),
                  endPadding = ps.computeFlexEndPadding(ax, ltr, 0.0f);
      const float leadPadding = rev ? endPadding : startPadding;
      const float trailPadding = rev ? startPadding : endPadding;
      enum { kStart, kCenter, kEnd } where = kStart;
      if (a == ma) {
        const uint32_t j = gl_justify(p.flags);
        where = j == GL_JUSTIFY_END ? kEnd
            : j == GL_JUSTIFY_CENTER || j == GL_JUSTIFY_SPACE_AROUND ||
                j == GL_JUSTIFY_SPACE_EVENLY
            ? kCenter
            : kStart;
      } else {
        const uint32_t al = alignOf(cs, p);
        where = al == GL_ALIGN_END  ? kEnd
            : al == GL_ALIGN_CENTER ? kCenter
                                    : kStart;
      }
      if (where == kStart) {
        pos = lead + leadBorder;
        pos = padded ? pos + leadPadding : pos;
      } else if (where == kEnd) {
        float end = trailBorder + trail;
        end = padded ? end + trailPadding : end;
        pos = opposite(end);
      } else {
        float content = t.M[i][a] - leadBorder - trailBorder;
        if (padded) {
          content -= leadPadding;
          content -= trailPadding;
        }
        pos = (content - (t.M[c][a] + gl_mg(cs, a))) / 2.0f + leadBorder + lead;
        pos = padded ? pos + leadPadding : pos;
      }
    }
    t.pos[c][a] = pos;
    at[a] = rev ? opposite(pos) : pos;
  }
  place(t, c, at.x, at.y);
}

// calculateLayoutImpl for a container with children. p: its style, with bounds
// that are percentages of `owner` resolved.
template <bool any>
void visitAs(
    Cache& t,
    uint32_t i,
    const GLPacked& p,
    const Offer& o,
    const float (&owner)[2],
    bool perform) {
  constexpr uint32_t kOutOfFlow = any ? GL_FLAG_OUT_OF_FLOW : GL_FLAG_HIDDEN;
  const uint32_t f = t.first[i], k = t.count[i];
  const uint32_t dir = gl_dir(p.flags);
  const uint32_t ma = dir & 1u, ca = 1u - ma;
  const bool rev = dir >= 2u;
  const float size[2] = {o.avail[0] - gl_mg(p, 0), o.avail[1] - gl_mg(p, 1)};
  if (!perform) { // measureNodeWithFixedSize
    const auto fixed = [&](uint32_t a) {
      return o.mode[a] == SizingMode::StretchFit ||
          (o.mode[a] == SizingMode::FitContent && size[a] <= 0.0f);
    };
    if (fixed(0) && fixed(1)) {
      for (uint32_t a = 0; a < 2; ++a) {
        t.M[i][a] = boundedAndPadded(
            p,
            a,
            std::isnan(size[a]) ||
                    (o.mode[a] == SizingMode::FitContent && size[a] < 0.0f)
                ? 0.0f
                : size[a]);
      }
      return;
    }
  }
  setFlag(t, i, false);
  const float inner[2] = {innerSize(p, 0, size[0]), innerSize(p, 1, size[1])};
  const bool mainExact = o.mode[ma] == SizingMode::StretchFit;
  const bool crossExact = o.mode[ca] == SizingMode::StretchFit;
  // Flex bases (computeFlexBasisForChildren, calculateFlexLine)
  const uint32_t single = singleFlexChild(t, i, mainExact);
  float consumed = 0.0f, totalGrow = 0.0f, totalShrink = 0.0f;
  bool canGrow = false, canShrink = false;
  uint32_t items = 0, last = 0, autoMargins = 0;
  bool absolutes = false;
  for (uint32_t j = 0; j < k; ++j) {
    const uint32_t c = f + j;
    const GLPacked& cs = t.st[c];
    if (gl_hidden(cs.flags)) {
      if (perform) {
        hide(t, c);
      }
      continue;
    }
    if (any && perform && (cs.flags & GL_FLAG_INSETS) != 0) {
      t.rel[c] = relativeOffset(t, c, inner);
    }
    if (any && (cs.flags & GL_FLAG_ABSOLUTE) != 0) {
      absolutes = true;
      continue;
    }
    if (any && (cs.flags & GL_FLAG_AUTO_MARGINS) != 0) {
      autoMargins +=
          (autoMargin(cs, ma) ? 1 : 0) + (autoMargin(cs, ma + 2) ? 1 : 0);
    }
    if (j == single) {
      setBasis(t, c, 0.0f);
    } else {
      computeBasis<any>(t, i, c, inner, o.mode);
      if (t.aborted) {
        return;
      }
    }
    consumed += within<any>(boundsOf<any>(t, c, ma, owner[ma]), cs.kept) +
        gl_mg(cs, ma) + (items == 0 ? 0.0f : p.gap);
    ++items;
    last = c;
    canGrow |= cs.grow != 0.0f;
    canShrink |= cs.shrink != 0.0f;
    totalGrow += cs.grow;
    if (cs.grow != 0.0f || cs.shrink != 0.0f) { // the basis may be infinite
      totalShrink += -cs.shrink * cs.kept;
    }
  }
  if (totalGrow > 0.0f && totalGrow < 1.0f) {
    totalGrow = 1.0f;
  }
  if (totalShrink > 0.0f && totalShrink < 1.0f) {
    totalShrink = 1.0f;
  }
  // The size of the line (sizeFlexLine)
  const float pbMain = gl_pb(p, ma), pbCross = gl_pb(p, ca);
  float innerMain = inner[ma];
  bool byContent = false;
  if (!mainExact) {
    if (p.minv[ma] != GL_MIN_UNDEF && consumed < p.minv[ma] - pbMain) {
      innerMain = p.minv[ma] - pbMain;
    } else if (p.maxv[ma] != GL_MAX_UNDEF && consumed > p.maxv[ma] - pbMain) {
      innerMain = p.maxv[ma] - pbMain;
    } else if (!t.stretchFlexBasis) {
      byContent = true;
      if (totalGrow == 0.0f || p.grow == 0.0f) {
        innerMain = consumed;
      }
    }
  }
  float remaining = !byContent && !std::isnan(innerMain) ? innerMain - consumed
      : consumed < 0.0f                                  ? -consumed
                                                         : 0.0f;
  const bool skipFlex = !perform && crossExact;
  if (!skipFlex) {
    // distributeFreeSpaceFirstPass
    const float freeSpace = remaining;
    float delta = 0.0f;
    if (freeSpace > 0.0f ? canGrow : freeSpace < 0.0f && canShrink) {
      for (uint32_t c = f; c < f + k; ++c) {
        const GLPacked& cs = t.st[c];
        const float factor = freeSpace < 0.0f ? cs.shrink : cs.grow;
        if (factor == 0.0f || (cs.flags & kOutOfFlow) != 0) {
          continue;
        }
        const float basis =
            within<any>(boundsOf<any>(t, c, ma, owner[ma]), cs.kept);
        float proposed;
        if (freeSpace < 0.0f) {
          const float scaled = -factor * basis;
          if (scaled == 0.0f || std::isnan(scaled)) {
            continue;
          }
          proposed = basis + freeSpace / totalShrink * scaled;
        } else {
          proposed = basis + freeSpace / totalGrow * factor;
        }
        const float bound = yoga::maxOrDefined(
            within<any>(boundsOf<any>(t, c, ma, innerMain), proposed),
            gl_pb(cs, ma));
        if (std::isnan(proposed) || std::isnan(bound) || proposed == bound) {
          continue;
        }
        delta += bound - basis;
        if (freeSpace < 0.0f) {
          totalShrink -= -cs.shrink * cs.kept;
        } else {
          totalGrow -= cs.grow;
        }
      }
    }
    remaining = freeSpace - delta;
    // distributeFreeSpaceSecondPass
    float distributed = 0.0f;
    const SizingMode crossMode =
        std::isnan(inner[ca]) ? SizingMode::MaxContent : SizingMode::FitContent;
    const SizingMode stretchMode = crossExact && !std::isnan(inner[ca])
        ? SizingMode::StretchFit
        : crossMode;
    const float growUnit = remaining / totalGrow;
    const float shrinkUnit = remaining / totalShrink;
    for (uint32_t c = f; c < f + k; ++c) {
      const GLPacked& cs = t.st[c];
      if ((cs.flags & kOutOfFlow) != 0) {
        continue;
      }
      const float basis =
          within<any>(boundsOf<any>(t, c, ma, owner[ma]), cs.kept);
      const auto flexed = [&](float v) {
        return yoga::maxOrDefined(
            within<any>(boundsOf<any>(t, c, ma, innerMain), v), gl_pb(cs, ma));
      };
      float main = basis;
      if (remaining < 0.0f) {
        const float scaled = -cs.shrink * basis;
        if (scaled != 0.0f) {
          const bool empty = !std::isnan(totalShrink) &&
              (std::abs(totalShrink) < 1e-6f || totalShrink >= 0.0f);
          main = flexed(empty ? basis + scaled : basis + shrinkUnit * scaled);
        }
      } else if (remaining > 0.0f) {
        if (cs.grow != 0.0f && !std::isnan(cs.grow)) {
          main = flexed(basis + growUnit * cs.grow);
        }
      }
      distributed += main - basis;
      Offer co;
      co.avail[ma] = main + gl_mg(cs, ma);
      co.mode[ma] = SizingMode::StretchFit;
      const float crossSize = sizeOf<any>(t, c, ca, inner[ca]);
      const bool sized = crossSize >= 0.0f;
      const bool stretch = !sized & (alignOf(cs, p) == GL_ALIGN_STRETCH) &&
          (!any || (!autoMargin(cs, ca) && !autoMargin(cs, ca + 2)));
      co.avail[ca] = sized ? crossSize + gl_mg(cs, ca) : inner[ca];
      co.mode[ca] = sized ? (any && !crossExact && isPercentSize(t, c, ca)
                                 ? SizingMode::MaxContent
                                 : SizingMode::StretchFit)
                          : (stretch ? stretchMode : crossMode);
      float of[2];
      of[ma] = innerMain;
      of[ca] = inner[ca];
      capToMaxSize<any>(t, c, co, of);
      call(t, c, co, inner, perform && !stretch);
      if (t.aborted) {
        return;
      }
      if (t.hadOv[c]) {
        setFlag(t, i, true);
      }
    }
    remaining = freeSpace - distributed;
  }
  if (remaining < 0.0f) {
    setFlag(t, i, true);
  }
  // justifyMainAxis
  const uint32_t start = rev ? ma + 2u : ma;
  const float lead = p.padding[start], trail = p.padding[rev ? ma : ma + 2u];
  if (o.mode[ma] == SizingMode::FitContent && remaining > 0.0f) {
    remaining = p.minv[ma] != GL_MIN_UNDEF
        ? yoga::maxOrDefined(
              0.0f, p.minv[ma] - lead - trail - (innerMain - remaining))
        : 0.0f;
  }
  uint32_t justify = gl_justify(p.flags);
  if (!(remaining >= 0.0f) && justify >= GL_JUSTIFY_SPACE_BETWEEN) {
    justify = GL_JUSTIFY_START; // fallbackAlignment
  }
  float leading = 0.0f, between = p.gap;
  const float n = static_cast<float>(items);
  if (any && autoMargins != 0) {
    // They take the free space.
  } else if (justify == GL_JUSTIFY_CENTER) {
    leading = remaining / 2;
  } else if (justify == GL_JUSTIFY_END) {
    leading = remaining;
  } else if (justify == GL_JUSTIFY_SPACE_BETWEEN) {
    if (items > 1) {
      between += remaining / static_cast<float>(items - 1);
    }
  } else if (justify == GL_JUSTIFY_SPACE_EVENLY) {
    leading = remaining / static_cast<float>(items + 1);
    between += leading;
  } else if (justify == GL_JUSTIFY_SPACE_AROUND && items > 0) {
    leading = 0.5f * remaining / n;
    between += leading * 2;
  }
  float main = lead + leading, cross = 0.0f;
  for (uint32_t c = f; c < f + k; ++c) {
    const GLPacked& cs = t.st[c];
    if ((cs.flags & kOutOfFlow) != 0) {
      continue;
    }
    const bool takesSpace = any && autoMargins != 0 && remaining > 0.0f;
    if (takesSpace && autoMargin(cs, start)) {
      main += remaining / static_cast<float>(autoMargins);
    }
    if (perform) {
      t.pos[c][ma] = (any && (cs.flags & GL_FLAG_INSETS) != 0
                          ? cs.margin[start] + t.rel[c][ma]
                          : cs.margin[start]) +
          main;
    }
    if (c != last) {
      main += between;
    }
    if (takesSpace && autoMargin(cs, rev ? ma : ma + 2u)) {
      main += remaining / static_cast<float>(autoMargins);
    }
    if (skipFlex) {
      main += gl_mg(cs, ma) +
          within<any>(boundsOf<any>(t, c, ma, owner[ma]), cs.kept);
      cross = inner[ca];
    } else {
      main += t.M[c][ma] + gl_mg(cs, ma);
      cross = yoga::maxOrDefined(cross, t.M[c][ca] + gl_mg(cs, ca));
    }
  }
  main += trail;
  const float containerCross = crossExact
      ? inner[ca]
      : boundedAndPadded(p, ca, cross + pbCross) - pbCross;
  const float lineCross = crossExact
      ? boundedAndPadded(p, ca, inner[ca] + pbCross) - pbCross
      : containerCross;
  if (perform) {
    for (uint32_t c = f; c < f + k; ++c) {
      const GLPacked& cs = t.st[c];
      if ((cs.flags & kOutOfFlow) != 0) {
        continue;
      }
      float leadCross = p.padding[ca];
      const uint32_t align = alignOf(cs, p);
      const bool autoStart = any && autoMargin(cs, ca),
                 autoEnd = any && autoMargin(cs, ca + 2);
      if (autoStart || autoEnd) {
        const float rem = containerCross - (t.M[c][ca] + gl_mg(cs, ca));
        if (autoStart) {
          leadCross += yoga::maxOrDefined(0.0f, autoEnd ? rem / 2 : rem);
        }
      } else if (align == GL_ALIGN_STRETCH) {
        if (sizeOf<any>(t, c, ca, inner[ca]) < 0.0f) {
          Offer co;
          co.avail[ma] = t.M[c][ma] + gl_mg(cs, ma);
          co.avail[ca] = lineCross;
          co.mode[0] = co.mode[1] = SizingMode::StretchFit;
          float of[2];
          of[ma] = innerMain;
          of[ca] = inner[ca];
          capToMaxSize<any>(t, c, co, of);
          for (uint32_t a = 0; a < 2; ++a) {
            co.mode[a] = std::isnan(co.avail[a]) ? SizingMode::MaxContent
                                                 : SizingMode::StretchFit;
          }
          call(t, c, co, inner, true);
          if (t.aborted) {
            return;
          }
        }
      } else if (align != GL_ALIGN_START) {
        const float rem = containerCross - (t.M[c][ca] + gl_mg(cs, ca));
        leadCross += align == GL_ALIGN_CENTER ? rem / 2 : rem;
      }
      t.pos[c][ca] = (any && (cs.flags & GL_FLAG_INSETS) != 0
                          ? cs.margin[ca] + t.rel[c][ca]
                          : cs.margin[ca]) +
          leadCross;
    }
  }
  // Final dimensions
  t.M[i][ma] = boundedAndPadded(
      p, ma, mainExact ? size[ma] : yoga::maxOrDefined(0.0f, main));
  t.M[i][ca] =
      boundedAndPadded(p, ca, crossExact ? size[ca] : lineCross + pbCross);
  if (any && (p.flags & GL_FLAG_SCROLL) != 0) {
    // A scroll container is no larger than what it is offered.
    if (o.mode[ma] == SizingMode::FitContent) {
      t.M[i][ma] = yoga::maxOrDefined(
          yoga::minOrDefined(
              innerMain + pbMain,
              bounded(p, ma, yoga::maxOrDefined(0.0f, main))),
          pbMain);
    }
    if (o.mode[ca] == SizingMode::FitContent) {
      t.M[i][ca] = yoga::maxOrDefined(
          yoga::minOrDefined(
              inner[ca] + pbCross, bounded(p, ca, lineCross + pbCross)),
          pbCross);
    }
  }
  if (perform) {
    for (uint32_t c = f; c < f + k; ++c) {
      if ((t.st[c].flags & kOutOfFlow) != 0) {
        continue;
      }
      float2 pos = t.pos[c];
      if (rev) {
        pos[ma] = t.M[i][ma] - t.M[c][ma] - pos[ma];
      }
      place(t, c, pos.x, pos.y);
    }
    for (uint32_t c = f; any && absolutes && c < f + k; ++c) {
      if ((t.st[c].flags & GL_FLAG_OUT_OF_FLOW) == GL_FLAG_ABSOLUTE) {
        layOutAbsolute(t, i, c, inner, o.mode[0]);
        if (t.aborted) {
          return;
        }
      }
    }
  }
}

void visit(
    Cache& t,
    uint32_t i,
    const GLPacked& p,
    const Offer& o,
    const float (&owner)[2],
    bool perform) {
  uint32_t flags = p.flags & GL_FLAG_SCROLL;
  for (uint32_t c = t.first[i]; c < t.first[i] + t.count[i]; ++c) {
    flags |= t.st[c].flags;
  }
  if ((flags & kGeneral) != 0) {
    visitAs<true>(t, i, p, o, owner, perform);
  } else {
    visitAs<false>(t, i, p, o, owner, perform);
  }
}

inline void noteChanged(Cache& t, uint32_t i) {
  if (!t.pass[i].changed) {
    t.pass[i].changed = true;
    t.changed.push_back(i);
  }
}

// The current layout reaches slot i for the first time.
FP_NOINLINE void beginPass(Cache& t, uint32_t i) {
  const yoga::Node* node = t.nodes[i];
  const LayoutResults& L = node->getLayout();
  Pass& pass = t.pass[i];
  pass = Pass{};
  pass.epoch = t.layoutEpoch;
  // isCacheStale
  if (node->isDirty() || L.configVersion != node->getConfig()->getVersion() ||
      L.lastOwnerDirection != (i == 0 ? t.ownerDirection : Direction::LTR)) {
    pass.stale = true;
    noteChanged(t, i);
  } else {
    pass.kept = pass.index = pass.start =
        static_cast<uint8_t>(L.nextCachedMeasurementsIndex);
  }
}

// The cached result that slot i reuses for this offer, or nullptr.
const CachedMeasurement* findMeasurement(
    const Cache& t,
    uint32_t i,
    const Offer& o,
    const float (&owner)[2],
    bool perform) {
  const LayoutResults& L = t.nodes[i]->getLayout();
  const Pass& pass = t.pass[i];
  const auto find = [&](const auto& matches) -> const CachedMeasurement* {
    for (uint32_t k = 0; k < pass.kept; ++k) {
      if (matches(L.cachedMeasurements[k])) {
        return &L.cachedMeasurements[k];
      }
    }
    for (uint32_t k = pass.first; k != kNone; k = t.measured[k].next) {
      if (matches(t.measured[k].entry)) {
        return &t.measured[k].entry;
      }
    }
    return nullptr;
  };
  // isCachedForOwnerSize
  const uint32_t flags = t.st[i].flags;
  const auto sameOwner = [&](const CachedMeasurement& m) {
    return ((flags & GL_FLAG_OWNER_WIDTH) == 0 ||
            yoga::inexactEquals(m.ownerWidth, owner[0])) &&
        ((flags & GL_FLAG_OWNER_HEIGHT) == 0 ||
         yoga::inexactEquals(m.ownerHeight, owner[1]));
  };
  if (t.isMeasure[i]) {
    const auto fits = [&](const CachedMeasurement& m) {
      return sameOwner(m) &&
          canUseCachedMeasurement(
                 o.mode[0],
                 o.avail[0],
                 o.mode[1],
                 o.avail[1],
                 m.widthSizingMode,
                 m.availableWidth,
                 m.heightSizingMode,
                 m.availableHeight,
                 m.computedWidth,
                 m.computedHeight,
                 gl_mg(t.st[i], 0),
                 gl_mg(t.st[i], 1),
                 t.nodes[i]->getConfig());
    };
    return !pass.stale && fits(L.cachedLayout) ? &L.cachedLayout : find(fits);
  }
  const auto same = [&](const CachedMeasurement& m) {
    return m.widthSizingMode == o.mode[0] && m.heightSizingMode == o.mode[1] &&
        yoga::inexactEquals(m.availableWidth, o.avail[0]) &&
        yoga::inexactEquals(m.availableHeight, o.avail[1]) &&
        (m.hasDefiniteHeight || (t.count[i] == 0 && !t.lazy[i])) &&
        // see kModelledErrata
        sameOwner(m);
  };
  if (perform) {
    return !pass.stale && same(L.cachedLayout) ? &L.cachedLayout : nullptr;
  }
  return find(same);
}

// The rest of calculateLayoutInternal, if the node has no cached result.
FP_NOINLINE void compute(
    Cache& t,
    uint32_t i,
    const Offer& o,
    const float (&owner)[2],
    bool perform) {
  for (uint32_t a = 0; a < 2; ++a) {
    if (std::isnan(o.avail[a]) && o.mode[a] != SizingMode::MaxContent) {
      t.aborted = true; // the regular algorithm asserts
      return;
    }
  }
  GLPacked resolved;
  const bool percentBounds = (t.st[i].flags & GL_FLAG_PERCENT_BOUNDS) != 0;
  if (percentBounds) {
    resolved = t.st[i];
    for (uint32_t a = 0; a < 2; ++a) {
      const Bounds b = boundsOf(t, i, a, owner[a]);
      resolved.minv[a] = b.lo;
      resolved.maxv[a] = b.hi;
    }
  }
  const GLPacked& p = percentBounds ? resolved : t.st[i];
  if (t.box[i]) {
    // Before it is complete: measure functions may read it. It is what any
    // layout would store.
    writeBoxModel(t.nodes[i], p);
    t.box[i] = 0;
  }
  if (t.isMeasure[i]) {
    measureLeaf(t, i, p, o);
  } else if (t.count[i] == 0) { // measureNodeWithoutChildren
    for (uint32_t a = 0; a < 2; ++a) {
      t.M[i][a] = boundedAndPadded(
          p,
          a,
          o.mode[a] == SizingMode::StretchFit ? o.avail[a] - gl_mg(p, a)
                                              : p.leafPb[a]);
    }
  } else {
    visit(t, i, p, o, owner, perform);
  }
  if (t.aborted) {
    return;
  }
  Pass& pass = t.pass[i];
  if (pass.index == LayoutResults::MaxCachedMeasurements) {
    pass.index = pass.kept = 0;
    pass.first = kNone;
    noteChanged(t, i);
  }
  if (!perform) {
    const uint32_t added = static_cast<uint32_t>(t.measured.size());
    (pass.all == kNone ? pass.all : t.measured[pass.last].next) = added;
    pass.first = pass.first == kNone ? added : pass.first;
    pass.last = added;
    ++pass.index;
    t.measured.push_back({{}, kNone});
    noteChanged(t, i);
  }
  CachedMeasurement& m = perform ? t.layoutCache[i] : t.measured.back().entry;
  m.availableWidth = o.avail[0];
  m.availableHeight = o.avail[1];
  m.widthSizingMode = o.mode[0];
  m.heightSizingMode = o.mode[1];
  m.computedWidth = t.M[i].x;
  m.computedHeight = t.M[i].y;
  m.ownerWidth = owner[0];
  m.ownerHeight = owner[1];
  m.hasDefiniteHeight = true; // see kModelledErrata
}

// The regular algorithm lays this subtree out. It uses the same caches.
FP_NOINLINE void delegate(
    Cache& t,
    uint32_t i,
    const Offer& o,
    const float (&owner)[2],
    bool perform) {
  yoga::Node* node = t.nodes[i];
  LayoutData data{};
  const bool computed = calculateLayoutInternal(
      node,
      o.avail[0],
      o.avail[1],
      Direction::LTR,
      o.mode[0],
      o.mode[1],
      owner[0],
      owner[1],
      perform,
      LayoutPassReason::kFlexLayout,
      data,
      t.depth[i],
      t.generation);
  if (isRevoked(t)) {
    t.aborted = true;
    return;
  }
  const LayoutResults& L = node->getLayout();
  t.M[i] = float2{
      L.measuredDimension(Dimension::Width),
      L.measuredDimension(Dimension::Height)};
  t.hadOv[i] = L.hadOverflow() ? 1 : 0;
  t.outOv[i] = t.hadOv[i];
  if (perform) {
    t.laid[i] = t.layoutEpoch;
    t.real[i] = computed;
    t.fresh[i] = 1; // it stored its size, not rounded
    t.rq.push(i, t.depth[i]);
  }
}

// Gives the children of lazy slot i slots, so that the passes lay them out, and
// clones the ones that another tree owns, as the regular algorithm does next.
// Returns false if it has to lay them out.
FP_NOINLINE bool expand(Cache& t, uint32_t i) {
  yoga::Node* node = t.nodes[i];
  const uint32_t k = static_cast<uint32_t>(node->getChildCount());
  const uint32_t f = t.slots;
  if (f + k > t.room) {
    t.wantedRoom = std::max(2 * t.wantedRoom, 2 * k);
    return false;
  }
  for (const yoga::Node* c : node->getChildren()) {
    if (!eligible(c, t.config, false)) {
      return false;
    }
  }
  if (!cloneChildren(node)) {
    t.aborted = true;
    return false;
  }
  eachSlotArray(
      t, [&](auto& v, const auto& initial) { v.resize(f + k, initial); });
  t.rq.resize(f + k);
  for (uint32_t j = 0; j < k; ++j) {
    const uint32_t c = f + j;
    yoga::Node* child = node->getChild(j);
    t.nodes[c] = child;
    packSlot(t, c);
    if (t.inel[c]) {
      t.inelCount = 0;
      return false; // nothing refers to these slots
    }
    noteScale(t, child);
    t.parent[c] = i;
    t.depth[c] = t.depth[i] + 1;
    t.live[c] = 1;
    t.out[c] = storedFrame(child);
    t.hadOv[c] = child->getLayout().hadOverflow() ? 1 : 0;
    t.isMeasure[c] = child->getChildCount() == 0 && child->hasMeasureFunc();
    t.hide[c] = isHidden(child, false);
    t.opaque[c] = !t.hide[c] && isDelegated(child);
    if (!t.hide[c] && !t.opaque[c] && child->getChildCount() != 0) {
      t.opaque[c] = t.lazy[c] = 1;
    }
  }
  for (uint32_t c = f; c < f + k; ++c) {
    t.order.push_back(c);
    if (t.hide[c]) {
      t.hidden.push_back(c);
    }
    if (t.opaque[c]) {
      t.delegated.push_back(c);
    }
  }
  t.slots = f + k;
  t.liveCount += k;
  t.first[i] = f;
  t.count[i] = k;
  t.opaque[i] = t.lazy[i] = 0;
  return true;
}

// Whether measuring slot i like this takes no look at its children
// (measureNodeWithFixedSize).
inline bool hasFixedSize(const GLPacked& p, const Offer& o) {
  const auto fixed = [&](uint32_t a) {
    return o.mode[a] == SizingMode::StretchFit ||
        (o.mode[a] == SizingMode::FitContent && o.avail[a] - gl_mg(p, a) <= 0);
  };
  return fixed(0) && fixed(1);
}

// `call` for a lazy slot. Returns false if it was expanded.
bool callLazy(
    Cache& t,
    uint32_t i,
    const Offer& o,
    const float (&owner)[2],
    bool perform) {
  if (t.pass[i].epoch != t.layoutEpoch) {
    beginPass(t, i);
  }
  if (const CachedMeasurement* m = findMeasurement(t, i, o, owner, perform)) {
    t.M[i] = float2{m->computedWidth, m->computedHeight};
    if (perform) {
      t.laid[i] = t.layoutEpoch;
      t.real[i] = 0;
    }
    return true;
  }
  if ((perform || !hasFixedSize(t.st[i], o)) && expand(t, i)) {
    return false;
  }
  if (t.aborted) {
    return true;
  }
  delegate(t, i, o, owner, perform);
  if (!t.aborted) {
    beginPass(t, i); // the node has other measurements now
  }
  return true;
}

// calculateLayoutInternal
void call(
    Cache& t,
    uint32_t i,
    const Offer& o,
    const float (&owner)[2],
    bool perform) {
  FP_TEST_ABORT(t);
  if (t.lazy[i]) {
    if (callLazy(t, i, o, owner, perform)) {
      return;
    }
  } else if (t.opaque[i]) {
    delegate(t, i, o, owner, perform);
    return;
  }
  if (t.pass[i].epoch != t.layoutEpoch) {
    beginPass(t, i);
  }
  const CachedMeasurement* cached = findMeasurement(t, i, o, owner, perform);
  if (perform) {
    t.laid[i] = t.layoutEpoch;
    t.real[i] = cached == nullptr;
  }
  if (cached != nullptr) {
    t.M[i] = float2{cached->computedWidth, cached->computedHeight};
  } else {
    compute(t, i, o, owner, perform);
  }
}

} // namespace passes

// Writes what the passes did to the nodes' caches and flex bases.
void commitPasses(Cache& t) {
  for (const uint32_t i : t.changed) {
    const yoga::Node* node = t.nodes[i];
    LayoutResults& L = t.nodes[i]->getLayout();
    const Pass& pass = t.pass[i];
    if (pass.stale) {
      L.cachedLayout = CachedMeasurement{};
      L.minContentGeneration = {};
      L.configVersion = node->getConfig()->getVersion();
      L.lastOwnerDirection = i == 0 ? t.ownerDirection : Direction::LTR;
    }
    // Also the ones that count no more: embedders may compare them.
    uint32_t at = pass.start;
    for (uint32_t k = pass.all; k != kNone; k = t.measured[k].next) {
      at = at == LayoutResults::MaxCachedMeasurements ? 0 : at;
      L.cachedMeasurements[at++] = t.measured[k].entry;
    }
    L.nextCachedMeasurementsIndex = pass.index;
  }
  for (const uint32_t i : t.rebased) {
    t.nodes[i]->setLayoutComputedFlexBasis(FloatOptional{t.st[i].kept});
  }
}

// Lays the tree out in the arrays, as calculateLayout does. Returns false if it
// must not go on: see Cache::aborted. Nothing that any layout could see is
// written to the nodes before all of the passes are made, and all measure
// functions called: the regular algorithm, or the next layout if a measure
// function throws, finds the nodes as they were. (What measure functions may
// read about their node is written before: writeBoxModel.)
bool layOutTree(Cache& t) {
  if (++t.layoutEpoch == 0) {
    for (Pass& pass : t.pass) {
      pass.epoch = 0;
    }
    std::fill(t.laid.begin(), t.laid.end(), 0);
    t.layoutEpoch = 1;
  }
  t.measured.clear();
  t.changed.clear();
  t.rebased.clear();
  if (!t.haveLayout) { // of all nodes
    t.measured.reserve(2 * static_cast<size_t>(t.liveCount));
    t.changed.reserve(t.liveCount);
    t.rebased.reserve(t.liveCount);
  }
  const GLPacked& p = t.st[0];
  const float owner[2] = {t.ownerW, t.ownerH};
  passes::Offer o;
  for (uint32_t a = 0; a < 2; ++a) { // as calculateLayout
    const float size = passes::sizeOf(t, 0, a, owner[a]);
    const float hi = passes::boundsOf(t, 0, a, owner[a]).hi;
    const bool capped = size < 0.0f && hi != GL_MAX_UNDEF;
    o.avail[a] = size >= 0.0f ? size + gl_mg(p, a) : capped ? hi : owner[a];
    o.mode[a] = capped           ? SizingMode::FitContent
        : std::isnan(o.avail[a]) ? SizingMode::MaxContent
                                 : SizingMode::StretchFit;
  }
  t.stretchFlexBasis = t.config->hasErrata(Errata::StretchFlexBasis);
  t.absoluteErrata =
      t.config->hasErrata(Errata::AbsolutePercentAgainstInnerSize);
  if (!t.delegated.empty()) {
    t.generation = fastPathNextGeneration();
  }
  t.aborted = false;
  passes::call(t, 0, o, owner, true);
  if (t.aborted || isRevoked(t)) {
    return false;
  }
  if ((p.flags & GL_FLAG_INSETS) != 0) {
    t.rel[0] = passes::relativeOffset(t, 0, owner);
    passes::place(t, 0, p.margin[0] + t.rel[0].x, p.margin[1] + t.rel[0].y);
  } else {
    passes::place(t, 0, p.margin[0], p.margin[1]);
  }
  t.rq.push(0, 0);
  commitPasses(t);
  return true;
}

// This thread's cache with this id, if it still holds.
Cache* cacheWithId(uint32_t id) {
  for (auto& c : tCaches) {
    if (c->valid && c->id == id) {
      return isRevoked(*c) ? nullptr : c.get();
    }
  }
  return nullptr;
}

// This thread's cache of the tree, if it still holds.
Cache* findCache(const yoga::Node* root) {
  const uint32_t stamp = root->getFastPathStamp();
  Cache* c = (stamp & kRoot) != 0 ? cacheWithId(stamp & kIdMask) : nullptr;
  return c != nullptr && c->root == root ? c : nullptr;
}

// Whether what t has of the styles may be wrong because a config changed in
// place: nothing marks the nodes that use it dirty. Another version of the only
// config is fine, see tryFastPathLayoutImpl.
bool configsChanged(const Cache& t) {
  return t.webDefaults != t.root->getConfig()->useWebDefaults() ||
      (t.mixedConfigs &&
       t.configChanges != gConfigChanges.load(std::memory_order_relaxed));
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
  for (auto& c : tCaches) {
    if (!c->inUse && c->nodes.capacity() > kMaxKeptSlots &&
        (!c->valid || isRevoked(*c))) {
      *c = Cache{}; // its tree may have been freed on another thread
    }
  }
  for (auto& c : tCaches) {
    if (!c->inUse && !c->valid) {
      victim = c.get();
    }
  }
  if (victim != nullptr) {
    // Its memory is free.
  } else if (tCaches.size() < kMaxCaches) {
    tCaches.push_back(std::make_unique<Cache>());
    victim = tCaches.back().get();
  } else {
    for (auto& c : tCaches) {
      if (c->inUse) {
        continue;
      }
      if (!c->valid || isRevoked(*c)) {
        c->valid = false;
        victim = c.get();
        break;
      }
      if (victim == nullptr || c->lastUse < victim->lastUse) {
        victim = c.get();
      }
    }
    if (victim == nullptr) {
      return nullptr; // nested layouts use all of them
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

#ifdef YG_FAST_PATH_TESTS
thread_local uint32_t gFastPathTestCallsLeft = 0;
#endif

bool fastPathEnabled() {
  return gEnabled.load(std::memory_order_relaxed);
}

void fastPathNoteChanged(const yoga::Node* node) {
  // What was removed from its owner concerns no cache: see holds.
  const uint32_t stamp = node->getFastPathStamp();
  if (stamp != 0 && (stamp & kDetached) == 0) {
    revoke(stamp & kIdMask);
  }
}

void fastPathNoteOwnerChanged(yoga::Node* node) {
  const uint32_t stamp = node->getFastPathStamp();
  if ((stamp & kDetached) == 0) {
    fastPathNoteChanged(node);
    node->setFastPathStamp(0);
  }
}

void fastPathNoteRootFreed(const yoga::Node* node) {
  const uint32_t id = node->getFastPathStamp() & kIdMask;
  Cache* freed = nullptr;
  for (auto& c : tCaches) {
    if (c->id == id && !c->inUse) {
      freed = c.get();
    }
  }
  if (freed == nullptr) {
    revoke(id);
    return;
  }
  freed->valid = false;
  if (freed->nodes.capacity() > kSmallSlots) {
    for (auto& c : tCaches) {
      if (!c->valid && !c->inUse && c->nodes.capacity() > kSmallSlots &&
          (c.get() != freed || c->nodes.capacity() > kMaxKeptSlots)) {
        *c = Cache{};
      }
    }
  }
}

void fastPathNoteDirty(const yoga::Node* node) {
  if (gLayoutsUsingCache.load(std::memory_order_relaxed) == 0) {
    return; // the usual case
  }
  const Cache* c = cacheWithId(node->getFastPathStamp() & kIdMask);
  if (c == nullptr || !c->inUse) {
    return;
  }
  // A measure function may change and free what was removed from the tree.
  for (; node != nullptr && (node->getFastPathStamp() & kDetached) == 0;
       node = node->getOwner()) {
    if (node == c->root) {
      revoke(c->id);
      return;
    }
  }
}

void fastPathNoteShared() {
  if (!gSharing.load(std::memory_order_relaxed)) {
    gSharing.store(true, std::memory_order_relaxed);
  }
}

void fastPathNoteMeasureFuncChanged(const yoga::Node* node) {
  // (What was removed is read again.)
  const uint32_t stamp = node->getFastPathStamp();
  if ((stamp & kDetached) != 0) {
    return;
  }
  Cache* c = cacheWithId(stamp & kIdMask);
  if (c != nullptr && !c->inUse && c->remeasured.size() < kMaxNoted) {
    c->remeasured.push_back(node);
  } else {
    fastPathNoteChanged(node);
  }
}

void fastPathNoteConfigChanged() {
  gConfigChanges.fetch_add(1, std::memory_order_relaxed);
}

void fastPathNoteNodeTypeChanged(yoga::Node* node) {
  // The node's pixel rounding depends on its type (and nothing else does):
  // round it again in the next layout that does anything. Like the regular
  // algorithm, a layout of a clean tree under the same constraints only rounds
  // the root. (A removed node is rounded again in any case.)
  const uint32_t stamp = node->getFastPathStamp();
  if ((stamp & kDetached) != 0) {
    return;
  }
  Cache* c = cacheWithId(stamp & kIdMask);
  if (c == nullptr || c->inUse) {
    fastPathNoteChanged(node);
  } else if (c->retyped.size() < kMaxNoted) {
    c->retyped.push_back(node);
  } else {
    c->manyRetyped = true;
  }
}

void fastPathNoteStockLayout(yoga::Node* node) {
  // The regular algorithm is about to lay out (and clear the dirty flags of)
  // this tree. A cached copy we did not just hand over is no longer in sync.
  yoga::Node* const handedOver = tFallbackRoot;
  tFallbackRoot = nullptr;
  const auto count = [] {
    return gRegularLayouts.fetch_add(1, std::memory_order_relaxed);
  };
  const uint32_t stamp = node->getFastPathStamp();
  if (stamp == 0) {
    count();
    return;
  }
  // If it has an owner, this is a subtree of some tree, which keeps this layout
  // until the owner is laid out again: what is cached for the nodes above still
  // holds. Otherwise it is the root, or was removed from a tree.
  Cache* c = node->getOwner() == nullptr ? findCache(node) : nullptr;
  if (c == nullptr || c->inUse) {
    // Perhaps another thread's, or the one of the layout whose measure function
    // we are in.
    fastPathNoteChanged(node);
    node->setFastPathStamp(0);
    count();
    return;
  }
  // The whole tree: record its pending changes while Yoga's dirty flags are
  // still set, so that the next fast layout stays incremental. The regular
  // algorithm then writes every layout and may leave nodes dirty: rewrite on
  // the next write-back and walk every node on the next refresh.
  if (handedOver != node) {
    if (!c->haveLayout || configsChanged(*c)) {
      *c = Cache{};
      count();
      return;
    }
    const uint64_t t0 = nowNs();
    const bool kept = refresh(*c);
    gFallbackNs.fetch_add(nowNs() - t0, std::memory_order_relaxed);
    if (!kept) {
      count();
      return;
    }
    c->outStale = true;
    c->trusted = false;
  }
  // This one hides nothing from it.
  const uint64_t before = count();
  if (c->regularLayouts == before) {
    c->regularLayouts = before + 1;
  }
}

// For as long as a layout uses a cache, which is as long as it may call measure
// functions, whichever part of it does: they may lay out other trees, which
// must not reuse the cache, or (parts of) this one. If one throws, what is in
// the cache is of no use.
class UseCache {
 public:
  explicit UseCache(Cache& c) : c_(c) {
    c_.inUse = true;
    gLayoutsUsingCache.fetch_add(1, std::memory_order_relaxed);
  }
  ~UseCache() {
    if (std::uncaught_exceptions() > exceptions_) {
      c_ = Cache{};
    }
    c_.inUse = false;
    gLayoutsUsingCache.fetch_sub(1, std::memory_order_relaxed);
  }
  UseCache(const UseCache&) = delete;
  UseCache& operator=(const UseCache&) = delete;

 private:
  Cache& c_;
  int exceptions_ = std::uncaught_exceptions();
};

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
      !isModelled(config->getErrata()) ||
      root->resolveDirection(ownerDirection) != Direction::LTR) {
    return fail("root/config not supported");
  }
  const bool persistent = config->hasCloneNodeCallback();
  if (persistent && !root->isDirty()) {
    return fail("clean copy-on-write tree");
  }
  // A text laid out on its own (for example a detached subtree measured
  // before it is mounted): its height is measured only as a child.
  if (root->hasMeasureFunc()) {
    return fail("measure-function root");
  }

  Cache* found = findCache(root);
  if (found != nullptr && found->inUse) {
    return fail("laid out by its own measure function");
  }
  if (found != nullptr && configsChanged(*found)) {
    *found = Cache{};
    return fail("config changed");
  }
  const bool laidOutBefore =
      !persistent && !std::isnan(root->getLayout().dimension(Dimension::Width));

  // Clean tree, same constraints and config, our layout still in place.
  if (!root->isDirty()) {
    if (Cache* c = found) {
      if (c->haveLayout && c->trusted && !c->outStale && c->inelCount == 0 &&
          c->scale == config->getPointScaleFactor() &&
          std::memcmp(&c->ownerW, &ownerWidth, sizeof(float)) == 0 &&
          std::memcmp(&c->ownerH, &ownerHeight, sizeof(float)) == 0 &&
          c->ownerDirection == ownerDirection &&
          root->getLayout().configVersion == config->getVersion()) {
        c->lastUse = ++tUseClock;
        ++c->freq;
        root->setHasNewLayout(true);
        if (!c->retyped.empty() || c->manyRetyped) {
          // The regular algorithm rounds the root, and only the root, again.
          c->computedX[0] = NAN;
          roundAndWrite(*c, 0, config->getPointScaleFactor());
        }
        gHits.fetch_add(1, std::memory_order_relaxed);
        return true;
      }
    }
  }

  root->processDimensions();
  if (isHuge(ownerWidth) || isHuge(ownerHeight)) {
    return fail("huge size");
  }

  // 0. Dormant (persistently unsupported) trees: straight to stock.
  uint32_t dormantLevel = 0;
  bool probing = false;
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
  if (found && (mode == 2 || !laidOutBefore)) {
    found->valid = false;
    found = nullptr;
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
    switch (buildFull(
        *found,
        root,
        config,
        /*abortIfIneligible=*/!laidOutBefore || probing)) {
      case Build::kDone:
        break;
      case Build::kIneligible:
        if (!persistent) {
          makeDormant(root, dormantLevel);
        }
        return fail("unsupported feature in tree");
      case Build::kUnfit:
        // Such trees are often fit again by the next layouts.
        makeDormant(root, dormantLevel, 1);
        return fail("shared nodes or a swapped-in subtree");
    }
  } else {
    if (found->garbage > 1024 && found->garbage > found->liveCount) {
      compact(*found);
    }
    if (found->manyRetyped) {
      found->haveLayout = false;
      found->manyRetyped = false;
    }
    if (!refresh(*found)) {
      return fail("shared nodes or a swapped-in subtree");
    }
  }
  Cache& t = *found;
  const UseCache use{t};
  t.lastUse = ++tUseClock;
  ++t.freq;

  if (!t.packed && t.inelCount == 0) {
    packAll(t); // may find unsupported sizes
  }
  if (t.inelCount > 0) {
    // Unsupported feature somewhere: the regular algorithm lays this tree
    // out. The cache keeps the pending dirty set and its last layout, so once
    // the tree is eligible again it continues incrementally; the regular
    // algorithm may leave nodes dirty, so the next refresh visits all nodes.
    t.outStale = true;
    t.trusted = false;
    tFallbackRoot = root;
    if (persistent) {
      t.valid = false;
    } else if (++t.fallbackStreak >= kDormantAfter) {
      makeDormant(root, 0);
      t.valid = false;
    }
    return fail("unsupported feature in tree");
  }
  rebuildOrder(t);
  if (!persistent && gSharing.load(std::memory_order_relaxed)) {
    // Zeroing out a hidden subtree clones the nodes that others own. Those that
    // come in below a dirty node do so unnoticed.
    for (uint32_t h : t.hidden) {
      if (t.openBelow[h] && hasSharedBelow(t.nodes[h])) {
        t = Cache{};
        return fail("shared nodes or a swapped-in subtree");
      }
    }
  }
  if (t.outStale) {
    // The regular algorithm laid this tree out since our last write (possibly
    // in intermediate states): rewrite every node whose layout is no longer
    // the one we wrote.
    for (uint32_t i : t.order) {
      const LayoutResults& L = t.nodes[i]->getLayout();
      t.st[i].kept = keptBasis(t.nodes[i]);
      const float4 o = storedFrame(t.nodes[i]);
      t.hadOv[i] = L.hadOverflow() ? 1 : 0;
      if (!sameFrame(t.out[i], o) || t.outOv[i] != t.hadOv[i] ||
          L.direction() != Direction::LTR) { // its box model is mirrored
        t.out[i] = o;
        t.fresh[i] = t.box[i] = 1;
        t.outOv[i] = 2;
      }
    }
    t.roundAll = true;
  }
  t.outStale = false;
  if (!t.retyped.empty()) {
    // Only compared: they may have been freed since.
    std::sort(t.retyped.begin(), t.retyped.end());
    for (uint32_t i : t.order) {
      if (std::binary_search(t.retyped.begin(), t.retyped.end(), t.nodes[i])) {
        t.computedX[i] = NAN;
        roundAgain(t, i);
      }
    }
  }
  t.retyped.clear();

  const double scale = config->getPointScaleFactor();
  if (mode != 0 || !t.haveLayout || t.mixedScales ||
      t.scale != config->getPointScaleFactor()) {
    t.roundAll = true;
  }
  t.scale = config->getPointScaleFactor();
  t.ownerW = ownerWidth;
  t.ownerH = ownerHeight;
  t.ownerDirection = ownerDirection;

  t.rq.clear();
  for (uint32_t i : t.dirtyList) {
    if (t.live[i]) {
      t.rq.push(i, t.depth[i]);
    }
  }
  if (!layOutTree(t)) {
    t = Cache{};
    return fail("a measure function changed the tree");
  }
  writeLayouts(t, scale);
  for (uint32_t i : t.dirtyList) {
    if (t.live[i]) {
      t.nodes[i]->setDirty(false);
    }
    t.dirtyFlag[i] = 0;
  }
  t.dirtyList.clear();
  roundDelegated(t);
  writeHidden(t);
  t.regularLayouts = gRegularLayouts.load(std::memory_order_relaxed);
  t.fallbackStreak = 0;
  t.trusted = true;
  t.haveLayout = true;
  t.valid = !persistent;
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
  // A measure function may call it: keep the caches in use until then.
  tCaches.erase(
      std::remove_if(
          tCaches.begin(),
          tCaches.end(),
          [](const auto& c) {
            c->valid = false;
            return !c->inUse;
          }),
      tCaches.end());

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
