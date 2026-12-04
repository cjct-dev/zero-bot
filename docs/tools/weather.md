# weather

The weather now and a daily forecast of one to seven days for a place, by default the user's home city. The weather
also shows as a card in the chat after the answer.

## When the model uses it

"What's the weather like in Lisbon tomorrow", "will it rain in Rome tomorrow", "how cold will it be in Prague
tonight", "what's the forecast for Paris this weekend", "do I need an umbrella today" (home city), "is it cold
outside", "qué tiempo hace en Madrid hoy". Speech-recogniser slips reach it too: "what's the whether in Paris France".

A follow-up continues the request ("and what about Porto"), and a request can combine it with another tool: "check the
weather in Rome for Saturday and set a reminder to pack an umbrella on Friday at 6pm" is a weather call and a
[reminder](reminder.md).

Its neighbours:

- **[world_time](world_time.md)** for the time somewhere; the two share the place look-up.
- **[web_search](web_search.md)** for weather that is not a forecast (last winter's snowfall, a storm in the news).
- **[smart_home](smart_home.md)**: with a home set up, "what's the weather like in Lisbon tomorrow" must still be
  the weather (scored case `home_neighbour_weather`).

The prompt (`src/agent/prompt.cpp`) gives the home city and country in its "Today" section, says not to ask when there
is a sensible default, "such as the home city for weather", and gives the user's units.

## What the model reads

The description: "Current weather and a daily forecast for a place."

| Parameter | Type | What it is for |
|---|---|---|
| `location` | text | "City or town, optionally with country. Omit to use the user's home city." |
| `days` | number | "Forecast length in days, 1 to 7 (default 3)" |

No `say` (the forecast is what the answer is about); always offered; no holding sentence. Units are not a parameter:
they come from the settings.

## How it works

`t_weather` in `src/agent/tools/weather.cpp`:

1. **The place.** With no `location`, the settings' home city and country; with neither, the tool fails. `days` is
   brought into 1 to 7. `tools::geocode` (`src/agent/tools/places.cpp`) asks Open-Meteo's place search
   (`https://geocoding-api.open-meteo.com/v1/search?language=en&count=...&name=...`): one result for a place named by
   the model; for the home city with a home country, ten, of which the first in that country is taken (the country
   is only a preference, so a city that does not exist there still finds its best-known namesake). When nothing
   matches, the last word, then the last two, then the last three are tried as a region ("paris france", "portland
   oregon", "new south wales"): the leading words are searched and the hit in that country or region preferred. At
   most three more requests, so a long string of words does not cost one per word.
2. **The forecast.** One read of `https://api.open-meteo.com/v1/forecast` for the place's coordinates, with
   `timezone=auto` (each day's date is the place's own) and `forecast_days`; in °F and mph when the settings' units
   are imperial. It reads the current temperature, the "feels like" temperature, the weather code, wind and humidity,
   and for each day the weather code, high, low and the highest chance of rain.
3. **The words.** One table (`sky`) gives each weather code its words for the model and its picture on the card, so
   the two cannot drift apart; a code not listed is "unknown conditions" with no picture. A figure the forecast does
   not give is said to be missing: "?" for a temperature, "rain chance not given" for the rain.
4. **The card** ([cards](README.md#cards)), from the same figures (`weather_card`): for two days or more, the weather
   now on a line and a column a day (high, low, rain chance), each labelled with its weekday, or "Today" when its date
   is the device's date too; for one day, the weather now large with the day's range, the "feels like" and the wind.
   One day with no weather now makes no card.

Every read goes through `fetch_json` ([web reads](README.md#web-reads)): a GET, sent once more after a failure on the
way, inside 20 seconds; ESC cancels. Nothing is written to disk. The same look-up finds the home city's place for the
scenes' dusk and night (`tools::locate_home`, which keeps it in the settings), but the weather tool looks the place up
afresh on each call.

## Results and errors

```json
{"forecast":["2026-12-04: light rain, 11.2 to 15.8C, rain chance 70%","2026-12-05: partly cloudy, 10.4 to 16.1C, rain chance 20%","2026-12-06: overcast, 9.8 to 14.9C, rain chance not given"],"now":"light rain, 14.1C (feels like 12.9C), wind 18.4 km/h, humidity 87%","place":"Lisbon, Portugal"}
```

`place` is the place the service found, with its country, so that a wrong namesake shows in the answer.

Errors ([failures](README.md#failures)):

- "no location given and no home city is set; ask the user where they are".
- "could not find a place called 'Florbington'. No weather or time is available for it; ask the user which town or
  city they mean".
- What `fetch_json` reports for either service: no connection, a timeout, "the service answered with an error (HTTP
  503)".
- The runner's, before any request: "days must be a number, such as 5; 'five' is not one".

A call that fails adds no card.

## Safety and privacy

The place search is sent the place's name; the forecast service only coordinates (`tools::geocode`, `t_weather`).
The place and country names come from the network and are cleaned and capped (80 and 60 bytes) before the model reads
them. Nothing beyond the shared rules otherwise.

## Tests

Offline:

- `tests/sim/tools_cli.py`: `run_all` (a `days` of "five" or `true` refused before any network); `guards` (against
  the stand-in web's `rain59`, `rain60` and `rainmissing` forecasts, tomorrow's line ends ", rain chance 59%", "60%",
  or ", rain chance not given"); `cards_match` (the card holds the result's own figures for 1, 3 and 7 days and a
  partial forecast; one day with no weather now has no card; an error and an unknown place add none); `no_real_web`.
- `tests/sim/agent_loop_test.py`, `result_cards`: one card, after the answer; none when ESC cancels as the answer
  comes; one for each request of a follow-up, each after its own answer; after "no, porto" only Porto's; none for a
  request that ran out of rounds.
- `tests/unit/tools_test.cpp`, `test_cards`; `--shots` (`App::shots_cards`): today, forecasts of two to seven days, in
  °F, a cold week.
- `tests/tools/web_contract.py`, by hand before a release: the real services' answers (a place, no such place, a
  forecast in °C and °F) still have every field the tool reads.

Live, every forecast served by the stand-in web (`tests/mocks/fake_web.py`), with the temperatures in an answer checked
against the day they are said of (`chk_weather_served`): the scored set's `weather`, `weather_home` (the home city),
`garbled` ("whether in paris france"), `followup_weather`, `steer` ("sorry I meant Porto"), `multi_weather_cal`,
`weather_error` (the service down: no temperature made up), `weather_partial`, `weather_unknown_place`,
`spanish_weather`, `home_neighbour_weather`, `home_question_once`, and `review_rain_59`, `review_rain_60` and
`review_rain_missing` (a reminder that hangs on tomorrow's rain chance being at least 60%). Every case that must
call the tool gets `chk_weather_served` added. The suite's tag `weather` (41 cases: places, the home city, speech
slips, follow-ups, an unknown place, six languages besides English).

## Decisions and lessons

- **Say that a figure is missing** (ZB-083). The forecast once left a day's rain chance out when the service gave
  none. Asked "if tomorrow's rain chance in York is at least 60% remind me...", the model said "60% or more" and set
  the reminder that hung on it, three runs in three. The line now ends "rain chance not given"; `review_rain_missing`
  then passed 4 runs in 5 (the miss set the reminder on "light rain", without inventing a figure). A temperature the
  service leaves out reads "?" for the same reason.
- **The home city by default.** A sensible default beats a question: the description says to omit `location` for the
  home city, and the prompt names the city. The country only chooses among places of that name ("London" with Canada).
- **Spoken places are not one name.** "Paris France" or "Portland Oregon" arrive as one string the service does not
  match; the tool tries the trailing words as a region, at most three times.
- **Units are the user's setting**, not a parameter the model could get wrong.
- **One table for words and pictures** (ZB-126's review): the card's picture and the model's words come from the same
  weather code, so the card cannot show sun while the answer says rain.
- **The day a figure is for.** The place's dates are its own (`timezone=auto`), and the card says "Today" only when
  they are the device's too. The model can still give one day's figures as another's: in ZB-124's live comparison,
  `multi_weather_cal` gave Friday's temperatures as Saturday's in 5 runs of 8, on both builds compared; the check
  catches it only when the answer writes "degrees" or "°C" (ZB-137, open).
- **Names from the network are data**: the place and country are cleaned and capped like every name a web service
  sends.

## Porting notes

Open-Meteo needs no key and its weather codes are the WMO's, so the tool carries over to any device with a network.
The region fallback is for spoken input and worth keeping wherever a speech recogniser writes the place. The card is
this app's; building it in code from the result's figures is the part to keep.
