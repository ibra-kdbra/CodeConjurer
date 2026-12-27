console.log((1.005).toFixed(2), (2.5).toFixed(0), (1.45).toFixed(1), (1e21).toFixed(2), (-1.5).toFixed(0), (255).toString(16), (-255).toString(2));
console.log(Math.round(-0.5), Math.round(2.5), Math.round(-2.5), Math.max(), Math.min(), Math.max(1, NaN), Math.trunc(-4.7), Math.sign(-3));
console.log(parseInt("12px"), parseInt("0x1F"), parseInt("101", 2), parseInt(""), parseFloat("3.14abc"), Number(""));
console.log([10, 9, 1].sort().join(), [3, 1, 2].sort((a, b) => b - a).join(), [3, undefined, 1].sort().join());
console.log("a,b,,c".split(",").length, "abc".split("").join("|"), "abc".slice(-2), "abc".substring(2, 0), "7".padStart(3, "0"));
console.log([NaN].includes(NaN), [NaN].indexOf(NaN), [1, 2, 3, 4].splice(1, 2).join(), [1, [2, [3]]].flat().length);
console.log(String(new TypeError("t")), Error("k") instanceof Error, new RangeError("r") instanceof TypeError);
