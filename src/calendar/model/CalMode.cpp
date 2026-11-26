/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalMode.h"

#include <string.h>

#include <vector>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>

#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/PimTypes.h>

#include "CalDaemon.h"
#include "CalSources.h"


status_t
CalDaemonSettingsDirectory(BPath* path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, path);
	if (status == B_OK)
		status = path->Append(kCalOldSettingsDirName);
	return status;
}


bool
CalAccountSyncsCalendars(const BMessage& account)
{
	BMessage services;
	BMessage calendar;
	return account.GetBool("enabled", true)
		&& account.FindMessage("services", &services) == B_OK
		&& services.FindMessage("calendar", &calendar) == B_OK
		&& calendar.GetBool("enabled", false);
}


bool
CalDaemonSyncsCalendars(const char* settingsDirectory)
{
	// shortcut: reads the daemon's account files directly instead of its
	// EmAccountStore (no format or Validate check, corrupt files are only
	// skipped); goes with the daemon mode (standalone-calendar.md 4).
	BPath accounts(settingsDirectory, "accounts");
	BDirectory directory(accounts.Path());
	if (accounts.InitCheck() != B_OK || directory.InitCheck() != B_OK)
		return false;
	static const char* const kSuffix = ".account";
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) != B_OK || name[0] == '.')
			continue;
		size_t length = strlen(name);
		if (length <= strlen(kSuffix)
			|| strcmp(name + length - strlen(kSuffix), kSuffix) != 0)
			continue;
		BFile file(&entry, B_READ_ONLY);
		BMessage account;
		if (file.InitCheck() == B_OK && account.Unflatten(&file) == B_OK
			&& CalAccountSyncsCalendars(account))
			return true;
	}
	return false;
}


status_t
CalEnsureLocalCalendar(const char* root)
{
	CalSourceModel sources(root);
	sources.Rescan();
	std::vector<CalSource> list;
	sources.GetSources(&list);
	if (!list.empty())
		return B_OK;
	BPath calendar(root);
	status_t status = calendar.Append(kCalLocalAccountName);
	if (status == B_OK)
		status = calendar.Append(kCalLocalCalendarName);
	if (status == B_OK)
		status = create_directory(calendar.Path(), 0755);
	return status;
}


status_t
CalChooseRoot(const char* settingsDirectory, BPath* root,
	bool* accountCalendars)
{
	*accountCalendars = CalDaemonSyncsCalendars(settingsDirectory);
	if (*accountCalendars) {
		status_t status = find_directory(B_USER_DIRECTORY, root);
		if (status == B_OK)
			status = root->Append(kCalDaemonRootName);
		return status;
	}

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
