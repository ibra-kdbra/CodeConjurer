const o = { b: 1, 10: 1, a: 1, 2: 1 };
o.b = 5; delete o.a; o.a = 9;
const seen = [];
for (const k in o) seen.push(k);
console.log(seen.join(), "a" in o, "zz" in o, o.zz);
const list = [1, 2];
list[5] = 6;
console.log(list.length, list.join(), 3 in list);
list.length = 1;
console.log(list.join(), list[1]);
const wide = [];
wide[4000000000] = 1;
console.log(wide.length);
try { wide.length = -1; } catch (e) { console.log(e.name); }
try { null.size; } catch (e) { console.log(e.name); }
try { "text".length = 1; } catch (e) { console.log(e.name); }
console.log("a\u{1F600}b".length, "abc"[1], "abc"[9]);
