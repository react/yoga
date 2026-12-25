/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 */

import type Emitter from './emitters/Emitter.ts';
import type {
  ParsedStyles,
  ValueWithUnit,
  GridNamedArea,
  GridTemplateAreas,
  GridTrackList,
  GridTrackValue,
} from './types.ts';

const INVISIBLE_BORDER_STYLES = new Set(['none', 'initial']);

/**
 * Parse a raw inline style attribute string into a Map of property → value.
 * Expands common shorthands used in fixtures so individual longhand
 * properties are always present in the returned map.
 */
export function parseStyleAttribute(styleAttr: string): ParsedStyles {
  const styles: ParsedStyles = new Map();
  if (!styleAttr) return styles;

  const declarations = styleAttr.split(';');
  for (const decl of declarations) {
    const trimmed = trimCssWhitespace(decl);
    if (!trimmed) continue;

    const colonIdx = trimmed.indexOf(':');
    if (colonIdx === -1) continue;

    // Property names are ASCII case-insensitive, except custom properties
    const name = trimCssWhitespace(trimmed.slice(0, colonIdx));
    const prop = name.startsWith('--') ? name : name.toLowerCase();
    let value = trimCssWhitespace(trimmed.slice(colonIdx + 1));

    // Reject a priority that a later grid-area could otherwise erase
    if (GRID_PLACEMENT_PROPERTIES.has(prop) && value.includes('!')) {
      throw new Error(
        `gentest cannot express "${prop}: ${value}", because it does not model declaration priority. Remove !important and order the declarations instead.`,
      );
    }

    // Strip single or double quotes from values (e.g., align-items: 'stretch'),
    // except in grid placements and track lists, where Chrome drops a quoted
    // value
    if (
      !GRID_UNQUOTED_PROPERTIES.has(prop) &&
      ((value.startsWith("'") && value.endsWith("'")) ||
        (value.startsWith('"') && value.endsWith('"')))
    ) {
      value = value.slice(1, -1);
    }

    expandShorthand(styles, prop, value);
  }

  resolveGridArea(styles);
  return styles;
}

const GRID_LINE_PROPERTIES = [
  'grid-row-start',
  'grid-column-start',
  'grid-row-end',
  'grid-column-end',
];
const GRID_PLACEMENT_PROPERTIES = new Set([
  ...GRID_LINE_PROPERTIES,
  'grid-row',
  'grid-column',
  'grid-area',
]);
const GRID_UNQUOTED_PROPERTIES = new Set([
  ...GRID_PLACEMENT_PROPERTIES,
  'grid-template-columns',
  'grid-template-rows',
  'grid-auto-columns',
  'grid-auto-rows',
]);

function expandShorthand(
  styles: ParsedStyles,
  prop: string,
  value: string,
): void {
  switch (prop) {
    case 'grid-column':
    case 'grid-row': {
      const lines = value.split('/').map(trimCssWhitespace);
      if (lines.length > 2) {
        throw new Error(
          `"${prop}: ${value}" is not valid CSS because ${prop} takes at most two lines, so Chrome ignores it and the generated test would not match the fixture. Separate a start and an end line with one "/".`,
        );
      }
      const [start, end = 'auto'] = lines;
      styles.set(`${prop}-start`, start);
      styles.set(`${prop}-end`, end);
      break;
    }

    // grid-area sets all four lines (css-grid-1 §8.4), so it replaces the
    // lines declared before it
    case 'grid-area':
      for (const line of GRID_LINE_PROPERTIES) {
        styles.delete(line);
      }
      styles.delete(prop);
      if (/^auto$/i.test(value)) {
        for (const line of GRID_LINE_PROPERTIES) {
          styles.set(line, 'auto');
        }
      } else {
        styles.set(prop, value);
      }
      break;

    case 'flex': {
      // Only handle `flex: N` (single numeric value) as used in fixtures
      const n = parseFloat(value);
      if (!isNaN(n) && value.trim() === String(n)) {
        styles.set('flex-grow', String(n));
        styles.set('flex-shrink', '1');
        styles.set('flex-basis', '0%');
      } else {
        // Pass through complex flex values as-is
        styles.set(prop, value);
      }
      break;
    }

    default:
      styles.set(prop, value);
      break;
  }
}

// Drops a named grid-area whose four lines all have later declarations, and
// rejects one with only some, since Yoga places an item either in a named area
// or by its lines
function resolveGridArea(styles: ParsedStyles): void {
  if (!styles.has('grid-area')) {
    return;
  }
  const lines = GRID_LINE_PROPERTIES.filter(line => styles.has(line));
  if (lines.length === GRID_LINE_PROPERTIES.length) {
    styles.delete('grid-area');
  } else if (lines.length > 0) {
    throw new Error(
      `gentest cannot express a named grid-area followed by ${lines.join(', ')}, because Yoga places an item either in a named area or by its lines. After the area, set all four lines or none.`,
    );
  }
}

// Trims CSS whitespace, which leaves out U+00A0 and the other Unicode spaces
// that String.prototype.trim() removes (css-syntax-3 §4.2)
function trimCssWhitespace(value: string): string {
  return value.replace(/^[ \t\n\r\f]+|[ \t\n\r\f]+$/g, '');
}

