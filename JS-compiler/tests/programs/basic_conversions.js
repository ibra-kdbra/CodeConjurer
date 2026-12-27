console.log("5" * "2", "5" + 2, 5 + "2", "5" - 2, +"", +" 12 ", +"0x1f", +"1e3", +"abc", +null, +undefined, +true, +[], +[7], +{});
console.log(1 == "1", null == undefined, null == 0, null >= 0, undefined == 0, "1,2" == [1, 2], 1 === "1");
console.log("a" < "b", "10" < "9", 10 < "9", !"", !"0", ![], !NaN);
console.log(Number("12px"), Number("1_0"), Number("infinity"), Number("-0x10"), Number("."), Number("+5"));
console.log([1, [2, 3]] + "", {} + "", String(null), [null, undefined, 1].join("-"), `<${[]}>`);
