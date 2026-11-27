/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalEventReader on scratch files written with CalPimStore::WriteEvent
// (timed, all-day, recurring member, cancelled, no CAL:start, wrong type),
// the CalEvent predicates of section 3.4 and CalKey (section 7 of
// docs/design/calendar-app.md, area calendar_store).


#include <stdio.h>
#include <string.h>

#include <File.h>
#include <Node.h>
#include <NodeInfo.h>

#include <HaikuCalendar/PimFiles.h>

#include "../../support/ScratchUtil.h"
#include "UnitTest.h"

#include "support/StoreTestSupport.h"
#include "../../../src/calendar/model/CalEvent.h"
#include "../../../src/calendar/model/CalEventReader.h"


namespace {


const int64 kNoon = 1794312000;		// 2026-11-10T12:00:00Z
const int64 kMidnight = 1794268800;	// 2026-11-10T00:00:00Z


CalPimSyncAttributes
synced(const char* href, bool readonly = false)
{
	CalPimSyncAttributes sync;
	sync.account = "em-00000000cafe";
	sync.href = href;
	sync.etag = "ck-1";
	sync.synthesised = true;
	sync.readonly = readonly;
	return sync;
}


status_t
read_path(const std::string& path, CalEvent* event)
{
	entry_ref ref;
	if (!ref_of(path, &ref))
		return B_ENTRY_NOT_FOUND;
	return CalEventReader::Read(ref, event);
}


}	// namespace


TEST(CalEventReaderReadsTimedEvent)
{
	std::string dir = reset_scratch("calendar_store-reader-timed");
	std::string path = write_event(dir, "lunch.ics",
		event_ics("uid-timed", kNoon, kNoon + kHour, "Lunch", false,
			"LOCATION:Cafe\r\nX-EM-TZID:Pacific Standard Time\r\n"),
		synced("AAMk-1="));
	CHECK(!path.empty());
	CHECK_STATUS(CalPimStore::SetError(ref_in(dir, "lunch.ics"),
		"push failed"), B_OK);

	CalEvent event;
	event.sourceKey = "kept";
	CHECK_STATUS(read_path(path, &event), B_OK);
	CHECK_STR_EQ(event.uid.String(), "uid-timed");
	CHECK_STR_EQ(event.summary.String(), "Lunch");
	CHECK_STR_EQ(event.location.String(), "Cafe");
	CHECK_STR_EQ(event.tz.String(), "Pacific Standard Time");
	CHECK_STR_EQ(event.etag.String(), "ck-1");
	CHECK_STR_EQ(event.error.String(), "push failed");
	CHECK_STR_EQ(event.status.String(), "");
	CHECK_STR_EQ(event.sourceKey.String(), "kept");
	CHECK_EQ(event.start, kNoon);
	CHECK_EQ(event.end, kNoon + kHour);
	CHECK(!event.allDay);
	CHECK(!event.hasRrule);
	CHECK(!event.hasRecurrenceId);
	CHECK(!event.readonly);
	CHECK(!event.dirty);
	CHECK(event.synced);
	node_ref node;
	CHECK(node_of(path, &node));
	CHECK(event.node == node);
	CHECK(event.ref == ref_in(dir, "lunch.ics"));
	CHECK(!event.IsViewOnly());
	CHECK(!event.IsSeriesMaster());

	CHECK_STATUS(CalPimStore::SetDirty(event.ref, true), B_OK);
	CHECK_STATUS(read_path(path, &event), B_OK);
	CHECK(event.dirty);
	remove_scratch("calendar_store-reader-timed");
}


TEST(CalEventReaderReadsAllDayAndLocalEvent)
{
	std::string dir = reset_scratch("calendar_store-reader-allday");
	std::string path = write_event(dir, "holiday.ics",
		event_ics("uid-allday", kMidnight, kMidnight + 2 * kDay, "Holiday",
			true), CalPimSyncAttributes());
	CHECK(!path.empty());
	CalEvent event;
	CHECK_STATUS(read_path(path, &event), B_OK);
	CHECK(event.allDay);
	// The UTC midnights of the first day and of the day after the last.
	CHECK_EQ(event.start, kMidnight);
	CHECK_EQ(event.end, kMidnight + 2 * kDay);
	CHECK(!event.synced);
	CHECK(!event.readonly);
	remove_scratch("calendar_store-reader-allday");
}


