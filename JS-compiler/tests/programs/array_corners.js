// Methods of arrays that meet objects without a length, frozen lists, lists that
// need no change, and the largest length.
const names = list => Object.keys(list).join() || 'nothing';
const attempt = action => {
  try { return action(); } catch (e) { return e.name; }
};

// Only methods that change the number of elements write a length.
for (const method of ['reverse', 'sort', 'fill', 'pop', 'shift', 'push', 'unshift', 'splice']) {
  const list = {};
  Array.prototype[method].call(list);
  console.log(method, names(list));
}
const pair = { length: 2, 0: 'b', 1: 'a' };
console.log(JSON.stringify([Array.prototype.sort.call(pair), Array.prototype.reverse.call({ length: 3, 0: 'x' })]));

// Frozen lists and texts complain only if something has to be written.
const frozen = Object.freeze([1, 2]);
const inOrder = Object.freeze({ length: 2, 0: 'a', 1: 'b' });
console.log(attempt(() => frozen.fill(0, 5)), attempt(() => frozen.fill(0)), attempt(() => frozen.reverse()));
console.log(attempt(() => Object.freeze([]).sort().length), attempt(() => Object.freeze([7]).reverse()));
console.log(attempt(() => Object.freeze([, 1, ,]).reverse().length), attempt(() => Object.freeze([2, 1]).sort()));
console.log(attempt(() => Array.prototype.sort.call(inOrder)), attempt(() => Array.prototype.sort.call('ab')));
console.log(attempt(() => typeof Array.prototype.fill.call('ab', 'x', 2)), attempt(() => Array.prototype.fill.call('ab', 'x')));
console.log(attempt(() => Object.freeze([]).push()), attempt(() => Object.freeze([]).pop()), frozen);

// Without a method `join` the text of an array is that of any other object.
console.log(Array.prototype.toString.call('text'), Array.prototype.toString.call({}), Array.prototype.toString.call({ join: () => 'own' }));

// What lies behind the largest index becomes an ordinary property.
const long = [];
long.length = 4294967294;
console.log(attempt(() => long.push('last', 'behind', 'far behind')), long.length, names(long));

// Halves of surrogate pairs inside of other values.
console.log(['\ud800', '\x9f', 'a\udfff']);

// A single value has nothing to be compared with, so it is not turned into a text.
let asked = 0;
const quiet = { toString() { asked++; return 'q'; } };
console.log([quiet].sort().length, [undefined, quiet, , undefined].sort().length, asked, [quiet, 'a'].sort()[0], asked > 0);

// An object that is assigned to the length is converted twice.
{
  const list = [1, 2, 3], size = answers => ({ valueOf() { asked++; return answers.shift(); } });
  asked = 0;
  list.length = size([2, 2]);
  console.log(list, asked);
  try { list.length = size([1, 2]); } catch (e) { console.log(e.name, e.message, list, asked); }
  list.length = size([4294967297, 1]);
  console.log(list, asked);
  try { Object.freeze(list).length = size([1, 1]); } catch (e) { console.log(e.name, asked); }
}
