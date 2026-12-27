// Values that only one kind of reference keeps alive. The tests run this with a
// collection at every possible moment; `churn` makes new objects take the place
// of those that were released by mistake.
function churn() {
  const made = [];
  for (let i = 0; i < 20; i++) made.push({ i, text: 'churn' + i }, [i], () => i);
  return made.length;
}
const big = n => ({ n, text: 'value ' + n });

// `this` of an arrow function, scopes, bound functions.
function Holder(n) { this.kept = big(n); return () => this.kept.text; }
const viaThis = new Holder(1);
const viaScope = (() => { const kept = big(2); return () => () => kept.text; })()();
const viaBound = function (a, b) { return this.text + a.text + b; }.bind(big(3), big(4), 'x' + 5);
churn();
console.log(viaThis(), viaScope(), viaBound());

// Objects while their constructor runs, arguments, rest parameters, defaults.
function Part(a, b = big(6)) { churn(); this.a = a; churn(); this.b = b; churn(); }
const part = new Part(big(5));
console.log(part.a.text, part.b.text);
function all(...list) { churn(); return list.map(x => { churn(); return x.text; }).join() + arguments[0].text; }
console.log(all(big(7), big(8)));

// Lists and texts that only a loop knows.
for (const { text } of [big(9), big(10)].map(x => x)) { churn(); console.log(text); }
for (const c of 'a' + 'b' + churn()) { churn(); console.log(c); }
for (const key in { first: 1, ['sec' + 'ond']: 2 }) { churn(); console.log(key); }

// Exceptions on their way.
try {
  try { throw big(11); } finally { churn(); }
} catch (e) { churn(); console.log(e.text); }
const early = () => { try { return big(12); } finally { churn(); } };
console.log(early().text);
const cause = new Error('outer' + 1, { cause: big(13) });
churn();
console.log(cause.message, cause.cause.text);

// Built-in functions with callbacks and conversions.
const byText = [3, 1, 2].map(big).sort((a, b) => { churn(); return a.n - b.n; });
console.log(byText.map(x => x.text).join());
console.log([1, 2, 3].reduce((sum, n) => { churn(); return { n: sum.n + n }; }, big(0)).n);
console.log('a-b-c'.split('-').map(x => x + churn()).join('+'), 'xyx'.replace('y', y => { churn(); return y + y; }));
const words = { toString() { churn(); return 'text' + 14; }, valueOf() { churn(); return big(15); } };
console.log(`${words}` + words, [words, words].join());
console.log(JSON.stringify({ a: { toJSON: () => { churn(); return big(16); } }, b: [big(17)] }));
console.log(JSON.parse('{"a":[{"b":"c' + 'd"},[1,{"e":null}]]}').a[0].b);
console.log(Array.from({ length: 3 }, (_, i) => { churn(); return big(i).text; }).join());

// Elements far apart, properties of functions, prototypes, texts in pieces.
const sparse = [];
sparse[3000000000] = big(18);
churn();
console.log(sparse[3000000000].text, sparse.length);
const f = () => 0;
f.extra = big(19);
const child = Object.create(Object.create(big(20)));
let pieces = 'p';
for (let i = 0; i < 50; i++) { pieces += i; churn(); }
churn();
console.log(f.extra.text, child.text, pieces.length, pieces.slice(-4));

// Two objects that only know each other, and one that knows itself.
let left = {}, right = { left };
left.right = right;
left.self = left;
right = null;
churn();
console.log(left.right.left.self === left);

// Parts of patterns and values in the middle of an expression.
const { a: { text: inner }, ...others } = { a: big(21), b: big(22), c: big(23) };
churn();
console.log(inner, Object.values(others).map(x => x.text).join());
console.log(big(24).text + (churn(), big(25).text) + [big(26), churn()][0].text);
let list = [big(27)];
console.log(((x, y) => { list = null; churn(); return x.text + y; })(list[0], churn()));

// Keys that only the object knows, names of functions, and keys that a loop has
// still in front of it. New texts take the place of those that were released.
const keyed = { ['key' + 1]: big(28), ['key' + 2]: big(29) };
const maker = { ['made' + 1]: function () {}, ['made' + 2]: () => 0 };
const builtIn = Object['from' + 'Entries'];
delete Object['from' + 'Entries'];
const tied = maker['made' + 1].bind(null);
const names = [maker['made' + 1], maker['made' + 2], tied, builtIn];
delete maker['made' + 1];
delete maker['made' + 2];
const crowd = () => { const all = {}; for (let i = 0; i < 40; i++) all['crowd' + i] = i; return churn(); };
const boxed = new String('boxed' + 1);
crowd();
console.log(keyed['key' + 1].text, keyed['ke' + 'y2'].text, Object.keys(keyed).join(), names.map(f => f.name).join(), boxed + '!');
for (const key in keyed) {
  delete keyed['key' + 2];
  crowd();
  for (let i = 0; i < 40; i++) keyed['new' + i] = i;
  console.log(key);
}
Object['from' + 'Entries'] = builtIn;
