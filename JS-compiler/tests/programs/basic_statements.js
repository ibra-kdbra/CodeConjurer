const later = [];
for (let i = 0; i < 3; i++) later.push(() => i * 10);
console.log(later.map(f => f()).join(" "));

function way(k) {
    try {
        if (k === 1) return "return";
        if (k === 2) throw new RangeError("thrown");
        return "end";
    } catch (e) {
        return e.name + "/" + e.message;
    } finally {
        console.log("finally", k);
        if (k === 3) return "replaced";
    }
}
console.log(way(1), way(2), way(3));

rows: for (let r = 0; r < 4; r++) {
    for (const c of [1, 2, 3]) {
        if (c === 2 && r < 2) continue rows;
        if (r === 3) break rows;
        console.log(r, c);
    }
}
switch ("7") {
    case 7: console.log("number");
    default: console.log("neither");
    case 8: console.log("falls through"); break;
    case 9: console.log("not reached");
}
try { early; let early = 1; } catch (e) { console.log(e.name); }
try { const fixed = 1; fixed = 2; } catch (e) { console.log(e.name); }
try { unknownName = 1; } catch (e) { console.log(e.name); }
if (later.length > 5) { var both = "yes"; } else { var both = "no"; }
console.log(both);