/**
 * Map parsed CSS properties to Yoga emitter method calls.
 */
export function applyStyles(
  emitter: Emitter,
  nodeName: string,
  styles: ParsedStyles,
  isRoot: boolean,
): void {
  // Root nodes get implicit absolute positioning from the template CSS.
  if (isRoot && !styles.has('position')) {
    emitter.setPositionType(nodeName, positionValue('absolute'));
  }

  for (const [prop, value] of styles) {
    switch (prop) {
      case 'direction':
        emitter.setDirection(nodeName, directionValue(value));
        break;

      case 'position':
        if (value !== 'relative') {
          emitter.setPositionType(nodeName, positionValue(value));
        }
        break;

      case 'flex-direction':
        if (value !== 'column') {
          emitter.setFlexDirection(nodeName, flexDirectionValue(value));
        }
        break;

      case 'justify-items': {
        const mapped = justifyValue(value);
        if (mapped !== undefined) {
          emitter.setJustifyItems(nodeName, mapped);
        }
        break;
      }

      case 'justify-self': {
        const mapped = justifyValue(value);
        if (mapped !== undefined) {
          emitter.setJustifySelf(nodeName, mapped);
        }
        break;
      }

      case 'flex-wrap':
        if (value !== 'nowrap') {
          emitter.setFlexWrap(nodeName, wrapValue(value));
        }
        break;

      case 'justify-content': {
        const mapped =
          value === 'normal' ? 'YGJustifyAuto' : justifyValue(value);
        if (mapped !== undefined) {
          emitter.setJustifyContent(nodeName, mapped);
        }
        break;
      }

      case 'align-content': {
        // Yoga start-aligns flex lines for Auto, whereas CSS normal stretches them.
        const mapped =
          value === 'normal'
            ? alignValue(styles.get('display') === 'grid' ? 'auto' : 'stretch')
            : alignValue(value);
        if (mapped !== undefined) {
          emitter.setAlignContent(nodeName, mapped);
        }
        break;
      }

      case 'align-items': {
        const mapped = alignValue(value);
        if (mapped !== undefined && value !== 'stretch') {
          emitter.setAlignItems(nodeName, mapped);
        }
        break;
      }

      case 'align-self': {
        const mapped = alignValue(value);
        if (mapped !== undefined) {
          emitter.setAlignSelf(nodeName, mapped);
        }
        break;
      }

      case 'overflow':
        if (value !== 'visible') {
          emitter.setOverflow(nodeName, overflowValue(value));
        }
        break;

      case 'display':
        if (value !== 'flex') {
          emitter.setDisplay(nodeName, displayValue(value));
        }
        break;

      case 'box-sizing':
        if (value !== 'border-box') {
          emitter.setBoxSizing(nodeName, boxSizingValue(value));
        }
        break;

      case 'flex-grow':
        if (value !== '0') {
          emitter.setFlexGrow(nodeName, value);
        }
        break;

      case 'flex-shrink':
        if (value !== '0') {
          emitter.setFlexShrink(nodeName, value);
        }
        break;

      case 'order':
        emitter.setOrder(nodeName, value);
        break;

      case 'flex-basis': {
        const parsed = parseCssLength(value);
        if (parsed != null) emitter.setFlexBasis(nodeName, parsed);
        break;
      }

      case 'aspect-ratio':
        emitter.setAspectRatio(nodeName, parseValueWithUnit(value));
        break;

      // Dimensions
      case 'width': {
        const parsed = parseCssLength(value);
        if (parsed != null) emitter.setWidth(nodeName, parsed);
        break;
      }
      case 'height': {
        const parsed = parseCssLength(value);
        if (parsed != null) emitter.setHeight(nodeName, parsed);
        break;
      }
      case 'min-width': {
        if (value !== 'auto') {
          const parsed = parseCssLength(value);
          if (parsed != null) emitter.setMinWidth(nodeName, parsed);
        }
        break;
      }
      case 'min-height': {
        if (value !== 'auto') {
          const parsed = parseCssLength(value);
          if (parsed != null) emitter.setMinHeight(nodeName, parsed);
        }
        break;
      }
      case 'max-width': {
        const parsed = parseCssLength(value);
        if (parsed != null) emitter.setMaxWidth(nodeName, parsed);
        break;
      }
      case 'max-height': {
        const parsed = parseCssLength(value);
        if (parsed != null) emitter.setMaxHeight(nodeName, parsed);
        break;
      }

      // Insets - physical
      case 'left': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPosition(nodeName, edgeValue('left'), parsed);
        }
        break;
      }
      case 'top': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPosition(nodeName, edgeValue('top'), parsed);
        }
        break;
      }
      case 'right': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPosition(nodeName, edgeValue('right'), parsed);
        }
        break;
      }
      case 'bottom': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPosition(nodeName, edgeValue('bottom'), parsed);
        }
        break;
      }

      // Insets - logical
      case 'inset-inline-start': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPosition(nodeName, edgeValue('start'), parsed);
        }
        break;
      }
      case 'inset-inline-end': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPosition(nodeName, edgeValue('end'), parsed);
        }
        break;
      }
      case 'inset-block-start': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPosition(nodeName, edgeValue('top'), parsed);
        }
        break;
      }
      case 'inset-block-end': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPosition(nodeName, edgeValue('bottom'), parsed);
        }
        break;
      }

      // Box shorthands
      case 'margin':
      case 'padding':
      case 'border-width': {
        const parse =
          prop === 'border-width' ? parseBorderWidth : parseCssLength;
        const emit = (edge: string, v: ValueWithUnit) => {
          if (prop === 'margin') emitter.setMargin(nodeName, edge, v);
          else if (prop === 'padding') emitter.setPadding(nodeName, edge, v);
          else emitter.setBorder(nodeName, edge, v);
        };
        const parts = value.split(/\s+/);
        switch (parts.length) {
          case 1: {
            const parsed = parse(parts[0]);
            if (parsed != null) {
              emit(edgeValue('all'), parsed);
            }
            break;
          }
          case 2: {
            const vertVal = parse(parts[0]);
            const horizVal = parse(parts[1]);
            if (vertVal != null) {
              emit(edgeValue('vertical'), vertVal);
            }
            if (horizVal != null) {
              emit(edgeValue('horizontal'), horizVal);
            }
            break;
          }
          case 3: {
            const topVal = parse(parts[0]);
            const horizVal = parse(parts[1]);
            const bottomVal = parse(parts[2]);
            if (topVal != null) {
              emit(edgeValue('top'), topVal);
            }
            if (horizVal != null) {
              emit(edgeValue('horizontal'), horizVal);
            }
            if (bottomVal != null) {
              emit(edgeValue('bottom'), bottomVal);
            }
            break;
          }
          case 4: {
            const topVal = parse(parts[0]);
            const rightVal = parse(parts[1]);
            const bottomVal = parse(parts[2]);
            const leftVal = parse(parts[3]);
            if (topVal != null) {
              emit(edgeValue('top'), topVal);
            }
            if (rightVal != null) {
              emit(edgeValue('right'), rightVal);
            }
            if (bottomVal != null) {
              emit(edgeValue('bottom'), bottomVal);
            }
            if (leftVal != null) {
              emit(edgeValue('left'), leftVal);
            }
            break;
          }
        }
        break;
      }

      // Gap shorthand
      case 'gap': {
        const parts = value.split(/\s+/);
        if (parts.length === 1) {
          const parsed = parseCssLength(parts[0]);
          if (parsed != null) {
            emitter.setGap(nodeName, gutterValue('all'), parsed);
          }
        } else {
          const rowVal = parseCssLength(parts[0]);
          const colVal = parseCssLength(parts[1]);
          if (rowVal != null) {
            emitter.setGap(nodeName, gutterValue('row'), rowVal);
          }
          if (colVal != null) {
            emitter.setGap(nodeName, gutterValue('column'), colVal);
          }
        }
        break;
      }

      // Margins - shorthand logical
      case 'margin-inline': {
        const parts = value.split(/\s+/);
        if (parts.length === 1) {
          const parsed = parseCssLength(parts[0]);
          if (parsed != null) {
            emitter.setMargin(nodeName, edgeValue('horizontal'), parsed);
          }
        } else {
          const startVal = parseCssLength(parts[0]);
          const endVal = parseCssLength(parts[1]);
          if (startVal != null) {
            emitter.setMargin(nodeName, edgeValue('start'), startVal);
          }
          if (endVal != null) {
            emitter.setMargin(nodeName, edgeValue('end'), endVal);
          }
        }
        break;
      }
      case 'margin-block': {
        const parts = value.split(/\s+/);
        if (parts.length === 1) {
          const parsed = parseCssLength(parts[0]);
          if (parsed != null) {
            emitter.setMargin(nodeName, edgeValue('vertical'), parsed);
          }
        } else {
          const topVal = parseCssLength(parts[0]);
          const bottomVal = parseCssLength(parts[1]);
          if (topVal != null) {
            emitter.setMargin(nodeName, edgeValue('top'), topVal);
          }
          if (bottomVal != null) {
            emitter.setMargin(nodeName, edgeValue('bottom'), bottomVal);
          }
        }
        break;
      }

      // Margins - physical
      case 'margin-left': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setMargin(nodeName, edgeValue('left'), parsed);
        }
        break;
      }
      case 'margin-top': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setMargin(nodeName, edgeValue('top'), parsed);
        }
        break;
      }
      case 'margin-right': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setMargin(nodeName, edgeValue('right'), parsed);
        }
        break;
      }
      case 'margin-bottom': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setMargin(nodeName, edgeValue('bottom'), parsed);
        }
        break;
      }

      // Margins - logical
      case 'margin-inline-start': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setMargin(nodeName, edgeValue('start'), parsed);
        }
        break;
      }
      case 'margin-inline-end': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setMargin(nodeName, edgeValue('end'), parsed);
        }
        break;
      }
      case 'margin-block-start': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setMargin(nodeName, edgeValue('top'), parsed);
        }
        break;
      }
      case 'margin-block-end': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setMargin(nodeName, edgeValue('bottom'), parsed);
        }
        break;
      }

      // Padding - physical
      case 'padding-left': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPadding(nodeName, edgeValue('left'), parsed);
        }
        break;
      }
      case 'padding-top': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPadding(nodeName, edgeValue('top'), parsed);
        }
        break;
      }
      case 'padding-right': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPadding(nodeName, edgeValue('right'), parsed);
        }
        break;
      }
      case 'padding-bottom': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPadding(nodeName, edgeValue('bottom'), parsed);
        }
        break;
      }

      // Padding - logical
      case 'padding-inline-start': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPadding(nodeName, edgeValue('start'), parsed);
        }
        break;
      }
      case 'padding-inline-end': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPadding(nodeName, edgeValue('end'), parsed);
        }
        break;
      }
      case 'padding-inline': {
        const parts = value.split(/\s+/);
        if (parts.length === 1) {
          const parsed = parseCssLength(parts[0]);
          if (parsed != null) {
            emitter.setPadding(nodeName, edgeValue('horizontal'), parsed);
          }
        } else {
          const startVal = parseCssLength(parts[0]);
          const endVal = parseCssLength(parts[1]);
          if (startVal != null) {
            emitter.setPadding(nodeName, edgeValue('start'), startVal);
          }
          if (endVal != null) {
            emitter.setPadding(nodeName, edgeValue('end'), endVal);
          }
        }
        break;
      }
      case 'padding-block': {
        const parts = value.split(/\s+/);
        if (parts.length === 1) {
          const parsed = parseCssLength(parts[0]);
          if (parsed != null) {
            emitter.setPadding(nodeName, edgeValue('vertical'), parsed);
          }
        } else {
          const topVal = parseCssLength(parts[0]);
          const bottomVal = parseCssLength(parts[1]);
          if (topVal != null) {
            emitter.setPadding(nodeName, edgeValue('top'), topVal);
          }
          if (bottomVal != null) {
            emitter.setPadding(nodeName, edgeValue('bottom'), bottomVal);
          }
        }
        break;
      }
      case 'padding-block-start': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPadding(nodeName, edgeValue('top'), parsed);
        }
        break;
      }
      case 'padding-block-end': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setPadding(nodeName, edgeValue('bottom'), parsed);
        }
        break;
      }

      // Border - compound shorthands (e.g. `border: 10px solid black`)
      case 'border': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('all'), width);
        }
        break;
      }
      case 'border-top': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('top'), width);
        }
        break;
      }
      case 'border-right': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('right'), width);
        }
        break;
      }
      case 'border-bottom': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('bottom'), width);
        }
        break;
      }
      case 'border-left': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('left'), width);
        }
        break;
      }
      case 'border-block': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('vertical'), width);
        }
        break;
      }
      case 'border-inline': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('horizontal'), width);
        }
        break;
      }
      case 'border-block-start': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('top'), width);
        }
        break;
      }
      case 'border-block-end': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('bottom'), width);
        }
        break;
      }
      case 'border-inline-start': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('start'), width);
        }
        break;
      }
      case 'border-inline-end': {
        const width = extractBorderWidth(value);
        if (width != null) {
          emitter.setBorder(nodeName, edgeValue('end'), width);
        }
        break;
      }

      // Border - physical
      case 'border-left-width': {
        const borderStyle = styles.get('border-left-style');
        if (!borderStyle || !INVISIBLE_BORDER_STYLES.has(borderStyle)) {
          const parsed = parseBorderWidth(value);
          if (parsed != null) {
            emitter.setBorder(nodeName, edgeValue('left'), parsed);
          }
        }
        break;
      }
      case 'border-top-width': {
        const borderStyle = styles.get('border-top-style');
        if (!borderStyle || !INVISIBLE_BORDER_STYLES.has(borderStyle)) {
          const parsed = parseBorderWidth(value);
          if (parsed != null) {
            emitter.setBorder(nodeName, edgeValue('top'), parsed);
          }
        }
        break;
      }
      case 'border-right-width': {
        const borderStyle = styles.get('border-right-style');
        if (!borderStyle || !INVISIBLE_BORDER_STYLES.has(borderStyle)) {
          const parsed = parseBorderWidth(value);
          if (parsed != null) {
            emitter.setBorder(nodeName, edgeValue('right'), parsed);
          }
        }
        break;
      }
      case 'border-bottom-width': {
        const borderStyle = styles.get('border-bottom-style');
        if (!borderStyle || !INVISIBLE_BORDER_STYLES.has(borderStyle)) {
          const parsed = parseBorderWidth(value);
          if (parsed != null) {
            emitter.setBorder(nodeName, edgeValue('bottom'), parsed);
          }
        }
        break;
      }

      // Border - logical
      case 'border-inline-start-width': {
        const borderStyle = styles.get('border-inline-start-style');
        if (!borderStyle || !INVISIBLE_BORDER_STYLES.has(borderStyle)) {
          const parsed = parseBorderWidth(value);
          if (parsed != null) {
            emitter.setBorder(nodeName, edgeValue('start'), parsed);
          }
        }
        break;
      }
      case 'border-inline-end-width': {
        const borderStyle = styles.get('border-inline-end-style');
        if (!borderStyle || !INVISIBLE_BORDER_STYLES.has(borderStyle)) {
          const parsed = parseBorderWidth(value);
          if (parsed != null) {
            emitter.setBorder(nodeName, edgeValue('end'), parsed);
          }
        }
        break;
      }
      case 'border-block-start-width': {
        const borderStyle = styles.get('border-block-start-style');
        if (!borderStyle || !INVISIBLE_BORDER_STYLES.has(borderStyle)) {
          const parsed = parseBorderWidth(value);
          if (parsed != null) {
            emitter.setBorder(nodeName, edgeValue('top'), parsed);
          }
        }
        break;
      }
      case 'border-block-end-width': {
        const borderStyle = styles.get('border-block-end-style');
        if (!borderStyle || !INVISIBLE_BORDER_STYLES.has(borderStyle)) {
          const parsed = parseBorderWidth(value);
          if (parsed != null) {
            emitter.setBorder(nodeName, edgeValue('bottom'), parsed);
          }
        }
        break;
      }

      // Gap
      case 'row-gap': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setGap(nodeName, gutterValue('row'), parsed);
        }
        break;
      }
      case 'column-gap': {
        const parsed = parseCssLength(value);
        if (parsed != null) {
          emitter.setGap(nodeName, gutterValue('column'), parsed);
        }
        break;
      }

      case 'grid-template-columns':
        if (value !== 'none') {
          const list = parseGridTrackList(value);
          emitter.setGridTemplateColumns(nodeName, list.tracks);
          if (list.autoRepeat) {
            emitter.setGridTemplateColumnsAutoRepeat(nodeName, list.autoRepeat);
          }
        }
        break;
      case 'grid-template-rows':
        if (value !== 'none') {
          const list = parseGridTrackList(value);
          emitter.setGridTemplateRows(nodeName, list.tracks);
          if (list.autoRepeat) {
            emitter.setGridTemplateRowsAutoRepeat(nodeName, list.autoRepeat);
          }
        }
        break;
      case 'grid-auto-columns':
        if (value !== 'auto') {
          emitter.setGridAutoColumns(
            nodeName,
            parseGridTrackList(value).tracks,
          );
        }
        break;
      case 'grid-auto-rows':
        if (value !== 'auto') {
          emitter.setGridAutoRows(nodeName, parseGridTrackList(value).tracks);
        }
        break;

      case 'grid-auto-flow': {
        const mapped = gridAutoFlowValue(value);
        if (mapped !== 'YGGridAutoFlowRow') {
          emitter.setGridAutoFlow(nodeName, mapped);
        }
        break;
      }

      case 'grid-template-areas':
        if (value !== 'none') {
          emitter.setGridTemplateAreas(nodeName, parseGridTemplateAreas(value));
        }
        break;

      case 'grid-area':
        emitGridArea(emitter, nodeName, value);
        break;

      case 'grid-column-start':
        emitGridLine(emitter, nodeName, 'column', 'start', value);
        break;
      case 'grid-column-end':
        emitGridLine(emitter, nodeName, 'column', 'end', value);
        break;
      case 'grid-row-start':
        emitGridLine(emitter, nodeName, 'row', 'start', value);
        break;
      case 'grid-row-end':
        emitGridLine(emitter, nodeName, 'row', 'end', value);
        break;
    }
  }
}

