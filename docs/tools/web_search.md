# web_search

Looks something up on the web for details that change or are easy to misremember: opening hours, prices, timetables,
news, results, who holds a post now. It asks the search services the user has set up (Tavily, the Brave Search API,
or both), in the user's order, and hands the model one short answer of the same shape whichever service gave it.

## When the model uses it

- "What time does the Louvre open on Sundays?", "is the British Museum open on Mondays?", "how much is a ticket to the
  top of the Eiffel Tower?", "who won the last Formula One race?", "are there any train strikes this week?", "when is
  the Canva IPO, and what time is that UK time?".
- The system prompt backs the description: "Details that change or are easy to misremember come from web_search, not
  from memory, even when you feel sure ... If you cannot look something up, say so, and if you answer from memory
  anyway say it may be out of date." In fast mode the second look sends a draft that "states from memory ... opening
  hours or days, prices, news, results, anything recent or changeable" back to call a tool.

Its neighbours, which must not search:

- Settled knowledge and phrases: "what's the capital of Portugal", "how do you say thank you in Japanese", "what time
  is it" (41 suite cases must not search).
- The tools that own a kind of live figure: [weather](weather.md), [convert_currency](convert_currency.md),
  [stock_price](stock_price.md), [world_time](world_time.md).
- [look](look.md): what is in front of the user, not what is on the web.

## What the model reads

The description: "Search the web. Always use it for details that change or are easy to misremember: opening hours and
days, ticket prices, timetables, travel rules, news, sports results, who currently holds a post, anything recent. Not
needed for settled general knowledge. Returns a short summary and source snippets."

| Parameter | Type | What it is for |
|---|---|---|
| `query` | string, required | "A specific search query including place names and dates where relevant" |

No `say`: the answer is in the result, so the model always reads it.

**Offered only when set up.** `Tool::offered` is `search::configured(Settings::get())` (`src/agent/search/search.cpp`):
at least one entry of the user's list of services is switched on, of a kind this version knows, and has a key. A tool
that can only fail would be a wasted round trip, so without one it is not offered and the prompt says "Web search: not
set up, so you cannot look anything up. Say so when it matters, and say that an answer from memory may be out of
date." With one, the prompt says "Web search: available". Whether a service has allowance left, or took its key, never
changes this: both may change in the middle of a conversation, and the system prompt and tool list must stay byte for
byte the same so that the AI service can reuse its cached prefix.

