---
sidebar_position: 2
---

import Tabs from '@theme/Tabs';
import TabItem from '@theme/TabItem';
import Playground from '@site/src/components/Playground';

# Containing block

Often times certain properties depend on a node beyond the
one it is applied to. An example of this is percentage lengths like `width: 50%` which
will set the width of a node to 50% of some other length. That other length is determined
by the size of the _containing block_. A containing block is not a Yoga-specific
concept and exists in the [web](https://developer.mozilla.org/en-US/docs/Web/CSS/Containing_block),
but since Yoga only implements a subset of web browser capabilities the behavior of
containing blocks is much more streamlined and it is helpful to frame it differently.

### Identifying the containing block of a node

- If the [position type](/docs/styling/position) of a node is static or relative then the containing block
  is always the _content box_ of the parent. This is because in Yoga every node is a
  flex container and therefore establishes a formatting context which would form a
  containing block on the web. The content box is formed by the node without margin, padding, or borders.
- If the [position type](/docs/styling/position) of a node is absolute then the containing block will be
  the _padding box_ (the content box plus padding) of any of:
  - The nearest non-static ancestor.
  - The nearest ancestor which is configured to always form a containing block. This
    is helpful for supporting things outside of Yoga which would form a containing block
    on the web, such as [filters](https://developer.mozilla.org/en-US/docs/Web/CSS/filter)
    or [transforms](https://developer.mozilla.org/en-US/docs/Web/CSS/transform). This
    is done by calling the corresponding API for the language you are working in.
    <Tabs groupId="language">
    <TabItem value="cpp" label="C/C++">
    ```cpp
    YGNodeSetAlwaysFormsContainingBlock(node, true /*alwaysFormsContainingBlock*/);
    ```
    </TabItem>
    <TabItem value="java" label="Java">
    ```java
    node.setAlwaysFormsContainingBlock(true /*alwaysFormsContainingBlock*/);
    ```
    </TabItem>
    <TabItem value="js" label="JavaScript">
    ```typescript
    node.setAlwaysFormsContainingBlock(true /*alwaysFormsContainingBlock*/);
    ```
    </TabItem>
    </Tabs>
  - The root if none of the above apply. Note that this is different from the web
    which has the notion of the _initial containing block_ that depends on the size
    of the viewport.
- If the node in question is the root then there is no containing block, but it will
  use the `availableWidth` and `availableHeight` that is passed in to the call to
  [`CalculateLayout`](/docs/getting-started/laying-out-a-tree).

### What the containing block affects

- Any percentage-based lengths will depend on the size of the containing block.
  Specifically the [height](/docs/styling/width-height), top, and bottom properties will use the height of the
  containing block. The [width](/docs/styling/width-height), left, right, [margin](/docs/styling/margin-padding-border),
  and [padding](/docs/styling/margin-padding-border) will use the width of the containing block.
- Any insets (left, right, top, bottom, etc.) applied to absolute nodes will be
  relative to the corresponding edge of the containing block.

### Percentages in a container sized by its content

A percentage needs the containing block's size, and a container that is sized by
its content gets its size from its children. CSS breaks the circle with rules
for each property, and a web browser follows them. Yoga resolves the percentage
against a size it has at hand, so its result can differ from a browser's in the
four cases below. Each example is a container with no width or height of its
own, inside a 200-wide column with `align-items: flex-start`, so the container
is as wide as its content.

| Percentage                                                                                                           | A web browser                                                                                                                                                                                                                                                                                                                                                                                                                                  | Yoga                                                                                                                                                                                                                                                                      |
| -------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| A margin, padding or minimum width on a box inside the container, such as `margin-left: 10%` on a 50-wide child      | Counts it as zero to size the container, then resolves it against the container's width ([CSS Box Sizing §5.2.1](https://www.w3.org/TR/css-sizing-3/#min-percentage-contribution)). The container is 50 wide and the margin is 5, so the child overflows.                                                                                                                                                                                      | Resolves it against the width available to the container. The margin is 20 and the container is 70 wide.                                                                                                                                                                  |
| A gap, such as `column-gap: 10%` between two 50-wide children of a row                                               | Counts it as zero to size the container. CSS keeps it zero in a flex container ([CSS Gaps §2.3](https://www.w3.org/TR/css-gaps-1/#gap-percent)); Chrome then resolves it against the container's width, so the row is 100 wide and the gap is 10, and the second child overflows.                                                                                                                                                              | Resolves it against the width available to size the container, and against the container's width to place the children. The gap is 20 while the children are collected into a line 120 wide, then 12 when they are placed in that 120, which leaves the row 112 wide.     |
| A width, such as `width: 50%` beside an 80-wide sibling                                                              | Sizes the container without it, then resolves it against the container's width ([CSS Box Sizing §5.2.1](https://www.w3.org/TR/css-sizing-3/#cyclic-percentage-contribution)). The container is 80 wide and the child is 40.                                                                                                                                                                                                                    | Sizes the container without it, and then leaves the width not set where the container was sized within a limited space: the child is 0 wide. Where the container was sized with no limit, as the content of a horizontal scroll view is, the child is 40 wide.            |
| A height in a container of automatic height, such as `height: 50%` on a child with 40 of content, in a 300-high root | Sizes the container without it: the container is 40 high. Here the container is an item of a column with a definite height, so its height is definite once it is laid out ([CSS Flexbox §9.8](https://www.w3.org/TR/css-flexbox-1/#definite-sizes)) and the child is 20 high. Where the container's height stays indefinite, the percentage behaves as `auto` ([CSS 2.1 §10.5](https://www.w3.org/TR/CSS21/visudet.html#the-height-property)). | Resolves it against the height available to the container. The container is 150 high and the child is 75. Clearing the `PercentHeightAgainstIndefiniteOwner` erratum gives the browser's result; see [Percentage heights](/docs/styling/width-height#percentage-heights). |

The percentage-height example changes when `PercentHeightAgainstIndefiniteOwner`
is cleared. The width examples above use a nested container. For a root without
a definite width, clear `ContentSizedPercentWidthUnresolved` to resolve its
children's percentage widths, minimum and maximum widths, margins, paddings
and horizontal insets against the root's measured width.

<Playground code={`<Layout config={{useWebDefaults: false}}>
  <Node
    style={{
      width: 200,
      height: 200,
      padding: 10
    }}>
    <Node
      style={{
        height: 100,
        width: 100,
        position: 'static'
      }}>
      <Node
        style={{
          height: 25,
          width: '50%',
          bottom: 10,
          position: 'absolute'
        }}
      />
    </Node>
  </Node>
</Layout>`} />
