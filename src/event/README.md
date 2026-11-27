# src/event

Event, the Event application of the Calendar (user-visible name "Event", signature `kCalEventSignature`, `B_SINGLE_LAUNCH`). Specification: `docs/design/note-event-apps.md` Part C. It edits one event per window, as People edits one person: an event file below the calendar root (`~/Calendar`: `src/calendar/model/CalRoot.h`) opens its event window, any other `.ics` file the import preview ("Add to calendar"), no file a new event at the next full hour.

- `main.cpp`, `EventApp.*`: the application; the zone, locale, calendar sources and the `cal:io` looper the windows need, the options (dev builds: `--calendar-root`, `--settings-dir`), opening files, the settings the windows report (shared with the Calendar), quitting after the last window.
- The windows, the model and the button icons are the Calendar's, listed in `src/calendar/shared.mk` and compiled again here.

The release build declares `text/calendar` as a supported type only; it never becomes the type's preferred application by itself.