TEST(CalEventReaderReadsSeriesFiles)
{
	std::string dir = reset_scratch("calendar_store-reader-series");
	// An occurrence as the daemon writes it: RECURRENCE-ID, no RRULE,
	// PIM:readonly.
	std::string occurrence = write_event(dir, "occurrence.ics",
		event_ics("uid-series", kNoon, kNoon + kHour, "Standup", false,
			"RECURRENCE-ID:20261110T120000Z\r\n"),
		synced("AAMk-occ=", true));
	// Its master: RRULE, PIM:readonly.
	std::string master = write_event(dir, "master.ics",
		event_ics("uid-series", kNoon - 7 * kDay, kNoon - 7 * kDay + kHour,
			"Standup", false, "RRULE:FREQ=WEEKLY\r\n"),
		synced("AAMk-master=", true));
	CHECK(!occurrence.empty());
	CHECK(!master.empty());

	CalEvent event;
	CHECK_STATUS(read_path(occurrence, &event), B_OK);
	CHECK(event.hasRecurrenceId);
	CHECK_EQ(event.recurrenceId, kNoon);
	CHECK(!event.hasRrule);
	CHECK(event.readonly);
	CHECK(event.IsRepeatMember());
	CHECK(!event.IsSeriesMaster());
	CHECK(event.IsViewOnly());
	CHECK(event.Key() == CalKey("uid-series", kNoon));

	CHECK_STATUS(read_path(master, &event), B_OK);
	CHECK(event.hasRrule);
	CHECK(!event.hasRecurrenceId);
	CHECK_EQ(event.recurrenceId, (int64)0);
	CHECK(event.IsSeriesMaster());
	CHECK(event.IsViewOnly());
	CHECK(event.Key() == CalKey("uid-series"));
	remove_scratch("calendar_store-reader-series");
}


TEST(CalEventReaderReadsCancelledEvent)
{
	std::string dir = reset_scratch("calendar_store-reader-cancelled");
	std::string path = write_event(dir, "cancelled.ics",
		event_ics("uid-cancelled", kNoon, kNoon + kHour, "Gone", false,
			"STATUS:cancelled\r\n"), synced("AAMk-c="));
	CHECK(!path.empty());
	CalEvent event;
	CHECK_STATUS(read_path(path, &event), B_OK);
	CHECK_STR_EQ(event.status.String(), "CANCELLED");
	CHECK(event.IsCancelled());
	CHECK(!event.IsViewOnly());
	remove_scratch("calendar_store-reader-cancelled");
}


TEST(CalEventReaderSkipsFilesWithoutTimesOrType)
{
	std::string dir = reset_scratch("calendar_store-reader-skip");

	// text/calendar, no CAL:* at all (a file another program wrote).
	std::string bare = dir + "/bare.ics";
	CHECK(write_file(bare, "BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n"));
	{
		BNode node(bare.c_str());
		BNodeInfo info(&node);
		CHECK_STATUS(info.SetType(CAL_EVENT_TYPE), B_OK);
	}
	CalEvent event;
	event.summary = "untouched";
	CHECK_STATUS(read_path(bare, &event), B_NAME_NOT_FOUND);
	CHECK_STR_EQ(event.summary.String(), "untouched");

	// CAL:start without CAL:end is no time range either.
	{
		BNode node(bare.c_str());
		int64 start = kNoon;
		CHECK_EQ(node.WriteAttr("CAL:start", B_INT64_TYPE, 0, &start,
			sizeof(start)), (ssize_t)sizeof(start));
	}
	CHECK_STATUS(read_path(bare, &event), B_NAME_NOT_FOUND);

	// A whole event whose type is not text/calendar, then none at all.
	std::string typed = write_event(dir, "typed.ics",
		event_ics("uid-typed", kNoon, kNoon + kHour, "Typed"),
		CalPimSyncAttributes());
	CHECK(!typed.empty());
	CHECK_STATUS(read_path(typed, &event), B_OK);
	{
		BNode node(typed.c_str());
		BNodeInfo info(&node);
		CHECK_STATUS(info.SetType("text/plain"), B_OK);
	}
	CHECK_STATUS(read_path(typed, &event), B_BAD_TYPE);
	{
		BNode node(typed.c_str());
		CHECK_STATUS(node.RemoveAttr("BEOS:TYPE"), B_OK);
	}
	CHECK_STATUS(read_path(typed, &event), B_BAD_TYPE);

	// A CAL:* attribute of the wrong type is the kit reader's B_BAD_TYPE.
	std::string wrong = write_event(dir, "wrong.ics",
		event_ics("uid-wrong", kNoon, kNoon + kHour, "Wrong"),
		CalPimSyncAttributes());
	CHECK(!wrong.empty());
	{
		BNode node(wrong.c_str());
		int32 notString = 7;
		CHECK_EQ(node.WriteAttr("CAL:summary", B_INT32_TYPE, 0, &notString,
			sizeof(notString)), (ssize_t)sizeof(notString));
	}
	CHECK_STATUS(read_path(wrong, &event), B_BAD_TYPE);

	entry_ref missing = ref_in(dir, "missing.ics");
	CHECK_STATUS(CalEventReader::Read(missing, &event), B_ENTRY_NOT_FOUND);
	CHECK_STATUS(CalEventReader::Read(missing, NULL), B_BAD_VALUE);
	remove_scratch("calendar_store-reader-skip");
}


