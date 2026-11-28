/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The controls of the shell on their own (package CA-6): the segmented
// control, the calendar colours and rows, the mini month and the
// application's options.


#include <Bitmap.h>
#include <InterfaceDefs.h>
#include <Window.h>

#include <HaikuCalendar/BuildConfig.h>

#include "UnitTest.h"

#include "ShellSupport.h"
#include "../../../src/calendar/CalendarApp.h"
#include "../../../src/calendar/ui/CalendarListItem.h"
#include "../../../src/calendar/ui/MiniMonthView.h"
#include "../../../src/calendar/ui/SegmentedControl.h"


namespace {


// A window that holds one view, run without Show().
BWindow*
host(BView* view)
{
	BWindow* window = new BWindow(BRect(0, 0, 399, 299), "host",
		B_TITLED_WINDOW, 0);
	window->AddChild(view);
	window->Run();
	return window;
}


void
quit(BWindow* window)
{
	if (window->Lock())
		window->Quit();
}


bool
same_colour(rgb_color a, uint8 red, uint8 green, uint8 blue)
{
	if (a.red != red || a.green != green || a.blue != blue) {
		fprintf(stderr, "colour %d %d %d, expected %d %d %d\n", a.red,
			a.green, a.blue, red, green, blue);
		return false;
	}
	return a.alpha == 255;
}


}	// namespace


// A segment with an icon draws the icon, is square at the icon's size and
// has its label as a tool tip; one without draws its label and has none.
TEST(SegmentedControlIcons)
{
	SegmentedControl* control = new SegmentedControl("test.icons", NULL);
	BBitmap* icon = new BBitmap(BRect(0, 0, 23, 23), B_RGBA32);
	control->AddSegment("A", icon);
	control->AddSegment("B", new BBitmap(BRect(0, 0, 23, 23), B_RGBA32));
	BSize size = control->PreferredSize();
	CHECK(size.height >= 24);
	CHECK_EQ(size.width, 2 * size.height);
	BWindow* window = host(control);
	CHECK(window->Lock());
	control->ResizeTo(size.width, size.height);
	BToolTip* tip = NULL;
	CHECK(control->GetToolTipAt(BPoint(2, 2), &tip));
	CHECK(tip != NULL);
	CHECK(control->ToolTip() == tip);
	tip = NULL;
	CHECK(!control->GetToolTipAt(BPoint(size.width + 5, 2), &tip));
	CHECK_STR_EQ(control->Label(), "A");
	window->Unlock();
	quit(window);

	SegmentedControl* plain = new SegmentedControl("test.plain", NULL);
	plain->AddSegment("A");
	window = host(plain);
	CHECK(window->Lock());
	plain->ResizeTo(99, 19);
	CHECK(!plain->GetToolTipAt(BPoint(2, 2), &tip));
	window->Unlock();
	quit(window);
}


