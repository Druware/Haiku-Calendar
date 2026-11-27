/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_EVENT_WRITER_H
#define CAL_EVENT_WRITER_H


// Load, Update, Create and Delete of event files over the kit helpers of
// CA-0k (section 4.3 of docs/design/calendar-app.md, package CA-4). Runs on
// the cal:io looper; one writer serves one thread at a time.
//
// Every write goes through CalPimStore: an edit is SaveEventEdit (which keeps
// the sync identity and the base PIM:hash, sets PIM:dirty and refuses with
// B_MISMATCHED_VALUES when a pull replaced the file since it was loaded and
// with B_NOT_ALLOWED for a PIM:readonly series file), a create is
// CreateLocalEvent with no account id, a delete is MoveToTrash (the file
// keeps its identity there). WriteEvent is never called. No
// write changes a file name, except that an event of a local calendar (no
// PIM:* identity) moved to another calendar gets a unique name there.
//
// A subscription's mirror is never written (standalone-calendar.md 5.5):
// every write below returns B_NOT_ALLOWED, with nothing written, for a file
// carrying CAL:readonly, for a file in a directory carrying it, and for a
// target directory (Create, a move, PutBack) carrying it
// (CalPimStore::CheckWritable).


#include <Entry.h>
#include <String.h>
#include <SupportDefs.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/ICalendar.h>
#include <HaikuCalendar/PimFiles.h>

#include "CalEventDraft.h"


class CalClock;
class CalZone;
struct CalSource;


// What the event window shows of a file (CalEventWriter::Load).
struct CalLoadedEvent {
	CalICalComponent	calendar;		// the parsed file
	CalEventDraft		draft;
	CalPimEventVersion	version;		// read before the content: the base
										// of the next Update
	CalPimSyncAttributes	sync;			// readonly, error, href (the sync
										// line of the window)
	BString				calendarName;	// CAL:calendar, else the directory
	bool				sourceReadOnly = false;	// the file or its directory
										// has CAL:readonly: view-only
	CalEventAttributes	stored;			// a mirror's own CAL:start, CAL:end,
										// CAL:allday (hasStart false
										// otherwise): the times when Derive
										// refuses its zone
};


enum CalWriteKind {
	CAL_WRITE_EDIT = 0,
	CAL_WRITE_CREATE,
	CAL_WRITE_DELETE
};


// What a write did; enough for CalUndoStack::Record.
struct CalWriteResult {
						CalWriteResult();

	int32				kind;
	entry_ref			ref;			// edit, create: the file now; delete:
										// the file in the Trash
	entry_ref			previousRef;	// edit: where the file was (another
										// calendar's directory after a move);
										// delete: where it was; create: ref
	CalPimEventVersion	version;		// edit, create: read after the write
	CalICalComponent	before;			// edit: the content replaced
	CalICalComponent	after;			// edit, create: the content written
	BString				calendarNameBefore;
	BString				calendarNameAfter;
	BString				error;			// a Write or Derive refusal
};


class CalEventWriter {
public:
								CalEventWriter(const CalZone& zone,
									const CalClock& clock);

	// Where Delete and Trash move files: NULL (the default) for the Trash
	// of the file's volume; tests give a scratch directory.
			void				SetTrashDirectory(const char* path);

	// Reads and parses the file at ref. B_BUFFER_OVERFLOW over
	// kCalMaxFileBytes; a Parse refusal as B_BAD_DATA with its text in
	// *error; the draft's refusal (see CalEventDraft::FromCalendar).
			status_t			Load(const entry_ref& ref,
									CalLoadedEvent* loaded,
									BString* error = NULL) const;

	// The draft written into the file at ref, which must still be
	// baseVersion. With calendar (not NULL) naming another calendar's
	// directory, the file moves there too; only an event with no PIM:*
	// identity (a local calendar's) may: B_NOT_ALLOWED otherwise.
	// B_BAD_VALUE for an invalid draft. Nothing is written on an error.
			status_t			Update(const entry_ref& ref,
									const CalEventDraft& draft,
									const CalPimEventVersion& baseVersion,
									CalWriteResult* result,
									const CalSource* calendar = NULL);

	// A new event in calendar's directory: a new UID, DTSTAMP now, the
	// draft's properties.
			status_t			Create(const CalSource& calendar,
									const CalEventDraft& draft,
									CalWriteResult* result);

	// The file moved to the Trash. B_NOT_ALLOWED for PIM:readonly.
			status_t			Delete(const entry_ref& ref,
									CalWriteResult* result);

	// The steps undo and redo replay (CalUndoStack). Save writes calendar
	// with SaveEventEdit, first moving the file to moveTo (an exact name,
	// B_FILE_EXISTS when taken) when that is not NULL and another place,
	// under the rule of Update; a failed write moves it back. *written and
	// *version are the file after the write.
			status_t			Save(const entry_ref& ref,
									const CalPimEventVersion& expected,
									const CalICalComponent& calendar,
									const char* calendarName,
									const entry_ref* moveTo,
									entry_ref* written,
									CalPimEventVersion* version,
									BString* error);
			status_t			Trash(const entry_ref& ref,
									entry_ref* trashed);
	// The file at trashed moved back to original's directory and name;
	// B_FILE_EXISTS when that name is taken.
			status_t			PutBack(const entry_ref& trashed,
									const entry_ref& original,
									entry_ref* restored);

private:
			status_t			_CalendarName(const entry_ref& ref,
									BString* name) const;

			const CalZone&		fZone;
			const CalClock&		fClock;
			BString				fTrashDirectory;
};


#endif	// CAL_EVENT_WRITER_H
