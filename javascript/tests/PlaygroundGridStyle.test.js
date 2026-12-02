/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 */

// JavaScript rather than TypeScript: javascript/tsconfig.json checks tests as
// NodeNext modules, under which the website's CommonJS sources cannot import
// the yoga-layout ES module
import Yoga, {Display} from 'yoga-layout';

import {applyStyle} from '../../website/src/components/FlexStyle.ts';

test('playground_ignores_a_track_list_with_a_flexible_minmax_minimum', () => {
  const grid = Yoga.Node.create();
  grid.setDisplay(Display.Grid);
  const item = Yoga.Node.create();
  grid.insertChild(item, 0);

  applyStyle(grid, {gridTemplateColumns: 'minmax(40px, 2fr)'});
  grid.calculateLayout(100, 20);
  expect(item.getComputedWidth()).toBe(100);

  applyStyle(grid, {gridTemplateColumns: '20px minmax(1fr, 2fr)'});
  grid.calculateLayout(100, 20);
  expect(item.getComputedWidth()).toBe(100);
});