TEST(SegmentedControlSegments)
{
	ShellRecorder* recorder = new ShellRecorder();
	recorder->Run();
	SegmentedControl* control = new SegmentedControl("test.segments",
		new BMessage('sgmt'));
	CHECK_EQ(control->CountSegments(), 0);
	control->SetValue(3);
	CHECK_EQ(control->Value(), 0);
	control->AddSegment("A");
	control->AddSegment("B");
	control->AddSegment("C");
	CHECK_EQ(control->CountSegments(), 3);
	CHECK_STR_EQ(control->SegmentLabel(1), "B");
	CHECK(control->SegmentLabel(3) == NULL);
	CHECK_STR_EQ(control->Label(), "A");
	control->SetValue(7);
	CHECK_EQ(control->Value(), 2);
	CHECK_STR_EQ(control->Label(), "C");
	control->SetValue(-1);
	CHECK_EQ(control->Value(), 0);

	BWindow* window = host(control);
	CHECK(window->Lock());
	control->SetTarget(BMessenger(recorder));
	control->ResizeTo(299, 19);
	// Three equal segments that share their edge columns.
	CHECK_EQ(control->SegmentFrame(0).left, 0.0f);
	CHECK_EQ(control->SegmentFrame(0).right, 100.0f);
	CHECK_EQ(control->SegmentFrame(1).left, 100.0f);
	CHECK_EQ(control->SegmentFrame(2).right, 299.0f);
	CHECK_EQ(control->SegmentAt(BPoint(5, 5)), 0);
	CHECK_EQ(control->SegmentAt(BPoint(100, 5)), 1);
	CHECK_EQ(control->SegmentAt(BPoint(299, 5)), 2);
	CHECK_EQ(control->SegmentAt(BPoint(300, 5)), -1);
	CHECK(!control->SegmentFrame(3).IsValid());

	// A click turns a segment on and invokes; the one already on does not.
	control->MouseDown(BPoint(150, 5));
	CHECK_EQ(control->Value(), 1);
	control->MouseDown(BPoint(150, 5));
	// The keys move one segment and stop at the ends.
	char right = B_RIGHT_ARROW;
	char left = B_LEFT_ARROW;
	control->KeyDown(&right, 1);
	CHECK_EQ(control->Value(), 2);
	control->KeyDown(&right, 1);
	control->KeyDown(&left, 1);
	control->KeyDown(&left, 1);
	CHECK_EQ(control->Value(), 0);
	control->KeyDown(&left, 1);
	// Disabled, it takes nothing.
	control->SetEnabled(false);
	control->MouseDown(BPoint(250, 5));
	CHECK_EQ(control->Value(), 0);
	control->SetEnabled(true);
	// SetValue does not invoke.
	control->SetValue(2);

	float width;
	float height;
	control->GetPreferredSize(&width, &height);
	CHECK(width >= 3 * control->StringWidth("A"));
	CHECK(height > 0);
	CHECK_EQ(control->MinSize().width, width);
	window->Unlock();

	CHECK(wait_until([&]() { return recorder->Count('sgmt') == 4; }));
	std::vector<BMessage> messages = recorder->Messages();
	int32 values[4] = { 1, 2, 1, 0 };
	int32 seen = 0;
	for (size_t i = 0; i < messages.size(); i++) {
		if (messages[i].what != 'sgmt')
			continue;
		CHECK_EQ(messages[i].GetInt32("be:value", -1), values[seen]);
		seen++;
	}
	quit(window);
	if (recorder->Lock())
		recorder->Quit();
}


