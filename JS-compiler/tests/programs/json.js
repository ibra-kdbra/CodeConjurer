// JSON and what objects offer.
const data = { n: 1.5, s: 'q"\\/\n\u0001é😀\ud800', b: [true, false, null], e: {}, a: [], u: undefined, f() {}, nested: { deep: [{ x: 1 }] }, 1: 'index' };
console.log(JSON.stringify(data));
console.log(JSON.stringify(data, null, 2));
console.log(JSON.stringify([1, [2, []], {}], null, '--'), JSON.stringify([1], null, 20).length, JSON.stringify([1], null, '12345678901234').length, JSON.stringify({ a: 1 }, null, 0));
console.log(JSON.stringify({ a: 1, b: 2, c: { a: 3, d: 4 } }, ['a', 'c']), JSON.stringify({ a: 1, b: 'x' }, (k, v) => typeof v === 'number' ? v + 1 : v), JSON.stringify([1, 2], (k, v) => k === '0' ? undefined : v));
console.log(JSON.stringify({ toJSON() { return 'own'; } }), JSON.stringify({ d: { toJSON(k) { return k; } } }), JSON.stringify(new Number(3)), JSON.stringify(new String('s')), JSON.stringify([new Boolean(false)]));
console.log(JSON.stringify(undefined), JSON.stringify(() => 1), JSON.stringify(null), JSON.stringify(NaN), JSON.stringify('x'), JSON.stringify(-0), JSON.stringify([undefined, () => 1, , -0, 1e21, 1e-7]));
const back = JSON.parse(' { "a" : [ 1 , -2.5e3 , "x\\u0041\\n\\/" , true , null , { } ] , "b" : { "c" : [ ] } , "a2" : 0 } ');
console.log(JSON.stringify(back), back.a[1], back.a[2].length, Object.keys(back));
console.log(JSON.parse('5'), JSON.parse('"s"'), JSON.parse('null'), JSON.parse('[]').length, JSON.parse('{"a":1,"a":2}').a, JSON.parse('{"2":1,"1":2}'), JSON.parse('-0'), JSON.parse('1E2'));
console.log(JSON.parse('{"a":[1,2,{"b":3}]}', (k, v) => typeof v === 'number' ? v * 2 : v), JSON.parse('[1,2,3]', (k, v) => k === '1' ? undefined : v));
for (const bad of ['', '{', '[1,]', '{"a":1,}', "{'a':1}", '01', '1.', '.5', '+1', '"\n"', '"\\x"', '"abc', 'nul', '[1 2]', '{"a" 1}', '{a:1}', '1 1', 'NaN', '[', '"\\u12"', '\u00a01', 'undefined']) {
  try { JSON.parse(bad); console.log('accepted', bad); } catch (e) { if (e.name !== 'SyntaxError') console.log(e.name, bad); }
}
const o = { b: 1, a: 2, 5: 3, 1: 4 };
console.log(Object.keys(o), Object.values(o), Object.entries(o), Object.assign({ z: 0, a: 1 }, o, null, 'xy', [9]));
console.log(Object.fromEntries([['a', 1], ['b', 2]]), Object.is(NaN, NaN), Object.is(0, -0), Object.keys([4, 5]), Object.keys('ab'), Object.entries({}));
const frozen = Object.freeze({ a: 1, inner: { b: 1 } }); frozen.inner.b = 2;
for (const act of [() => { frozen.a = 2; }, () => { frozen.c = 2; }, () => { delete frozen.a; }]) try { act(); } catch (e) { console.log(e.name + ': ' + e.message); }
console.log(frozen, Object.isFrozen(frozen), Object.isFrozen({}), Object.isFrozen(5));
const bare = Object.create(null); bare.x = 1; console.log('toString' in bare, Object.keys(bare), Object.getPrototypeOf(bare));
const child = Object.create({ up: 1, shared: 2 }); child.own = 3; child.shared = 4; const seen = []; for (const k in child) seen.push(k + child[k]); console.log(seen, Object.keys(child), child.hasOwnProperty('up'), Object.hasOwn(child, 'own'));
console.log({}.toString(), Object.prototype.toString.call([]), Object.prototype.toString.call(null), Object.prototype.toString.call(5), ({}).valueOf !== undefined, String([]), String(() => 1).length > 0);
console.log({ 'a-b': 1, 'c d': 2, e: 3, 'if': 4, 7: 5, 'é': 6, '': 7, '1a': 8 }, { "'": "'", '"': '"', '`': "'\"" }, ["'\"`"]);
console.log([[[[1]]], { a: [[{}]] }], [{ a: { b: { c: {} } } }], [[]], [{}], { a: [], b: {} }, [, 1, , , 2, ,], [undefined, , null]);
console.log([function () {}, Math.max, Point], { m() {}, a: () => 1 });
function Point() { this.x = 1; }
console.log(new Point(), Object.create(Point.prototype), new Number(1), new String('s'), new Boolean(true), [new Number(-0)]);
const l = [1]; l.extra = 'e'; l[-1] = 'n'; console.log(l, Object.assign(() => 1, { p: 1 }), Object.assign(function n() {}, { q: [2] }));
const loop = { name: 'l', list: [] }; loop.list.push(loop, { up: loop }); console.log(loop, [loop.list]);
