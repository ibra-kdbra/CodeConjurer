// Evaluates arithmetic given as text: tokens, then one function per level of binding.
function tokensOf(text) {
  const tokens = [];
  for (let at = 0; at < text.length;) {
    const c = text[at];
    if (c === ' ') { at++; continue; }
    if ('0123456789.'.includes(c)) {
      let end = at;
      while (end < text.length && '0123456789.'.includes(text[end])) end++;
      tokens.push(Number(text.slice(at, end)));
      at = end;
    } else if ('+-*/()'.includes(c)) {
      tokens.push(c);
      at++;
    } else {
      throw new SyntaxError(`unexpected '${c}' at ${at}`);
    }
  }
  return tokens;
}

function evaluate(text) {
  const tokens = tokensOf(text);
  let at = 0;
  const accept = wanted => tokens[at] === wanted && ++at > 0;

  function sum() {
    let value = product();
    for (;;) {
      if (accept('+')) value += product();
      else if (accept('-')) value -= product();
      else return value;
    }
  }
  function product() {
    let value = operand();
    for (;;) {
      if (accept('*')) value *= operand();
      else if (accept('/')) value /= operand();
      else return value;
    }
  }
  function operand() {
    if (accept('-')) return -operand();
    if (accept('(')) {
      const value = sum();
      if (!accept(')')) throw new SyntaxError("missing ')'");
      return value;
    }
    if (typeof tokens[at] !== 'number') throw new SyntaxError('a number is missing');
    return tokens[at++];
  }

  const value = sum();
  if (at < tokens.length) throw new SyntaxError(`unexpected '${tokens[at]}'`);
  return value;
}

for (const text of ['1 + 2 * 3', '(1 + 2) * 3', '-(4 - 10) / 4', '2 * (3 + 4', '7 # 2']) {
  try {
    console.log(text, '=', evaluate(text));
  } catch (e) {
    console.log(text, '->', e.message);
  }
}
