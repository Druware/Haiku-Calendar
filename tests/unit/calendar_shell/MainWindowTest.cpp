/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The main window of the Calendar in-process (docs/design/calendar-app.md
// sections 2.1, 2.5, 2.6 and 7, package CA-6): layout at two font sizes,
// the names, the toolbar, menus and keys, view switching, Today and the
// period steps, the requests sent to the application, the sidebar's ticks
// (no new query), colours and new calendars, the sidebar toggle, the
// status line, the mini month and the settings round trip.


#include <algorithm>

#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <InterfaceDefs.h>
#include <ListView.h>
#include <MenuBar.h>
#include <OutlineListView.h>
#include <PopUpMenu.h>
#include <StringItem.h>
#include <StringView.h>
#include <TextControl.h>

#include <HaikuCalendar/PimFiles.h>
#include <HaikuCalendar/PimTypes.h>

#include "UnitTest.h"

#include "ShellSupport.h"
#include "../../../src/calendar/model/CalSubscriptionIo.h"
#include "../../../src/calendar/ui/CalIcons.h"
#include "../../../src/calendar/ui/CalendarListItem.h"
#include "../../../src/calendar/ui/MiniMonthView.h"
#include "../../../src/calendar/ui/SegmentedControl.h"
#include "../../../src/calendar/ui/SidebarView.h"


namespace {


const CalDate kToday(2026, 11, 10);


// Every earlier message to the window has been handled once this returns.
bool
sync(ShellRig& rig)
{
	BMessage request('syNc');
	BMessage reply;
	return BMessenger(rig.window).SendMessage(&request, &reply, 5000000,
		5000000) == B_OK;
}


bool
invoke_item(ShellRig& rig, const char* name)
{
	bool found = false;
	if (!rig.Locked([&]() {
			BMenuItem* item = find_item(rig.window, name);
			if (item != NULL) {
				found = true;
				static_cast<BInvoker*>(item)->Invoke();
			}
		}))
		return false;
	return found && sync(rig);
}


bool
click_button(ShellRig& rig, const char* name)
{
	bool found = false;
	if (!rig.Locked([&]() {
			BButton* button = dynamic_cast<BButton*>(
				rig.window->FindView(name));
			if (button != NULL) {
				found = true;
				button->Invoke();
			}
		}))
		return false;
	return found && sync(rig);
}


bool
post(ShellRig& rig, BMessage message)
{
	return rig.window->PostMessage(&message) == B_OK && sync(rig);
}


bool
press(ShellRig& rig, char key, int32 modifiers = 0)
{
	BMessage message(B_KEY_DOWN);
	char bytes[2] = { key, '\0' };
	message.AddString("bytes", bytes);
	message.AddInt32("modifiers", modifiers);
	message.AddInt32("raw_char", key);
	return post(rig, message);
}


BMessage
show_date(const CalDate& date)
{
	BMessage message(kCalMsgShowDate);
	message.AddInt32(kCalFieldYear, date.year);
	message.AddInt32(kCalFieldMonth, date.month);
	message.AddInt32(kCalFieldDay, date.day);
	return message;
}


struct WindowState {
	CalDate			cursor;
	CalViewKind		kind;
	BString			title;
	BString			status;
	int32			segment;
	BString			segmentLabel;
	bool			marked[4];
	bool			sidebarVisible;
	bool			sidebarItemMarked;
	BString			activeName;
	bool			activeHidden;
	CalDate			activeCursor;
};


bool
state(ShellRig& rig, WindowState* out)
{
	return rig.Locked([&]() {
		MainWindow* window = rig.window;
		out->cursor = window->Cursor();
		out->kind = window->ViewKind();
		BStringView* title = dynamic_cast<BStringView*>(
			window->FindView(kUiMainToolbarTitle));
		out->title = title != NULL ? title->Text() : "(none)";
		BStringView* status = dynamic_cast<BStringView*>(
			window->FindView(kUiMainStatus));
		out->status = status != NULL ? status->Text() : "(none)";
		SegmentedControl* segments = dynamic_cast<SegmentedControl*>(
			window->FindView(kUiMainToolbarViews));
		out->segment = segments != NULL ? segments->Value() : -1;
		out->segmentLabel = segments != NULL ? segments->Label() : "";
		const char* items[4] = { kUiMainViewDay, kUiMainViewWeek,
			kUiMainViewMonth, kUiMainViewYear };
		for (int32 i = 0; i < 4; i++) {
			BMenuItem* item = find_item(window, items[i]);
			out->marked[i] = item != NULL && item->IsMarked();
		}
		out->sidebarVisible = window->IsSidebarVisible();
		BMenuItem* sidebarItem = find_item(window, kUiMainViewSidebar);
		out->sidebarItemMarked = sidebarItem != NULL
			&& sidebarItem->IsMarked();
		PlaceholderView* active = dynamic_cast<PlaceholderView*>(
			window->ActiveView());
		out->activeName = active != NULL ? active->Name() : "";
		out->activeHidden = active == NULL || active->IsHidden(active);
		out->activeCursor = active != NULL ? active->cursor : CalDate();
	});
}


}	// namespace


TEST(MainWindowLaysOutAtFontSizes)
{
	const float sizes[] = { 9, 20 };
	for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		std::vector<std::string> bad;
		std::vector<std::string> names;
		{
			PlainFontSize font(sizes[i]);
			ShellRig rig;
			char name[32];
			snprintf(name, sizeof(name), "fonts-%d", (int)sizes[i]);
			CHECK(rig.Make(name));
			CHECK(rig.Open());
			CHECK(rig.Locked([&]() {
				rig.window->ResizeToPreferred();
				// The icons follow the font: a button is at least as tall
				// as its icon, and the segments line up with it.
				BButton* today = dynamic_cast<BButton*>(
					rig.window->FindView(kUiMainToolbarToday));
				CHECK(today != NULL);
				CHECK(today->IconBitmap(B_INACTIVE_ICON_BITMAP) != NULL);
				CHECK_EQ(today->IconBitmap(B_INACTIVE_ICON_BITMAP)->Bounds().Width() + 1,
					CalIconSize());
				CHECK(today->Bounds().Height() + 1 >= CalIconSize());
				BView* segments = rig.window->FindView(kUiMainToolbarViews);
				CHECK(segments != NULL);
				CHECK_EQ(segments->Bounds().Height(),
					today->Bounds().Height());
				for (int32 j = 0; j < rig.window->CountChildren(); j++) {
					BView* child = rig.window->ChildAt(j);
					bad_frames(child, &bad);
					if (child->Name() != NULL)
						names.push_back(child->Name());
					if (BMenuBar* bar = dynamic_cast<BMenuBar*>(child))
						item_names(bar, &names);
					view_names(child, &names);
				}
			}));
			CHECK_STR_EQ(rig.window->Name(), kUiWindowMain);
			CHECK_STR_EQ(rig.window->Title(), "Calendar");
		}
		for (size_t j = 0; j < bad.size(); j++)
			fprintf(stderr, "font %g: bad frame %s\n", sizes[i],
				bad[j].c_str());
		CHECK(bad.empty());
		const char* const expected[] = {
			kUiMainMenuBar, kUiMainCalendarNew, kUiMainCalendarSubscriptions,
			kUiMainCalendarRefresh, kUiMainCalendarQuit,
			kUiMainViewDay, kUiMainViewWeek, kUiMainViewMonth, kUiMainViewYear,
			kUiMainViewToday,
			kUiMainViewPrevious, kUiMainViewNext, kUiMainViewSidebar,
			kUiMainViewFind, kUiMainToolbarSidebar, kUiMainToolbarPrevious,
			kUiMainToolbarNext, kUiMainToolbarToday, kUiMainToolbarTitle,
			kUiMainToolbarViews, kUiMainToolbarNew, kUiMainToolbarSearch,
			kUiMainSplit, kUiMainSidebar, kUiMainSidebarCalendars,
			kUiMainSidebarMiniMonth, kUiMainViews, kUiMainViewsDay,
			kUiMainViewsWeek, kUiMainViewsMonth, kUiMainViewsYear,
			kUiMainStatus
		};
		for (size_t j = 0; j < sizeof(expected) / sizeof(expected[0]); j++) {
			int count = 0;
			for (size_t k = 0; k < names.size(); k++)
				count += names[k] == expected[j];
			if (count != 1)
				fprintf(stderr, "%s found %d times\n", expected[j], count);
			CHECK_EQ(count, 1);
		}
	}
}


