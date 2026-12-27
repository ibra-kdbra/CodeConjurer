console.log([1, "two", [3]], { a: 1, "b c": undefined }, [], {}, [, , 1]);
console.log({ a: { b: { c: { d: 1 } } } }, [1, [2, [3, [4]]]], ["it's", 'say "x"', "a\nb"]);
console.log(function named() {}, () => 1, null, undefined, [null, undefined, -0]);
const ring = { n: 1 };
ring.self = ring;
console.log(ring);
console.log(JSON.stringify({ b: 1, 2: 2, a: [1, null, undefined, () => 1, NaN, -0], u: undefined, s: "q\"\n" }));
