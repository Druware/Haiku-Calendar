# Install, upgrade and removal check of the haiku_calendar package on a throw-away VM

This check really installs and removes packages, so it runs only on a throw-away Haiku VM (the mail repository's VM, `/Users/arsatori/VMs/haiku`, QEMU, ssh on port 2222 as `user`, host snapshots `pre-enhancedmail-2026-11-11` and `pre-hpkg-beta6-2026-11-12`), never on the Haiku box in use. Go back to a snapshot before each scenario. There is no script yet: every step is a command or a look at the screen, and each scenario ends with a PASS or FAIL line in the report.

Run every scenario on x86_64 and on arm64 (the hpkg of that architecture). Packages: `enhanced_mail-0.1.0~test5-1-x86_64.hpkg` and `enhanced_mail_devel-0.1.0~test5-1-x86_64.hpkg` (mail repository, `make package RELEASE=1 EM_PACKAGE_TEST_COUNTER=5`), `haiku_calendar-0.1.0~test1-1-x86_64.hpkg` (this repository, `make package`), and for U-HC2 the test4 hpkg. Quote the names in a shell: the tilde is part of them.

## U-HC1 Fresh install

1. Copy only `haiku_calendar` into `~/config/packages` (no `enhanced_mail` package: the package must activate without it). Before restarting: `package list -p` of the hpkg shows `apps/HaikuCalendar/{Calendar,Event,calendar_sync}`, `add-ons/HaikuCalendar/sources/ical` and `data/launch/haiku-calendar-sync`; `~/config/data/launch/haiku-calendar-sync` and `~/config/add-ons/HaikuCalendar/sources/ical` exist.
2. Without restarting: `roster | grep CalendarSync` shows nothing (job files are read once per session); open the Calendar and add a subscription (Calendar > Subscriptions…, for example `webcal://www.officeholidays.com/ics/usa`): the Calendar starts the server (`roster` shows `calendar_sync` from `/boot/home/config/apps/HaikuCalendar/`) and the feed's events appear read-only.
3. Restart (log in). U3: `launch_roster list | grep calendar` and `launch_roster info x-vnd.druware-calendarsync` show the job, `event = or [initial_volumes_mounted]`, and it running; `roster | grep CalendarSync` shows the server without the Calendar having been opened.
4. U5: kill the server (`kill <team>` from `roster`, then once more after a fresh start with `quit application/x-vnd.Druware-CalendarSync`); after a minute `roster | grep CalendarSync` still shows nothing (a `job` is not restarted); opening the Calendar (which has a subscription) starts it again.
5. `open application/x-vnd.Druware-Calendar` and `open application/x-vnd.Druware-CalendarEvent` start the programs; `roster` shows them from `/boot/home/config/apps/HaikuCalendar/`.
6. `catattr META:PPATH ~/config/settings/mime_db/application/x-vnd.druware-calendar` (and `...calendarevent`, `...calendarsync`) name `/boot/home/config/apps/HaikuCalendar/...`.
7. The Deskbar's Applications menu has "Haiku Calendar" and "Haiku Calendar Event" (and no entry for `calendar_sync`); `~/config/var/log/HaikuCalendar-package.log` has the post-install "done" line.

## U-HC2 Upgrade from enhanced_mail test4

1. Install test4 and restart; note `catattr META:PREF_APP ~/config/settings/mime_db/text/calendar`.
2. Drop test5 and `haiku_calendar` into `~/config/packages`, remove test4; restart.
3. No file conflict was reported; the hints of both signatures point into `apps/HaikuCalendar`; the preferred application of `text/calendar` is what step 1 noted; the Deskbar menu has no "EnhancedMail Calendar" or "EnhancedMail Event" entry any more.
4. Record what the package daemon did while test4 and `haiku_calendar` were both present (VERIFY V3 of the split design: two programs with one signature).

## U-HC3 Remove haiku_calendar

1. From U-HC1, with the Calendar open and `calendar_sync` running (`roster | grep CalendarSync`): `pkgman uninstall -H -y haiku_calendar` (and once, from a fresh U-HC1, by deleting the hpkg file).
2. The Calendar and `calendar_sync` were quit (the package log has the pre-uninstall `quit application/x-vnd.Druware-CalendarSync` line and "not running"), and the server did not come back; the three hints are gone; `~/config/data/launch/haiku-calendar-sync` is gone; if `enhanced_mail` is installed the daemon still runs (`emctl ping`); `~/calendar`, `~/Calendar/Subscriptions` and `calendar.settings` are unchanged.

## U-HC4 Remove enhanced_mail while haiku_calendar is installed

1. From U-HC1: remove the `enhanced_mail` hpkg.
2. `haiku_calendar` stays active (it has no `enhanced_mail` requirement: the kit is linked in); `open application/x-vnd.Druware-Calendar` starts the Calendar on local files in `~/Calendar`. Record anything else `pkgman` or the package daemon report.

## U-HC5 Desktop replicants across install, upgrade and removal

1. From U-HC1: turn on "Show replicants" in the Deskbar, open the Calendar and drag its day, week, month and year views onto the Desktop. They draw with no background, over a wallpaper and over a plain colour.
2. Log out and in: the four replicants are back at their place and size, and clicks open the Calendar at the event or day.
3. Upgrade: put a newer `haiku_calendar` hpkg in place of the installed one without logging out (the package file system replaces the executable Tracker has loaded; untested so far). The replicants keep drawing and Tracker does not crash; log out and in, and they come back from the new package. Record the result.
4. Remove: `pkgman uninstall -H -y haiku_calendar`; the replicants still draw until Tracker restarts. Log out and in: they are gone, and reinstalling does not bring them back (known: no zombies, `replicants.md` section 12).

## Manual steps

Then the steps M1 to M10 and E1 to E5 of `docs/HARDWARE-TEST.md`, from the packaged paths, owner-run.
