/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// SearchResultsView hosted alone (docs/design/calendar-app.md sections 3.6
// and 2.6, package CA-10): the rows (title or "Untitled", date and time,
// location, "Repeats", the calendar's colour), the summary line in each
// state, the date and time text, and the list's keyboard: Down and Up
// select, Return opens, Escape dismisses, each posted with the row's event.


#include <GroupLayout.h>
#include <ListView.h>

#include "UnitTest.h"

#include "SearchUiSupport.h"
#include "../../../src/calendar/model/CalColour.h"


namespace {


struct ViewRig {
	ViewRig()
		:
		zone(kSuiOffset),
		sources(NULL),
		recorder(new SuiRecorder()),
		window(NULL),
		view(NULL)
	{
		recorder->Run();
	}

	~ViewRig()
	{
		if (window != NULL && window->Lock())
			window->Quit();
		delete sources;
		if (recorder->Lock())
			recorder->Quit();
	}

	bool Make(const char* name)
	{
		std::string dir = sui_scratch_dir(name);
		if (dir.empty())
			return false;
		root = dir + "/calendar";
		if (!sui_make_dirs(root + "/Work/Team")
			|| !sui_make_dirs(root + "/Home/Family"))
			return false;
		sources = new CalSourceModel(root.c_str());
		if (sources->Rescan() != B_OK
			|| sources->SetColourIndex("Work/Team", 5) != B_OK)
			return false;

		window = new BWindow(BRect(0, 0, 499, 299), "results",
			B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS);
		window->SetLayout(new BGroupLayout(B_VERTICAL));
		view = new SearchResultsView(kUiMainViewsSearch);
		view->SetContext(&zone, &locale, sources);
		view->SetTarget(BMessenger(recorder));
		window->AddChild(view);
		window->Run();
		return true;
	}

	template<typename Function>
	bool Locked(Function function)
	{
		if (window->LockWithTimeout(5000000) != B_OK)
			return false;
		function();
		window->Unlock();
		return true;
	}

	bool WaitFor(uint32 what, int32 count)
	{
		return sui_wait([&]() { return recorder->Count(what) >= count; });
	}

	std::string		root;
	CalFixedZone	zone;
	SuiLocale		locale;
	CalSourceModel*	sources;
	SuiRecorder*	recorder;
	BWindow*		window;
	SearchResultsView* view;
};


CalSearchRow
row(const char* uid, const char* summary, int64 start, int64 end,
	const char* sourceKey, int32 count = 1, bool repeats = false)
{
	CalSearchRow result;
	result.event.uid = uid;
	result.event.summary = summary;
	result.event.start = start;
	result.event.end = end;
	result.event.sourceKey = sourceKey;
	result.count = count;
	result.repeats = repeats;
	return result;
}


CalSearchOutcome
two_rows(const std::string& root)
{
	CalSearchOutcome outcome;
	CalSearchRow review = row("uid-review", "Review",
		sui_utc(2026, 11, 12, 14), sui_utc(2026, 11, 12, 15), "Work/Team");
	review.event.location = "Room 4";
	review.event.ref = sui_ref(root + "/Work/Team/review.ics");
	CalSearchRow trip = row("uid-trip", "", sui_utc(2026, 11, 20),
		sui_utc(2026, 11, 23), "Home/Family", 3, true);
	trip.event.allDay = true;
	trip.event.hasRecurrenceId = true;
	trip.event.recurrenceId = sui_utc(2026, 11, 20);
	trip.event.ref = sui_ref(root + "/Home/Family/trip.ics");
	outcome.result.rows.push_back(review);
	outcome.result.rows.push_back(trip);
	outcome.result.totalRows = 2;
	outcome.result.truncated = false;
	return outcome;
}


}	// namespace