TEST(CalEventPredicatesFollowTheSeriesRule)
{
	// A daemon-materialised master: readonly, RRULE, no recurrence id.
	CalEvent master = fake_event("s", 0, kHour);
	master.readonly = true;
	master.hasRrule = true;
	CHECK(master.IsSeriesMaster());
	CHECK(master.IsViewOnly());
	CHECK(!master.IsRepeatMember());

	// A master whose pattern the mapper does not support: readonly, no
	// RRULE, no recurrence id. Still a master.
	CalEvent unsupported = fake_event("u", 0, kHour);
	unsupported.readonly = true;
	CHECK(unsupported.IsSeriesMaster());

	// An occurrence and an exception: readonly with a recurrence id.
	CalEvent occurrence = fake_event("s", kDay, kDay + kHour);
	occurrence.readonly = true;
	occurrence.hasRecurrenceId = true;
	occurrence.recurrenceId = kDay;
	CHECK(!occurrence.IsSeriesMaster());
	CHECK(occurrence.IsRepeatMember());
	CHECK(occurrence.IsViewOnly());
	CalEvent exception = occurrence;
	exception.start += kHour;
	exception.end += kHour;
	CHECK(!exception.IsSeriesMaster());
	CHECK(exception.Key() == occurrence.Key());

	// A CalDAV-style series in one file: RRULE, not readonly. Drawn once,
	// editable rules aside, not a master.
	CalEvent caldav = fake_event("c", 0, kHour);
	caldav.hasRrule = true;
	CHECK(!caldav.IsSeriesMaster());
	CHECK(!caldav.IsViewOnly());
	CHECK(!caldav.IsRepeatMember());

	CalEvent single = fake_event("one", 0, kHour);
	CHECK(!single.IsSeriesMaster());
	CHECK(!single.IsViewOnly());
	CHECK(!single.IsRepeatMember());
	CHECK(!single.IsCancelled());
	single.status = "CANCELLED";
	CHECK(single.IsCancelled());
}


TEST(CalKeyComparesUidAndRecurrenceId)
{
	CHECK(CalKey("a") == CalKey("a"));
	CHECK(CalKey("a") != CalKey("b"));
	CHECK(CalKey("a") != CalKey("a", 0));
	CHECK(CalKey("a", 5) == CalKey("a", 5));
	CHECK(CalKey("a", 5) != CalKey("a", 6));
	CHECK(CalKey("a") < CalKey("a", 0));
	CHECK(!(CalKey("a", 0) < CalKey("a")));
	CHECK(CalKey("a", 5) < CalKey("a", 6));
	CHECK(CalKey("a", 9) < CalKey("b"));
	CHECK(!(CalKey("a") < CalKey("a")));
	// The recurrence id of a key without one does not count.
	CalKey odd("a");
	odd.recurrenceId = 42;
	CHECK(odd == CalKey("a"));

	CalEvent a = fake_event("x", 10, 20, "B");
	CalEvent b = fake_event("y", 10, 20, "A");
	CalEvent c = fake_event("z", 10, 15, "Z");
	CalEvent d = fake_event("w", 5, 30, "Z");
	CHECK(CalEvent::Before(d, c));
	CHECK(CalEvent::Before(c, b));
	CHECK(CalEvent::Before(b, a));
	CalEvent e = fake_event("v", 10, 20, "B");
	CHECK(CalEvent::Before(e, a));
	CHECK(!CalEvent::Before(a, a));
}


// The hand-made mirror (tests/support/holidays): a file with CAL:readonly
// is sourceReadOnly and view-only but not a series master (it is drawn);
// the user's own file in the same directory is not marked
// (standalone-calendar.md 5.5: the reader reads the file's marker).
TEST(CalEventReaderReadsTheMirrorMarker)
{
	std::string root = reset_scratch("calendar_store-reader-mirror");
	std::string dir = copy_holidays(root);
	CHECK(!dir.empty());

	CalEvent market;
	CHECK_STATUS(read_path(dir + "/" + kHolidaysMarket, &market), B_OK);
	CHECK_STR_EQ(market.uid.String(), "holiday-market-2026@example.com");
	CHECK_STR_EQ(market.summary.String(), "Market Day");
	CHECK_EQ(market.start, kNoon);
	CHECK(market.sourceReadOnly);
	CHECK(!market.readonly);
	CHECK(market.IsViewOnly());
	CHECK(!market.IsSeriesMaster());

	CalEvent christmas;
	CHECK_STATUS(read_path(dir + "/" + kHolidaysChristmas, &christmas),
		B_OK);
	CHECK(christmas.allDay);
	CHECK(christmas.sourceReadOnly);
	CHECK(!christmas.IsSeriesMaster());

	CalEvent note;
	CHECK_STATUS(read_path(dir + "/" + kHolidaysNote, &note), B_OK);
	CHECK(!note.sourceReadOnly);
	CHECK(!note.IsViewOnly());

	// The default is unmarked; the flag alone makes an event view-only.
	CalEvent plain = fake_event("p", 10, 20);
	CHECK(!plain.sourceReadOnly);
	CHECK(!plain.IsViewOnly());
	plain.sourceReadOnly = true;
	CHECK(plain.IsViewOnly());
	CHECK(!plain.IsSeriesMaster());
	remove_scratch("calendar_store-reader-mirror");
}
