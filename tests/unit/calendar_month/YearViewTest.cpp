/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The year view (sections 2.4 and 6.4 of docs/design/calendar-app.md, area
// calendar_month): dots from the store's counts per day (timed, all-day
// over several days, nothing for another year or a series master, nothing
// once the calendar is hidden), the columns following the width, click and
// double click, the keyboard into the next year, the visible range, today
// following the clock.


#include <stdlib.h>

#include <set>
#include <string>
#include <vector>

#include <InterfaceDefs.h>

#include "UnitTest.h"

#include "MonthTestSupport.h"
#include "../../../src/calendar/ui/YearView.h"


namespace {


const int64 kNow = 1794312000;		// 2026-11-10T12:00:00Z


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


bool
contains(const BString& text, const char* part)
{
	return text.FindFirst(part) >= 0;
}


std::set<std::string>
dot_dates(const BString& description)
{
	std::set<std::string> dates;
	std::vector<std::string> rows = mo_rows(description, "dot ");
	for (size_t i = 0; i < rows.size(); i++) {
		std::vector<std::string> words = mo_words(rows[i]);
		if (words.size() > 1)
			dates.insert(words[1]);
	}
	return dates;
}


// The frame of the first row starting with prefix and naming date.
bool
day_frame(const BString& description, const char* prefix, const char* date,
	BRect* frame)
{
	std::vector<std::string> rows = mo_rows(description, prefix);
	for (size_t i = 0; i < rows.size(); i++) {
		std::vector<std::string> words = mo_words(rows[i]);
		if (words.size() < 6 || words[1] != date)
			continue;
		float x = atof(words[2].c_str());
		float y = atof(words[3].c_str());
		frame->Set(x, y, x + atof(words[4].c_str()) - 1,
			y + atof(words[5].c_str()) - 1);
		return true;
	}
	return false;
}


void
put_year(ViewRig& rig)
{
	rig.source->Put(rig.Event("a", mo_utc(2026, 1, 5, 10),
		mo_utc(2026, 1, 5, 11)));
	rig.source->Put(rig.Event("b", mo_utc(2026, 3, 3), mo_utc(2026, 3, 4),
		true));
	rig.source->Put(rig.Event("c", mo_utc(2026, 6, 10), mo_utc(2026, 6, 13),
		true));
	// Ends at the first midnight of 2026: a day of 2025 only.
	rig.source->Put(rig.Event("d", mo_utc(2025, 12, 31, 23),
		mo_utc(2026, 1, 1)));
	CalEvent master = rig.Event("e", mo_utc(2026, 4, 4, 9),
		mo_utc(2026, 4, 4, 10));
	master.readonly = true;
	master.hasRrule = true;
	rig.source->Put(master);
}


}	// namespace


TEST(YearDotsFromCounts)
{
	CalFixedZone utc(0);
	ViewRig rig("year_dots", new YearView("year"), &utc,
		FakeCalLocale::UsLike(), kNow, 1000, 800);
	rig.SetFontSize(12);	// the expected column counts hold at 12pt
	put_year(rig);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	BString description = rig.Describe();
	CHECK(contains(description, "year 2026 columns 4 rows 3 "));
	CHECK(contains(description, "cursor 2026-11-10 today 2026-11-10\n"));
	std::set<std::string> expected;
	expected.insert("2026-01-05");
	expected.insert("2026-03-03");
	expected.insert("2026-06-10");
	expected.insert("2026-06-11");
	expected.insert("2026-06-12");
	CHECK(dot_dates(description) == expected);
	CHECK(mo_rows(description, "event ").empty());

	// A hidden calendar has no dots; the store tells the view.
	std::set<BString> hidden;
	hidden.insert(rig.sourceKey);
	rig.store->SetHiddenSources(hidden);
	CHECK(wait_until([&]() {
		return mo_rows(rig.Describe(), "dot ").empty();
	}));
	rig.store->SetHiddenSources(std::set<BString>());
	CHECK(wait_until([&]() {
		return dot_dates(rig.Describe()) == expected;
	}));
}


TEST(YearColumnsFollowWidth)
{
	CalFixedZone utc(0);
	ViewRig rig("year_columns", new YearView("year"), &utc,
		FakeCalLocale::UsLike(), kNow, 1000, 800);
	rig.SetFontSize(12);	// the expected column counts hold at 12pt
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(contains(rig.Describe(), "year 2026 columns 4 rows 3 "));

	rig.Resize(300, 400);
	BString description = rig.Describe();
	CHECK(contains(description, "year 2026 columns 1 rows 12 "));
	std::vector<std::string> head = mo_words(
		mo_rows(description, "year ")[0]);
	CHECK(atoi(head[7].c_str()) > 400);

	// The months tile the width and do not overlap.
	std::vector<std::string> months = mo_rows(description, "month ");
	CHECK_EQ(months.size(), (size_t)12);
	float previousBottom = -1;
	for (size_t i = 0; i < months.size(); i++) {
		std::vector<std::string> words = mo_words(months[i]);
		float x = atof(words[2].c_str());
		float y = atof(words[3].c_str());
		float w = atof(words[4].c_str());
		float h = atof(words[5].c_str());
		CHECK(x >= 0 && x + w <= 300);
		CHECK(y > previousBottom);
		previousBottom = y + h - 1;
	}
}


TEST(YearClickAndDoubleClick)
{
	CalFixedZone utc(0);
	ViewRig rig("year_click", new YearView("year"), &utc,
		FakeCalLocale::UsLike(), kNow, 1000, 800);
	put_year(rig);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	BRect frame;
	CHECK(day_frame(rig.Describe(), "dot ", "2026-03-03", &frame));
	rig.Click(mo_centre(frame));
	std::vector<BMessage> shows = rig.window->Requests(kCalMsgShowDate);
	CHECK_EQ(shows.size(), (size_t)1);
	CHECK(mo_message_date(shows[0]) == CalDate(2026, 3, 3));
	CHECK_EQ(shows[0].GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_YEAR);
	BRect cursor;
	CHECK(day_frame(rig.Describe(), "cursor ", "2026-03-03", &cursor));
	CHECK(cursor == frame);

	rig.window->ClearRequests();
	rig.DoubleClick(mo_centre(frame));
	shows = rig.window->Requests(kCalMsgShowDate);
	CHECK_EQ(shows.size(), (size_t)2);
	CHECK_EQ(shows[1].GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_DAY);
	CHECK(mo_message_date(shows[1]) == CalDate(2026, 3, 3));

	// The gap between months is no day.
	rig.window->ClearRequests();
	rig.Click(BPoint(2, 2));
	CHECK(rig.window->Requests(kCalMsgShowDate).empty());
	// Nothing is ever selected or dragged here.
	CHECK(rig.window->Requests(kCalMsgSelection).empty());
	CHECK(rig.window->Requests(kCalMsgMoveEvent).empty());
}


TEST(YearKeyboardAndRange)
{
	CalFixedZone west(-8 * 3600);
	YearView* view = new YearView("year");
	ViewRig rig("year_keys", view, &west, FakeCalLocale::UsLike(), kNow,
		1000, 800);
	rig.SetCursor(CalDate(2026, 3, 3));

	int64 from = 0;
	int64 to = 0;
	CHECK(rig.window->Lock());
	view->GetVisibleRange(&from, &to);
	rig.window->Unlock();
	CHECK_EQ(from, mo_utc(2026, 1, 1, 8));
	CHECK_EQ(to, mo_utc(2027, 1, 1, 8));

	rig.Key(B_RIGHT_ARROW);
	rig.Key(B_DOWN_ARROW);
	std::vector<BMessage> shows = rig.window->Requests(kCalMsgShowDate);
	CHECK_EQ(shows.size(), (size_t)2);
	CHECK(mo_message_date(shows[0]) == CalDate(2026, 3, 4));
	CHECK(mo_message_date(shows[1]) == CalDate(2026, 3, 11));
	CHECK_EQ(shows[1].GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_YEAR);
	CHECK(contains(rig.Describe(), "cursor 2026-03-11 "));

	rig.SetCursor(CalDate(2026, 12, 31));
	rig.Key(B_RIGHT_ARROW);
	CHECK(contains(rig.Describe(), "year 2027 "));
	CHECK(contains(rig.Describe(), "cursor 2027-01-01 "));
	CHECK(rig.window->Lock());
	view->GetVisibleRange(&from, &to);
	rig.window->Unlock();
	CHECK_EQ(from, mo_utc(2027, 1, 1, 8));
	CHECK_EQ(to, mo_utc(2028, 1, 1, 8));
	rig.Key(B_UP_ARROW);
	CHECK(contains(rig.Describe(), "year 2026 "));
	CHECK(contains(rig.Describe(), "cursor 2026-12-25 "));
}


TEST(YearTodayFollowsClock)
{
	CalFixedZone utc(0);
	ViewRig rig("year_today", new YearView("year"), &utc,
		FakeCalLocale::UsLike(), kNow, 1000, 800);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(contains(rig.Describe(), " today 2026-11-10\n"));
	rig.clock.Set(mo_utc(2026, 12, 31, 23, 59) + 61);
	CHECK(contains(rig.Describe(), " today 2027-01-01\n"));
	CHECK(contains(rig.Describe(), "year 2026 "));
}
