/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The search wiring of the main window in-process (docs/design/
// calendar-app.md sections 2.6, 3.6 and 3.7, package CA-10), over real
// event files: Return in the field runs the search on the worker and shows
// the results card, the rows are those of the enabled calendars, selecting
// a row moves the cursor and selects the event, Return opens it through
// the application, Escape and an empty field restore the view, choosing a
// view hides the results, a newer search replaces an older one, unticking
// a calendar searches again, text that searches for nothing queries
// nothing, and the window lays out with the results at two font sizes.


#include <CardLayout.h>
#include <ListView.h>
#include <MenuBar.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>

#include "UnitTest.h"

#include "SearchUiSupport.h"
#include "../../../src/calendar/ui/SidebarView.h"


namespace {


struct Shown {
	bool			search;
	bool			viewHidden;
	BString			field;
	CalDate			cursor;
	bool			hasSelection;
	CalKey			selection;
	CalKey			viewSelection;
	BString			focus;
};


bool
shown(SuiRig& rig, Shown* out)
{
	return rig.Locked([&]() {
		MainWindow* window = rig.window;
		out->search = window->IsSearchShown();
		CalView* view = window->ActiveView();
		out->viewHidden = view == NULL || view->IsHidden(view);
		BTextControl* field = dynamic_cast<BTextControl*>(
			window->FindView(kUiMainToolbarSearch));
		out->field = field != NULL ? field->Text() : "(none)";
		out->cursor = window->Cursor();
		out->hasSelection = window->HasSelection();
		out->selection = window->Selection();
		SuiView* placeholder = dynamic_cast<SuiView*>(view);
		out->viewSelection = placeholder != NULL ? placeholder->selection
			: CalKey();
		BView* focus = window->CurrentFocus();
		out->focus = focus != NULL && focus->Name() != NULL ? focus->Name()
			: "";
		if (dynamic_cast<BTextView*>(focus) != NULL
			&& focus->Parent() != NULL && focus->Parent()->Name() != NULL)
			out->focus = focus->Parent()->Name();
	});
}


// The uids of the rows of a description, in order.
std::vector<std::string>
row_uids(const BString& description)
{
	std::vector<std::string> uids;
	std::string text(description.String());
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size();
		std::string line = text.substr(start, end - start);
		if (line.compare(0, 4, "row ") == 0)
			uids.push_back(line.substr(4, line.find(' ', 4) - 4));
		start = end + 1;
	}
	return uids;
}


std::string
joined(const std::vector<std::string>& parts)
{
	std::string text;
	for (size_t i = 0; i < parts.size(); i++)
		text += (i > 0 ? "," : "") + parts[i];
	return text;
}


bool
set_focus(SuiRig& rig, const char* name)
{
	bool found = false;
	if (!rig.Locked([&]() {
			BView* view = rig.window->FindView(name);
			if (BTextControl* field = dynamic_cast<BTextControl*>(view))
				view = field->TextView();
			if (view != NULL) {
				found = true;
				view->MakeFocus(true);
			}
		}))
		return false;
	return found;
}


}	// namespace


TEST(MainWindowSearchShowsTheResults)
{
	SuiRig rig;
	CHECK(rig.Make("window-results"));
	CHECK(rig.Open());
	Shown state;
	CHECK(shown(rig, &state));
	CHECK(!state.search);
	CHECK(!state.viewHidden);

	BString text(rig.token);
	text.ToLower();
	CHECK(rig.Search(text.String()));
	CHECK(rig.WaitForSummary("4 events found"));
	CHECK(shown(rig, &state));
	CHECK(state.search);
	CHECK(state.viewHidden);

	BString description = rig.Describe();
	CHECK_STR_EQ(joined(row_uids(description)).c_str(),
		"uid-standup,uid-review,uid-trip,uid-dentist");
	BString standup;
	standup << "row uid-standup 2026-11-11 10:00 2 1 ";
	CHECK(description.FindFirst(standup) >= 0);
	BString review;
	review << " " << rig.token << " Review|Room 4|date 2026-11-12/1 15:00 – "
		"16:00\n";
	CHECK(description.FindFirst(review) >= 0);
	BString trip;
	trip << "row uid-trip 2026-11-20 1 0 ";
	CHECK(description.FindFirst(trip) >= 0);
	// The dentist matched by its location only.
	BString dentist;
	dentist << " Dentist|" << rig.token << " Clinic|";
	CHECK(description.FindFirst(dentist) >= 0);
}


