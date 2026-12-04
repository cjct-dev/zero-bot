# date_info

Exact calendar facts about one date: its weekday, and how many days (and weeks) it lies from today. It answers "how
many days until Christmas" and "what day of the week is the 3rd of March next year" with figures worked out in code.

## When the model uses it

For every "how many days until", "how long ago", "what day of the week is" and "what is the date N days from now"
question, as its description lists them: "how many days until Halloween", "what day of the week was the 4th of July
1976", "what's the date 100 days from now" (`add_days` 100, no date), "how many weeks until Christmas". The system
prompt (`trust_rules` in `src/agent/prompt.cpp`) says the same: "Days until or since a date, the weekday of a date
further off than the list below, a date some days away: date_info."

What does not need it:

- **The coming two weeks.** The prompt lists today and the next 13 days with their weekdays (`coming_days`), so "next
  Friday" or "what's the date on Tuesday" is read from there.
- **A date the user gave in numbers**, where the words round it show it is a date ("on 3/4", or any date with a year,
  "4/7/1976"). It arrives already spelt out in the message, "on 3/4 (Saturday 3 April 2027)", in the user's date order
  with its year and weekday (`util::spell_numeric_dates` in `src/core/util.cpp`, the `date_spelling` control).
- **Today's date and weekday**, which the newest message's time stamp carries.
- **Settled facts about the calendar** ("is 2028 a leap year", "how many days are there in February 2028"): in every
  release run below these were answered in words, and passed.

Its neighbours: sums go to [calculator](calculator.md), whose description says "Not for dates (use date_info)"; a
birthday or an age goes to the calendar (`calendar_list`, see [calendar_add](calendar_add.md)), whose results carry
the age already worked out; [run_python](run_python.md) is there for date work this tool cannot do.

## What the model reads

The description names the questions above and ends with the reason: "counting days in your head goes wrong".

| Parameter | Type | What it is for |
|---|---|---|
| `date` | text | The date as `YYYY-MM-DD`, "e.g. the coming 25 December for Christmas". Omit for today. |
| `add_days` | number | Optional: move this many days on from the date first (negative for back). |

Neither is required. The `date` example tells the model to choose the year itself (the prompt adds that a date without
a year means its next time round). It takes no `say`, is always offered, its schema is fixed, and it has no holding
sentence and adds no card. While it runs the screen shows "Checking the date".

## How it works

`t_date_info` in `src/agent/tools/date_info.cpp`:

1. Reads today's date in the app's time zone (`util::format_time`, so [set_timezone](set_timezone.md) changes what
   "today" is).
2. Parses `date` with `parse_day`: three numbers, a year from 1 to 9999, and a day that exists. The check is a round
   trip: the date is turned into a day number and back, and must come out the same, so 31 February is refused instead
   of becoming 3 March.
3. Adds `add_days`, rounded to the nearest whole day.
4. Writes both dates and the span between them.

All arithmetic is on whole days: `days_from_civil` and `civil_from_days` convert between a date and a count of days
since 1 January 1970 (on the Gregorian calendar, extended backwards), and the weekday is that count modulo 7. No time
zone or daylight saving enters the sum, so a day with a clock change cannot make a span one short.

No file, no network, no lock beyond the one `format_time` takes for the zone; it runs on the agent's worker thread and
returns at once.

## Results and errors

A result is a JSON object (keys in alphabetical order, as the JSON library writes them). Asked on Friday 4 December 2026
about `2026-12-25`:

```json
{"date":"Friday 25 December 2026 (2026-12-25)","days_from_today":"21 days (3 weeks) from today","today":"Friday 4 December 2026 (2026-12-04)"}
```

`days_from_today` reads `0 (it is today)`, `1 day ago`, `9 days from today`, and from 14 days on gives weeks too:
`100 days (14 weeks and 2 days) from today`. Both dates carry the weekday, the month as a word and the ISO form, so the
answer can be read off rather than worked out.

| Sent | What the model reads |
|---|---|
| a date that does not exist, or another form (`2027-02-29`, `25/12/2026`) | `ERROR: date must be a real date written like 2026-03-14; '2027-02-29' is not one` |
| a date sent as a number (`20271225`) | the same: it is read as its digits, then refused |
| `add_days` that is not a number (`"soon"`, `"0x10"`, `"nan"`) | the runner's `ERROR: add_days must be a number, such as 5; 'soon' is not one` |
| `add_days` beyond a million either way (`1e300`) | `ERROR: add_days must be within a million days either way` |

