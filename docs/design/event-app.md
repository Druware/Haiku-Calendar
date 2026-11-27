# Calendar Icons and the Event Application

Superseded in part by `standalone-calendar.md`: the Calendar and Event no longer have a daemon mode. They always work on local files in `~/Calendar`; the old `~/calendar` tree is not read. There is no sync nudge, no "Sync now" item and no `--daemon` option, and every text that named the daemon, the server or `emctl` was reworded (section 4 there). The daemon passages below are kept as history.

Copied on 2026-11-17 from Parts B and C (sections 3 to 6) of `docs/design/note-event-apps.md` of the Enhanced Mail repository, when the Calendar and Event applications moved here; the section numbers are kept, so references to note-event-apps.md 3.x to 6.x in the sources resolve here. Part A (the Note application) stays in that repository.

## 3. Part B: Calendar button icons

### 3.1 Inventory (read in `src/calendar/MainWindow.cpp` and `ui/`)

| Place | Control | Today | Proposal |
|---|---|---|---|
| Toolbar | `fSidebarButton` "Calendars" (toggles the sidebar) | text | icon `CalSidebar` (list panel) and the text, tooltip kept |
| Toolbar | `fPreviousButton` "<", `fNextButton` ">" | text glyphs | icon only (`CalPrevious`, `CalNext`), tooltips "Previous" and "Next" (new strings), empty label |
| Toolbar | `fTodayButton` "Today" | text | text only |
| Toolbar | `SegmentedControl` Day/Week/Month/Year | custom-drawn labels | unchanged; no meaningful icons |
| Toolbar | `fNewButton` "+" | text glyph | icon only (`CalNewEvent`, a calendar page with a plus), tooltip "New event" kept |
| Toolbar | `fSearch` text control | label | unchanged |
| EventWindow | Save, Cancel, Delete | text | icon and text (`CalSave`, `CalCancel`, `CalDelete`) |
| EventWindow | stale bar Reload and "Keep my version" | text | unchanged |
| ImportWindow | Cancel, "Add to calendar" | text | Cancel gets `CalCancel` (reuse); Add stays text |
| SidebarView | popup menu only | n/a | none |

Seven icons: `CalPrevious`, `CalNext`, `CalNewEvent`, `CalSidebar`, `CalSave`, `CalCancel`, `CalDelete`.

### 3.2 How

- Artwork: `artwork/CalPrevious.svg` ... on the 64x64 viewBox, original shapes (chevrons, a plus, a check, a cross, a bin, a panel), the subset `tools/svg2hvif.py` accepts (absolute path commands, circle, rect, no groups); converted with `tools/svg2hvif.py --tree artwork artwork/hvif` and rendered once with `tools/hvif-render.sh` on the box. Monochrome-ish with one accent so they read on the button background in light and dark themes; colours use `ui_color`-neutral greys only (HVIF has fixed colours; UNVERIFIED how they look on a dark UI theme, the box check names it).
- Resources: the rdef lists `resource(n, "cal:previous") #'VICN' import "CalPrevious.hvif";` for each; the `RSRC` rule of `src/calendar/Makefile` gains the files as prerequisites. Loading: new `ui/CalIcons.{h,cpp}` with one function `BBitmap* CalLoadIcon(const char* name, float size)`: `be_app->AppResources()->LoadResource(B_VECTOR_ICON_TYPE, name, &length)`, then `BIconUtils::GetVectorIcon` into a `BBitmap(B_RGBA32)` of `size` pixels (the deskbar does the same, `DeskbarIcon.cpp:361`). Size: `ceilf(be_plain_font->Size() * 1.3)` rounded up to a multiple of 4, so it follows the user's font; `be_control_look->ComposeIconSize` is the alternative when the box headers confirm it returns a fixed set of sizes (it exists, `ControlLook.h:105`, UNVERIFIED for non-standard sizes). A failed load returns NULL and the button keeps its text (a missing icon never hides a function, so the label is not emptied when the load fails: the label is set only after the icon loaded).
- `BButton::SetIcon(const BBitmap*, uint32 flags)` exists (`Button.h:84`) and copies the bitmap; the helper's bitmap is deleted by the caller after the call.
- Accessibility: Haiku has no accessibility API; the tooltip carries the name, and the button's name (`kUiMainToolbar*` in `UiNames.h`) and its `BMessage` are unchanged, so scripts and tests that find buttons by name keep working. Tests that find a button by its label ("<", ">", "+") are the only ones that change (`tests/unit/calendar_shell`, `calendar_editor`).
- Stock icons: none to reuse. Haiku's public Interface Kit has no icon set or toolbar (the `BToolBar` and `BIconButton` of Haiku's own apps are private to `libshared`, not installed headers), and reading icons from the resources of system applications is not acceptable. So the artwork is ours.

## 4. Part B work packages