TEST(MainWindowStartsOnTheWeekOfToday)
{
	ShellRig rig;
	CHECK(rig.Make("start"));
	CHECK(rig.Open());
	WindowState now;
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), date_text(kToday));
	CHECK_EQ(now.kind, CAL_VIEW_WEEK);
	CHECK_STR_EQ(now.title.String(), CalPeriodTitle(rig.locale,
		CAL_PERIOD_WEEK, kToday).String());
	CHECK_EQ(now.segment, 1);
	CHECK_STR_EQ(now.segmentLabel.String(), "Week");
	CHECK(!now.marked[0] && now.marked[1] && !now.marked[2]
		&& !now.marked[3]);
	CHECK_STR_EQ(now.activeName.String(), kUiMainViewsWeek);
	CHECK(!now.activeHidden);
	CHECK_EQ(date_text(now.activeCursor), date_text(kToday));
	CHECK(now.sidebarVisible && now.sidebarItemMarked);
	CHECK_EQ(rig.factory.created, 4);

	// Every view got the context once; only the one shown got the cursor.
	CHECK(rig.Locked([&]() {
		for (int32 i = 0; i < 4; i++) {
			PlaceholderView* view = dynamic_cast<PlaceholderView*>(
				rig.window->ViewFor((CalViewKind)i));
			CHECK(view != NULL);
			CHECK(view->context == &rig.context);
			CHECK_EQ(view->contextCalls, 1);
			CHECK_EQ(view->cursorCalls > 0, i == CAL_VIEW_WEEK);
			CHECK_EQ(view->IsHidden(view), i != CAL_VIEW_WEEK);
		}
	}));

	// The store was asked for the week (Monday 9 to Monday 16 November,
	// local midnights) and holds it padded.
	CHECK(rig.WaitForEvents(kToday, 2));
	CalStoreStatus status;
	rig.store->GetStatus(&status);
	int64 from;
	int64 to;
	CalLocalRange(rig.zone, CalDate(2026, 11, 9), CalDate(2026, 11, 16),
		&from, &to);
	CHECK(status.loaded);
	CHECK(status.from <= from && status.to >= to);
}


TEST(MainWindowSwitchingTheViewKeepsTheCursor)
{
	ShellRig rig;
	CHECK(rig.Make("switch"));
	CHECK(rig.Open());
	CalDate date(2026, 11, 20);
	CHECK(post(rig, show_date(date)));

	CHECK(invoke_item(rig, kUiMainViewMonth));
	WindowState now;
	CHECK(state(rig, &now));
	CHECK_EQ(now.kind, CAL_VIEW_MONTH);
	CHECK_EQ(date_text(now.cursor), date_text(date));
	CHECK_STR_EQ(now.activeName.String(), kUiMainViewsMonth);
	CHECK(!now.activeHidden);
	CHECK_EQ(date_text(now.activeCursor), date_text(date));
	CHECK_STR_EQ(now.title.String(), CalPeriodTitle(rig.locale,
		CAL_PERIOD_MONTH, date).String());
	CHECK(now.marked[2] && !now.marked[1]);
	CHECK_EQ(now.segment, 2);
	CHECK_STR_EQ(now.segmentLabel.String(), "Month");

	// The segmented control, as a click on its first segment.
	CHECK(rig.Locked([&]() {
		SegmentedControl* segments = dynamic_cast<SegmentedControl*>(
			rig.window->FindView(kUiMainToolbarViews));
		CHECK(segments != NULL);
		segments->MouseDown(segments->SegmentFrame(0).LeftTop()
			+ BPoint(2, 2));
	}));
	CHECK(sync(rig));
	CHECK(state(rig, &now));
	CHECK_EQ(now.kind, CAL_VIEW_DAY);
	CHECK_EQ(date_text(now.activeCursor), date_text(date));
	CHECK_STR_EQ(now.activeName.String(), kUiMainViewsDay);
	CHECK_STR_EQ(now.title.String(), CalPeriodTitle(rig.locale,
		CAL_PERIOD_DAY, date).String());

	// A view's request for a date and a view (the year view's double click).
	BMessage request = show_date(CalDate(2026, 12, 24));
	request.AddInt32(kCalFieldView, CAL_VIEW_YEAR);
	CHECK(post(rig, request));
	CHECK(state(rig, &now));
	CHECK_EQ(now.kind, CAL_VIEW_YEAR);
	CHECK_EQ(date_text(now.activeCursor), "2026-12-24");
	CHECK_STR_EQ(now.title.String(), CalPeriodTitle(rig.locale,
		CAL_PERIOD_YEAR, CalDate(2026, 12, 24)).String());

	// An invalid date changes nothing.
	CHECK(post(rig, show_date(CalDate(2026, 2, 30))));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2026-12-24");
}