// Value parsers

export function parseValueWithUnit(value: string): ValueWithUnit {
  if (value === 'auto') return {type: 'auto'};
  if (value === 'undefined') return {type: 'undefined'};
  if (value === 'max-content') return {type: 'max-content'};
  if (value === 'fit-content') return {type: 'fit-content'};
  if (value === 'stretch' || value === '-webkit-fill-available')
    return {type: 'stretch'};
  if (value.endsWith('%')) return {type: 'percent', value: parseFloat(value)};
  return {type: 'points', value: parseFloat(value)};
}

/**
 * Parse a CSS length value, rejecting unitless non-zero numbers.
 * In CSS, only `0` is valid without a unit for length properties.
 * Invalid values (e.g. `padding-top: 10` without `px`) return null.
 */
export function parseCssLength(value: string): ValueWithUnit | null {
  if (value.startsWith('calc(')) return parseCalc(value);
  if (value === 'auto') return {type: 'auto'};
  if (value === 'undefined') return {type: 'undefined'};
  if (value === 'max-content') return {type: 'max-content'};
  if (value === 'fit-content') return {type: 'fit-content'};
  if (value === 'stretch' || value === '-webkit-fill-available')
    return {type: 'stretch'};
  if (value.endsWith('%')) return {type: 'percent', value: parseFloat(value)};
  if (value.endsWith('px')) return {type: 'points', value: parseFloat(value)};
  // Unitless 0 is valid
  const num = parseFloat(value);
  if (num === 0 && !isNaN(num)) return {type: 'points', value: 0};
  // Unitless non-zero number is invalid CSS for length properties
  return null;
}

