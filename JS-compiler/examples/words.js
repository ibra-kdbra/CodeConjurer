// Counts words with objects, sorting and destructuring.
const text = `The quick brown fox jumps over the lazy dog.
The dog sleeps, and the fox runs.`;

const counts = {};
for (const word of text.toLowerCase().replaceAll('\n', ' ').split(' ')) {
  const plain = word.replace('.', '').replace(',', '');
  counts[plain] = (counts[plain] ?? 0) + 1;
}

const ranking = Object.entries(counts)
  .filter(([, count]) => count > 1)
  .sort(([a, x], [b, y]) => y - x || (a < b ? -1 : 1));
for (const [word, count] of ranking) console.log(word.padEnd(5), '*'.repeat(count));
console.log(JSON.stringify({ words: Object.keys(counts).length, ranking }));