TEST(MainWindowStepsPeriodsAndGoesToToday)
{
	ShellRig rig;
	CHECK(rig.Make("steps"));
	CHECK(rig.Open());
	WindowState now;

	// Week: the toolbar's next, then the menu's previous twice.
	CHECK(click_button(rig, kUiMainToolbarNext));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2026-11-17");
	CHECK(invoke_item(rig, kUiMainViewPrevious));
	CHECK(invoke_item(rig, kUiMainViewPrevious));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2026-11-03");

	// Month: 31 January steps to 28 February.
	CHECK(post(rig, show_date(CalDate(2027, 1, 31))));
	CHECK(invoke_item(rig, kUiMainViewMonth));
	CHECK(invoke_item(rig, kUiMainViewNext));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2027-02-28");

	// Year by the keyboard: Page Up, Page Down.
	CHECK(invoke_item(rig, kUiMainViewYear));
	CHECK(press(rig, B_PAGE_UP));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2026-02-28");
	CHECK(press(rig, B_PAGE_DOWN));
	CHECK(press(rig, B_PAGE_DOWN));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2028-02-28");
	// With Alt held, Page Down is not a period step.
	CHECK(press(rig, B_PAGE_DOWN, B_COMMAND_KEY));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2028-02-28");

	// Day: Home and the Today button and menu item.
	CHECK(invoke_item(rig, kUiMainViewDay));
	CHECK(press(rig, B_HOME));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), date_text(kToday));
	CHECK(press(rig, B_PAGE_DOWN));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2026-11-11");
	CHECK(click_button(rig, kUiMainToolbarToday));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), date_text(kToday));
	CHECK(post(rig, show_date(CalDate(2030, 1, 1))));
	CHECK(invoke_item(rig, kUiMainViewToday));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), date_text(kToday));
	CHECK_EQ(date_text(now.activeCursor), date_text(kToday));

	// Today follows the clock and the zone: 23:30 UTC is the next day at
	// UTC+1.
	rig.clock.Set(kShellNow - 10 * 3600 - 1200 + 23 * 3600 + 1800);
	CHECK(invoke_item(rig, kUiMainViewToday));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2026-11-11");
}


// At the default frame the toolbar title is shown whole in English: weeks
// that span two months or two years, and the longest month name.
TEST(MainWindowTitleFitsAtTheDefaultSize)
{
	CalSystemLocale english("en", "en_US");
	PlainFontSize font(12);	// the expected 1099 px frame holds at 12pt
	ShellRig rig;
	CHECK(rig.Make("title"));
	rig.context.locale = &english;
	CHECK(rig.Open());
	const struct {
		CalDate		date;
		const char*	item;
	} cases[] = {
		{ CalDate(2026, 12, 2), kUiMainViewWeek },
		{ CalDate(2026, 12, 30), kUiMainViewWeek },
		{ CalDate(2026, 9, 15), kUiMainViewMonth }
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		CHECK(post(rig, show_date(cases[i].date)));
		CHECK(invoke_item(rig, cases[i].item));
		CHECK(rig.Locked([&]() {
			rig.window->Layout(true);
			BStringView* title = dynamic_cast<BStringView*>(
				rig.window->FindView(kUiMainToolbarTitle));
			CHECK(title != NULL);
			CHECK(title->Bounds().Width() + 1
				>= title->StringWidth(title->Text()));
			// The default frame holds the whole toolbar: it did not grow.
			CHECK_EQ(rig.window->Frame().Width(), 1099);
		}));
	}
}


// The window fits a small screen (800 px wide) at 12 pt with the sidebar
// shown: the toolbar buttons and the view segments are square icons with
// tool tips, and a long title elides instead of widening the window, with
// a tool tip. At the minimum width the longest month title and a week
// within one month are still whole.
TEST(MainWindowFitsASmallScreen)
{
	CalSystemLocale english("en", "en_US");
	PlainFontSize font(12);
	ShellRig rig;
	CHECK(rig.Make("small"));
	rig.context.locale = &english;
	CHECK(rig.Open());
	CHECK(post(rig, show_date(CalDate(2026, 12, 30))));
	CHECK(invoke_item(rig, kUiMainViewWeek));
	float shown = 0;
	CHECK(rig.Locked([&]() {
		rig.window->Layout(true);
		float maxWidth;
		float minHeight;
		float maxHeight;
		rig.window->GetSizeLimits(&shown, &maxWidth, &minHeight, &maxHeight);
		CHECK(shown <= 800);
		BStringView* title = dynamic_cast<BStringView*>(
			rig.window->FindView(kUiMainToolbarTitle));
		CHECK(title != NULL);
		// BTextToolTip is a private header: only its presence is checked.
		CHECK(title->ToolTip() != NULL);
		const char* const buttons[] = { kUiMainToolbarSidebar,
			kUiMainToolbarPrevious, kUiMainToolbarNext, kUiMainToolbarToday,
			kUiMainToolbarNew };
		for (size_t i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
			BButton* button = dynamic_cast<BButton*>(
				rig.window->FindView(buttons[i]));
			CHECK(button != NULL);
			CHECK(button->Label() == NULL || button->Label()[0] == '\0');
			CHECK(button->IconBitmap(B_INACTIVE_ICON_BITMAP) != NULL);
			CHECK(button->ToolTip() != NULL);
			CHECK_EQ(button->Bounds().Width(), button->Bounds().Height());
		}
		SegmentedControl* segments = dynamic_cast<SegmentedControl*>(
			rig.window->FindView(kUiMainToolbarViews));
		CHECK(segments != NULL);
		BToolTip* tip = NULL;
		CHECK(segments->GetToolTipAt(
			segments->SegmentFrame(2).LeftTop() + BPoint(2, 2), &tip));
		CHECK(tip != NULL);
		CHECK_STR_EQ(segments->Label(), "Week");
	}));
	const struct {
		CalDate		date;
		const char*	item;
	} cases[] = {
		{ CalDate(2026, 9, 15), kUiMainViewMonth },
		{ CalDate(2026, 11, 25), kUiMainViewWeek }
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		CHECK(post(rig, show_date(cases[i].date)));
		CHECK(invoke_item(rig, cases[i].item));
		CHECK(rig.Locked([&]() {
			rig.window->ResizeTo(shown, rig.window->Frame().Height());
			rig.window->Layout(true);
			CHECK_EQ(rig.window->Frame().Width(), shown);
			BStringView* title = dynamic_cast<BStringView*>(
				rig.window->FindView(kUiMainToolbarTitle));
			CHECK(title != NULL);
			if (title->Bounds().Width() + 1
					< title->StringWidth(title->Text()))
				fprintf(stderr, "\"%s\" truncated\n", title->Text());
			CHECK(title->Bounds().Width() + 1
				>= title->StringWidth(title->Text()));
			if (i == 0) {
				// The width breakdown of the toolbar, for the record.
				const char* const parts[] = { kUiMainToolbarSidebar,
					kUiMainToolbarPrevious, kUiMainToolbarNext,
					kUiMainToolbarToday, kUiMainToolbarTitle,
					kUiMainToolbarViews, kUiMainToolbarNew,
					kUiMainToolbarSearch };
				for (size_t j = 0; j < sizeof(parts) / sizeof(parts[0]);
						j++) {
					BView* view = rig.window->FindView(parts[j]);
					fprintf(stderr, "toolbar %s %g\n", parts[j],
						view != NULL ? view->Frame().Width() + 1 : -1);
				}
				fprintf(stderr, "toolbar minimum %g\n", shown + 1);
			}
		}));
	}
	CHECK(click_button(rig, kUiMainToolbarSidebar));
	CHECK(rig.Locked([&]() {
		rig.window->Layout(true);
		float hidden;
		float maxWidth;
		float minHeight;
		float maxHeight;
		rig.window->GetSizeLimits(&hidden, &maxWidth, &minHeight,
			&maxHeight);
		CHECK(hidden <= shown);
	}));
}


