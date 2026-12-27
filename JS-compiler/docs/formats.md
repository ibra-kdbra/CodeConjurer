# Tokens and syntax tree

The commands `tokens` and `ast` show what the first two steps make of a program. Both know a form
for reading and, with `--json`, one for other programs. The examples on this page belong to the
file `demo.js`:

<!-- source -->
```js
let a = 0x1F;
f(a, 'x\n');
```

Lines and columns start at 1. Columns count characters (Unicode code points); a tab counts as one.
Texts are written like strings of JSON, so control characters, quotes and halves of surrogate pairs
appear as escapes.

## Tokens as text

`jsteps tokens demo.js`:

<!-- tokens -->
```
1:1     keyword    "let"
1:5     name       "a"
1:7     punctuator "="
1:9     number     "0x1F"  = 31
1:13    punctuator ";"
2:1     name       "f"
2:2     punctuator "("
2:3     name       "a"
2:4     punctuator ","
2:6     string     "'x\\n'"  = "x\n"
2:11    punctuator ")"
2:12    punctuator ";"
3:1     end
```

Each line has the position, the kind, and the token exactly as it stands in the source, between
double quotes. For strings, pieces of templates, and for numbers that JavaScript would print in
another way, the value follows behind `=`.

| Kind | Tokens |
|---|---|
| `keyword` | the reserved words of strict mode, `true`, `false`, `null` |
| `name` | all other words, also those with a meaning in some places (`of`, `get`) |
| `number` | numbers in all notations |
| `string` | strings, with their quotes |
| `template` | a template literal without substitutions, or a piece of one: `` `text${ ``, `}text${`, `` }text` `` |
| `punctuator` | operators, brackets and separators |
| `end` | the end of the input |

White space and comments are not shown. If the source contains something that is no token, the list
ends there, and the fault is reported on standard error with exit status 3.

## Tokens as JSON

`jsteps tokens --json demo.js` prints an array with one object per token:

<!-- tokens --json -->
```json
[
{"kind":"keyword","text":"let","value":null,"line":1,"column":1},
{"kind":"name","text":"a","value":null,"line":1,"column":5},
{"kind":"punctuator","text":"=","value":null,"line":1,"column":7},
{"kind":"number","text":"0x1F","value":31,"line":1,"column":9},
{"kind":"punctuator","text":";","value":null,"line":1,"column":13},
{"kind":"name","text":"f","value":null,"line":2,"column":1},
{"kind":"punctuator","text":"(","value":null,"line":2,"column":2},
{"kind":"name","text":"a","value":null,"line":2,"column":3},
{"kind":"punctuator","text":",","value":null,"line":2,"column":4},
{"kind":"string","text":"'x\\n'","value":"x\n","line":2,"column":6},
{"kind":"punctuator","text":")","value":null,"line":2,"column":11},
{"kind":"punctuator","text":";","value":null,"line":2,"column":12},
{"kind":"end","text":"","value":null,"line":3,"column":1}
]
```

`value` is a number, a string (for `string` and `template`) or `null`. A number that is too large
for a double is written as `1e999`, which JSON readers take as infinity.

## Syntax tree as text

`jsteps ast demo.js`:

<!-- ast -->
```
Program  @1:1
  Declaration let  @1:1
    target: Name "a"  @1:5
    value: Number 31  @1:9
  ExpressionStatement  @2:1
    Access  @2:1
      base: Name "f"  @2:1
      Call  @2:1
        argument: Name "a"  @2:3
        argument: String "x\n"  @2:6
```

Each line is a node: the role that it plays for its parent (before the colon, if the kind alone does
not say it), its kind, its data, and the position of its first character behind `@`. The children
follow below, indented by two more spaces.

| Kind | Data | Children, with their roles |
|---|---|---|
| `Program` | | statements |
| `Declaration` | `var`, `let` or `const` | `target` and `value` for each variable |
| `FunctionDeclaration`, `Function`, `Arrow` | name | `parameter` (with `default` below it), `rest parameter`, then the statements, or `result` for an arrow function without braces |
| `ExpressionStatement` | `directive` for `'use strict'` | the expression |
| `Block` | | statements |
| `If` | | `condition`, `then`, `else`; every `else if` adds one more pair to the same node |
| `While`, `DoWhile` | | `condition`, `body` |
| `For` | | `first`, `condition`, `update`, `body` |
| `ForOf`, `ForIn` | | `variable`, `of` or `in`, `body` |
| `Switch` | | `value`, then `Case` (with `test`) and `Default`, with their statements below |
| `Break`, `Continue` | label | |
| `Labelled` | label | `body` |
| `Return`, `Throw` | | `value` |
| `Try` | | `block`, `caught`, `catch`, `finally` |
| `Empty`, `Debugger` | | |
| `Number`, `String`, `Boolean` | value | |
| `Null`, `This` | | |
| `Name` | name | |
| `Template` | | `Text` pieces and expressions in turn |
| `Array` | | elements, `Hole` for a missing one, `Spread` |
| `Object` | | `Property`, `Method` (each with its name, or with `key` below it if it is computed) and `Spread` |
| `Unary` | operator | the operand |
| `Update` | `++` or `--`, with `before` or `after` | the target |
| `Binary`, `Logical` | | `first`, then every further operand with its operator as the role |
| `Conditional` | | `condition`, `yes`, `no` |
| `Assignment` | operator | `target`, `value` |
| `Access` | | `base`, then the steps in turn: `Property` (with its name), `Index` (with `key`), `Call` (with `argument`); a step after `?.` says `optional` |
| `New` | | `constructor`, `argument` |
| `Sequence` | | the expressions between the commas |
| `Spread` | | the expression behind `...` |
| `ArrayPattern`, `ObjectPattern` | | the targets, as in arrays and objects |

Operators of the same level next to each other share one node: `a + b - c` is one `Binary` with
three operands, and `a.b(c).d` is one `Access` with three steps. So long sums and long chains of
calls do not nest.

## Syntax tree as JSON

`jsteps ast --json demo.js` prints one line in the shape of the public
[ESTree](https://github.com/estree/estree) description, which many tools for JavaScript read:

<!-- ast --json -->
```json
{"type":"Program","loc":{"start":{"line":1,"column":0},"end":{"line":3,"column":0}},"body":[{"type":"VariableDeclaration","loc":{"start":{"line":1,"column":0},"end":{"line":1,"column":13}},"kind":"let","declarations":[{"type":"VariableDeclarator","loc":{"start":{"line":1,"column":4},"end":{"line":1,"column":12}},"id":{"type":"Identifier","loc":{"start":{"line":1,"column":4},"end":{"line":1,"column":5}},"name":"a"},"init":{"type":"Literal","loc":{"start":{"line":1,"column":8},"end":{"line":1,"column":12}},"value":31}}]},{"type":"ExpressionStatement","loc":{"start":{"line":2,"column":0},"end":{"line":2,"column":12}},"expression":{"type":"CallExpression","loc":{"start":{"line":2,"column":0},"end":{"line":2,"column":11}},"callee":{"type":"Identifier","loc":{"start":{"line":2,"column":0},"end":{"line":2,"column":1}},"name":"f"},"arguments":[{"type":"Identifier","loc":{"start":{"line":2,"column":2},"end":{"line":2,"column":3}},"name":"a"},{"type":"Literal","loc":{"start":{"line":2,"column":5},"end":{"line":2,"column":10}},"value":"x\n"}],"optional":false}}],"sourceType":"script"}
```

- `loc` is there for every node. As usual for this format, its columns start at 0. They count
  characters; tools that count UTF-16 units give larger numbers behind an emoji.
- Operators have a node each, as the description says: `a + b - c` is a `BinaryExpression` inside of
  another one.
- `start`, `end` and `raw` are not part of the description and are left out.
- A number that is too large for a double is written as `1e999`.