/**
 * Parse `calc()` as a sum of `px` and `%` terms, such as
 * `calc(100% - 20px)`, into the point value and percentage Yoga stores.
 * Anything else throws, so a fixture cannot hand Yoga a different length from
 * the one Chrome lays out.
 */
function parseCalc(value: string): Extract<ValueWithUnit, {type: 'calc'}> {
  const sum = /^calc\((.*)\)$/.exec(value)?.[1] ?? '';
  const term = /\s*([+-]?)\s*(\d+(?:\.\d+)?)(px|%)\s*/y;
  let points = 0;
  let percent = 0;
  while (term.lastIndex < sum.length) {
    const first = term.lastIndex === 0;
    const match = term.exec(sum);
    if (match == null || (!first && match[1] === '')) {
      throw new Error(`Unsupported calc() in a fixture: ${value}`);
    }
    const amount = (match[1] === '-' ? -1 : 1) * parseFloat(match[2]);
    if (match[3] === '%') {
      percent += amount;
    } else {
      points += amount;
    }
  }
  if (sum === '') {
    throw new Error(`Unsupported calc() in a fixture: ${value}`);
  }
  return {type: 'calc', points, percent};
}

/**
 * Parse a CSS border-width value. Rejects unitless non-zero numbers
 * and percentage values (CSS border-width does not accept percentages).
 */