TEST(MainWindowMenusCarryTheShortcuts)
{
	ShellRig rig;
	CHECK(rig.Make("shortcuts"));
	CHECK(rig.Open());
	struct Expected {
		const char*	name;
		char		key;
	} const expected[] = {
		{ kUiMainCalendarNew, 'N' }, { kUiMainCalendarRefresh, 'R' },
		{ kUiMainCalendarQuit, 'Q' },
		{ kUiMainViewDay, '1' }, { kUiMainViewWeek, '2' },
		{ kUiMainViewMonth, '3' }, { kUiMainViewYear, '4' },
		{ kUiMainViewToday, 'T' }, { kUiMainViewPrevious, B_LEFT_ARROW },
		{ kUiMainViewNext, B_RIGHT_ARROW }, { kUiMainViewFind, 'F' }
	};
	CHECK(rig.Locked([&]() {
		for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]);
				i++) {
			BMenuItem* item = find_item(rig.window, expected[i].name);
			CHECK(item != NULL);
			uint32 modifiers = 0;
			char key = item->Shortcut(&modifiers);
			if (key != expected[i].key)
				fprintf(stderr, "%s: shortcut %d\n", expected[i].name, key);
			CHECK_EQ(key, expected[i].key);
			CHECK((modifiers & B_COMMAND_KEY) != 0);
		}
	}));

	// Alt+F gives the search field the focus (CA-10's hook).
	CHECK(invoke_item(rig, kUiMainViewFind));
	CHECK(rig.Locked([&]() {
		BTextControl* search = dynamic_cast<BTextControl*>(
			rig.window->FindView(kUiMainToolbarSearch));
		CHECK(search != NULL);
		CHECK(rig.window->CurrentFocus() == search->TextView());
	}));
	// Page Down with the focus in a text field is the field's.
	WindowState now;
	CHECK(press(rig, B_PAGE_DOWN));
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), date_text(kToday));
}


TEST(MainWindowNewEventDefaults)
{
	ShellRig rig;
	CHECK(rig.Make("newevent"));
	CHECK(rig.Open());
	int64 day = kShellNow - (kShellNow % kCalSecondsPerDay);

	// Today at 11:20 local: from 12:00 local (11:00 UTC), one hour.
	CHECK(click_button(rig, kUiMainToolbarNew));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgNewEvent) == 1; }));
	BMessage request;
	CHECK(rig.application->Last(kCalMsgNewEvent, &request));
	CHECK_EQ(request.GetInt64(kCalFieldStart, 0), day + 11 * 3600);
	CHECK_EQ(request.GetInt64(kCalFieldEnd, 0), day + 12 * 3600);
	CHECK(!request.GetBool(kCalFieldAllDay, true));

	// Another day: 09:00 local (08:00 UTC).
	CHECK(post(rig, show_date(CalDate(2026, 11, 12))));
	CHECK(invoke_item(rig, kUiMainCalendarNew));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgNewEvent) == 2; }));
	CHECK(rig.application->Last(kCalMsgNewEvent, &request));
	CHECK_EQ(request.GetInt64(kCalFieldStart, 0),
		day + 2 * kCalSecondsPerDay + 8 * 3600);
	CHECK_EQ(request.GetInt64(kCalFieldEnd, 0),
		day + 2 * kCalSecondsPerDay + 9 * 3600);

	// The month view: all-day, the UTC midnights of the day.
	CHECK(invoke_item(rig, kUiMainViewMonth));
	CHECK(invoke_item(rig, kUiMainCalendarNew));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgNewEvent) == 3; }));
	CHECK(rig.application->Last(kCalMsgNewEvent, &request));
	CHECK_EQ(request.GetInt64(kCalFieldStart, 0),
		day + 2 * kCalSecondsPerDay);
	CHECK_EQ(request.GetInt64(kCalFieldEnd, 0),
		day + 3 * kCalSecondsPerDay);
	CHECK(request.GetBool(kCalFieldAllDay, false));

	// 23:30 local today: the next whole hour is tomorrow's midnight.
	rig.clock.Set(day + 22 * 3600 + 1800);
	CHECK(invoke_item(rig, kUiMainViewDay));
	CHECK(invoke_item(rig, kUiMainViewToday));
	CHECK(invoke_item(rig, kUiMainCalendarNew));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgNewEvent) == 4; }));
	CHECK(rig.application->Last(kCalMsgNewEvent, &request));
	CHECK_EQ(request.GetInt64(kCalFieldStart, 0), day + 23 * 3600);
}


