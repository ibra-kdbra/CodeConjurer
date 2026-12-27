// Long arrays that grow, shrink and get holes in a random order. Their elements
// change between one block and a map, and none may get lost on the way.
let seed = 12345;
const below = n => { seed = (seed * 48271) % 2147483647; return seed % n; };

function digest(a) {
  let sum = 0, count = 0;
  a.forEach((value, i) => { sum = (sum * 31 + value * 7 + i) % 1000003; count++; });
  return a.length + ' ' + count + ' ' + sum;
}

const actions = [
  a => { for (let n = below(4000); n > 0; n--) a.push(n); return 'push'; },
  a => { for (let n = below(3000); n > 0; n--) a.pop(); return 'pop'; },
  a => { for (let n = below(3000); n > 0; n--) a.shift(); return 'shift'; },
  a => { a.unshift(...Array(below(2000)).fill(below(10))); return 'unshift'; },
  a => { a.length = below(a.length + 1); return 'length'; },
  a => { a.length += below(12000); return 'longer'; },
  a => { a[a.length + below(12000)] = 5; return 'far'; },
  a => { for (let n = below(200); n > 0; n--) a[below(a.length + 1)] = n; return 'set'; },
  a => { for (let n = below(3000); n > 0; n--) delete a[below(a.length + 1)]; return 'delete'; },
  a => 'splice ' + digest(a.splice(below(a.length + 1), below(4000), 1, 2, 3)),
  a => 'slice ' + digest(a.slice(below(a.length + 1))),
  a => { a.reverse(); return 'reverse'; },
  a => 'ends ' + a.shift() + ' ' + a.pop() + ' ' + a.at(-1) + ' ' + a.indexOf(1) + ' ' + a.lastIndexOf(2),
];

const rounds = 8;
for (let round = 0; round < rounds; round++) {
  const a = [];
  for (let step = 0; step < 20; step++) {
    const what = actions[below(actions.length)](a);
    console.log(round, step, what, digest(a));
  }
}