TEST(MainWindowSearchSelectsAndOpensARow)
{
	SuiRig rig;
	CHECK(rig.Make("window-select"));
	CHECK(rig.Open());
	BString text(rig.token);
	text.ToLower();
	CHECK(rig.Search(text.String()));
	CHECK(rig.WaitForSummary("4 events found"));

	// Down in the field moves to the list and selects the first row.
	CHECK(set_focus(rig, kUiMainToolbarSearch));
	CHECK(sui_key(rig.window, B_DOWN_ARROW));
	CHECK(sui_sync(rig.window));
	Shown state;
	CHECK(shown(rig, &state));
	CHECK_STR_EQ(state.focus.String(), kUiMainViewsSearchList);
	CHECK(state.hasSelection);
	CHECK(state.selection == CalKey("uid-standup", sui_utc(2026, 11, 11, 9)));
	CHECK(state.viewSelection == state.selection);
	CHECK(state.cursor == CalDate(2026, 11, 11));
	CHECK(state.search);

	// Down: the review, 12 November; the status line names it.
	CHECK(sui_key(rig.window, B_DOWN_ARROW));
	CHECK(sui_sync(rig.window));
	CHECK(shown(rig, &state));
	CHECK(state.selection == CalKey("uid-review"));
	CHECK(state.viewSelection == CalKey("uid-review"));
	CHECK(state.cursor == CalDate(2026, 11, 12));
	BString title(rig.token);
	title << " Review";
	CHECK(rig.Status().FindFirst(title) == 0);

	// Return opens it through the application, with its file.
	CHECK(sui_key(rig.window, B_RETURN));
	CHECK(sui_sync(rig.window));
	CHECK(sui_wait([&]() {
		return rig.application->Count(kCalMsgOpenEvent) == 1;
	}));
	BMessage open;
	CHECK(rig.application->Last(kCalMsgOpenEvent, &open));
	CHECK_STR_EQ(open.GetString(kCalFieldUid, ""), "uid-review");
	entry_ref ref;
	CHECK_STATUS(open.FindRef("ref", &ref), B_OK);
	CHECK(ref == sui_ref(rig.root + "/Work/Team/review.ics"));

	// The all-day trip moves the cursor to its civil date.
	CHECK(sui_key(rig.window, B_DOWN_ARROW));
	CHECK(sui_sync(rig.window));
	CHECK(shown(rig, &state));
	CHECK(state.selection == CalKey("uid-trip"));
	CHECK(state.cursor == CalDate(2026, 11, 20));

	// Escape in the list: the view again, the field empty, the focus on
	// the view.
	CHECK(sui_key(rig.window, B_ESCAPE));
	CHECK(sui_sync(rig.window));
	CHECK(shown(rig, &state));
	CHECK(!state.search);
	CHECK(!state.viewHidden);
	CHECK_STR_EQ(state.field.String(), "");
	CHECK_STR_EQ(state.focus.String(), kUiMainViewsWeek);
	CHECK(state.cursor == CalDate(2026, 11, 20));
}


TEST(MainWindowSearchEscapeEmptyFieldAndViews)
{
	SuiRig rig;
	CHECK(rig.Make("window-escape"));
	CHECK(rig.Open());
	BString text(rig.token);
	text.ToLower();
	Shown state;

	// Escape in the field clears the search.
	CHECK(rig.Search(text.String()));
	CHECK(rig.WaitForSummary("4 events found"));
	CHECK(set_focus(rig, kUiMainToolbarSearch));
	CHECK(sui_key(rig.window, B_ESCAPE));
	CHECK(sui_sync(rig.window));
	CHECK(shown(rig, &state));
	CHECK(!state.search);
	CHECK_STR_EQ(state.field.String(), "");

	// An empty field (only spaces) restores the view.
	CHECK(rig.Search(text.String()));
	CHECK(rig.WaitForSummary("4 events found"));
	CHECK(rig.Search("   "));
	CHECK(shown(rig, &state));
	CHECK(!state.search);
	CHECK(!state.viewHidden);

	// Choosing a view hides the results; Return with the same text shows
	// them again.
	CHECK(rig.Search(text.String()));
	CHECK(rig.WaitForSummary("4 events found"));
	CHECK(rig.Locked([&]() { rig.window->SetViewKind(CAL_VIEW_MONTH); }));
	CHECK(shown(rig, &state));
	CHECK(!state.search);
	CHECK(!state.viewHidden);
	CHECK(rig.Search(text.String()));
	CHECK(rig.WaitForSummary("4 events found"));
	CHECK(shown(rig, &state));
	CHECK(state.search);

	// Text that searches for nothing queries nothing.
	CHECK(rig.Search("* ?"));
	CHECK(rig.WaitForSummary("Type a word to search for"));
	CHECK(shown(rig, &state));
	CHECK(state.search);
	BString description = rig.Describe();
	CHECK(row_uids(description).empty());
}


