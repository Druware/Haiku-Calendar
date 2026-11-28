# Calendar application design: day, week, month and year views over the events the daemon syncs

The views as Desktop replicants are designed in `replicants.md`.

Superseded in part by `standalone-calendar.md`: the Calendar and Event no longer have a daemon mode. They always work on local files in `~/Calendar`; the old `~/calendar` tree is not read. There is no sync nudge, no "Sync now" item and no `--daemon` option, and every text that named the daemon, the server or `emctl` was reworded (section 4 there). The daemon passages below are kept as history.

Status: draft for orchestrator review, not yet approved. Date: 2026-11-10 (written while the user is away; every open question in section 10 has a default the orchestrator may proceed with). Author: Researcher agent. Inputs: `docs/PLAN.md` (PLAN §n, in particular §1 non-goals, §2 decisions 4 and 5, §3.5), `docs/design/phase4.md` (P4 §n, the model for this document and for the UI rules), `docs/design/phase5.md` (P5 §n, in particular 3.4, 3.6, 3.8 to 3.10 and "As built"), `docs/design/phase6.md` (only for the shape of its package tables), the kit headers `ICalendar.h`, `EventAttributes.h`, `PimFiles.h`, `PimTypes.h`, `Paths.h`, `Protocol.h`, the Settings application under `src/preferences` (Makefile, rdef template, test hook, `tests/unit/settings_*`), `tools/svg2hvif.py`, `tools/hvif-render.sh`, `tools/install.sh`, `artwork/` and the Graph calendar add-on sources (`GraphCalendar.cpp`, `GraphEventMap.cpp`, read only to learn exactly what files it writes), at main `c60b69f`. Nothing in this document has been compiled or run. Anything not read in a source file is marked UNVERIFIED and collected in section 11. The Haiku Mail application sources were not read. No Apple material of any kind was consulted or is reproduced.

This document is normative for file names, class names, message names and file ownership of sections 5, 6 and 8 once the orchestrator approves it; headers committed by package CA-0 are authoritative over the sketches here after that, as in P2 decision 14.16.

The reference. The user asked for a Haiku application named "Calendar" whose behaviour and layout follow Apple's Calendar application. That is a reference for how the views are arranged and how they respond, nothing more. Nothing is copied from it: no artwork, no icon, no wording (the only name shared is the generic word "Calendar"), no colour table, no code. The behaviours described below are the common vocabulary of calendar programs (a toolbar with previous, next and Today, a segmented day/week/month/year switch, a sidebar of calendars with check boxes, a mini month, a now line, event chips, drag to move and resize) described here in our own words and built from the Haiku Interface Kit. PLAN §1 lists "a calendar or notes application" as a non-goal; the user's request supersedes that line, and PLAN §1 has been amended to say so (Q16).

## 0. Facts established while writing this design

Read from the tree at `c60b69f`.

- **What is on disk.** Events are `text/calendar` files in `~/calendar/<account>/<calendar>/` (dev builds `~/calendar-dev/...`, `EmPaths::CalendarRoot`), one account directory per account (its name made file-safe), one directory per synced calendar carrying `PIM:collection_href` and `PIM:last_sync` (P5 3.4). Times in the `.ics` and in `CAL:start`, `CAL:end` are UTC. The file name is not identity and is never changed by the daemon.
- **Single events** are one file with `PIM:href`, `PIM:etag`, `PIM:hash`, `PIM:synthesised` = 1. **Series** are one master file (`VEVENT` with `RRULE`, `CAL:rrule`) plus one file per occurrence and per exception inside the sync window, each with its own `PIM:href` and `CAL:recurrence_id` (an occurrence has `RECURRENCE-ID` and no `RRULE`, `GraphEventMap.cpp`), all of them `PIM:readonly` = 1 (P5 "As built"; `GraphCalendar.cpp` `_WriteEvent`: `readonly = kind != EM_PIM_ITEM_EVENT`). A master whose recurrence pattern the mapper does not support has no `RRULE` and no `CAL:rrule` and still carries `PIM:readonly` = 1.
- **All-day events** are written with `VALUE=DATE` values and `CAL:allday` = true; `CAL:start` is the UTC midnight of the first day and `CAL:end` the UTC midnight after the last day (exclusive). A reader that converts these to local time shifts the event by a day in every zone west of UTC (section 3.5).
- **The sync window** is 30 days back to 180 days ahead, rolled monthly (P5 D6, Q4). Older files stay as history; nothing outside the window arrives.
- **Local edits** are detected by the daemon's scan: a file with this account's `PIM:account` and a known `PIM:href` is dirty when `PIM:dirty` is 1 or when its content hash differs from `PIM:hash`; a file in a synced calendar directory with no `PIM:href` (any `.ics`, stamped with `PIM:account` by the scan) is a create; a file found in the Trash with this account's `PIM:account` and `PIM:href` is a delete candidate; readonly items are never pushed (`PIM:error` is set instead); the first destructive plan after the baseline is held by the mass guard until `emctl pim apply` (P5 3.8, 3.9, 3.10, D15). A directory event on the calendar folder wakes a debounced sync (at most once per 60 s, P5 3.8).
- **The kit has the writer, not the reader.** `EmEventAttributes::Derive` and `ToMessage` build `CAL:*` from an iCalendar object; nothing reads `CAL:*` back from a node (section 9 G1). `EmPimSyncAttributes::Read(BNode&, ...)` reads the `PIM:*` attributes. `EmPimStore` has `WriteEvent` (atomic file plus attributes), `ReadSyncAttributes`, `SetDirty`, `SetError`, `UniqueName`, `EventFileName`, `MoveToTrash`, `TrashDirectories`, `ContentHash`. `EmICalendar` parses and writes (`Parse`, `Write`, `InitCalendar`, date-time helpers, `ParseDuration`, `FormatDuration`, `AlarmMinutesBefore`); unknown properties round trip byte for byte. `EmEventZones` converts known zones to UTC only. `EmNewUuid()` exists (`NoteMessage.h`). `EmPaths::CalendarRoot`, `EmPaths::SettingsDirectory` exist.
- **Indices.** `CAL:start`, `CAL:end` (int64), `CAL:uid`, `CAL:summary`, `CAL:calendar` (string) and `PIM:dirty` are created by the daemon on every query volume (release builds always, dev builds with `--register-types`, P5 3.4). Indexed strings are capped at 254 bytes. Whether BFS answers a query on an unindexed attribute is UNVERIFIED (P5 3.4); `CAL:description` is not indexed.
- **`WriteFile` drops the sync identity unless it is handed back (read in `src/kit/pim/PimFiles.cpp`).** On a replace, `read_carried` keeps the old node's attributes except those `is_dropped` names, and `is_dropped` drops the MIME type, every name in `kSyncAttributes` (`PIM:account`, `PIM:href`, `PIM:etag`, `PIM:modified`, `PIM:dirty`, `PIM:synthesised`, `PIM:hash`, `PIM:readonly`, `PIM:error`, `PIM:conflict_of`) and every mapped `CAL:*` name (`CAL:last_modified` included) unless the request writes it again. `WriteEvent` writes exactly the `EmPimSyncAttributes` the caller passes and replaces `hash` by the hash of the new content. A caller that passes a default `EmPimSyncAttributes` therefore loses `PIM:href`, `PIM:etag` and `PIM:account`: the daemon's scan then sees a file with no `PIM:href` and uploads it as a create while the old server event looks deleted (a duplicate). A caller that passes the old attributes back keeps the identity but loses the base hash (the hash of the version the server has), cannot tell that a pull replaced the file between its read and its write, and drops `CAL:last_modified`. My first version of section 4.3 relied on each caller re-passing the old attributes by hand; the kit helpers below replace that (the Notes app design reached the same finding, `docs/design/notes-app.md` 3.7 and NA-1).
- **A daemon write is a rename.** `WriteFile` writes a dot-named temporary with all its attributes and renames it onto the final name, so a live query sees the temporary as a match before the rename (P5 and `PimFiles.h`: dot-named files are never items) and a rewritten event is a new node under the same name.
- **Application conventions.** Applications live in `src/<name>` (`src/logviewer`, `src/preferences`, `src/deskbar`, `src/tools/emctl`; there is no `src/apps`), are listed in `APP_CANDIDATES` of the top-level `Makefile`, take their signature from a generated `kEm*Signature` constant (`kEmSettingsSignature = application/x-vnd.Druware-EnhancedMailSettings` plus `-dev`), build their rdef from an `.rdef.in` template, import their icon from `artwork/hvif`, install to `~/config/non-packaged/apps/EnhancedMail` through `tools/install.sh`, and have `tests/unit/<area>/` test areas whose `Sources.cpp` includes the production `.cpp` files. `SettingsTestHook` is generic (it finds views by name) and compiled only into dev builds.
- **Daemon messages.** `kEmMsgCheckNow` (`service` = calendar, no `account` means all accounts, no sender restriction) and `kEmMsgSyncStatus` (per account id, unrestricted) exist; `kEmMsgSyncDecision` (apply/discard held operations) is restricted to Settings and emctl by the sender policy.

## 1. Decision summary