function parseBorderWidth(value: string): ValueWithUnit | null {
  const parsed = parseCssLength(value);
  if (parsed?.type === 'percent' || parsed?.type === 'calc') return null;
  return parsed;
}

/**
 * Extract the width component from a compound border shorthand value
 * like `10px solid black` or `solid black 5px`. Returns null if the
 * border style is invisible (none/initial) or no valid width is found.
 */
function extractBorderWidth(value: string): ValueWithUnit | null {
  const parts = value.split(/\s+/);
  const BORDER_STYLES = new Set([
    'none',
    'hidden',
    'dotted',
    'dashed',
    'solid',
    'double',
    'groove',
    'ridge',
    'inset',
    'outset',
    'initial',
  ]);

  let widthStr: string | null = null;
  let styleStr: string | null = null;

  for (const part of parts) {
    if (BORDER_STYLES.has(part)) {
      styleStr = part;
    } else if (/^[\d.]/.test(part)) {
      widthStr = part;
    }
    // color values are ignored
  }

  if (styleStr && INVISIBLE_BORDER_STYLES.has(styleStr)) return null;
  if (widthStr == null) return null;
  return parseBorderWidth(widthStr);
}

// Enum value mappers

function directionValue(value: string): string {
  const map: Record<string, string> = {
    ltr: 'YGDirectionLTR',
    rtl: 'YGDirectionRTL',
    inherit: 'YGDirectionInherit',
  };
  return map[value] ?? value;
}

