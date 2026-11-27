/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_ROOT_H
#define CAL_ROOT_H


// Where the Calendar and Event work: local files in ~/Calendar
// (CalPaths::LocalRoot) in the <root>/<account>/<calendar>/<file> layout
// of CalSources, in every build kind (standalone-calendar.md 3.3).


#include <Path.h>
#include <SupportDefs.h>

#include <HaikuCalendar/BuildConfig.h>
#include <HaikuCalendar/Paths.h>


// The calendar made in the local root (kCalLocalRootName, Paths.h) when it
// has none (account directory, calendar directory). Fixed names, not
// translated: they are directories on disk.
static const char* const kCalLocalAccountName = "Local";
static const char* const kCalLocalCalendarName = "Calendar";

// The settings directory calendar.settings is copied from once
// (CalSettings::CopyOnce, standalone-calendar.md 3.3).
#ifdef CAL_DEV_BUILD
static const char* const kCalOldSettingsDirName = "EnhancedMail-dev";
#else
static const char* const kCalOldSettingsDirName = "EnhancedMail";
#endif


// ~/config/settings/<kCalOldSettingsDirName>; not created.
status_t	CalOldSettingsDirectory(BPath* path);

// Creates <root>/Local/Calendar (and root) unless root already holds a
// writable calendar (CalSourceModel, not CalSource::readOnly), so a new
// event always has a calendar.
status_t	CalEnsureLocalCalendar(const char* root);

// ~/Calendar with its calendar ensured and the calendar indices created.
status_t	CalLocalRoot(BPath* root);


#endif	// CAL_ROOT_H
