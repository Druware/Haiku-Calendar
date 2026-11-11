# Spike: local time, daylight saving and the Locale Kit on Haiku (CA-1)

Date: 2026-11-10. Box: Haiku hrev60382 x86_64 (`uname`: `Haiku shredder R1~beta6+development hrev60382 Nov 10 2026 07:24:17 x86_64 x86_64 Haiku`), gcc 13.3, ICU 74 (`/boot/system/lib/libicu*.so.74`), system time zone America/New_York, system locale language `en` with conventions `en`. Questions (docs/design/calendar-app.md section 3.5 and section 11 items 5 and 6, the first work item of CA-1): (1) do `localtime_r` and `mktime` apply the user's time zone and its daylight-saving rules on Haiku, including the skipped and the repeated hour; (2) if not, can `BTimeZone` plus offset arithmetic replace them; (3) which Locale Kit accessors give the first day of the week, the 12 or 24 hour clock, month and weekday names and the date and time formats.

## Result

**`localtime_r` is exact: CalSystemZone reads the offset of every instant from its `tm_gmtoff` and does the rest with its own arithmetic. `mktime` is not used: it resolves the repeated hour to the second occurrence, against the rule of section 3.5. `BTimeZone` is not a fallback (it only knows the offset of the present moment) and is not needed.**

| Question | Finding |
|---|---|
| Does `localtime_r` apply the zone and its rules? | Yes, through the ICU locale backend of libroot. Around both 2026 changes in America/Los_Angeles, Europe/Berlin and the system's America/New_York every instant gets the right wall-clock time, `tm_isdst` and `tm_gmtoff` (run 1, the `localtime_r` lines). 23 and 25 hour days come out right (the local midnights of 2026-03-08/09 and 2026-11-01/02). |
| Which zone? | The system zone, re-read on every call: `tzset()` asks the kernel for the zone ID (`_kern_get_timezone`) each time `localtime_r` or `mktime` runs and rebuilds the ICU zone only when the ID changed (`src/system/libroot/posix/time/localtime.cpp`, `src/system/libroot/add-ons/icu/ICUTimeConversion.cpp`, read on the box). A running Calendar therefore follows a change in the Time preferences without a restart. The `TZ` variable overrides it (`:America/Los_Angeles`, `America/Los_Angeles` and `PST8PDT` all work); the tests set `TZ` for their own process only. |
| An unknown zone | `TZ=:Nowhere/Invalid` silently gives GMT (offset 0, no daylight time). |
| `mktime`, the skipped hour | 2026-03-08 02:30 in Los Angeles gives 10:30Z (03:30 PDT): the offset before the change, as section 3.5 wants. Berlin 2026-03-29 02:30 likewise gives 01:30Z. |
| `mktime`, the repeated hour | 2026-11-01 01:30 in Los Angeles gives 09:30Z (01:30 PST), the **second** occurrence; Berlin 2026-10-25 02:30 gives 01:30Z (CET), also the second. Section 3.5 and EmEventZones (RFC 5545 3.3.5) want the first (08:30Z, 00:30Z). |
| `mktime` and `tm_isdst` | Ignored: -1, 0 and 1 give the same result in every case (the backend calls ICU's lenient `GregorianCalendar::set` with the fields only). |
| `mktime` normalisation | Out-of-range fields are normalised (day 32, month 13, day 0, hour 25, minute 90). |
| Times before 1970 | libroot's `timegm` and `gmtime_r` are wrong for negative times: `timegm(1969-12-31 23:59:59)` is 0, `timegm(1960-07-01 12:00)` is 259199 seconds (three days) too early, and `gmtime_r(-299592000)` gives 1960-07-04 instead of 1960-07-01 (run 2). The offsets `localtime_r` reports for those instants are the zone's offsets of the season (PDT in July 1960, PST in January 1900), so only an offset within days of a pre-1970 change can be wrong. CalDate and CalUtcFields do their own civil arithmetic and never call `timegm` or `gmtime_r`. |
| Far future | 2100 and 2400 convert (64-bit `time_t`); July 2100 is PDT. |
| Speed | 10000 `localtime_r` calls take 52 ms (5.2 µs each), 10000 `mktime` calls 98 ms (9.8 µs each), in the Los Angeles zone. |
| `BTimeZone` | `OffsetFromGMT()` is the offset of the present moment only (Los Angeles -28800 in November, Berlin 3600); there is no public call for the offset at another instant. `BTimeZone("Nowhere/Invalid")` has `InitCheck()` B_OK and ID `Etc/Unknown`. `BLocaleRoster::GetDefaultTimeZone` gives the system zone (`America/New_York`). |
| Formatting with a zone | `BDateFormat::Format` and `BDateTimeFormat::Format` with a `BTimeZone` argument do apply the offset of each instant (PST/PDT and GMT+1/GMT+2 around the changes in run 1; 2026-11-11T03:00Z is 11 November in GMT and 10 November in Los Angeles in run 2). The Calendar formats civil dates only (the noon of the day, in GMT), so it needs no zone there. |

**The Locale Kit (item 5).**

| Need | Accessor that works at hrev60382 | Notes |
|---|---|---|
| First day of the week | `BDateFormat::GetStartOfWeek(BWeekday*)` | `BWeekday` counts Monday = 1 to Sunday = 7. `en` and `en_US` give 7 (Sunday), `en_GB` and `de_DE` 1 (Monday): it follows the formatting conventions. |
| 12 or 24 hour clock | `BFormattingConventions::Use24HourClock()` | `en`, `en_US` false; `en_GB`, `de_DE` true. `SetExplicitUse24HourClock` (what the Locale preferences set) is honoured by `BTimeFormat`. |
| Month names | `BDateFormat::GetMonthName(month 1..12, name, style)` | `B_FULL_DATE_FORMAT` "November", `B_MEDIUM_DATE_FORMAT` "Nov" (en_GB: "Sept" for September), `B_SHORT_DATE_FORMAT` "N". |
| Weekday names | `BDateFormat::GetDayName(day, name, style)` | `day` is a `BWeekday` (Monday = 1, Sunday = 7). Full "Tuesday", medium "Tu" (two letters; German "Di."), short "T". |
| Date formats | `BDateFormat::GetDateFormat(style, pattern)`, `Format(BString&, time_t, style, const BTimeZone*)`, `GetFields(BDateElement*&, int&, style)` | Patterns follow the conventions: long `MMMM d, y` (en), `d MMMM y` (en_GB), `d. MMMM y` (de_DE). `GetFields` gives the order of day, month and year. |
| A month and year, a day and month | `BDateFormat::SetDateFormat(B_LONG_DATE_FORMAT, pattern)` with a pattern derived from the long one | `MMMM y` gives "November 2026", `d. MMMM` "10. November", `MMMM 'de' y` "noviembre de 2026", `y年M月` "2026年11月" (run 2). |
| Times | `BTimeFormat::Format(BString&, time_t, B_SHORT_TIME_FORMAT, const BTimeZone*)` | en_US "1:05 PM" with **U+202F (narrow no-break space)** before "PM" (bytes `e2 80 af`); en_GB and de_DE "13:05". With the 24 hour clock forced on en_US conventions the result is "13:05" followed by a stray U+202F, which `BString::Trim()` does not remove (run 2). |
| Not usable: `BDateTimeFormat::SetDateTimeFormat(style, style, elements)` | | The element skeletons give numeric months ("11/2026" for month and year, "11/10" for day and month), use the language's own region rather than the conventions (en with en_GB conventions writes "11/10/2026"), and ignore the 24 hour clock ("1:05 PM" for de_DE). |

## What CA-1 does with this

- `CalSystemZone` (`src/calendar/model/CalTime.cpp`) is a `CalOffsetZone`: `OffsetAt(utc)` is `tm_gmtoff` from `localtime_r`; `ToLocal` adds it; `ToUtc` tries the offsets in effect a day before and a day after the wall-clock time and keeps the first occurrence of a repeated time and the offset before the change for a skipped one. It never calls `mktime`. A `ToUtc` costs at most four `localtime_r` calls (about 20 µs).
- `CalKitZone` wraps `EmEventZones` by name for the tests (and the dev option `--zone <name>`). The `calendar_time` area checks that `CalSystemZone` under `TZ=:America/Los_Angeles` and `TZ=:Europe/Berlin` gives exactly the kit's answers for every quarter hour of 2026, both directions, so the two independent implementations pin each other.
- `CalSystemLocale` (`src/calendar/model/CalLocale.cpp`) uses only the accessors of the table above. Dates are formatted at 12:00 UTC of the day with a GMT `BTimeZone`, so no zone can move them. The day-and-month and month-and-year formats are the long pattern with the year or the day removed (`CalPatternWithout`). Times are trimmed of white space and of U+00A0 and U+202F at both ends; the U+202F inside "1:05 PM" stays.
- Not done: the Calendar does not react to `B_LOCALE_CHANGED` here (the application makes a new `CalSystemLocale` when it receives it, CA-6).

Two risks remain, both small. libroot's `tzset` deletes and recreates its ICU zone object without a lock when the system zone changes, so a `localtime_r` on another thread at that moment could race (Haiku's code, not ours; the Calendar converts on the window thread and its two loopers). And the pre-1970 bug above.