function flexDirectionValue(value: string): string {
  const map: Record<string, string> = {
    row: 'YGFlexDirectionRow',
    'row-reverse': 'YGFlexDirectionRowReverse',
    column: 'YGFlexDirectionColumn',
    'column-reverse': 'YGFlexDirectionColumnReverse',
  };
  return map[value] ?? value;
}

function justifyValue(value: string): string | undefined {
  const map: Record<string, string> = {
    center: 'YGJustifyCenter',
    'space-around': 'YGJustifySpaceAround',
    'space-between': 'YGJustifySpaceBetween',
    'space-evenly': 'YGJustifySpaceEvenly',
    'flex-start': 'YGJustifyFlexStart',
    'flex-end': 'YGJustifyFlexEnd',
    stretch: 'YGJustifyStretch',
    start: 'YGJustifyStart',
    end: 'YGJustifyEnd',
    auto: 'YGJustifyAuto',
  };
  return map[value];
}

function alignValue(value: string): string | undefined {
  const map: Record<string, string> = {
    auto: 'YGAlignAuto',
    center: 'YGAlignCenter',
    stretch: 'YGAlignStretch',
    'flex-start': 'YGAlignFlexStart',
    'flex-end': 'YGAlignFlexEnd',
    'space-between': 'YGAlignSpaceBetween',
    'space-around': 'YGAlignSpaceAround',
    'space-evenly': 'YGAlignSpaceEvenly',
    baseline: 'YGAlignBaseline',
    start: 'YGAlignStart',
    end: 'YGAlignEnd',
  };
  return map[value];
}

function positionValue(value: string): string {
  const map: Record<string, string> = {
    absolute: 'YGPositionTypeAbsolute',
    static: 'YGPositionTypeStatic',
    relative: 'YGPositionTypeRelative',
  };
  return map[value] ?? 'YGPositionTypeRelative';
}

function wrapValue(value: string): string {
  const map: Record<string, string> = {
    wrap: 'YGWrapWrap',
    'wrap-reverse': 'YGWrapWrapReverse',
    nowrap: 'YGWrapNoWrap',
  };
  return map[value] ?? value;
}

function overflowValue(value: string): string {
  const map: Record<string, string> = {
    visible: 'YGOverflowVisible',
    hidden: 'YGOverflowHidden',
    scroll: 'YGOverflowScroll',
    clip: 'YGOverflowClip',
  };
  return map[value] ?? value;
}

