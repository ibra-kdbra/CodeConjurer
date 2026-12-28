# Contributing to CodeConjurer 🧙‍♂️

Bug reports, ideas, better explanations and code are all welcome.

## Report and propose

| What | Where | What helps most |
|---|---|---|
| a fault | [bug report](../../issues/new?template=bug_report.md) | the exact input, what you got, what you expected, system and compiler |
| an idea for a project | [feature request](../../issues/new?template=feature_request.md) | what you want to do with it |
| a new project | [project proposal](../../issues/new?template=new_project_proposal.md) | what it is for and which libraries it needs |
| a question | [question](../../issues/new?template=question.md) | what you have tried |
| a security problem | [private report](../../security/advisories/new), see [SECURITY.md](SECURITY.md) | please not in a public issue |

## Change something

You need a compiler for C++17 (some projects need C++20), CMake 3.16 or newer and Python 3 for the tool of this repository. On Ubuntu 24.04:

1. Fork the repository on GitHub, then clone your fork and make a branch:

   ```bash
   git clone https://github.com/YOUR_USERNAME/CodeConjurer.git
   cd CodeConjurer
   git checkout -b fix/what-it-is-about
   ```

2. Build and test the project before you change it:

   ```bash
   sudo apt install $(./conjure deps ProjectName)
   ./conjure test ProjectName
   ```

3. Make the change, with a test that fails without it. Update the README of the project if its behaviour changes.

4. Run what CI runs:

   ```bash
   ./conjure test ProjectName --compiler clang
   ./conjure test ProjectName --sanitize address,undefined
   ./conjure check
   ```

5. Commit with a prefix that tells the kind of change, for example `fix(Hangman): count a repeated letter once`. The prefixes are `feat`, `fix`, `docs`, `refactor`, `test` and `chore`.

6. Push the branch and open a pull request that says what changes and why, with `Closes #<number>` if there is an issue.

## Code

- Keep the style of the project you change. Names tell what something is; comments tell why.
- Resources belong to objects (RAII); what is not changed is `const`.
- Input from outside is checked, and a wrong one gets a message that says what is wrong and where.
- No warnings with `-Wall -Wextra`, with GCC and Clang.
- New code comes under the [MIT license](LICENSE), so contribute only what you have written yourself. The same is true for pictures, sounds and data. Libraries come from the system and are not copied into the repository.

## Add a project

1. Make a directory with the sources and a `README.md`: what it is, how to build it, how to use it, what its limits are.
2. Prefer CMake, with a library for the logic, thin programs on top, and tests registered with CTest. Graphical parts are optional, so that the rest builds everywhere.
3. Describe it in [`scripts/projects.json`](./scripts/projects.json). `./conjure`, CI and the generated tables read that file.
4. Add a section with a short example to the main `README.md`, then run `python3 scripts/order.py`. It updates the lists and the wiki.

## Behaviour

Be friendly and patient. The [Code of Conduct](CODE_OF_CONDUCT.md) applies everywhere in this repository.