## How the spike was run

Two throwaway programs, kept in the session scratchpad (`ca1-spike/calspike.cpp`, `ca1-spike/calspike2.cpp`) and on the box in `~/Sources/build/em-app-ca1/spike-time/` (deleted with the scratch tree), compiled on the box with `g++ -std=gnu++17 -Wall -o calspike calspike.cpp -lbe` (the Locale Kit is part of libbe at this revision; there is no liblocale) while holding the shared box build lock. The first prints `localtime_r` for instants around the 2026 changes and `mktime` for wall-clock times around them with `tm_isdst` -1, 0 and 1, for `TZ` unset (the system zone), `:America/Los_Angeles`, `America/Los_Angeles`, `:Europe/Berlin`, `:Nowhere/Invalid` and `PST8PDT` (set with `setenv` and `tzset` inside the program; the system setting was not touched), then `BTimeZone`, `BDateTimeFormat` with zones, and for the languages and conventions `en`/`en` (the system's), `en`/`en_US`, `en`/`en_GB` and `de`/`de_DE` every Locale Kit accessor above. The second checks times before 1970, custom `BDateFormat` patterns and the bytes of short times. Instants are written in UTC; the US changes of 2026 are at 2026-03-08T10:00Z and 2026-11-01T09:00Z (Los Angeles), the EU ones at 2026-03-29T01:00Z and 2026-10-25T01:00Z. The "US" blocks of the `TZ` unset run use the Los Angeles instants while the system zone is New York; the local midnights of that block are New York's.

## Output, run 1 (verbatim)

```
Haiku shredder R1~beta6+development hrev60382 Nov 10 2026 07:24:17 x86_64 x86_64 Haiku
compile exit 0
== sizeof(time_t) 8
== BLocaleRoster::GetDefaultTimeZone: 0x0 ID 'America/New_York' name 'New York Time' short 'EST' dst name 'New York Time' OffsetFromGMT -18000 SupportsDaylightSaving 1
  BTimeZone(America/Los_Angeles): InitCheck 0x0 ID 'America/Los_Angeles' OffsetFromGMT -28800 SupportsDaylightSaving 1
  BTimeZone(Europe/Berlin): InitCheck 0x0 ID 'Europe/Berlin' OffsetFromGMT 3600 SupportsDaylightSaving 1
  BTimeZone(America/New_York): InitCheck 0x0 ID 'America/New_York' OffsetFromGMT -18000 SupportsDaylightSaving 1
  BTimeZone(GMT): InitCheck 0x0 ID 'GMT' OffsetFromGMT 0 SupportsDaylightSaving 0
  BTimeZone(Nowhere/Invalid): InitCheck 0x0 ID 'Etc/Unknown' OffsetFromGMT 0 SupportsDaylightSaving 0
== now: 1794367696
== TZ=(unset) (tzname EST/EDT, timezone 18000, daylight 1)
 US spring 2026-03-08 (10:00Z):
  localtime_r(2026-03-08T09:59:59Z) -> ok 2026-03-08 05:59:59 wday 0 yday 66 isdst 1 gmtoff -14400 zone EDT
  localtime_r(2026-03-08T10:00:00Z) -> ok 2026-03-08 06:00:00 wday 0 yday 66 isdst 1 gmtoff -14400 zone EDT
  localtime_r(2026-03-08T10:30:00Z) -> ok 2026-03-08 06:30:00 wday 0 yday 66 isdst 1 gmtoff -14400 zone EDT
 US autumn 2026-11-01 (09:00Z):
  localtime_r(2026-11-01T08:00:00Z) -> ok 2026-11-01 03:00:00 wday 0 yday 304 isdst 0 gmtoff -18000 zone EST
  localtime_r(2026-11-01T08:59:59Z) -> ok 2026-11-01 03:59:59 wday 0 yday 304 isdst 0 gmtoff -18000 zone EST
  localtime_r(2026-11-01T09:00:00Z) -> ok 2026-11-01 04:00:00 wday 0 yday 304 isdst 0 gmtoff -18000 zone EST
  localtime_r(2026-11-01T09:30:00Z) -> ok 2026-11-01 04:30:00 wday 0 yday 304 isdst 0 gmtoff -18000 zone EST
 mktime around US spring:
  mktime(2026-03-08 01:30 isdst -1) -> 1772951400 2026-03-08T06:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -18000
  mktime(2026-03-08 02:30 isdst -1) -> 1772955000 2026-03-08T07:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -14400
  mktime(2026-03-08 03:30 isdst -1) -> 1772955000 2026-03-08T07:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -14400
  mktime(2026-03-08 01:30 isdst  0) -> 1772951400 2026-03-08T06:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -18000
  mktime(2026-03-08 02:30 isdst  0) -> 1772955000 2026-03-08T07:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -14400
  mktime(2026-03-08 03:30 isdst  0) -> 1772955000 2026-03-08T07:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -14400
  mktime(2026-03-08 01:30 isdst  1) -> 1772951400 2026-03-08T06:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -18000
  mktime(2026-03-08 02:30 isdst  1) -> 1772955000 2026-03-08T07:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -14400
  mktime(2026-03-08 03:30 isdst  1) -> 1772955000 2026-03-08T07:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -14400
 mktime around US autumn:
  mktime(2026-11-01 00:30 isdst -1) -> 1793507400 2026-11-01T04:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -14400
  mktime(2026-11-01 01:30 isdst -1) -> 1793514600 2026-11-01T06:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -18000
  mktime(2026-11-01 02:30 isdst -1) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -18000
  mktime(2026-11-01 00:30 isdst  0) -> 1793507400 2026-11-01T04:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -14400
  mktime(2026-11-01 01:30 isdst  0) -> 1793514600 2026-11-01T06:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -18000
  mktime(2026-11-01 02:30 isdst  0) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -18000
  mktime(2026-11-01 00:30 isdst  1) -> 1793507400 2026-11-01T04:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -14400
  mktime(2026-11-01 01:30 isdst  1) -> 1793514600 2026-11-01T06:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -18000
  mktime(2026-11-01 02:30 isdst  1) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -18000
 local midnights 2026-03-08, -09 and 2026-11-01, -02:
  mktime(2026-03-08 00:00 isdst -1) -> 1772946000 2026-03-08T05:00:00Z; tm now 2026-03-08 00:00 isdst 0 gmtoff -18000
  mktime(2026-03-09 00:00 isdst -1) -> 1773028800 2026-03-09T04:00:00Z; tm now 2026-03-09 00:00 isdst 1 gmtoff -14400
  mktime(2026-11-01 00:00 isdst -1) -> 1793505600 2026-11-01T04:00:00Z; tm now 2026-11-01 00:00 isdst 1 gmtoff -14400
  mktime(2026-11-02 00:00 isdst -1) -> 1793595600 2026-11-02T05:00:00Z; tm now 2026-11-02 00:00 isdst 0 gmtoff -18000
  localtime_r(2026-11-11T03:28:16Z) -> ok 2026-11-10 22:28:16 wday 2 yday 313 isdst 0 gmtoff -18000 zone EST
== TZ=:America/Los_Angeles (tzname PST/PDT, timezone 28800, daylight 1)
 US spring 2026-03-08 (10:00Z):
  localtime_r(2026-03-08T09:59:59Z) -> ok 2026-03-08 01:59:59 wday 0 yday 66 isdst 0 gmtoff -28800 zone PST
  localtime_r(2026-03-08T10:00:00Z) -> ok 2026-03-08 03:00:00 wday 0 yday 66 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2026-03-08T10:30:00Z) -> ok 2026-03-08 03:30:00 wday 0 yday 66 isdst 1 gmtoff -25200 zone PDT
 US autumn 2026-11-01 (09:00Z):
  localtime_r(2026-11-01T08:00:00Z) -> ok 2026-11-01 01:00:00 wday 0 yday 304 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2026-11-01T08:59:59Z) -> ok 2026-11-01 01:59:59 wday 0 yday 304 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2026-11-01T09:00:00Z) -> ok 2026-11-01 01:00:00 wday 0 yday 304 isdst 0 gmtoff -28800 zone PST
  localtime_r(2026-11-01T09:30:00Z) -> ok 2026-11-01 01:30:00 wday 0 yday 304 isdst 0 gmtoff -28800 zone PST
 mktime around US spring:
  mktime(2026-03-08 01:30 isdst -1) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:30 isdst -1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 03:30 isdst -1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 01:30 isdst  0) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:30 isdst  0) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 03:30 isdst  0) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 01:30 isdst  1) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:30 isdst  1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 03:30 isdst  1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
 mktime around US autumn:
  mktime(2026-11-01 00:30 isdst -1) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -25200
  mktime(2026-11-01 01:30 isdst -1) -> 1793525400 2026-11-01T09:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 02:30 isdst -1) -> 1793529000 2026-11-01T10:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 00:30 isdst  0) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -25200
  mktime(2026-11-01 01:30 isdst  0) -> 1793525400 2026-11-01T09:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 02:30 isdst  0) -> 1793529000 2026-11-01T10:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 00:30 isdst  1) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -25200
  mktime(2026-11-01 01:30 isdst  1) -> 1793525400 2026-11-01T09:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 02:30 isdst  1) -> 1793529000 2026-11-01T10:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -28800
 local midnights 2026-03-08, -09 and 2026-11-01, -02:
  mktime(2026-03-08 00:00 isdst -1) -> 1772956800 2026-03-08T08:00:00Z; tm now 2026-03-08 00:00 isdst 0 gmtoff -28800
  mktime(2026-03-09 00:00 isdst -1) -> 1773039600 2026-03-09T07:00:00Z; tm now 2026-03-09 00:00 isdst 1 gmtoff -25200
  mktime(2026-11-01 00:00 isdst -1) -> 1793516400 2026-11-01T07:00:00Z; tm now 2026-11-01 00:00 isdst 1 gmtoff -25200
  mktime(2026-11-02 00:00 isdst -1) -> 1793606400 2026-11-02T08:00:00Z; tm now 2026-11-02 00:00 isdst 0 gmtoff -28800
== TZ=America/Los_Angeles (tzname America/Los_Angeles/PDT, timezone 28800, daylight 1)
 US spring 2026-03-08 (10:00Z):
  localtime_r(2026-03-08T09:59:59Z) -> ok 2026-03-08 01:59:59 wday 0 yday 66 isdst 0 gmtoff -28800 zone America/Los_Angeles
  localtime_r(2026-03-08T10:00:00Z) -> ok 2026-03-08 03:00:00 wday 0 yday 66 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2026-03-08T10:30:00Z) -> ok 2026-03-08 03:30:00 wday 0 yday 66 isdst 1 gmtoff -25200 zone PDT
 US autumn 2026-11-01 (09:00Z):
  localtime_r(2026-11-01T08:00:00Z) -> ok 2026-11-01 01:00:00 wday 0 yday 304 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2026-11-01T08:59:59Z) -> ok 2026-11-01 01:59:59 wday 0 yday 304 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2026-11-01T09:00:00Z) -> ok 2026-11-01 01:00:00 wday 0 yday 304 isdst 0 gmtoff -28800 zone America/Los_Angeles
  localtime_r(2026-11-01T09:30:00Z) -> ok 2026-11-01 01:30:00 wday 0 yday 304 isdst 0 gmtoff -28800 zone America/Los_Angeles
 mktime around US spring:
  mktime(2026-03-08 01:30 isdst -1) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:30 isdst -1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 03:30 isdst -1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 01:30 isdst  0) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:30 isdst  0) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 03:30 isdst  0) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 01:30 isdst  1) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:30 isdst  1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 03:30 isdst  1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
 mktime around US autumn:
  mktime(2026-11-01 00:30 isdst -1) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -25200
  mktime(2026-11-01 01:30 isdst -1) -> 1793525400 2026-11-01T09:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 02:30 isdst -1) -> 1793529000 2026-11-01T10:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 00:30 isdst  0) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -25200
  mktime(2026-11-01 01:30 isdst  0) -> 1793525400 2026-11-01T09:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 02:30 isdst  0) -> 1793529000 2026-11-01T10:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 00:30 isdst  1) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -25200
  mktime(2026-11-01 01:30 isdst  1) -> 1793525400 2026-11-01T09:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 02:30 isdst  1) -> 1793529000 2026-11-01T10:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -28800
 local midnights 2026-03-08, -09 and 2026-11-01, -02:
  mktime(2026-03-08 00:00 isdst -1) -> 1772956800 2026-03-08T08:00:00Z; tm now 2026-03-08 00:00 isdst 0 gmtoff -28800
  mktime(2026-03-09 00:00 isdst -1) -> 1773039600 2026-03-09T07:00:00Z; tm now 2026-03-09 00:00 isdst 1 gmtoff -25200
  mktime(2026-11-01 00:00 isdst -1) -> 1793516400 2026-11-01T07:00:00Z; tm now 2026-11-01 00:00 isdst 1 gmtoff -25200
  mktime(2026-11-02 00:00 isdst -1) -> 1793606400 2026-11-02T08:00:00Z; tm now 2026-11-02 00:00 isdst 0 gmtoff -28800
== TZ=:Europe/Berlin (tzname GMT+1/GMT+2, timezone -3600, daylight 1)
 EU spring 2026-03-29 (01:00Z):
  localtime_r(2026-03-29T00:59:59Z) -> ok 2026-03-29 01:59:59 wday 0 yday 87 isdst 0 gmtoff 3600 zone GMT+1
  localtime_r(2026-03-29T01:00:00Z) -> ok 2026-03-29 03:00:00 wday 0 yday 87 isdst 1 gmtoff 7200 zone GMT+2
 EU autumn 2026-10-25 (01:00Z):
  localtime_r(2026-10-25T00:00:00Z) -> ok 2026-10-25 02:00:00 wday 0 yday 297 isdst 1 gmtoff 7200 zone GMT+2
  localtime_r(2026-10-25T00:59:59Z) -> ok 2026-10-25 02:59:59 wday 0 yday 297 isdst 1 gmtoff 7200 zone GMT+2
  localtime_r(2026-10-25T01:00:00Z) -> ok 2026-10-25 02:00:00 wday 0 yday 297 isdst 0 gmtoff 3600 zone GMT+1
  localtime_r(2026-10-25T01:30:00Z) -> ok 2026-10-25 02:30:00 wday 0 yday 297 isdst 0 gmtoff 3600 zone GMT+1
 mktime around EU spring and autumn:
  mktime(2026-03-29 02:30 isdst -1) -> 1774747800 2026-03-29T01:30:00Z; tm now 2026-03-29 03:30 isdst 1 gmtoff 7200
  mktime(2026-10-25 02:30 isdst -1) -> 1792891800 2026-10-25T01:30:00Z; tm now 2026-10-25 02:30 isdst 0 gmtoff 3600
  mktime(2026-03-29 02:30 isdst  0) -> 1774747800 2026-03-29T01:30:00Z; tm now 2026-03-29 03:30 isdst 1 gmtoff 7200
  mktime(2026-10-25 02:30 isdst  0) -> 1792891800 2026-10-25T01:30:00Z; tm now 2026-10-25 02:30 isdst 0 gmtoff 3600
  mktime(2026-03-29 02:30 isdst  1) -> 1774747800 2026-03-29T01:30:00Z; tm now 2026-03-29 03:30 isdst 1 gmtoff 7200
  mktime(2026-10-25 02:30 isdst  1) -> 1792891800 2026-10-25T01:30:00Z; tm now 2026-10-25 02:30 isdst 0 gmtoff 3600
== TZ=:Nowhere/Invalid (tzname GMT/GMT, timezone 0, daylight 0)
 US spring 2026-03-08 (10:00Z):
  localtime_r(2026-03-08T09:59:59Z) -> ok 2026-03-08 09:59:59 wday 0 yday 66 isdst 0 gmtoff 0 zone GMT
  localtime_r(2026-03-08T10:00:00Z) -> ok 2026-03-08 10:00:00 wday 0 yday 66 isdst 0 gmtoff 0 zone GMT
  localtime_r(2026-03-08T10:30:00Z) -> ok 2026-03-08 10:30:00 wday 0 yday 66 isdst 0 gmtoff 0 zone GMT
 US autumn 2026-11-01 (09:00Z):
  localtime_r(2026-11-01T08:00:00Z) -> ok 2026-11-01 08:00:00 wday 0 yday 304 isdst 0 gmtoff 0 zone GMT
  localtime_r(2026-11-01T08:59:59Z) -> ok 2026-11-01 08:59:59 wday 0 yday 304 isdst 0 gmtoff 0 zone GMT
  localtime_r(2026-11-01T09:00:00Z) -> ok 2026-11-01 09:00:00 wday 0 yday 304 isdst 0 gmtoff 0 zone GMT
  localtime_r(2026-11-01T09:30:00Z) -> ok 2026-11-01 09:30:00 wday 0 yday 304 isdst 0 gmtoff 0 zone GMT
 mktime around US spring:
  mktime(2026-03-08 01:30 isdst -1) -> 1772933400 2026-03-08T01:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff 0
  mktime(2026-03-08 02:30 isdst -1) -> 1772937000 2026-03-08T02:30:00Z; tm now 2026-03-08 02:30 isdst 0 gmtoff 0
  mktime(2026-03-08 03:30 isdst -1) -> 1772940600 2026-03-08T03:30:00Z; tm now 2026-03-08 03:30 isdst 0 gmtoff 0
  mktime(2026-03-08 01:30 isdst  0) -> 1772933400 2026-03-08T01:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff 0
  mktime(2026-03-08 02:30 isdst  0) -> 1772937000 2026-03-08T02:30:00Z; tm now 2026-03-08 02:30 isdst 0 gmtoff 0
  mktime(2026-03-08 03:30 isdst  0) -> 1772940600 2026-03-08T03:30:00Z; tm now 2026-03-08 03:30 isdst 0 gmtoff 0
  mktime(2026-03-08 01:30 isdst  1) -> 1772933400 2026-03-08T01:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff 0
  mktime(2026-03-08 02:30 isdst  1) -> 1772937000 2026-03-08T02:30:00Z; tm now 2026-03-08 02:30 isdst 0 gmtoff 0
  mktime(2026-03-08 03:30 isdst  1) -> 1772940600 2026-03-08T03:30:00Z; tm now 2026-03-08 03:30 isdst 0 gmtoff 0
 mktime around US autumn:
  mktime(2026-11-01 00:30 isdst -1) -> 1793493000 2026-11-01T00:30:00Z; tm now 2026-11-01 00:30 isdst 0 gmtoff 0
  mktime(2026-11-01 01:30 isdst -1) -> 1793496600 2026-11-01T01:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff 0
  mktime(2026-11-01 02:30 isdst -1) -> 1793500200 2026-11-01T02:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff 0
  mktime(2026-11-01 00:30 isdst  0) -> 1793493000 2026-11-01T00:30:00Z; tm now 2026-11-01 00:30 isdst 0 gmtoff 0
  mktime(2026-11-01 01:30 isdst  0) -> 1793496600 2026-11-01T01:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff 0
  mktime(2026-11-01 02:30 isdst  0) -> 1793500200 2026-11-01T02:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff 0
  mktime(2026-11-01 00:30 isdst  1) -> 1793493000 2026-11-01T00:30:00Z; tm now 2026-11-01 00:30 isdst 0 gmtoff 0
  mktime(2026-11-01 01:30 isdst  1) -> 1793496600 2026-11-01T01:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff 0
  mktime(2026-11-01 02:30 isdst  1) -> 1793500200 2026-11-01T02:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff 0
 local midnights 2026-03-08, -09 and 2026-11-01, -02:
  mktime(2026-03-08 00:00 isdst -1) -> 1772928000 2026-03-08T00:00:00Z; tm now 2026-03-08 00:00 isdst 0 gmtoff 0
  mktime(2026-03-09 00:00 isdst -1) -> 1773014400 2026-03-09T00:00:00Z; tm now 2026-03-09 00:00 isdst 0 gmtoff 0
  mktime(2026-11-01 00:00 isdst -1) -> 1793491200 2026-11-01T00:00:00Z; tm now 2026-11-01 00:00 isdst 0 gmtoff 0
  mktime(2026-11-02 00:00 isdst -1) -> 1793577600 2026-11-02T00:00:00Z; tm now 2026-11-02 00:00 isdst 0 gmtoff 0
== TZ=PST8PDT (tzname PST8PDT/PDT, timezone 28800, daylight 1)
 US spring 2026-03-08 (10:00Z):
  localtime_r(2026-03-08T09:59:59Z) -> ok 2026-03-08 01:59:59 wday 0 yday 66 isdst 0 gmtoff -28800 zone PST8PDT
  localtime_r(2026-03-08T10:00:00Z) -> ok 2026-03-08 03:00:00 wday 0 yday 66 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2026-03-08T10:30:00Z) -> ok 2026-03-08 03:30:00 wday 0 yday 66 isdst 1 gmtoff -25200 zone PDT
 US autumn 2026-11-01 (09:00Z):
  localtime_r(2026-11-01T08:00:00Z) -> ok 2026-11-01 01:00:00 wday 0 yday 304 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2026-11-01T08:59:59Z) -> ok 2026-11-01 01:59:59 wday 0 yday 304 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2026-11-01T09:00:00Z) -> ok 2026-11-01 01:00:00 wday 0 yday 304 isdst 0 gmtoff -28800 zone PST8PDT
  localtime_r(2026-11-01T09:30:00Z) -> ok 2026-11-01 01:30:00 wday 0 yday 304 isdst 0 gmtoff -28800 zone PST8PDT
 mktime around US spring:
  mktime(2026-03-08 01:30 isdst -1) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:30 isdst -1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 03:30 isdst -1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 01:30 isdst  0) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:30 isdst  0) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 03:30 isdst  0) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 01:30 isdst  1) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:30 isdst  1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
  mktime(2026-03-08 03:30 isdst  1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
 mktime around US autumn:
  mktime(2026-11-01 00:30 isdst -1) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -25200
  mktime(2026-11-01 01:30 isdst -1) -> 1793525400 2026-11-01T09:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 02:30 isdst -1) -> 1793529000 2026-11-01T10:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 00:30 isdst  0) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -25200
  mktime(2026-11-01 01:30 isdst  0) -> 1793525400 2026-11-01T09:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 02:30 isdst  0) -> 1793529000 2026-11-01T10:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 00:30 isdst  1) -> 1793518200 2026-11-01T07:30:00Z; tm now 2026-11-01 00:30 isdst 1 gmtoff -25200
  mktime(2026-11-01 01:30 isdst  1) -> 1793525400 2026-11-01T09:30:00Z; tm now 2026-11-01 01:30 isdst 0 gmtoff -28800
  mktime(2026-11-01 02:30 isdst  1) -> 1793529000 2026-11-01T10:30:00Z; tm now 2026-11-01 02:30 isdst 0 gmtoff -28800
 local midnights 2026-03-08, -09 and 2026-11-01, -02:
  mktime(2026-03-08 00:00 isdst -1) -> 1772956800 2026-03-08T08:00:00Z; tm now 2026-03-08 00:00 isdst 0 gmtoff -28800
  mktime(2026-03-09 00:00 isdst -1) -> 1773039600 2026-03-09T07:00:00Z; tm now 2026-03-09 00:00 isdst 1 gmtoff -25200
  mktime(2026-11-01 00:00 isdst -1) -> 1793516400 2026-11-01T07:00:00Z; tm now 2026-11-01 00:00 isdst 1 gmtoff -25200
  mktime(2026-11-02 00:00 isdst -1) -> 1793606400 2026-11-02T08:00:00Z; tm now 2026-11-02 00:00 isdst 0 gmtoff -28800
== range (TZ America/Los_Angeles)
  localtime_r(1960-07-01T12:00:01Z) -> ok 1960-07-01 05:00:01 wday 5 yday 182 isdst 1 gmtoff -25200 zone PDT
  localtime_r(1900-01-01T12:00:01Z) -> ok 1900-01-01 04:00:01 wday 1 yday 0 isdst 0 gmtoff -28800 zone PST
  localtime_r(2100-07-01T12:00:00Z) -> ok 2100-07-01 05:00:00 wday 4 yday 181 isdst 1 gmtoff -25200 zone PDT
  localtime_r(2400-01-15T12:00:00Z) -> ok 2400-01-15 04:00:00 wday 6 yday 14 isdst 0 gmtoff -28800 zone PST
== mktime normalisation (TZ America/Los_Angeles)
  mktime(2026-01-32 09:00 isdst -1) -> 1769965200 2026-02-01T17:00:00Z; tm now 2026-02-01 09:00 isdst 0 gmtoff -28800
  mktime(2026-13-01 09:00 isdst -1) -> 1798822800 2027-01-01T17:00:00Z; tm now 2027-01-01 09:00 isdst 0 gmtoff -28800
  mktime(2026-03-00 09:00 isdst -1) -> 1772298000 2026-02-28T17:00:00Z; tm now 2026-02-28 09:00 isdst 0 gmtoff -28800
  mktime(2026-03-07 25:30 isdst -1) -> 1772962200 2026-03-08T09:30:00Z; tm now 2026-03-08 01:30 isdst 0 gmtoff -28800
  mktime(2026-03-08 02:90 isdst -1) -> 1772965800 2026-03-08T10:30:00Z; tm now 2026-03-08 03:30 isdst 1 gmtoff -25200
== timing (TZ America/Los_Angeles)
  10000 localtime_r: 51625 us; 10000 mktime: 98126 us (114991)
== BDateTimeFormat with a zone, per instant
  2026-03-08T09:59:00Z: Los Angeles '03/08, 1:59 AM PST', Berlin '03/08, 10:59 AM GMT+1'
  2026-03-08T10:00:00Z: Los Angeles '03/08, 3:00 AM PDT', Berlin '03/08, 11:00 AM GMT+1'
  2026-11-01T08:30:00Z: Los Angeles '11/01, 1:30 AM PDT', Berlin '11/01, 9:30 AM GMT+1'
  2026-11-01T09:30:00Z: Los Angeles '11/01, 1:30 AM PST', Berlin '11/01, 10:30 AM GMT+1'
  2026-03-29T00:59:00Z: Los Angeles '03/28, 5:59 PM PDT', Berlin '03/29, 1:59 AM GMT+1'
  2026-03-29T01:00:00Z: Los Angeles '03/28, 6:00 PM PDT', Berlin '03/29, 3:00 AM GMT+2'
== system default locale: language 'en' conventions 'en'
== language en, conventions en (ID en): Use24HourClock 0
  GetStartOfWeek: 0x0 weekday 7 (1 = Monday, 7 = Sunday)
  GetMonthName(1): full 'January' medium 'Jan' short 'J'
  GetMonthName(2): full 'February' medium 'Feb' short 'F'
  GetMonthName(3): full 'March' medium 'Mar' short 'M'
  GetMonthName(4): full 'April' medium 'Apr' short 'A'
  GetMonthName(5): full 'May' medium 'May' short 'M'
  GetMonthName(6): full 'June' medium 'Jun' short 'J'
  GetMonthName(7): full 'July' medium 'Jul' short 'J'
  GetMonthName(8): full 'August' medium 'Aug' short 'A'
  GetMonthName(9): full 'September' medium 'Sep' short 'S'
  GetMonthName(10): full 'October' medium 'Oct' short 'O'
  GetMonthName(11): full 'November' medium 'Nov' short 'N'
  GetMonthName(12): full 'December' medium 'Dec' short 'D'
  GetDayName(1): full 'Monday' medium 'Mo' short 'M'
  GetDayName(2): full 'Tuesday' medium 'Tu' short 'T'
  GetDayName(3): full 'Wednesday' medium 'We' short 'W'
  GetDayName(4): full 'Thursday' medium 'Th' short 'T'
  GetDayName(5): full 'Friday' medium 'Fr' short 'F'
  GetDayName(6): full 'Saturday' medium 'Sa' short 'S'
  GetDayName(7): full 'Sunday' medium 'Su' short 'S'
  date full: pattern 'EEEE, MMMM d, y' text 'Tuesday, November 10, 2026' fields 4 2 8 1 
  date long: pattern 'MMMM d, y' text 'November 10, 2026' fields 2 8 1 
  date medium: pattern 'MMM d, y' text 'Nov 10, 2026' fields 2 8 1 
  date short: pattern 'M/d/yy' text '11/10/26' fields 2 8 1 
  BDateTimeFormat DAY|MONTH|YEAR at 13:05Z (GMT zone): 0x0 '11/10/2026'
  BDateTimeFormat WEEKDAY|DAY|MONTH|YEAR at 13:05Z (GMT zone): 0x0 'Tue, 11/10/2026'
  BDateTimeFormat MONTH|YEAR at 13:05Z (GMT zone): 0x0 '11/2026'
  BDateTimeFormat DAY|MONTH at 13:05Z (GMT zone): 0x0 '11/10'
  BDateTimeFormat WEEKDAY|DAY|MONTH at 13:05Z (GMT zone): 0x0 'Tue, 11/10'
  BDateTimeFormat YEAR at 13:05Z (GMT zone): 0x0 '2026'
  BDateTimeFormat DAY at 13:05Z (GMT zone): 0x0 '10'
  BDateTimeFormat MONTH at 13:05Z (GMT zone): 0x0 '11'
  BDateTimeFormat HOUR|MINUTE at 13:05Z (GMT zone): 0x0 '1:05 PM'
  BDateTimeFormat HOUR|MINUTE|AM_PM at 13:05Z (GMT zone): 0x0 '1:05 PM'
  BDateTimeFormat HOUR at 13:05Z (GMT zone): 0x0 '1 PM'
  BDateTimeFormat HOUR|AM_PM at 13:05Z (GMT zone): 0x0 '1 PM'
  BTimeFormat 13:05Z short '1:05 PM' medium '1:05:00 PM'
  explicit Use24HourClock 1: short '13:05 '
== language en, conventions en_US (ID en_US): Use24HourClock 0
  GetStartOfWeek: 0x0 weekday 7 (1 = Monday, 7 = Sunday)
  GetMonthName(1): full 'January' medium 'Jan' short 'J'
  GetMonthName(2): full 'February' medium 'Feb' short 'F'
  GetMonthName(3): full 'March' medium 'Mar' short 'M'
  GetMonthName(4): full 'April' medium 'Apr' short 'A'
  GetMonthName(5): full 'May' medium 'May' short 'M'
  GetMonthName(6): full 'June' medium 'Jun' short 'J'
  GetMonthName(7): full 'July' medium 'Jul' short 'J'
  GetMonthName(8): full 'August' medium 'Aug' short 'A'
  GetMonthName(9): full 'September' medium 'Sep' short 'S'
  GetMonthName(10): full 'October' medium 'Oct' short 'O'
  GetMonthName(11): full 'November' medium 'Nov' short 'N'
  GetMonthName(12): full 'December' medium 'Dec' short 'D'
  GetDayName(1): full 'Monday' medium 'Mo' short 'M'
  GetDayName(2): full 'Tuesday' medium 'Tu' short 'T'
  GetDayName(3): full 'Wednesday' medium 'We' short 'W'
  GetDayName(4): full 'Thursday' medium 'Th' short 'T'
  GetDayName(5): full 'Friday' medium 'Fr' short 'F'
  GetDayName(6): full 'Saturday' medium 'Sa' short 'S'
  GetDayName(7): full 'Sunday' medium 'Su' short 'S'
  date full: pattern 'EEEE, MMMM d, y' text 'Tuesday, November 10, 2026' fields 4 2 8 1 
  date long: pattern 'MMMM d, y' text 'November 10, 2026' fields 2 8 1 
  date medium: pattern 'MMM d, y' text 'Nov 10, 2026' fields 2 8 1 
  date short: pattern 'M/d/yy' text '11/10/26' fields 2 8 1 
  BDateTimeFormat DAY|MONTH|YEAR at 13:05Z (GMT zone): 0x0 '11/10/2026'
  BDateTimeFormat WEEKDAY|DAY|MONTH|YEAR at 13:05Z (GMT zone): 0x0 'Tue, 11/10/2026'
  BDateTimeFormat MONTH|YEAR at 13:05Z (GMT zone): 0x0 '11/2026'
  BDateTimeFormat DAY|MONTH at 13:05Z (GMT zone): 0x0 '11/10'
  BDateTimeFormat WEEKDAY|DAY|MONTH at 13:05Z (GMT zone): 0x0 'Tue, 11/10'
  BDateTimeFormat YEAR at 13:05Z (GMT zone): 0x0 '2026'
  BDateTimeFormat DAY at 13:05Z (GMT zone): 0x0 '10'
  BDateTimeFormat MONTH at 13:05Z (GMT zone): 0x0 '11'
  BDateTimeFormat HOUR|MINUTE at 13:05Z (GMT zone): 0x0 '1:05 PM'
  BDateTimeFormat HOUR|MINUTE|AM_PM at 13:05Z (GMT zone): 0x0 '1:05 PM'
  BDateTimeFormat HOUR at 13:05Z (GMT zone): 0x0 '1 PM'
  BDateTimeFormat HOUR|AM_PM at 13:05Z (GMT zone): 0x0 '1 PM'
  BTimeFormat 13:05Z short '1:05 PM' medium '1:05:00 PM'
  explicit Use24HourClock 1: short '13:05 '
== language en, conventions en_GB (ID en_GB): Use24HourClock 1
  GetStartOfWeek: 0x0 weekday 1 (1 = Monday, 7 = Sunday)
  GetMonthName(1): full 'January' medium 'Jan' short 'J'
  GetMonthName(2): full 'February' medium 'Feb' short 'F'
  GetMonthName(3): full 'March' medium 'Mar' short 'M'
  GetMonthName(4): full 'April' medium 'Apr' short 'A'
  GetMonthName(5): full 'May' medium 'May' short 'M'
  GetMonthName(6): full 'June' medium 'Jun' short 'J'
  GetMonthName(7): full 'July' medium 'Jul' short 'J'
  GetMonthName(8): full 'August' medium 'Aug' short 'A'
  GetMonthName(9): full 'September' medium 'Sept' short 'S'
  GetMonthName(10): full 'October' medium 'Oct' short 'O'
  GetMonthName(11): full 'November' medium 'Nov' short 'N'
  GetMonthName(12): full 'December' medium 'Dec' short 'D'
  GetDayName(1): full 'Monday' medium 'Mo' short 'M'
  GetDayName(2): full 'Tuesday' medium 'Tu' short 'T'
  GetDayName(3): full 'Wednesday' medium 'We' short 'W'
  GetDayName(4): full 'Thursday' medium 'Th' short 'T'
  GetDayName(5): full 'Friday' medium 'Fr' short 'F'
  GetDayName(6): full 'Saturday' medium 'Sa' short 'S'
  GetDayName(7): full 'Sunday' medium 'Su' short 'S'
  date full: pattern 'EEEE d MMMM y' text 'Tuesday 10 November 2026' fields 4 8 2 1 
  date long: pattern 'd MMMM y' text '10 November 2026' fields 8 2 1 
  date medium: pattern 'd MMM y' text '10 Nov 2026' fields 8 2 1 
  date short: pattern 'dd/MM/y' text '10/11/2026' fields 8 2 1 
  BDateTimeFormat DAY|MONTH|YEAR at 13:05Z (GMT zone): 0x0 '11/10/2026'
  BDateTimeFormat WEEKDAY|DAY|MONTH|YEAR at 13:05Z (GMT zone): 0x0 'Tue, 11/10/2026'
  BDateTimeFormat MONTH|YEAR at 13:05Z (GMT zone): 0x0 '11/2026'
  BDateTimeFormat DAY|MONTH at 13:05Z (GMT zone): 0x0 '11/10'
  BDateTimeFormat WEEKDAY|DAY|MONTH at 13:05Z (GMT zone): 0x0 'Tue, 11/10'
  BDateTimeFormat YEAR at 13:05Z (GMT zone): 0x0 '2026'
  BDateTimeFormat DAY at 13:05Z (GMT zone): 0x0 '10'
  BDateTimeFormat MONTH at 13:05Z (GMT zone): 0x0 '11'
  BDateTimeFormat HOUR|MINUTE at 13:05Z (GMT zone): 0x0 '1:05 pm'
  BDateTimeFormat HOUR|MINUTE|AM_PM at 13:05Z (GMT zone): 0x0 '1:05 pm'
  BDateTimeFormat HOUR at 13:05Z (GMT zone): 0x0 '1 pm'
  BDateTimeFormat HOUR|AM_PM at 13:05Z (GMT zone): 0x0 '1 pm'
  BTimeFormat 13:05Z short '13:05' medium '13:05:00'
  explicit Use24HourClock 1: short '13:05'
== language de, conventions de_DE (ID de_DE): Use24HourClock 1
  GetStartOfWeek: 0x0 weekday 1 (1 = Monday, 7 = Sunday)
  GetMonthName(1): full 'Januar' medium 'Jan' short 'J'
  GetMonthName(2): full 'Februar' medium 'Feb' short 'F'
  GetMonthName(3): full 'März' medium 'Mär' short 'M'
  GetMonthName(4): full 'April' medium 'Apr' short 'A'
  GetMonthName(5): full 'Mai' medium 'Mai' short 'M'
  GetMonthName(6): full 'Juni' medium 'Jun' short 'J'
  GetMonthName(7): full 'Juli' medium 'Jul' short 'J'
  GetMonthName(8): full 'August' medium 'Aug' short 'A'
  GetMonthName(9): full 'September' medium 'Sep' short 'S'
  GetMonthName(10): full 'Oktober' medium 'Okt' short 'O'
  GetMonthName(11): full 'November' medium 'Nov' short 'N'
  GetMonthName(12): full 'Dezember' medium 'Dez' short 'D'
  GetDayName(1): full 'Montag' medium 'Mo.' short 'M'
  GetDayName(2): full 'Dienstag' medium 'Di.' short 'D'
  GetDayName(3): full 'Mittwoch' medium 'Mi.' short 'M'
  GetDayName(4): full 'Donnerstag' medium 'Do.' short 'D'
  GetDayName(5): full 'Freitag' medium 'Fr.' short 'F'
  GetDayName(6): full 'Samstag' medium 'Sa.' short 'S'
  GetDayName(7): full 'Sonntag' medium 'So.' short 'S'
  date full: pattern 'EEEE, d. MMMM y' text 'Dienstag, 10. November 2026' fields 4 8 2 1 
  date long: pattern 'd. MMMM y' text '10. November 2026' fields 8 2 1 
  date medium: pattern 'dd.MM.y' text '10.11.2026' fields 8 2 1 
  date short: pattern 'dd.MM.yy' text '10.11.26' fields 8 2 1 
  BDateTimeFormat DAY|MONTH|YEAR at 13:05Z (GMT zone): 0x0 '10.11.2026'
  BDateTimeFormat WEEKDAY|DAY|MONTH|YEAR at 13:05Z (GMT zone): 0x0 'Di., 10.11.2026'
  BDateTimeFormat MONTH|YEAR at 13:05Z (GMT zone): 0x0 '11.2026'
  BDateTimeFormat DAY|MONTH at 13:05Z (GMT zone): 0x0 '10.11.'
  BDateTimeFormat WEEKDAY|DAY|MONTH at 13:05Z (GMT zone): 0x0 'Di., 10.11.'
  BDateTimeFormat YEAR at 13:05Z (GMT zone): 0x0 '2026'
  BDateTimeFormat DAY at 13:05Z (GMT zone): 0x0 '10'
  BDateTimeFormat MONTH at 13:05Z (GMT zone): 0x0 '11'
  BDateTimeFormat HOUR|MINUTE at 13:05Z (GMT zone): 0x0 '1:05 PM'
  BDateTimeFormat HOUR|MINUTE|AM_PM at 13:05Z (GMT zone): 0x0 '1:05 PM'
  BDateTimeFormat HOUR at 13:05Z (GMT zone): 0x0 '1 Uhr PM'
  BDateTimeFormat HOUR|AM_PM at 13:05Z (GMT zone): 0x0 '1 Uhr PM'
  BTimeFormat 13:05Z short '13:05' medium '13:05:00'
  explicit Use24HourClock 1: short '13:05'
== BDateFormat() default: start of week 7, month 11 'November'
```

## Output, run 2 (verbatim)

```
compile exit 0
== before 1970 (TZ America/Los_Angeles)
  -1 (1969-12-31T23:59:59Z): -1 gmtime_r 1969-12-31 23:59:59, localtime_r 1969-12-31 15:59:59 gmtoff -28800
  -299592000 (1960-07-01T12:00:00Z): -299592000 gmtime_r 1960-07-04 12:00:00, localtime_r 1960-07-04 05:00:00 gmtoff -25200
  -2208945600 (1900-01-01T12:00:00Z): -2208945600 gmtime_r 1900-01-01 12:00:00, localtime_r 1900-01-01 04:00:00 gmtoff -28800
  -1500 (1969-12-31T23:35:00Z): -1500 gmtime_r 1969-12-31 23:35:00, localtime_r 1969-12-31 15:35:00 gmtoff -28800
  timegm(1960-07-01 12:00:00) = -299851199 (exact -299592000)
  timegm(1969-12-31 23:59:59) = 0 (exact -1)
  timegm(1970-01-01 00:00:01) = 1 (exact 1)
== BDateFormat::SetDateFormat with derived patterns, GMT zone, 2026-11-10T12:00:00Z
  en/en_US (long 'MMMM d, y'): 'MMMM y' -> 0x0 'November 2026'
  en/en_US (long 'MMMM d, y'): 'MMMM d' -> 0x0 'November 10'
  en/en_GB (long 'd MMMM y'): 'MMMM y' -> 0x0 'November 2026'
  en/en_GB (long 'd MMMM y'): 'd MMMM' -> 0x0 '10 November'
  de/de_DE (long 'd. MMMM y'): 'MMMM y' -> 0x0 'November 2026'
  de/de_DE (long 'd. MMMM y'): 'd. MMMM' -> 0x0 '10. November'
  es/es_ES (long 'd 'de' MMMM 'de' y'): 'MMMM 'de' y' -> 0x0 'noviembre de 2026'
  es/es_ES (long 'd 'de' MMMM 'de' y'): 'd 'de' MMMM' -> 0x0 '10 de noviembre'
  ja/ja_JP (long 'y年M月d日'): 'y年M月' -> 0x0 '2026年11月'
== bytes of short times (13:05Z, GMT zone)
  en_US explicit24 -1: '1:05 PM' bytes 31 3a 30 35 e2 80 af 50 4d
  en_US explicit24 1: '13:05 ' bytes 31 33 3a 30 35 e2 80 af
  en_GB explicit24 -1: '13:05' bytes 31 33 3a 30 35
  en_GB explicit24 0: '01:05 pm' bytes 30 31 3a 30 35 20 70 6d
  de_DE explicit24 -1: '13:05' bytes 31 33 3a 30 35
== BDateFormat::Format honours the zone argument (2026-11-11T03:00:00Z)
  GMT '11 November 2026', Los Angeles '10 November 2026'
```
