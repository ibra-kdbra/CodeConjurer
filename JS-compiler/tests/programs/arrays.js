// The methods of arrays, with holes, odd arguments and arrays that change.
const show = (...values) => console.log(JSON.stringify(values));
const a = [5, 1, 4];
show(a.push(2, 3), a, a.pop(), a.shift(), a.unshift(9, 8), a, a.length, [].pop(), [].shift(), [].push());
show(a.slice(1), a.slice(-2), a.slice(1, -1), a.slice(3, 1), a.slice(), a.concat(1, [2, [3]], 'x'), a.concat());
show([1, 2, 3, 4, 5].splice(1, 2), [1, 2, 3].splice(-1), [1, 2, 3].splice(), [1, 2, 3].splice(undefined));
const cut = [1, 2, 3, 4]; show(cut.splice(1, 1, 'a', 'b', 'c'), cut, cut.splice(0, 99), cut, cut.splice(5, 0, 1), cut);
show([1, [2, [3, [4]]]].flat(), [1, [2, [3, [4]]]].flat(Infinity), [1, , [2, , 3]].flat(), [[1]].flat(0));
show([3, 1, 2].reverse(), [1, , 3].reverse().length, [1, 2, 3, 2].indexOf(2), [1, 2, 3, 2].lastIndexOf(2), [1, 2].indexOf(2, -1), [1].indexOf('1'));
show([1, NaN].includes(NaN), [1, , 2].includes(undefined), [1, , 2].indexOf(undefined), [0].includes(-0));
show([1, 2, 3].join(), [1, null, undefined, [2, 3]].join('-'), [].join(), [1].join('x'), [1, 2].join(undefined), [[], [[]]].join('|'));
show([1, 2, 3].map((v, i, all) => v * i + all.length), [1, 2, 3].filter(v => v % 2), [1, 2, 3].reduce((x, y) => x + y), [1, 2].reduce((x, y) => x + y, 'z'), [1, 2].reduceRight((x, y) => x + '' + y));
show([1, 2].some(v => v > 1), [].some(v => true), [1, 2].every(v => v > 1), [].every(v => false), [1, 2, 3].find(v => v > 1), [1].find(v => v > 1), [1, 2].findIndex(v => v > 1), [1].findIndex(v => 0));
const visited = []; [1, , 3].forEach((v, i) => visited.push(i)); show(visited, [1, , 3].map(v => v * 2).length, 1 in [1, , 3].map(v => v));
show(new Array(3).length, new Array(3).fill(0), new Array(1, 2), Array(2).length, [1, 2, 3, 4].fill('x', 1, -1), [].fill(1), Array.isArray([]), Array.isArray({ length: 0 }));
show([10, 9, 1, 100].sort(), [3, undefined, 1, , 2].sort(), ['b', 'a', 'C'].sort(), [true, false, null].sort(), [3, 1, 2].sort((x, y) => y - x), [1, 2, 3].sort(() => 0));
const people = [['a', 2], ['b', 1], ['c', 2], ['d', 1], ['e', 2]]; show(people.sort((x, y) => x[1] - y[1]).map(p => p[0]).join(''));
const many = []; for (let i = 0; i < 500; i++) many.push((i * 7919) % 1009); const sorted = many.slice().sort((x, y) => x - y);
show(sorted.every((v, i) => i === 0 || sorted[i - 1] <= v), sorted.length, sorted[0], sorted[499]);
show([5, 2, 8, 1].sort(() => 1).length, [5, 2, 8, 1].sort(() => -1).length, [2, 1].sort((x, y) => x > y), [2, 1].sort((x, y) => String(y - x)));
try { [2, 1, 3].sort(() => { throw new Error('stop'); }); } catch (e) { console.log(e.message); }
try { [1].sort(5); } catch (e) { console.log(e.name); }
const wild = [4, 3, 2, 1]; wild.sort((x, y) => { wild.length = 0; return x - y; }); console.log(wild.length);
const holes = [, 1, , 2, ,]; show(holes.length, Object.keys(holes), holes); delete holes[1]; show(holes.length, 1 in holes); holes.length = 2; show(holes.length);
const grow = []; grow[5] = 1; grow['7'] = 2; grow['08'] = 3; grow.name = 'n'; show(grow.length, Object.keys(grow)); grow.length = 6; show(Object.keys(grow));
const wide = [1]; wide[4294967294] = 2; show(wide.length); wide[4294967295] = 3; show(wide.length, Object.keys(wide).length);
try { wide.concat(wide); } catch (e) { console.log(e.name, wide.length); }
const like = { length: 2, 0: 'x', 1: 'y' };
show([].map.call(like, v => v + v), [].join.call(like, '+'), [].slice.call(like, 1), [].push.call(like, 'z'), like, [].concat.call([0], like).length);
show([].splice.call(like, 1, 1, 'p', 'q'), like, [].shift.call(like), like, [].reverse.call(like), [].sort.call(like), [].fill.call(like, 0, 2), [].pop.call(like), like);
(function () { show([].slice.call(arguments, 1), arguments.length); })(1, 2, 3);
const shrinking = [1, 2, 3, 4]; shrinking.forEach(v => { visited.push(v); shrinking.pop(); }); show(visited);
const growing = [1, 2]; show(growing.map(v => { growing.push(v); return v; }), growing);
show([[1, 2], [3, 4]].map(([x, y]) => x + y), typeof [].map, Math.max(...[1, 2, 3]));
const queue = []; let sum = 0; for (let i = 0; i < 5000; i++) { queue.push(i, i); sum += queue.shift(); } show(sum, queue.length, queue[0]);
const self = [1]; self.push(self); console.log(String(self), self.flat().length);
console.log([undefined, null, [undefined]].toString() + '|', [1, 2, 3].at === undefined, [1, 2] == '1,2');
