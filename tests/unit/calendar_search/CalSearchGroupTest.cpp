/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSearch::Group: grouping by CAL:uid, the occurrence a row shows, the
// ordering and the 500-row cut (section 3.6 of docs/design/calendar-app.md,
// area calendar_search). The events are values, as the store's reader would
// hand them over.


#include <stdio.h>

#include <algorithm>
#include <vector>

#include "UnitTest.h"

#include "../../../src/calendar/model/CalSearch.h"
#include "../../../src/calendar/model/CalTime.h"
#include "support/SearchTestSupport.h"


namespace {


const int64 kHour = 3600;
const int64 kDay = 86400;
// 2026-11-11 00:00:00 UTC and 12:00:00 UTC.
const int64 kMidnight = 1794355200;
const int64 kNow = 1794398400;


}	// namespace


TEST(CalSearchGroupEmpty)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	CalSearchResult result;
	result.totalRows = 99;
	result.truncated = true;
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)0);
	CHECK_EQ(result.totalRows, (int32)0);
	CHECK(!result.truncated);
}


TEST(CalSearchGroupSingleEvents)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	events.push_back(make_event("u1", "Dentist", kNow + kDay,
		kNow + kDay + kHour));
	events.push_back(make_event("u2", "Budget", kNow + 2 * kHour,
		kNow + 3 * kHour));
	CalSearchResult result;
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)2);
	CHECK_STR_EQ(result.rows[0].event.uid.String(), "u2");
	CHECK_EQ(result.rows[0].count, (int32)1);
	CHECK(!result.rows[0].repeats);
	CHECK_STR_EQ(result.rows[1].event.uid.String(), "u1");
	CHECK_EQ(result.totalRows, (int32)2);
	CHECK(!result.truncated);
}


TEST(CalSearchGroupSeriesShowsNearestUpcoming)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	// The master: readonly, no recurrence id; never a row.
	CalEvent master = make_event("weekly", "Standup", kNow - 21 * kDay,
		kNow - 21 * kDay + kHour);
	master.readonly = true;
	master.hasRrule = true;
	events.push_back(master);
	// Occurrences one week apart around now, in no particular order.
	const int64 offsets[] = { 14, -7, 7, -14, 0 };
	for (size_t i = 0; i < sizeof(offsets) / sizeof(offsets[0]); i++) {
		int64 start = kNow + offsets[i] * kDay + 2 * kHour;
		CalEvent occurrence = make_event("weekly", "Standup", start,
			start + kHour);
		occurrence.readonly = true;
		occurrence.hasRecurrenceId = true;
		occurrence.recurrenceId = start;
		events.push_back(occurrence);
	}
	CalSearchResult result;
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)1);
	CHECK_EQ(result.rows[0].event.start, kNow + 2 * kHour);
	CHECK_EQ(result.rows[0].count, (int32)5);
	CHECK(result.rows[0].repeats);
	CHECK(result.rows[0].event.hasRecurrenceId);
}


TEST(CalSearchGroupSeriesInThePastShowsLatest)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	for (int64 week = 1; week <= 3; week++) {
		int64 start = kNow - week * 7 * kDay;
		CalEvent occurrence = make_event("old", "Review", start,
			start + kHour);
		occurrence.readonly = true;
		occurrence.hasRecurrenceId = true;
		occurrence.recurrenceId = start;
		events.push_back(occurrence);
	}
	CalSearchResult result;
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)1);
	CHECK_EQ(result.rows[0].event.start, kNow - 7 * kDay);
	CHECK_EQ(result.rows[0].count, (int32)3);
	CHECK(result.rows[0].repeats);
}


TEST(CalSearchGroupOnlyAMasterGivesNoRow)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	CalEvent master = make_event("m", "Series", kNow + kDay,
		kNow + kDay + kHour);
	master.readonly = true;
	events.push_back(master);
	CalSearchResult result;
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)0);
	CHECK_EQ(result.totalRows, (int32)0);
}