TEST(ResultsViewShowsTheRows)
{
	ViewRig rig;
	CHECK(rig.Make("view-rows"));
	BString description;
	int32 rows = 0;
	CHECK(rig.Locked([&]() {
		rig.view->SetResult("review", two_rows(rig.root));
		description = rig.view->DescribeForTest();
		rows = rig.view->List()->CountItems();
	}));
	CHECK_EQ(rows, (int32)2);
	BString expected;
	expected << "summary 2 events found\n"
		<< "row uid-review 2026-11-12 15:00 1 0 5 Review|Room 4|"
			"date 2026-11-12/1 15:00 – 16:00\n"
		<< "row uid-trip 2026-11-20 3 1 "
		<< CalDefaultColourIndex("Home/Family")
		<< " Untitled||date 2026-11-20/1 – date 2026-11-22/1\n";
	if (description != expected)
		fprintf(stderr, "got:\n%s\nexpected:\n%s\n", description.String(),
			expected.String());
	CHECK(description == expected);
}


TEST(ResultsViewSummaryStates)
{
	ViewRig rig;
	CHECK(rig.Make("view-summary"));
	BString searching;
	BString none;
	BString one;
	BString cut;
	BString failed;
	BString refused;
	BString cleared;
	int32 afterClear = -1;
	CHECK(rig.Locked([&]() {
		SearchResultsView* view = rig.view;
		view->SetSearching("tea");
		searching = view->SummaryText();
		view->SetResult("tea", CalSearchOutcome());
		none = view->SummaryText();
		CalSearchOutcome outcome = two_rows(rig.root);
		outcome.result.rows.pop_back();
		outcome.result.totalRows = 1;
		view->SetResult("tea", outcome);
		one = view->SummaryText();
		outcome = two_rows(rig.root);
		outcome.result.totalRows = 7;
		outcome.result.truncated = true;
		view->SetResult("tea", outcome);
		cut = view->SummaryText();
		outcome.status = B_DEVICE_NOT_FOUND;
		view->SetResult("tea", outcome);
		failed = view->SummaryText();
		view->SetRefused("**");
		refused = view->SummaryText();
		view->Clear();
		cleared = view->SummaryText();
		afterClear = view->CountRows();
	}));
	CHECK_STR_EQ(searching.String(), "Searching for “tea”…");
	CHECK_STR_EQ(none.String(), "No events found for “tea”");
	CHECK_STR_EQ(one.String(), "1 event found");
	CHECK_STR_EQ(cut.String(), "Showing the first 2 of 7 events found");
	BString failure("The search failed: ");
	failure << strerror(B_DEVICE_NOT_FOUND);
	CHECK_STR_EQ(failed.String(), failure.String());
	CHECK_STR_EQ(refused.String(), "Type a word to search for");
	CHECK_STR_EQ(cleared.String(), "");
	CHECK_EQ(afterClear, (int32)0);
}


TEST(ResultsViewWhenText)
{
	SuiLocale locale;
	CalFixedZone east(kSuiOffset);
	CalFixedZone west(-8 * 3600);

	CalEvent event;
	event.start = sui_utc(2026, 11, 12, 22);
	event.end = sui_utc(2026, 11, 13, 0);
	CHECK_STR_EQ(SearchResultsView::WhenText(locale, east, event).String(),
		"date 2026-11-12/1 23:00 – date 2026-11-13/1 01:00");
	CHECK_STR_EQ(SearchResultsView::WhenText(locale, west, event).String(),
		"date 2026-11-12/1 14:00 – 16:00");
	event.end = event.start;
	CHECK_STR_EQ(SearchResultsView::WhenText(locale, east, event).String(),
		"date 2026-11-12/1 23:00");

	// All-day events are civil dates: no zone moves them.
	event.allDay = true;
	event.start = sui_utc(2026, 11, 20);
	event.end = sui_utc(2026, 11, 21);
	CHECK_STR_EQ(SearchResultsView::WhenText(locale, west, event).String(),
		"date 2026-11-20/1");
	CHECK_STR_EQ(SearchResultsView::WhenText(locale, east, event).String(),
		"date 2026-11-20/1");
	event.end = sui_utc(2026, 11, 23);
	CHECK_STR_EQ(SearchResultsView::WhenText(locale, west, event).String(),
		"date 2026-11-20/1 – date 2026-11-22/1");
}


