/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_PIM_FILES_H
#define HAIKU_CALENDAR_PIM_FILES_H


// The event files of a calendar tree, copied from the Enhanced Mail kit's
// PimFiles.h (event subset): file names, the atomic write of a file with
// its attributes, the edit and create of an event by an application, the
// attribute changes on one file, and the Trash. Nothing here talks to a
// server. Files whose name starts with a dot are never items: the
// temporaries of this class are ".em-pim-tmp-<tag>-<n>" (the kit's prefix,
// so the kit's programs and these clean up each other's leftovers).
//
// Writing (WriteFile): the content goes to a temporary file in the target
// directory, then every attribute (the MIME type in BEOS:TYPE included),
// fsync, and a rename onto the final name; then the directory is synced.
// Replacing a file keeps every attribute of the old node except BEOS:TYPE,
// the PIM:* sync attributes, the attributes written now and, with
// CAL_PIM_MAPPING_EVENT, every name of CalEventAttributes::Names() (a
// mapped attribute the new version lacks is removed). So a user's own
// attributes and Tracker's survive a rewrite. B_STRING_TYPE attributes
// under an indexed name are capped (CalPimCapIndexedString, PimTypes.h). A
// crash at any point leaves either the old file (or none) or the new one,
// plus at most one temporary that RemoveStaleTemporaries deletes.
//
// Thread safety: the functions keep no state except the process-wide test
// fault.


#include <sys/types.h>

#include <set>
#include <vector>

#include <Entry.h>
#include <Message.h>
#include <Node.h>
#include <Path.h>
#include <String.h>

#include <SupportDefs.h>


class CalICalComponent;


// The sync attributes of section 3.4.
#define CAL_ATTR_PIM_ACCOUNT				"PIM:account"			// string
#define CAL_ATTR_PIM_HREF				"PIM:href"				// string, the immutable Graph id
#define CAL_ATTR_PIM_ETAG				"PIM:etag"				// string, the change key
#define CAL_ATTR_PIM_MODIFIED			"PIM:modified"			// int64, lastModifiedDateTime in epoch seconds
#define CAL_ATTR_PIM_DIRTY				"PIM:dirty"				// int32, 1 = changed locally, not pushed
#define CAL_ATTR_PIM_SYNTHESISED			"PIM:synthesised"		// int32, 1 = generated from Graph JSON
#define CAL_ATTR_PIM_HASH				"PIM:hash"				// string, the base content hash a sync wrote
#define CAL_ATTR_PIM_READONLY			"PIM:readonly"			// int32, 1 for recurring series and exceptions
#define CAL_ATTR_PIM_ERROR				"PIM:error"				// string, at most 200 bytes
#define CAL_ATTR_PIM_CONFLICT_OF			"PIM:conflict_of"		// string, on a .conflict file
#define CAL_ATTR_PIM_COLLECTION_HREF		"PIM:collection_href"	// string, on a calendar directory
#define CAL_ATTR_PIM_LAST_SYNC			"PIM:last_sync"			// int64, on a calendar directory

// The subscription mirrors (standalone-calendar.md 5.1, 5.5). Not CAL:*
// names of CalEventAttributes::Names(): a rewrite keeps them.
#define CAL_ATTR_READONLY				"CAL:readonly"			// int32 1, on a mirrored file and on its calendar directory: the apps never write either
#define CAL_ATTR_SUBSCRIPTION			"CAL:subscription"		// string, the subscription id, on a calendar directory
#define CAL_ATTR_SUB_ERROR				"CAL:sub_error"			// string, the last refresh failure, on a calendar directory
#define CAL_ATTR_SUB_BUSY				"CAL:sub_busy"			// int32 1 while a refresh runs, on a calendar directory
#define CAL_ATTR_SUB_ATTEMPT			"CAL:sub_attempt"		// int64, epoch seconds of the last refresh attempt, on a calendar directory
#define CAL_ATTR_SUB_ETAG				"CAL:sub_etag"			// string, the ETag of the last 200 answer, on a calendar directory
#define CAL_ATTR_SUB_MODIFIED			"CAL:sub_modified"		// string, the Last-Modified of the last 200 answer, on a calendar directory
#define CAL_ATTR_SUB_FAILURES			"CAL:sub_failures"		// int32, consecutive failed refreshes, on a calendar directory


#define CAL_EVENT_TYPE		"text/calendar"

