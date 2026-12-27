// Functions, `this`, constructors, prototypes.
function Point(x, y) { this.x = x; this.y = y; }
Point.prototype.length = function () { return Math.sqrt(this.x * this.x + this.y * this.y); };
Point.prototype.toString = function () { return `(${this.x}, ${this.y})`; };
const p = new Point(3, 4);
console.log(p.length(), `${p}`, '' + p, p instanceof Point, p.constructor === Point);
console.log(p, new Point(), Object.keys(p), 'length' in p, p.hasOwnProperty('length'));
function Other() { return { own: 1 }; }
function Plain() { this.v = 1; return 5; }
console.log(new Other(), new Plain, new Plain().v);
function Child(x) { Point.call(this, x, x); }
Child.prototype = Object.create(Point.prototype);
Child.prototype.kind = 'child';
const c = new Child(2);
console.log(c.kind, c.toString(), c instanceof Point, c instanceof Child);
for (const k in c) console.log(k);
console.log(Object.getPrototypeOf(c) === Child.prototype);
try { new (() => 1)(); } catch (e) { console.log(e.name + ': ' + e.message); }
try { new p.x(); } catch (e) { console.log(e.name + ': ' + e.message); }
try { p.none(); } catch (e) { console.log(e.name + ': ' + e.message); }
try { p.a.b.c; } catch (e) { console.log(e.name + ': ' + e.message); }
try { null.x = 1; } catch (e) { console.log(e.name + ': ' + e.message); }
try { p[0](); } catch (e) { console.log(e.name + ': ' + e.message); }
try { p['x'](); } catch (e) { console.log(e.name + ': ' + e.message); }
try { for (const q of 5) {} } catch (e) { console.log(e.name + ': ' + e.message); }
try { [...p]; } catch (e) { console.log(e.name); }
const self = { v: 1, plain() { return this && this.v; }, arrow: () => typeof this };
const loose = self.plain;
console.log(self.plain(), loose());
console.log(self.plain.call({ v: 2 }), self.plain.apply({ v: 3 }, []), self.plain.bind({ v: 4 })());
const bound = function (a, b, c) { return [this.t, a, b, c].join(); }.bind({ t: 't' }, 1, 2);
console.log(bound(3), bound.name, bound.length);
const BoundPoint = Point.bind(null, 7);
console.log(new BoundPoint(8), new BoundPoint(8) instanceof Point);
console.log(Math.max(...[1, 5, 3], 4, ...'97'), Math.max.apply(null, [1, 2]));
function many() { return arguments.length; }
const big = []; for (let i = 0; i < 3000; i++) big.push(i);
console.log(many(...big), many(...big, ...big, 1), Math.max(...big));
console.log((function (a, b) {}).length, (() => {}).name, (class_ => 1).name === '', Point.name);
const o = { m() {}, ['c' + 1]: function () {}, ['d']: () => {}, f: function g() {} };
console.log(o.m.name, o.c1.name, o.d.name, o.f.name);
const curry = a => b => c => a + b + c;
console.log(curry(1)(2)(3));
const compose = (...fs) => x => fs.reduceRight((v, f) => f(v), x);
console.log(compose(x => x + 1, x => x * 2)(5));
function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
console.log(fib(20));
const even = n => n === 0 ? true : odd(n - 1), odd = n => n === 0 ? false : even(n - 1);
console.log(even(101), odd(101));
console.log([3, 1, 2].sort((a, b) => { try { return a - b; } finally { } }));
console.log((() => ({}))(), (() => {})(), (a => { return a; })(1));
console.log([1, 2, 3].map(parseInt), ['1', '2', '3'].map(Number));
function f() { return
  1; }
console.log(f());
console.log((function () { return typeof this; })(), (function () { return typeof this; }).call(5));