TEST(CalendarColoursFollowTheFormula)
{
	CHECK(same_colour(CalHsvColour(0, 1, 1), 255, 0, 0));
	CHECK(same_colour(CalHsvColour(120, 1, 1), 0, 255, 0));
	CHECK(same_colour(CalHsvColour(240, 1, 1), 0, 0, 255));
	CHECK(same_colour(CalHsvColour(-120, 1, 1), 0, 0, 255));
	CHECK(same_colour(CalHsvColour(60, 1, 0.5f), 128, 128, 0));
	CHECK(same_colour(CalHsvColour(200, 0, 0.85f), 217, 217, 217));
	// Index 0 is hue 0: fill 0.55/0.85, stripe 0.70/0.60.
	CHECK(same_colour(CalCalendarFillColour(0), 217, 98, 98));
	CHECK(same_colour(CalCalendarStripeColour(0), 153, 46, 46));
	// Indices wrap at the palette's size.
	rgb_color a = CalCalendarFillColour(1);
	rgb_color b = CalCalendarFillColour(1 + CalSettings::kColourCount);
	rgb_color c = CalCalendarFillColour(1 - CalSettings::kColourCount);
	CHECK(a == b && a == c);
	CHECK_EQ(kCalColourCount, (int32)12);
	CHECK_EQ(CalSettings::kColourCount, kCalColourCount);
	// The hue steps by 360 / 12: index 4 is 120 degrees (green).
	CHECK(same_colour(CalCalendarFillColour(4), 98, 217, 98));
	// The automatic index is the settings' and the chosen one wins.
	CHECK_EQ(CalColourIndex("Work/Team", -1), (int32)8);
	CHECK_EQ(CalColourIndex("Work/Team", -1),
		CalSettings::DefaultColourIndex("Work/Team"));
	CHECK_EQ(CalColourIndex("Work/Team", 6), (int32)6);
	// The chip rule: a lighter fill on a light page, a darker one on a dark
	// page, and text that stands out from it.
	rgb_color light = make_color(216, 216, 216);
	rgb_color dark = make_color(40, 40, 48);
	CHECK(!CalIsDark(light));
	CHECK(CalIsDark(dark));
	rgb_color base = CalCalendarFillColour(0);
	rgb_color onLight = CalChipFillColour(base, light);
	rgb_color onDark = CalChipFillColour(base, dark);
	CHECK(onLight.green > base.green);
	CHECK(onDark.red < base.red);
	rgb_color black = make_color(0, 0, 0);
	rgb_color white = make_color(255, 255, 255);
	CHECK(CalChipTextColour(onLight, black) == black);
	CHECK(CalChipTextColour(onDark, white) == white);
	rgb_color forced = CalChipTextColour(onLight, white);
	CHECK(CalBrightness(onLight) - CalBrightness(forced) >= 100);
	for (int32 i = 0; i < kCalColourCount; i++) {
		rgb_color fill = CalChipFillColour(CalCalendarFillColour(i), light);
		rgb_color text = CalChipTextColour(fill, white);
		int32 difference = CalBrightness(fill) - CalBrightness(text);
		CHECK(difference >= 100 || difference <= -100);
	}

	// Every index is its own colour.
	for (int32 i = 0; i < CalSettings::kColourCount; i++) {
		for (int32 j = i + 1; j < CalSettings::kColourCount; j++)
			CHECK(CalCalendarFillColour(i) != CalCalendarFillColour(j));
	}
}


TEST(CalendarListItemRow)
{
	CalSource source;
	source.key = "Work/Team";
	source.accountName = "Work";
	source.calendarName = "Team";
	source.enabled = true;
	source.colourIndex = -1;
	CalendarListItem item(source);
	CHECK_STR_EQ(item.Key().String(), "Work/Team");
	CHECK_STR_EQ(item.TestRowText().String(), "Team");
	CHECK(item.TestRowIsOn());
	CHECK_EQ(item.ColourIndex(), CalSettings::DefaultColourIndex("Work/Team"));
	source.colourIndex = 4;
	source.enabled = false;
	item.SetSource(source);
	CHECK_EQ(item.ColourIndex(), 4);
	CHECK(!item.IsOn());
	CHECK(!item.LastFrame().IsValid());
	// The check box sits at the left, centred in the row.
	BRect box = item.CheckBoxFrame(BRect(10, 20, 209, 39));
	CHECK_EQ(box.left, 12.0f);
	CHECK(box.top >= 20 && box.bottom <= 39);
	// A row outside a sidebar cannot be set by the hook.
	CHECK_STATUS(item.TestRowSetOn(NULL, 0, true), B_NOT_SUPPORTED);
}


