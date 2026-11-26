# src/calendar

Calendar, the Calendar application of the Enhanced Mail Daemon (user-visible name "Calendar", signature `kCalCalendarSignature`, `B_SINGLE_LAUNCH`). Specification: `docs/design/calendar-app.md`. It shows the events the daemon syncs into `EmPaths::CalendarRoot()` (`~/calendar`, dev builds `~/calendar-dev`) from their `CAL:*` and `PIM:*` attributes and never talks to a server. Without an account that syncs calendars it uses local files in `~/Calendar` instead (`model/CalMode.h`; "Sync now" is disabled and the event windows hide the calendar menu).

- `main.cpp`, `CalendarApp.*`: the application; opens the main window (CA-0), then the options of section 5.4, the stores and the loopers (CA-6), and opening files (CA-12).
- `MainWindow.*`: window `main`, title "Calendar"; closing it quits the application. Empty in CA-0; the shell of section 2.1 is CA-6.
- `ViewInterface.h`: `CalView`, `CalContext` and the `kCalMsg*` requests, the interface between the main window and the day, week, month and year views (section 6.1).
- `UiNames.h`: the name of every window and control; tests and acceptance scripts address them by these names.
- `model/`: UI-free logic (time, events, sources, queries, store, editing, search, settings, sync nudge, import), unit-tested without windows.
- `layout/`: the layout maths of section 6 (CA-3).
- `ui/`: views and windows.

The files in `model/` and `ui/` start as stubs of package CA-0 (declarations only, no bodies) and are replaced by their owning packages (section 8.2), which keep the names and signatures.

`make -C src/calendar catkeys` writes `locales/en.catkeys` (or `CATKEYS_OUT=<file>`) from the `B_TRANSLATE` keys of every source. The icon (CA-I, CA-13) and the supported file type `text/calendar` (CA-12) are not in the resources yet.