function displayValue(value: string): string {
  const map: Record<string, string> = {
    flex: 'YGDisplayFlex',
    none: 'YGDisplayNone',
    contents: 'YGDisplayContents',
    grid: 'YGDisplayGrid',
    'grid-lanes': 'YGDisplayGridLanes',
  };
  return map[value] ?? value;
}

function boxSizingValue(value: string): string {
  const map: Record<string, string> = {
    'border-box': 'YGBoxSizingBorderBox',
    'content-box': 'YGBoxSizingContentBox',
  };
  return map[value] ?? value;
}

function edgeValue(edge: string): string {
  const map: Record<string, string> = {
    left: 'YGEdgeLeft',
    right: 'YGEdgeRight',
    top: 'YGEdgeTop',
    bottom: 'YGEdgeBottom',
    start: 'YGEdgeStart',
    end: 'YGEdgeEnd',
    all: 'YGEdgeAll',
    vertical: 'YGEdgeVertical',
    horizontal: 'YGEdgeHorizontal',
  };
  return map[edge] ?? edge;
}

function gutterValue(gutter: string): string {
  const map: Record<string, string> = {
    row: 'YGGutterRow',
    column: 'YGGutterColumn',
    all: 'YGGutterAll',
  };
  return map[gutter] ?? gutter;
}

function gridAutoFlowValue(value: string): string {
  const map: Record<string, string> = {
    row: 'YGGridAutoFlowRow',
    dense: 'YGGridAutoFlowRowDense',
    'row dense': 'YGGridAutoFlowRowDense',
    column: 'YGGridAutoFlowColumn',
    'column dense': 'YGGridAutoFlowColumnDense',
  };
  return map[value] ?? value;
}

// The rows of a valid template, as its named areas. Each row is a string;
// parseStyleAttribute() may have stripped the declaration's outer quotes.
export function parseGridTemplateAreas(value: string): GridTemplateAreas {
  const rows = value
    .split('"')
    .map(row => row.trim())
    .filter(row => row !== '')
    .map(row => row.split(/\s+/));
  const areas = new Map<string, GridNamedArea>();
  rows.forEach((cells, row) => {
    cells.forEach((name, column) => {
      // A sequence of `.` is a null cell
      if (/^\.+$/.test(name)) {
        return;
      }
      const area = areas.get(name);
      if (area) {
        area.rowEnd = Math.max(area.rowEnd, row + 2);
        area.columnStart = Math.min(area.columnStart, column + 1);
        area.columnEnd = Math.max(area.columnEnd, column + 2);
      } else {
        areas.set(name, {
          name,
          rowStart: row + 1,
          rowEnd: row + 2,
          columnStart: column + 1,
          columnEnd: column + 2,
        });
      }
    });
  });
  return {
    rowCount: rows.length,
    columnCount: rows[0].length,
    areas: [...areas.values()],
  };
}

export function parseGridTrackList(value: string): GridTrackList {
  const list: GridTrackList = {tracks: []};
  for (const part of splitTrackList(value)) {
    const repeat = part.match(/^repeat\(([^,]+),(.*)\)$/s);
    if (repeat) {
      const count = repeat[1].trim();
      const repeated = parseGridTrackList(repeat[2]).tracks;
      if (count === 'auto-fill' || count === 'auto-fit') {
        list.autoRepeat = {
          type: count,
          startIndex: list.tracks.length,
          trackCount: repeated.length,
        };
        list.tracks.push(...repeated);
      } else {
        // A whole positive integer: parseInt alone would accept "2x"
        if (!/^[1-9]\d*$/.test(count)) {
          rejectUnparsedTrackText(value, part);
        }
        for (let i = 0; i < Number(count); i++) {
          list.tracks.push(...repeated);
        }
      }
      continue;
    }

    const minmax = part.match(/^minmax\(([^,]+),(.+)\)$/);
    if (!minmax) {
      list.tracks.push(parseGridTrackValue(part));
      continue;
    }
    const min = parseGridTrackValue(minmax[1].trim());
    const max = parseGridTrackValue(minmax[2].trim());
    // A flexible minimum is invalid, and fit-content() is a track size of its
    // own rather than a side of minmax() (css-grid-1 §7.2.1)
    if (
      min.type === 'fr' ||
      min.type === 'fit-content' ||
      max.type === 'fit-content'
    ) {
      throw new Error(
        `"${part}" is not valid CSS, so Chrome ignores the grid track list "${value}" and the generated test would not match the fixture. The minimum of minmax() can be a length, a percentage, auto or max-content, and its maximum also an fr value; neither side can be fit-content().`,
      );
    }
    list.tracks.push({type: 'minmax', min, max});
  }
  return list;
}

