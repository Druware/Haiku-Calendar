/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_MODE_H
#define CAL_MODE_H


// Where the Calendar and Event work, decided once at launch. With an
// account that syncs calendars, on the daemon's tree (~/calendar, dev
// builds ~/calendar-dev); without one, on local files in ~/Calendar
// (CalPaths::LocalRoot), which keeps the
// same <root>/<account>/<calendar>/<file> layout (CalSources) so the rest of
// the model does not care. Accounts set up later are seen at the next
// launch.


#include <Message.h>
#include <Path.h>
#include <SupportDefs.h>

#include <HaikuCalendar/Paths.h>


// The calendar made in the local root (kCalLocalRootName, Paths.h) when it
// has none (account directory, calendar directory). Fixed names, not
// translated: they are directories on disk.
static const char* const kCalLocalAccountName = "Local";
static const char* const kCalLocalCalendarName = "Calendar";


// The daemon's settings directory, ~/config/settings/<kCalOldSettingsDirName>
// (CalDaemon.h); not created.
status_t	CalDaemonSettingsDirectory(BPath* path);

// An enabled account with its calendar service enabled: the archive of
// the daemon's account file (bool "enabled", default true; message
// "services" with message "calendar" and its bool "enabled", default
// false).
bool		CalAccountSyncsCalendars(const BMessage& account);
// Any account file (<settingsDirectory>/accounts/*.account) does; false
// when there is none or none can be read.
bool		CalDaemonSyncsCalendars(const char* settingsDirectory);

// Creates <root>/Local/Calendar (and root) unless root already holds a
// calendar (CalSourceModel), so a new event always has a calendar.
status_t	CalEnsureLocalCalendar(const char* root);

// The root for the accounts of the daemon's settingsDirectory: its tree
// (*accountCalendars true) or ~/Calendar with its calendar ensured and the
// calendar indices created, as the daemon does, since it may never run.
status_t	CalChooseRoot(const char* settingsDirectory, BPath* root,
				bool* accountCalendars);


#endif	// CAL_MODE_H
