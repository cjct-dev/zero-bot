# calculator

Works out a sum the user asks for (a tip, a split, a percentage, a unit conversion) in code, so that the number
spoken is the one computed rather than one the chat model guessed.

## When the model uses it

For any arithmetic beyond a single easy step: "what's 17 and a half percent of 2,340", "split 96 pounds between 4
people", "what's 72 Fahrenheit in Celsius", "a pizza costs 18 pounds and there are 4 of us, how much each". The system
prompt (`trust_rules` in `src/agent/prompt.cpp`) says to do no number work in the head: "Sums, percentages, splits and
unit conversions: calculator". In fast mode the second look (`kSecondLook` in `src/agent/guards.cpp`) has the model
call a tool instead of speaking a draft that gives "the result ... of arithmetic that is more than one easy step".

Its neighbours:

- **Dates** go to [date_info](date_info.md): the description says "Not for dates (use date_info)".
- **Money between currencies** goes to `convert_currency` first, then to the calculator for any further sum ("85 euros
  in pounds, split three ways"), as the prompt says. See [convert_currency](convert_currency.md).
- **Anything beyond arithmetic** (several steps, text, a loop) goes to [run_python](run_python.md); every error the
  parser gives ends by saying so.
- **Facts** are not sums: "how many legs does a spider have" must not call it (the suite's `notool` cases).

A unit conversion's factor comes from the model: the calculator knows no units, only the arithmetic
(`(72-32)*5/9`).

## What the model reads

The description says it evaluates arithmetic exactly, that it is for every sum beyond single-digit arithmetic, and
lists what it supports: `+ - * / ^ %`, brackets, `sqrt`, `sin`, `cos`, `tan`, `ln`, `log`, `exp`, `abs`, `round`,
`min`, `max`, factorial (`5!`), `pi` and `e`. It ends with how to write a percentage of something: "'15% of 80' is
written 0.15*80".

| Parameter | Type | What it is for |
|---|---|---|
| `expression` | text, required | The expression, e.g. `"(84.50 + 12) * 1.125 / 4"` |

It takes no `say`: the model always reads the result and words the answer. It is always offered, its schema is
fixed, it has no holding sentence (it starts no process and makes no request) and adds no card. While it runs the
screen shows its label, "Calculating".

## How it works

`t_calculator` in `src/agent/tools/calculator.cpp` reads the expression and hands it to `calc::evaluate` in
`src/agent/calc.cpp`, a recursive-descent parser over doubles; `calc::format` writes the answer. No file, no network,
no thread of its own: it runs on the agent's worker thread and returns at once, so cancelling and the dry run do not
concern it.

What the parser takes beyond what the description lists:

- **Symbols people and models write:** `×`, `÷` and the minus sign `−` are read as `*`, `/` and `-`; a comma between
  two digits outside any brackets is a thousands separator (`1,234.5 * 2` is 2469). Inside brackets a comma separates a
  function's arguments.
- **Powers** with `^` or `**`, right-associative (`2^3^2` is 512), and binding tighter than a sign (`-2^2` is -4).
- **`%`** is a percent sign (divide by 100) unless an operand follows it, when it is the remainder: `50% * 80` is 40,
  `10 % 3` is 1.
- **More functions** than listed: `cbrt`, `asin`, `acos`, `atan`, `log10`, `log2`, `log(x, base)` (`log(x)` alone is
  base 10), `floor`, `ceil`, `round(x, places)`, `deg`, `rad`, `pow`, and the constant `tau`. Angles are in radians.
- **Factorial** of a whole number from 0 to 170 (`tgamma`), past which a double overflows.

The answer is a double: a whole number below 10^15 is written without decimals, anything else to ten significant
digits (`%.10g`), so `1/3` reads `0.3333333333` and floating-point noise (`0.1+0.2`) never reaches the model. "Exactly"
in the description means "not in the model's head", not exact arithmetic: `2^60` comes back as `1.152921505e+18`.

## Results and errors

A result is the number as text, nothing else: `27.140625`.

Every error is in the shared [failure shape](README.md#failures). A missing expression is `ERROR: expression is
required`; every other error is the parser's sentence followed by "For anything beyond arithmetic use run_python.":

| Sent | Error |
|---|---|
| `200 + 10%` | `'200 + 10%' is ambiguous: to add 10% write 200*1.1, or for 10% of it alone 200*0.1` |
| `84.50 - 12.5%` | `... to take off 12.5% write 84.50*0.875, or for 12.5% of it alone 84.50*0.125` |
| `15% of 80` | `'of' is not arithmetic: write '15% of 80' as 0.15*80, or 15/100*80` |
| `1/0`, `5 % 0` | `division by zero` |
| `sqrt(-1)`, `ln(0)` | `square root of a negative number`, `log of a non-positive number` |
| `171!`, `2.5!` | `factorial needs a whole number from 0 to 170` |
| `1e999` | `a number is too large or too small to work with` |
| a result that is not finite | `result is not a finite number` |
| more than 200 levels of brackets, signs or powers | `the expression is nested too deeply; split it into smaller steps` |
| a control character; a character beyond ASCII other than `×`, `÷` and `−` | `unexpected control character in the expression`, `unexpected character in the expression; use plain digits and + - * / ^ ( )` |
| an unknown word or function, a wrong number of arguments, a missing bracket | `unknown name 'x'`, `unknown function 'f'`, `sqrt takes 1 argument(s)`, `missing closing bracket` |

An expression sent as a number (`42`) is read as its digits; anything that is not text or a number is refused by the
runner before the tool runs ([argument checks](README.md#argument-checks)).

## Safety and privacy

Nothing beyond the shared rules. It reads nothing and writes nothing. Hostile input is refused with a sentence rather
than crashing the app: nesting is capped, numbers out of a double's range are refused, and the result is never
converted to an integer type.

## Tests

Offline:

- `tests/unit/tools_test.cpp`, `test_calculator`: the description's example, powers and signs, remainder against
  percent, the thousands separator, 50,000 brackets, 50,000 minus signs and 30,000 powers refused while 90 levels
  still work, a percentage added or taken off (with and without brackets round the base) and "15% of 80", `1e999`, a
  control character, division by zero.
- `tests/sim/tools_cli.py`, the "calculator" block of `run_all`: the same through the `cli` build's `--tool`,
  with a number for the expression and an escape sequence. The calculator is also the runner's test subject there
  (arguments that are not JSON, a list instead of an object, a call cut short, a list for text, arguments nested 32
  deep).
- `tests/sim/selfheal_chat_e2e.py` and `tests/sim/agent_loop_test.py` use it as an offline tool for the loop's own
  behaviour (the service failing before and after a tool, a call sent as broken JSON, a sum asked beside a smart-home
  question).

Live:

- Scored set (`tests/agent/agent_eval.py`): `calc` ("whats 17 and a half percent of 2340", 409.5), `units` ("whats
  72 fahrenheit in celsius", 22.2), and the money cases that need a sum after `convert_currency` (`currency_split`,
  `multi_tip`). The checks judge the number in the answer, not the route.
- Suite (`tests/agent/suite/generate.py`): tag `calc`, 36 cases in all: sums, percentages, splits, tax and tips (with
  `uk` and `us` variants and speech slips, `asr`), two follow-ups ("and 20 percent") and three in other languages. The
  generator's heading says what counts: "calculator, Python or in words: all right". The neighbours that must not call
  it are the `notool` facts.
- In the two 0.7.0 release runs (30 November 2026), on the everyday seed, the suite's `calc` cases called the
  calculator in 63 of 72 runs. The other 9 were answered in words: the square root of 144, seconds in a day and a
  journey time (twice each), and four unit conversions, one of which failed (5 gallons in litres, from memory, in the
  first run). On the held-out seed it was called in 61 of 72 runs, and every run passed. The scored `calc` and `units`
  cases called it and passed in all four runs (both runs, both seeds). The pooled release gate, on the everyday seed,
  measured 99.2% for the tag.

## Decisions and lessons

- **A parser in the app, not the sandbox.** A sum needs no process: starting the Python sandbox costs at least 168 ms
  on the device (149 ms to start `python3` and 19 ms for `bwrap`, each measured warm doing nothing else), the
  calculator nothing. Its errors
  can also say exactly what to write instead, which a Python traceback does not.
- **Recursive parsers need a depth limit** (AGENTS.md section 8). The review of every tool with hostile arguments
  (ZB-030, 18 November 2026) found that about 20,000 nested brackets overflowed the stack and ended the whole app. Each
  bracket, sign and power now goes one level deeper through a guard (`Parser::Deeper`), refused past 200.
- **A confident wrong answer is worse than an error.** `200 + 10%` computes 200.1, which, asked for a tip, is a wrong
  number said with confidence. Since ZB-030 an added or subtracted bare percentage is refused, and the error spells out
  both readings with the base already filled in, so the model can send the form it meant. "15% of 80" is refused the
  same way (and the description shows the form), because "of" is no operator.
- **Unit conversions are listed** in the description and the prompt although the calculator knows no units: the model
  supplies the factor and the calculator the arithmetic, the part the prompt keeps out of the model's head.
- **The scorer judges the answer, not the route.** A one-step sum answered in words is fine, so the live cases accept
  the calculator, Python or none; the second look catches a draft whose arithmetic was more than one easy step.

## Porting notes

The parser is about 280 lines of portable C++ with no dependencies; any language's own expression parser will do as
long as it keeps the three rules that came from testing: cap the nesting, refuse a bare added percentage with both
readings, and round the output so floating-point noise is not read aloud.