static const size_t kCalMaxFileBytes = 3 * 1024 * 1024;		// an item's content (section 3.9)
static const size_t kCalMaxNameBytes = 200;					// file names (section 3.4)
static const int32 kCalMaxCarriedAttributes = 1000;			// of a replaced node
static const size_t kCalMaxCarriedBytes = 4 * 1024 * 1024;	// of a replaced node


// The sync attributes of one file. Absent attributes read as the defaults.
struct CalPimSyncAttributes {
	BString		account;
	BString		href;
	BString		etag;
	bool		hasModified = false;
	int64		modified = 0;
	bool		dirty = false;
	bool		synthesised = false;
	BString		hash;
	bool		readonly = false;
	BString		error;
	BString		conflictOf;

	// Adds the present ones as message fields named and typed as the
	// attributes (empty strings and false flags are left out; the error is
	// cut to 200 bytes at a UTF-8 boundary).
			status_t	AddTo(BMessage* attributes) const;
	// Reads them from a node; B_OK also when none is present. An attribute
	// of another type is B_BAD_TYPE, an overlong one B_BAD_DATA.
	static	status_t	Read(BNode& node, CalPimSyncAttributes* attributes);
};


// What an event editor loaded (calendar-app.md 4.3): ReadEventVersion
// fills it, and SaveEventEdit compares it again at save time.
struct CalPimEventVersion {
	BString		href;				// PIM:href ("" if not uploaded, or local)
	BString		hash;				// PIM:hash ("" likewise)
	node_ref	node;
};


// Which mapped attributes of a replaced node are stale (see WriteFile).
enum {
	CAL_PIM_MAPPING_NONE = 0,
	CAL_PIM_MAPPING_EVENT
};

struct CalPimFileWrite {
	BString		directory;			// absolute path of an existing directory
	BString		name;				// the leaf to create or replace
	bool		replace = false;	// false: B_FILE_EXISTS when name exists
	BString		mimeType;			// written as BEOS:TYPE
	BString		content;			// iCalendar text; at most kCalMaxFileBytes
	BMessage	attributes;			// one field per attribute: B_STRING_TYPE, B_INT32_TYPE, B_INT64_TYPE or B_BOOL_TYPE
	int32		mapping = CAL_PIM_MAPPING_NONE;
	BString		tag;				// the account id: part of the temporary name ([A-Za-z0-9._-], at most 64 bytes)
};

struct CalPimWritten {
	entry_ref	ref;
	node_ref	node;
};


// #pragma mark - CalPimStore


class CalPimStore {
public:
	// Names (section 3.4). Sanitise replaces "/", control characters and
	// invalid UTF-8 bytes with "_", trims spaces, turns a leading "." into
	// "_", falls back when nothing is left, and cuts to limit bytes at a
	// UTF-8 boundary.
	static	BString		SanitiseName(const char* text, const char* fallback,
							size_t limit = kCalMaxNameBytes);
	// "<yyyy-mm-dd> <subject>.ics", the UTC date of start, the subject
	// falling back to "Event".
	static	BString		EventFileName(int64 startUtc, const char* subject);
	// The first of "<stem><extension>", "<stem> (2)<extension>", ... that
	// names no entry of directory and is not in reserved; the stem is cut
	// so the whole name fits kCalMaxNameBytes. B_FILE_EXISTS after 9999.
	static	status_t	UniqueName(const char* directory, const char* stem,
							const char* extension,
							const std::set<BString>* reserved, BString* name);
	// PIM:collection_href id and PIM:last_sync on a calendar directory.
	static	status_t	SetCollectionAttributes(const char* directory,
							const char* id, int64 lastSync);

	// The atomic write described above. B_BAD_VALUE for a bad request
	// (empty or unsafe name, no MIME type, an unsupported field type, a bad
	// tag), B_BUFFER_OVERFLOW for content or carried attributes over the
	// limits, B_FILE_EXISTS, B_NOT_ALLOWED to replace something that is not
	// a regular file, or the file system's error.
	static	status_t	WriteFile(const CalPimFileWrite& request,
							CalPimWritten* written);
	// An event: content CalICalendar::Write(calendar), type text/calendar,
	// the CAL:* attributes of CalEventAttributes::Derive (calendarName as
	// CAL:calendar, UTC for floating times) and sync's attributes as given
	// (PIM:hash only when sync.hash is set). A Derive or Write failure is
	// returned with *error and nothing is written.
	static	status_t	WriteEvent(const char* directory, const char* name,
							bool replace, const CalICalComponent& calendar,
							const char* calendarName,
							const CalPimSyncAttributes& sync,
							CalPimWritten* written, BString* error);
	// Deletes the temporaries of tag in directory; returns how many.
	static	int32		RemoveStaleTemporaries(const char* directory,
							const char* tag);

