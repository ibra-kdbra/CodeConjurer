The rules and the steps are in [CONTRIBUTING.md](https://github.com/ibra-kdbra/CodeConjurer/blob/main/CONTRIBUTING.md) in the repository. In short:

1. Fork the repository, clone your fork and make a branch.
2. Build and test the project you work on: `./conjure test <project>`. The packages it needs: `./conjure deps <project>`.
3. Change it, with a test that fails without your change.
4. Run what CI runs: `./conjure test <project> --compiler clang`, `./conjure test <project> --sanitize address,undefined` and `./conjure check`.
5. Open a pull request that says what changes and why.

**Not sure whether something fits?** [Ask](https://github.com/ibra-kdbra/CodeConjurer/issues/new?template=question.md) before you spend time on it.

**Found a fault?** A [bug report](https://github.com/ibra-kdbra/CodeConjurer/issues/new?template=bug_report.md) with the exact input, the output you got and the output you expected can be solved fastest. Report security problems [in private](https://github.com/ibra-kdbra/CodeConjurer/security/advisories/new).
