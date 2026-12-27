// Calls the library with many arguments, sensible and odd ones, and prints a
// checksum of the results for each function. Set `verbose` to see every call.
const verbose = false;
const rounds = 150;
let state = 1;
const below = n => { state = state * 48271 % 2147483647; return state % n; };
const of = list => list[below(list.length)];

const texts = ['', 'a', 'b', 'ab', 'abcabc', ' a b ', 'A-B', '\t12.5\n', 'ä\u{1F600}ß', '0x1F', '-7e2', '1,2,3', 'aaa', 'NaN', '\ud83d', '$&$1'];
const numbers = [0, -0, 1, 2, 3, 5, -1, -2, 7, 0.5, -1.5, 2.5, 10, 16, 36, 100, 1e21, 1e-7, 123.456, NaN, Infinity, -Infinity, 2147483648, 4294967295, -4294967297, 9007199254740991, 0.1, 1.005, 5e-324, 1.7976931348623157e308];
const places = [undefined, 0, 1, 2, 3, -1, -2, 7, 100, -100, NaN, 1.7, '1', null];
const functions = [x => x, x => !x, (x, i) => i % 2, (x, y) => x > y ? x : y, x => typeof x, (x, y) => x + '' + y, () => { throw new Error('mine'); }];
const text = () => of(texts);
const number = () => of(numbers);
const place = () => of(places);
const fn = () => of(functions);
const primitive = () => of([text, number, text, number, () => undefined, () => null, () => true, () => false])();
function array() {
  const out = [];
  for (let n = below(7); n > 0; n--) {
    const kind = below(12);
    if (kind === 0) out.length++;
    else if (kind === 1) out.push([primitive(), [primitive()]]);
    else if (kind === 2) out.push({ a: primitive() });
    else out.push(primitive());
  }
  return out;
}
const value = () => of([primitive, primitive, primitive, array, () => ({ a: primitive(), 1: primitive() })])();

function say(v) {
  if (typeof v === 'string') return JSON.stringify(v);
  if (typeof v === 'function') return 'function';
  if (typeof v !== 'object' || v === null) return Object.is(v, -0) ? '-0' : String(v);
  if (v instanceof Error) return v.name;
  if (Array.isArray(v)) {
    let out = '[';
    for (let i = 0; i < Math.min(v.length, 50); i++) out += (i in v ? say(v[i]) : 'hole') + ';';
    return out + v.length + ']';
  }
  return '{' + Object.keys(v).map(k => k + ':' + say(v[k])).join() + '}';
}

function check(name, make) {
  let sum = 0;
  let errors = 0;
  for (let i = 0; i < rounds; i++) {
    let result;
    try { result = say(make()); } catch (e) { errors++; result = e instanceof Error ? e.name : 'other'; }
    for (let k = 0; k < result.length; k++) sum = (sum * 31 + result.charCodeAt(k)) % 1000000007;
    if (verbose) console.log(name, i, result);
  }
  console.log(name, sum, errors);
}

