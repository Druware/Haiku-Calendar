# Haiku Calendar

A calendar for Haiku and RenkuOS. It shows your events in day, week, month and year views, opens `.ics` files, subscribes to online calendars, and can put any view on your Desktop. It is meant to replace the old HaikuArchives Calendar in the Deskbar.

**Status:** early test releases (`0.1.0~test`). It works, but expect rough edges, and please report them.

## What you can do

- **Four views.** Day, week, month and year, with Previous, Next and Today buttons.
- **Create and edit events.** Click the **+** button, or double-click or drag on empty space in a view. Drag an event to move it or resize it.
- **Search.** Find events by title or location with the Search box.
- **Open and import `.ics` files.** The **Event** app opens one event per window and previews `.ics` files with "Add to calendar".
- **Subscribe to calendars.** Add a `webcal://`, `https://`, `http://` or file address under **Calendar > Subscriptions…**. Subscribed calendars are read-only, are refreshed in the background (from every 15 minutes to once a day) and keep working with Calendar closed. Repeating events in a feed are shown.
- **Calendars sidebar.** Show or hide each calendar and pick its colour. Right-click a subscription to refresh, edit or remove it.
- **Desktop replicants.** Each view can sit on your Desktop, see below.

## Requirements

- Haiku R1/beta6 or RenkuOS, revision hrev60072_799 or newer
- 64-bit: x86_64 or arm64
- Internet access, only for subscriptions

## Installing

Haiku Calendar comes as a package, `haiku_calendar-<version>-<arch>.hpkg`, for example `haiku_calendar-0.1.0~test1-1-x86_64.hpkg` or `...-arm64.hpkg`. Test packages are given out by the author (see "Getting help"); you can also build one yourself, see `CONTRIBUTING.md`. Copy the file into `~/config/packages/` (not `/boot/system/packages`).

After installing, the Deskbar's Applications menu has **Haiku Calendar** and **Haiku Calendar Event**. Read `packaging/TESTING.txt` (it also ships in the package) once before you install; it covers updating from the Enhanced Mail test packages.

## Getting started

1. Open **Haiku Calendar** from the Deskbar. On first launch it creates `~/Calendar/Local/Calendar`, your own calendar.
2. Add an event: click **+** (or choose **Calendar > New event**), fill in the title and time, and save.
3. Switch views with the Day, Week, Month and Year buttons (or the **View** menu). **Calendars** shows or hides the sidebar.
4. Subscribe to a calendar: **Calendar > Subscriptions… > Add…**, give it a name and an address, for example `webcal://www.officeholidays.com/ics/usa`. Its events show up after a few seconds.
5. Put a view on the Desktop: turn on **Show replicants** in the Deskbar menu, then drag the small handle in the bottom right corner of a view onto the Desktop. It has no background of its own, follows today, and works with Calendar closed. Click an event to open it, or a day to open that day in Calendar. Right-click the handle and choose **Remove replicant** to take it off.

To make Calendar the application for calendar files, choose **Calendar > Use Calendar for calendar files**.

## Your data

- Events live in `~/Calendar` as plain `.ics` files with Haiku attributes, so Tracker queries work. Your own events are in `~/Calendar/Local/Calendar`; subscriptions are mirrored into `~/Calendar/Subscriptions/<name>`.
- Settings: `~/config/settings/HaikuCalendar/calendar.settings`; subscriptions: `~/config/settings/HaikuCalendar/subscriptions.settings`.
- The background sync log: `~/config/var/log/HaikuCalendarSync.log`. It never contains your feed addresses, only their host names.

## Removing it

Delete the hpkg from `~/config/packages`, or run `pkgman uninstall -H haiku_calendar`. Your events, settings and subscribed calendar files stay where they are. If you made Calendar the application for calendar files, choose **Stop using Calendar for calendar files** first. Remove subscriptions in Calendar first if you want their files gone.

Desktop replicants are removed for good the next time Tracker restarts after Calendar is removed or moved (log out, restart, or Tracker quitting). Reinstalling does not bring them back; drag them out again.

## Known limitations

- Subscribed calendars are read-only.
- You cannot create your own repeating events yet.
- No CalDAV, Google or Microsoft accounts yet.
- No HTTP authentication for subscriptions.
- Printing is not available in this version.
- This is a test release: installing, removing and updating the package have had little testing.

## Getting help

Report problems or ask questions on the [issue tracker](https://github.com/Druware/HaikuCalendar/issues). Please say which Haiku version and architecture you use.

## License

MIT, see `LICENSE` and `THIRD_PARTY.md`.

## For developers

Building, tests, source layout and design documents are in [`CONTRIBUTING.md`](CONTRIBUTING.md).