| Pkg | Title | Owns | Depends on | Tests |
|---|---|---|---|---|
| CB-1 | Icon artwork and loader | `artwork/Cal*.svg`, `artwork/hvif/Cal*.hvif`, `src/calendar/ui/CalIcons.{h,cpp}`, `src/calendar/Calendar.rdef.in`, `src/calendar/Makefile` (rsrc prerequisites), `tests/unit/calendar_shell` new case: every named resource loads and renders non-empty at 16 and 24 px | none | `calendar_shell`, `appicons` |
| CB-2 | Toolbar icons | `src/calendar/MainWindow.cpp`, `tests/unit/calendar_shell` (label lookups) | CB-1 | `calendar_shell` |
| CB-3 | Event window icons | `src/calendar/ui/EventWindow.cpp` (button construction only, around lines 1277 and 2135), `tests/unit/calendar_editor` (label lookups) | CB-1 | `calendar_editor`, `calendar_open` (ImportWindow Cancel) |

CB-2 and CB-3 run in parallel; they touch different files. CB-3 must finish before EV-1 starts (both edit `EventWindow.cpp`; EV-1 only edits it if a shared-code issue shows up, section 5.2).

## 5. Part C: the Event application

### 5.1 What Calendar does today

- Event files are iCalendar files of MIME type `text/calendar` (`EM_PIM_EVENT_TYPE`, `PimFiles.h:128`) below `<calendar root>/<account name>/<calendar>/` (dev `calendar-dev`); the rdef registers `file_types text/calendar` in release builds only; Calendar does not set itself preferred for the type: the menu item "Use Calendar for calendar files" (`CalPreferredApp`, `CalImport.h`) does it explicitly and remembers the previous application (CA-12, `calendar-app.md` 5.5).
- `CalendarApp::_OpenFile`: a file below the calendar root (`CalImport::IsBelow`) opens its `EventWindow` (and selects the day in the main window); any other file opens the `ImportWindow` preview ("Add to calendar").

### 5.2 EventWindow.cpp dependencies

`ui/EventWindow.cpp` (2,390 lines; contains `CalEventIo`, `EventWindow`, `ImportWindow`, the field helpers) includes `UiNames.h`, `ViewInterface.h` (for the `kCalField*` message field names only), and the model headers `CalClock`, `CalEvent`, `CalEventStore`, `CalLocale`, `CalSettings`, `CalSyncNudge`, `CalTime`, `CalColour`, `CalUndo`, plus (through the header) `CalEventDraft`, `CalEventWriter`, `CalImport`, `CalSources`, and the kit (`ICalendar`, `PimFiles`, `EventAttributes`). It does not use `CalContext`, `MainWindow`, any view class or the `CalViewFactory`. The pieces the application must provide are those of `EventWindowContext` and of the io looper:

