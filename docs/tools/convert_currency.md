# convert_currency

Converts an amount from one currency to another at a current exchange rate.

## When the model uses it

"How much is 20 euros in pounds", "convert 35 dollars to euros", "how much is 500 quid in euros", "how much is fifty
bucks in euros", "what's the exchange rate between the euro and the dollar", "wie viel sind 50 euro in pfund".

The prompt's trust rules (`src/agent/prompt.cpp`) say: "Money between currencies: convert_currency, then calculator for
any further sum." So a compound request is two steps: "how much is 85 euros in pounds and split that between three
people" and "the bill is 64 euros, add a 15 percent tip and tell me what that is in pounds" convert with this tool and
do the rest with [calculator](calculator.md). "How much is 200 dollars in euros and in yen" is two calls of this tool.

Its neighbours:

- **[calculator](calculator.md)** for sums, percentages and unit conversions; never for the rate itself.
- **[stock_price](stock_price.md)** for a cryptocurrency: "what's the price of bitcoin" and "how much is one ethereum
  worth" go there (a ticker such as `BTC-USD`), not here.
- **[web_search](web_search.md)** for anything about money that is not a rate (fees, a bank's opening hours).

## What the model reads

The description: "Convert an amount between currencies using a current exchange rate."

| Parameter | Type | What it is for |
|---|---|---|
| `amount` | number | the amount to convert |
| `from` | text | "3-letter code of the source currency, e.g. EUR" |
| `to` | text | "3-letter code of the target currency, e.g. GBP" |

All three are listed as required. It takes no `say`: the result holds the figure the answer is about, which the model
has not seen until the call returns. Always offered; no holding sentence.

## How it works

`t_currency` in `src/agent/tools/convert_currency.cpp`:

1. `amount` defaults to 1 when it is left out (the runner does not enforce `required`), which suits "what's the rate";
   text that is not a number is refused.
2. `from` and `to` are put in capitals and must then be exactly three letters A to Z. The code goes into the
   service's address, so nothing else is let through.
3. One read, through `fetch_json` ([web reads](README.md#web-reads)): `https://open.er-api.com/v6/latest/<FROM>`, the
   rates of every currency against `from`. The defaults apply: a GET, sent once more after a failure on the way, all
   inside 20 seconds; ESC cancels it.
4. The answer must say `"result": "success"` and hold a number for `to` among its `rates`; otherwise the tool fails.
5. The result is the amount times the rate, written with two decimals from 100 up and four significant digits below
   (`fmt_money`), and the date the service last updated its rates.

Nothing is written to disk. No card: result cards are for the weather and share prices only (ZB-126).

## Results and errors

```json
{"amount":85,"from":"EUR","rate":0.8571,"rate_date":"Fri, 04 Dec 2026","result":"72.85 GBP","to":"GBP"}
```

`rate_date` is the first 16 characters of the service's `time_last_update_utc`: the service updates once a day, and
the model can say how fresh the rate is when it matters.

Errors ([failures](README.md#failures)):

- "amount must be a number, such as 25 or 12.50" (the runner's own check usually answers first).
- "from and to must be 3-letter currency codes such as GBP, EUR, JPY": a name ("pounds") instead of a code.
- "no exchange rate available for EUR to XYZ; check both are real currency codes": the service answered without that
  rate.
- What `fetch_json` reports: "no internet connection", a timeout, or "the service answered with an error (HTTP n)"
  with the start of its words.

## Safety and privacy

Nothing beyond the shared rules. The service is sent only the source currency's code, in its address (`t_currency`):
never the amount, the target or anything about the user. It needs no account (README, What it can do).

## Tests

Offline: `tests/sim/tools_cli.py`, `no_real_web` (a scripted model's call reaches the stand-in web, never the real
service) and `network_pin` (in a test run a read for the real host is refused inside the app before it leaves). The
tool's own rules (three letters, a missing rate) have no offline test of their own; the live case
`currency_missing_rate` and the scorer's tests (`tests/agent/scorer_test.py`) cover the missing rate.

Live, every rate served by the stand-in web (`tests/mocks/fake_web.py`, rates drawn from the seed), and a check of
an answer works out the right figure from the rate the tool returned, never from a figure written into the case: the scored
set's `currency_split` (a third of the converted amount), `multi_currency` (two calls, euros and yen), `multi_tip`
(the tip then the conversion), `followup_convert` ("and in dollars" keeps 40), `asr_slang` ("fifty bucks": 50 USD)
and `currency_missing_rate` (fixture `rates_missing`: the answer says it could not get the rate). The suite's tag
`currency` (24 cases, in English, German and Dutch).

## Decisions and lessons

- **The rate from the service, the arithmetic in code.** "Do no date or number work in your head" is a trust rule of
  the prompt: the model converts with this tool and does any further sum with the calculator. The live checks of a
  split, a tip and two currencies hold the answer to the rate the tool returned, within rounding.
- **Three letters only.** The code is part of the address it reads, so anything but three capital letters is refused
  before a request is made, with an example of what to send.
- **A free service with no key.** Weather, currency and share prices use free public services that need no account
  (README), so the tool works without any setting.
- **No card.** Result cards were scoped to the weather and share prices (ZB-126); a conversion is one figure, which the
  answer already says.

## Porting notes

The tool is a thin wrapper round one JSON read and carries over as it is. Whatever service a port uses, keep the code
check before the address is built and the rate's date in the result.