	// Editing and creating an event in an application (calendar-app.md
	// 4.3). The PIM:href, PIM:hash and node of the file at ref.
	static	status_t	ReadEventVersion(const entry_ref& ref,
							CalPimEventVersion* version);
	// A user's edit of the event at ref, written in place of it by
	// WriteFile under the same name (the node changes): content
	// CalICalendar::Write(calendar), type text/calendar, the CAL:* attributes
	// of CalEventAttributes::Derive (calendarName as CAL:calendar) with the
	// file's old CAL:last_modified written back. A Write or Derive refusal
	// is returned with *error, B_BUFFER_OVERFLOW over kCalMaxFileBytes,
	// B_NOT_ALLOWED for PIM:readonly (a series), B_MISMATCHED_VALUES when
	// the file's PIM:href, PIM:hash or node is no longer expected (a pull
	// replaced it): nothing is written then. A file with a PIM:account or a
	// PIM:href keeps its sync attributes as they were (the base PIM:hash
	// too) except that PIM:error goes and PIM:dirty is set. A file with
	// neither (a local
	// calendar) gets no PIM:* attribute. Every other attribute is kept.
	static	status_t	SaveEventEdit(const entry_ref& ref,
							const CalPimEventVersion& expected,
							const CalICalComponent& calendar,
							const char* calendarName, CalPimWritten* written,
							BString* error);
	// A new event in directory, named EventFileName of its start and
	// summary (unique with the " (2)" rule; a name taken meanwhile is
	// retried with the next one, at most 10 times), type text/calendar, the
	// derived CAL:* attributes and, when accountId is not empty,
	// PIM:account and PIM:dirty = 1; never PIM:href, PIM:etag or PIM:hash,
	// and without accountId no PIM:* attribute. B_BAD_VALUE for a directory
	// that does not exist, a bad accountId or an event Derive refuses (its
	// text in *error); a Write refusal is returned with *error.
	static	status_t	CreateLocalEvent(const char* directory,
							const char* accountId,
							const CalICalComponent& calendar,
							const char* calendarName, CalPimWritten* written,
							BString* error);

	// Attribute changes on one file.
	static	status_t	ReadSyncAttributes(const entry_ref& ref,
							CalPimSyncAttributes* attributes);
	static	status_t	SetDirty(const entry_ref& ref, bool dirty);		// 1, or removed
	static	status_t	SetError(const entry_ref& ref, const char* error);	// cut to 200 bytes; NULL or "" removes it

	// The read-only marker CAL_ATTR_READONLY. B_NOT_ALLOWED when node
	// carries it (as int32 1, or with another type or size: a marker is
	// never taken as absent), B_OK when it is absent or int32 0, else the
	// error of node or of reading it. The ref form checks the file at ref
	// and its directory (ref need not exist), B_NOT_ALLOWED when either is
	// marked.
	static	status_t	CheckWritable(BNode& node);
	static	status_t	CheckWritable(const entry_ref& ref);

	// Trash (section 3.10). The B_TRASH_DIRECTORY of every mounted volume
	// that has one (nothing is created).
	static	status_t	TrashDirectories(std::vector<BPath>* directories);
	// Moves a file into trashDirectory (NULL: the Trash of its volume),
	// under a unique name, and records _trk/original_path for Tracker's
	// Put Back. The file keeps its attributes.
	static	status_t	MoveToTrash(const entry_ref& ref,
							const char* trashDirectory, entry_ref* result);

	// Crash injection for WriteFile (tests only). With a fault set, the
	// next WriteFile stops at that point the way a crash would leave the
	// directory (the temporary not removed) and returns B_INTERRUPTED; the
	// fault is then cleared. Process-wide.
	enum {
		FAULT_NONE = 0,
		FAULT_AFTER_CREATE,			// temporary created, empty
		FAULT_PARTIAL_CONTENT,		// half of the content written
		FAULT_AFTER_CONTENT,		// content written, no attributes
		FAULT_AFTER_ATTRIBUTES,		// attributes written, not synced
		FAULT_BEFORE_RENAME,		// synced and closed, not renamed
		FAULT_AFTER_RENAME,			// renamed, directory not synced
		FAULT_COUNT
	};
	static	void		SetWriteFaultForTesting(int32 fault);
};


#endif	// HAIKU_CALENDAR_PIM_FILES_H