TEST(MainWindowSendsTheRequestsToTheApplication)
{
	ShellRig rig;
	CHECK(rig.Make("requests"));
	CHECK(rig.Open());
	CHECK(rig.WaitForEvents(kToday, 2));

	// Open: the store's entry_ref is added.
	BMessage open(kCalMsgOpenEvent);
	open.AddString(kCalFieldUid, "uid-standup");
	CHECK(post(rig, open));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgOpenEvent) == 1; }));
	BMessage request;
	CHECK(rig.application->Last(kCalMsgOpenEvent, &request));
	CHECK_STR_EQ(request.GetString(kCalFieldUid, ""), "uid-standup");
	entry_ref ref;
	CHECK_STATUS(request.FindRef("ref", &ref), B_OK);
	CHECK_STR_EQ(ref.name, "standup.ics");
	// An unknown event goes without a ref.
	BMessage unknown(kCalMsgOpenEvent);
	unknown.AddString(kCalFieldUid, "uid-nothing");
	CHECK(post(rig, unknown));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgOpenEvent) == 2; }));
	CHECK(rig.application->Last(kCalMsgOpenEvent, &request));
	CHECK(!request.HasRef("ref"));

	// A view's new-event request goes as it came.
	BMessage create(kCalMsgNewEvent);
	create.AddInt64(kCalFieldStart, 100);
	create.AddInt64(kCalFieldEnd, 200);
	create.AddBool(kCalFieldAllDay, false);
	CHECK(post(rig, create));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgNewEvent) == 1; }));
	CHECK(rig.application->Last(kCalMsgNewEvent, &request));
	CHECK_EQ(request.GetInt64(kCalFieldStart, 0), 100);

	// The live ghost of a drag shows its target in the status line and
	// goes nowhere; the drop goes to the application.
	BMessage ghost(kCalMsgMoveEvent);
	ghost.AddString(kCalFieldUid, "uid-standup");
	int64 day = kShellNow - (kShellNow % kCalSecondsPerDay);
	ghost.AddInt64(kCalFieldStart, day + 12 * 3600);
	ghost.AddInt64(kCalFieldEnd, day + 13 * 3600);
	ghost.AddBool(kCalFieldAllDay, false);
	ghost.AddBool(kCalFieldCommit, false);
	CHECK(post(rig, ghost));
	WindowState now;
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("date 2026-11-10/2 13:00 – 14:00") == 0);
	CHECK_EQ(rig.application->Count(kCalMsgMoveEvent), 0);
	// Escape: the last ghost message, cancelled, clears it and goes nowhere.
	BMessage cancel(ghost);
	cancel.AddBool(kCalFieldCancelled, true);
	CHECK(post(rig, cancel));
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("13:00") < 0);
	CHECK_EQ(rig.application->Count(kCalMsgMoveEvent), 0);
	ghost.ReplaceBool(kCalFieldCommit, true);
	CHECK(post(rig, ghost));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgMoveEvent) == 1; }));
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("13:00") < 0);

	// The selection's title is in the status line.
	BMessage select(kCalMsgSelection);
	select.AddString(kCalFieldUid, "uid-dentist");
	CHECK(post(rig, select));
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("Dentist") == 0);
	CHECK(rig.Locked([&]() {
		CHECK(rig.window->HasSelection());
		CHECK_STR_EQ(rig.window->Selection().uid.String(), "uid-dentist");
	}));
	CHECK(post(rig, BMessage(kCalMsgSelection)));
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("Dentist") < 0);

	// A view's delete request goes with the ref; its status note goes to
	// the status line.
	BMessage remove(kCalMsgDeleteEvent);
	remove.AddString(kCalFieldUid, "uid-dentist");
	CHECK(post(rig, remove));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgDeleteEvent) == 1; }));
	CHECK(rig.application->Last(kCalMsgDeleteEvent, &request));
	CHECK_STATUS(request.FindRef("ref", &ref), B_OK);
	CHECK_STR_EQ(ref.name, "dentist.ics");
	BMessage note(kCalMsgStatusNote);
	note.AddString(kCalFieldNote, "Repeating events cannot be changed yet");
	CHECK(post(rig, note));
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("Repeating events cannot be changed yet")
		== 0);
	// And the application's answer after a write.
	BMessage hint(kCalMsgStatusHint);
	hint.AddString("text", "The event could not be moved: busy");
	CHECK(post(rig, hint));
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("The event could not be moved: busy") == 0);

	// Quit asks the application.
	CHECK(invoke_item(rig, kUiMainCalendarQuit));
	CHECK(wait_until([&]() {
		return rig.application->Count(B_QUIT_REQUESTED) == 1; }));
}


TEST(MainWindowSidebarTicksHideWithoutAQuery)
{
	ShellRig rig;
	CHECK(rig.Make("ticks"));
	CHECK(rig.Open());
	CHECK(rig.WaitForEvents(kToday, 2));
	int32 fetches = rig.Fetches();

	// The rows: accounts in name order, each with its calendar, all on.
	CHECK(rig.Locked([&]() {
		BOutlineListView* list = rig.window->Sidebar()->CalendarList();
		CHECK_EQ(list->CountItems(), 4);
		const char* texts[4] = { "Home", "Family", "Work", "Team" };
		for (int32 i = 0; i < 4; i++) {
			BListItem* item = list->ItemAt(i);
			CalendarListItem* row = dynamic_cast<CalendarListItem*>(item);
			BStringItem* account = dynamic_cast<BStringItem*>(item);
			if (row != NULL) {
				CHECK_STR_EQ(row->TestRowText().String(), texts[i]);
				CHECK(row->TestRowIsOn());
			} else {
				CHECK(account != NULL);
				CHECK_STR_EQ(account->Text(), texts[i]);
			}
		}
		// Untick Family as the test hook does (TestRowSetOn).
		CalendarListItem* family = dynamic_cast<CalendarListItem*>(
			list->ItemAt(1));
		CHECK(family != NULL);
		CHECK_STATUS(family->TestRowSetOn(list, 1, false), B_OK);
		CHECK(!family->IsOn());
	}));
	CHECK(sync(rig));
	CHECK(rig.WaitForEvents(kToday, 1));
	std::vector<CalEvent> events;
	rig.store->EventsOnDay(kToday, &events);
	CHECK_STR_EQ(events[0].uid.String(), "uid-standup");
	CHECK_EQ(rig.Fetches(), fetches);
	CHECK(!rig.settings.IsEnabled("Home/Family"));
	CalSource source;
	CHECK(rig.sources->FindSource("Home/Family", &source));
	CHECK(!source.enabled);
	// Saved at once, for the Desktop replicants (replicants.md D6).
	CalSettings saved;
	CHECK_STATUS(saved.Load(rig.settingsDir.c_str()), B_OK);
	CHECK(!saved.IsEnabled("Home/Family"));

	// Show only Family: Team goes, Family comes back.
	CHECK(rig.Locked([&]() {
		CHECK_STATUS(rig.window->Sidebar()->ShowOnly("Home/Family"), B_OK);
	}));
	CHECK(sync(rig));
	CHECK(wait_until([&]() {
		std::vector<CalEvent> shown;
		rig.store->EventsOnDay(kToday, &shown);
		return shown.size() == 1 && shown[0].uid == "uid-dentist";
	}));
	CHECK(rig.settings.IsEnabled("Home/Family"));
	CHECK(!rig.settings.IsEnabled("Work/Team"));
	CHECK(rig.Locked([&]() {
		CalendarListItem* team = rig.window->Sidebar()->FindItem("Work/Team");
		CHECK(team != NULL && !team->IsOn());
		CHECK_STATUS(rig.window->Sidebar()->SetCalendarOn("Work/Team", true),
			B_OK);
		CHECK_STATUS(rig.window->Sidebar()->SetCalendarOn("No/Such", true),
			B_NAME_NOT_FOUND);
	}));
	CHECK(sync(rig));
	CHECK(rig.WaitForEvents(kToday, 2));
	CHECK_EQ(rig.Fetches(), fetches);
}