check('charAt', () => text().charAt(place()));
check('charCodeAt', () => text().charCodeAt(place()));
check('indexOf', () => text().indexOf(value(), place()));
check('lastIndexOf', () => below(2) ? text().lastIndexOf(text(), place()) : text().lastIndexOf(text()));
check('includes', () => text().includes(value(), place()));
check('startsWith', () => text().startsWith(text(), place()));
check('endsWith', () => text().endsWith(text(), place()));
check('slice', () => text().slice(place(), place()));
check('substring', () => text().substring(place(), place()));
check('split', () => text().split(of([text(), undefined, null, 1]), place()));
check('trim', () => [text().trim(), text().trimStart(), text().trimEnd()]);
check('case', () => [text().toUpperCase(), text().toLowerCase()]);
check('repeat', () => text().repeat(of([0, 1, 2, 3.9, -1, NaN, Infinity, '2', undefined])));
check('pad', () => [text().padStart(place(), of([undefined, text()])), text().padEnd(place(), text())]);
check('replace', () => [text().replace(text(), text()), text().replaceAll(text(), of([text(), '$$', "$'", '$`x', '$&$&'])), text().replace(text(), fn())]);
check('concat', () => text().concat(primitive(), primitive()));
check('fromCharCode', () => String.fromCharCode(number(), 65 + below(300)));
check('compare', () => { const a = value(), b = value(); return [a < b, a <= b, a > b, a >= b, a == b, a != b, a === b]; });
check('arithmetic', () => { const a = value(), b = value(); return [a + b, a - b, a * b, a / b, a % b]; });
check('bits', () => { const a = value(), b = value(); return [a & b, a | b, a ^ b, a << b, a >> b, a >>> b, ~a]; });
check('Number', () => { const a = value(); return [Number(a), +a, -a, Number(String(a))]; });
check('String', () => [String(value()), `${value()}`, value() + '']);
check('Boolean', () => { const a = value(); return [Boolean(a), !a]; });
check('parse', () => [parseInt(value(), place()), parseFloat(value()), isNaN(value()), isFinite(value())]);
check('kinds', () => { const a = value(); return [Number.isInteger(a), Number.isSafeInteger(a), Number.isFinite(a), Number.isNaN(a), Array.isArray(a), typeof a]; });
check('toFixed', () => number().toFixed(of([undefined, 0, 1, 2, 5, 20, 100, -1, 101])));
check('toString', () => { const r = 2 + below(35); return [Math.trunc(number()) > 1e18 ? '' : Math.trunc(below(2) ? below(1e9) : -below(1e6)).toString(r), number().toString()]; });
check('toString radix', () => (15).toString(of([undefined, 1, 2, 36, 37, NaN, '16'])));
check('Math', () => { const a = value(); return [Math.abs(a), Math.floor(a), Math.ceil(a), Math.round(a), Math.trunc(a), Math.sign(a), Math.sqrt(a)]; });
check('Math.max', () => [Math.max(value(), number()), Math.min(number(), value()), Math.max(...array().filter(x => typeof x === 'number'))]);
check('Math.hypot', () => Math.hypot(of([3, 0, -0, NaN, Infinity]), of([4, 0, -Infinity, NaN])));
check('array push', () => { const a = array(); return [a.push(value(), value()), a, a.pop(), a.shift(), a.unshift(value()), a]; });
check('array slice', () => array().slice(place(), place()));
check('array splice', () => { const a = array(); return [a.splice(place(), place(), value(), value()), a, a.splice(place()), a]; });
check('array concat', () => array().concat(value(), array()));
check('array join', () => [array().join(of([undefined, '', '-', null])), String(array())]);
check('array indexOf', () => { const a = array(); return [a.indexOf(primitive(), place()), a.lastIndexOf(primitive()), a.includes(primitive(), place())]; });
check('array reverse', () => { const a = array(); return [a.reverse() === a, a]; });
check('array sort', () => [array().sort(), array().map(Number).sort((x, y) => x < y ? -1 : x > y ? 1 : 0).length]);
check('array flat', () => array().flat(place()));
check('array fill', () => array().fill(value(), place(), place()));
for (const method of ['map', 'filter', 'some', 'every', 'find', 'findIndex', 'forEach', 'reduce', 'reduceRight'])
  check('array ' + method, () => below(3) ? array()[method](fn()) : array()[method](fn(), primitive()));
check('length', () => { const a = array(); a.length = of([0, 1, 5, '3', -1, 1.5, true]); return a; });
check('keys', () => { const a = value(); return [Object.keys(a), Object.values(a), Object.entries(a)]; });
check('assign', () => Object.assign({ x: 1 }, value(), value()));
check('JSON', () => { const a = value(), t = JSON.stringify(a); return [t, JSON.stringify(a, null, place()), t && JSON.parse(t)]; });
check('JSON.parse', () => JSON.parse(text() + of(['', '1', '[]', '"x"'])));
check('in', () => [of(['a', 1, 'length', 'push', 0]) in of([array(), {}, primitive()])]);
check('index', () => { const a = value(); return [a[place()], a[text()]]; });
check('put', () => { const a = value(); a[of([0, 1, 9, 'a', '1', -1, 1.5])] = value(); return a; });