`add_days` sent as text that is a number as a whole (`" 7 "`) is taken; empty text counts as not given
([argument checks](README.md#argument-checks)).

## Safety and privacy

Nothing beyond the shared rules. It reads and writes nothing, and its only input from outside the model is the clock.

## Tests

Offline:

- `tests/sim/tools_cli.py`, the "dates" block of `run_all`: a leap day minus 365 days, 29 February 2027 refused, a date
  sent as a number refused (not read as today), `1e300` refused (it crashed the app), `"nan"` and `"soon"` refused; and
  among the runner's checks, `"0x10"` refused and `" 7 "` taken.
- `tests/sim/agent_loop_test.py` uses it as the loop's offline tool: in fast mode, a draft "Christmas is in 40
  days." sent back by the second look, the tool called, and the answer taken from after it
  (`fast_second_look_calls_tool`); "done" after a call for 31 February withdrawn by the claim guard (`claims_done`);
  each turn's call recorded once.
- `tests/unit/tools_test.cpp`, `test_dates`, covers `util::parse_local`, which the other date tools use; this tool has
  its own parser.

Live:

- Scored set (`tests/agent/agent_eval.py`): `python` ("how many days until christmas": the answer must say the number,
  worked out when the case runs) and `date_weekday` ("what day of the week is the 3rd of march next year"). Neither
  requires the tool: they judge the answer.
- Suite (`tests/agent/suite/generate.py`): tag `date`, 22 cases: days until a holiday, weeks until Christmas, the
  weekday of a date this year, next year or in 1976, the date in 14, 30 and 100 days, the leap-year questions, `uk` and
  `us` phrasings, speech slips (`asr`), a follow-up ("and until new year") and a request with a sum in it.
- In the two 0.7.0 release runs (30 November 2026) the `date` cases called date_info in 40 of 44 runs on the everyday
  seed (twice beside the calculator) and in 40 of 44 on the held-out seed; each time the 4 others were the leap-year
  and February questions, answered in words. Every run passed but one, on the held-out seed of the first run:
  `date-003`, "how many days until halloween", asked on 30 November (below). The scored `python` and `date_weekday`
  cases called it and passed in all four runs (both runs, both seeds). The pooled release gate, on the everyday seed,
  measured 100% for the tag.

## Decisions and lessons

- **Do the work in code and hand the model the answer** (AGENTS.md section 8). The tool came in with the second look
  and the prompt's trust rules ("Tune the agent loop for trustworthy fast replies", 17 November 2026): with reasoning
  off, about 2 s faster, the model was wrong about a fifth of the time until those went in. The same change put the
  coming days in the prompt, so that near weekdays need no call at all. The weekday slip the calendar tools now refuse
  (`weekday_slip`: "every Tuesday" saved on a Monday, six runs in six) is the same failure in another tool.
- **The second look names it.** In fast mode a draft that "gives the result of counting days or finding the weekday of
  a date" is sent back for a tool call (`kSecondLook` in `src/agent/guards.cpp`).
- **Whole days, not seconds.** Counting 86,400-second steps from now goes one short or over across a clock change; a
  day number from the date alone does not.
- **Refuse what would crash or mislead** (the review of every tool with hostile arguments, ZB-030, 18 November 2026):
  `add_days` of `1e300` or `"nan"` crashed the app, because converting a double that is not finite or not in range to
  an integer is undefined; numbers are now checked finite by the runner and capped by the tool before they become
  whole days. A date sent as a number was read as no date, which meant today, a confident wrong answer; text arguments
  now take a number as its digits, so it is refused as a date.
- **The answer spelt out.** The result gives the span in days and in weeks, and each date with its weekday and month
  as words, because a figure the model has to convert is a figure it can get wrong.
- **The year is still the model's to choose.** The description's example ("the coming 25 December") and the prompt
  say a date without a year means its next time round, but in the one failure above the model sent this year's 31
  October on 30 November, read "30 days ago", and worked out the next Halloween in its head: "about 336 days" (it was
  335). One run in 88 of the `date` cases. The tool cannot catch it: it does not know whether "until" or "ago" was
  asked, and the result said plainly that the date had passed.

## Porting notes

Everything here carries over: about 90 lines with no dependency beyond the clock. Keep "today" in the user's own zone
and the arithmetic on dates, not on timestamps.