TEST(MainWindowSidebarColoursAndNewCalendars)
{
	ShellRig rig;
	CHECK(rig.Make("colours"));
	CHECK(rig.Open());

	CHECK(rig.Locked([&]() {
		SidebarView* sidebar = rig.window->Sidebar();
		CalendarListItem* team = sidebar->FindItem("Work/Team");
		CHECK(team != NULL);
		CHECK_EQ(team->ColourIndex(),
			CalSettings::DefaultColourIndex("Work/Team"));
		CHECK_STATUS(sidebar->SetColour("Work/Team", 3), B_OK);
		CHECK_EQ(team->ColourIndex(), 3);
		CHECK_STATUS(sidebar->SetColour("Work/Team",
			CalSettings::kColourCount), B_BAD_VALUE);
		CHECK_STATUS(sidebar->SetColour("Work/Nothing", 1),
			B_NAME_NOT_FOUND);
	}));
	CHECK(sync(rig));
	CHECK(rig.settings.HasColourOverride("Work/Team"));
	CHECK_EQ(rig.settings.ColourIndex("Work/Team"), 3);
	// Saved at once, for the Desktop replicants (replicants.md D6).
	CalSettings saved;
	CHECK_STATUS(saved.Load(rig.settingsDir.c_str()), B_OK);
	CHECK_EQ(saved.ColourIndex("Work/Team"), 3);
	CalSource source;
	CHECK(rig.sources->FindSource("Work/Team", &source));
	CHECK_EQ(source.colourIndex, 3);

	CHECK(rig.Locked([&]() {
		CHECK_STATUS(rig.window->Sidebar()->SetColour("Work/Team", -1),
			B_OK);
	}));
	CHECK(sync(rig));
	CHECK(!rig.settings.HasColourOverride("Work/Team"));
	CHECK(rig.sources->FindSource("Work/Team", &source));
	CHECK_EQ(source.colourIndex, -1);

	// A calendar the daemon creates appears without a restart, ticked.
	CHECK_STATUS(rig.sources->StartMonitoring(BMessenger(rig.window)),
		B_OK);
	CHECK(make_calendar(rig.root, "Work", "Projects", "AAMkProjects"));
	CHECK(wait_until([&]() {
		bool found = false;
		rig.Locked([&]() {
			CalendarListItem* item
				= rig.window->Sidebar()->FindItem("Work/Projects");
			found = item != NULL && item->IsOn();
		});
		return found;
	}));
	// An unticked one stays unticked across the rescan.
	CHECK(rig.Locked([&]() {
		CHECK_STATUS(rig.window->Sidebar()->SetCalendarOn("Work/Team",
			false), B_OK);
	}));
	CHECK(sync(rig));
	CHECK(make_calendar(rig.root, "Home", "Garden"));
	CHECK(wait_until([&]() {
		bool found = false;
		rig.Locked([&]() {
			found = rig.window->Sidebar()->FindItem("Home/Garden") != NULL;
		});
		return found;
	}));
	CHECK(rig.Locked([&]() {
		CalendarListItem* team = rig.window->Sidebar()->FindItem("Work/Team");
		CHECK(team != NULL && !team->IsOn());
	}));
	rig.sources->StopMonitoring();
}


TEST(MainWindowSidebarToggle)
{
	ShellRig rig;
	CHECK(rig.Make("toggle"));
	CHECK(rig.Open());
	CHECK(click_button(rig, kUiMainToolbarSidebar));
	WindowState now;
	CHECK(state(rig, &now));
	CHECK(!now.sidebarVisible);
	CHECK(!now.sidebarItemMarked);
	CHECK(rig.Locked([&]() {
		SidebarView* sidebar = rig.window->Sidebar();
		CHECK(sidebar->IsHidden(sidebar));
	}));
	CHECK(invoke_item(rig, kUiMainViewSidebar));
	CHECK(state(rig, &now));
	CHECK(now.sidebarVisible);
	CHECK(now.sidebarItemMarked);
	CHECK(rig.Locked([&]() {
		SidebarView* sidebar = rig.window->Sidebar();
		CHECK(!sidebar->IsHidden(sidebar));
	}));
}


TEST(MainWindowStatusLine)
{
	CHECK_STR_EQ(MainWindow::SyncStatusText(1000, 0).String(),
		"Not synced yet");
	CHECK_STR_EQ(MainWindow::SyncStatusText(1000, 990).String(),
		"Synced just now");
	CHECK_STR_EQ(MainWindow::SyncStatusText(1000, 1000 + 30).String(),
		"Synced just now");
	CHECK_STR_EQ(MainWindow::SyncStatusText(1000, 1000 - 60).String(),
		"Synced 1 minute ago");
	CHECK_STR_EQ(MainWindow::SyncStatusText(10000, 10000 - 150).String(),
		"Synced 2 minutes ago");
	CHECK_STR_EQ(MainWindow::SyncStatusText(10000, 10000 - 3600).String(),
		"Synced 1 hour ago");
	CHECK_STR_EQ(MainWindow::SyncStatusText(1000000, 1000000 - 2 * 86400
		- 5).String(), "Synced 2 days ago");

	ShellRig rig;
	CHECK(rig.Make("status"));
	rig.source->indicesPresent = false;
	CHECK(rig.Open());
	WindowState now;
	// Team was synced an hour ago; the store found the indices missing.
	CHECK(wait_until([&]() {
		return state(rig, &now)
			&& now.status.FindFirst("Searching may be slow") >= 0;
	}));
	CHECK(now.status.FindFirst("Synced 1 hour ago") == 0);
	CHECK(now.status.FindFirst("not synced yet") < 0);

	// No note on how far ahead events are synced.
	CHECK(post(rig, show_date(kToday.AddDays(200))));
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("this far ahead") < 0);

	// Only the local calendar shown: no sync line, no window note.
	CHECK(rig.Locked([&]() {
		CHECK_STATUS(rig.window->Sidebar()->ShowOnly("Home/Family"), B_OK);
	}));
	CHECK(sync(rig));
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("Synced") < 0);
	CHECK(now.status.FindFirst("not synced yet") < 0);
}


