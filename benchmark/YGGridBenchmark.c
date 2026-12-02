/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <yoga/Yoga.h>

// Each sample builds, lays out and frees a tree LAYOUTS_PER_SAMPLE times, so
// that the median is hundreds of clock ticks, not three
#define NUM_REPETITIONS 100
#define LAYOUTS_PER_SAMPLE 100

#define YGBENCHMARKS(BLOCK)                \
  int main(int argc, char const* argv[]) { \
    (void)argc;                            \
    (void)argv;                            \
    clock_t __start;                       \
    clock_t __endTimes[NUM_REPETITIONS];   \
    {                                      \
      BLOCK                                \
    }                                      \
    return 0;                              \
  }

#define YGBENCHMARK(NAME, BLOCK)                              \
  __start = clock();                                          \
  for (uint32_t __i = 0; __i < NUM_REPETITIONS; __i++) {      \
    for (uint32_t __j = 0; __j < LAYOUTS_PER_SAMPLE; __j++) { \
      BLOCK                                                   \
    }                                                         \
    __endTimes[__i] = clock();                                \
  }                                                           \
  __printBenchmarkResult(NAME, __start, __endTimes);

static int __compareDoubles(const void* a, const void* b) {
  double arg1 = *(const double*)a;
  double arg2 = *(const double*)b;

  if (arg1 < arg2) {
    return -1;
  }

  if (arg1 > arg2) {
    return 1;
  }

  return 0;
}

static void
__printBenchmarkResult(char* name, clock_t start, const clock_t* endTimes) {
  double timesInMs[NUM_REPETITIONS];
  double mean = 0;
  clock_t lastEnd = start;
  for (uint32_t i = 0; i < NUM_REPETITIONS; i++) {
    timesInMs[i] = ((double)(endTimes[i] - lastEnd)) / (double)CLOCKS_PER_SEC *
        1000 / LAYOUTS_PER_SAMPLE;
    lastEnd = endTimes[i];
    mean += timesInMs[i];
  }
  mean /= NUM_REPETITIONS;

  qsort(timesInMs, NUM_REPETITIONS, sizeof(double), __compareDoubles);
  double median = timesInMs[NUM_REPETITIONS / 2];

  double variance = 0;
  for (uint32_t i = 0; i < NUM_REPETITIONS; i++) {
    variance += pow(timesInMs[i] - mean, 2);
  }
  variance /= NUM_REPETITIONS;
  double stddev = sqrt(variance);

  printf("%s: median: %lf ms, stddev: %lf ms\n", name, median, stddev);
}

static YGSize _measure(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float height,
    YGMeasureMode heightMode) {
  (void)node;
  return (YGSize){
      .width = widthMode == YGMeasureModeUndefined ? 10 : width,
      .height = heightMode == YGMeasureModeUndefined ? 10 : height,
  };
}

static YGSize _measureFixed(
    YGNodeConstRef node,
    float width,
    YGMeasureMode widthMode,
    float height,
    YGMeasureMode heightMode) {
  (void)node;
  (void)width;
  (void)widthMode;
  (void)height;
  (void)heightMode;
  return (YGSize){
      .width = 50,
      .height = 50,
  };
}

typedef enum Axis { AxisColumns, AxisRows } Axis;

static void setTrackCount(YGNodeRef node, Axis axis, size_t count) {
  if (axis == AxisColumns) {
    YGNodeStyleSetGridTemplateColumnsCount(node, count);
  } else {
    YGNodeStyleSetGridTemplateRowsCount(node, count);
  }
}

static void setTrack(
    YGNodeRef node,
    Axis axis,
    size_t index,
    YGGridTrackType type,
    float value) {
  if (axis == AxisColumns) {
    YGNodeStyleSetGridTemplateColumn(node, index, type, value);
  } else {
    YGNodeStyleSetGridTemplateRow(node, index, type, value);
  }
}

static void setTrackMinMax(
    YGNodeRef node,
    Axis axis,
    size_t index,
    YGGridTrackType minType,
    float minValue,
    YGGridTrackType maxType,
    float maxValue) {
  if (axis == AxisColumns) {
    YGNodeStyleSetGridTemplateColumnMinMax(
        node, index, minType, minValue, maxType, maxValue);
  } else {
    YGNodeStyleSetGridTemplateRowMinMax(
        node, index, minType, minValue, maxType, maxValue);
  }
}

