# Contributing to Haiku Calendar

This file is for people who build, test or change Haiku Calendar. If you only want to use it, see `README.md`.

The Calendar and Event applications for Haiku, with calendar subscriptions, their own build and package (`haiku_calendar`). They moved out of the Enhanced Mail repository on 2026-11-17 with their history and are now standalone (`docs/design/standalone-calendar.md`): they need no Enhanced Mail package or checkout, to build or to run.

## What is in the repository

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

The package version comes from `config.mk` (`<HC_VERSION>~test<counter>-<revision>`, for example `0.1.0~test1-1`); raise the counter with `make package HC_PACKAGE_TEST_COUNTER=2`.

## Building from HiLo

`Calendar.hiloproj` opens the tree in the HiLo Developer Studio IDE, whose own generated Makefiles build `cal` (libcal.a), `Calendar`, `Event`, `calendar_sync` and `ical` into `build/<target>-<Debug|Release>/`. It duplicates the make build, which stays the canonical one: packages, tests, catkeys and the checks come from `make` only, and a source added or removed under `src/` must be added to the project file too.

- Run `make` once first (and after a version or signature change in `config.mk` or the top-level `Makefile`): HiLo cannot generate `build/dev/gen/HaikuCalendar/BuildConfig.h` or the `calendar_sync` rdef (`build/dev/obj/sync/calendar_sync.rdef`) that it reads. The Release configuration reads `build/release/gen`, so it also needs `make RELEASE=1 gen`.
- Build `cal` before the other targets, and again after a change in `src/libcal`: HiLo builds one target at a time, has no dependencies between targets, and does not relink a program when libcal.a changes.
- `Calendar` and `Event` are built without their resources: their rdefs import the icons from `artwork/hvif`, and HiLo runs `rc` without `-I`. They have no icons, no app flags and no supported types, and mimeset gives them none. `calendar_sync` gets the dev rdef in both configurations.
- `ical` comes out as `build/ical-<config>/libical.so`, not `addons/sources/ical`, so the dev `calendar_sync` (which loads its add-ons from `build/dev/addons`) does not see it.
- HiLo keeps the file in its canonical form and drops comments when it saves, so put notes about it here, not in the file.

## Dev and release builds

A dev build (`make`) uses `-dev` signatures and names and its own settings folder (`HaikuCalendar-dev`), so it can run beside an installed release. A release build (`make RELEASE=1`) has the real signatures. `tools/build-package.sh` (run by `make package`) refuses anything that is not a complete release build and checks the staged tree for dev-only strings (`tools/check-release-clean.sh`). A dev build's Desktop replicants carry the `-dev` signature, so remove them from a Desktop that is not a test box.

## Layout

- `src/calendar`, `src/event`, `src/sync`, `src/addons/sources/ical`, `src/libcal` - the programs, the add-on and the library
- `src/testhook` - a copy of the Enhanced Mail Settings application's UI test hook
- `artwork` - the icons (SVG sources and the HVIF files the rdef templates import)
- `tests/unit/<area>` - one test runner per area; `tests/harness` the test harness; `tests/support` shared test helpers
- `packaging`, `tools/build-package.sh`, `tests/packaging` - the package (programs, add-on, launch file, scripts) and its checks
- `tools` - build, package and check scripts (`check-exports.sh`, `check-provenance.sh`, `check-release-clean.sh`, `sync-to-box.sh`, icon tools)

Per-program notes are in `src/calendar/README.md` and `src/event/README.md`.

## Documentation for developers

See `docs/README.md`. In short:

- `docs/design/` - the design documents: `calendar-app.md`, `event-app.md`, `standalone-calendar.md` (libcal, subscriptions, sync server, packaging, what is out of scope) and `replicants.md` (Desktop replicants).
- `docs/spikes/` - the results of the early experiments (local time and the Locale Kit; the standalone phase 0 spike).
- `docs/HARDWARE-TEST.md` - the manual hardware test, carried over from Enhanced Mail.
- `packaging/TESTING.txt` ships in the package as the testers' notes; it also lists the manual developer checks of the subscription add-on and of the replicants.

## Packaging checks

`make test-package` runs `tests/packaging`. `tools/build-package.sh` never installs the package. Never overwrite an installed or loaded Calendar in place (`cp` over it): Tracker crashes on its next draw. `make` renames new binaries into place instead.

## Conventions

Keep changes small and tied to the request. User-visible strings go through `B_TRANSLATE`; window and control names live in `src/calendar/UiNames.h`. Do not edit `packaging/TESTING.txt` casually: it is part of the package.

## History

Calendar and Event were developed in the Enhanced Mail repository and moved here on 2026-11-17 with their history.

## License

MIT, see `LICENSE` and `THIRD_PARTY.md`.
