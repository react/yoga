/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 */

import Yoga, {GridTrackType, Justify} from 'yoga-layout';
import type {GridTrackValue} from 'yoga-layout';

test('grid_line_setters_set_each_line', () => {
  const node = Yoga.Node.create();

  node.setGridColumnStart(2);
  node.setGridColumnEnd(3);
  node.setGridRowStart(4);
  node.setGridRowEnd(-1);

  expect(node.getGridColumnStart()).toBe(2);
  expect(node.getGridColumnEnd()).toBe(3);
  expect(node.getGridRowStart()).toBe(4);
  expect(node.getGridRowEnd()).toBe(-1);
});

// The getter of a line returns 0 unless the line is a line number
test('grid_span_setters_replace_each_line', () => {
  const node = Yoga.Node.create();
  node.setGridColumnStart(2);
  node.setGridColumnEnd(3);
  node.setGridRowStart(4);
  node.setGridRowEnd(5);

  node.setGridColumnStartSpan(2);
  expect(node.getGridColumnStart()).toBe(0);
  expect(node.getGridColumnEnd()).toBe(3);

  node.setGridColumnEndSpan(2);
  expect(node.getGridColumnEnd()).toBe(0);
  expect(node.getGridRowStart()).toBe(4);

  node.setGridRowStartSpan(2);
  expect(node.getGridRowStart()).toBe(0);
  expect(node.getGridRowEnd()).toBe(5);

  node.setGridRowEndSpan(2);
  expect(node.getGridRowEnd()).toBe(0);
});

test('justify_items_and_justify_self_are_separate_properties', () => {
  const node = Yoga.Node.create();

  node.setJustifyItems(Justify.Center);
  node.setJustifySelf(Justify.End);

  expect(node.getJustifyItems()).toBe(Justify.Center);
  expect(node.getJustifySelf()).toBe(Justify.End);
});

// The C API has no getter for a track list, so this shows only that each
// setter reaches Yoga. The grid fixtures check the tracks themselves.
test('grid_track_list_setters_dirty_the_node', () => {
  const tracks: GridTrackValue[] = [
    {type: GridTrackType.Points, value: 100},
    {type: GridTrackType.Percent, value: 50},
    {type: GridTrackType.Fr, value: 1},
    {type: GridTrackType.Auto},
    {
      type: GridTrackType.Minmax,
      min: {type: GridTrackType.Points, value: 10},
      max: {type: GridTrackType.Fr, value: 2},
    },
  ];
  const node = Yoga.Node.create();
  const setters = [
    () => node.setGridTemplateColumns(tracks),
    () => node.setGridTemplateRows(tracks),
    () => node.setGridAutoColumns(tracks),
    () => node.setGridAutoRows(tracks),
  ];

  for (const setTracks of setters) {
    node.calculateLayout(undefined, undefined);
    expect(node.isDirty()).toBe(false);
    setTracks();
    expect(node.isDirty()).toBe(true);
  }
});

// A side of minmax() cannot be a minmax() itself. The setter throws before it
// changes the node, so the tracks set earlier stay.
test('grid_track_list_setters_reject_nested_minmax', () => {
  const points = (value: number): GridTrackValue => ({
    type: GridTrackType.Points,
    value,
  });
  const nested: GridTrackValue = {
    type: GridTrackType.Minmax,
    min: points(60),
    max: points(60),
  };
  const node = Yoga.Node.create();
  node.setGridTemplateColumns([points(100)]);
  node.calculateLayout(undefined, undefined);

  for (const track of [
    {type: GridTrackType.Minmax, min: nested, max: points(80)},
    {type: GridTrackType.Minmax, min: points(20), max: nested},
  ]) {
    expect(() => node.setGridTemplateColumns([track])).toThrow(
      'CSS minmax() does not nest',
    );
    expect(node.isDirty()).toBe(false);
  }
});
