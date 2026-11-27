/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// calendar_sync: the calendar subscription server (standalone-calendar.md
// section 6).


#include <HaikuCalendar/Log.h>

#include "SyncApp.h"


int
main(int argc, char** argv)
{
	SyncOptions options;
	status_t status = SyncApp::ParseOptions(argc, argv, &options);
	if (status != B_OK) {
		CalLog::Write(kCalLogError, "sync.app", status, "invalid options");
		return 2;
	}
	status_t error = B_OK;
	SyncApp application(options, &error);
	if (error != B_OK) {
		// B_ALREADY_RUNNING: the registrar refused a second instance
		// (B_SINGLE_LAUNCH), which keeps the first.
		return error == B_ALREADY_RUNNING ? 0 : 1;
	}
	application.Run();
	return application.ExitStatus();
}