// Events of a subscription's mirror (CalEvent::sourceReadOnly,
// standalone-calendar.md 5.5) are events: rows of their own, not masters.
TEST(CalSearchGroupIncludesMirroredEvents)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	CalEvent holiday = make_event("h", "Market Day", kNow + kDay,
		kNow + kDay + kHour);
	holiday.sourceReadOnly = true;
	events.push_back(holiday);
	events.push_back(make_event("u", "Budget", kNow + kHour,
		kNow + 2 * kHour));
	CalSearchResult result;
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)2);
	CHECK_STR_EQ(result.rows[1].event.uid.String(), "h");
	CHECK(result.rows[1].event.sourceReadOnly);
	CHECK(result.rows[1].event.IsViewOnly());
	CHECK_EQ(result.rows[1].count, (int32)1);
	CHECK_EQ(result.totalRows, (int32)2);
}


TEST(CalSearchGroupRepeatMarkers)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	// One file of a CalDAV-style whole series: an RRULE, not readonly.
	CalEvent whole = make_event("caldav", "Yoga", kNow + kDay,
		kNow + kDay + kHour);
	whole.hasRrule = true;
	events.push_back(whole);
	// A lone exception of a series whose other files are outside the
	// results.
	CalEvent exception = make_event("exc", "Moved", kNow + 2 * kDay,
		kNow + 2 * kDay + kHour);
	exception.readonly = true;
	exception.hasRecurrenceId = true;
	events.push_back(exception);
	// A plain single event.
	events.push_back(make_event("single", "Once", kNow + 3 * kDay,
		kNow + 3 * kDay + kHour));
	CalSearchResult result;
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)3);
	CHECK_STR_EQ(result.rows[0].event.uid.String(), "caldav");
	CHECK(result.rows[0].repeats);
	CHECK_EQ(result.rows[0].count, (int32)1);
	CHECK_STR_EQ(result.rows[1].event.uid.String(), "exc");
	CHECK(result.rows[1].repeats);
	CHECK_STR_EQ(result.rows[2].event.uid.String(), "single");
	CHECK(!result.rows[2].repeats);
}


TEST(CalSearchGroupEmptyUidsAreNotMerged)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	events.push_back(make_event("", "First", kNow + kHour,
		kNow + 2 * kHour));
	events.push_back(make_event("", "Second", kNow + 3 * kHour,
		kNow + 4 * kHour));
	CalSearchResult result;
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)2);
	CHECK_STR_EQ(result.rows[0].event.summary.String(), "First");
	CHECK_EQ(result.rows[0].count, (int32)1);
	CHECK(!result.rows[0].repeats);
	CHECK_STR_EQ(result.rows[1].event.summary.String(), "Second");
}


TEST(CalSearchGroupOrdering)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	events.push_back(make_event("past-old", "A", kNow - 10 * kDay,
		kNow - 10 * kDay + kHour));
	events.push_back(make_event("future-far", "B", kNow + 10 * kDay,
		kNow + 10 * kDay + kHour));
	events.push_back(make_event("past-recent", "C", kNow - kDay,
		kNow - kDay + kHour));
	// In progress: started before now, not ended. Counts as upcoming and
	// sorts by its start, so it comes first.
	events.push_back(make_event("running", "D", kNow - kHour,
		kNow + kHour));
	events.push_back(make_event("future-near", "E", kNow + kHour,
		kNow + 2 * kHour));
	// Ended exactly now: past.
	events.push_back(make_event("just-ended", "F", kNow - kHour, kNow));
	CalSearchResult result;
	CalSearch::Group(events, kNow, utc, &result);
	const char* expected[] = { "running", "future-near", "future-far",
		"just-ended", "past-recent", "past-old" };
	CHECK_EQ(result.rows.size(), sizeof(expected) / sizeof(expected[0]));
	for (size_t i = 0; i < result.rows.size(); i++)
		CHECK_STR_EQ(result.rows[i].event.uid.String(), expected[i]);
}


TEST(CalSearchGroupTiesAndInputOrder)
{
	// Same start: by summary, then uid. The result does not depend on the
	// input order.
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	events.push_back(make_event("u3", "Beta", kNow + kHour, kNow + 2 * kHour));
	events.push_back(make_event("u1", "Alpha", kNow + kHour,
		kNow + 2 * kHour));
	events.push_back(make_event("u2", "Alpha", kNow + kHour,
		kNow + 2 * kHour));
	events.push_back(make_event("u4", "Gamma", kNow - kDay,
		kNow - kDay + kHour));
	events.push_back(make_event("u5", "Delta", kNow - kDay,
		kNow - kDay + kHour));
	const char* expected[] = { "u1", "u2", "u3", "u5", "u4" };
	for (int32 pass = 0; pass < 2; pass++) {
		CalSearchResult result;
		CalSearch::Group(events, kNow, utc, &result);
		CHECK_EQ(result.rows.size(), (size_t)5);
		for (size_t i = 0; i < result.rows.size(); i++)
			CHECK_STR_EQ(result.rows[i].event.uid.String(), expected[i]);
		std::reverse(events.begin(), events.end());
	}
}


