/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_UNDO_H
#define CAL_UNDO_H


// CalUndoStack: session-only undo and redo of delete, create, edit and
// move, depth 20 (section 4.5 of docs/design/calendar-app.md, package
// CA-4). Used on the cal:io looper with the writer that made the writes;
// not thread-safe.
//
// Every successful write of the writer is Recorded. An edit (a drag too)
// is undone by saving the content from before it again with
// CalEventWriter::Save, a checked, dirty-marking edit that keeps the
// identity (and moves the file back for a calendar change); redo saves the
// content after it. The version a replay expects is the one this stack's
// writer left the file in, so consecutive edits of one event replay in
// order, while a rewrite by another program in between is a mismatch. A
// create is undone by moving the new file to the Trash and redone by
// moving it back; a delete
// the other way round. An entry is dropped when its replay is refused with
// B_MISMATCHED_VALUES (the file was replaced since) or the file is gone
// (B_ENTRY_NOT_FOUND); after any other failure it stays where it was and
// can be tried again (B_FILE_EXISTS: the original name is taken).


#include <deque>
#include <map>

#include <Entry.h>
#include <String.h>

#include "CalEventWriter.h"


static const int32 kCalUndoDepth = 20;


struct CalUndoOutcome {
						CalUndoOutcome();

	int32				kind;			// CalWriteKind of the entry
	entry_ref			ref;			// where the event is now (in the
										// Trash when it was trashed)
	bool				dropped;		// the entry was dropped
};


class CalUndoStack {
public:
								CalUndoStack(CalEventWriter& writer,
									int32 depth = kCalUndoDepth);

	// After a successful Update, Create or Delete; clears the redo list
	// and forgets the oldest entry beyond the depth.
			void				Record(const CalWriteResult& result);

			bool				CanUndo() const;
			bool				CanRedo() const;
			int32				CountUndo() const;
			int32				CountRedo() const;

	// B_BAD_VALUE when there is nothing to undo (redo), else the replay's
	// status (see above).
			status_t			Undo(CalUndoOutcome* outcome);
			status_t			Redo(CalUndoOutcome* outcome);

			void				Clear();

private:
			struct Entry {
				int32			kind;
				// An edit: the file's place and content before (A) and
				// after (B).
				entry_ref		refA;
				entry_ref		refB;
				CalICalComponent	contentA;
				CalICalComponent	contentB;
				BString			calendarA;
				BString			calendarB;
				// A create or delete: the place outside and in the Trash.
				entry_ref		outside;
				entry_ref		trashed;
			};

			status_t			_Replay(Entry& entry, bool undo,
									CalUndoOutcome* outcome);
			status_t			_Step(std::deque<Entry>& from,
									std::deque<Entry>& to, bool undo,
									CalUndoOutcome* outcome);
			void				_Remember(const entry_ref& ref,
									const CalPimEventVersion& version);

			CalEventWriter&		fWriter;
			int32				fDepth;
			std::deque<Entry>	fUndo;
			std::deque<Entry>	fRedo;
			// The version this stack's writer left each file in, by place.
			std::map<BString, CalPimEventVersion> fKnown;
};


#endif	// CAL_UNDO_H
