/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalUndoStack (section 4.5 of docs/design/calendar-app.md, area
// calendar_edit): undo and redo of an edit (the revert is a checked edit
// that keeps the identity and leaves the dirty mark set), of consecutive
// edits, of a drag, of a create and of a
// delete; a calendar change of a local event; the entry dropped when a pull
// replaced the file (B_MISMATCHED_VALUES); an entry kept when the original
// name is taken; the depth of 20 and the redo list cleared by a new write.


#include <stdio.h>

#include <string>
#include <vector>

#include <Path.h>

#include "EditSupport.h"
#include "UnitTest.h"

#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalEventWriter.h"
#include "../../../src/calendar/model/CalMove.h"
#include "../../../src/calendar/model/CalTime.h"
#include "../../../src/calendar/model/CalUndo.h"


namespace {


const char* const kName = "2026-11-10 Lunch.ics";


bool
contains(const std::string& text, const char* part)
{
	return text.find(part) != std::string::npos;
}


struct Rig {
	CalFixedZone	zone;
	CalFixedClock	clock;
	CalEventWriter	writer;
	CalUndoStack	undo;

	Rig()
		:
		zone(0),
		clock(kEdNoon),
		writer(zone, clock),
		undo(writer)
	{
	}

	// Loads the file at path and saves it with title; Records the write.
	status_t Retitle(const std::string& path, const char* title)
	{
		CalLoadedEvent loaded;
		status_t status = writer.Load(ed_ref(path), &loaded);
		if (status != B_OK)
			return status;
		CalEventDraft draft = loaded.draft;
		draft.title = title;
		CalWriteResult result;
		status = writer.Update(ed_ref(path), draft, loaded.version, &result);
		if (status == B_OK)
			undo.Record(result);
		return status;
	}
};


}	// namespace


TEST(UndoRedoEdit)
{
	std::string dir = reset_scratch("calendar-edit-undo-edit");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	std::string original = ed_content(path);
	std::string serverHash = ed_attr_text(path, CAL_ATTR_PIM_HASH);
	Rig rig;
	CHECK(!rig.undo.CanUndo());
	CalUndoOutcome outcome;
	CHECK_STATUS(rig.undo.Undo(&outcome), B_BAD_VALUE);

	CHECK_STATUS(rig.Retitle(path, "Lunch at one"), B_OK);
	CHECK(rig.undo.CanUndo());
	CHECK(!rig.undo.CanRedo());
	std::string edited = ed_content(path);
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);

	// Undo: the uploaded content again, the identity and base hash kept;
	// still dirty (no content hash is computed to tell it is back).
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK_EQ(outcome.kind, (int32)CAL_WRITE_EDIT);
	CHECK(!outcome.dropped);
	CHECK_EQ(path_of(outcome.ref), path);
	CHECK_EQ(ed_content(path), original);
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_HREF), std::string(kEdHref));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_ETAG), std::string(kEdEtag));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_HASH), serverHash);
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);
	CHECK_EQ(ed_attr_number(path, "CAL:last_modified"), kEdLastModified);
	CHECK_EQ(ed_attr_text(path, "CAL:summary"), std::string("Lunch"));
	CHECK(!rig.undo.CanUndo());
	CHECK(rig.undo.CanRedo());

	// Redo: the edit again, dirty again.
	CHECK_STATUS(rig.undo.Redo(&outcome), B_OK);
	CHECK_EQ(ed_content(path), edited);
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_HREF), std::string(kEdHref));
	CHECK(rig.undo.CanUndo());
	CHECK(!rig.undo.CanRedo());
	CHECK_STATUS(rig.undo.Redo(&outcome), B_BAD_VALUE);
	CHECK_EQ(ed_entries(dir).size(), (size_t)1);
	remove_scratch("calendar-edit-undo-edit");
}


TEST(UndoConsecutiveEdits)
{
	std::string dir = reset_scratch("calendar-edit-undo-chain");
	std::string path = ed_store_synced(dir, kName, ed_event_text("One"));
	CHECK(!path.empty());
	Rig rig;
	CHECK_STATUS(rig.Retitle(path, "Two"), B_OK);
	CHECK_STATUS(rig.Retitle(path, "Three"), B_OK);
	CHECK_EQ(rig.undo.CountUndo(), (int32)2);

	CalUndoOutcome outcome;
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK(contains(ed_content(path), "SUMMARY:Two\r\n"));
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK(contains(ed_content(path), "SUMMARY:One\r\n"));
	CHECK_STATUS(rig.undo.Redo(&outcome), B_OK);
	CHECK_STATUS(rig.undo.Redo(&outcome), B_OK);
	CHECK(contains(ed_content(path), "SUMMARY:Three\r\n"));
	CHECK_EQ(rig.undo.CountUndo(), (int32)2);
	CHECK_EQ(rig.undo.CountRedo(), (int32)0);

	// A new write after an undo clears the redo list.
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK_EQ(rig.undo.CountRedo(), (int32)1);
	CHECK_STATUS(rig.Retitle(path, "Four"), B_OK);
	CHECK_EQ(rig.undo.CountRedo(), (int32)0);
	CHECK_EQ(rig.undo.CountUndo(), (int32)2);
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK(contains(ed_content(path), "SUMMARY:Two\r\n"));
	remove_scratch("calendar-edit-undo-chain");
}


