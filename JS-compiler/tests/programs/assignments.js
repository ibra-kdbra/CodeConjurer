// Patterns, compound assignment, updates.
const log = [];
const t = (name, value) => { log.push(name); return value; };
const box = { a: 1, list: [1, 2, 3], n: null };
t('base', box)[t('key', 'a')] += t('value', 5);
console.log(log.join(), box.a);
const key = { toString() { return 'a'; } };
box[key]++;
box[key] = box[key] * 2;
box[key] ??= 5;
console.log(box.a);
let a = 5;
a -= 2; a *= 3; a **= 2; a %= 50; a <<= 3; a >>= 1; a >>>= 1; a &= 0xff; a |= 0x100; a ^= 1; a /= 2;
console.log(a);
let u; u ||= 'set'; u &&= u + '!'; u ??= 'not';
console.log(u, box.n ??= 7, box.n &&= 0, box.n ||= 'x');
let s = '1'; s++; console.log(s, typeof s);
let w = '7'; const old = w++; console.log(old, typeof old, w);
let m = 1; m = m++ + ++m; console.log(m);
let p = 5; p = p++; console.log(p);
let q = '5'; console.log(q-- - --q, q);
const arr = [1, , 3, undefined];
const [x = 'dx', y = 'dy', ...others] = arr;
console.log(x, y, others, others.length);
const { list: [first, , third], missing = first + third, ...rest } = box;
console.log(first, third, missing, Object.keys(rest));
let left = 1, right = 2, swapped;
swapped = [left, right] = [right, left];
console.log(left, right, swapped);
({ a: left, ['b' + 'c']: right = 'default', 0: s } = { a: 'A', 0: 'zero' });
console.log(left, right, s);
[box.a, box['b'], ...box.rest] = 'héllo';
console.log(box.a, box.b, box.rest);
const { length } = 'four'; console.log(length);
const [[n1, [n2]] = [1, [2]]] = []; console.log(n1, n2);
let self = [1, 2]; [self, self[0]] = [[9], 5].concat(self); console.log(self);
let z = { z: { z: 3 } }; ({ z } = z); ({ z } = z); console.log(z);
for (const bad of [null, undefined]) {
  try { const { a } = bad; } catch (e) { console.log(e.name); }
  try { const [b] = bad; } catch (e) { console.log(e.name); }
}
try { const [b] = {}; } catch (e) { console.log(e.name); }
const { a: { b: deep } = { b: 'fallback' } } = {}; console.log(deep);
var again = 1; var again; console.log(again); var again = 2; console.log(again);
if (true) { var hoisted = 'then'; } else { var hoisted = 'else'; } console.log(hoisted);
let c1, c2; c1 = c2 = 3; console.log(c1, c2);
let v = 1; v += (v = 10, 5); console.log(v);
let g = [1, 2, 3], i = 0; g[i++] += g[i++]; console.log(g, i);
const obj = { get: 1, set: 2, async: 3, of: 4, static: 5, if: 6, 'a b': 7, 1.5: 8, [`t${1}`]: 9, null: 10 };
console.log(obj.get + obj.set + obj.async + obj.of + obj.static + obj.if, obj['a b'], obj[1.5], obj.t1, obj.null);
let chain = null;
console.log(chain?.a.b.c(), chain?.[t('no')], chain?.(1), log.includes('no'));
chain = { f() { return this.v; }, v: 4, g: undefined };
console.log(chain.f?.(), chain?.f(), (chain.f)(), chain.g?.(), chain['f'](), (chain?.f)());
console.log(delete chain.v, chain.v, delete chain?.f, 'f' in chain, delete chain.none);
