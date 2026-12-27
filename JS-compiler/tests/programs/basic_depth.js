function down(n) { return n === 0 ? 0 : 1 + down(n - 1); }
console.log(down(5000));
function endless(n) { return endless(n + 1) + 1; }
try { endless(1); } catch (e) { console.log(e instanceof RangeError, e.message); }
console.log(down(3));