static void setEqualTracks(
    YGNodeRef node,
    Axis axis,
    size_t count,
    YGGridTrackType type,
    float value) {
  setTrackCount(node, axis, count);
  for (size_t i = 0; i < count; i++) {
    setTrack(node, axis, i, type, value);
  }
}

static void setPercent3Tracks(YGNodeRef node, Axis axis) {
  setTrackCount(node, axis, 3);
  setTrack(node, axis, 0, YGGridTrackTypePercent, 25);
  setTrack(node, axis, 1, YGGridTrackTypePercent, 50);
  setTrack(node, axis, 2, YGGridTrackTypePercent, 25);
}

static void setMixedColumnTracks(YGNodeRef node, Axis axis) {
  setTrackCount(node, axis, 3);
  setTrack(node, axis, 0, YGGridTrackTypePoints, 200);
  setTrack(node, axis, 1, YGGridTrackTypeFr, 1);
  setTrack(node, axis, 2, YGGridTrackTypePoints, 200);
}

static void setMixedRowTracks(YGNodeRef node, Axis axis) {
  setTrackCount(node, axis, 3);
  setTrack(node, axis, 0, YGGridTrackTypePoints, 60);
  setTrack(node, axis, 1, YGGridTrackTypeFr, 1);
  setTrack(node, axis, 2, YGGridTrackTypePoints, 40);
}

static void setMinmaxColumnTracks(YGNodeRef node, Axis axis) {
  setTrackCount(node, axis, 3);
  setTrackMinMax(
      node, axis, 0, YGGridTrackTypePoints, 100, YGGridTrackTypeFr, 1);
  setTrackMinMax(
      node, axis, 1, YGGridTrackTypePoints, 100, YGGridTrackTypeFr, 1);
  setTrackMinMax(
      node, axis, 2, YGGridTrackTypePoints, 100, YGGridTrackTypeFr, 1);
}

static void setMinmaxRowTracks(YGNodeRef node, Axis axis) {
  setTrackCount(node, axis, 3);
  setTrackMinMax(
      node, axis, 0, YGGridTrackTypePoints, 50, YGGridTrackTypeAuto, 0);
  setTrackMinMax(
      node, axis, 1, YGGridTrackTypePoints, 50, YGGridTrackTypeAuto, 0);
  setTrackMinMax(
      node, axis, 2, YGGridTrackTypePoints, 50, YGGridTrackTypeAuto, 0);
}

static void setMixed20ColumnTracks(YGNodeRef node, Axis axis) {
  setTrackCount(node, axis, 20);
  for (size_t i = 0; i < 20; i += 4) {
    setTrack(node, axis, i, YGGridTrackTypePoints, 100);
    setTrack(node, axis, i + 1, YGGridTrackTypeFr, 1);
    setTrack(node, axis, i + 2, YGGridTrackTypeAuto, 0);
    setTrackMinMax(
        node, axis, i + 3, YGGridTrackTypePoints, 50, YGGridTrackTypeFr, 1);
  }
}

static void setMixed50RowTracks(YGNodeRef node, Axis axis) {
  setTrackCount(node, axis, 50);
  for (size_t i = 0; i < 50; i += 5) {
    setTrack(node, axis, i, YGGridTrackTypePoints, 40);
    setTrack(node, axis, i + 1, YGGridTrackTypeFr, 1);
    setTrack(node, axis, i + 2, YGGridTrackTypeAuto, 0);
    setTrackMinMax(
        node, axis, i + 3, YGGridTrackTypePoints, 30, YGGridTrackTypeAuto, 0);
    setTrack(node, axis, i + 4, YGGridTrackTypeFr, 2);
  }
}

