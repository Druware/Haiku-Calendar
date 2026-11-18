# Haiku Calendar

The Calendar and Event applications of the Enhanced Mail daemon for Haiku, with their own build and package (`haiku_calendar`). They moved out of the Enhanced Mail repository on 2026-11-17 with their history; the signatures are unchanged, and the programs, formerly `EnhancedMailCalendar` and `EnhancedMailEvent`, are now named `Calendar` and `Event`.

- `src/calendar` builds `Calendar`: the events the daemon syncs into `~/calendar` in day, week, month and year views, with editing, drags, search and a preview for `.ics` files. See `docs/design/calendar-app.md`.
- `src/event` builds `Event`: one event file per window, sharing the Calendar's event window and model (`src/calendar/shared.mk`). See `docs/design/event-app.md`.

Neither application talks to a server: they write event files and the daemon syncs them. Without an Enhanced Mail account that syncs calendars (an enabled account with its calendar service enabled, checked at launch), both work on local files in `~/Calendar` instead (`src/calendar/model/CalMode.h`): a first calendar `~/Calendar/Local/Calendar` is created when there is none, and the event and import windows do not show the calendar menu.

## The Enhanced Mail kit

Both applications link the kit statically (`libenhancedmail.a`, with the archives `libnetservices.a` and `libshared.a` of `haiku_devel` it needs) and include its headers and its generated `BuildConfig.h` (signatures, dev or release names). The build takes them from a checkout of the Enhanced Mail repository, `EM_KIT_DIR` (default: `../EnhancedEmailDaemon`, else `/Data/Sources/repos/HaikuEnhancedMailDaemon`; set it for any other place); `make` builds the kit there first (`make -C $EM_KIT_DIR kit`). Without a checkout, a release build uses an installed `enhanced_mail_devel` package under `EM_PREFIX` (default `/boot/home/config`; the archive in `develop/lib`). The `haiku_calendar` package therefore needs neither `enhanced_mail` nor `enhanced_mail_devel` at run time; `make package` refuses a kit whose version line is not the one of `HC_KIT_MIN` (`config.mk`).

## Building on Haiku

Requires the Haiku development tools (gcc, make, rc, xres, mimeset, collectcatkeys) and the kit above.

    make                       # dev build into build/dev/ (dev kit, -dev signatures)
    make test                  # the unit runners and the package checks, dev build only
    make test-<area>           # one runner, tests/unit/<area>
    make RELEASE=1             # release build into build/release/
    make package               # build/package/haiku_calendar-<version>-<arch>.hpkg (x86_64 or arm64)
    make clean

There is no `make install`: the package is the only way to install. `tools/sync-to-box.sh` copies the tree to the Haiku box and runs make there (into `/Data/Sources/build/hc-<name>`); set `EM_KIT_DIR` on the make line to the mail tree built on the box.

## Layout

- `src/calendar`, `src/event` - the applications
- `src/testhook` - a copy of the Enhanced Mail Settings application's UI test hook
- `artwork` - the icons (SVG sources and the HVIF files the rdef templates import)
- `tests/unit/<area>` - one test runner per area; `tests/harness` the test harness; `tests/support` shared test helpers
- `packaging`, `tools/build-package.sh`, `tests/packaging` - the package and its checks

## License

MIT, see `LICENSE` and `THIRD_PARTY.md`.
