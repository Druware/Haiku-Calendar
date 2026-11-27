/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_MIRROR_H
#define CAL_MIRROR_H


// The mirror engine of the sync server (standalone-calendar.md 5.1, 5.2):
// one refresh of one subscription directory ~/Calendar/Subscriptions/<name>
// from a fetched iCalendar text. UI-free; one thread at a time per
// directory (the server's worker).
//
// Refresh. Sets CAL:sub_busy and asks the source for the text with the
// directory's validators (CAL:sub_etag, CAL:sub_modified). A failed fetch,
// a text that is not iCalendar (parsed with kFeedLimits), a text with no
// usable event while the mirror has files ("The feed contains no events":
// an empty answer never wipes a mirror) and a write error are failures:
// CAL:sub_error (at most 200 bytes) and CAL:sub_attempt are set and
// CAL:sub_failures is counted up; the validators stay, so the next run
// fetches and rewrites everything. A failure before the apply changes
// nothing else. Otherwise every VEVENT becomes one file, keyed by (UID,
// RECURRENCE-ID): a VCALENDAR with the feed's PRODID and VERSION, the
// VTIMEZONEs the event names (CalICalendar::SplitEvent) and the event. A
// VEVENT without UID, one Derive refuses (with the resolver for zones
// CalEventZones does not know) and one over kCalMaxFileBytes are skipped
// and counted; of two with one key the last is kept. The mirror's files
// are the regular files of the directory with CAL:readonly int32 1; every
// other file (a user's own) is never read, written or deleted. A file
// whose content and CAL:* attributes are what the feed gives is left as it
// is (same node); a changed one is replaced under its name (a new node); a
// new one is created as CalPimStore::EventFileName made unique; a file
// whose key the feed lacks, and every duplicate of a key after the first
// by name, is deleted (not put in the Trash). Creates and replaces come
// first, deletes last; every write is CalPimStore::WriteFile (atomic per
// file) with CAL:readonly 1, the derived CAL:* attributes (CAL:calendar is
// the directory's name) and no PIM:*. A write error stops the apply where
// it is; nothing is rolled back, and the next run converges because the
// algorithm is idempotent. Temporaries a crash left are removed first. On
// success: the new validators, PIM:last_sync and CAL:sub_attempt are set,
// CAL:sub_failures is 0, CAL:sub_error is removed (or says how many events
// were skipped and the first reason), and one INFO line with the counts is
// logged. A 304 answer is a success that changes no file. CAL:sub_busy is
// removed at the end in every case.
//
// Series (5.6). A master with RRULE or RDATE is expanded by
// CalRecurrence over 30 days before to 400 days after now, at most 2000
// occurrences a series and 20000 a refresh (and 64 MiB of them): the
// master file then gets PIM:readonly 1 (the apps hide it), each occurrence
// is a file of its own (RECURRENCE-ID, PIM:readonly 1), an override
// replaces its occurrence and a cancelled one (STATUS:CANCELLED) removes
// it. A series that is not expanded (a rule outside the subset, over a
// cap) is written as before, a single file drawn once, and counted:
// CAL:sub_error then says so when nothing was skipped.
//
// Remove. The subscription is gone: the mirror's files are deleted; the
// directory too when it is then empty, else (a user's file is in it) it
// loses CAL:subscription, CAL:readonly and the state attributes and stays
// as an ordinary folder.


#include <vector>

#include <String.h>
#include <SupportDefs.h>

#include <HaikuCalendar/ICalendar.h>


class CalZoneResolver;


// What a source answered (the add-on's fetch, phase 6 and 7).
struct CalMirrorFetch {
	enum Outcome {
		FETCH_OK = 0,			// data holds the text
		FETCH_NOT_MODIFIED,		// the validators still match
		FETCH_FAILED			// error and errorText say why
	};

			Outcome			outcome = FETCH_FAILED;
			BString			data;
			BString			etag;			// FETCH_OK: validators, "" for none
			BString			lastModified;
			status_t		error = B_ERROR;
			BString			errorText;		// for the user; never the address
};


class CalMirrorSource {
public:
	virtual					~CalMirrorSource();

	// etag and lastModified are "" when the directory has none.
	virtual	void			Fetch(const char* etag, const char* lastModified,
								CalMirrorFetch* result) = 0;
};


struct CalMirrorCounts {
			int32			created = 0;
			int32			replaced = 0;
			int32			deleted = 0;
			int32			unchanged = 0;
			int32			skipped = 0;
			std::vector<BString> skipReasons;	// the first three
			int32			notExpanded = 0;	// series written once (5.6)
			BString			notExpandedReason;	// the first
};


class CalMirror {
public:
	// The parse limits of a feed (standalone-calendar.md 5.2).
	static	const CalICalLimits	kFeedLimits;	// 16 MiB, 400000 lines
	static	const char* const	kTag;			// of WriteFile's temporaries

	// B_OK after a success (also a 304), else the failure: the fetch's
	// error (B_ERROR if it gave none), B_BAD_DATA for a text that is not
	// iCalendar or has no event, a write error as returned, B_BAD_VALUE for
	// a NULL argument or a directory that is not one. now is epoch seconds.
	// counts may be NULL.
	static	status_t		Refresh(const char* directory,
								CalMirrorSource& source,
								const CalZoneResolver* resolver, int64 now,
								CalMirrorCounts* counts);

	// B_OK, or the first error (the rest is still done).
	static	status_t		Remove(const char* directory);
};


#endif	// CAL_MIRROR_H
