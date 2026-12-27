// Looks for long texts, whose search has a way of its own, and compares every
// answer with a search that goes from place to place.
let state = 7;
const random = n => (state = state * 16807 % 2147483647) % n;
const text = (length, letters) => Array.from({ length }, () => 'abcd'[random(letters)]).join('');

function slowly(text, wanted, from, step) {
  for (let at = from; at >= 0 && at <= text.length - wanted.length; at += step) {
    if (text.slice(at, at + wanted.length) === wanted) return at;
  }
  return -1;
}

let wrong = 0;
const found = [0, 0, 0];
for (let round = 0; round < 60; round++) {
  // Parts that repeat, so that a search often gets far before it fails.
  const part = text(1 + random(40), 1 + random(3));
  const size = 60 + random(80);
  const wanted = part.repeat(size).slice(0, size) + (random(3) === 0 ? 'x' : '');
  let whole = '';
  while (whole.length < 400) {
    whole += random(4) === 0 ? wanted : wanted.slice(random(50), 20 + random(size));
  }
  const from = random(whole.length + 20) - 10;
  const first = slowly(whole, wanted, Math.max(from, 0), 1);
  const last = slowly(whole, wanted, Math.min(Math.max(from, 0), whole.length - wanted.length), -1);
  if (whole.indexOf(wanted, from) !== first || whole.includes(wanted, from) !== (first >= 0)) wrong++;
  if (whole.lastIndexOf(wanted, from) !== last) wrong++;
  const parts = whole.split(wanted);
  if (parts.join(wanted) !== whole || whole.replaceAll(wanted, '-') !== parts.join('-')) wrong++;
  if (whole.replace(wanted, () => '-') !== (parts.length < 2 ? whole : parts[0] + '-' + parts.slice(1).join(wanted))) wrong++;
  found[first < 0 ? 0 : 1]++;
  found[2] += parts.length - 1;
}
console.log(wrong, found.join());

for (const size of [63, 64, 65, 66]) {
  const wanted = 'ab'.repeat(40).slice(0, size);
  const whole = 'b' + wanted + wanted + 'a';
  console.log(size, whole.indexOf(wanted), whole.indexOf(wanted, 2), whole.indexOf(wanted, 1000), whole.lastIndexOf(wanted),
    whole.lastIndexOf(wanted, 1), whole.lastIndexOf(wanted, 0), wanted.indexOf(whole), wanted.lastIndexOf(whole),
    wanted.indexOf(wanted), wanted.lastIndexOf(wanted), JSON.stringify(wanted.split(wanted)), whole.split(wanted).length);
}