| # | Decision |
|---|---|
| D1 | A new application "Calendar", program `Calendar`, signature `application/x-vnd.Druware-EnhancedMailCalendar` (dev `...Calendar-dev`), generated constant `kEmCalendarSignature`, flag `B_SINGLE_LAUNCH`, user-visible name "Calendar". Source in `src/calendar/` (not `src/apps/calendar`: the tree has no `src/apps` and every other application is `src/<name>`; Q2). |
| D2 | The files are the model. The app reads the `CAL:*` and `PIM:*` attributes of the `.ics` files found by a Tracker query and never parses a file to draw a view. It parses the `.ics` with `EmICalendar` only for the event window (description, attendees, alarm, repeat rule text) and when it edits. |
| D3 | The app never talks to a server and needs the daemon only for syncing: it works, read and write, with the daemon stopped. A write to a file is a request for the daemon to push (section 4.3). |
| D4 | Live updates come from one live query per displayed range plus node watches on the displayed files, coalesced by a short debounce. Dot-named files (the daemon's temporaries) are ignored. |
| D5 | A series is shown through the occurrence files the daemon wrote. The master is never drawn and never expanded: a file is a series master when `PIM:readonly` = 1 and it has no `CAL:recurrence_id` (section 3.4). A file with `CAL:rrule` that is not a daemon-materialised master (a CalDAV or hand-made series, P7) is drawn once, at its first instance, with a repeat marker, until the kit gets a recurrence expander (G3, deferred). |
| D6 | Times are displayed in the system time zone. Timed events convert from UTC; all-day events are civil dates read from the UTC fields and are never converted. |
| D7 | Editable: single events (title, calendar for a new event, all-day, start, end, location, notes, one alert). Not editable: anything with `PIM:readonly` = 1 (view-only with a note), the calendar of an existing synced event, attendees, repeat rules. Nothing is written until the user presses Save in the event window or drops a drag. |
| D8 | Writes never call `EmPimStore::WriteEvent` directly (it would drop the sync identity, section 0). An edit is `EmPimStore::SaveEventEdit` and a create `EmPimStore::CreateLocalEvent`, two kit helpers added by CA-0k (section 4.3) that keep every `PIM:*` identity attribute and the old `PIM:hash`, set `PIM:dirty` and check the version; delete is `EmPimStore::MoveToTrash`. The daemon does the pushing. After a write the app sends one `kEmMsgCheckNow` for the calendar service, at most once per 10 s. |
| D9 | A write by the app never changes a file name. A new event is named with `EmPimStore::EventFileName` made unique with `UniqueName`. |
| D10 | Search is a Tracker query on `CAL:summary` and `CAL:location` (case-insensitive, wildcards escaped), run over every enabled calendar, results grouped by `CAL:uid`. |
| D11 | Calendars in the sidebar are the directories found two levels below the calendar root, grouped by account directory. A directory without `PIM:collection_href` is a local, never-synced calendar and is shown the same way. The app creates no calendars (Q4). |
| D12 | Calendar colours are computed by the app from a hue formula on the calendar's key and kept in the app's own settings file; they are not synced. |
| D13 | Drawing uses `ui_color`/`tint_color` only, sizes are multiples of the plain font height, strings go through `B_TRANSLATE`, dates and times through the Locale Kit behind a small `CalLocale` interface. The UI rules of P4 3.9 apply unchanged. |
| D14 | Everything that can be tested without a window is in `model/` and `layout/` (value types, time, queries, packing, hit-testing, drag maths, draft-to-iCalendar), with the clock, zone, locale and query source injected. Views only draw and translate input into requests. |
| D15 | The text/calendar MIME type is listed as a supported type of the app (so "Open With" lists it); the app is made the preferred application only by an explicit menu action that remembers and can restore the previous one (Q7). |
| D16 | The icon is an original HVIF made from `artwork/Calendar.svg` with `tools/svg2hvif.py` (section 5.6). |
| D17 | Test policy (as P5 D22): each package runs only the test areas it touches; the one release build, `check-release-clean`, and `make install` come at the end. No full regression sweeps. |
| D18 | The dev test hook is `SettingsTestHook`, compiled unchanged from `src/preferences/SettingsTestHook.cpp` into the dev Calendar and its test runners; drawn content (event chips) is exposed by a `DescribeForTest()` text on each view because the hook only sees named controls (Q17). |
| D19 | Printing is the last, droppable package (CA-11). Default: print the current view with `BPrintJob`. |

## 2. User interface

### 2.1 Window anatomy

One main window (`main`, title "Calendar") with, from top to bottom: a menu bar; a toolbar; a content area split horizontally into the sidebar (left, collapsible, `BSplitView`) and the view area; a status line. Closing the window quits the application (single window application). Event windows (`event`) are separate, non-modal, one per event being edited.

- **Toolbar.** Left to right, every button a square icon (no label) with a tool tip: the sidebar toggle (tool tip "Show or hide the calendars"); the previous and next buttons (tool tips "Previous" and "Next" that follow the current view: day, week, month, year); the Today button (tool tip "Today"); the period title (a large `BStringView`: "10 November 2026" for day, "9 – 15 November 2026" for week, "November 2026" for month, "2026" for year, formatted by the Locale Kit); a segmented control with four segments Day, Week, Month, Year (`SegmentedControl`, our own `BControl` drawn with `be_control_look`; exactly one segment on; each segment an icon with its name as its tool tip, and the control's label the name of the segment that is on); the new-event button (tool tip "New event"); the search field (`BTextControl`, labelled "Search:"). The icons are original HVIF (`artwork/Cal*.svg` converted with `tools/svg2hvif.py`, section 5.6) in the application's resources, loaded by `ui/CalIcons` at `CalIconSize()` (1.3 times the plain font size, rounded up to a multiple of 4), so they follow the font; the buttons and segments are as wide as they are tall. A button whose icon does not load keeps its label. The buttons keep their names in `UiNames.h`. Everything is laid out with `BLayoutBuilder`; the search field has a fixed width (8 font heights) and the title takes the rest, with room at least for the longest month title and a week within one month; longer titles (a week across two months or years) elide in the middle at narrow widths (the whole title is its tool tip), so the window fits a small screen (781 px at 12 pt with the sidebar shown).
- **Sidebar.** A `BOutlineListView` of calendars: accounts as collapsible super items, calendars below, each row a check box (drawn by `CalendarListItem`) and a colour dot and the name; below it the mini month. A context menu on a calendar row offers "Show only this calendar", "Colour" (eight swatches plus automatic), and, for a synced calendar, "Sync now". Unticking a calendar removes its events from the views immediately (a model filter, no new query). The sidebar width and visibility, the ticked set and the colours persist (section 5.7).
- **Status line.** One `BStringView`: selection or hover hint, the last sync of the calendars shown ("Synced 3 minutes ago", from the largest `PIM:last_sync` of the enabled calendar directories), a warning when the daemon's indices are missing ("Searching may be slow: the calendar index is not set up"), a note when the viewed period lies beyond the sync window ("Events this far ahead are not synced yet"), and the result of the last write ("Waiting to sync"). It never carries event titles beyond the selected event's.

### 2.2 Day and week views (`TimeGridView`)

One class draws both: one column (day) or seven columns (week, starting on the locale's first weekday).

- A fixed header: the weekday and date of each column, today's date marked with a filled circle; below it the all-day band, one row per lane (all-day events and timed events lasting a day or more are not in the hour grid; they are bars spanning their days, clipped to the visible days, with an arrow stub where they continue past the edge); the band grows to at most four lanes and then scrolls inside itself with "+N" in the corner.
- A scrolling hour grid below the header (a `BScrollView` around a custom `BView`): the hour labels in a left gutter (locale 12 or 24 hour), one horizontal rule per hour with a lighter half-hour rule, vertical rules between days. The hour height is `3 × plain font height` (minimum 40 pixels). On first show the grid scrolls so that the current hour minus two is at the top (or 07:00 for a day that is not today); Today scrolls to now again.
- **Chips.** A timed event is a rounded rectangle in its calendar's colour, filled with a light tint of it with a solid stripe on the left edge; the title in bold on the first line, the start time and location below it when there is room; text clipped to the chip. An event shorter than 30 minutes is drawn 30 minutes high (layout minimum 15 minutes); tentative events (`CAL:status` TENTATIVE) draw with a hatched fill; cancelled events (`CANCELLED`) draw greyed and struck through; an event waiting to sync (`PIM:dirty`) shows a small dot in its corner; one with `PIM:error` a small exclamation mark; a series member shows a small repeat glyph. A timed event crossing midnight is split into one segment per day, continuing arrows at the cut.
- **Overlap.** Events that overlap in time share the column width; the packing is section 6.2.
- **Now line.** For today's column a horizontal line with a dot at the left edge in the accent colour, redrawn every 60 seconds and at midnight (the clock injected).
- **Selection and creation.** Click selects an event; a click on empty space clears the selection and moves the date cursor; a drag on empty space selects a time range in 15 minute steps and, on release, opens the event window for a new event with that range; a double click on empty space opens one for that hour; a double click on an event opens its window.
- **Drag.** Moving and resizing, section 4.6.

### 2.3 Month view (`MonthView`)

A grid of five or six week rows (the number of weeks the month needs), seven columns, the weekday names above. Days outside the month are drawn dimmed; today's number sits in a filled circle; the date cursor's cell has a selection outline. In each cell, below the number, events are lanes of rows: all-day events and events of one day or more as bars that span their days inside the week row (a bar that continues into the next week has a flat end and a stub), then the day's timed events as single-line rows in start order (a small colour dot, the start time, the title). The number of lanes that fit follows the cell height; the rest collapse into a "N more" row per day, and a click on it selects that day and switches to the day view. Click selects; double click on an empty cell opens a new all-day event on that day; double click on an event opens it; a drag moves an event to another day, section 4.6. Weeks are clipped by the same lane algorithm as section 6.3.

### 2.4 Year view (`YearView`)

Twelve small month grids (four columns by three rows, fewer columns when narrow), each with its name above, weekday initials, day numbers; today in a filled circle; days that have at least one event of an enabled calendar drawn with a small dot under the number (the year view needs only a count per day, so its query reads three attributes per file, section 3.7). Click selects a day (the date cursor); double click switches to the day view for it; the previous and next buttons move a year. Dragging is not supported here.

### 2.5 Mini month, Today and navigation

The mini month in the sidebar is the same kind of grid as a year-view month, interactive: click sets the date cursor (and the shown period follows), the arrows in its title row change month, the scroll wheel changes month, days with events carry the dot, today is circled, and the days of the period shown by the main view (the day, the week) are shaded. The Today button and Alt+T set the date cursor to today and, in the grid views, scroll to now.

The date cursor is one `CalDate` owned by the main window. Switching view keeps it: month to day shows the cursor's day, day to month shows the cursor's month, and so on. Period navigation moves the cursor by one day, one week, one month or one year according to the view.

### 2.6 Keyboard

Alt is the Haiku command key. All shortcuts appear in the menus.

| Keys | Action |
|---|---|
| Alt+1, Alt+2, Alt+3, Alt+4 | Day, Week, Month, Year |
| Alt+T, Home | Today |
| Alt+Left, Alt+Right, Page Up, Page Down | Previous, next period |
| Left, Right, Up, Down | Move the date cursor by a day or, in the month and year views, by a day or a week; in the day and week views Up and Down scroll the hour grid |
| Tab, Shift+Tab | Select the next, previous event of the shown period in time order |
| Return | Open the selected event (the event window) |
| Alt+N | New event at the cursor (next free hour on today, 09:00 on another day, all-day in the month view) |
| Delete | Move the selected event to the Trash (not for a view-only event) |
| Alt+F | Focus the search field; Return runs it, Escape clears it and restores the view |
| Alt+Z, Alt+Shift+Z | Undo, redo (the last writes of this session, section 4.5) |
| Alt+R | Sync now (`kEmMsgCheckNow`) |
| Alt+P | Print (CA-11) |
| Escape | Cancel a drag in progress, else clear the selection |
| Alt+W, Alt+Q | Close the event window, quit (Haiku standard) |

Focus order for plain Tab outside the grid follows reading order: toolbar, search field, sidebar, view; each view is a focusable `BView` (`MakeFocus`) so that the arrow keys reach it.

### 2.7 Look

Colours only through `ui_color()` and `tint_color()`; the panel background, document background, document text, control highlight and the failure colour come from the system, so dark colour schemes work. A calendar's colour is `hsv(hue, 0.55, 0.85)` for fills and `hsv(hue, 0.70, 0.60)` for stripes, with `hue = 360 × index / 8` for the automatic palette index `hash(key) mod 8` or the user's choice among the eight; for a dark panel (the panel colour's brightness below 100) the tint of the fill is lowered and the text colour comes from `ui_color(B_DOCUMENT_TEXT_COLOR)` against the fill with a contrast check (`CalContrastColor`, unit tested). The palette is a formula, not a copied table. Fonts are `be_plain_font` and `be_bold_font`; the title uses `be_plain_font` scaled by 1.6. No animation except the now line and redraws. The windows must lay out at font sizes 9 to 24 (tested at 9 and 20, as P4 3.9).

## 3. Data

### 3.1 Sources

`CalSourceModel` lists calendars: it opens `EmPaths::CalendarRoot()`, lists its subdirectories (accounts), and for each lists its subdirectories (calendars). A calendar is a `CalSource { BString key; BString accountName; BString calendarName; node_ref node; BString path; BString collectionHref; int64 lastSync; bool enabled; int32 colourIndex; }` with `key` = `<account directory>/<calendar directory>`. `collectionHref` and `lastSync` are read from the directory's `PIM:collection_href` and `PIM:last_sync` (absent for a local calendar). The model watches the root and each account directory with `watch_node(B_WATCH_DIRECTORY)` so that a new or removed calendar appears in the sidebar without a restart (the daemon creates calendar directories on its first sync). A directory that is not readable is skipped with a status note. Files directly in the root or in an account directory are ignored. Sources new to the settings are enabled; sources gone are forgotten after the settings are next saved.

### 3.2 Reading events: attributes

`CalEventReader::Read(const entry_ref&, CalEvent*)` opens the node and reads, with `BNode::ReadAttr` and the kit's `EmEventAttributes::Read` (G1) and `EmPimSyncAttributes::Read`: `CAL:uid`, `CAL:summary`, `CAL:location`, `CAL:start`, `CAL:end`, `CAL:allday`, `CAL:tz`, `CAL:rrule`, `CAL:recurrence_id`, `CAL:status`, `CAL:calendar`, `PIM:href`, `PIM:etag`, `PIM:dirty`, `PIM:readonly`, `PIM:error`. A file without `CAL:start` or `CAL:end`, or whose type is not `text/calendar`, is skipped (counted in the status, not an error). `CAL:description`, `CAL:organizer`, `CAL:attendees` and `CAL:categories` are read only by the event window.

```cpp
struct CalEvent {
	entry_ref	ref;
	node_ref	node;
	BString		sourceKey;			// the calendar it was found in
	BString		uid, summary, location, tz, status, error, etag;
	int64		start, end;			// UTC epoch seconds; all-day: UTC midnights, end exclusive
	bool		allDay;
	bool		hasRrule;
	bool		hasRecurrenceId;
	int64		recurrenceId;
	bool		readonly, dirty, synced;	// PIM:readonly, PIM:dirty, PIM:href present

	bool		IsSeriesMaster() const;		// readonly && !hasRecurrenceId (D5)
	bool		IsRepeatMember() const;		// hasRecurrenceId
	bool		IsCancelled() const;		// status == "CANCELLED"
	bool		IsViewOnly() const;			// readonly || IsSeriesMaster()
	CalKey		Key() const;				// (uid, recurrenceId or none): identity across daemon rewrites
};
```

Identity across a daemon rewrite is `CalKey` (uid plus recurrence id), not the node, because every rewrite is a new node.

### 3.3 Queries and live updates

`CalQuerySource` is the abstract interface the store uses (`Fetch(from, to, results)`, `StartLive(target)`), with the production implementation `CalBQuerySource` over `BQuery` and a fake for tests (section 7).

- **Range query.** The window of interest is `[from, to)` in UTC (the visible range padded by one visible period on each side so that paging forward is instant, rebuilt when the cursor leaves the padded range). The predicate is `(CAL:end > from) && (CAL:start < to)` on the volume that holds the calendar root (`BQuery::SetVolume`), built with `PushAttr`, `PushInt64`, `PushOp`. If the compound query does not return correct results on the box (UNVERIFIED, section 11 item 1), the fallback is the single predicate `CAL:end > from` with the start test applied in memory; both are the same function behind `CalQuerySource`. Hits are kept only if their path is below the calendar root, below an enabled calendar directory, not in any Trash directory (`EmPimStore::TrashDirectories`), and their leaf name does not start with a dot.
- **Live query.** The same predicate with `BQuery::SetTarget` is the live query. `B_QUERY_UPDATE` gives `B_ENTRY_CREATED` and `B_ENTRY_REMOVED` with device, directory, name; a created entry is read, a removed one dropped by node. A live query does not announce a change to an attribute of a file that matches before and after (believed, UNVERIFIED, item 2), so the store also watches every displayed file with `watch_node(&node, B_WATCH_STAT | B_WATCH_ATTR)` (budget: at most 1500 watches per application, the node monitor limit being shared per team; beyond it the store falls back to re-reading the range every 20 seconds while the window is active) and re-reads a file on `B_ATTR_CHANGED`/`B_STAT_CHANGED`.
- **The daemon's rewrite** shows as the removal of the old node, the creation of a dot-named temporary (ignored) and the arrival of the new node under the final name. The store coalesces events for 150 ms and applies them as one batch keyed by `CalKey`: a pair of removed-old and created-new for the same key is an update, so the selection, an open editor and a running drag survive it.
- **Index check.** At start, `fs_stat_index` for `CAL:start` and `CAL:end` on the root's volume; if either is missing the status line says so once and searches run anyway.
- **Result.** `CalEventStore` keeps the events of the padded range sorted by (start, end, summary, key) and notifies its listeners with a `kCalMsgEventsChanged` message (range, whether it was a live batch). It answers `EventsOnDay(CalDate)` and `CountsByDay(range)` for the views.

### 3.4 Series

The daemon already expanded every series inside its window into occurrence files and keeps the master as a readonly file. The app therefore shows the occurrence files as ordinary view-only events and draws no master: `CalEvent::IsSeriesMaster()` hides a file from every view and from the search results. The master stays reachable for the event window of an occurrence (it can show the repeat rule text of the master's `RRULE` when the master file exists: found by `CAL:uid` and `PIM:readonly` in the same directory; if it is not found the window just says "Repeats"). Occurrences carry `CAL:recurrence_id`, so `IsRepeatMember()` draws the repeat glyph; an exception (a changed occurrence) is the same kind of file. A cancelled occurrence is an `EXDATE` on the master and a missing file, so it simply does not appear.

A file with `CAL:rrule` that is not a series master by the rule above (no `PIM:readonly`; the CalDAV store of P7 keeps a whole series in one file, PLAN §3.5) is drawn once at its first instance with the repeat glyph, and the event window says "This calendar entry repeats; the repeats are not shown in this version". This keeps the app correct for Graph now and visibly incomplete, not wrong, for P7 until the kit grows a recurrence expander (G3; CA-X, not scheduled). Nothing ever expands a series that the daemon already expanded, so no event is drawn twice.

The heuristic `PIM:readonly && !CAL:recurrence_id` relies on the daemon writing `PIM:readonly` only on series members, which is true today (P5 "As built"). G2 asks for an explicit marker so that the rule does not depend on that.

### 3.5 Time

All logic works on UTC `int64` seconds and civil `CalDate`s; the zone is injected.

```cpp
struct CalDate { int32 year, month, day; /* civil arithmetic: AddDays, DaysBetween, Weekday, DaysInMonth, ordering */ };
struct CalDateTime { CalDate date; int32 hour, minute, second; };
class CalZone {
public:
	virtual ~CalZone();
	virtual CalDateTime	ToLocal(int64 utc) const = 0;
	virtual int64		ToUtc(const CalDateTime& local) const = 0;	// a skipped hour reads with the offset before the change, a repeated one is the first occurrence
};
class CalClock { public: virtual ~CalClock(); virtual int64 Now() const = 0; };
```

Production `CalSystemZone` uses `localtime_r` and `mktime` (UNVERIFIED on Haiku with daylight-saving rules, item 6; the first work item of CA-1 is a spike recorded in `docs/spikes/calendar-time.md`; the fallback is `BTimeZone` plus the offset arithmetic of the Locale Kit). Tests use a fixed-offset zone and a daylight zone built on `EmEventZones::ToUtc` (America/Los_Angeles and Europe/Berlin, for which the kit already has the rules) so that 23 and 25 hour days are exercised.

- **Timed events.** `start` and `end` convert with `ToLocal`. The local day of an event is the `CalDate` of its local start; it covers every local day up to the one containing `end - 1 second`.
- **All-day events.** The first day is the `CalDate` of the UTC fields of `start`, the last day that of `end - 1 day` (end exclusive). No zone conversion, ever. A test with a zone west of UTC pins this.
- **Day bounds.** The UTC range of a local day is `[ToUtc(date 00:00), ToUtc(date+1 00:00))`, which is 23 or 25 hours on a daylight-saving change; the hour grid of such a day is still drawn as 24 rows by wall-clock minute-of-day, and an event is placed by its local wall-clock start (a documented simplification, an event inside the skipped hour is drawn at the following hour).
- **Writing times** (section 4.3): a timed event is written as UTC (`...Z`); an all-day event as `VALUE=DATE`, `DTEND` exclusive. The original zone name in `X-EM-TZID`/`CAL:tz`, when present, is shown read-only in the event window ("Created in Pacific Standard Time") and left untouched.
- **Moves keep local time of day.** Moving a timed event by whole days keeps its local wall-clock start and its elapsed duration (so a move across a daylight change keeps "09:00" at 09:00); moving within a day keeps the date.

### 3.6 Search

`CalSearch::Build(text)` produces the predicate `((CAL:summary == "*t*") || (CAL:location == "*t*"))` with case-insensitive comparison (`BQuery::PushString(text, true)`), where `t` has `*`, `?`, `\` and `"` escaped for BFS patterns, leading and trailing white space trimmed, and an empty or all-wildcard text refused (no query). The query runs over the whole volume, filtered like the range query (calendar root, enabled calendars, not in Trash, not a dot file, not a series master), on the store's worker, and results are grouped: events sharing a `CAL:uid` become one row showing the nearest upcoming occurrence (or the latest past one) and "repeats". Rows are sorted upcoming first by start, then past by start descending, at most 500 rows (status line says when cut). A row shows title, location, date and time, calendar colour; selecting a row moves the date cursor to the event's day and selects it; Return opens it. Searching does not read the description (the attribute is unindexed and cut to 1024 bytes); Q11.

### 3.7 Threading and limits

| Item | Rule |
|---|---|
| Window thread | Never queries, never reads a file beyond one tiny settings read at start. It draws from the store's snapshot and posts requests. |
| `cal:store` looper | Range queries, live batches, attribute reads, search; posts `kCalMsgEventsChanged` and `kCalMsgSearchResults` to the main window. A new range request supersedes the unfinished one. |
| `cal:io` looper | Event window loads (read and parse one `.ics`), saves, creates, deletes, undo, the sync nudge; replies with a message to the requesting window. |
| Sizes | At most 5000 events are held for a range (status line: "Showing the first 5000 events"); the year view reads three attributes per file and no more; hit-testing and packing are linear in the events of a day. |
| Reads | `CAL:*` reads retry on `B_BUSY` up to 5 times with a 1 ms pause (a node being replaced), then skip the file until its next live event. |
| Quit | Pending writes finish (up to 5 s), watches are removed, loopers joined. |

## 4. Editing

### 4.1 What may be edited

| Item | Rule |
|---|---|
| Single event (`PIM:readonly` absent, not a series master) | Title, all-day, start, end, location, notes, alert. The calendar menu is enabled for a new event only; an existing synced event cannot change calendar in this version (the daemon has no move between calendars; delete and create would lose the identity), a local-calendar event can (the file is moved). |
| Series member, master (`PIM:readonly` = 1) | View-only: every field disabled, a note at the top: "This event repeats. Changes to repeating events are not supported yet; use Outlook on the web to change it." Delete is disabled too (the daemon would leave the server copy alone, P5 3.10). Drag is refused with the same note in the status line. |
| Event with attendees | Editable as above; attendees are shown read-only and left untouched in the file (the daemon sends no attendees). |
| Cancelled event | Editable like any other; the status stays. |
| Unknown properties | Kept: the editor changes only the properties it owns and every other property and component (VTIMEZONE, extra VEVENTs, X- properties) round trips (`EmICalendar` keeps unknown lines). |

### 4.2 The event window (`EventWindow`)

Built with `BLayoutBuilder`; names from `UiNames.h` (`event.title`, `event.calendar`, `event.allday`, `event.start.date`, `event.start.time`, `event.end.date`, `event.end.time`, `event.location`, `event.alert`, `event.notes`, `event.save`, `event.cancel`, `event.delete`, `event.zone`, `event.sync`, `event.note`). Fields: title (`BTextControl`), calendar (`BMenuField` of writable calendars with colour dots), All-day check box, start and end date (a `BTextControl` that parses the locale's short date format plus a small drop-down month `MiniMonthView` button) and time (hidden when All-day), location, alert menu (None, At time, 5, 10, 15, 30 minutes, 1 hour, 1 day before), notes (`BTextView` in a `BScrollView`, plain text). Read-only lines when relevant: organiser and attendees (from the parsed `.ics`), "Created in <zone>", the repeat text, the sync line ("Waiting to sync", "Synced", "Not synced: <PIM:error>", "Local calendar, not synced"). Save is the default button, Cancel/Escape closes (asking when the draft changed), Alt+S saves, Alt+Delete deletes. Validation (`CalEventDraft::Validate`, UI-free): the title may be empty (it is written empty and the views draw it as "Untitled"; no placeholder text is ever written to a file), end must not precede start, an all-day event's last day must not precede its first, times are 00:00 to 23:59 local, the title and location are cut to 254 bytes at a UTF-8 boundary on write (the indexed attribute limit), notes to 64 KiB. A Graph event edited here is sent with a plain-text body, which replaces the server's HTML body (P5 "As built", text bodies): the window shows that once as a note if the existing description came from a synthesised file.

External change while open: the window watches its file's `CalKey` through the store; when the event arrives changed (a different `PIM:etag`), a bar appears: "This event was changed on the server. Reload / Keep my version". Reload re-reads the file and discards the draft; Keep my version re-reads only the file's version (`ReadEventVersion`) and keeps the draft, so the next Save is a checked edit on top of the server's newer version and, once pushed with that version's change key, replaces the server's change: an explicit choice of the user, the only way a local edit overwrites a newer server edit. Without that choice `SaveEventEdit` refuses with `B_MISMATCHED_VALUES`, and a pull that lands between the check and the rename still ends in the daemon's rule for a dirty event (server wins, local version kept as `.conflict`, P5 3.9), so no text is lost silently.

### 4.3 The write path

All writes run on `cal:io` and use the kit; the app never opens a file for writing itself except the move-to-Trash undo.

1. **Edit** (`CalEventWriter::Update(ref, draft, baseVersion, result)`): on `cal:io`, read the file and parse it with `EmICalendar::Parse`; find the VEVENT without `RECURRENCE-ID`; set `SUMMARY`, `LOCATION`, `DESCRIPTION` with `SetText` (or remove the property when empty), `DTSTART` and `DTEND` with `DateTimeProperty` (UTC `Z` for timed; `VALUE=DATE` with exclusive end for all-day), replace or add the `VALARM` (a `TRIGGER` built with `FormatDuration(-minutes*60)`, or removed for None; an existing alarm that is not a plain "before start" trigger is left alone and the alert menu shows "Custom" disabled), and do not add `LAST-MODIFIED` (P5 "As built"). Then one call, `EmPimStore::SaveEventEdit(ref, baseVersion, calendar, calendarName, &written, &error)`, where `baseVersion` is the `EmPimEventVersion` (`PIM:href`, `PIM:hash`, node) that `EmPimStore::ReadEventVersion` returned when the window loaded the event (the writer re-reads it after each save for the next one). The kit helper, not the app, owns the attribute handling (see "The kit helpers" below). `B_MISMATCHED_VALUES` means a daemon pull replaced the file after the window loaded it: nothing was written and the window shows the external-change bar of 4.2. `B_NOT_ALLOWED` is a view-only event.
2. **Create** (`Create(calendarSource, draft, result)`): `InitCalendar`, one VEVENT with `UID` = `EmNewUuid()`, `DTSTAMP` = now (UTC), the draft's properties and optional `VALARM`, then `EmPimStore::CreateLocalEvent(calendarDirectory, accountId, calendar, calendarName, &written, &error)`. The app passes an empty `accountId` (it knows the account directory name, not the account id): the file carries no `PIM:*` identity and the daemon's scan stamps `PIM:account` on any `.ics` in a synced calendar directory and creates the event with a POST (P5 3.8); in a local calendar (no `PIM:collection_href`) it stays unsynced. A recurring create is impossible because the editor cannot write an `RRULE`.

**The kit helpers (CA-0k).** Added to `src/kit/headers/EnhancedMail/PimFiles.h` and `src/kit/pim/PimFiles.cpp`, additions only, in the style of the Notes pair `SaveNoteEdit`/`CreateLocalNote` (NA-1):

```cpp
struct EmPimEventVersion {					// what an editor loaded; compared again at save time
	BString		href;						// PIM:href ("" for an event not yet uploaded or a local one)
	BString		hash;						// PIM:hash ("" likewise)
	node_ref	node;
};
// In EmPimStore:
static	status_t	ReadEventVersion(const entry_ref& ref, EmPimEventVersion* version);
static	status_t	SaveEventEdit(const entry_ref& ref, const EmPimEventVersion& expected,
						const EmICalComponent& calendar, const char* calendarName,
						EmPimWritten* written, BString* error);
static	status_t	CreateLocalEvent(const char* directory, const char* accountId,
						const EmICalComponent& calendar, const char* calendarName,
						EmPimWritten* written, BString* error);
```

`SaveEventEdit`: serialise with `EmICalendar::Write` and derive with `EmEventAttributes::Derive` (their refusals are returned with `*error`, nothing written; content over `kEmPimMaxFileBytes` is `B_BUFFER_OVERFLOW`); read the current node's `EmPimSyncAttributes` and its `CAL:last_modified`; `B_NOT_ALLOWED` if `PIM:readonly` is 1; `B_MISMATCHED_VALUES` if the current `PIM:href`, `PIM:hash` or node differs from `expected`; then one `WriteFile` (`replace` = true, `mapping` = `EM_PIM_MAPPING_EVENT`, the file's own name) whose attributes are: the derived `CAL:*` plus the old `CAL:last_modified` written back (it is not derivable from the content and the mapping would otherwise drop it); and, when the file has any `PIM:*` identity (`PIM:account` or `PIM:href`), the old `EmPimSyncAttributes` unchanged for `account`, `href`, `etag`, `modified`, `synthesised`, `conflictOf` and, above all, `hash` left as it was (the version the server has), `error` cleared, and `dirty` = true; when `href` is not empty, no error was set and the hash of the new content equals the old `hash` (the user restored the uploaded version) `dirty` is cleared instead; an event that has no identity (a local calendar) gets none. Everything else on the old node, user attributes and Tracker's, is carried by `WriteFile`; the name stays, the node changes. `CreateLocalEvent`: the name is `UniqueName(directory, EventFileName(start, summary), ".ics", NULL)` with `WriteFile` `replace` = false, a `B_FILE_EXISTS` retried with the next name at most 10 times; attributes are the derived `CAL:*`; with a non-empty `accountId` also `PIM:account` and `PIM:dirty` = 1, never `PIM:href`, `PIM:etag` or `PIM:hash`; `B_BAD_VALUE` for a directory that does not exist or an event `Derive` cannot use. The daemon's view of both, from the scan code (`PimFiles.cpp` around line 1598): an edit keeps `PIM:href` and the old `PIM:hash`, so the scan classifies it DIRTY with `EM_PIM_SCAN_DIRTY_FLAG` and, because the content differs from the kept hash, `EM_PIM_SCAN_DIRTY_CONTENT`, plus `EM_PIM_SCAN_MOVED` for the new node, never CREATE; a create has no `PIM:href` and is CREATE.

**Ownership of the shared part.** NA-1 (Notes) owns `PimFiles.h` and `PimFiles.cpp` first and implements the generic steps (read the sync and type attributes of the current node, the `expected` comparison, the dirty rule, the `WriteFile` call with the old identity) for notes. CA-0k starts only after NA-1 is merged, so the two never edit the files at the same time. It may factor those steps out of NA-1's functions into file-local helpers that both pairs call, as a pure extraction (no behaviour change) that must keep the `pim_store` area's `NoteEditTest` passing unchanged; it adds `EmPimEventVersion` and the three event functions and nothing else to the public header. If the orchestrator wants the Calendar first, the roles swap (CA-0k writes the generic part and NA-1 reuses it) and the later package takes the extraction.

3. **Delete** (`Delete(ref)`): `EmPimStore::MoveToTrash(ref, NULL, &result)`. The file keeps its attributes, so the daemon finds it in the Trash by `PIM:account` and `PIM:href` and pushes the deletion, subject to the mass guard: the first destructive plan after the baseline is held until `emctl pim apply <account> calendar` (P5 D15). The confirmation text says: "The event is moved to the Trash and removed from the server at the next sync. The first removal after setting up the account has to be approved with emctl or Settings." A local, unsynced event just goes to the Trash.
4. **Sync nudge.** After a successful write the app posts one `kEmMsgCheckNow` (`service` = `EM_SERVICE_CALENDAR`, `manual` = true, no `account`) to `kEmDaemonSignature`, no reply awaited, at most once per 10 seconds (further writes inside the interval are folded into one nudge at its end). With the daemon stopped nothing happens and the status line keeps "Waiting to sync".
5. **Failures.** `B_NO_MEMORY`, `B_DEVICE_FULL`, `B_PERMISSION_DENIED`, `B_FILE_EXISTS` (name clash on create: retry with the next suffix up to 9999) and `EmICalendar::Write` refusals are shown in the window (an inline red line on a failed Save; the draft stays), never swallowed.

### 4.4 Creating events

Creation entry points: the "+" button and Alt+N (the draft starts at the date cursor), a double click or a drag on empty space in a grid or month cell. They open the event window with the draft prefilled; the file is written only on Save. The default calendar is the last one used for a new event (initially the first enabled calendar of the first account); the default duration is one hour (a dragged range uses its own), 09:00 on a day that is not today, and all-day when started from the month view or the all-day band. The calendar menu lists enabled calendars only.

### 4.5 Delete and undo

Delete and Alt+Delete move the selected event to the Trash after the confirmation of 4.3 (shown once per session unless the user ticks "Do not ask again", kept in the settings). Undo (`CalUndoStack`, depth 20, session only): a delete is undone by moving the Trash file back (`BEntry::MoveTo` to the saved directory and name; fails with the name clash message if taken); a create is undone by trashing the new file; an edit or a drag is undone by calling `SaveEventEdit` again with the parsed content from before the write and the version read after it (so the revert is itself a checked, dirty-marking edit that keeps the identity, and is pushed like any edit; if the restored content equals the server's version the helper clears the dirty mark). Redo mirrors it. An entry is dropped when `SaveEventEdit` answers `B_MISMATCHED_VALUES` (a daemon pull replaced the file since), with a status note.

### 4.6 Drag to move and resize

In the day and week grid: a press on a chip's body starts a move after a 4 pixel threshold; a press within 6 pixels of its top or bottom edge starts a resize of that end (cursor changes over the edges). While dragging, the chip's ghost follows the pointer, snapped to 15 minutes (hold Shift to turn snapping off, 1 minute), the target time range is shown in the status line, horizontal movement changes the day (week view), and a drop in the all-day band turns a timed event all-day (a drop of an all-day event into the hour grid turns it timed with the default hour and one hour). The grid auto-scrolls when the pointer is within one row of its top or bottom edge. Release commits one write (`CalEventWriter::Update` with the moved draft) and Escape before release cancels. In the month view a press on an event picks it up whole and a drop on another day moves it by whole days, keeping time of day and duration; resizing is not offered there. An event that is view-only refuses to lift and flashes "Repeating events cannot be changed yet" in the status line. The drag arithmetic (`CalMove`) is UI-free: input an event, the original pointer position, the current position, the layout, snapping, and the zone; output the new `[start, end)` and the all-day flag; minimum duration 15 minutes, no negative durations, a move across a daylight change keeps local time of day (3.5).

## 5. The application

### 5.1 Tree

```
src/calendar/
  Makefile  Calendar.rdef.in  main.cpp  README.md
  CalendarApp.{h,cpp}  MainWindow.{h,cpp}  UiNames.h  ViewInterface.h
  model/    CalTime  CalLocale  CalClock  CalEvent  CalEventReader  CalSources  CalQuery  CalEventStore
            CalEventDraft  CalEventWriter  CalMove  CalUndo  CalSearch  CalSettings  CalSyncNudge  CalImport
  layout/   EventPacking  GridLayout  MonthLayout  YearLayout  MiniMonthLayout  HitTest
  ui/       SegmentedControl  SidebarView  CalendarListItem  MiniMonthView  TimeGridView  MonthView  YearView
            EventWindow  SearchResultsView  PrintJob
artwork/Calendar.svg   artwork/hvif/Calendar.hvif
tests/unit/calendar_time  calendar_store  calendar_layout  calendar_edit  calendar_search  calendar_shell
           calendar_grid  calendar_month  calendar_editor  calendar_searchui  calendar_print  calendar_open  calendar_e2e
tests/acceptance/calendar/
docs/design/calendar-app.md   docs/spikes/calendar-time.md (CA-1)
```

The Makefile is `src/preferences/Makefile` with the names changed: wildcards over `*.cpp model/*.cpp layout/*.cpp ui/*.cpp`, `LIBS := $(LINK_KIT) -lbe -ltracker -llocalestub -lroot` (no `-lmail`, `-lbnetapi`: the Calendar uses no mail or network class; the kit library is linked as every application does), `catkeys` target with `CATALOG_SIGNATURE := x-vnd.Druware-EnhancedMailCalendar`, the generated signature read from `BuildConfig.h` into the rdef.

### 5.2 Names and signatures

| Item | Release | Dev |
|---|---|---|
| Program | `Calendar` | the same |
| Signature (`kEmCalendarSignature`) | `application/x-vnd.Druware-EnhancedMailCalendar` | `application/x-vnd.Druware-EnhancedMailCalendar-dev` |
| Settings file | `<settings dir>/calendar.settings` | the dev settings dir `EnhancedMail-dev` |
| Event root | `~/calendar` | `~/calendar-dev` (through `EmPaths::CalendarRoot`) |
| Daemon addressed | `kEmDaemonSignature` | the dev daemon only |
| Test applications | `application/x-vnd.Druware-EmTest-calendar_<area>` | |

The constant is added to the generated block of the top-level `Makefile` next to `kEmSettingsSignature` and `kEmCtlSignature`, and `src/calendar` to `APP_CANDIDATES`. The visible name "Calendar" appears in the rdef `short_info`, the window title and the menus; the file name carries the `EnhancedMail` prefix like its siblings so that it does not clash with another program named Calendar a user may install (Q1).

### 5.3 Install path

`make install` copies the release program to `~/config/non-packaged/apps/EnhancedMail/Calendar`, registers it with `mimeset --apps -f`, and quits a running Calendar before replacing files, exactly as it does for Settings and the log window: `tools/install.sh` gets `CALENDAR_SIG`, the program in `PROGRAMS`, and the quit loop, and `tests/install/install-test.sh` its fixture entries (CA-13). Nothing else is installed; settings stay in the user's settings directory; the installer never touches calendar data.

### 5.4 Command line and dev options

Dev builds only (compiled out of release, `EM_DEV_BUILD`): `--calendar-root <dir>` (read this directory instead of `EmPaths::CalendarRoot`), `--settings-dir <dir>`, `--daemon <signature>` (for a fake daemon in tests), `--now <yyyy-mm-ddThh:mm:ssZ>` (a fixed clock), `--zone <name|+hh:mm>` (a fixed zone), `--test-hook`. The hook reached by `kSettingsTestCommand` is `SettingsTestHook`; `open` targets are `main` and `event` (with `uid`). Release accepts none of these and is verified by `make RELEASE=1 check-release-clean` and a `strings` check, as P4 section 4 item 7.

### 5.5 MIME binding for text/calendar

The rdef declares `text/calendar` among the application's supported types (`resource file_types message { "types" = "text/calendar" }`, UNVERIFIED that `rc` accepts that form, item 8; the implementer checks and uses the form that works), so Tracker's Open With lists the program for `.ics` files after `mimeset --apps -f`. The preferred application of the type is not changed by the build or the installer: `text/calendar` is not owned by this project (PimTypes.h) and a user may already have another program. The menu item "Calendar > Use Calendar for calendar files" is the opt-in: it confirms with an alert, remembers the previous preferred application in `calendar.settings` (`BMimeType::GetPreferredApp`), calls `SetPreferredApp(kEmCalendarSignature)`, and the same item then reads "Stop using Calendar for calendar files" and restores the remembered one (or `SetPreferredApp("")` when there was none). Opening a file: `RefsReceived` on a file below the calendar root selects that event and opens its window; a file elsewhere (a downloaded invitation) opens a read-only preview of its events with "Add to calendar" and a calendar menu, which copies each VEVENT into a new event file by the create path (CA-12). Dropping a calendar file on the window does the same.

### 5.6 The icon

An original design, drawn as `artwork/Calendar.svg` on the 64 by 64 view box in the SVG subset that `tools/svg2hvif.py` accepts (absolute path commands `M L Q A Z`, one subpath per path, `rect` with `rx`, `circle`, `ellipse`, linear and radial gradients, strokes only on untransformed elements, whole-unit stroke widths) and converted with `tools/svg2hvif.py -v artwork/Calendar.svg artwork/hvif/Calendar.hvif` (or `--tree artwork artwork/hvif`), then checked on the box with `tools/hvif-render.sh` at 16, 32 and 64 pixels. The design: a soft elliptical shadow at the foot (`ellipse` cx 32 cy 57 rx 22 ry 4, radial gradient black 0.35 to 0); a page `rect` x 9 y 12 w 46 h 42 rx 5 with a warm paper gradient (#fffdf7 to #e9e4d4) and a 1 unit outline #7d7766; a header band across the top of the page (a `path` following the page's rounded top corners, y 12 to 23) in a teal gradient (#2aa6a0 to #16807b); two binder rings (`rect` x 19 y 7 w 5 h 11 rx 2.5 and x 40 y 7 w 5 h 11 rx 2.5) with a silver gradient (#f2f4f6 to #9aa3ab) and a 1 unit outline #5f666c; below the band a grid of fifteen small rounded squares (five columns at x 12, 20, 28, 36, 44, three rows at y 28, 35, 42, each 6 wide and 5 high, rx 1) in #cfd3d6, one of them (column 4, row 2) in amber (#f2a516). No numerals, no letters, no red band, no shape taken from any existing icon; the palette and proportions are ours. If the converter refuses an element the implementer simplifies the design (drops the shadow first) and records the change in the package report. `tests/unit/appicons/AppIconTest.cpp` gets one case comparing the built program's `BEOS:ICON` with `artwork/hvif/Calendar.hvif` byte for byte, as for Settings (CA-13).

### 5.7 Settings file

`calendar.settings`, a flattened `BMessage` written atomically (temporary, rename, mode 0600) and ignored when unreadable (as `settings-app.settings`): window frame, last view (day, week, month, year), sidebar visible and width, the set of unticked calendar keys, per-key colour index overrides, the default calendar key for new events, the "do not ask again" flag for deletes, the previous preferred application of `text/calendar`. It holds nothing from the events. `CalSettings` loads and saves it and is UI-free.

### 5.8 Localisation, provenance, hygiene

Every user-visible string goes through `B_TRANSLATE` with `#undef B_TRANSLATION_CONTEXT` / `#define B_TRANSLATION_CONTEXT "<ClassName>"` per file, `-llocalestub`, `make -C src/calendar catkeys` writes `locales/en.catkeys` as for Settings; a unit test greps `ui/` and `model/` for user-visible literals in `SetText`, `BAlert`, `BButton` and `BMenuItem` constructors (the Settings `LiteralCheckTest` pattern). Month and weekday names, date and time formats, first weekday and 12/24 hour come from the Locale Kit behind `CalLocale` (accessor names UNVERIFIED at hrev60337, item 5); they are not catalog strings. Provenance: nothing is derived from another project; the packing, lane and hit-test algorithms are written here from the descriptions in section 6; no code, artwork, icon, colour table or text from Apple's Calendar or any other program; no screenshot of one is stored in the repository; `THIRD_PARTY.md` gets no row; an implementer who finds the need to derive from anything stops and reports (PLAN §2 decision 5). New files carry the MIT header. The reviewer's provenance check includes comparing the icon, the strings and the colour code against the statement above.

## 6. Interfaces and layout maths (normative sketches)

### 6.1 ViewInterface.h (CA-0)

```cpp
class CalView : public BView {					// DayWeek, Month, Year views derive from it
public:
	CalView(const char* name);
	virtual void	SetContext(CalContext* context) = 0;			// store, zone, locale, clock, source model; set once
	virtual void	SetCursor(const CalDate& date) = 0;				// the shown period follows
	virtual void	GetVisibleRange(int64* fromUtc, int64* toUtc) const = 0;	// the store asks for this padded
	virtual void	SelectEvent(const CalKey* key) = 0;				// NULL clears
	virtual BString	DescribeForTest() const = 0;					// "event <uid> <local start> <local end> x y w h" rows, for tests and the hook
};
```

Views post, never write: `kCalMsgOpenEvent` (key), `kCalMsgNewEvent` (start, end, allDay), `kCalMsgMoveEvent` (key, new start, end, allDay, `commit` bool for the live ghost), `kCalMsgShowDate` (date, view), `kCalMsgSelection` (key or none). `MainWindow` forwards writes to `CalEventWriter` on `cal:io`. `CalContext` is a plain struct of non-owning pointers.

### 6.2 Time-grid packing (`EventPacking`)

Input: the events of one day (as local minute-of-day intervals clipped to the day, minimum 15 minutes), sorted by start then longer first. Output per event: `column`, `columns` (of its cluster), `span`. Algorithm: a cluster is a maximal set of events chained by overlap; inside a cluster each event takes the first column whose last event has ended (first fit), the cluster's `columns` is the number of columns used; after assignment each event's `span` extends to the right over adjacent columns that hold no event overlapping it (so a lone late event is wide). Width = `span / columns` of the column width minus a 2 pixel gap; the x offset is `column / columns`. Stable for equal times by `CalKey`. Invariants tested: no two overlapping events share a rectangle area; events in different clusters use the full width; the result does not depend on input order beyond the sort key.

### 6.3 Month lanes (`MonthLayout`)

For a week row `[firstDay, firstDay+7)`: bars (all-day events and events of one day or more) are clipped to the row, sorted by first day, then longer first, then key, and placed first-fit into lanes (a lane is a set of non-overlapping day intervals); single-day timed events go below the bars of their day in start order. `capacity = floor((cellHeight - numberHeight) / rowHeight)`; a day whose bars plus timed rows exceed it shows `capacity - 1` rows and a "N more" row where N counts the hidden ones for that day (a bar hidden on one day counts on each day it covers). Output: rectangles per bar and row, per-day overflow counts, cell rectangles. Week count of a month and the first weekday come from the injected locale; a month starting on the first weekday still has a full row of the previous month's days (dimmed).

### 6.4 Year and mini month

`YearLayout`/`MiniMonthLayout`: from a year or a month, the month grids' rectangles, each cell's date, whether it is in the month, today, and (given counts) whether it has events; cell hit-test returns a `CalDate`. A mini month always shows six rows so that the sidebar does not change height.

### 6.5 Hit-testing

`HitTest` maps a point to: an event (chips on top, later ones above earlier ones), its top or bottom resize zone (6 pixels, only when the chip is at least 20 pixels high, else the whole chip is a move zone), a day column and a time snapped to 15 minutes (grid), an all-day band lane and day, a month cell and lane, an overflow row, a year-view day. All pure functions of the layout structures and a point.

## 7. Tests

Following the `settings_*` pattern: every area has a `Sources.cpp` that `#include`s the production `.cpp` files it tests; runners link the kit and `-llocalestub`; UI areas declare `EM_TEST_APP("application/x-vnd.Druware-EmTest-calendar_<area>")`, build windows and run them without `Show()` as `docs/spikes/settings-ui-testing.md` describes, drive them with `SettingsTestHook` (`Dump`, `Set`, `Click`, `Wait`) and read the views' `DescribeForTest()`; scratch directories are under `build/<config>/tests/scratch/<area>/` and no test touches `~/calendar`, `~/calendar-dev` or `~/config`. The clock, zone, locale and query source are always injected. Limited test rule: each package runs `make test-<its areas>` and nothing else (CA-0 also runs the `pim` area for the kit reader it adds); there is one release build, `check-release-clean` and `make install` at the end.

- **`calendar_time` (CA-1).** `CalDate` arithmetic (month ends, leap years including 1900, 2000, 2100, negative day steps, weekday for known dates, `DaysBetween`), `CalDateTime` ordering; `CalZone` fixed offset round trips; the daylight zone (America/Los_Angeles, Europe/Berlin through `EmEventZones`) around both changes: 23 and 25 hour days, a skipped hour, a repeated hour; the UTC range of a local day; the all-day rule (UTC fields, no conversion) in a zone west of UTC and one east; `CalLocale` fakes for first weekday 0 and 1, 12 and 24 hour formats; period titles for the four views; `CalClock` fixed.
- **`calendar_store` (CA-2).** `CalEventReader` on scratch files written with `EmPimStore::WriteEvent` (attributes round trip: timed, all-day, recurring member, cancelled, no `CAL:start`, wrong type); `CalEvent` predicates (`IsSeriesMaster` for a master, an occurrence, an exception, an unsupported-recurrence master, a CalDAV-style whole series, a single event); `CalSourceModel` over a scratch root (accounts, calendars, files ignored at the wrong depth, a calendar appearing later, a local calendar without `PIM:collection_href`); the store over the fake `CalQuerySource` (range requests supersede, padding, filtering by enabled sources, Trash paths, dot files, the 150 ms coalescing, the removed-old plus created-new pair as one update keeping the key, the watch budget fallback, 5000-event cap); the production `CalBQuerySource` against real scratch files on the box: the compound range query returns exactly the overlapping events (before, inside, straddling both edges, zero length, far future, in Trash, in a dot file), a created, removed and renamed file reach the live target (UNVERIFIED shapes pinned here, item 2), the fallback single-predicate query gives the same answer; the index precondition (the tests create `CAL:start` and `CAL:end` indices on the scratch volume with `fs_create_index` when missing, the same indices the release daemon creates; if the volume cannot, the real-query cases skip with a message).
- **`calendar_layout` (CA-3).** `EventPacking` table cases (none, one, two overlapping, chain a-b-c where a and c do not overlap, nested, identical times, zero length, 30 events in one cluster, order independence); `GridLayout` hour metrics at font sizes 9 and 24, minimum chip height, midnight split of an event, all-day band lanes and the "+N" overflow; `MonthLayout` for months of 28 to 31 days starting on every weekday for both first weekdays (rows 4 to 6), bars across week boundaries, lane assignment, capacity and overflow counts; `YearLayout`, `MiniMonthLayout` (six rows); `HitTest` every zone and the boundaries between them.
- **`pim_store` additions (CA-0k, `EventEditTest.cpp`).** `SaveEventEdit` on a synced event: keeps `PIM:href`, `PIM:etag`, `PIM:account`, `PIM:modified`, `PIM:synthesised`, `CAL:last_modified`, the old `PIM:hash`, a user attribute (`META:x`) and a Tracker attribute; sets `PIM:dirty` = 1; removes `PIM:error`; the content equals the argument byte for byte; the file keeps its name and type; the scan of the result against the original's state classifies the entry DIRTY with `EM_PIM_SCAN_DIRTY_FLAG` and `EM_PIM_SCAN_DIRTY_CONTENT` (and `EM_PIM_SCAN_MOVED`), the CREATE and ORPHAN counts are 0, the directory holds exactly one event file and `AdoptFromScan` leaves one item; a characterisation case showing why the helper exists (`WriteEvent` with `replace` and a default `EmPimSyncAttributes` loses `PIM:href`); restoring the uploaded content clears the dirty mark; `B_MISMATCHED_VALUES` when the href, the hash or the node differs from `expected`, file untouched; `B_NOT_ALLOWED` for `PIM:readonly`; `B_BUFFER_OVERFLOW` over 3 MiB; a `Derive` refusal returned with the error text and nothing written; an event with no identity gets none; each `SetWriteFaultForTesting` fault leaves the old file complete or the new one complete. `CreateLocalEvent`: unique name with the " (2)" rule, retry on `B_FILE_EXISTS`, with an account id `PIM:account` and `PIM:dirty` = 1 and no `PIM:href`, `PIM:etag` or `PIM:hash`, without one no `PIM:*`; the scan classifies a stamped one CREATE; `B_BAD_VALUE` for a missing directory.
- **`calendar_edit` (CA-4).** `CalEventDraft` validation table and UTF-8 cuts; draft to iCalendar into an existing parsed `.ics` keeping unknown properties, VTIMEZONE and other VEVENTs byte for byte, all-day versus timed writing, alarm add, change, remove and "custom alarm left alone"; `CalEventWriter` over the kit helpers on scratch files: an update of a synced event keeps `PIM:href`, `PIM:etag`, `PIM:account`, the old `PIM:hash`, `PIM:modified`, `CAL:last_modified`, a user attribute and the file name, sets `PIM:dirty`, never writes `LAST-MODIFIED`; the scan of the result against a state holding the original item classifies exactly one entry for that `PIM:href` as DIRTY (never CREATE or ORPHAN), the directory still holds exactly one event file, and applying the scan to the state creates no second item (the no-duplicate case); a second edit after a first keeps working from the re-read version; an update of a file a simulated pull replaced gives `B_MISMATCHED_VALUES` and leaves the file untouched; a view-only event is `B_NOT_ALLOWED`; create makes a unique name and a file the kit's own `EmPimStore::Scan` classifies as a create (and, in a directory without `PIM:collection_href`, one with no `PIM:*` at all); delete moves into a scratch Trash directory and `EmPimStore::FindInTrash` finds it by identity; `CalMove` (snap, minimum duration, across days, across a daylight change, into and out of the all-day band, month day move keeping time of day); `CalUndoStack` (delete, create, edit, move, redo, invalidation by `B_MISMATCHED_VALUES`).
- **`calendar_search` (CA-5).** `CalSearch::Build` escaping table (`*`, `?`, `\`, `"`, spaces, empty, only wildcards, non-ASCII, 254 byte cut), grouping by uid, ordering and the 500-row cut, over the fake query source and, on the box, the production source with scratch files (case-insensitivity UNVERIFIED, item 7); `CalSettings` round trip, unreadable file, atomic write, unknown keys kept, colour index by key hash stability; `CalSyncNudge` throttling (one per 10 s, the folded trailing nudge) with a fake clock and a fake messenger sink.
- **`calendar_shell` (CA-6).** Main window builds and lays out at font sizes 9 and 20 with no empty or out-of-parent frame; every name of `UiNames.h` that belongs to it exists once; the toolbar, menus and shortcuts post the right messages; view switching keeps the cursor; Today; sidebar tick filters without a new query; settings persist and restore; the sidebar toggle; the literal check; the hook protocol on this window; a cross-process smoke: the dev binary started with `--test-hook --calendar-root <scratch> --now ... --zone ...`, windows listed, a view switched, `quit` with status 0 within 5 s, and the same binary without `--test-hook` ignoring the command.
- **`calendar_grid`, `calendar_month` (CA-7, CA-8).** Views hosted alone: the chips in `DescribeForTest()` match `EventPacking`/`MonthLayout` for a canned set (including a 5-way overlap, an all-day span over a week boundary, a cancelled and a dirty event); click, double click, rubber band and drag (synthetic `BMessage` mouse events through the view's methods) produce the right `kCalMsg*` requests with the right times; keyboard (arrows, Tab, Return, Delete, Escape cancels a drag); the now line moves with the fake clock; view-only events refuse to lift; year view dots from counts.
- **`calendar_editor` (CA-9).** The event window for a new event, a synced event, a local event, a view-only event (all controls disabled, note shown), validation messages, the external-change bar, Save writes the expected file (checked with the kit reader and the `EmPimStore::Scan` classification), Cancel with a changed draft asks, Delete confirmation text, name uniqueness, a failed write shown inline with the draft kept.
- **`calendar_searchui`, `calendar_print`, `calendar_open`, `calendar_e2e` (CA-10, CA-11, CA-12, CA-14).** The results list and its keyboard; the print page maths (how many pages a month, week or day takes at a given paper size, scaling to one page, no drawing); `RefsReceived` for a file in and out of the calendar root, the preview window and "Add to calendar"; MIME opt-in with a test type instead of `text/calendar` (the real type is never touched by tests); and the end-to-end area (CA-14) below.
- **Acceptance `tests/acceptance/calendar/` (CA-14).** With the dev daemon, the mock Graph server of P5-10 and the dev Calendar with the hook: CA-A1 seed a single event and a weekly series on the mock server, sync, and the Calendar's day, week and month dumps show the single event once and each occurrence once and no master; CA-A2 a server-side change reaches the open window without any user action (live update, within the debounce plus one daemon pass); CA-A3 edit the event in the event window: the file has `PIM:dirty`, the mock server sees a PATCH with `If-Match`, the file is clean again afterwards; CA-A4 create an event in a Graph calendar: the mock server sees a POST, the file is stamped; CA-A5 delete: the file is in the Trash, after `emctl pim apply` (the first destructive plan is held) the mock server sees a DELETE; CA-A6 a series occurrence is view-only (fields disabled, no write, no `PIM:dirty`); CA-A7 a stale edit (server changed meanwhile) shows the bar and, when kept, ends as a 412 with a `.conflict` copy and the server's version in the file; CA-A8 the daemon stopped: view, edit and create still work and push when it returns; CA-A9 `make RELEASE=1 check-release-clean` passes and the release program has neither the hook nor the dev options; CA-A10 no write touches `~/calendar`, `~/people`, `~/mail` or `~/config/settings/Mail` (checked by `find -newer`).
- **Manual checklist (the user, at the desktop).** M1 the main window looks like a Haiku window (tab order, fonts, spacing) in light and dark colour schemes and at a large font; M2 the four views against real data from the user's account; M3 drag a chip and resize it; M4 the now line and Today; M5 edit, create and delete an event and see it in Outlook on the web; M6 the icon at 16, 32 and 64 pixels in Tracker and the Deskbar; M7 `hey application/x-vnd.Druware-EnhancedMailCalendar-dev get Title of Window 0` answers; M8 "Use Calendar for calendar files" and back; M9 print one month (if CA-11 is built).

## 8. Packages

Sizes: S under about 400 changed lines with tests, M about 400 to 1200, L more. "Box" means built and tested on the Haiku box. Every package ends with a report and a verdict, no commit by the implementer. A file belongs to one package; where two packages touch a file they are sequential. Implementers: tests as in D17.

### 8.1 Dependency order

```
Wave 0:  CA-0 Foundation and kit reader | CA-1 Time, date, locale | CA-I Icon artwork                                  (3 in parallel)
Wave 1:  CA-0k Kit helpers (after NA-1 merged) | CA-2 Sources, events, store | CA-3 Layout maths | CA-4 Edit model | CA-5 Search, settings, nudge   (5 in parallel; need CA-0 and CA-1; CA-4's writer needs CA-0k)
Wave 2:  CA-6 Shell and sidebar | CA-7 Day and week views | CA-8 Month and year views | CA-9 Event window              (4 in parallel; need Wave 1 as listed)
Wave 3:  CA-10 Search UI | CA-11 Printing (optional) | CA-12 Open files and MIME | CA-13 Icon wiring, install, Deskbar   (4 in parallel; need Wave 2 as listed)
Wave 4:  CA-14 End-to-end and acceptance -> the user's live checks (M1..M9) -> one release build, check-release-clean, make install -> verdict
```

The orchestrator runs only the areas of a wave's packages after the wave, never `make test`.

### 8.2 Package table

| Pkg | Title | Files (new unless marked) | Depends on | Tests (areas) | Size |
|---|---|---|---|---|---|
| CA-0 | Foundation, skeleton, kit reader | top-level `Makefile` (`kEmCalendarSignature`, `src/calendar` in `APP_CANDIDATES`; only those lines), `src/kit/headers/EnhancedMail/EventAttributes.h` and `src/kit/pim/EventAttributes.cpp` (G1: `EmEventAttributes::Read(BNode&, EmEventAttributes*)`, appended only), `tests/unit/pim/EventAttributesReadTest.cpp`, `src/calendar/{Makefile, Calendar.rdef.in (no icon yet), main.cpp, README.md, CalendarApp.*, MainWindow.* (an empty window), UiNames.h, ViewInterface.h}`, stub files for every `ui/*` and `model/*` class of section 5.1 with the signatures of section 6 (bodies returning `B_NOT_SUPPORTED` where a link needs them) | none | `pim` (the Read cases) | M |
| CA-0k | Kit helpers for event edit and create | `src/kit/headers/EnhancedMail/PimFiles.h` and `src/kit/pim/PimFiles.cpp` (additions only: `EmPimEventVersion`, `ReadEventVersion`, `SaveEventEdit`, `CreateLocalEvent`; a behaviour-preserving extraction of NA-1's shared steps is allowed, section 4.3), `tests/unit/pim_store/EventEditTest.cpp` (new) | NA-1 of `docs/design/notes-app.md` merged (same two files); otherwise none | `pim_store` (EventEditTest below, plus the unchanged NoteEditTest) | M |
| CA-1 | Time, date, locale, clock | `model/{CalTime,CalLocale,CalClock}.*`, `docs/spikes/calendar-time.md` (first: the `localtime_r`/`mktime`/`BTimeZone` and Locale Kit checks on the box, verbatim), `tests/unit/calendar_time/*` | none (headers in CA-0 are stubs it replaces; sequential on those files) | `calendar_time` | M |
| CA-I | Icon artwork | `artwork/Calendar.svg`, `artwork/hvif/Calendar.hvif` | none | the converter's own run (`svg2hvif.py -v`) and `hvif-render.sh` PNGs attached to the report | S |
| CA-2 | Sources, event model, store, queries | `model/{CalEvent,CalEventReader,CalSources,CalQuery,CalEventStore}.*`, `tests/unit/calendar_store/*` | CA-0, CA-1 | `calendar_store` | L |
| CA-3 | Layout maths | `layout/{EventPacking,GridLayout,MonthLayout,YearLayout,MiniMonthLayout,HitTest}.*`, `tests/unit/calendar_layout/*` | CA-0, CA-1 | `calendar_layout` | M |
| CA-4 | Edit model | `model/{CalEventDraft,CalEventWriter,CalMove,CalUndo}.*`, `tests/unit/calendar_edit/*` | CA-0, CA-1; `CalEventWriter` and its tests wait for CA-0k, the rest does not | `calendar_edit` | L |
| CA-5 | Search, settings, sync nudge | `model/{CalSearch,CalSettings,CalSyncNudge}.*`, `tests/unit/calendar_search/*` | CA-0, CA-1 | `calendar_search` | M |
| CA-6 | Shell, toolbar, sidebar, mini month | `CalendarApp.*`, `MainWindow.*`, `UiNames.h` (additions), `main.cpp`, `ui/{SegmentedControl,SidebarView,CalendarListItem,MiniMonthView}.*`, `tests/unit/calendar_shell/*` | CA-0, CA-1, CA-2, CA-3, CA-5 | `calendar_shell` | L |
| CA-7 | Day and week views with drag | `ui/TimeGridView.*`, `tests/unit/calendar_grid/*` | CA-0 to CA-4 | `calendar_grid` | L |
| CA-8 | Month and year views with drag | `ui/{MonthView,YearView}.*`, `tests/unit/calendar_month/*` | CA-0 to CA-4 | `calendar_month` | L |
| CA-9 | Event window, create and delete flows | `ui/EventWindow.*`, `tests/unit/calendar_editor/*` | CA-0 to CA-2, CA-4 (hence CA-0k) | `calendar_editor` | L |
| CA-10 | Search UI | `ui/SearchResultsView.*`, `MainWindow.*` (the search wiring, sequential after CA-6), `tests/unit/calendar_searchui/*` | CA-5, CA-6 | `calendar_searchui` | S |
| CA-11 | Printing (optional) | `ui/PrintJob.*`, `MainWindow.*` (menu item, sequential), `tests/unit/calendar_print/*` (page maths only; no printer on the box) | CA-7, CA-8 | `calendar_print` | M |
| CA-12 | Open files, import, MIME opt-in | `model/CalImport.*`, `CalendarApp.*` (`RefsReceived`, sequential), `Calendar.rdef.in` (file types), the preview window in `ui/EventWindow.*` (sequential after CA-9), `tests/unit/calendar_open/*` | CA-4, CA-6, CA-9 | `calendar_open` | M |
| CA-13 | Icon wiring, install, Deskbar entry | `src/calendar/Makefile` and `Calendar.rdef.in` (icon import, same rule as Settings), `tools/install.sh`, `tests/install/install-test.sh`, `tests/unit/appicons/AppIconTest.cpp` (one case), `src/deskbar/*` (a "Calendar" item launching `kEmCalendarSignature`; dev by `entry_ref` as `SettingsLauncher` does) and `tests/unit/deskbar/*` additions | CA-0, CA-I, CA-6 | `deskbar`, `appicons`, `test-install` (the three it touches) | M |
| CA-14 | End to end and acceptance | `tests/unit/calendar_e2e/*`, `tests/acceptance/calendar/*` (A1 to A10), `tests/acceptance/tools/*` (a `calendar` command: seed through the mock, read the tree), `docs/HARDWARE-TEST.md` (a "Calendar" section), `docs/PLAN.md` (the §1 amendment and an as-built note after the verdict, by the orchestrator) | all | `calendar_e2e`, then the acceptance scripts | M |

CA-11 can be dropped with no effect on the others (Q8). CA-X (a recurrence expander in the kit and its use by the views) is not scheduled; it is the answer to G3 and belongs with P7.

### 8.3 End of the work

Once, on the box: `make RELEASE=1 all check-release-clean` and `make install` (dry run first, as at the pre-P5 close), then the live checks M1 to M9. Dev builds read `~/calendar-dev` and talk to the dev daemon only; the release install is the first thing that touches `~/calendar`. No package runs a full `make test`.

## 9. Things the kit is missing

| # | Gap | Needed by | Resolution here |
|---|---|---|---|
| G1 | No reader of `CAL:*` from a node (`EmEventAttributes` writes only). | CA-2 | CA-0 appends `EmEventAttributes::Read(BNode&, EmEventAttributes*)` (reads every name of `Names()`, B_BAD_TYPE on a wrong type, B_OK with absent fields), tested in `pim`. The app does not duplicate attribute names. |
| G2 | No explicit marker for a series master; the app infers it from `PIM:readonly` and no `CAL:recurrence_id`. | CA-2 | Works today for Graph. Recommended daemon follow-up: write an explicit attribute (for example `CAL:series` = 1 on the master) in `GraphCalendar::_WriteEvent` and `EmEventAttributes`, and let the app prefer it. Not required for this work. |
| G3 | No recurrence expander (`RRULE`, `EXDATE`, `RDATE`, overrides) in the kit. | P7 (CalDAV keeps a whole series in one file); not needed for Graph | Not built here (the user said not to expand a master a second time). The app draws such a file once with a repeat note (3.4). An `EmRecurrence::Expand(series, from, to)` in `src/kit/pim` is the missing piece and a P7 package. |
| G4 | No calendar metadata beyond the directory: no colour, no read-only flag (Graph has `hexColor` and `canEdit`, the daemon stores neither). | nice to have | The app computes colours itself (D12) and treats every directory as writable (the daemon refuses a push it cannot do and sets `PIM:error`). |
| G5 | The sync window (30 and 180 days by default, per-service `window_*` settings) is not published to other programs. | the "not synced yet" hint | The app uses the defaults as constants; reading the account's service settings through `EmAccountStore` is possible later. |
| G6 | Held destructive plans can only be approved by Settings and emctl (sender policy). | delete flow | The app cannot approve; it tells the user (4.3). `kEmMsgSyncStatus` could show "N held" in the status line; not in this version. |
| G7 | `EmIsEntryInTrash` is a private header; Trash detection is via `EmPimStore::TrashDirectories`. | CA-2 | Public API used; no gap. |
| G8 | No kit function saves an edit of an event without dropping its sync identity and base hash, or checks the version; `WriteEvent` alone is unsafe for edits (section 0). | CA-4, CA-9 | CA-0k adds `SaveEventEdit`, `ReadEventVersion`, `CreateLocalEvent` beside Notes' NA-1 helpers (4.3). Needed, not optional. |

Nothing else was found missing: the file writer (`WriteFile`, used by CA-0k's helpers), the Trash move, the UUID, the iCalendar model with round-trip of unknown properties, the sync attributes reader, the paths and the daemon's check-now message exist and are sufficient.

## 10. Open questions for the user, with the defaults the orchestrator proceeds with

| # | Question | Default |
|---|---|---|
| Q1 | Program and visible name. | Program `EnhancedMailCalendar` (like `EnhancedMailSettings`), visible name "Calendar". Say if the file should be named just `Calendar`. Answered 2026-11-17: the program is named `Calendar` (and the Event application `Event`). |
| Q2 | Source directory. | `src/calendar` (the tree's convention), not `src/apps/calendar`. |
| Q3 | How to recognise a series master. | The heuristic of 3.4 now; an explicit daemon-written marker (G2) as a later change. |
| Q4 | Calendars the app creates or deletes. | None. It shows every directory two levels below the calendar root; an unsynced directory is a local calendar the user makes in Tracker. No server calendar creation. |
| Q5 | Edit scope. | Single events only, the fields of 4.1; series view-only; no change of calendar for a synced event; no attendee, repeat or availability editing. |
| Q6 | Alerts. | The alert field is stored (`VALARM`) and pushed by the daemon; the app itself shows no notification when an alert is due. |
| Q7 | MIME binding. | Supported type only; the preferred application of `text/calendar` changes only through the explicit, reversible menu item. |
| Q8 | Printing. | Included as the last package CA-11, `BPrintJob`, current view; droppable without effect. |
| Q9 | Hours and weeks. | First weekday and 12/24 hour from the locale; the grid scrolls to the current hour minus two (07:00 on other days); no working-hours shading; no week numbers. |
| Q10 | Nudge the daemon after a write. | Yes, one `kEmMsgCheckNow` (calendar, all accounts), at most every 10 s. |
| Q11 | Search fields. | `CAL:summary` and `CAL:location` (as asked), not the description. |
| Q12 | Cancelled events. | Shown greyed and struck through, not hidden. |
| Q13 | Colours. | Automatic from the calendar key, changeable per calendar from the sidebar menu, stored only in the app's settings. |
| Q14 | Undo. | Session-only, depth 20, for delete, create, edit and drag. |
| Q15 | A period beyond the sync window. | A quiet status-line note for the future side only (30 days back is not worth a note because old files stay). |
| Q16 | PLAN §1 non-goal "a calendar or notes application". | Done: that one line of `docs/PLAN.md` now says it is superseded by the user's request of 2026-11-10 and points to this document and `docs/design/notes-app.md`. |
| Q17 | Test hook. | Reuse `SettingsTestHook` by path; do not duplicate or move it. |
| Q18 | Default event shape. | One hour, 09:00 on another day than today, all-day from the month view and the all-day band, in the first enabled calendar of the first account until the user chooses another. |
| Q19 | What a delete tells the user. | The confirmation of 4.3, including the first-removal approval, with "do not ask again". |
| Q20 | Daemon stopped at start. | No dialog. The app runs from the files, the status line shows "Waiting to sync" for pending changes, and the sync nudge is skipped. |

## 11. UNVERIFIED items carried by this design

1. That BFS answers `(CAL:end > a) && (CAL:start < b)` correctly and fast with both attributes indexed (CA-2 pins it; the fallback is one predicate plus an in-memory test).
2. The live query shapes: no notification for an attribute change on a node that matches before and after; the exact `B_ENTRY_CREATED`/`B_ENTRY_REMOVED` sequence, with the dot-named temporary and the rename, when the daemon replaces a file; whether `watch_node` on a replaced node delivers a removal; whether renames of matching files are reported at all (CA-2 tests pin each on the box).
3. That the node monitor budget (4096 per team) leaves room for 1500 watches next to the live query and the directory watches.
4. That `BQuery::PushString(text, true)` gives a case-insensitive wildcard match on the indexed `CAL:summary` and what escaping of `*`, `?`, `\` and `"` BFS patterns need (CA-5).
5. The Locale Kit accessors for the first day of the week, 12/24 hour and month and weekday names at hrev60337 (CA-1 spike).
6. That `localtime_r` and `mktime` apply the user's time zone and its daylight rules on Haiku, or that `BTimeZone` plus offset arithmetic must be used instead (CA-1 spike, `docs/spikes/calendar-time.md`).
7. Whether BFS answers a query on an unindexed attribute (P5 3.4); the app does not depend on it except in the slow, warned case of a missing index.
8. That `rc` accepts `resource file_types message { "types" = "text/calendar" }` and that `mimeset --apps -f` registers the supported type for Open With (CA-12 checks).
9. That `BPrintJob` can be exercised only by page maths on the box (no printer): the print output is a manual item.
10. That synthetic mouse and key `BMessage`s delivered to a view not shown on screen behave like real input in the window tests (the Settings spike S4 covered controls, not custom views).
11. Drawing speed for several hundred chips and a six week month on the box's app_server (no caching layer is designed; a bitmap cache of the grid background is the fallback).
12. That the state `SaveEventEdit` leaves (old `PIM:hash`, new content, `PIM:dirty` = 1, new node) is classified DIRTY and not CREATE by the real scan and adopted without a second item (read from `PimFiles.cpp`; the CA-0k test runs the scan).
13. That compiling `SettingsTestHook.cpp` into a second application and its runners causes no clash with the Settings runners' symbols (each is a separate binary).

## 12. Non-goals

Free/busy and availability editing, invitations and responses (iTIP), attendee editing, repeat-rule editing and creation, time zones per event (display is always the system zone), the calendar creation or deletion on a server, shared or delegate calendars, tasks (VTODO), alert notifications and sounds, Notes or Contacts views, week numbers, working-hours shading, calendar subscriptions by URL, importing from other applications, drag and drop between calendars of different accounts, a two-pane list view, a preferences window, packaging into an hpkg (P9), translations (catalog keys are generated, none shipped), accessibility beyond keyboard reach and standard colours, and any change to the daemon (the follow-ups G2 and G3 are separate work).