TEST(CalSearchGroupAllDayUsesLocalMidnights)
{
	// Eight hours west of UTC. The all-day event of 2026-11-11 is
	// CAL:start 2026-11-11 00:00 UTC, CAL:end 2026-11-12 00:00 UTC, and
	// stands for the local day, 2026-11-11 08:00 UTC to 2026-11-12
	// 08:00 UTC.
	CalFixedZone west(-8 * kHour);
	std::vector<CalEvent> events;
	CalEvent allDay = make_event("allday", "Holiday", kMidnight,
		kMidnight + kDay);
	allDay.allDay = true;
	events.push_back(allDay);
	// 22:00 local on 2026-11-10: before the all-day day.
	events.push_back(make_event("evening", "Evening", kMidnight + 6 * kHour,
		kMidnight + 7 * kHour));
	// 01:00 local on 2026-11-11: after its local midnight.
	events.push_back(make_event("night", "Night", kMidnight + 9 * kHour,
		kMidnight + 10 * kHour));

	// Now: 2026-11-12 02:00 UTC, 18:00 local on 2026-11-11. The all-day
	// day has not ended locally (it would have in UTC); the two timed
	// events have.
	int64 now = kMidnight + kDay + 2 * kHour;
	CalSearchResult result;
	CalSearch::Group(events, now, west, &result);
	CHECK_EQ(result.rows.size(), (size_t)3);
	CHECK_STR_EQ(result.rows[0].event.uid.String(), "allday");
	CHECK_STR_EQ(result.rows[1].event.uid.String(), "night");
	CHECK_STR_EQ(result.rows[2].event.uid.String(), "evening");
	// The row keeps the file's own values.
	CHECK_EQ(result.rows[0].event.start, kMidnight);
	CHECK(result.rows[0].event.allDay);

	// Two days earlier everything is upcoming, by local start: the
	// evening event, the all-day day, the night event.
	CalSearch::Group(events, kMidnight - kDay, west, &result);
	CHECK_EQ(result.rows.size(), (size_t)3);
	CHECK_STR_EQ(result.rows[0].event.uid.String(), "evening");
	CHECK_STR_EQ(result.rows[1].event.uid.String(), "allday");
	CHECK_STR_EQ(result.rows[2].event.uid.String(), "night");
}


TEST(CalSearchGroupCutsAt500Rows)
{
	CalFixedZone utc(0);
	std::vector<CalEvent> events;
	// 600 groups: 300 upcoming and 300 past, given in reverse.
	for (int32 i = 599; i >= 0; i--) {
		char uid[32];
		snprintf(uid, sizeof(uid), "u%03" B_PRId32, i);
		int64 start = i < 300 ? kNow + (i + 1) * kHour
			: kNow - (i - 299) * kDay;
		events.push_back(make_event(uid, "Many", start, start + 60));
	}
	// One group of two: still one row.
	events.push_back(make_event("u000", "Many", kNow + 1000 * kDay,
		kNow + 1000 * kDay + 60));
	CalSearchResult result;
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)kCalSearchMaxRows);
	CHECK_EQ(result.totalRows, (int32)600);
	CHECK(result.truncated);
	CHECK_STR_EQ(result.rows[0].event.uid.String(), "u000");
	CHECK_EQ(result.rows[0].count, (int32)2);
	CHECK_EQ(result.rows[0].event.start, kNow + kHour);
	CHECK_STR_EQ(result.rows[299].event.uid.String(), "u299");
	// The first past row is the most recent one.
	CHECK_STR_EQ(result.rows[300].event.uid.String(), "u300");
	CHECK_STR_EQ(result.rows[499].event.uid.String(), "u499");

	// Exactly 500 rows are not cut.
	events.resize(500);
	CalSearch::Group(events, kNow, utc, &result);
	CHECK_EQ(result.rows.size(), (size_t)500);
	CHECK_EQ(result.totalRows, (int32)500);
	CHECK(!result.truncated);
}
