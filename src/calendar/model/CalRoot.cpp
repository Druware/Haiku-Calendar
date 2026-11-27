/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalRoot.h"

#include <vector>

#include <Directory.h>
#include <FindDirectory.h>

#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/PimTypes.h>

#include "CalSources.h"


status_t
CalOldSettingsDirectory(BPath* path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, path);
	if (status == B_OK)
		status = path->Append(kCalOldSettingsDirName);
	return status;
}


status_t
CalEnsureLocalCalendar(const char* root)
{
	CalSourceModel sources(root);
	sources.Rescan();
	std::vector<CalSource> list;
	sources.GetSources(&list);
	// A subscription's read-only mirror is no place for a new event.
	for (size_t i = 0; i < list.size(); i++) {
		if (!list[i].readOnly)
			return B_OK;
	}
	BPath calendar(root);
	status_t status = calendar.Append(kCalLocalAccountName);
	if (status == B_OK)
		status = calendar.Append(kCalLocalCalendarName);
	if (status == B_OK)
		status = create_directory(calendar.Path(), 0755);
	return status;
}


status_t
CalLocalRoot(BPath* root)
{
	status_t status = CalPaths::LocalRoot(root);
	if (status == B_OK)
		status = CalEnsureLocalCalendar(root->Path());
	if (status != B_OK)
		return status;
	// Without the CAL:start and CAL:end indices the queries find nothing;
	// a failure only costs the status line's "index is not set up" note.
	status_t indices = CalCreatePimIndices();
	if (indices != B_OK) {
		CalLog::Write(kCalLogWarning, "calendar.local", indices,
			"cannot create the calendar indices");
	}
	return B_OK;
}
