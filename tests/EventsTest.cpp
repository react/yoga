/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <yoga/YGEnums.h>
#include <yoga/Yoga.h>
#include <yoga/event/event.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

#include "util/TestUtil.h"

namespace facebook::yoga::test {

template <Event::Type E>
struct TypedEventTestData {};

template <>
struct TypedEventTestData<Event::LayoutPassEnd> {
  LayoutData layoutData;
};

struct EventArgs {
  const YGNodeConstRef node;
  Event::Type type;
  std::unique_ptr<void, std::function<void(void*)>> dataPtr;
  std::unique_ptr<void, std::function<void(void*)>> eventTestDataPtr;

  template <Event::Type E>
  const Event::TypedData<E>& data() {
    return *static_cast<Event::TypedData<E>*>(dataPtr.get());
  }

  template <Event::Type E>
  const TypedEventTestData<E>& eventTestData() {
    return *static_cast<TypedEventTestData<E>*>(eventTestDataPtr.get());
  }
};

class EventTest : public ::testing::Test {
  ScopedEventSubscription subscription{&EventTest::listen};
  static void listen(
      YGNodeConstRef /*node*/,
      Event::Type /*type*/,
      Event::Data /*data*/);

 public:
  static std::vector<EventArgs> events;
  static EventArgs& lastEvent() {
    return events.back();
  }
  void TearDown() override;
};

TEST_F(EventTest, new_node_has_event) {
  auto c = YGConfigGetDefault();
  auto n = YGNodeNew();

  ASSERT_EQ(lastEvent().node, n);
  ASSERT_EQ(lastEvent().type, Event::NodeAllocation);
  ASSERT_EQ(lastEvent().data<Event::NodeAllocation>().config, c);

  YGNodeFree(n);
}

TEST_F(EventTest, new_node_with_config_event) {
  auto c = YGConfigNew();
  auto n = YGNodeNewWithConfig(c);

  ASSERT_EQ(lastEvent().node, n);
  ASSERT_EQ(lastEvent().type, Event::NodeAllocation);
  ASSERT_EQ(lastEvent().data<Event::NodeAllocation>().config, c);

  YGNodeFree(n);
  YGConfigFree(c);
}

TEST_F(EventTest, clone_node_event) {
  auto c = YGConfigNew();
  auto n = YGNodeNewWithConfig(c);
  auto clone = YGNodeClone(n);

  ASSERT_EQ(lastEvent().node, clone);
  ASSERT_EQ(lastEvent().type, Event::NodeAllocation);
  ASSERT_EQ(lastEvent().data<Event::NodeAllocation>().config, c);

  YGNodeFree(n);
  YGNodeFree(clone);
  YGConfigFree(c);
}

TEST_F(EventTest, free_node_event) {
  auto c = YGConfigNew();
  auto n = YGNodeNewWithConfig(c);
  YGNodeFree(n);

  ASSERT_EQ(lastEvent().node, n);
  ASSERT_EQ(lastEvent().type, Event::NodeDeallocation);
  ASSERT_EQ(lastEvent().data<Event::NodeDeallocation>().config, c);

  YGConfigFree(c);
}

TEST_F(EventTest, layout_events) {
  auto root = YGNodeNew();
  auto child = YGNodeNew();
  YGNodeInsertChild(root, child, 0);

  YGNodeCalculateLayout(root, 123, 456, YGDirectionLTR);

  ASSERT_EQ(events[2].node, root);
  ASSERT_EQ(events[2].type, Event::LayoutPassStart);

  ASSERT_EQ(events[3].node, child);
  ASSERT_EQ(events[3].type, Event::NodeLayout);

  ASSERT_EQ(events[4].node, child);
  ASSERT_EQ(events[4].type, Event::NodeLayout);

  ASSERT_EQ(events[5].node, child);
  ASSERT_EQ(events[5].type, Event::NodeLayout);

  ASSERT_EQ(events[6].node, root);
  ASSERT_EQ(events[6].type, Event::NodeLayout);

  ASSERT_EQ(events[7].node, root);
  ASSERT_EQ(events[7].type, Event::LayoutPassEnd);

  YGNodeFreeRecursive(root);
}

TEST_F(EventTest, layout_events_single_node) {
  auto root = YGNodeNew();
  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_EQ(events[1].node, root);
  ASSERT_EQ(events[1].type, Event::LayoutPassStart);

  ASSERT_EQ(events[2].node, root);
  ASSERT_EQ(events[2].type, Event::NodeLayout);

  ASSERT_EQ(events[3].node, root);
  ASSERT_EQ(events[3].type, Event::LayoutPassEnd);

  LayoutData layoutData =
      events[3].eventTestData<Event::LayoutPassEnd>().layoutData;

  ASSERT_EQ(layoutData.layouts, 1);
  ASSERT_EQ(layoutData.measures, 0);
  ASSERT_EQ(layoutData.maxMeasureCache, 1);
}

TEST_F(EventTest, layout_events_counts_multi_node_layout) {
  auto root = YGNodeNew();
  auto childA = YGNodeNew();
  YGNodeInsertChild(root, childA, 0);
  auto childB = YGNodeNew();
  YGNodeInsertChild(root, childB, 1);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_EQ(events[3].node, root);
  ASSERT_EQ(events[3].type, Event::LayoutPassStart);

  ASSERT_EQ(events[11].node, root);
  ASSERT_EQ(events[11].type, Event::LayoutPassEnd);

  LayoutData layoutData =
      events[11].eventTestData<Event::LayoutPassEnd>().layoutData;

  ASSERT_EQ(layoutData.layouts, 3);
  ASSERT_EQ(layoutData.measures, 2);
  ASSERT_EQ(layoutData.maxMeasureCache, 2);
}

TEST_F(EventTest, layout_events_counts_cache_hits_single_node_layout) {
  auto root = YGNodeNew();

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_EQ(events[4].node, root);
  ASSERT_EQ(events[4].type, Event::LayoutPassStart);

  ASSERT_EQ(events[6].node, root);
  ASSERT_EQ(events[6].type, Event::LayoutPassEnd);

  LayoutData layoutData =
      events[6].eventTestData<Event::LayoutPassEnd>().layoutData;

  ASSERT_EQ(layoutData.layouts, 0);
  ASSERT_EQ(layoutData.measures, 0);
  ASSERT_EQ(layoutData.cachedLayouts, 1);
  ASSERT_EQ(layoutData.cachedMeasures, 0);
}

TEST_F(EventTest, layout_events_counts_cache_hits_multi_node_layout) {
  auto root = YGNodeNew();
  auto childA = YGNodeNew();
  YGNodeInsertChild(root, childA, 0);
  auto childB = YGNodeNew();
  YGNodeInsertChild(root, childB, 1);

  YGNodeCalculateLayout(root, 987, 654, YGDirectionLTR);
  YGNodeCalculateLayout(root, 123, 456, YGDirectionLTR);

  YGNodeCalculateLayout(root, 987, 654, YGDirectionLTR);

  ASSERT_EQ(lastEvent().node, root);
  ASSERT_EQ(lastEvent().type, Event::LayoutPassEnd);

  LayoutData layoutData =
      lastEvent().eventTestData<Event::LayoutPassEnd>().layoutData;

  ASSERT_EQ(layoutData.layouts, 3);
  ASSERT_EQ(layoutData.measures, 0);
  ASSERT_EQ(layoutData.maxMeasureCache, 3);
  ASSERT_EQ(layoutData.cachedLayouts, 0);
  ASSERT_EQ(layoutData.cachedMeasures, 4);
}

TEST_F(EventTest, layout_events_has_max_measure_cache) {
  auto root = YGNodeNew();
  auto a = YGNodeNew();
  YGNodeInsertChild(root, a, 0);
  auto b = YGNodeNew();
  YGNodeInsertChild(root, b, 1);
  YGNodeStyleSetFlexBasis(a, 10.0f);

  for (auto s : {20.0f, 30.0f, 40.0f}) {
    YGNodeCalculateLayout(root, s, s, YGDirectionLTR);
  }

  ASSERT_EQ(lastEvent().node, root);
  ASSERT_EQ(lastEvent().type, Event::LayoutPassEnd);

  LayoutData layoutData =
      lastEvent().eventTestData<Event::LayoutPassEnd>().layoutData;

  ASSERT_EQ(layoutData.layouts, 3);
  ASSERT_EQ(layoutData.measures, 2);
  ASSERT_EQ(layoutData.maxMeasureCache, 4);
}

TEST_F(EventTest, nested_containers_are_not_measured_again_at_each_level) {
  const YGNodeRef root = YGNodeNew();
  YGNodeRef owner = root;
  for (size_t depth = 0; depth < 10; depth++) {
    const YGNodeRef container = YGNodeNew();
    YGNodeStyleSetFlexDirection(
        container, depth % 2 == 0 ? YGFlexDirectionRow : YGFlexDirectionColumn);
    YGNodeStyleSetAlignItems(container, YGAlignFlexStart);
    YGNodeStyleSetFlexShrink(container, 1);
    YGNodeInsertChild(owner, container, 0);
    owner = container;
  }
  const YGNodeRef item = YGNodeNew();
  YGNodeStyleSetWidth(item, 20);
  YGNodeStyleSetHeight(item, 10);
  YGNodeInsertChild(owner, item, 0);
  YGNodeCalculateLayout(root, 400, 800, YGDirectionLTR);

  const LayoutData layoutData =
      lastEvent().eventTestData<Event::LayoutPassEnd>().layoutData;
  EXPECT_LE(layoutData.measures, 30);
  YGNodeFreeRecursive(root);
}

TEST_F(EventTest, cells_with_text_are_not_measured_again_in_a_growing_row) {
  const YGNodeRef root = YGNodeNew();
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetOverflow(root, YGOverflowScroll);
  const YGNodeRef list = YGNodeNew();
  YGNodeStyleSetFlexDirection(list, YGFlexDirectionRow);
  YGNodeInsertChild(root, list, 0);
  const auto addCell = [&]() {
    const YGNodeRef cell = YGNodeNew();
    const YGNodeRef text = YGNodeNew();
    // 100 wide on one line, and one more line each time that it does not fit
    YGNodeSetMeasureFunc(
        text,
        [](YGNodeConstRef /*node*/,
           float width,
           YGMeasureMode widthMode,
           float /*height*/,
           YGMeasureMode /*heightMode*/) {
          if (widthMode == YGMeasureModeUndefined || width >= 100) {
            return YGSize{
                widthMode == YGMeasureModeExactly ? width : 100.0f, 10.0f};
          }
          return YGSize{width, 10.0f * std::ceil(100.0f / width)};
        });
    YGNodeInsertChild(cell, text, 0);
    YGNodeInsertChild(list, cell, YGNodeGetChildCount(list));
  };
  for (size_t i = 0; i < 20; i++) {
    addCell();
  }
  YGNodeCalculateLayout(root, 300, 200, YGDirectionLTR);
  EXPECT_EQ(YGNodeLayoutGetWidth(list), 2000);

  addCell();
  YGNodeCalculateLayout(root, 300, 200, YGDirectionLTR);

  const LayoutData layoutData =
      lastEvent().eventTestData<Event::LayoutPassEnd>().layoutData;
  EXPECT_EQ(YGNodeLayoutGetWidth(list), 2100);
  // Only the list and the new cell, not the 20 cells that did not change
  EXPECT_LE(layoutData.measures, 10);
  YGNodeFreeRecursive(root);
}

TEST_F(EventTest, cells_are_not_measured_again_when_a_list_gets_higher) {
  struct CellStyle {
    const char* name;
    void (*apply)(YGNodeRef row, YGNodeRef item);
  };
  const CellStyle styles[] = {
      {"flex",
       [](YGNodeRef /*row*/, YGNodeRef item) { YGNodeStyleSetFlex(item, 1); }},
      {"percent width",
       [](YGNodeRef /*row*/, YGNodeRef item) {
         YGNodeStyleSetWidthPercent(item, 50);
       }},
      {"aspect ratio",
       [](YGNodeRef /*row*/, YGNodeRef item) {
         YGNodeStyleSetWidthPercent(item, 50);
         YGNodeStyleSetAspectRatio(item, 2);
       }},
      {"wrap",
       [](YGNodeRef row, YGNodeRef /*item*/) {
         YGNodeStyleSetFlexWrap(row, YGWrapWrap);
       }},
      {"maximum height",
       [](YGNodeRef /*row*/, YGNodeRef item) {
         YGNodeStyleSetMaxHeight(item, 200);
       }},
      {"baseline",
       [](YGNodeRef row, YGNodeRef /*item*/) {
         YGNodeStyleSetAlignItems(row, YGAlignBaseline);
       }},
      {"content that fills a box with a fixed size",
       [](YGNodeRef /*row*/, YGNodeRef item) {
         YGNodeStyleSetWidth(item, 40);
         YGNodeStyleSetHeight(item, 40);
         const YGNodeRef image = YGNodeNew();
         YGNodeStyleSetWidthPercent(image, 100);
         YGNodeStyleSetHeightPercent(image, 100);
         YGNodeInsertChild(item, image, 1);
       }},
      {"percent padding",
       [](YGNodeRef /*row*/, YGNodeRef item) {
         YGNodeStyleSetPaddingPercent(item, YGEdgeAll, 5);
       }},
  };
  for (const auto& style : styles) {
    SCOPED_TRACE(style.name);
    const YGNodeRef root = YGNodeNew();
    YGNodeStyleSetOverflow(root, YGOverflowScroll);
    const YGNodeRef list = YGNodeNew();
    YGNodeInsertChild(root, list, 0);
    const auto addCell = [&]() {
      const YGNodeRef cell = YGNodeNew();
      const YGNodeRef row = YGNodeNew();
      YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
      const YGNodeRef item = YGNodeNew();
      const YGNodeRef content = YGNodeNew();
      YGNodeStyleSetHeight(content, 10);
      YGNodeInsertChild(item, content, 0);
      YGNodeInsertChild(row, item, 0);
      YGNodeInsertChild(cell, row, 0);
      style.apply(row, item);
      YGNodeInsertChild(list, cell, YGNodeGetChildCount(list));
    };
    for (size_t i = 0; i < 20; i++) {
      addCell();
    }
    YGNodeCalculateLayout(root, 300, 200, YGDirectionLTR);
    const float height = YGNodeLayoutGetHeight(list);

    addCell();
    YGNodeCalculateLayout(root, 300, 200, YGDirectionLTR);

    const LayoutData layoutData =
        lastEvent().eventTestData<Event::LayoutPassEnd>().layoutData;
    EXPECT_FLOAT_EQ(YGNodeLayoutGetHeight(list), height / 20 * 21);
    // Only the list and the new cell, not the 20 cells that did not change
    EXPECT_LE(layoutData.measures, 15);
    YGNodeFreeRecursive(root);
  }
}

TEST_F(EventTest, content_is_not_measured_again_when_the_screen_gets_higher) {
  const YGNodeRef root = YGNodeNew();
  const YGNodeRef body = YGNodeNew();
  YGNodeInsertChild(root, body, 0);
  for (size_t i = 0; i < 10; i++) {
    const YGNodeRef row = YGNodeNew();
    YGNodeStyleSetFlexDirection(row, YGFlexDirectionRow);
    const YGNodeRef item = YGNodeNew();
    YGNodeStyleSetFlex(item, 1);
    const YGNodeRef content = YGNodeNew();
    YGNodeStyleSetHeight(content, 10);
    YGNodeInsertChild(item, content, 0);
    YGNodeInsertChild(row, item, 0);
    YGNodeInsertChild(body, row, i);
  }
  YGNodeCalculateLayout(root, 300, 500, YGDirectionLTR);

  YGNodeCalculateLayout(root, 300, 800, YGDirectionLTR);

  const LayoutData layoutData =
      lastEvent().eventTestData<Event::LayoutPassEnd>().layoutData;
  EXPECT_EQ(YGNodeLayoutGetHeight(body), 100);
  EXPECT_EQ(layoutData.measures, 0);
  YGNodeFreeRecursive(root);
}

TEST_F(EventTest, grid_does_not_remeasure_empty_item_width_after_sizing_rows) {
  auto root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);
  YGNodeStyleSetJustifyContent(root, YGJustifyStart);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypeFr, 1);

  auto item = YGNodeNew();
  YGNodeStyleSetPadding(item, YGEdgeLeft, 10);
  YGNodeInsertChild(root, item, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
  const auto layoutData =
      lastEvent().eventTestData<Event::LayoutPassEnd>().layoutData;

  EXPECT_EQ(YGNodeLayoutGetWidth(item), 10);
  EXPECT_EQ(layoutData.measures, 1);
  YGNodeFreeRecursive(root);
}

