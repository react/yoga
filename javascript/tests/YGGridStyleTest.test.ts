/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 */

import Yoga, {Align, Display, GridTrackType, Justify} from 'yoga-layout';
import type {GridTrackValue} from 'yoga-layout';

test('content_alignment_defaults_to_auto', () => {
  const node = Yoga.Node.create();

  expect(node.getJustifyContent()).toBe(Justify.Auto);
  expect(node.getAlignContent()).toBe(Align.Auto);
});

test('web_defaults_restore_stretch_when_reset', () => {
  const config = Yoga.Config.create();
  config.setUseWebDefaults(true);
  const node = Yoga.Node.create(config);

  expect(node.getAlignContent()).toBe(Align.Stretch);
  node.setAlignContent(Align.Auto);
  expect(node.getAlignContent()).toBe(Align.Auto);

  node.reset();
  expect(node.getAlignContent()).toBe(Align.Stretch);
  expect(node.getJustifyContent()).toBe(Justify.Auto);
});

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

// Each setter must pass every track to its own list, including both sides of
// minmax(). The 10px minimum of the last track binds only in the narrow layout.
// An automatic list sizes the tracks after an explicit 0px track, and the last
// item of a template is placed from the end of the explicit grid, so neither
// passes with the tracks set on the other list.
test.each([
  [
    'template_columns',
    'setGridTemplateColumns',
    'setGridColumnStart',
    'left',
    'width',
    null,
  ],
  [
    'template_rows',
    'setGridTemplateRows',
    'setGridRowStart',
    'top',
    'height',
    null,
  ],
  [
    'auto_columns',
    'setGridAutoColumns',
    'setGridColumnStart',
    'left',
    'width',
    'setGridTemplateColumns',
  ],
  [
    'auto_rows',
    'setGridAutoRows',
    'setGridRowStart',
    'top',
    'height',
    'setGridTemplateRows',
  ],
] as const)(
  'grid_track_list_setter_sets_%s',
  (_name, setter, place, offset, size, explicitSetter) => {
    const tracks: GridTrackValue[] = [
      {type: GridTrackType.Points, value: 40},
      {type: GridTrackType.Percent, value: 20},
      {type: GridTrackType.Fr, value: 1},
      {type: GridTrackType.Auto},
      {
        type: GridTrackType.Minmax,
        min: {type: GridTrackType.Points, value: 10},
        max: {type: GridTrackType.Fr, value: 2},
      },
    ];
    const node = Yoga.Node.create();
    node.setDisplay(Display.Grid);
    if (explicitSetter !== null) {
      node[explicitSetter]([{type: GridTrackType.Points, value: 0}]);
    }
    const children = tracks.map((_, index) => {
      const child = Yoga.Node.create();
      if (explicitSetter !== null) {
        child[place](index + 2);
      } else {
        child[place](index === tracks.length - 1 ? -2 : index + 1);
      }
      node.insertChild(child, index);
      return child;
    });
    if (size === 'width') {
      children[3].setWidth(20);
    } else {
      children[3].setHeight(20);
    }
    const layoutTracks = (available: number): number[][] => {
      node.calculateLayout(available, available);
      return children.map(child => {
        const layout = child.getComputedLayout();
        return [layout[offset], layout[size]];
      });
    };

    layoutTracks(300);
    expect(node.isDirty()).toBe(false);
    node[setter](tracks);
    expect(node.isDirty()).toBe(true);

    expect(layoutTracks(300)).toEqual([
      [0, 40],
      [40, 60],
      [100, 60],
      [160, 20],
      [180, 120],
    ]);
    expect(layoutTracks(90)).toEqual([
      [0, 40],
      [40, 18],
      [58, 2],
      [60, 20],
      [80, 10],
    ]);
  },
);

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
