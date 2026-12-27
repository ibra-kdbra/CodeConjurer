// Jumps through finally, labels, switch.
function order(kind) {
  const log = [];
  function inner() {
    for (const i of [1, 2, 3]) {
      try {
        log.push('try' + i);
        if (kind === 'break' && i === 2) break;
        if (kind === 'continue' && i === 2) continue;
        if (kind === 'return' && i === 2) return 'returned';
        if (kind === 'throw' && i === 2) throw new Error('thrown');
        log.push('end' + i);
      } catch (e) {
        log.push('catch ' + e.message);
        if (kind === 'throw') throw 'again';
      } finally {
        log.push('finally' + i);
        if (kind === 'override') return 'overridden';
      }
      log.push('after' + i);
    }
    return 'normal';
  }
  try { log.push(inner()); } catch (e) { log.push('outer ' + e); }
  return log.join(' ');
}
for (const kind of ['none', 'break', 'continue', 'return', 'throw', 'override']) console.log(kind + ':', order(kind));

function deepReturn() {
  let trail = '';
  outer: for (let i = 0; ; i++) {
    try {
      try { if (i === 1) return trail + 'r'; if (i === 0) continue outer; }
      finally { trail += 'a'; }
    } finally { trail += 'b'; }
  }
}
console.log(deepReturn());
function valueKept() { let v = 1; try { return v; } finally { v = 2; } }
console.log(valueKept());
function discarded() { while (true) { try { return 1; } finally { break; } } return 2; }
console.log(discarded());
function swallowed() { for (let i = 0; i < 2; i++) { try { throw i; } finally { continue; } } return 'done'; }
console.log(swallowed());

outer:
for (let i = 0; i < 4; i++) {
  for (let j = 0; j < 4; j++) {
    if (j === 2) continue outer;
    if (i === 2) break outer;
    console.log(i, j);
  }
}
block: { console.log('in'); if (total() > 1) break block; console.log('never'); }
function total() { return 2; }

function pick(v) {
  const out = [];
  switch (v) {
    default: out.push('default');
    case 1: out.push('one');
    case 2: out.push('two'); break;
    case '3': out.push('text');
    case NaN: out.push('nan');
  }
  return out.join();
}
console.log(pick(1), pick(2), pick(3), pick('3'), pick(NaN));
switch (1) {}
switch (1) { case 0: }
let n = 0;
do { n++; if (n === 3) continue; if (n > 5) break; } while (n < 10);
console.log(n);
do n--; while (n > 0) console.log(n);
for (;;) { if (++n > 4) break; }
console.log(n);
let text = '';
for (const key in { b: 1, a: 2, 1: 3, 0: 4 }) text += key;
for (const c of 'aé😀') text += '<' + c + '>';
console.log(text);
for (const [a, { b = 'none' }] of [[1, { b: 2 }], [3, {}]]) console.log(a, b);
for (const key in 'ab') console.log(key, typeof key);
for (const key in null) console.log('never');
const o = {};
for (o.key of [1, 2]);
for (o['last'] in { x: 1, y: 2 });
console.log(o);
if (0) console.log('no'); else if ('') console.log('no'); else if ([]) console.log('yes'); else console.log('no');
try { throw { code: 5 }; } catch ({ code, text = 'default' }) { console.log(code, text); }
try { throw null; } catch { console.log('no name'); }
try { try { throw 1; } finally { throw 2; } } catch (e) { console.log(e); }
const grow = [1];
for (const item of grow) { if (item < 5) grow.push(item + 1); }
console.log(grow);
const shrink = { a: 1, b: 2, c: 3 };
for (const key in shrink) { console.log(key); delete shrink.b; }

// A finally block that jumps away takes back a return, and its value with it.
const takenBack = [
  function () { here: try { return 1; } finally { break here; } },
  function () { for (;;) { try { return 1; } finally { break; } } },
  function () { for (const x of [1, 2]) { try { return x; } finally { continue; } } },
  function () { do { try { return 1; } finally { continue; } } while (false); },
  function () { here: try { return 1; } finally { try { return 2; } finally { break here; } } },
  function () { here: { try { return 1; } finally { break here; } } return; },
  () => { here: try { throw 1; } catch (e) { return e; } finally { break here; } },
];
console.log(takenBack.map(f => String(f())).join());
const stillThere = [
  function () { try { return 1; } finally { for (;;) break; } },
  function () { try { return 1; } finally { here: try { return 2; } finally { break here; } } },
  function () { try { return 1; } finally { switch (1) { case 1: break; } } },
];
console.log(stillThere.map(f => f()));
function Made() { this.own = 1; here: try { return { own: 2 }; } finally { break here; } }
console.log(new Made().own);