TEST_F(EventTest, grid_remeasures_width_when_callback_depends_on_row_size) {
  auto root = YGNodeNew();
  YGNodeStyleSetDisplay(root, YGDisplayGrid);
  YGNodeStyleSetWidth(root, 100);
  YGNodeStyleSetHeight(root, 100);
  YGNodeStyleSetJustifyContent(root, YGJustifyStart);
  YGNodeStyleSetGridTemplateRowsCount(root, 1);
  YGNodeStyleSetGridTemplateRow(root, 0, YGGridTrackTypeFr, 1);

  auto item = YGNodeNew();
  YGNodeSetMeasureFunc(
      item,
      [](YGNodeConstRef,
         float,
         YGMeasureMode,
         float height,
         YGMeasureMode heightMode) {
        return YGSize{heightMode == YGMeasureModeExactly ? height / 2 : 10, 10};
      });
  YGNodeInsertChild(root, item, 0);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  EXPECT_EQ(YGNodeLayoutGetWidth(item), 50);
  YGNodeFreeRecursive(root);
}

TEST_F(EventTest, measure_functions_get_wrapped) {
  auto root = YGNodeNew();
  YGNodeSetMeasureFunc(
      root, [](YGNodeConstRef, float, YGMeasureMode, float, YGMeasureMode) {
        return YGSize{};
      });

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_EQ(events[2].node, root);
  ASSERT_EQ(events[2].type, Event::MeasureCallbackStart);

  ASSERT_EQ(events[events.size() - 1].node, root);
  ASSERT_EQ(events[events.size() - 1].type, Event::LayoutPassEnd);
}

