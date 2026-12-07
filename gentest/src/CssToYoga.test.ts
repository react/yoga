/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 */

import assert from 'node:assert/strict';
import {test} from 'node:test';

import {applyStyles, parseStyleAttribute} from './CssToYoga.ts';
import {CppEmitter} from './emitters/CppEmitter.ts';

function emit(style: string): string {
  const emitter = new CppEmitter();
  applyStyles(emitter, 'item', parseStyleAttribute(style), false);
  return emitter.getOutput();
}

test('emits the grid placements Chrome accepts', () => {
  for (const [style, expected] of [
    ['grid-column-start: -2', 'YGNodeStyleSetGridColumnStart(item, -2);'],
    ['grid-row-end: span 2', 'YGNodeStyleSetGridRowEndSpan(item, 2);'],
    ['grid-row-end: 2 span', 'YGNodeStyleSetGridRowEndSpan(item, 2);'],
    ['grid-row-end: +3 SPAN', 'YGNodeStyleSetGridRowEndSpan(item, 3);'],
    ['grid-row-end: span\t2', 'YGNodeStyleSetGridRowEndSpan(item, 2);'],
    ['grid-row-end: AUTO', ''],
    [
      'grid-column: 2 span / -3',
      'YGNodeStyleSetGridColumnStartSpan(item, 2);\n' +
        'YGNodeStyleSetGridColumnEnd(item, -3);',
    ],
    ['grid-area: header', 'YGNodeStyleSetGridArea(item, "header");'],
    ['grid-area: auto', ''],
    // grid-area replaces the lines set before it, and lines set after auto
    // replace its lines
    ['grid-column-start: 3; grid-area: auto', ''],
    [
      'grid-area: auto; grid-column-start: 3',
      'YGNodeStyleSetGridColumnStart(item, 3);',
    ],
    [
      'grid-column-start: 3; grid-area: header',
      'YGNodeStyleSetGridArea(item, "header");',
    ],
    // Property names are case-insensitive
    ['grid-column-start: 3; GRID-AREA: auto', ''],
    // Lines after an area name replace it when they cover all four sides, or
    // when a later grid-area replaces them
    [
      'grid-area: header; grid-row: 1; grid-column: 2',
      'YGNodeStyleSetGridRowStart(item, 1);\n' +
        'YGNodeStyleSetGridColumnStart(item, 2);',
    ],
    ['grid-area: header; grid-column-start: 3; grid-area: auto', ''],
  ]) {
    assert.equal(emit(style), expected, style);
  }
});

test('rejects grid placements Chrome ignores or Yoga cannot express', () => {
  for (const style of [
    'grid-row-end: 0',
    'grid-row-end: span',
    'grid-row-end: span 0',
    'grid-row-end: span -2',
    'grid-row-end: 1.5',
    'grid-row-end: 2147483648',
    // Named lines, including identifiers that contain U+00A0, which is not
    // CSS whitespace
    'grid-row-end: area',
    'grid-row-end: 2 area',
    'grid-row-end: span area',
    'grid-row-end: span 2',
    'grid-row-end:  span 2',
    'grid-column: 2 / 3 / 4',
    'grid-column-start: "2"',
    'grid-area: 1 / 2',
    'grid-area: span 2',
    'grid-area: span',
    'grid-area: #header',
    'grid-area: initial',
    'grid-area: header; grid-column-start: 3',
    'grid-column-start: 3 !important; grid-area: auto',
    'grid-template-columns: "20px 30px"',
  ]) {
    assert.throws(
      () => emit(style),
      /gentest cannot express|is not valid CSS/,
      style,
    );
  }
});

test('rejects minmax() sides that CSS does not allow', () => {
  assert.equal(
    emit('grid-template-columns: minmax(10px, 1fr) fit-content(10px)'),
    'YGNodeStyleSetGridTemplateColumnsCount(item, 2);\n' +
      'YGNodeStyleSetGridTemplateColumnMinMax(item, 0, YGGridTrackTypePoints, 10, YGGridTrackTypeFr, 1);\n' +
      'YGNodeStyleSetGridTemplateColumn(item, 1, YGGridTrackTypeFitContent, 10);',
  );
  for (const style of [
    'grid-template-columns: minmax(1fr, 10px)',
    'grid-template-rows: repeat(2, minmax(1fr, 10px))',
    'grid-template-columns: minmax(fit-content(10px), 20px)',
    'grid-template-columns: minmax(10px, fit-content(20px))',
  ]) {
    assert.throws(() => emit(style), /minmax\(\)/, style);
  }
});
