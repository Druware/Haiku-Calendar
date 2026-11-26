/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The write of a committed drag (CalGridMoveWriter, package CA-7; sections
// 4.3 to 4.6 of docs/design/calendar-app.md) on scratch event files written
// as the daemon's pull writes them: the moved times reach the file through
// CalEventWriter (the sync identity and the base hash kept, PIM:dirty set,
// the name kept), the write is on the undo stack and the daemon is nudged
// once per interval; a timed event made all-day and back; a PIM:readonly
// series file is refused with nothing written, recorded or sent; a missing
// file is an error with nothing recorded; and kCalMsgMoveEvent reads back.


#include <string>

#include "../calendar_edit/EditSupport.h"
#include "UnitTest.h"

#include "../../../src/calendar/ViewInterface.h"
#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalEventWriter.h"
#include "../../../src/calendar/model/CalMove.h"
#include "../../../src/calendar/model/CalSyncNudge.h"
#include "../../../src/calendar/model/CalTime.h"
#include "../../../src/calendar/model/CalUndo.h"
#include "../../../src/calendar/ui/TimeGridView.h"


namespace {


const char* const kName = "2026-11-10 Lunch.ics";


bool
contains(const std::string& text, const char* part)
{
	return text.find(part) != std::string::npos;
}


class CountingSink : public CalNudgeSink {
public:
	CountingSink()
		:
		sent(0)
	{
	}

	virtual status_t Send(BMessage* /*message*/)
	{
		sent++;
		return B_OK;
	}

	int32	sent;
};


struct Rig {
	CalFixedZone		zone;
	CalFixedClock		clock;
	CalEventWriter		writer;
	CalUndoStack		undo;
	CountingSink		sink;
	CalSyncNudge		nudge;
	CalGridMoveWriter	mover;

	Rig()
		:
		zone(0),
		clock(kEdNoon),
		writer(zone, clock),
		undo(writer),
		nudge(clock, sink),
		mover(writer, undo, nudge, zone)
	{
	}
};


}	// namespace


TEST(MoveWriterMovesATimedEvent)
{
	std::string dir = reset_scratch("calendar-grid-move");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	std::string original = ed_content(path);
	std::string serverHash = ed_attr_text(path, CAL_ATTR_PIM_HASH);
	Rig rig;

	// A day and half an hour later.
	CalMoveTimes times(kEdNoon + 86400 + 1800, kEdNoon + 86400 + 1800 + 3600,
		false);
	CalWriteResult result;
	int64 delay = -2;
	BString error;
	CHECK_STATUS(rig.mover.Commit(ed_ref(path), times, &result, &delay,
		&error), B_OK);
	CHECK_EQ(delay, (int64)0);
	CHECK_EQ(rig.sink.sent, (int32)1);
	CHECK(error.IsEmpty());
	CHECK_EQ(result.kind, (int32)CAL_WRITE_EDIT);

	std::string content = ed_content(path);
	CHECK(contains(content, "DTSTART:20261111T123000Z"));
	CHECK(contains(content, "DTEND:20261111T133000Z"));
	CHECK(contains(content, "SUMMARY:Lunch"));
	CHECK(contains(content, "X-EM-TEST;X-P=1:keep me"));
	CHECK(!contains(content, "LAST-MODIFIED"));
	CHECK_EQ(ed_attr_number(path, "CAL:start"), times.start);
	CHECK_EQ(ed_attr_number(path, "CAL:end"), times.end);
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_HREF), std::string(kEdHref));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_ETAG), std::string(kEdEtag));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_ACCOUNT),
		std::string(kEdAccount));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_HASH), serverHash);
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);
	// The same file, by name: no second event file.
	CHECK_EQ(ed_entries(dir).size(), (size_t)1);
	CHECK_EQ(path_of(result.ref), path);

	// On the undo stack: undo puts the uploaded content back.
	CHECK(rig.undo.CanUndo());
	CalUndoOutcome outcome;
	CHECK_STATUS(rig.undo.Undo(&outcome), B_OK);
	CHECK_EQ(ed_content(path), original);
	CHECK_EQ(ed_attr_number(path, "CAL:start"), kEdNoon);
	remove_scratch("calendar-grid-move");
}


