// Every operator with a constant on the left, on the right, and on neither side,
// as a value and as a condition. The compiler treats these cases differently.
const values = [2, 5, 7, -0, NaN, '5', 'text', null, undefined, true, [5], { valueOf() { return 6; } }];
for (const x of values) {
  const five = 5;
  console.log(5 < x, 5 <= x, 5 > x, 5 >= x, 5 == x, 5 != x, 5 === x, 5 !== x);
  console.log(x < 5, x <= 5, x > 5, x >= 5, x == 5, x != 5, x === 5, x !== 5);
  console.log(five < x, five <= x, five > x, five >= x, five == x, five != x, five === x, five !== x);
  console.log(5 + x, 5 - x, 5 * x, 5 / x, 5 % x, 5 << x, 5 >> x, 5 >>> x, 5 & x, 5 | x, 5 ^ x);
  console.log(x + 5, x - 5, x * 5, x / 5, x % 5, x << 5, x >> 5, x >>> 5, x & 5, x | 5, x ^ 5);
  console.log(five + x, five - x, five * x, five / x, five % x, five << x, five >> x, five >>> x, five & x, five | x, five ^ x);
  let taken = '';
  if (5 < x) taken += 'a'; if (5 <= x) taken += 'b'; if (5 > x) taken += 'c'; if (5 >= x) taken += 'd';
  if (5 == x) taken += 'e'; if (5 != x) taken += 'f'; if (5 === x) taken += 'g'; if (5 !== x) taken += 'h';
  if (!(5 < x)) taken += 'A'; if (!(5 <= x)) taken += 'B'; if (!(5 > x)) taken += 'C'; if (!(5 >= x)) taken += 'D';
  if (!(5 == x)) taken += 'E'; if (!(5 != x)) taken += 'F'; if (!(5 === x)) taken += 'G'; if (!(5 !== x)) taken += 'H';
  taken += ' ';
  if (x < 5) taken += 'a'; if (x <= 5) taken += 'b'; if (x > 5) taken += 'c'; if (x >= 5) taken += 'd';
  if (x == 5) taken += 'e'; if (x != 5) taken += 'f'; if (x === 5) taken += 'g'; if (x !== 5) taken += 'h';
  if (!(x < 5)) taken += 'A'; if (!(x <= 5)) taken += 'B'; if (!(x > 5)) taken += 'C'; if (!(x >= 5)) taken += 'D';
  if (!(x == 5)) taken += 'E'; if (!(x != 5)) taken += 'F'; if (!(x === 5)) taken += 'G'; if (!(x !== 5)) taken += 'H';
  taken += ' ';
  if (five < x) taken += 'a'; if (five <= x) taken += 'b'; if (five > x) taken += 'c'; if (five >= x) taken += 'd';
  if (five == x) taken += 'e'; if (five != x) taken += 'f'; if (five === x) taken += 'g'; if (five !== x) taken += 'h';
  if (!(five < x)) taken += 'A'; if (!(five <= x)) taken += 'B'; if (!(five > x)) taken += 'C'; if (!(five >= x)) taken += 'D';
  if (!(five == x)) taken += 'E'; if (!(five != x)) taken += 'F'; if (!(five === x)) taken += 'G'; if (!(five !== x)) taken += 'H';
  taken += ' ';
  console.log(taken, 1 < x && 5 > x || 5 === x ? 'yes' : 'no', 1 >= x || !(9 < x) && 7 != x);
}

// Both operands are converted from left to right, even if the result is known.
const order = [];
const noisy = (name, value) => ({ valueOf() { order.push(name); return value; } });
const show = result => { console.log(result, order.join()); order.length = 0; };
show(noisy('left', 6) < noisy('right', 4));
show(noisy('left', 6) <= noisy('right', 4));
show(noisy('left', 6) > noisy('right', 4));
show(noisy('left', 6) >= noisy('right', 4));
show(noisy('left', 6) + noisy('right', 4));
show(noisy('left', 6) - noisy('right', 4));
show(noisy('left', 6) * noisy('right', 4));
show(noisy('left', 6) / noisy('right', 4));
show(noisy('left', 6) % noisy('right', 4));
show(noisy('left', 6) << noisy('right', 4));
show(noisy('left', 6) >> noisy('right', 4));
show(noisy('left', 6) >>> noisy('right', 4));
show(noisy('left', 6) & noisy('right', 4));
show(noisy('left', 6) | noisy('right', 4));
show(noisy('left', 6) ^ noisy('right', 4));
show(noisy('left', 6) ** noisy('right', 4));
show(noisy('left', NaN) - noisy('right', 4));
show(6 > noisy('right', 4));
show(noisy('left', 6) == 6);
show(noisy('left', 6) == noisy('right', 6));
const failing = { valueOf() { throw 'left'; } };
try { show(failing * noisy('right', 4)); } catch (e) { show(e); }
try { show(noisy('left', 4) * failing); } catch (e) { show(e); }
let sum = 6;
sum -= noisy('right', 4);
show(sum);
const place = { value: noisy('left', 6) };
place.value **= noisy('right', 2);
show(place.value);
