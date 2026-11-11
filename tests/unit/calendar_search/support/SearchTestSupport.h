/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SEARCH_TEST_SUPPORT_H
#define SEARCH_TEST_SUPPORT_H


// Shared helpers of the calendar_search area: a fresh scratch directory
// under the build tree (never ~/calendar or ~/config) and an event value.


#include <stdlib.h>

#include <string>

#include <Directory.h>

#include "../../../../src/calendar/model/CalEvent.h"


// An empty directory build/<config>/tests/scratch/calendar_search/<name>,
// or "" when it cannot be made.
static inline std::string
search_scratch(const char* name)
{
	std::string base = std::string(EM_BUILD_DIR)
		+ "/tests/scratch/calendar_search";
	std::string path = base + "/" + name;
	std::string command = "rm -rf '" + path + "'";
	if (system(command.c_str()) != 0)
		return std::string();
	if (create_directory(path.c_str(), 0700) != B_OK)
		return std::string();
	return path;
}


// A timed, single, writable, synced event; the tests change what they
// need. Its ref names a file that does not exist (the grouping never opens
// it).
static inline CalEvent
make_event(const char* uid, const char* summary, int64 start, int64 end)
{
	CalEvent event;
	event.ref = entry_ref(1, 2, summary);
	event.node = node_ref();
	event.sourceKey = "account/calendar";
	event.uid = uid;
	event.summary = summary;
	event.start = start;
	event.end = end;
	event.allDay = false;
	event.hasRrule = false;
	event.hasRecurrenceId = false;
	event.recurrenceId = 0;
	event.readonly = false;
	event.dirty = false;
	event.synced = true;
	return event;
}


#endif	// SEARCH_TEST_SUPPORT_H