TEST_F(EventTest, baseline_functions_get_wrapped) {
  auto root = YGNodeNew();
  auto child = YGNodeNew();
  YGNodeInsertChild(root, child, 0);

  YGNodeSetBaselineFunc(
      child, [](YGNodeConstRef, float, float) { return 0.0f; });
  YGNodeStyleSetFlexDirection(root, YGFlexDirectionRow);
  YGNodeStyleSetAlignItems(root, YGAlignBaseline);

  YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);

  ASSERT_EQ(events[5].node, child);
  ASSERT_EQ(events[5].type, Event::NodeBaselineStart);

  ASSERT_EQ(events[events.size() - 1].node, root);
  ASSERT_EQ(events[events.size() - 1].type, Event::LayoutPassEnd);
}

namespace {

template <Event::Type E>
EventArgs createArgs(YGNodeConstRef node, const Event::Data data) {
  using Data = Event::TypedData<E>;
  auto deleteData = [](void* x) { delete static_cast<Data*>(x); };

  return {node, E, {new Data{(data.get<E>())}, deleteData}, nullptr};
}

template <Event::Type E>
EventArgs createArgs(
    YGNodeConstRef node,
    const Event::Data data,
    TypedEventTestData<E> eventTestData) {
  using EventTestData = TypedEventTestData<E>;
  auto deleteEventTestData = [](void* x) {
    delete static_cast<EventTestData*>(x);
  };

  EventArgs args = createArgs<E>(node, data);
  args.eventTestDataPtr = {
      new EventTestData{eventTestData}, deleteEventTestData};
  return args;
}

} // namespace