TEST(MainWindowSearchNewerReplacesOlder)
{
	SuiRig rig;
	CHECK(rig.Make("window-newer"));
	CHECK(rig.Open());
	BString text(rig.token);
	text.ToLower();
	BString review(text);
	review << " review";
	// Two searches without waiting: only the second's rows are shown, also
	// when the first answers late.
	CHECK(rig.Search(text.String()));
	CHECK(rig.Search(review.String()));
	CHECK(rig.WaitForSummary("1 event found"));
	snooze(300000);
	CHECK(sui_sync(rig.window));
	CHECK_STR_EQ(joined(row_uids(rig.Describe())).c_str(), "uid-review");
	BString summary;
	CHECK(rig.Locked([&]() {
		summary = rig.window->SearchResults()->SummaryText();
	}));
	CHECK_STR_EQ(summary.String(), "1 event found");
}


TEST(MainWindowSearchFollowsTheTicks)
{
	SuiRig rig;
	CHECK(rig.Make("window-ticks"));
	CHECK(rig.Open());
	BString text(rig.token);
	text.ToLower();
	CHECK(rig.Search(text.String()));
	CHECK(rig.WaitForSummary("4 events found"));

	// Unticking Family searches again without it.
	BMessage untick(kSidebarMsgToggled);
	untick.AddString(kSidebarFieldKey, "Home/Family");
	untick.AddBool(kSidebarFieldEnabled, false);
	CHECK(rig.window->PostMessage(&untick) == B_OK);
	CHECK(sui_sync(rig.window));
	CHECK(rig.WaitForSummary("2 events found"));
	CHECK_STR_EQ(joined(row_uids(rig.Describe())).c_str(),
		"uid-standup,uid-review");

	// A calendar left unticked at the next search stays out of it.
	CHECK(rig.Search("   "));
	CHECK(rig.Search(text.String()));
	CHECK(rig.WaitForSummary("2 events found"));

	BMessage tick(kSidebarMsgToggled);
	tick.AddString(kSidebarFieldKey, "Home/Family");
	tick.AddBool(kSidebarFieldEnabled, true);
	CHECK(rig.window->PostMessage(&tick) == B_OK);
	CHECK(sui_sync(rig.window));
	CHECK(rig.WaitForSummary("4 events found"));
}


TEST(MainWindowSearchLaysOutAtFontSizes)
{
	const float sizes[] = { 9, 20 };
	for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		std::vector<std::string> bad;
		int32 cards = 0;
		int32 names[3] = { 0, 0, 0 };
		{
			SuiFontSize font(sizes[i]);
			SuiRig rig;
			char name[32];
			snprintf(name, sizeof(name), "window-fonts-%d", (int)sizes[i]);
			CHECK(rig.Make(name));
			CHECK(rig.Open());
			BString text(rig.token);
			text.ToLower();
			CHECK(rig.Search(text.String()));
			CHECK(rig.WaitForSummary("4 events found"));
			CHECK(rig.Locked([&]() {
				rig.window->ResizeToPreferred();
				rig.window->Layout(true);
				cards = rig.window->ViewCards()->CountItems();
				const char* const wanted[3] = { kUiMainViewsSearch,
					kUiMainViewsSearchSummary, kUiMainViewsSearchList };
				for (int32 j = 0; j < 3; j++) {
					BView* view = rig.window->FindView(wanted[j]);
					names[j] = view != NULL ? 1 : 0;
				}
				std::vector<BView*> stack;
				for (int32 j = 0; j < rig.window->CountChildren(); j++)
					stack.push_back(rig.window->ChildAt(j));
				while (!stack.empty()) {
					BView* view = stack.back();
					stack.pop_back();
					for (int32 j = 0; j < view->CountChildren(); j++) {
						BView* child = view->ChildAt(j);
						if (child->IsHidden(child))
							continue;
						BRect frame = child->Frame();
						if (!frame.IsValid() || frame.Width() < 1
							|| frame.Height() < 1
							|| !view->Bounds().Contains(frame)) {
							bad.push_back(child->Name() != NULL
								? child->Name() : "(unnamed)");
						}
						stack.push_back(child);
					}
				}
			}));
		}
		for (size_t j = 0; j < bad.size(); j++)
			fprintf(stderr, "font %g: bad frame %s\n", sizes[i],
				bad[j].c_str());
		CHECK(bad.empty());
		// Four views and the results.
		CHECK_EQ(cards, (int32)5);
		CHECK_EQ(names[0] + names[1] + names[2], (int32)3);
	}
}
