// The methods of strings, with ordinary and with odd arguments.
const show = (...values) => console.log(JSON.stringify(values));
const s = 'Hello, Wörld ß 😀';
show(s.length, s[7], s.charAt(8), s.charAt(-1), s.charCodeAt(16), s.charCodeAt(99), s.at === undefined);
show(s.indexOf('l'), s.indexOf('l', 3), s.indexOf('l', 99), s.indexOf(''), s.indexOf('', 5), s.indexOf('', 99), s.indexOf('zz'));
show(s.lastIndexOf('l'), s.lastIndexOf('l', 5), s.lastIndexOf('l', -1), s.lastIndexOf(''), s.lastIndexOf('H', 0), s.lastIndexOf('l', NaN));
show(s.includes('Wö'), s.includes('wö'), s.includes('H', 1), s.startsWith('Hell'), s.startsWith('ell', 1), s.endsWith('😀'), s.endsWith('Hello', 5));
show(s.slice(3), s.slice(-3), s.slice(2, -3), s.slice(5, 2), s.slice(NaN, 2), s.slice(undefined, undefined), s.slice(-99, 99));
show(s.substring(3), s.substring(5, 2), s.substring(-5, 2), s.substring(NaN), s.substring(2, 99));
show(s.toUpperCase(), s.toLowerCase(), 'ÀÉÿ'.toUpperCase().toLowerCase(), 'straße'.toUpperCase());
show(' \t\n x y \u00a0\ufeff'.trim(), '  a '.trimStart(), '  a '.trimEnd(), ''.trim());
show('ab'.repeat(3), 'ab'.repeat(0), ''.repeat(1000), 'x'.repeat(2.9), 'x'.repeat('2'));
show('5'.padStart(3), '5'.padStart(3, 'ab'), '5'.padStart(4, 'ab'), '5'.padEnd(4, 'ab'), 'long'.padStart(2, 'x'), '5'.padEnd(3, ''));
show('a-b-c'.replace('-', '+'), 'a-b-c'.replaceAll('-', '+'), 'aaa'.replaceAll('aa', 'b'), 'abc'.replace('x', 'y'), 'abc'.replaceAll('', '.'));
show('abc'.replace('b', '[$&$$$`$\']'), 'abc'.replace('b', (m, at, all) => m + at + all), 'aba'.replaceAll('a', (m, at) => at), 'abc'.replace('b', '$1$0'));
show('a,b,,c'.split(','), 'abc'.split(''), 'abc'.split(), 'abc'.split('abc'), ''.split(''), ''.split(','), 'a,b,c'.split(',', 2), 'a,b'.split(',', 0));
show('a'.concat('b', 1, null, undefined, [2, 3]), String.fromCharCode(72, 0xd83d, 0xde00, 65536 + 65), String.fromCharCode());
show('abc' < 'abd', 'a' < 'B', 'Z' < 'a', '' < 'a', 'a' < 'ab', '\ud83d' < '\uffff', '10' < '9', '10' < 9);
show('\x41\u0042\u{43}\u{1F600}\0'.length, 'it\'s', "\a\q\-", 'line\
continued', '\v\f\b'.length);
show(`a${1 + 1}b${`inner ${'deep'}`}c`, `line
two`, `\``, `$ {} $$ \${x}`, `${{}}${[1, 2]}${null}`);
show([...'a😀b'].length, Array.isArray([...'']), 'abc'[1], 'abc'['length'], 'abc'['1'], 'abc'[-1], 'abc'[1.5]);
show('abc'.length === new String('abc').length, typeof new String('a'), new String('a') + 'b', new String('ab')[1], Object.keys(new String('ab')));
show('1' + 2 + 3, 1 + 2 + '3', '3' * '4', '3' + -4, [] + [], [] + {}, 1 + null, 1 + undefined, '1' - - '1', true + true, 'b' + 'a' + +'a' + 'a');
show('constructor' in Object('x'), 'abc'.nothing, ''.length, 'x'.toString(), 'x'.valueOf() === 'x');
let long = '';
for (let i = 0; i < 1000; i++) long += i;
show(long.length, long.slice(100, 110), long.indexOf('999'), long.split('9').length);
let front = '';
for (let i = 0; i < 300; i++) front = i + front;
show(front.length, front.slice(0, 12), front === front + '', front.charCodeAt(5));
console.log('\ud83d', 'ok \udc00!', '\u2028'.length, 'é');

// Something else than a text is converted once, however often it is needed.
let conversions = 0;
const spoken = { toString() { conversions++; return 'one two one'; } };
for (const [name, ...values] of [
  ['replaceAll', 'one', (m, at, all) => at + all.length], ['replace', 'two', (m, at, all) => at + all], ['concat', 1, null],
  ['split', ' '], ['padEnd', 14, '-+'], ['at', -1], ['slice', 4, 7], ['trim'], ['toUpperCase'], ['lastIndexOf', 'one'],
]) {
  conversions = 0;
  show(name, ''[name].call(spoken, ...values), conversions);
}
// What is not needed is not converted.
conversions = 0;
show('long'.padStart(4, spoken), 'long'.padEnd(-1, spoken), conversions, 'long'.padEnd(9, spoken), conversions);
