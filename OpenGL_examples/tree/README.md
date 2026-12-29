# tree

A tree in the wind. Each press of `R` grows another one.

![tree](../doc/tree.png)

## How it works

`growth.h` applies three rules again and again:

1. A branch grows in four pieces. Each piece bends a little to a random side, and thin branches turn upwards to the
   light.
2. At its end it divides into two or three branches, which are shorter, thinner, and arranged around the old
   direction.
3. After the fifth fork the branches carry leaves. After the seventh fork the growth ends.

**How thick are the branches?** The cross sections of all children together are as large as the cross section of the
parent. Leonardo da Vinci noticed this rule on real trees. If the end of a branch divides into two, each child has
0.71 times its radius.

All decisions come from one row of random numbers. Its start, the **seed**, is shown in the lower line; with `--seed
N` the same tree can be grown again.

**The leaves** are copies of one small rhombus. Each has its own place, direction, size, and its own moment in the
swing of the wind, so they never move in step.

**The shadow** is the tree itself, drawn a second time with a matrix that presses everything flat onto the ground
along the direction of the light.

## Worth trying

Press `R` several times, then start with `--seed` and the number of the tree you like.

## Start

In the main folder:

```
./build tree
tree/build/tree
tree/build/tree --seed 7
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
tree/build/tree --render doc/tree.png --size 480x270
```

## Keys

```
Tree
  R         new tree

Camera
  W S A D               forward, back, left, right
  PageUp PageDown       up, down
  I K J L               look up, down, left, right
  Up Down Left Right    look up, down, left, right
  Shift                 five times the speed
  Home                  start view
  left button           drag to turn the view
  wheel                 forward, back

All examples
  Space     stop / go on
  F1        this list
  F2        always show the mode
  F3        pictures per second
  F5        load the shaders again (with --shaders)
  F12       save the picture
  Escape    end
```

## Limits

The flat shadow only works on a plane; it does not fall on the tree itself. The branches do not move in the wind.

## Literature

- [H. Honda: Description of the form of trees by the parameters of the tree-like body, 1971](https://doi.org/10.1016/0022-5193(71)90191-3): trees from a few angles and lengths
- [P. Prusinkiewicz, A. Lindenmayer: The Algorithmic Beauty of Plants](http://algorithmicbotany.org/papers/abop/abop.pdf): the book about growing plants by rules
- [C. Eloy: Leonardo's Rule, Self-Similarity, and Wind-Induced Stresses in Trees, 2011](https://doi.org/10.1103/PhysRevLett.107.258101): why the rule about the cross sections holds
