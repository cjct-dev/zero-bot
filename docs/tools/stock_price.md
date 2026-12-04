# stock_price

The latest price of a share, an index, a fund or a cryptocurrency, with its change and the day's range, by ticker or
by company name. The price also shows as a card in the chat after the answer.

## When the model uses it

"How's the Apple share price doing", "what's Tesla stock at", "how's the FTSE doing today", "what's the Nasdaq at",
"how is Rolls-Royce doing on the stock market", "what's the price of bitcoin", "how much is one ethereum worth".

Its neighbours:

- **[convert_currency](convert_currency.md)** for money between national currencies; a cryptocurrency's price is
  this tool's (`BTC-USD`).
- **[web_search](web_search.md)** for news about a company, results, or why a price moved: this tool gives figures
  only.

## What the model reads

The description: "Latest price for a share, index, fund or cryptocurrency, with the day's change and range."

| Parameter | Type | What it is for |
|---|---|---|
| `symbol` | text | "A ticker (AAPL, RR.L, ^FTSE, BTC-USD) or a company name ("Rolls-Royce")" |

The examples show the forms the service knows: a London listing with `.L`, an index with `^`, a coin against a
currency with `-`. No `say` (the price is what the answer is about); always offered; no holding sentence.

## How it works

`t_stock` in `src/agent/tools/stock_price.cpp`:

1. The symbol is trimmed and cut to 80 bytes. If it does not look like a ticker (more than 8 characters, a space, or
   anything but capitals, digits and `.`, `-`, `^`, `=`), it is looked up by name first:
   `https://query1.finance.yahoo.com/v1/finance/search?quotesCount=3&newsCount=0&q=<name>`, and the first quote's
   symbol and name are taken. So "apple" in lower case is a name, and "AAPL" a ticker.
2. The price: `https://query1.finance.yahoo.com/v8/finance/chart/<symbol>?range=5d&interval=1d`, whose `meta` holds the
   latest price, the day's high and low, the year's, the currency and the time of the price.
3. Both reads go through `fetch_json` ([web reads](README.md#web-reads)) with `Accept: application/json`: a GET, sent
   once more after a failure on the way, inside 20 seconds each; ESC cancels.
4. The change: the service's own change for the day when it gives one (`change_percent_today`); otherwise the change
   from the close before the five days the chart covers, named `change_percent_5_days` so that the model cannot take
   it for today's. Both are rounded to two decimals.
5. A price in pence (currency `GBp`, as London prices are quoted) gets `"note": "price is in pence"`.
6. The card ([cards](README.md#cards)), from the very figures of the result (`share_card`): the name, the price as
   quoted (pence with a `p`), the change with ▲ green or ▼ red (`tone`), "today" or "in 5 days", the time of the
   price ("at 16:00" today, "Fri 16:00" this week, else the day) and the day's range. The shares of one request join
   one card per kind of change (`group` "Shares" or "Shares, 5-day change"), a row each; the same symbol asked again
   replaces its row. A price is written with thousands grouped and two decimals, none from 1,000 up, and four
   significant digits under 1, so that a coin worth 0.0000245 is not shown as 0.0000.

Nothing is written to disk.

## Results and errors

```json
{"as_of":"2026-12-03 21:00","change_percent_today":1.24,"currency":"USD","day_high":233.1,"day_low":229.8,"exchange":"NasdaqGS","name":"Apple Inc.","price":231.4,"symbol":"AAPL","year_high":260.1,"year_low":164.08}
```

`as_of` is in the device's local time. A figure the service leaves out reads 0.

Errors ([failures](README.md#failures)):

- "symbol (a ticker or company name) is required".
- "no listed company or fund found for 'Acme Widgets'": the name search found nothing.
- "no ticker found for that name": its first match carried no symbol.
- "no price data for 'ZZZZ'; check the ticker": the chart's answer has no price.
- What `fetch_json` reports: no connection, a timeout, or "the service answered with an error (HTTP n)" with the start
  of its words.

A call that fails adds no card: `tools::run` puts back the request's cards as they were.

## Safety and privacy

The service is sent the ticker or the name, nothing else (`t_stock`). The share's symbol, name and exchange come
from the network and are cleaned and capped before the model reads them (20, 100 and 60 bytes), as every name from a
web service is.

## Tests

Offline:

- `tests/sim/tools_cli.py`, `cards_match` and `share_card_matches`: for AAPL, Shell (by name), `^IXIC` and a coin
  worth a few hundred-thousandths from a server of the test's own, the card holds the result's own figures (the price
  as quoted, the change, its tone and group, the day's range); the coin's card keeps its digits ("0.00002453");
  `ZZZZ` fails and adds no card. `no_real_web`: "Rolls Royce" and "AAPL" go to the stand-in web, never the real
  service.
- `tests/unit/tools_test.cpp`, `test_cards` (shares join one card, a symbol replaces its row, another group is a card
  of its own) and `test_failed_call_no_card`.
- `--shots` (`App::shots_cards`): one share to ten in one card, each word whole and inside it (`card_fits`).
- `tests/tools/web_contract.py`, by hand before a release: the real service's answers still have every field the
  tool reads.

Live, prices served by the stand-in web: the scored set's `stock` (the answer gives the price the tool returned,
within half a per cent and at least 1, since a spoken price is rounded) and the suite's tag `stock` (10 cases: shares,
indices, coins).

## Decisions and lessons

- **A name is looked up in code.** People say "Rolls-Royce", not `RR.L`. The schema invites a name, and the tool turns
  it into a ticker with the service's own search rather than leaving the model to guess one.
- **Say what the figure is.** The service does not always give the day's change; the change worked out from the close
  five days earlier is named for what it is, in the result and on the card's heading, and a price in pence says so.
- **The card cannot disagree with the words** (ZB-126). It is filled from the result's own figures, after the answer,
  and nothing the model reads changed for it (the result, description and schema stayed byte for byte). Several shares
  share one card because a request can name many ("+N more in the answer" past eight). The independent review of the
  cards found that a coin's price lost its digits on the card; under 1 it now keeps four significant ones. A
  correction from the user drops the cards so far, so a card never shows what the user said no to.
- **A free service with no key** (README). Its shape is checked against the stand-in's by `web_contract.py` before each
  release, since a test run never reaches it.

## Porting notes

The name-then-ticker lookup and the named five-day change carry over to any price service. The card is this app's
(320 by 170 pixels, LVGL); the rule that it is built in code from the result's figures, never by the model, is the part
to keep.
