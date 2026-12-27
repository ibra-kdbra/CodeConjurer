// Names, scopes and closures.
let total = 0;
function add(n) { total += n; return total; }
console.log(add(1), add(2), total);
console.log(typeof later, later2());
var later = 5;
function later2() { return 'called before its declaration'; }

const makers = [];
for (let i = 0; i < 3; i++) { makers.push(() => i); }
for (var j = 0; j < 3; j++) { makers.push(() => j); }
console.log(makers.map(f => f()));

// The update of a loop works on the variable of the next round.
const steps = [];
for (let i = 0, bump = () => i++; i < 6; i++) { steps.push(() => i); bump(); }
console.log(steps.length, steps.map(f => f()).join());

{
  let a = 'inner';
  { let a = 'innermost'; console.log(a); }
  console.log(a);
}
function shadow(a, b) {
  { let a = b; b = a + 1; { const b = a * 2; console.log(a, b); } }
  return [a, b];
}
console.log(shadow(1, 5));

function tdz() {
  try { console.log(x); } catch (e) { console.log(e.name + ': ' + e.message); }
  let x = 1;
  try { y(); } catch (e) { console.log(e.name + ': ' + e.message); }
  const z = 2;
  function y() { return z; }
  console.log(x, y());
}
tdz();
try { let q = q + 1; } catch (e) { console.log(e.message); }
try { missing = 1; } catch (e) { console.log(e.name + ': ' + e.message); }
try { missing; } catch (e) { console.log(e.name + ': ' + e.message); }
console.log(typeof missing);
const fixed = { a: 1 };
try { fixed = 2; } catch (e) { console.log(e.name + ': ' + e.message); }
fixed.a = 2;
console.log(fixed.a);
try { undefined = 1; } catch (e) { console.log(e.name + ': ' + e.message); }

// Evaluation order: the left value is read first.
let x = 1;
console.log(x + (x = 5) + x, x);
let k = 0;
const list = [10, 20, 30];
list[k++] = k + 100;
list[k] += (k = 2);
console.log(list, k);
console.log(k + k++ + ++k + k--, k);
function swap(a, b) { [a, b] = [b, a]; return a + '/' + b; }
console.log(swap('l', 'r'));
function pass(a, b) { return a + '-' + b; }
function crossed(a, b) { return pass(b, a); }
console.log(crossed(1, 2));

const counter = (function () {
  let count = 0;
  return { up: () => ++count, down() { return --count; }, get: function () { return count; } };
})();
counter.up(); counter.up(); counter.down();
console.log(counter.get());

const fact = function self(n) { return n < 2 ? 1 : n * self(n - 1); };
console.log(fact(10), typeof self, fact.name);
const named = function own() { try { own = 1; } catch (e) { return e.name + ': ' + e.message; } };
console.log(named());

function defaults(a, b = a + 1, c = () => a + b) { a = 10; return [a, b, c()]; }
console.log(defaults(1), defaults(1, 5), defaults(undefined, undefined));
function body(a, read = () => a) { var a; const before = a; a = 7; return [before, a, read()]; }
console.log(body(3));
function rest(first, ...others) { return first + ':' + others.length + ':' + others; }
console.log(rest(1), rest(1, 2, 3), rest.length, defaults.length);
try { (function (a = b, b = 1) {})(); } catch (e) { console.log(e.name + ': ' + e.message); }
function counted() { arguments[0] = 'changed'; return arguments.length + typeof arguments; }
console.log(counted(1, 2), (() => typeof counted)());
function nested() { const inner = () => arguments[1] + this.v; return inner(9, 9); }
console.log(nested.call({ v: 3 }, 1, 2));

// The names of a caught pattern get their values one after the other, and what
// is written in the pattern does not see the block behind it.
try { try { throw {}; } catch ({ a = a }) { console.log(a); } } catch (e) { console.log(e.name + ': ' + e.message); }
try { try { throw [1]; } catch ([a, b = c, c = 1]) { console.log(b); } } catch (e) { console.log(e.name + ': ' + e.message); }
{
  let seen = 'outside';
  function which() { return 'outside'; }
  try { throw {}; } catch ({ read = () => seen, found = which() }) {
    let seen = 'inside';
    function which() { return 'inside'; }
    console.log(read(), found, seen, which());
  }
  try { throw { p: 1 }; } catch ({ p, q = p + 1 }) { var kept = () => p++ + q; { let p = 9; } }
  console.log(kept(), kept());
}

switch (3) {
  case 1: let s = 1; break;
  case 3: s = 4; console.log('not reached');
}
