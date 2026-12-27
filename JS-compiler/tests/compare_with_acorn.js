// Usage: node --expose-internals compare_with_acorn.js JSTEPS FILE_OR_FOLDER...
// Compares the trees of `jsteps ast --json` with those of the parser that is part
// of node. Exit status 77 if this node has no such parser.
'use strict';
const { execFileSync } = require('child_process');
const { readFileSync, readdirSync, statSync } = require('fs');
const { join } = require('path');

let acorn;
try {
  acorn = require('internal/deps/acorn/acorn/dist/acorn');
} catch {
  console.log('this node offers no acorn');
  process.exit(77);
}

// Leaves out what only one side has.
function cleaned(value, lines) {
  if (Array.isArray(value)) return value.map(item => cleaned(item, lines));
  if (value === null || typeof value !== 'object') return value;
  const out = {};
  for (const [key, item] of Object.entries(value)) {
    if (key === 'start' && typeof item === 'number' || key === 'end' && typeof item === 'number' || key === 'raw' && value.type === 'Literal') continue;
    out[key] = cleaned(item, lines);
  }
  // acorn counts UTF-16 units and jsteps whole characters.
  if (lines && 'line' in out && 'column' in out) out.column = [...lines[out.line - 1].slice(0, out.column)].length;
  return out;
}

function difference(ours, theirs, path) {
  if (Object.is(ours, theirs)) return null;
  if (ours === null || theirs === null || typeof ours !== 'object' || typeof theirs !== 'object') {
    return `${path}: ${JSON.stringify(ours)} instead of ${JSON.stringify(theirs)}`;
  }
  for (const key of new Set([...Object.keys(ours), ...Object.keys(theirs)])) {
    if (key in ours !== key in theirs) return `${path}.${key}: only in ${key in ours ? 'jsteps' : 'acorn'}`;
    const found = difference(ours[key], theirs[key], `${path}.${key}`);
    if (found) return found;
  }
  return null;
}

const [program, ...paths] = process.argv.slice(2);
const files = paths.flatMap(path => statSync(path).isDirectory()
  ? readdirSync(path).filter(name => name.endsWith('.js')).map(name => join(path, name)) : [path]);
let failed = 0;
for (const file of files) {
  const source = readFileSync(file, 'utf8');
  const ours = JSON.parse(execFileSync(program, ['ast', '--json', file], { maxBuffer: 1 << 30 }));
  const tree = acorn.parse(source, { ecmaVersion: 2024, locations: true });
  const lines = source.split(/\r\n|[\n\r\u2028\u2029]/);
  const found = difference(cleaned(ours), cleaned(JSON.parse(JSON.stringify(tree)), lines), 'Program');
  if (found) {
    failed++;
    console.log(`${file}: ${found}`);
  }
}
console.log(`${files.length} programs, ${failed} differences`);
process.exit(failed || files.length === 0 ? 1 : 0);