// Subscriptions (standalone-calendar.md 9): "Subscriptions…" and "Refresh
// subscriptions" go to the application, the latter enabled only while
// there is a subscription; a subscription's sidebar row has "Refresh now",
// "Edit subscription…" and "Remove subscription…" (no other row has), which
// reach the application with its id; its error is the row's tool tip and
// a failed refresh adds a note to the status line.
TEST(MainWindowSubscriptionItems)
{
	const char* const kId = "6f1c2a9e-3b7d-4e21-9a55-0c8d1e2f3a4b";
	ShellRig rig;
	CHECK(rig.Make("subscriptions"));
	CHECK_STATUS(create_directory((rig.root + "/Subscriptions").c_str(),
		0700), B_OK);
	CHECK(make_calendar(rig.root, "Subscriptions", "Holidays"));
	{
		BNode node((rig.root + "/Subscriptions/Holidays").c_str());
		int32 one = 1;
		int32 failures = 2;
		BString id(kId);
		BString error("Not found (HTTP 404)");
		CHECK(node.WriteAttr(CAL_ATTR_READONLY, B_INT32_TYPE, 0, &one,
			sizeof(one)) == (ssize_t)sizeof(one));
		CHECK_STATUS(node.WriteAttrString(CAL_ATTR_SUBSCRIPTION, &id), B_OK);
		CHECK_STATUS(node.WriteAttrString(CAL_ATTR_SUB_ERROR, &error), B_OK);
		CHECK(node.WriteAttr(CAL_ATTR_SUB_FAILURES, B_INT32_TYPE, 0,
			&failures, sizeof(failures)) == (ssize_t)sizeof(failures));
	}
	CHECK_STATUS(rig.sources->Rescan(), B_OK);
	CHECK(rig.Open());

	bool enabled = true;
	CHECK(rig.Locked([&]() {
		enabled = find_item(rig.window, kUiMainCalendarRefresh)->IsEnabled();
	}));
	CHECK(!enabled);
	BMessage count(kCalMsgSubscriptionsChanged);
	count.AddInt32(kCalSubFieldCount, 1);
	CHECK(post(rig, count));
	CHECK(rig.Locked([&]() {
		enabled = find_item(rig.window, kUiMainCalendarRefresh)->IsEnabled();
	}));
	CHECK(enabled);

	CHECK(invoke_item(rig, kUiMainCalendarSubscriptions));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgSubscriptions) == 1; }));
	CHECK(invoke_item(rig, kUiMainCalendarRefresh));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgRefreshSubscriptions) == 1; }));
	BMessage request;
	CHECK(rig.application->Last(kCalMsgRefreshSubscriptions, &request));
	CHECK(!request.HasString(kCalFieldSubscriptionId));

	// The rows' context menus.
	CHECK(rig.Locked([&]() {
		SidebarView* sidebar = rig.window->Sidebar();
		BPopUpMenu* menu = sidebar->BuildContextMenu("Subscriptions/Holidays");
		CHECK(menu != NULL);
		std::vector<std::string> names;
		item_names(menu, &names);
		const char* const expected[] = { kUiMainSidebarRefresh,
			kUiMainSidebarEdit, kUiMainSidebarRemove };
		for (size_t i = 0; i < 3; i++) {
			CHECK(std::find(names.begin(), names.end(), expected[i])
				!= names.end());
		}
		CHECK_STR_EQ(menu->ItemAt(0)->Label(), "Refresh now");
		// Chosen as the user would.
		static_cast<BInvoker*>(menu->ItemAt(0))->Invoke();
		delete menu;
		menu = sidebar->BuildContextMenu("Home/Family");
		CHECK(menu != NULL);
		names.clear();
		item_names(menu, &names);
		CHECK(std::find(names.begin(), names.end(),
			std::string(kUiMainSidebarRefresh)) == names.end());
		delete menu;
		CHECK_STATUS(sidebar->RefreshNow("Home/Family"), B_NAME_NOT_FOUND);
		CHECK_STR_EQ(sidebar->ToolTipText("Subscriptions/Holidays").String(),
			"Not found (HTTP 404)");
		CHECK_STR_EQ(sidebar->ToolTipText("Home/Family").String(), "");
	}));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgRefreshSubscriptions) == 2; }));
	CHECK(rig.application->Last(kCalMsgRefreshSubscriptions, &request));
	CHECK_STR_EQ(request.GetString(kCalFieldSubscriptionId, ""), kId);

	CHECK(rig.Locked([&]() {
		SidebarView* sidebar = rig.window->Sidebar();
		CHECK_STATUS(sidebar->EditSubscription("Subscriptions/Holidays"),
			B_OK);
		CHECK_STATUS(sidebar->RemoveSubscription("Subscriptions/Holidays"),
			B_OK);
	}));
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgRemoveSubscription) == 1; }));
	CHECK(rig.application->Last(kCalMsgEditSubscription, &request));
	CHECK_STR_EQ(request.GetString(kCalFieldSubscriptionId, ""), kId);
	CHECK(rig.application->Last(kCalMsgRemoveSubscription, &request));
	CHECK_STR_EQ(request.GetString(kCalFieldSubscriptionId, ""), kId);
	CHECK_STR_EQ(request.GetString(kCalFieldSubscriptionName, ""),
		"Holidays");

	WindowState now;
	CHECK(state(rig, &now));
	CHECK(now.status.FindFirst("A subscription could not be refreshed") >= 0);
	count.ReplaceInt32(kCalSubFieldCount, 0);
	CHECK(post(rig, count));
	CHECK(rig.Locked([&]() {
		enabled = find_item(rig.window, kUiMainCalendarRefresh)->IsEnabled();
	}));
	CHECK(!enabled);
}


