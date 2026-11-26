# src/event

Event, the Event application of the Enhanced Mail Daemon (user-visible name "Event", signature `kCalEventSignature`, `B_SINGLE_LAUNCH`). Specification: `docs/design/note-event-apps.md` Part C. It edits one event per window, as People edits one person: an event file below the calendar root (`EmPaths::CalendarRoot()`, or `~/Calendar` without an account that syncs calendars: `src/calendar/model/CalMode.h`) opens its event window, any other `.ics` file the import preview ("Add to calendar"), no file a new event at the next full hour.

- `main.cpp`, `EventApp.*`: the application; the zone, locale, calendar sources and the `cal:io` looper the windows need, the options (dev builds: `--calendar-root`, `--settings-dir`, `--daemon`), opening files, the settings the windows report (shared with the Calendar), quitting after the last window.
- The windows, the model and the button icons are the Calendar's, listed in `src/calendar/shared.mk` and compiled again here.

The release build declares `text/calendar` as a supported type only; it never becomes the type's preferred application by itself.
