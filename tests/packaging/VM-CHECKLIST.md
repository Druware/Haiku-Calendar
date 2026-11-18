# Install, upgrade and removal check of the haiku_calendar package on a throw-away VM

This check really installs and removes packages, so it runs only on a throw-away Haiku VM (the mail repository's VM, `/Users/arsatori/VMs/haiku`, QEMU, ssh on port 2222 as `user`, host snapshots `pre-enhancedmail-2026-11-11` and `pre-hpkg-beta6-2026-11-12`), never on the Haiku box in use. Go back to a snapshot before each scenario. There is no script yet: every step is a command or a look at the screen, and each scenario ends with a PASS or FAIL line in the report.

Packages: `enhanced_mail-0.1.0~test5-1-x86_64.hpkg` and `enhanced_mail_devel-0.1.0~test5-1-x86_64.hpkg` (mail repository, `make package RELEASE=1 EM_PACKAGE_TEST_COUNTER=5`), `haiku_calendar-0.1.0~test1-1-x86_64.hpkg` (this repository, `make package`), and for U-HC2 the test4 hpkg. Quote the names in a shell: the tilde is part of them.

## U-HC1 Fresh install

1. Copy `enhanced_mail` test5, `enhanced_mail_devel` and `haiku_calendar` into `~/config/packages`; restart.
2. `open application/x-vnd.Druware-EnhancedMailCalendar` and `open application/x-vnd.Druware-EnhancedMailEvent` start the programs; `roster` shows them from `/boot/home/config/apps/HaikuCalendar/`.
3. `catattr META:PPATH ~/config/settings/mime_db/application/x-vnd.druware-enhancedmailcalendar` (and `...event`) name `/boot/home/config/apps/HaikuCalendar/...`.
4. The Deskbar's Applications menu has "Haiku Calendar" and "Haiku Calendar Event"; `~/config/var/log/HaikuCalendar-package.log` has the post-install "done" line.

## U-HC2 Upgrade from enhanced_mail test4

1. Install test4 and restart; note `catattr META:PREF_APP ~/config/settings/mime_db/text/calendar`.
2. Drop test5 and `haiku_calendar` into `~/config/packages`, remove test4; restart.
3. No file conflict was reported; the hints of both signatures point into `apps/HaikuCalendar`; the preferred application of `text/calendar` is what step 1 noted; the Deskbar menu has no "EnhancedMail Calendar" or "EnhancedMail Event" entry any more.
4. Record what the package daemon did while test4 and `haiku_calendar` were both present (VERIFY V3 of the split design: two programs with one signature).

## U-HC3 Remove haiku_calendar

1. From U-HC1, with the Calendar open: `pkgman uninstall -H -y haiku_calendar` (and once, from a fresh U-HC1, by deleting the hpkg file).
2. The Calendar was quit; both hints are gone; the daemon still runs (`emctl ping`); `~/calendar` and `calendar.settings` are unchanged.

## U-HC4 Remove enhanced_mail while haiku_calendar is installed

1. From U-HC1: remove the `enhanced_mail` hpkg.
2. `haiku_calendar` stays active (it has no `enhanced_mail` requirement: the kit is linked in); `open application/x-vnd.Druware-EnhancedMailCalendar` starts the Calendar on local files in `~/Calendar`. Record anything else `pkgman` or the package daemon report.

## Manual steps

Then the steps M1 to M10 and E1 to E5 of `docs/HARDWARE-TEST.md`, from the packaged paths, owner-run.
