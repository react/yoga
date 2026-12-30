/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

import {setFlagsFromString} from 'node:v8';
import {runInNewContext} from 'node:vm';
import Yoga from 'yoga-layout';

setFlagsFromString('--expose-gc');
const collectGarbage: () => void = runInNewContext('gc');

// Finalizers run in their own task after a collection
async function runFinalizers(): Promise<void> {
  for (let i = 0; i < 5; i++) {
    collectGarbage();
    await new Promise(resolve => setTimeout(resolve, 0));
  }
}

function createConfig(pointScaleFactor: number) {
  const config = Yoga.Config.create();
  config.setPointScaleFactor(pointScaleFactor);
  return config;
}

test('config_outlives_its_last_reference_while_a_node_uses_it', async () => {
  const nodes = [
    Yoga.Node.create(createConfig(2)),
    Yoga.Node.createWithConfig(createConfig(2)),
  ];

  await runFinalizers();
  // These take the memory of the nodes' configs if those were freed
  const otherConfigs = Array.from({length: 100}, () => createConfig(1));

  const widths = nodes.map(node => {
    node.setWidth(10.5);
    node.calculateLayout(undefined, undefined, Yoga.DIRECTION_LTR);
    return node.getComputedWidth();
  });

  expect(widths).toEqual([10.5, 10.5]);
  expect(otherConfigs).toHaveLength(100);
});
