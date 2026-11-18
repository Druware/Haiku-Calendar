/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_MODE_H
#define CAL_MODE_H


// Where the Calendar and Event work, decided once at launch. With an
// account that syncs calendars, on the daemon's tree (EmPaths::
// CalendarRoot); without one, on local files in ~/Calendar, which keeps the
// same <root>/<account>/<calendar>/<file> layout (CalSources) so the rest of
// the model does not care. Accounts set up later are seen at the next
// launch.


#include <Path.h>
#include <SupportDefs.h>


class EmAccount;


// The local root's name below B_USER_DIRECTORY, and the calendar made in
// it when it has none (account directory, calendar directory). Fixed
// names, not translated: they are directories on disk.
static const char* const kCalLocalRootName = "Calendar";
static const char* const kCalLocalAccountName = "Local";
static const char* const kCalLocalCalendarName = "Calendar";


// An enabled account with its calendar service enabled.
bool		CalAccountSyncsCalendars(const EmAccount& account);
// Any account of <settingsDirectory>/accounts does (EmAccountStore::Load,
// which may create that directory); false when they cannot be read.
bool		CalDaemonSyncsCalendars(const char* settingsDirectory);

// Creates <root>/Local/Calendar (and root) unless root already holds a
// calendar (CalSourceModel), so a new event always has a calendar.
status_t	CalEnsureLocalCalendar(const char* root);

// The root for the accounts of settingsDirectory: the daemon's tree
// (*accountCalendars true) or ~/Calendar with its calendar ensured and the
// calendar indices created, as the daemon does, since it may never run.
status_t	CalChooseRoot(const char* settingsDirectory, BPath* root,
				bool* accountCalendars);


#endif	// CAL_MODE_H