TEST(MiniMonthViewGrid)
{
	ShellLocale locale;
	ShellRecorder* recorder = new ShellRecorder();
	recorder->Run();
	MiniMonthView* mini = new MiniMonthView("test.mini");
	mini->SetLocale(&locale);
	mini->SetMonth(2026, 2);
	mini->SetToday(CalDate(2026, 2, 14));
	mini->SetShaded(CalDate(2026, 2, 9), CalDate(2026, 2, 16));
	CalDaySet days;
	days.insert(CalDate(2026, 2, 3).DayNumber());
	days.insert(CalDate(2026, 3, 2).DayNumber());
	mini->SetEventDays(days);
	BWindow* window = host(mini);
	CHECK(window->Lock());
	mini->SetTarget(BMessenger(recorder));
	mini->ResizeTo(209, 179);

	CalDate first;
	CalDate end;
	mini->GetShownDays(&first, &end);
	// February 2026 starts on a Sunday; with Monday first the grid starts
	// on Monday 26 January and always shows six weeks.
	CHECK_EQ(date_text(first), "2026-01-26");
	CHECK_EQ(date_text(end), "2026-03-09");
	BString text = mini->DescribeForTest();
	CHECK(text.FindFirst("month 2026-02 today 2026-02-14 shaded 2026-02-09 "
		"2026-02-16 events 2\n") == 0);
	CHECK(text.FindFirst("cell 2026-01-26 out ") > 0);
	CHECK(text.FindFirst("cell 2026-02-03 in dot ") > 0);
	CHECK(text.FindFirst("cell 2026-02-14 in today shaded ") > 0);
	CHECK(text.FindFirst("cell 2026-03-02 out dot ") > 0);
	CHECK(text.FindFirst("cell 2026-03-08 out ") > 0);
	CHECK(text.FindFirst("cell 2026-03-09 ") < 0);
	int32 cells = 0;
	for (int32 at = 0; (at = text.FindFirst("\ncell ", at)) >= 0; at++)
		cells++;
	CHECK_EQ(cells, 42);
	CHECK(mini->MinSize().height > 0);
	CHECK_EQ(mini->MinSize().height, mini->MaxSize().height);

	// The wheel and the arrows change the month and report it.
	BMessage wheel(B_MOUSE_WHEEL_CHANGED);
	wheel.AddFloat("be:wheel_delta_y", 1);
	mini->MessageReceived(&wheel);
	CHECK_EQ(mini->Month(), 3);
	wheel.ReplaceFloat("be:wheel_delta_y", -1);
	mini->MessageReceived(&wheel);
	mini->MessageReceived(&wheel);
	CHECK_EQ(mini->Month(), 1);
	CHECK_EQ(mini->Year(), 2026);
	mini->StepMonth(-1);
	CHECK_EQ(mini->Year(), 2025);
	CHECK_EQ(mini->Month(), 12);
	// The title's left end is the previous arrow.
	mini->MouseDown(BPoint(3, 3));
	CHECK_EQ(mini->Month(), 11);
	mini->MouseDown(BPoint(206, 3));
	CHECK_EQ(mini->Month(), 12);
	window->Unlock();
	CHECK(wait_until([&]() {
		return recorder->Count(kMiniMonthMsgMonthChanged) == 6; }));
	BMessage changed;
	CHECK(recorder->Last(kMiniMonthMsgMonthChanged, &changed));
	CHECK_EQ(changed.GetInt32("year", 0), 2025);
	CHECK_EQ(changed.GetInt32("month", 0), 12);
	CHECK_EQ(recorder->Count(kCalMsgShowDate), 0);
	quit(window);
	if (recorder->Lock())
		recorder->Quit();
}