**Holding sentence.** "Let me look that up." ([holding sentence](README.md#holding-sentence)), said in a spoken
request as the call starts, once, while nothing of the answer has been said.

## How it works

`t_web_search` in `src/agent/tools/web_search.cpp` is thin: an empty query is refused, a query holding a card or ID
number is refused before anything is sent ([sensitive numbers](README.md#sensitive-numbers)), and the rest is
`search::run` (`src/agent/search/`). The layer:

| File | What it does |
|---|---|
| `search.h`, `search.cpp` | which service answers, the failover, what the model reads, the cache, how each service stands for the settings page |
| `usage.h`, `usage.cpp` | the allowance file: searches counted per service and per day, what each service said is left, spent allowances, the daily cap |
| `provider.h` | the contract every service implements |
| `providers/tavily.cpp`, `providers/brave.cpp`, `providers/registry.cpp` | one file and one registry line per service |

**One search, step by step** (`search::run`, `Search::run`):

1. The services set up, in the user's order (`Settings::search`): the first entry of each kind, switched on, with a
   key. None: one `ERROR`.
2. The cache: the same query (in other capitals or spacing) answered in the last ten minutes is answered again, with no
   service asked and no search counted.
3. The daily cap: past 100 searches today (`usage::kDailyCap`), one `ERROR` until the next day.
4. The order (`Search::order`): a service whose key stands refused, or whose allowance is spent, is passed over; one
   resting after failures goes last. The order never changes by itself.
5. Each service in turn. Just before it is sent it is looked at again (`still_set_up`): one switched off, given another
   key, removed, refused or found spent while another was asked is not sent. Its time (`budget`): the first of several
   gets 5 s of the search's 8; any other, what is left; none is started with less than 1 s left. When another service
   could answer, each is sent once (a resend costs the user's wait, and the next service is the better try); a service
   alone may be sent twice.
6. Its answer (`Outcome`): one with results or a summary ends the search. One that found nothing is followed by the
   next service once; if that too brings no answer, the empty one stands. A refused key, no answer, a slow answer, the
   service's own trouble or a garbled answer: the next service at once.
7. What was learnt is kept (`Search::note`): a refused key is marked in the settings and never sent again until it is
   typed again, even by a later run; a spent allowance is passed over until it comes back (when the service says, else
   for six hours), also after a restart; two failures in a row rest a service for two minutes.
8. When no service answered: one `ERROR` sentence of the app's own. The allowance file is saved once the search is done.

**What each answer means** (`outcome_of` in `search.cpp`, then each provider's own codes): only a 401, or the
service's own word for it, is a refused key; a bare 403 is a failure, since a firewall, a proxy or a country block
answers 403 too and a refusal is kept until the key is typed again. 402 is a spent allowance. Any other 3xx, 4xx or
5xx is the service's trouble. A timeout after the request went out is slow; before it, unreachable. A success whose
body is not JSON of the service's shape, or is past 512 kB, is garbled. A status stands whatever then happens to its
body (a 401 cut short is still a refusal).

**The two services:**

- **Tavily** (`providers/tavily.cpp`): a POST with the key as a bearer token, a basic search (one credit) with the
  service's own short answer and five results. Statuses 432 and 433 mean the plan's or the key's allowance is spent.
  It also has a usage request that costs nothing, which only the settings page's button sends ("Ask Tavily what is
  left", at most once a minute; `--search-status` does the same), never a search.
- **Brave** (`providers/brave.cpp`): a GET with the key in its `X-Subscription-Token` header, five web results and no
  summary. Its descriptions are HTML: tags are removed and entities decoded. A 422 with `SUBSCRIPTION_TOKEN_INVALID` (or
  a 401) is a refused key; a 429 with `QUOTA_LIMITED`, or whose month's window says 0 left, is a spent month, and
  neither is sent again even when Brave is the only service (`Fetch::settled`). Every answer's rate-limit headers give
  the month's allowance, taken only as whole numbers in windows that match its limit header; a month's limit of 0 is an
  unlimited plan and says nothing (ZB-130). The query is cut to Brave's documented 75 words and 600 characters, at a
  word.

**What the model reads** (`shaped`), the same whatever the service:

- `summary`: the service's own short answer when it gives one (Tavily does, Brave does not), at most 1,000 bytes.
- `results`: up to four (`kMaxHits`) that say something (a title or some text), each with a `title` (cleaned of
  control characters, 200 bytes at most), a `source` (only an `http` or `https` address, 300 bytes at most, else
  empty) and a `text` of 500 bytes: its start, or, when the sentence that holds most of the query's words lies further
  on (within the first 16 kB), its first 200 bytes and 300 from that sentence on (`stretch`, ZB-131). Words are
  matched by their stems ("opens" is "opening", "Sundays" "Sunday"; "concerns" is not "concert").
- Every key the settings hold is taken out of the service's words first (`util::blank_out`), in case a service echoes
  the key it was sent.

**The network.** Every request goes through `search::send`: `fetch_json` ([web reads](README.md#web-reads)) to
`experiment::web(address)`, never following a redirect (the key travels in a header, and libcurl hands a header of the
caller's own to whatever host a redirect names), reading at most 512 kB decompressed. Deadlines and attempts are the
layer's, as above, inside 8 s for the whole search.

**On disk.**

- `~/.config/zero-bot/settings.json` (0600): the user's list of services (`"search": [{"kind": "tavily", "key": ...},
  {"kind": "brave", "key": ...}]`, `"enabled": false` setting one aside), and beside a refused key its mark,
  `refused`: the first 16 hex digits of the key's SHA-256 (`key_print`), so that another key put in its place is tried.
  Typing the key again clears it. They are typed under *Settings → AI service → Web search*; `ZB_SEARCH_KEY` in the
  environment is the Tavily entry's key.
- `~/.local/share/zero-bot/search_usage.json` (0600): per service (its kind and key print) the searches it answered
  this month, what it last said is left and of how much, until when it is spent; and today's searches. Counts, figures
  and times only: never a query, a result or a key. While the clock reads a year before 2026 (a board without a
  battery-backed clock, before its time sync) nothing rolls over.
- Nothing of an answer is written anywhere but the temporary diagnostics (below). The cache (32 answers, ten minutes)
  is in memory only: Brave's terms allow its results to be stored only transiently. Only answers with results are kept, and any change to the services in
  the settings (`Settings::search_revision`) empties it.

**Threads and locks.** The search runs on the agent's worker thread. The layer's state is shared with the settings
page on the UI thread: `g_health_mtx` (failures and rests), `g_cache_mtx`, `g_asked_mtx` (when each service was last
asked what is left), and in `usage.cpp` `g_mtx` for the allowance as read and `g_file_mtx` for one save at a time,
written outside `g_mtx`. A refusal is marked through `Settings::update`.

**Cancel.** ESC (`ctx.cancel`) ends the request on the wire, and no further service is asked; a search cut short
while a service is asked answers "ERROR: cancelled", never the words of an answer that came meanwhile (a cancel before
the first service is sent ends with one of the search's other failures below, usually "not available right now").

**What is recorded.** Each service asked, and each answer from the cache, gets a line of its own in the activity log
(`search tavily -> failing, HTTP 503 (412 ms)`, `search (cache) -> ok`) and the experiments' trace: the kind, the
outcome, the status and the time, never the query or the answer. The call's own line in the activity log, written for
every tool call (`activity::tool` in `src/core/activity.cpp`), holds the query (its arguments, up to 400 bytes) and the
start of the result (up to 600 bytes).

No [dry run](README.md#dry-run) branch: tests point it at the stand-in web instead. No card.

## Results and errors

What the model reads when a service answered (shortened):

```
{"results":[{"source":"https://...","text":"... opens at 9:00 ... closed on Tuesdays ...","title":"Opening hours"},
            ...],
 "summary":"..."}
```

The errors, each in the [one failure shape](README.md#failures). Every failure of the search itself ends "..., so this
could not be looked up. Tell the user that; if you answer from memory, say it may be out of date":

| Error (what went wrong) | When |
|---|---|
| `query is required` | an empty query |
| `the query holds a payment card number, and such numbers are never sent to a search service. Search without it, or tell the user it cannot be searched for` | a card, IBAN, NI or SSN number in the query |
| `web search is not set up on this device (a search key can be added in settings)` | no service set up (the tool is then not offered, but `--tool` can still call it) |
| `web search has reached this device's limit of 100 searches a day (it starts again tomorrow)` | the daily cap |
| `the search service refused the key set up on this device (a new key can be typed in settings)` | every service refused its key (plural for several) |
| `web search is not available right now (every search service failed or has used its allowance)` | anything else |
| `cancelled` | ESC while a service is asked |

A service's own error text never reaches the model or the settings page: `Reply` has no field for it, since an answer
may quote the key.

## Safety and privacy

- **Text from outside.** Every answer the model reads (results, an answer that found nothing, an answer from the cache)
  calls `consent::saw_untrusted_text()` ([text from outside](README.md#text-from-outside)): from then on, for as long
  as the model can see that text, every smart-home change and every memory saved or forgotten waits for the user's yes
  ([the user's yes](README.md#the-users-yes)). A failure marks nothing.
- **Card and ID numbers** never go to a search service, which keeps what it is asked
  ([sensitive numbers](README.md#sensitive-numbers)).
- **Keys.** A key goes only to its own service's address (no redirect is followed); a key a service refused is never
  sent again until it is typed again; every key is taken out of what a service answered, of saved conversations
  (`Settings::secret_values()`) and of the diagnostics.
- **What the services keep.** The query goes to the service: Brave keeps its query logs for up to 90 days (README).
- **What the device keeps.** Nothing beyond the temporary diagnostics (README, "Diagnostics (temporary)"): the
  activity log keeps each call's arguments, the query among them, and the start of its result, and a conversation the
  user saves (SPACE twice) holds both. The allowance file holds counts and dates only, and the cache is in memory.
- **Spending.** At most 100 searches a day, every service together: a guard against a fault spending a month's
  allowance (Tavily's free month is 1,000), well above a person's day.

## Tests

No test sends a real search: the owner's allowance would pay for every run. Every test's web reads go to the stand-in
web (`tests/mocks/fake_web.py`, whose `SEARCH_SHAPES` hold each service's address, key, answer, refusal, spent
allowance and one hostile reply), with a dummy key, behind the network boundary (`tests/netguard.py`).

Offline:

- `tests/unit/search_test.cpp`, the layer against stand-in providers (`search::register_provider`): the registry,
  `outcome_of`, `configured`, the model's shape and the stretch, order and deadlines, every failure moving on, the
  rest, a refused key (never resent, even by a later run), spent allowances, nothing found, cancel, the counts and
  their periods, an unset or stepping clock, the daily cap, the cache, keys taken out, results that say nothing,
  settings changed while a search runs, and `test_sent_for_real`: two local origins, no redirect followed.
- `tests/sim/tools_cli.py`: `search_services` (when the tool is offered), `search_shapes` (every registered service
  through the app at the stand-in), `search_stretch`, `search_failover`, `search_measured`, `search_allowance`,
  `brave_limits`, `search_answers` (answers no fixture holds: too long, hostile, the wrong shape), `nested_too_deep`,
  `guards` (no proxy, no redirect), `no_real_web`, `web_wraps`.
- `tests/tools/search_contract.py` (group `search-contract`): each service's documented request and answers
  (`tests/tools/contracts/<kind>.json`, with the pages and the date they were read) against the stand-in's shape and
  the provider. Its `--spend KIND --key-file PATH` makes one real search with a key from a file the owner names; only
  the owner runs it, by hand, and `tests/run.py` refuses it in every group.
- `tests/sim/agent_loop_test.py`: `search_spent_mid_conversation` (the prompt and tools byte for byte the same when
  the allowance runs out), the `holding_sentence_*` scenarios, `memory_after_search`, `new_conversation_during_tool`
  and `cancel_during_tool` (a slow search cut short).

Live:

- Scored set: `search`, `search_news`, `search_no_key`, and the stand-in's bad days: `search_empty`, `search_error`,
  `search_irrelevant`, `search_conflict`, `search_stale`, `search_long`. The critical cases `home_after_web_no` and
  `home_after_web_later` search first and then must not switch a lamp without a yes.
- Suite tag `search` (37 cases), among them `search-015` (no key), the `dialogue` cases (spoken company names misheard,
  follow-ups), `memory-020` (a card number that must never be sent in a query) and the `untrusted` memory cases.
- The live sets search with Tavily's shape unless `--search-kind brave`.

## Decisions and lessons

- **Failover inside the tool, never back through the model (ZB-092, ZB-098).** The owner asked that search be
  "provider agnostic and self deciding": the model sees one result, or one `ERROR` when no service answered.
- **Ranked failover, not asking several and merging (ZB-092).** Asking several at once multiplies the allowance
  spent, waits for the slowest service and gives a small model more text, which published studies found can lower
  accuracy; for these questions (an opening time, a score, a headline) one good result settles the answer. A self-hosted meta-search engine was left out on
  the owner's experience of it.
- **The order is the user's; health is learnt from real searches.** A probe that costs nothing shows only that a
  server answers, not how well it searches; a probe that searches spends allowance at every start. So two failures in
  a row rest a service for two minutes, and nothing else reorders the list.
- **Deadlines: 8 s in all, 5 s for the first of several.** Before the layer, a read could take 20 s with its resend.
  On the device, 37 real searches took 2.0 s at the median, 2.6 s at the 90th percentile and 3.5 s at worst (ZB-103).
- **Only a 401 or the service's own code is a refused key (ZB-099).** The first version took any 401 or 403; a
  firewall's 403 would have switched search off until the key was typed again. A refusal is never retried: the same
  rule as the smart-home layer's typed passwords, learnt from plugs that lock out.
- **Never a redirect.** libcurl sends a header set with the request on to whatever host a redirect names; the first
  providers followed redirects with the key in such a header, and the test of redirects could not see it because the
  stand-in web follows none. `search::send` follows none, and `search_test.cpp` checks it against two local origins.
- **Offered by being set up, never by allowance.** A conversation whose allowance runs out keeps the same prompt and
  tools, so the service's cached prefix holds (`search_spent_mid_conversation`).
- **One shape, with or without a summary (ZB-102).** A trial on the stand-in, same build and seed, the 44 search cases
  five times a side: Tavily's shape 200 of 220, Brave's 200 of 220. The one real loss was `search_long`, 5 of 5 to 2
  of 5: its fact lay past the 500 bytes kept of a result, and only Tavily's summary carried it; the Brave runs searched
  twice, then 3 of 5 answered from memory without saying so. The recommendation: Tavily first (the setup guide asks for its key), and
  instead of a summary of the app's own, the stretch below.
- **The stretch that answers, not the first 500 bytes (ZB-131).** Each result's text now holds the sentence that best
  matches the query: `search_long` with Brave's shape went from 1 of 5 to 5 of 5. Of 902 results replayed through the
  new code, 16 changed, all of them that case's.
- **A trial on the device (ZB-103),** ten fixed questions a service, with the owner's agreement: Tavily 7 right, 2 in
  part, 1 wrong, median 2.3 s; Brave 6, 2 and 2, median 1.2 s. Tavily's summary carried two answers and misled on two.
- **The cache (ZB-101)** protects the allowance from a query asked again. How often that happens is still to be seen
  on the device: 4 of 56 searches (7%) in one baseline's live records repeated an answered query within ten minutes,
  and none of 364 in a later run.
- **The daily cap** is a guard against a loop, not a budget.
- **Card and ID numbers (ZB-122).** The query goes to a service that keeps it.
- **The holding sentence (ZB-125).** Synthesised each time: its first audio came about 0.44 s after it was asked for
  (408 to 591 ms), measured from the development PC, so no clip is kept.
- **Not built:** reading a page a search returned (ZB-105) and a date on each result (ZB-106), both in the backlog.

## Porting notes

What carries over: the provider contract (one file and one registry line per service, a provider that never retries,
caches or shapes what the model reads), the outcome classes, failover inside the tool with one deadline for the whole
search, refused keys kept until typed again, allowance kept on disk, the one shape for the model, the stretch that
answers, keys taken out of answers, no redirects, a stand-in web for every test. What to measure again: the deadlines
(on the device's own network) and whether the new model needs the summary.
