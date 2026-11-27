# Haiku Calendar

The Calendar and Event applications for Haiku, with calendar subscriptions, their own build and package (`haiku_calendar`). They moved out of the Enhanced Mail repository on 2026-11-17 with their history and are now standalone (`docs/design/standalone-calendar.md`): they need no Enhanced Mail package or checkout, to build or to run.

- `src/calendar` builds `Calendar`: the local events in `~/Calendar` in day, week, month and year views, with editing, drags, search, a preview for `.ics` files and the subscriptions window. See `docs/design/calendar-app.md`.
- `src/event` builds `Event`: one event file per window, sharing the Calendar's event window and model (`src/calendar/shared.mk`). See `docs/design/event-app.md`.
- `src/sync` builds `calendar_sync`: the background server (no window) that keeps the subscribed calendars in `~/Calendar/Subscriptions` up to date, read-only, through its source add-ons. The launch daemon starts it at login (`packaging/launch/haiku-calendar-sync`, a `job`), and the Calendar starts it when needed.
- `src/addons/sources/ical` builds the `ical` source add-on: webcal, https, http and file feeds.
- `src/libcal` is the shared library (event files, attributes, iCalendar, paths, log, subscription settings), linked statically.

## Building on Haiku

Requires the Haiku development tools (gcc, make, rc, xres, mimeset, collectcatkeys) and `haiku_devel` (the private `netservices` headers and `libnetservices.a`, `libshared.a` the add-on links statically).

    make                       # dev build into build/dev/ (-dev signatures and names)
    make test                  # the unit runners and the package checks, dev build only
    make test-<area>           # one runner, tests/unit/<area>
    make test-package          # the package checks only
    make RELEASE=1             # release build into build/release/
    make package               # build/package/haiku_calendar-<version>-<arch>.hpkg (x86_64 or arm64)
    make clean

There is no `make install`: the package is the only way to install. `tools/sync-to-box.sh` copies the tree to the Haiku box and runs make there (into `/Data/Sources/build/hc-<name>`).

## Layout

- `src/calendar`, `src/event`, `src/sync`, `src/addons/sources/ical`, `src/libcal` - the programs, the add-on and the library
- `src/testhook` - a copy of the Enhanced Mail Settings application's UI test hook
- `artwork` - the icons (SVG sources and the HVIF files the rdef templates import)
- `tests/unit/<area>` - one test runner per area; `tests/harness` the test harness; `tests/support` shared test helpers
- `packaging`, `tools/build-package.sh`, `tests/packaging` - the package (programs, add-on, launch file, scripts) and its checks

## License

MIT, see `LICENSE` and `THIRD_PARTY.md`.