TEST(MainWindowMiniMonthFollowsTheCursor)
{
	ShellRig rig;
	CHECK(rig.Make("minimonth"));
	CHECK(rig.Open());
	CHECK(rig.WaitForEvents(kToday, 2));
	CHECK(post(rig, BMessage(kCalMsgEventsChanged)));

	BString text;
	CHECK(rig.Locked([&]() {
		text = rig.window->Sidebar()->MiniMonth()->DescribeForTest();
	}));
	// November 2026, today the 10th, the week of Monday 9 shaded, the 10th
	// with a dot; the grid starts on Monday 26 October.
	CHECK(text.FindFirst("month 2026-11 today 2026-11-10 shaded 2026-11-09 "
		"2026-11-16 events 1\n") == 0);
	CHECK(text.FindFirst("cell 2026-10-26 out ") > 0);
	CHECK(text.FindFirst("cell 2026-11-10 in today shaded dot ") > 0);
	CHECK(text.FindFirst("cell 2026-11-09 in shaded ") > 0);
	CHECK(text.FindFirst("cell 2026-11-16 in ") > 0);
	CHECK(text.FindFirst("cell 2026-11-16 in shaded") < 0);

	// A click on the 25th moves the cursor there.
	CHECK(rig.Locked([&]() {
		MiniMonthView* mini = rig.window->Sidebar()->MiniMonth();
		mini->ResizeTo(209, 179);
		BString cells = mini->DescribeForTest();
		int32 at = cells.FindFirst("cell 2026-11-25 in ");
		CHECK(at > 0);
		float x, y, w, h;
		BString line;
		cells.CopyInto(line, at, cells.FindFirst("\n", at) - at);
		CHECK_EQ(sscanf(line.String() + strlen("cell 2026-11-25 in "),
			"%f %f %f %f", &x, &y, &w, &h), 4);
		mini->MouseDown(BPoint(x + w / 2, y + h / 2));
	}));
	CHECK(sync(rig));
	WindowState now;
	CHECK(state(rig, &now));
	CHECK_EQ(date_text(now.cursor), "2026-11-25");

	// The arrows change the month shown, not the cursor.
	CHECK(rig.Locked([&]() {
		rig.window->Sidebar()->MiniMonth()->StepMonth(1);
	}));
	CHECK(sync(rig));
	CHECK(rig.Locked([&]() {
		MiniMonthView* mini = rig.window->Sidebar()->MiniMonth();
		CHECK_EQ(mini->Month(), 12);
		CHECK(mini->DescribeForTest().FindFirst("events 0") > 0);
		CHECK_EQ(date_text(rig.window->Cursor()), "2026-11-25");
	}));

	// The month view shades nothing.
	CHECK(invoke_item(rig, kUiMainViewMonth));
	CHECK(rig.Locked([&]() {
		text = rig.window->Sidebar()->MiniMonth()->DescribeForTest();
	}));
	CHECK(text.FindFirst("month 2026-11 ") == 0);
	CHECK(text.FindFirst("shaded 1970-01-01 1970-01-01") > 0);
}


TEST(MainWindowSettingsPersistAndRestore)
{
	PlainFontSize font(12);	// the expected frame pixels hold at 12pt
	ShellRig rig;
	CHECK(rig.Make("persist"));
	CHECK(rig.Open());
	CHECK(invoke_item(rig, kUiMainViewMonth));
	CHECK(rig.Locked([&]() {
		SidebarView* sidebar = rig.window->Sidebar();
		CHECK_STATUS(sidebar->SetCalendarOn("Home/Family", false), B_OK);
		CHECK_STATUS(sidebar->SetColour("Work/Team", 5), B_OK);
		rig.window->MoveTo(120, 140);
		rig.window->ResizeTo(1023, 711);
	}));
	CHECK(sync(rig));
	CHECK(click_button(rig, kUiMainToolbarSidebar));
	CHECK(rig.Close());
	CHECK(wait_until([&]() {
		return rig.application->Count(kCalMsgMainWindowClosed) == 1; }));

	CalSettings saved;
	CHECK_STATUS(saved.Load(rig.settingsDir.c_str()), B_OK);
	CHECK_EQ(saved.View(), (int32)CAL_VIEW_MONTH);
	CHECK(!saved.SidebarVisible());
	CHECK(!saved.IsEnabled("Home/Family"));
	CHECK(saved.IsEnabled("Work/Team"));
	CHECK_EQ(saved.ColourIndex("Work/Team"), 5);
	CHECK(saved.HasFrame());
	CHECK_EQ(saved.Frame().left, 120.0f);
	CHECK_EQ(saved.Frame().top, 140.0f);
	CHECK_EQ(saved.Frame().Width(), 1023.0f);
	CHECK_EQ(saved.Frame().Height(), 711.0f);

	// A new window over the saved settings starts where the old one ended.
	CHECK_STATUS(rig.settings.Load(rig.settingsDir.c_str()), B_OK);
	CHECK(rig.Open());
	WindowState now;
	CHECK(state(rig, &now));
	CHECK_EQ(now.kind, CAL_VIEW_MONTH);
	CHECK(!now.sidebarVisible);
	CHECK(!now.sidebarItemMarked);
	CHECK(rig.Locked([&]() {
		CHECK_EQ(rig.window->Frame().left, 120.0f);
		CHECK_EQ(rig.window->Frame().Width(), 1023.0f);
		CalendarListItem* family
			= rig.window->Sidebar()->FindItem("Home/Family");
		CHECK(family != NULL && !family->IsOn());
		CalendarListItem* team = rig.window->Sidebar()->FindItem("Work/Team");
		CHECK(team != NULL && team->ColourIndex() == 5);
	}));
	CHECK(rig.WaitForEvents(kToday, 1));

	// The sidebar shown again keeps a width it can save.
	CHECK(click_button(rig, kUiMainToolbarSidebar));
	CHECK(rig.Close());
	CHECK_STATUS(saved.Load(rig.settingsDir.c_str()), B_OK);
	CHECK(saved.SidebarVisible());
	CHECK(saved.SidebarWidth() > 0);
}


TEST(MainWindowWithoutAViewForAKind)
{
	ShellRig rig;
	CHECK(rig.Make("noview"));
	rig.factory.skipYear = true;
	CHECK(rig.Open());
	CHECK_EQ(rig.factory.created, 3);
	CHECK(invoke_item(rig, kUiMainViewYear));
	WindowState now;
	CHECK(state(rig, &now));
	CHECK_EQ(now.kind, CAL_VIEW_YEAR);
	CHECK(now.activeName.IsEmpty());
	CHECK_STR_EQ(now.title.String(), CalPeriodTitle(rig.locale,
		CAL_PERIOD_YEAR, kToday).String());
	// The store holds the year all the same.
	CHECK(wait_until([&]() {
		CalStoreStatus status;
		rig.store->GetStatus(&status);
		int64 from;
		int64 to;
		CalLocalRange(rig.zone, CalDate(2026, 1, 1), CalDate(2027, 1, 1),
			&from, &to);
		return status.loaded && status.from <= from && status.to >= to;
	}));
}
