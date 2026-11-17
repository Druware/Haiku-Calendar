# Hardware test of the Calendar and Event applications

Copied on 2026-11-17 from section 9d of `docs/HARDWARE-TEST.md` of the Enhanced Mail repository; the section references (9a, 5, 7) are to that file. The applications now come from the `haiku_calendar` package.

## 9d. Calendar application

The `haiku_calendar` package carries `EnhancedMailCalendar`, the Calendar application (`docs/design/calendar-app.md`; these are its manual checks M1 to M9 of section 7). It shows the event files of section 9a in `~/calendar/<account>/<calendar>/` in day, week, month and year views and edits them. It never talks to a server: it writes files and the daemon syncs them, so these steps need the calendar sync of 9a to work, and the account of 9a is the one to use. Use the throwaway Outlook.com account, never the main one. Printing (M9) is not built in this version.

What was tested before the hardware, on the dev box on 2026-11-11: the unit and window areas of the Calendar, the integration area `calendar_e2e` (the Calendar's own model, views and windows with the real graph calendar sync against the mock Graph server: 9 of 9 scenarios passed, plus its linked-root case) and the acceptance run `tests/acceptance/calendar` (the real dev Calendar, driven through its dev test hook, with the real dev daemon on `~/calendar-dev`, which was a symbolic link to a scratch volume: 173 checks passed, none failed). The release build is the first one that touches the real `~/calendar`, and nothing below has been run against Outlook.com yet.

Before starting:
- Install `haiku_calendar` (`packaging/TESTING.txt`) next to `enhanced_mail` test5 or newer; `EnhancedMailCalendar` is in `~/config/apps/HaikuCalendar` and the Deskbar's Applications menu has a "Haiku Calendar" item.
- The calendar service is on for the account and the first calendar sync has run (9a): `~/calendar/<account>/` holds a calendar folder with `.ics` files.
- Have on the server, made in Outlook on the web: one single event in the coming days, one weekly series, one all-day event, one event with a location.

Facts of the build that the steps rely on:
- **Files are the model.** The views read the `CAL:*` attributes of the files; the Calendar never shows a series master, only the occurrence files the daemon wrote. A series and its occurrences are view-only (every field of the event window disabled, a note at the top, drags refused with "Repeating events cannot be changed yet").
- **Writes.** Save in the event window and the drop of a drag write the file at once with `PIM:dirty` = 1 and keep `PIM:href`; a new event is a file with no `PIM:*` until the next sync stamps and uploads it. After a write the Calendar asks the daemon for one calendar sync (at most every 10 seconds); "Sync now" (Alt+R) asks at once.
- **Delete.** Delete moves the file to the Trash after a question asked once per session ("Don't ask again" makes it never ask). The first deletion after the account's first sync is held: approve it with `emctl pim apply <account> calendar` or in Settings.
- **Changed on the server while open.** An event window with unsaved changes shows "This event was changed on the server" with Reload and Keep my version when a sync brings a newer version. Keep my version and Save replace the server's change; if the server changes it once more before that push, the server's version wins and the edit is kept beside the file as `<name>.conflict`.
- **Calendar root.** `~/calendar` may be a symbolic link to another volume (fixed during CA-14: before, such a root left every view empty).
- **Calendar files.** A `.ics` file from outside `~/calendar` (a downloaded invitation) opens as a preview with "Add to calendar"; the file itself is not changed. The Calendar becomes the preferred application of `text/calendar` only through "Use Calendar for calendar files" in the Calendar menu, which can be undone.

Steps (one item per bullet; tick them in a notes file):
1. **M1 Look.** Open the Calendar from the Deskbar menu. The window looks like a Haiku window: toolbar, sidebar with the account and its calendar ticked, mini month, status line ("Synced N minutes ago"). Tab moves through the toolbar, the search field, the sidebar and the view. Check light and dark colour schemes (Appearance) and a large font.
2. **M2 Views.** Day, week, month and year (Alt+1 to Alt+4) show the events of the account at their times; the weekly series shows each occurrence once; the all-day event is in the band above the hours. Compare with Outlook on the web.
3. **M3 Drag.** In the week view drag the single event to another day and hour, and drag its bottom edge to make it longer. After the sync Outlook on the web shows the new time. A drag of an occurrence of the series is refused with the note in the status line.
4. **M4 Now and Today.** Today's column has the now line, which moves every minute; Today (Alt+T) comes back to today from another month.
5. **M5 Edit, create, delete.** Double click the event and change its title and location, Save: after the sync Outlook shows the change. Make a new event with "+" and Save: it appears in Outlook. Delete it (answer "Move to Trash"): it is in the Trash; run `emctl pim status <account>` (held=1 the first time), approve with `emctl pim apply <account> calendar`, and it is gone from Outlook. Then change an event in Outlook while its window is open here with an unsaved change: the bar shows; try Reload once and Keep my version once.
6. **M6 Icon.** The Calendar icon looks right at 16, 32 and 64 pixels in Tracker and in the Deskbar menu.
7. **M7 Scripting.** `hey application/x-vnd.Druware-EnhancedMailCalendar get Title of Window 0` answers "Calendar".
8. **M8 Calendar files.** Note the preferred application of `text/calendar` first (FileTypes). Calendar menu, "Use Calendar for calendar files", confirm: a double click on a downloaded `.ics` opens it in the Calendar's preview; "Add to calendar" adds its event. Then "Stop using Calendar for calendar files": the earlier preferred application is back.
9. **Search and calendars.** Type a word of an event title in the search field and Return: the results list it; Escape shows the view again. Untick the calendar in the sidebar: its events disappear; tick it: they are back.
10. **The daemon stopped.** Stop the daemon, edit and create an event (both are written; Sync now says the daemon is not running), start the daemon and choose Sync now: both reach Outlook.

After the test: the Calendar keeps its window, view, ticks and colours in `~/config/settings/EnhancedMail/calendar.settings`. Removing `haiku_calendar` leaves its settings and the files in `~/calendar` in place; use "Stop using Calendar for calendar files" first if step 8 left the Calendar as the preferred application.

### Event application

The package also carries `EnhancedMailEvent`, the Event application (`docs/design/event-app.md` Part C): one event per window, with the Calendar's own event window and import preview. It is in `~/config/apps/HaikuCalendar` and the Deskbar's Applications menu has a "Haiku Calendar Event" item. Event declares `text/calendar` as a supported type only and never makes itself the type's preferred application; the package runs no register step for it.

1. **E1 New event.** Choose Event in the Deskbar menu: a new event window opens at the next full hour. Save it into the account's calendar; the file appears in `~/calendar/<account>/<calendar>/` and, after the next calendar sync, in Outlook on the web.
2. **E2 Open an event.** In Tracker, open an event file of `~/calendar/<account>/<calendar>/` with Event (Open With). Change the title and Save; the Calendar, if open, shows the new title, and the daemon pushes the change.
3. **E3 Outside file.** Open a downloaded `.ics` with Event (Open With): the import preview opens with "Add to calendar"; the file itself is not changed.
4. **E4 Side by side.** The Calendar and Event run at the same time; an event saved in one shows in the other.
5. **E5 Preferred application.** `catattr META:PREF_APP ~/config/settings/mime_db/text/calendar` is what it was before the install (Event did not take it).

After the test: Event shares the Calendar's `~/config/settings/EnhancedMail/calendar.settings`.

