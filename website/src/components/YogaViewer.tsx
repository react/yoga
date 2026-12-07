/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 */

import {useMemo} from 'react';
import Yoga, {
  Direction,
  Display,
  Errata,
  Overflow,
  Config as YogaConfig,
  Node as YogaNode,
} from 'yoga-layout';
import {FlexStyle, applyStyle} from './FlexStyle';
import LayoutBox from './LayoutBox';

import type {LayoutMetrics} from './LayoutBox';

export type ErrataName = keyof typeof Errata;

export type LayoutConfig = Readonly<{
  useWebDefaults?: boolean;
  // The errata to set in place of a new config's defaults, by name: one, or
  // several to combine. 'None' clears them all.
  errata?: ErrataName | readonly ErrataName[];
}>;

export type Props = Readonly<{
  rootNode: StyleNode;
  width?: number;
  height?: number;
  className?: string;
  config?: LayoutConfig | null;
}>;

export type StyleNode = {
  style?: FlexStyle;
  children?: StyleNode[];
};

export default function YogaViewer({
  rootNode,
  width,
  height,
  className,
  config,
}: Props) {
  const yogaConfig = yogaConfigFromLayoutConfig(config);
  const layout = useMemo(
    () => layoutStyleTree(rootNode, width, height, yogaConfig),
    [rootNode, width, height, yogaConfig],
  );
  return <LayoutBox metrics={layout} depth={0} className={className} />;
}

// This is not efficient and not a good real-world-example for the best way to use Yoga, but sufficient for a playground
function layoutStyleTree(
  node: StyleNode,
  rootWidth: number | undefined,
  rootHeight: number | undefined,
  config: YogaConfig,
): LayoutMetrics {
  const root = yogaNodeFromStyleNode(node, config);
  root.calculateLayout(rootWidth, rootHeight, Direction.LTR);

  const layoutMetrics = metricsFromYogaNode(root);
  layoutMetrics.overflow = node.style?.overflow;

  return layoutMetrics;
}

function yogaNodeFromStyleNode(
  styleNode: StyleNode,
  config: YogaConfig,
): YogaNode {
  const node = Yoga.Node.create(config);
  applyStyle(node, styleNode.style);

  for (const child of styleNode.children ?? []) {
    node.insertChild(
      yogaNodeFromStyleNode(child, config),
      node.getChildCount(),
    );
  }

  return node;
}

// Yoga configs are not freed automatically, so keep one for each distinct
// playground config instead of making one for each layout
const yogaConfigs = new Map<string, YogaConfig>();

function yogaConfigFromLayoutConfig(
  layoutConfig: LayoutConfig | null | undefined,
): YogaConfig {
  const {useWebDefaults = false, errata} = layoutConfig ?? {};
  const errataNames =
    errata == null ? null : typeof errata === 'string' ? [errata] : errata;
  const key = JSON.stringify([useWebDefaults, errataNames]);

  let config = yogaConfigs.get(key);
  if (config == null) {
    config = Yoga.Config.create();
    config.setUseWebDefaults(useWebDefaults);
    if (errataNames != null) {
      config.setErrata(
        errataNames.reduce(
          (bits: number, name) => bits | errataFromName(name),
          Errata.None,
        ),
      );
    }
    yogaConfigs.set(key, config);
  }
  return config;
}

function errataFromName(name: ErrataName): Errata {
  // Check the type because a numeric enum also maps its values to names, and
  // an object has inherited properties
  const errata: unknown = Object.hasOwn(Errata, name) ? Errata[name] : null;
  if (typeof errata !== 'number') {
    throw new Error(
      `"${name}" is not one of Yoga's errata, so the playground cannot set it. Use one of: ${Object.keys(
        Errata,
      )
        .filter(key => Number.isNaN(Number(key)))
        .join(', ')}.`,
    );
  }
  return errata;
}

function metricsFromYogaNode(node: YogaNode): LayoutMetrics {
  const children: LayoutMetrics[] = [];
  for (let i = 0; i < node.getChildCount(); i++) {
    children.push(metricsFromYogaNode(node.getChild(i)));
  }

  // Offset is relative to parent padding box, so we need to subtract the extra
  // border we show as part of the box.
  const parentBorderThickness = 1;

  return {
    top: node.getComputedTop() - parentBorderThickness,
    left: node.getComputedLeft() - parentBorderThickness,
    width: node.getComputedWidth(),
    height: node.getComputedHeight(),
    overflow: (() => {
      switch (node.getOverflow()) {
        case Overflow.Hidden:
          return 'hidden';
        case Overflow.Scroll:
          return 'scroll';
        case Overflow.Visible:
          return 'visible';
        case Overflow.Clip:
          return 'clip';
      }
    })(),
    display: (() => {
      switch (node.getDisplay()) {
        case Display.Flex:
          return 'flex';
        case Display.None:
          return 'none';
        case Display.Contents:
          return 'contents';
      }
    })(),
    children,
  };
}