// Splits a track list at the spaces outside its functions. Text after an
// unmatched parenthesis is not part of a track.
function splitTrackList(value: string): string[] {
  const parts: string[] = [];
  let depth = 0;
  let part = '';
  for (const c of value.trim()) {
    if (c === '(') {
      depth++;
    }
    if (c === ')') {
      depth--;
      if (depth < 0) {
        rejectUnparsedTrackText(value, c);
      }
    }
    if (/\s/.test(c) && depth === 0) {
      if (part) {
        parts.push(part);
      }
      part = '';
    } else {
      part += c;
    }
  }
  if (depth !== 0) {
    rejectUnparsedTrackText(value, part);
  }
  if (part) {
    parts.push(part);
  }
  return parts;
}

// Chrome drops a declaration it cannot parse, so text that is not a track,
// such as an unmatched parenthesis, must not produce tracks
function rejectUnparsedTrackText(list: string, skipped: string): void {
  if (skipped.trim() !== '') {
    throw new Error(
      `gentest cannot parse "${skipped.trim()}" in the grid track list "${list}". Chrome ignores a track list that is not valid CSS, so the generated test would not match the fixture. Correct the list.`,
    );
  }
}

function parseGridTrackValue(value: string): GridTrackValue {
  if (value.startsWith('calc(')) {
    return parseCalc(value);
  }
  if (value === 'auto') {
    return {type: 'auto'};
  }
  if (value === 'max-content') {
    return {type: 'max-content'};
  }
  const fitContent = value.match(/^fit-content\((.*)\)$/);
  if (fitContent) {
    // The limit is a length, checked as a track of that length is
    const limit = parseGridTrackValue(fitContent[1].trim());
    if (limit.type === 'points') {
      return {type: 'fit-content', value: limit.value};
    }
  }
  // A whole CSS number and its unit: parseFloat alone would accept "20empx"
  const match = value.match(
    /^([+-]?(?:\d+(?:\.\d+)?|\.\d+)(?:[eE][+-]?\d+)?)(px|%|fr)?$/,
  );
  const number = match ? Number(match[1]) : NaN;
  // A track size cannot be negative (css-grid-1 §7.2.1)
  if (match && Number.isFinite(number) && number >= 0) {
    const unit = match[2];
    if (unit === 'px' || (unit === undefined && number === 0)) {
      return {type: 'points', value: number};
    }
    if (unit === '%') {
      return {type: 'percent', value: number};
    }
    if (unit === 'fr') {
      return {type: 'fr', value: number};
    }
  }
  throw new Error(
    `gentest cannot express the grid track size "${value}". It supports auto, px, %, fr, calc(), max-content, fit-content(<px>) and minmax() of those. Write the fixture with one of them, or teach parseGridTrackValue the new form.`,
  );
}

// A placement Yoga can express: auto, a line number, or a span in either
// order. Keywords are case-insensitive and tokens are separated by CSS
// whitespace (css-grid-1 §8.3).
function emitGridLine(
  emitter: Emitter,
  nodeName: string,
  axis: 'row' | 'column',
  side: 'start' | 'end',
  value: string,
): void {
  if (/^auto$/i.test(value)) {
    return;
  }
  const span = value.match(
    /^(?:span[ \t\n\r\f]+([+-]?\d+)|([+-]?\d+)[ \t\n\r\f]+span)$/i,
  );
  const isSpan = span != null;
  const number = span?.[1] ?? span?.[2] ?? value;
  const line = /^[+-]?\d+$/.test(number) ? Number(number) : NaN;
  // CSS rejects line 0 and a span below 1, and the setters take a 32-bit int
  if (
    !Number.isInteger(line) ||
    line === 0 ||
    (isSpan && line < 0) ||
    line < -2147483648 ||
    line > 2147483647
  ) {
    throw new Error(
      `gentest cannot express the grid line "${value}". It supports auto, a nonzero 32-bit line number, and span with a positive count separated by whitespace, as in "2", "-1" or "span 2". Chrome drops a line of 0 or a span below 1, and Yoga has no named lines.`,
    );
  }
  const setter = `setGrid${axis === 'column' ? 'Column' : 'Row'}${
    side === 'start' ? 'Start' : 'End'
  }${isSpan ? 'Span' : ''}` as const;
  emitter[setter](nodeName, line);
}

// A CSS identifier (an ident token in css-syntax-3) without escapes
const CSS_IDENTIFIER =
  /^(?:--|-?[A-Za-z_\u0080-\u{10FFFF}])[\w\-\u0080-\u{10FFFF}]*$/u;

// Yoga places an item in a named area of grid-template-areas, so grid-area
// must be one <custom-ident>: an identifier other than span and the CSS-wide
// keywords (css-values-4 <custom-ident>). expandShorthand() has expanded auto.
function emitGridArea(emitter: Emitter, nodeName: string, value: string): void {
  if (
    !CSS_IDENTIFIER.test(value) ||
    /^(span|initial|inherit|unset|revert|revert-layer|default)$/i.test(value)
  ) {
    throw new Error(
      `gentest cannot express "grid-area: ${value}". Yoga supports grid-area as auto or the name of an area. Write line numbers and spans with grid-row and grid-column instead.`,
    );
  }
  emitter.setGridArea(nodeName, value);
}

export function getFlexDirectionForMeasure(styles: ParsedStyles): string {
  const fd = styles.get('flex-direction');
  return flexDirectionValue(fd ?? 'column');
}
