# How the tests were tested

A test is only worth something if it fails when the program is wrong. To check that, faults were put into the
source, one at a time, and the tests ran against each. The tables name such faults and tests that failed. Some
faults change nothing that a script could notice; they are explained at the end.

The tests ran without the four slowest ones (`Size.OfAFunctionDoesNotSlowExceptions`, `Size.OfNestedScopesDoesNotSlowNames`,
`Random.TokensEndWithADocumentedStatus`, `Random.BytesEndWithADocumentedStatus`), and a crash or an endless loop counts as a
failure. "Program" stands for `StoredProgram.GivesTheStoredOutputInAllWays` with a file of
[tests/programs](../tests/programs).

## Faults in reading source text

| Fault | Some of the tests that failed |
|---|---|
| operators of one level group from the right | `Syntax.FollowsTheRulesForMissingSemicolons`, program `basic_expressions` |
| `**` groups from the left | program `basic_expressions`, `Nesting.OfAThousandLevelsWorksAndMuchMoreIsReported` |
| `-1 ** 2` is accepted | `RefusedProgram.IsReportedBeforeAnythingRuns` |
| `a ?? b \|\| c` is accepted | `RefusedProgram.IsReportedBeforeAnythingRuns` |
| `for (async of list)` is accepted | `RefusedProgram.IsReportedBeforeAnythingRuns` |
| a line end in front of `=>` is accepted | `RefusedProgram.IsReportedBeforeAnythingRuns` |
| `\u{110000}` is accepted | `RefusedProgram.IsReportedBeforeAnythingRuns` |
| a line end in front of a postfix `++` is ignored | `Syntax.AcceptsWhatLooksLikeAnError`, program `basic_semicolons` |
| `return` takes its value from the next line | `Syntax.FollowsTheRulesForMissingSemicolons`, program `functions` |
| nesting is not limited by a number | `Nesting.OfAThousandLevelsWorksAndMuchMoreIsReported` |
| CR LF counts as two lines | `Messages.ShowTheRightLineWithAllLineEnds` |
| `{ let x; { var x; } }` is accepted | `RefusedProgram.IsReportedBeforeAnythingRuns` |
| names that are declared many scopes further out are bound to the wrong scope | `Behaviour.OfNamesInManyScopes` |
| the names of a pattern behind `catch` can be used before they have a value | program `scopes` |
| expressions of a pattern behind `catch` see the names of the block behind it | program `scopes` |
| the use of a variable before its declaration is not noticed | `Messages.DescribeTheOperand`, programs `basic_statements`, `scopes` |

## Faults in the meaning of programs

| Fault | Some of the tests that failed |
|---|---|
| all rounds of a loop share their variables (one fault for each engine) | `Behaviour.IsTheSameInAllWays`, programs `basic_statements`, `scopes` |
| the update of a loop works on the variable of the last round | `Behaviour.IsTheSameInAllWays`, programs `basic_statements`, `scopes` |
| `continue` leaves the loop | `Behaviour.IsTheSameInAllWays`, programs `basic_statements`, `control` |
| `finally` forgets why it was entered | `Behaviour.IsTheSameInAllWays`, programs `control`, `errors` |
| `finally` mixes up two ways out | program `control` |
| a `return` that `finally` has taken back still gives its value | program `control`, `Random.ValidProgramsAgreeInAllWays` |
| `for ... in` shows keys that were deleted meanwhile | programs `control`, `memory` |
| a default value also replaces `null` (one fault for each engine) | `Behaviour.IsTheSameInAllWays`, `Random.ValidProgramsAgreeInAllWays` |
| operands are converted from right to left | program `operands` |
| a variable is read after the right side has changed it | `Behaviour.IsTheSameInAllWays`, programs `assignments`, `scopes` |
| `5 < x` is turned into `x < 5` | program `operands` |
| "unless less" is taken for "greater or equal" | `Trace.ReportsStatementsAndInstructions`, program `operands` |
| `NaN` equals itself | programs `basic_library`, `control` |
| `null` equals `0` | programs `basic_conversions`, `library_random` |
| `-0 % x` gives `0` | programs `mathematics`, `operands` |
| wrong sign after a division by zero | programs `basic_numbers`, `mathematics` |
| `1 ** Infinity` gives `1` | program `basic_numbers` |
| shifts by more than 31 are not reduced | program `library_random` |
| frozen objects can be changed | programs `errors`, `json` |

