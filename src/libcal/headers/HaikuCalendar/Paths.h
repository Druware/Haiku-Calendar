/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_PATHS_H
#define HAIKU_CALENDAR_PATHS_H


// Where the calendar files and the settings live (standalone-calendar.md
// section 3.3). Functions without a create argument only compute the path.


#include <Path.h>
#include <SupportDefs.h>


// The local root's name below B_USER_DIRECTORY: ~/Calendar in every build
// kind. Not translated: it is a directory on disk.
static const char* const kCalLocalRootName = "Calendar";


class CalPaths {
public:
	static	status_t	LocalRoot(BPath* path);								// ~/<kCalLocalRootName>
	static	status_t	SettingsDirectory(BPath* path, bool create = true);	// ~/config/settings/<kCalSettingsDirName>, created mode 0700
};


#endif	// HAIKU_CALENDAR_PATHS_H