TEST(MoveWriterMakesAnEventAllDayAndBack)
{
	std::string dir = reset_scratch("calendar-grid-allday");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Lunch"));
	CHECK(!path.empty());
	Rig rig;

	// Dropped in the band: Thursday 12 November, all day.
	CalMoveTimes allDay(1794441600, 1794441600 + 86400, true);
	CHECK_STATUS(rig.mover.Commit(ed_ref(path), allDay), B_OK);
	std::string content = ed_content(path);
	CHECK(contains(content, "DTSTART;VALUE=DATE:20261112"));
	CHECK(contains(content, "DTEND;VALUE=DATE:20261113"));
	CHECK_EQ(ed_attr_number(path, "CAL:start"), allDay.start);
	CHECK_EQ(ed_attr_number(path, "CAL:end"), allDay.end);

	// Dropped in the grid again: one hour at 14:15 on Friday.
	CalMoveTimes timed(1794579300, 1794579300 + 3600, false);
	int64 delay = -2;
	CHECK_STATUS(rig.mover.Commit(ed_ref(path), timed, NULL, &delay),
		B_OK);
	content = ed_content(path);
	CHECK(contains(content, "DTSTART:20261113T141500Z"));
	CHECK(contains(content, "DTEND:20261113T151500Z"));
	CHECK(!contains(content, "VALUE=DATE"));
	// The second write inside the interval is folded into a later nudge.
	CHECK(delay > 0);
	CHECK_EQ(rig.sink.sent, (int32)1);
	CHECK(rig.nudge.Pending());
	CHECK_EQ(rig.undo.CountUndo(), (int32)2);
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_HREF), std::string(kEdHref));
	CHECK_EQ(ed_entries(dir).size(), (size_t)1);
	remove_scratch("calendar-grid-allday");
}


TEST(MoveWriterRefusesAViewOnlyEvent)
{
	std::string dir = reset_scratch("calendar-grid-readonly");
	std::string path = ed_store_synced(dir, kName, ed_event_text("Series"),
		true);
	CHECK(!path.empty());
	std::string original = ed_content(path);
	Rig rig;
	CalMoveTimes times(kEdNoon + 3600, kEdNoon + 7200, false);
	int64 delay = 0;
	CHECK_STATUS(rig.mover.Commit(ed_ref(path), times, NULL, &delay),
		B_NOT_ALLOWED);
	CHECK_EQ(delay, (int64)-1);
	CHECK_EQ(ed_content(path), original);
	CHECK(!ed_has_attr(path, CAL_ATTR_PIM_DIRTY));
	CHECK_EQ(ed_attr_number(path, "CAL:start"), kEdNoon);
	CHECK(!rig.undo.CanUndo());
	CHECK_EQ(rig.sink.sent, (int32)0);
	CHECK(!rig.nudge.Pending());
	remove_scratch("calendar-grid-readonly");
}


TEST(MoveWriterReportsAMissingFile)
{
	std::string dir = reset_scratch("calendar-grid-missing");
	Rig rig;
	entry_ref ref = ed_ref(dir + "/gone.ics");
	CalMoveTimes times(kEdNoon, kEdNoon + 3600, false);
	int64 delay = 0;
	status_t status = rig.mover.Commit(ref, times, NULL, &delay);
	CHECK(status != B_OK);
	CHECK_EQ(delay, (int64)-1);
	CHECK(!rig.undo.CanUndo());
	CHECK_EQ(rig.sink.sent, (int32)0);
	CHECK(ed_entries(dir).empty());
	remove_scratch("calendar-grid-missing");
}


TEST(MoveRequestReadsBack)
{
	BMessage message(kCalMsgMoveEvent);
	message.AddString(kCalFieldUid, "uid-1");
	message.AddInt64(kCalFieldRecurrenceId, 1794312000);
	message.AddInt64(kCalFieldStart, 100);
	message.AddInt64(kCalFieldEnd, 200);
	message.AddBool(kCalFieldAllDay, false);
	message.AddBool(kCalFieldCommit, true);
	CalKey key;
	CalMoveTimes times;
	bool commit = false;
	CHECK_STATUS(CalReadMoveRequest(message, &key, &times, &commit), B_OK);
	CHECK(key == CalKey("uid-1", 1794312000));
	CHECK(times == CalMoveTimes(100, 200, false));
	CHECK(commit);

	message.RemoveName(kCalFieldRecurrenceId);
	CHECK_STATUS(CalReadMoveRequest(message, &key, &times, &commit), B_OK);
	CHECK(key == CalKey("uid-1"));

	message.RemoveName(kCalFieldCommit);
	CHECK_STATUS(CalReadMoveRequest(message, &key, &times, &commit),
		B_BAD_VALUE);
	BMessage other(kCalMsgOpenEvent);
	other.AddString(kCalFieldUid, "uid-1");
	CHECK_STATUS(CalReadMoveRequest(other, &key, &times, &commit),
		B_BAD_VALUE);
}