void EventTest::listen(
    YGNodeConstRef node,
    Event::Type type,
    Event::Data data) {
  switch (type) {
    case Event::NodeAllocation:
      events.push_back(createArgs<Event::NodeAllocation>(node, data));
      break;
    case Event::NodeDeallocation:
      events.push_back(createArgs<Event::NodeDeallocation>(node, data));
      break;
    case Event::NodeLayout:
      events.push_back(createArgs<Event::NodeLayout>(node, data));
      break;
    case Event::LayoutPassStart:
      events.push_back(createArgs<Event::LayoutPassStart>(node, data));
      break;
    case Event::LayoutPassEnd: {
      auto& eventData = data.get<Event::LayoutPassEnd>();
      events.push_back(
          createArgs<Event::LayoutPassEnd>(
              node, data, {*eventData.layoutData}));
      break;
    }

    case Event::MeasureCallbackStart:
      events.push_back(createArgs<Event::MeasureCallbackStart>(node, data));
      break;
    case Event::MeasureCallbackEnd:
      events.push_back(createArgs<Event::MeasureCallbackEnd>(node, data));
      break;
    case Event::NodeBaselineStart:
      events.push_back(createArgs<Event::NodeBaselineStart>(node, data));
      break;
    case Event::NodeBaselineEnd:
      events.push_back(createArgs<Event::NodeBaselineEnd>(node, data));
      break;
  }
}

void EventTest::TearDown() {
  events.clear();
}

std::vector<EventArgs> EventTest::events{};

} // namespace facebook::yoga::test