TEST(UndoMove)
{
	std::string dir = reset_scratch("calendar-edit-undo-move");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	Rig rig;
	CalLoadedEvent loaded;
	CHECK_STATUS(rig.writer.Load(ed_ref(path), &loaded), B_OK);
	// A drag of the chip by 90 minutes.
	CalMoveTimes moved;
	CHECK_STATUS(CalMove::Drag(CalMoveTimes(kEdNoon, kEdNoon + 3600, false),
		CAL_MOVE_BODY, CalMovePoint(CalDate(2026, 11, 10), 12 * 60),
		CalMovePoint(CalDate(2026, 11, 10), 13 * 60 + 30),
		kCalMoveSnapMinutes, rig.zone, &moved), B_OK);
	CalEventDraft draft = loaded.draft;
	draft.SetTimes(moved.start, moved.end, moved.allDay, rig.zone);
	CalWriteResult result;
	CHECK_STATUS(rig.writer.Update(ed_ref(path), draft, loaded.version,
		&result), B_OK);
	rig.undo.Record(result);
	CHECK_EQ(ed_attr_number(path, "CAL:start"), kEdNoon + 5400);

	CalUndoOutcome outcome;
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK_EQ(ed_attr_number(path, "CAL:start"), kEdNoon);
	CHECK_EQ(ed_attr_number(path, "CAL:end"), kEdNoon + 3600);
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);
	CHECK_STATUS(rig.undo.Redo(&outcome), B_OK);
	CHECK_EQ(ed_attr_number(path, "CAL:start"), kEdNoon + 5400);
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);
	remove_scratch("calendar-edit-undo-move");
}


TEST(UndoCreateAndDelete)
{
	std::string root = reset_scratch("calendar-edit-undo-trash");
	std::string dir = root + "/calendar";
	std::string trash = root + "/Trash";
	CHECK(ed_make_dir(dir));
	CHECK(ed_make_dir(trash));
	Rig rig;
	rig.writer.SetTrashDirectory(trash.c_str());

	// Create: undo trashes the new file, redo puts it back.
	CalEventDraft draft;
	draft.title = "Lunch";
	draft.start = rig.zone.ToLocal(kEdNoon);
	draft.end = rig.zone.ToLocal(kEdNoon + 3600);
	CalWriteResult created;
	CHECK_STATUS(rig.writer.Create(ed_source(dir, "Calendar"), draft,
		&created), B_OK);
	rig.undo.Record(created);
	std::string path = path_of(created.ref);
	CalUndoOutcome outcome;
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK_EQ(outcome.kind, (int32)CAL_WRITE_CREATE);
	CHECK(!path_exists(path));
	CHECK_EQ(path_of(outcome.ref), trash + "/" + kName);
	CHECK_STATUS(rig.undo.Redo(&outcome), B_OK);
	CHECK(path_exists(path));
	CHECK_EQ(path_of(outcome.ref), path);
	CHECK_EQ(ed_entries(trash).size(), (size_t)0);
	remove_scratch("calendar-edit-undo-trash");
	root = reset_scratch("calendar-edit-undo-trash");
	CHECK(ed_make_dir(dir));
	CHECK(ed_make_dir(trash));

	// Delete: undo moves the file back under its name with its identity,
	// redo trashes it again.
	path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	ino_t node = ed_inode(path);
	CalWriteResult deleted;
	CHECK_STATUS(rig.writer.Delete(ed_ref(path), &deleted), B_OK);
	rig.undo.Record(deleted);
	CHECK(!path_exists(path));
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK_EQ(outcome.kind, (int32)CAL_WRITE_DELETE);
	CHECK(path_exists(path));
	CHECK_EQ(ed_inode(path), node);
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_HREF), std::string(kEdHref));
	CHECK_EQ(ed_entries(trash).size(), (size_t)0);
	CHECK_STATUS(rig.undo.Redo(&outcome), B_OK);
	CHECK(!path_exists(path));
	CHECK_EQ(ed_entries(trash).size(), (size_t)1);

	// The name taken meanwhile: B_FILE_EXISTS, the entry stays to retry.
	CHECK(write_file(path, "someone else's"));
	CHECK_STATUS(rig.undo.Undo(&outcome), B_FILE_EXISTS);
	CHECK(!outcome.dropped);
	CHECK(rig.undo.CanUndo());
	CHECK_EQ(ed_content(path), std::string("someone else's"));
	CHECK_EQ(ed_entries(trash).size(), (size_t)1);
	CHECK(remove(path.c_str()) == 0);
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK_EQ(ed_inode(path), node);
	remove_scratch("calendar-edit-undo-trash");
}


