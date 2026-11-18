/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalMode.h"

#include <vector>

#include <Directory.h>
#include <FindDirectory.h>

#include <EnhancedMail/Account.h>
#include <EnhancedMail/Defs.h>
#include <EnhancedMail/Logger.h>
#include <EnhancedMail/Paths.h>
#include <EnhancedMail/PimTypes.h>

#include "CalSources.h"


bool
CalAccountSyncsCalendars(const EmAccount& account)
{
	const EmServiceConfig* calendar = account.Service(EM_SERVICE_CALENDAR);
	return account.enabled && calendar != NULL && calendar->enabled;
}


bool
CalDaemonSyncsCalendars(const char* settingsDirectory)
{
	EmAccountStore store(settingsDirectory);
	if (store.Load() != B_OK)
		return false;
	for (int32 i = 0; i < store.CountAccounts(); i++) {
		EmAccount account;
		if (store.GetAt(i, &account) == B_OK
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
	if (*accountCalendars)
		return EmPaths::CalendarRoot(root);

	status_t status = find_directory(B_USER_DIRECTORY, root);
	if (status == B_OK)
		status = root->Append(kCalLocalRootName);
	if (status == B_OK)
		status = CalEnsureLocalCalendar(root->Path());
	if (status != B_OK)
		return status;
	// Without the CAL:start and CAL:end indices the queries find nothing;
	// a failure only costs the status line's "index is not set up" note.
	status_t indices = EmCreatePimIndices();
	if (indices != B_OK) {
		EmLogger::Write(kEmLogWarning, NULL, NULL, "calendar.local", indices,
			NULL, 0, "cannot create the calendar indices");
	}
	return B_OK;
}
