// Places eight queens on a chess board so that none attacks another one.
const size = 8;
const columns = [];
let solutions = 0;
let first;

function isFree(row, column) {
  return columns.every((other, i) => other !== column && Math.abs(other - column) !== row - i);
}

function place(row) {
  if (row === size) {
    solutions++;
    first ??= columns.map(c => '.'.repeat(c) + 'Q' + '.'.repeat(size - 1 - c));
    return;
  }
  for (let column = 0; column < size; column++) {
    if (!isFree(row, column)) continue;
    columns.push(column);
    place(row + 1);
    columns.pop();
  }
}

place(0);
console.log(first.join('\n'));
console.log(solutions, 'solutions');