YGBENCHMARKS({
  // Scenario 1: Basic fixed-size grid
  YGBENCHMARK("Grid 3x3 fixed tracks", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 300);
    YGNodeStyleSetHeight(root, 300);
    setEqualTracks(root, AxisColumns, 3, YGGridTrackTypePoints, 100);
    setEqualTracks(root, AxisRows, 3, YGGridTrackTypePoints, 100);

    for (uint32_t i = 0; i < 9; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 2: Grid with auto-sized items
  YGBENCHMARK("Grid 3x3 auto tracks", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    setEqualTracks(root, AxisColumns, 3, YGGridTrackTypeAuto, 0);
    setEqualTracks(root, AxisRows, 3, YGGridTrackTypeAuto, 0);

    for (uint32_t i = 0; i < 9; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeSetMeasureFunc(child, _measureFixed);
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 3: Grid with fr units
  YGBENCHMARK("Grid 3x3 fr tracks", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 300);
    YGNodeStyleSetHeight(root, 300);
    setEqualTracks(root, AxisColumns, 3, YGGridTrackTypeFr, 1);
    setEqualTracks(root, AxisRows, 3, YGGridTrackTypeFr, 1);

    for (uint32_t i = 0; i < 9; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 4: Grid with gaps
  YGBENCHMARK("Grid 4x4 with gaps", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 400);
    YGNodeStyleSetHeight(root, 400);
    YGNodeStyleSetGap(root, YGGutterAll, 10);
    setEqualTracks(root, AxisColumns, 4, YGGridTrackTypeFr, 1);
    setEqualTracks(root, AxisRows, 4, YGGridTrackTypeFr, 1);

    for (uint32_t i = 0; i < 16; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 5: Mixed fixed and flexible tracks
  YGBENCHMARK("Grid mixed tracks (fixed + fr)", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 800);
    YGNodeStyleSetHeight(root, 600);
    setMixedColumnTracks(root, AxisColumns);
    setMixedRowTracks(root, AxisRows);

    for (uint32_t i = 0; i < 9; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 6: Grid with spanning items
  YGBENCHMARK("Grid with spanning items", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 400);
    YGNodeStyleSetHeight(root, 400);
    YGNodeStyleSetGap(root, YGGutterAll, 8);
    setEqualTracks(root, AxisColumns, 4, YGGridTrackTypeFr, 1);
    setEqualTracks(root, AxisRows, 4, YGGridTrackTypeFr, 1);

    YGNodeRef child1 = YGNodeNew();
    YGNodeStyleSetGridColumnStart(child1, 1);
    YGNodeStyleSetGridColumnEndSpan(child1, 2);
    YGNodeInsertChild(root, child1, 0);

    YGNodeRef child2 = YGNodeNew();
    YGNodeStyleSetGridRowStart(child2, 1);
    YGNodeStyleSetGridRowEndSpan(child2, 2);
    YGNodeInsertChild(root, child2, 1);

    YGNodeRef child3 = YGNodeNew();
    YGNodeStyleSetGridColumnStart(child3, 3);
    YGNodeStyleSetGridColumnEndSpan(child3, 2);
    YGNodeStyleSetGridRowStart(child3, 3);
    YGNodeStyleSetGridRowEndSpan(child3, 2);
    YGNodeInsertChild(root, child3, 2);

    for (uint32_t i = 0; i < 8; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeInsertChild(root, child, 3 + i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 7: Auto-placement
  YGBENCHMARK("Grid auto-placement 5x5", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 500);
    YGNodeStyleSetHeight(root, 500);
    setEqualTracks(root, AxisColumns, 5, YGGridTrackTypeFr, 1);
    setEqualTracks(root, AxisRows, 5, YGGridTrackTypeFr, 1);

    for (uint32_t i = 0; i < 25; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 8: Nested grids
  YGBENCHMARK("Nested grids 3x3 with 2x2 children", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 600);
    YGNodeStyleSetHeight(root, 600);
    YGNodeStyleSetGap(root, YGGutterAll, 10);
    setEqualTracks(root, AxisColumns, 3, YGGridTrackTypeFr, 1);
    setEqualTracks(root, AxisRows, 3, YGGridTrackTypeFr, 1);

    for (uint32_t i = 0; i < 9; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeStyleSetDisplay(child, YGDisplayGrid);
      YGNodeStyleSetGap(child, YGGutterAll, 4);
      setEqualTracks(child, AxisColumns, 2, YGGridTrackTypeFr, 1);
      setEqualTracks(child, AxisRows, 2, YGGridTrackTypeFr, 1);
      YGNodeInsertChild(root, child, i);

      for (uint32_t j = 0; j < 4; j++) {
        YGNodeRef grandChild = YGNodeNew();
        YGNodeInsertChild(child, grandChild, j);
      }
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 9: Grid with alignment
  YGBENCHMARK("Grid with alignment", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 400);
    YGNodeStyleSetHeight(root, 400);
    YGNodeStyleSetJustifyContent(root, YGJustifyCenter);
    YGNodeStyleSetAlignContent(root, YGAlignCenter);
    YGNodeStyleSetGap(root, YGGutterAll, 10);
    setEqualTracks(root, AxisColumns, 3, YGGridTrackTypePoints, 80);
    setEqualTracks(root, AxisRows, 3, YGGridTrackTypePoints, 80);

    for (uint32_t i = 0; i < 9; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeStyleSetAlignSelf(child, YGAlignCenter);
      YGNodeStyleSetWidth(child, 60);
      YGNodeStyleSetHeight(child, 60);
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 10: Grid with intrinsic sizing and measure functions
  YGBENCHMARK("Grid auto tracks with measure", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 400);
    setEqualTracks(root, AxisColumns, 4, YGGridTrackTypeAuto, 0);
    setEqualTracks(root, AxisRows, 4, YGGridTrackTypeAuto, 0);

    for (uint32_t i = 0; i < 16; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeSetMeasureFunc(child, _measure);
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 11: minmax tracks
  YGBENCHMARK("Grid minmax tracks", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 600);
    YGNodeStyleSetHeight(root, 400);
    YGNodeStyleSetGap(root, YGGutterAll, 10);
    setMinmaxColumnTracks(root, AxisColumns);
    setMinmaxRowTracks(root, AxisRows);

    for (uint32_t i = 0; i < 9; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeSetMeasureFunc(child, _measureFixed);
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 12: Indefinite container size
  YGBENCHMARK("Grid indefinite container", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    setEqualTracks(root, AxisColumns, 3, YGGridTrackTypeAuto, 0);
    setEqualTracks(root, AxisRows, 2, YGGridTrackTypeAuto, 0);

    for (uint32_t i = 0; i < 6; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeStyleSetWidth(child, 80);
      YGNodeStyleSetHeight(child, 60);
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 13: Grid with percentage tracks
  YGBENCHMARK("Grid percentage tracks", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 400);
    YGNodeStyleSetHeight(root, 300);
    setPercent3Tracks(root, AxisColumns);
    setEqualTracks(root, AxisRows, 3, YGGridTrackTypePercent, 33.33f);

    for (uint32_t i = 0; i < 9; i++) {
      YGNodeRef child = YGNodeNew();
      YGNodeInsertChild(root, child, i);
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });

  // Scenario 14: Stress test - 1000 items with mixed tracks and spanning
  YGBENCHMARK("Stress test 1000 items mixed", {
    YGNodeRef root = YGNodeNew();
    YGNodeStyleSetDisplay(root, YGDisplayGrid);
    YGNodeStyleSetWidth(root, 2000);
    YGNodeStyleSetHeight(root, 5000);
    YGNodeStyleSetGap(root, YGGutterColumn, 8);
    YGNodeStyleSetGap(root, YGGutterRow, 4);
    setMixed20ColumnTracks(root, AxisColumns);
    setMixed50RowTracks(root, AxisRows);

    uint32_t childIndex = 0;

    for (uint32_t row = 1; row <= 50; row++) {
      for (uint32_t col = 1; col <= 20; col++) {
        YGNodeRef child = YGNodeNew();

        if (childIndex % 30 == 0 && col <= 17) {
          YGNodeStyleSetGridColumnStart(child, (int)col);
          YGNodeStyleSetGridColumnEndSpan(child, 3);
          YGNodeStyleSetGridRowStart(child, (int)row);
        } else if (childIndex % 40 == 0 && col <= 16) {
          YGNodeStyleSetGridColumnStart(child, (int)col);
          YGNodeStyleSetGridColumnEndSpan(child, 4);
          YGNodeStyleSetGridRowStart(child, (int)row);
        } else if (childIndex % 50 == 0 && row <= 48) {
          YGNodeStyleSetGridColumnStart(child, (int)col);
          YGNodeStyleSetGridRowStart(child, (int)row);
          YGNodeStyleSetGridRowEndSpan(child, 2);
        } else if (childIndex % 70 == 0 && row <= 47) {
          YGNodeStyleSetGridColumnStart(child, (int)col);
          YGNodeStyleSetGridRowStart(child, (int)row);
          YGNodeStyleSetGridRowEndSpan(child, 3);
        }

        YGNodeInsertChild(root, child, childIndex);
        childIndex++;
      }
    }

    YGNodeCalculateLayout(root, YGUndefined, YGUndefined, YGDirectionLTR);
    YGNodeFreeRecursive(root);
  });
});