| Needed | Calendar's source | Event app |
|---|---|---|
| zone, locale, clock | `CalSystemZone` (via `MakeZone`), `CalSystemLocale`, `CalSystemClock` | create the three directly (the `--zone` and `--now` test options stay in Calendar; Event's tests build windows directly like `calendar_editor`) |
| `CalSourceModel` (the calendars: names, colours, enabled, read-only) | `new CalSourceModel(root)`, `Rescan()`, `StartMonitoring(window)` | same, one `Rescan()`; monitoring only if a window is open (the monitor's target is a messenger; the event window already re-reads on change through `CalEventStore`/stale check, so the Event app uses `StartMonitoring(BMessenger(this))` and ignores the messages other than a rescan) |
| `CalEventStore` | `CalBQuerySource(device)` live query | **NULL** (the context allows it, "no live check"); the stale check then works through `kCalIoCheck` only, on window activation (as the header documents) |
| io looper: `CalEventWriter`, `CalSyncNudge`, `CalUndoStack`, `CalEventIo` | `CalendarApp::_Setup`, lines 687-701 | same lines; `CalDaemonNudgeSink` is in `model/CalSyncNudge.h`; no `CalGridMoveWriter` or `MoveHandler` (those are the grid's drags) |
| `CalSettings` (default calendar, confirm deletes) | loaded from `EmPaths::SettingsDirectory`, saved by `_SaveSettings` | load the same file; on `kEventWindowMsgCalendarUsed` and `kEventWindowMsgDeleteConfirmed` it does `Load`, set, `Save` (the writer is atomic: temporary file, 0600, fsync, rename, `CalSettings.h:12`), so a concurrent Calendar loses at most the last write, accepted; UNVERIFIED whether `Save` preserves keys it does not know (the package reads `CalSettings.cpp`; if it does not, Event writes nothing and keeps the choice per session) |
| `kEventWindowMsgDeleteConfirmed`, `kEventWindowMsgCalendarUsed`, `kImportWindowMsgImported` handling | `CalendarApp::_DeleteConfirmed`, `_CalendarUsed`, `_Imported` | the first two as above; Imported only closes the window (no main window to jump to) |

Result: **no change to `EventWindow.cpp` is needed for the Event app**. The one exception is a message the window posts that only Calendar understands; the package greps `fContext.application.SendMessage` (lines 2343 and 2353 and `_PostToApplication`) and confirms the three messages above are all. If that fails, the fix is a line in EV-1 (sequenced after CB-3).

### 5.3 Sharing mechanism

`src/calendar/shared.mk` (new) defines `CAL_SHARED_SOURCES` = `model/*.cpp` except the files only the main window uses (`CalSearch.cpp`, `CalMove.cpp`; UNVERIFIED that `EventWindow.cpp` needs neither: the link shows it, and an unused file is harmless), `ui/EventWindow.cpp`, `ui/CalIcons.cpp`, and `CAL_SHARED_FLAGS` (`-I` of `src/calendar`, `model`, `ui`). `src/calendar/Makefile` includes it instead of its wildcard for those files (a behaviour-neutral edit), `src/event/Makefile` includes it with `SRC_DIR` of the calendar for those objects (objects built under `build/obj/event/shared/`, not shared with Calendar's objects, because the flags differ by `-I` only if the app headers differ; building twice is a few seconds and removes ordering rules between two Makefiles). Static library rejected: it adds a link target, a third place for the `catkeys` collection (the strings of `EventWindow.cpp` must be collected into both catalogs, which `catkeys` does by iterating the source list, so the shared list serves it), and the test areas already compile sources directly.

`catkeys` of Event collects the shared sources too; the translation context names (`EventWindow`, `ImportWindow`) are kept, so one translation covers both applications (catalogs are per signature, the English keys are identical).

### 5.4 The Event app

- `src/event/`: `Makefile`, `Event.rdef.in` (signature, `B_SINGLE_LAUNCH`, icon `Event.hvif`, the seven icons of Part B imported by the same names, release-only `file_types text/calendar`), `main.cpp`, `EventApp.{h,cpp}`, `README.md`.
- `EventApp : BApplication`. Options: `--register` (release and dev; the installer's call, sets the preferred application of `text/calendar` only when none is set, using the `MimeDatabase` interface of `CalImport.h` (`GetPreferredApp`, `SetPreferredApp`) so no new MIME code; and never sets `CalPreferredApp`'s remembered state, which is Calendar's), dev `--calendar-dir <dir>`, `--settings-dir <dir>`, `--daemon-signature <sig>` as in Calendar; every other argument is a file. `RefsReceived` as `CalendarApp::_OpenFile`: the same decisions (folder, missing file, below the root: `EventWindow`, otherwise `ImportWindow`), one window per file, a second open of the same file activates the window. No refs: a new event at the next full hour for one hour in the default calendar; `B_SILENT_RELAUNCH` the same. The application quits when its last window closes (like People) and flushes the nudge first (`CalSyncNudge::Flush`, UNVERIFIED name; the package finds it in `CalSyncNudge.h`: a write is told to the daemon so the change syncs).
- `_OpenFile`'s decision logic is copied in outline (about 30 lines), not extracted: extracting it into a shared class would edit `CalendarApp.cpp` for no user gain (rule: surgical).
- Icon: new original `artwork/Event.svg` (a calendar leaf with one marked day, distinct from `Calendar.svg`), `artwork/hvif/Event.hvif`; the file type keeps the system's `text/calendar` icon (the type is not ours).
- Build: the top-level `Makefile` gets `APP_CANDIDATES += src/event` and a generated `kEmEventSignature`; `config.mk`'s `EM_SIGNATURE_SUFFIX` mechanism gives the dev name. Same install treatment as Note: `PROGRAMS`, `DESKBAR_ENTRIES` ("EnhancedMail Event"), `post-install.sh`/`install.sh` register step, `pre-uninstall.sh`, `OTHER_SIGS`, `package-check.sh`, `install-test.sh`, `AppIconTest.cpp`.

## 6. Part C work packages

| Pkg | Title | Owns | Depends on | Tests |
|---|---|---|---|---|
| EV-1 | Shared source list, Event app | new `src/calendar/shared.mk`, `src/calendar/Makefile` (use the list), new `src/event/**`, `artwork/Event.svg`, `artwork/hvif/Event.hvif`, top-level `Makefile` (`APP_CANDIDATES`, `kEmEventSignature`; after NT-1's edit, sequenced), new `tests/unit/event_app/**` (area `event_app`) | CB-1, CB-3 (EventWindow stable), NT-1 (top Makefile) | `event_app`, `calendar_editor` (still builds from the shared list), `appicons` |
| EV-2 | Event install and docs | `tools/install.sh`, `tools/build-package.sh`, `packaging/scripts/*.sh`, `packaging/TESTING.txt`, `tests/install/**`, `tests/packaging/**` (all after NT-5; sequenced), `tests/unit/appicons/AppIconTest.cpp` (after NT-1), `README.md`, `docs/HARDWARE-TEST.md` (after NT-5) | EV-1, NT-5 | `test-install`, `tests/packaging` checks, `appicons` |
| EV-3 | Box check | no edits: open an event from `~/calendar-dev`, edit, save, the daemon pushes; a `.ics` outside the root shows the preview; Calendar and Event open at the same time | EV-2 | box only |

`event_app` tests (UI-free where possible, windows in-process as `calendar_editor` does): `RefsReceived` decisions with a fake root (own event, outside file, folder, missing); the settings read-modify-write; one window per file; `--register` with the fake `MimeDatabase` (sets when none, keeps when set, never touches Calendar's remembered application).

