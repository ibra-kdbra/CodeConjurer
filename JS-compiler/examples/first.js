// The program that the README follows through all steps.
function average(list) {
  let sum = 0;
  for (const n of list) sum += n;
  return sum / list.length;
}
console.log('average:', average([3, 4, 8]));
