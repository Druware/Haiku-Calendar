/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// A month-view drag carried to the file (area calendar_month): the view
// only posts kCalMsgMoveEvent (ViewInterface.h: views never write); this
// test does with the committed request what the main window does with it,
// CalEventWriter::Update on the file the key names, CalUndoStack::Record
// and CalSyncNudge::Wrote, and checks that the message carries everything
// that needs: the synced file moves by two days keeping its identity and
// is marked dirty, one nudge goes out, the store's live update brings the
// moved event back into the view, and undo restores the file.


#include <string>
#include <vector>

#include <Message.h>
#include <Node.h>

#include "../../../src/calendar/model/CalDaemon.h"

#include "UnitTest.h"

#include "MonthTestSupport.h"
#include "../calendar_edit/EditSupport.h"
#include "../../../src/calendar/model/CalEventWriter.h"
#include "../../../src/calendar/model/CalSyncNudge.h"
#include "../../../src/calendar/model/CalUndo.h"
#include "../../../src/calendar/ui/MonthView.h"


namespace {


class RecordingSink : public CalNudgeSink {
public:
	virtual status_t Send(BMessage* message)
	{
		messages.push_back(*message);
		return B_OK;
	}

	std::vector<BMessage>	messages;
};


template<typename Condition>
bool
wait_until(Condition condition, bigtime_t timeout = 5000000)
{
	bigtime_t deadline = system_time() + timeout;
	while (!condition()) {
		if (system_time() > deadline)
			return false;
		snooze(10000);
	}
	return true;
}


}	// namespace


TEST(MonthDragCommitWritesThroughWriterUndoAndNudge)
{
	CalFixedZone utc(0);
	ViewRig rig("drag_write", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kEdNoon);
	std::string path = ed_store_synced(rig.calendar, "2026-11-10 Lunch.ics",
		ed_event_text("Lunch"));
	CHECK(!path.empty());
	entry_ref ref = ed_ref(path);
	node_ref node;
	CHECK_STATUS(BNode(path.c_str()).GetNodeRef(&node), B_OK);
	rig.source->PutFile(ref, node, kEdNoon, kEdNoon + kMoHour);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	BRect frame;
	CHECK(mo_event_frame(rig.Describe(), "uid-ed-1", &frame));
	BPoint target;
	CHECK(mo_cell_centre(rig, CalDate(2026, 11, 12), &target));
	rig.MouseDown(mo_centre(frame));
	rig.MouseMoved(target);
	rig.MouseUp(target);
	std::vector<BMessage> moves = rig.window->Requests(kCalMsgMoveEvent);
	CHECK(!moves.empty());
	const BMessage commit = moves.back();
	CHECK(commit.GetBool(kCalFieldCommit, false));
	int64 start = commit.GetInt64(kCalFieldStart, 0);
	int64 end = commit.GetInt64(kCalFieldEnd, 0);
	bool allDay = commit.GetBool(kCalFieldAllDay, true);
	CHECK_EQ(start, kEdNoon + 2 * kMoDay);
	CHECK_EQ(end, kEdNoon + 2 * kMoDay + kMoHour);
	CHECK(!allDay);
	// The view wrote nothing.
	CHECK_EQ(ed_attr_number(path, "CAL:start"), kEdNoon);
	CHECK(!ed_has_attr(path, CAL_ATTR_PIM_DIRTY));

	// What the main window does with the request.
	CalEvent event;
	CHECK(rig.store->FindEvent(CalKey(mo_uid(commit).String()), &event));
	CalEventWriter writer(utc, rig.clock);
	CalUndoStack undo(writer);
	RecordingSink sink;
	CalSyncNudge nudge(rig.clock, sink);
	CalLoadedEvent loaded;
	CHECK_STATUS(writer.Load(event.ref, &loaded), B_OK);
	CalEventDraft draft = loaded.draft;
	draft.SetTimes(start, end, allDay, utc);
	CalWriteResult result;
	CHECK_STATUS(writer.Update(event.ref, draft, loaded.version, &result),
		B_OK);
	undo.Record(result);
	status_t sendStatus = B_ERROR;
	CHECK_EQ(nudge.Wrote(&sendStatus), (int64)0);
	CHECK_STATUS(sendStatus, B_OK);
	CHECK_EQ(sink.messages.size(), (size_t)1);
	CHECK_EQ(sink.messages[0].what, (uint32)kCalDaemonMsgCheckNow);
	CHECK_EQ(sink.messages[0].GetInt32("service", -1),
		(int32)kCalDaemonServiceCalendar);

	// The file moved by two days, kept its identity and name, is dirty.
	CHECK_EQ(ed_attr_number(path, "CAL:start"), kEdNoon + 2 * kMoDay);
	CHECK_EQ(ed_attr_number(path, "CAL:end"),
		kEdNoon + 2 * kMoDay + kMoHour);
	CHECK_STR_EQ(ed_attr_text(path, CAL_ATTR_PIM_HREF).c_str(), kEdHref);
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);
	CHECK(ed_content(path).find("DTSTART:20261112T120000Z")
		!= std::string::npos);
	CHECK_EQ(ed_entries(rig.calendar).size(), (size_t)1);

	// The rewrite is a new node under the same name; the live query
	// reports it and the view shows the event on the 12th.
	node_ref written;
	CHECK_STATUS(BNode(path.c_str()).GetNodeRef(&written), B_OK);
	rig.source->PutFile(ref, written, start, end);
	CHECK(rig.source->SendCreated(ref, written));
	CHECK(wait_until([&]() {
		return rig.Describe().FindFirst(
			"event uid-ed-1 2026-11-12T12:00 2026-11-12T13:00") >= 0;
	}));

	// Undo restores the content; its nudge is folded into the pending one.
	CalUndoOutcome outcome;
	CHECK_STATUS(undo.Undo(&outcome), B_OK);
	CHECK_EQ(ed_attr_number(path, "CAL:start"), kEdNoon);
	CHECK_STR_EQ(ed_attr_text(path, CAL_ATTR_PIM_HREF).c_str(), kEdHref);
	CHECK(nudge.Wrote() > 0);
	CHECK_EQ(sink.messages.size(), (size_t)1);
	CHECK_EQ(ed_entries(rig.calendar).size(), (size_t)1);
}