TEST(UndoDroppedWhenPullReplacedFile)
{
	std::string dir = reset_scratch("calendar-edit-undo-pulled");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	Rig rig;
	CHECK_STATUS(rig.Retitle(path, "Mine"), B_OK);
	CHECK(ed_simulate_pull(path, ed_event_text("Theirs")));
	ino_t node = ed_inode(path);
	std::string content = ed_content(path);

	CalUndoOutcome outcome;
	CHECK_STATUS(rig.undo.Undo(&outcome), B_MISMATCHED_VALUES);
	CHECK(outcome.dropped);
	CHECK(!rig.undo.CanUndo());
	CHECK(!rig.undo.CanRedo());
	CHECK_EQ(ed_inode(path), node);
	CHECK_EQ(ed_content(path), content);

	// A file that is gone drops its entry too.
	CHECK_STATUS(rig.Retitle(path, "Again"), B_OK);
	CHECK(remove(path.c_str()) == 0);
	CHECK(rig.undo.Undo(&outcome) != B_OK);
	CHECK(outcome.dropped);
	CHECK(!rig.undo.CanUndo());
	remove_scratch("calendar-edit-undo-pulled");
}


TEST(UndoCalendarChangeOfLocalEvent)
{
	std::string root = reset_scratch("calendar-edit-undo-relocate");
	std::string home = root + "/Home";
	std::string work = root + "/Work";
	CHECK(ed_make_dir(home));
	CHECK(ed_make_dir(work));
	Rig rig;
	CalSource workSource = ed_source(work, "Work");
	CalEventDraft draft;
	draft.title = "Lunch";
	draft.start = rig.zone.ToLocal(kEdNoon);
	draft.end = rig.zone.ToLocal(kEdNoon + 3600);
	CalWriteResult created;
	CHECK_STATUS(rig.writer.Create(ed_source(home, "Home"), draft, &created),
		B_OK);
	rig.undo.Record(created);
	CalLoadedEvent loaded;
	CHECK_STATUS(rig.writer.Load(created.ref, &loaded), B_OK);
	CalEventDraft edit = loaded.draft;
	edit.title = "Lunch at work";
	CalWriteResult moved;
	CHECK_STATUS(rig.writer.Update(created.ref, edit, loaded.version, &moved,
		&workSource), B_OK);
	rig.undo.Record(moved);
	std::string homePath = home + "/" + kName;
	std::string workPath = work + "/" + kName;
	CHECK(path_exists(workPath));

	CalUndoOutcome outcome;
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK_EQ(path_of(outcome.ref), homePath);
	CHECK(!path_exists(workPath));
	CHECK_EQ(ed_attr_text(homePath, "CAL:calendar"), std::string("Home"));
	CHECK_EQ(ed_attr_text(homePath, "CAL:summary"), std::string("Lunch"));
	CHECK_EQ(ed_count_pim(homePath), (int32)0);
	CHECK_STATUS(rig.undo.Redo(&outcome), B_OK);
	CHECK_EQ(path_of(outcome.ref), workPath);
	CHECK(!path_exists(homePath));
	CHECK_EQ(ed_attr_text(workPath, "CAL:calendar"), std::string("Work"));
	CHECK_EQ(ed_attr_text(workPath, "CAL:summary"),
		std::string("Lunch at work"));
	// Back twice: the move, then the create (into the volume's Trash is
	// not wanted here, so stop at the move).
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK(path_exists(homePath));
	CHECK_EQ(rig.undo.CountUndo(), (int32)1);
	remove_scratch("calendar-edit-undo-relocate");
}


TEST(UndoDepth)
{
	std::string dir = reset_scratch("calendar-edit-undo-depth");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Start"));
	CHECK(!path.empty());
	Rig rig;
	for (int i = 0; i < kCalUndoDepth + 5; i++) {
		BString title;
		title << "Edit " << i;
		CHECK_STATUS(rig.Retitle(path, title.String()), B_OK);
	}
	CHECK_EQ(rig.undo.CountUndo(), kCalUndoDepth);
	CalUndoOutcome outcome;
	for (int i = 0; i < kCalUndoDepth; i++)
		CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK(!rig.undo.CanUndo());
	// The oldest five are forgotten: the file reads the fifth edit.
	CHECK(contains(ed_content(path), "SUMMARY:Edit 4\r\n"));
	CHECK_EQ(rig.undo.CountRedo(), kCalUndoDepth);
	rig.undo.Clear();
	CHECK(!rig.undo.CanRedo());
	remove_scratch("calendar-edit-undo-depth");
}
