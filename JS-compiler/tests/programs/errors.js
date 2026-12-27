// The text and the place of errors, and what is still possible afterwards.
function a() { return b(); }
function b() { throw new RangeError('deep'); }
for (const make of [
  () => a(), () => null.x, () => undefined.x.y, () => (void 0)['k'], () => { const o = {}; o.f(); },
  () => { const o = { a: {} }; o.a.b.c(); }, () => 1(), () => 'text'(), () => new 5, () => ({}).x.y,
  () => [].reduce((x, y) => x), () => 'x'.repeat(-1), () => (1).toFixed(101), () => (1).toString(1),
  () => new Array(-1), () => { [].length = -1; }, () => 1 in 2, () => ({}) instanceof 5, () => ({}) instanceof (() => 1),
  () => { Object.freeze([1]).push(2); }, () => { Object.freeze({ a: 1 }).a = 2; }, () => { Object.freeze({}).b = 2; },
  () => { delete Object.freeze({ a: 1 }).a; }, () => { 'abc'.length = 1; }, () => { 'abc'[0] = 'x'; }, () => { (5).x = 1; },
  () => { throw new TypeError(); }, () => { throw Error('without new'); }, () => ({ toString: 1, valueOf: 1 }) + '',
  () => { const e = new Error('own'); e.name = 'Mine'; throw e; }, () => JSON.parse('{"a":}'), () => JSON.parse(''),
  () => { const c = {}; c.c = c; JSON.stringify(c); }, () => [...undefined],
]) {
  try { console.log('no error', make()); } catch (e) {
    console.log(e instanceof Error, e.name, e instanceof TypeError, e.constructor.name);
  }
}
const cause = new Error('outer', { cause: 'inner' });
console.log(cause.message, cause.cause, 'cause' in new Error('x'), Object.keys(cause), String(cause));
console.log(new Error('shown').toString(), Object.prototype.toString.call(new Error('x')));
const thrown = [];
for (const v of [1, 'text', null, undefined, { a: 1 }]) { try { throw v; } catch (e) { thrown.push(e === v); } }
console.log(thrown);
let depth = 0;
function endless() { depth++; endless(); }
for (let i = 0; i < 3; i++) { try { endless(); } catch (e) { console.log(e.name, e.message, depth > 1000); } depth = 0; }
const viaSort = () => [1, 2].sort(viaSort);
const viaMap = () => [1].map(viaMap);
const viaText = { toString() { return '' + viaText; } };
const viaJson = { toJSON() { return JSON.stringify(viaJson); } };
for (const f of [viaSort, viaMap, () => '' + viaText, () => JSON.stringify(viaJson)]) {
  try { f(); } catch (e) { console.log(e instanceof RangeError); }
}
function level(n) { try { return n === 0 ? 0 : 1 + level(n - 1); } finally { depth++; } }
console.log(level(100), depth);