TEST(CalendarAppOptions)
{
	CalendarOptions options;
	const char* plain[] = { "Calendar" };
	CHECK_STATUS(CalendarApp::ParseOptions(1, plain, &options), B_OK);
	CHECK(!options.testHook);
	CHECK(!options.hasNow);
	CHECK_STR_EQ(options.syncSignature.String(), kCalSyncSignature);

	const char* all[] = { "Calendar", "--test-hook",
		"--calendar-root", "/tmp/cal", "--settings-dir", "/tmp/set",
		"--now", "2026-11-10T10:20:00Z", "--zone", "+01:30",
		"--sync", "application/x-vnd.test-sync", "invite.ics" };
	CalendarOptions parsed;
	CHECK_STATUS(CalendarApp::ParseOptions(13, all, &parsed), B_OK);
	CHECK_STR_EQ(parsed.syncSignature.String(), "application/x-vnd.test-sync");
	CHECK(parsed.testHook);
	CHECK_STR_EQ(parsed.calendarRoot.String(), "/tmp/cal");
	CHECK_STR_EQ(parsed.settingsDir.String(), "/tmp/set");
	CHECK(parsed.hasNow);
	CHECK_EQ(parsed.now, kShellNow);
	CHECK_STR_EQ(parsed.zone.String(), "+01:30");

	struct Bad {
		int32		argc;
		const char*	argv[3];
	} const bad[] = {
		{ 2, { "x", "--bogus" } },
		{ 3, { "x", "--daemon", "application/x-test" } },
		{ 2, { "x", "--sync" } },
		{ 3, { "x", "--sync", "" } },
		{ 2, { "x", "--calendar-root" } },
		{ 3, { "x", "--calendar-root", "" } },
		{ 3, { "x", "--calendar-root", "relative/dir" } },
		{ 3, { "x", "--settings-dir", "relative" } },
		{ 3, { "x", "--now", "2026-11-10 10:20:00Z" } },
		{ 3, { "x", "--now", "2026-02-30T10:20:00Z" } },
		{ 3, { "x", "--zone", "+25:00" } },
		{ 3, { "x", "--zone", "Nowhere/Else" } }
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		CalendarOptions rejected;
		status_t status = CalendarApp::ParseOptions(bad[i].argc, bad[i].argv,
			&rejected);
		if (status != B_BAD_VALUE)
			fprintf(stderr, "accepted case %d\n", (int)i);
		CHECK_STATUS(status, B_BAD_VALUE);
	}

	int64 utc = 0;
	CHECK_STATUS(CalendarApp::ParseTime("1970-01-01T00:00:00Z", &utc), B_OK);
	CHECK_EQ(utc, 0);
	CHECK_STATUS(CalendarApp::ParseTime("2026-11-10T10:20:00Z", &utc), B_OK);
	CHECK_EQ(utc, kShellNow);
	const char* const times[] = { "", "2026-11-10T10:20:00", "2026-11-10T10:"
		"20:00Z ", "2026-11-1OT10:20:00Z", "2026-13-10T10:20:00Z",
		"2026-11-10T24:00:00Z", "+026-11-10T10:20:00Z",
		"2026-11-10t10:20:00Z" };
	for (size_t i = 0; i < sizeof(times) / sizeof(times[0]); i++) {
		if (CalendarApp::ParseTime(times[i], &utc) != B_BAD_VALUE)
			fprintf(stderr, "accepted time '%s'\n", times[i]);
		CHECK_STATUS(CalendarApp::ParseTime(times[i], &utc), B_BAD_VALUE);
	}

	CalZone* zone = NULL;
	CHECK_STATUS(CalendarApp::MakeZone("-05:00", &zone), B_OK);
	CHECK_EQ(zone->ToLocal(kShellNow).hour, 5);
	delete zone;
	zone = NULL;
	CHECK_STATUS(CalendarApp::MakeZone("+00:00", &zone), B_OK);
	CHECK_EQ(zone->ToLocal(kShellNow).hour, 10);
	delete zone;
	zone = NULL;
	// A zone of the kit's table: Berlin is UTC+1 in November.
	CHECK_STATUS(CalendarApp::MakeZone("Europe/Berlin", &zone), B_OK);
	CHECK_EQ(zone->ToLocal(kShellNow).hour, 11);
	delete zone;
	zone = NULL;
	CHECK_STATUS(CalendarApp::MakeZone("", &zone), B_OK);
	CHECK(dynamic_cast<CalSystemZone*>(zone) != NULL);
	delete zone;
	zone = NULL;
	const char* const zones[] = { "+1:00", "+01:60", "01:00", "+18:01",
		"+01-00", "Mars/Olympus" };
	for (size_t i = 0; i < sizeof(zones) / sizeof(zones[0]); i++) {
		CHECK_STATUS(CalendarApp::MakeZone(zones[i], &zone), B_BAD_VALUE);
		CHECK(zone == NULL);
	}
}