TEST(ResultsViewKeyboard)
{
	ViewRig rig;
	CHECK(rig.Make("view-keys"));
	CHECK(rig.Locked([&]() {
		// A first result with a selection, replaced: neither the new rows
		// nor the lost selection post anything.
		rig.view->SetResult("review", two_rows(rig.root));
		rig.view->SelectRow(1);
		rig.view->SetResult("review", two_rows(rig.root));
		rig.view->List()->MakeFocus(true);
	}));
	CHECK(rig.WaitFor(kSearchResultsMsgSelected, 1));
	CHECK(sui_sync(rig.window));
	CHECK(sui_sync(rig.recorder));
	CHECK_EQ(rig.recorder->Count(kSearchResultsMsgSelected), (int32)1);
	rig.recorder->Clear();

	// Down starts at the first row.
	CHECK(sui_key(rig.window, B_DOWN_ARROW));
	CHECK(rig.WaitFor(kSearchResultsMsgSelected, 1));
	BMessage message;
	CHECK(rig.recorder->Last(kSearchResultsMsgSelected, &message));
	CHECK_STR_EQ(message.GetString(kCalFieldUid, ""), "uid-review");
	CHECK(!message.HasInt64(kCalFieldRecurrenceId));
	CHECK_EQ(message.GetInt64(kCalFieldStart, 0), sui_utc(2026, 11, 12, 14));
	CHECK_EQ(message.GetInt64(kCalFieldEnd, 0), sui_utc(2026, 11, 12, 15));
	CHECK(!message.GetBool(kCalFieldAllDay, true));
	CHECK_STR_EQ(message.GetString(kCalFieldSummary, ""), "Review");

	CHECK(sui_key(rig.window, B_DOWN_ARROW));
	CHECK(rig.WaitFor(kSearchResultsMsgSelected, 2));
	CHECK(rig.recorder->Last(kSearchResultsMsgSelected, &message));
	CHECK_STR_EQ(message.GetString(kCalFieldUid, ""), "uid-trip");
	CHECK_EQ(message.GetInt64(kCalFieldRecurrenceId, 0),
		sui_utc(2026, 11, 20));
	CHECK(message.GetBool(kCalFieldAllDay, false));
	int32 current = -1;
	CHECK(rig.Locked([&]() { current = rig.view->CurrentRow(); }));
	CHECK_EQ(current, (int32)1);

	// Return opens the selected row.
	CHECK(sui_key(rig.window, B_RETURN));
	CHECK(rig.WaitFor(kSearchResultsMsgOpen, 1));
	CHECK(rig.recorder->Last(kSearchResultsMsgOpen, &message));
	CHECK_STR_EQ(message.GetString(kCalFieldUid, ""), "uid-trip");
	entry_ref ref;
	CHECK_STATUS(message.FindRef("ref", &ref), B_OK);
	CHECK(ref == sui_ref(rig.root + "/Home/Family/trip.ics"));

	// Escape dismisses.
	CHECK(sui_key(rig.window, B_ESCAPE));
	CHECK(rig.WaitFor(kSearchResultsMsgDismiss, 1));

	// Up with nothing selected starts at the last row; a cleared selection
	// posts nothing.
	CHECK(rig.Locked([&]() { rig.view->SelectRow(-1); }));
	CHECK(sui_sync(rig.window));
	CHECK(sui_sync(rig.recorder));
	int32 selected = rig.recorder->Count(kSearchResultsMsgSelected);
	CHECK(sui_key(rig.window, B_UP_ARROW));
	CHECK(rig.WaitFor(kSearchResultsMsgSelected, selected + 1));
	CHECK(rig.recorder->Last(kSearchResultsMsgSelected, &message));
	CHECK_STR_EQ(message.GetString(kCalFieldUid, ""), "uid-trip");
	CHECK_EQ(rig.recorder->Count(kSearchResultsMsgOpen), (int32)1);
}
