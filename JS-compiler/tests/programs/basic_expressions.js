console.log(3 > 2 > 1, 1 == 2 == 0, 10 - 4 - 3, 2 ** 3 ** 2);
console.log(5 && 7, 0 && nothing(), 0 || "right", null ?? 4, 0 ?? 4);
let i = 0;
const cells = [0, 0, 0];
cells[i] = i++;
cells[i++] += 5;
console.log(cells.join(), i);
let x = 1;
console.log(x + (x = 2) * x, x, (x++, x--, x));
var who = "global";
function show() { return who; }
function caller() { var who = "caller"; return show(); }
console.log(caller());
function minus(a, b) { return a - b; }
function swapped(a, b) { return minus(b, a); }
console.log(swapped(1, 5));
function counter() { let n = 0; return { up() { n += 1; return n; }, get: () => n }; }
const one = counter(), two = counter();
one.up(); one.up(); two.up();
console.log(one.get(), two.get());
function kinds(a, b) { return typeof a + " " + typeof b; }
console.log(kinds(1), kinds("s", null, 3));
console.log(typeof missing, typeof kinds, typeof null, void 0);
const box = { v: 3, read() { return this.v; } };
const alone = box.read;
try { alone(); } catch (e) { console.log(box.read(), e.name); }
