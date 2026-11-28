# src/calendar

Calendar, the Calendar application (user-visible name "Calendar", signature `kCalCalendarSignature`, `B_SINGLE_LAUNCH`). Specification: `docs/design/calendar-app.md`, superseded in part by `docs/design/standalone-calendar.md`. It shows the events of the local files in `~/Calendar` (`model/CalRoot.h`) from their `CAL:*` and `PIM:*` attributes. The old `~/calendar` tree is not read.

- `main.cpp`, `CalendarApp.*`: the application; opens the main window (CA-0), then the options of section 5.4, the stores and the loopers (CA-6), and opening files (CA-12).
- `MainWindow.*`: window `main`, title "Calendar"; closing it quits the application. Empty in CA-0; the shell of section 2.1 is CA-6.
- `ViewInterface.h`: `CalView`, `CalContext` and the `kCalMsg*` requests, the interface between the main window and the day, week, month and year views (section 6.1).
- `UiNames.h`: the name of every window and control; tests and acceptance scripts address them by these names.
- `model/`: UI-free logic (time, events, sources, queries, store, editing, search, settings, import), unit-tested without windows.
- `layout/`: the layout maths of section 6 (CA-3).
- `CalReplicantHost.*`, `ui/CalReplicant.*`: the day, week, month and year views as Desktop replicants (`docs/design/replicants.md`). Tracker loads them from this executable, so a build must never overwrite a Calendar that Tracker has loaded: the Makefile links to a temporary file and renames it into place.
- `ui/`: views and windows; `ui/SubscriptionsWindow.*` are the subscription windows of `standalone-calendar.md` section 9, whose file work is `model/CalSubscriptionIo.*` on cal:io.

The files in `model/` and `ui/` start as stubs of package CA-0 (declarations only, no bodies) and are replaced by their owning packages (section 8.2), which keep the names and signatures.

`make -C src/calendar catkeys` writes `locales/en.catkeys` (or `CATKEYS_OUT=<file>`) from the `B_TRANSLATE` keys of every source. The icon (CA-I, CA-13) and the supported file type `text/calendar` (CA-12) are not in the resources yet.
