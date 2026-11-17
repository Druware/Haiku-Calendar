/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_EDIT_SUPPORT_H
#define CALENDAR_EDIT_SUPPORT_H


// Helpers of the calendar_edit tests: events written the way the daemon's
// pull writes them (EmPimStore::WriteEvent with an identity), attribute
// reads, the scan of a calendar directory. Every file lives below the
// build tree's scratch (MailStoreTestUtil's reset_scratch).


#include <sys/types.h>

#include <map>
#include <string>
#include <vector>

#include <Entry.h>
#include <String.h>

#include <EnhancedMail/ICalendar.h>
#include <EnhancedMail/PimFiles.h>
#include <EnhancedMail/PimState.h>

#include "../../support/MailStoreTestUtil.h"
#include "../../../src/calendar/model/CalSources.h"


extern const char* const kEdAccount;	// em-00000000beef
extern const char* const kEdCollection;
extern const char* const kEdHref;
extern const char* const kEdEtag;
extern const int64 kEdNoon;				// 2026-11-10T12:00:00Z
extern const int64 kEdLastModified;


// "BEGIN:VCALENDAR ... END:VCALENDAR" around one VEVENT with UID uid-ed-1,
// DTSTART at kEdNoon and DTEND an hour later, SUMMARY summary, an unknown
// property X-EM-TEST;X-P=1:keep me, and extra lines inside the VEVENT.
std::string		ed_event_text(const char* summary, const char* extra = "");
bool			ed_parse(const std::string& text, EmICalComponent* calendar);
// EmICalendar::Write of calendar ("" when it refuses).
std::string		ed_written(const EmICalComponent& calendar);
BString			ed_hash(const std::string& text);

// A synced event in dir as the pull writes it: PIM:account, href, etag,
// modified, synthesised (and readonly when asked), CAL:* derived with the
// calendar name "Calendar", CAL:last_modified, a user attribute META:x and
// a PIM:error. The path, "" on a failure.
std::string		ed_store_synced(const std::string& dir, const char* name,
					const std::string& text, bool readonly = false);
// The daemon's pull replacing the file: WriteEvent with replace, a new
// change key, the identity kept.
bool			ed_simulate_pull(const std::string& path,
					const std::string& text);

std::string		ed_attr_text(const std::string& path, const char* name);
int64			ed_attr_number(const std::string& path, const char* name);
bool			ed_has_attr(const std::string& path, const char* name);
int32			ed_count_pim(const std::string& path);
ino_t			ed_inode(const std::string& path);
std::vector<std::string> ed_entries(const std::string& dir);
entry_ref		ed_ref(const std::string& path);
std::string		ed_content(const std::string& path);

bool			ed_make_dir(const std::string& path);
CalSource		ed_source(const std::string& path, const char* name);

// The state item the daemon keeps for the synced event at path.
EmPimItem		ed_item(const std::string& path);
EmPimScanRequest ed_scan_request(const std::string& dir,
					const EmPimServiceState* state);


#endif	// CALENDAR_EDIT_SUPPORT_H
