// Usage: node compare_with_node.js JSTEPS FILE_OR_FOLDER...
// Runs programs in node and with `jsteps run` and `jsteps interpret`, and compares
// what they print and with which kind of error they end. A random program that
// needs more memory than jsteps allows is counted, but cannot be compared.
// Texts of more than 268435456 units, which only node allows, count as a difference.
'use strict';
const { spawnSync } = require('child_process');
const { readFileSync, readdirSync, statSync } = require('fs');
const { join } = require('path');
const { format } = require('util');
const vm = require('vm');

function inNode(file) {
  const lines = [];
  const show = (...values) => { lines.push(format(...values) + '\n'); };
  // Programs of jsteps are always in strict mode.
  const code = '"use strict";' + readFileSync(file, 'utf8').replace(/^#!/, '//');
  let error = '';
  try {
    const run = vm.runInThisContext(`(function (console) {${code}\n})`, { filename: file });
    run({ log: show, error() {} });
  } catch (e) {
    error = e !== null && typeof e === 'object' && 'name' in e ? String(e.name) : 'thrown value';
  }
  // Halves of surrogate pairs cannot be written as UTF-8.
  return { output: Buffer.from(lines.join('')).toString(), error };
}

function inJsteps(program, command, file) {
  const result = spawnSync(program, [command, file], { encoding: 'utf8', maxBuffer: 1 << 28, timeout: 60000 });
  let error = '';
  if (result.status !== 0) {
    const first = result.stderr.split('\n')[0];
    const named = /:\d+:\d+: (\w+)(:|$)/.exec(first);
    error = result.status !== 1 ? `status ${result.status} ${result.signal || ''}: ${first}`
      : named && named[1] !== 'Uncaught' ? named[1] : 'thrown value';
  }
  return { output: result.stdout, error, stopped: result.status === 4 };
}

function firstDifference(a, b) {
  const left = a.split('\n'), right = b.split('\n');
  const at = left.findIndex((text, i) => text !== right[i]);
  return `line ${at + 1}: ${JSON.stringify(left[at])} but node ${JSON.stringify(right[at])}`;
}

const [program, ...paths] = process.argv.slice(2);
const files = paths.flatMap(path => statSync(path).isDirectory()
  ? readdirSync(path).filter(name => name.endsWith('.js')).map(name => join(path, name)) : [path]);
let failed = 0, stopped = 0;
for (const file of files) {
  const wanted = inNode(file);
  for (const command of ['run', 'interpret']) {
    const got = inJsteps(program, command, file);
    if (got.stopped) {
      stopped++;
      console.log(`${file} (${command}): ${got.error}`);
    } else if (got.output !== wanted.output) {
      failed++;
      console.log(`${file} (${command}): ${firstDifference(got.output, wanted.output)}`);
    } else if (got.error !== wanted.error) {
      failed++;
      console.log(`${file} (${command}): ended with '${got.error}' but node with '${wanted.error}'`);
    }
  }
}
console.log(`${files.length} programs, ${failed} differences, ${stopped} runs stopped by a limit`);
process.exit(failed || stopped > files.length / 100 || files.length === 0 ? 1 : 0);