## Faults in the library

| Fault | Some of the tests that failed |
|---|---|
| `sort` exchanges equal elements | program `arrays` |
| `join` leaves out inherited elements | `Memory.FollowsTheNumberOfElements` |
| `fill` always complains about a frozen array, also if there is nothing to write | program `array_corners` |
| `fill` gives a length to objects that are no arrays | program `array_corners` |
| `push` loses what lies behind the largest index | program `array_corners` |
| an object that becomes the length of an array is converted once instead of twice | program `array_corners` |
| the search for a long text forgets what it has compared | program `long_searches` |
| the search from the end begins one place too early, or gives the wrong place (two faults) | `Strings.AreSearchedInOneGo`, program `long_searches` |

## Faults in limits, files and messages

| Fault | Some of the tests that failed |
|---|---|
| the depth of calls is not checked | `CallDepth.IsReachedSafelyInAllForms`, `CommandLine.AppliesTheLimits` |
| one call more than allowed | `CallDepth.IsTheSameNumberInBothEngines` |
| the interpreter does not notice that the native stack is full | `CallDepth.IsBoundByTheNativeStackAsWell` |
| the memory limit is not applied | `CommandLine.AppliesTheLimits`, `Memory.IsLimited` |
| the memory of unfinished texts is not counted | `Memory.OfUnfinishedTextsCounts` |
| the arguments of `bind`, or the calls that an error remembers, are not counted (two faults) | `Memory.IsLimited`, `Memory.IsReleasedWhileTheScriptRuns` |
| the arguments of `bind`, or the calls that an error or another thrown value remembers, are counted for ever (three faults) | `Memory.IsReleasedWhileTheScriptRuns` |
| nothing is ever collected | `Memory.OfUnfinishedTextsCounts`, `Memory.IsReleasedWhileTheScriptRuns` |
| output before a limit is lost | `CommandLine.AppliesTheLimits` |
| failing writes are ignored | `CommandLine.NoticesFailingOutput`, `CommandLine.NoticesAClosedPipe` |
| the result may overwrite the input | `CommandLine.DoesNotOverwriteItsInput` |
| a guard covers one instruction too many, or is never closed (two faults) | `Assembly.GuardsCoverExactlyTheirRange`, `Assembly.GuardsCountInTheirOrder` |
| the last fitting guard counts instead of the first | `Assembly.GuardsCountInTheirOrder`, program `basic_statements` |
| a jump behind the last instruction is accepted | `Assembly.ReportsFaultsWithTheirPlace` |
| the registers of a call are not checked | `Assembly.ReportsFaultsWithTheirPlace` |
| the missing end of a function is accepted | `Assembly.ReportsFaultsWithTheirPlace` |
| bytes behind the end of a binary file are ignored | `Binary.ReportsFaultsWithTheirPlace` |
| sizes in a binary file are not compared with its length | `Binary.ReportsFaultsWithTheirPlace`, `Damaged.BinaryEndsWithADocumentedStatus` |
| constants are written in the order in which the compiler found them | `Behaviour.IsTheSameInAllWays` and many stored programs |
| the wrong calls are left out of a long list | `Messages.LeaveOutTheMiddleOfManyCalls` |

## Faults in the garbage collection

Here the fault is a missing line that marks something as still in use. Most of these faults are seen by
`StoredProgram.SurvivesConstantCollection`, which collects at every opportunity. The others need a script that throws
away parts of the library (`Memory.KeepsWhatTheLanguageItselfNeeds`, `Memory.KeepsThePrototypeOfFunctionsWithoutFunctions`),
a function that removes itself while it runs (`Assembly.KeepsTheRunningFunctionAndItsThis`), a full memory (`Memory.IsLimited`)
or random programs.

## Faults without an effect

- The running function and its `this` are marked by the interpreter (two places), and by the machine together with the new
  object of a constructor (three places). Whoever makes a call holds the same values until it ends, so no test failed when
  these lines were missing, neither one by one nor all lines of an engine at once.
- The prototype of all objects is also reachable through the prototypes of arrays, strings, numbers, truth values and errors,
  which are marked themselves.
