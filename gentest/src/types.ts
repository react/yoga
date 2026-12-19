/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 */

export type ValueWithUnit =
  | {type: 'points'; value: number}
  | {type: 'percent'; value: number}
  | {type: 'calc'; points: number; percent: number}
  | {type: 'auto'}
  | {type: 'max-content'}
  | {type: 'fit-content'}
  | {type: 'stretch'}
  | {type: 'undefined'};

export type GridTrackValue =
  | {type: 'auto'}
  | {type: 'points'; value: number}
  | {type: 'percent'; value: number}
  | {type: 'calc'; points: number; percent: number}
  | {type: 'fr'; value: number}
  | {type: 'max-content'}
  | {type: 'fit-content'; value: number};

export type GridTrack =
  GridTrackValue | {type: 'minmax'; min: GridTrackValue; max: GridTrackValue};

// The tracks of a `repeat(auto-fill | auto-fit, ...)` appear once in the list.
export type GridAutoRepeat = {
  type: 'auto-fill' | 'auto-fit';
  startIndex: number;
  trackCount: number;
};

export type GridTrackList = {tracks: GridTrack[]; autoRepeat?: GridAutoRepeat};

// An area of grid-template-areas, as the 1-based grid lines that bound it.
export type GridNamedArea = {
  name: string;
  rowStart: number;
  rowEnd: number;
  columnStart: number;
  columnEnd: number;
};

export type GridTemplateAreas = {
  rowCount: number;
  columnCount: number;
  areas: GridNamedArea[];
};

export type ParsedStyles = Map<string, string>;

export interface LayoutNode {
  id: string;
  left: number;
  top: number;
  width: number;
  height: number;
  styleAttr: string;
  experiments: string[];
  errata: string | null;
  disabled: boolean;
  innerText: string;
  children: LayoutNode[];
}

export interface TestCase {
  name: string;
  ltrLayout: LayoutNode;
  rtlLayout: LayoutNode;
  styleAttr: string;
  experiments: string[];
  errata: string | null;
  disabled: boolean;
}
