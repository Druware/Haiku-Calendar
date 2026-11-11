/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The test hook's protocol on the Calendar's main window, in-process
// (design D18): the Settings application's SettingsTestHook, compiled
// unchanged into the Calendar, lists the window, dumps its named controls
// and menu items, clicks, sets a calendar row's check box and waits.


#include "UnitTest.h"

#include "ShellSupport.h"
#include "../../../src/preferences/SettingsTestHook.h"


namespace {


BMessage
request(const char* command, const char* window = NULL,
	const char* control = NULL)
{
	BMessage message(kSettingsTestCommand);
	message.AddString("command", command);
	if (window != NULL)
		message.AddString("window", window);
	if (control != NULL)
		message.AddString("control", control);
	return message;
}


status_t
run(SettingsTestHook& hook, BMessage message, BMessage* reply)
{
	reply->MakeEmpty();
	return hook.Handle(&message, reply);
}


bool
find_control(const BMessage& dump, const char* name, BMessage* control)
{
	BMessage entry;
	for (int32 i = 0; dump.FindMessage("control", i, &entry) == B_OK; i++) {
		if (strcmp(entry.GetString("name", ""), name) == 0) {
			*control = entry;
			return true;
		}
	}
	return false;
}


}	// namespace


TEST(TestHookDrivesTheMainWindow)
{
	ShellRig rig;
	CHECK(rig.Make("hook"));
	CHECK(rig.Open());
	CHECK(rig.WaitForEvents(CalDate(2026, 11, 10), 2));
	SettingsTestHook hook;
	BMessage reply;

	CHECK_STATUS(run(hook, request("windows"), &reply), B_OK);
	bool listed = false;
	BMessage window;
	for (int32 i = 0; reply.FindMessage("window", i, &window) == B_OK; i++) {
		if (strcmp(window.GetString("name", ""), kUiWindowMain) == 0) {
			listed = true;
			CHECK_STR_EQ(window.GetString("title", ""), "Calendar");
		}
	}
	CHECK(listed);

	BMessage dump;
	CHECK_STATUS(run(hook, request("dump", kUiWindowMain), &dump), B_OK);
	BMessage control;
	CHECK(find_control(dump, kUiMainToolbarTitle, &control));
	CHECK_STR_EQ(control.GetString("kind", ""), "label");
	CHECK_STR_EQ(control.GetString("text", ""), CalPeriodTitle(rig.locale,
		CAL_PERIOD_WEEK, CalDate(2026, 11, 10)).String());
	CHECK(find_control(dump, kUiMainToolbarViews, &control));
	CHECK_STR_EQ(control.GetString("kind", ""), "button");
	CHECK_STR_EQ(control.GetString("text", ""), "Week");
	CHECK(find_control(dump, kUiMainToolbarPrevious, &control));
	CHECK(control.GetBool("tooltip", false));
	CHECK(find_control(dump, kUiMainToolbarSearch, &control));
	CHECK_STR_EQ(control.GetString("kind", ""), "text");
	CHECK(find_control(dump, kUiMainViewMonth, &control));
	CHECK_STR_EQ(control.GetString("kind", ""), "menu");
	CHECK(!control.GetBool("on", true));
	CHECK(find_control(dump, kUiMainSidebarCalendars, &control));
	CHECK_STR_EQ(control.GetString("kind", ""), "list");
	BMessage row;
	CHECK_STATUS(control.FindMessage("row", 1, &row), B_OK);
	CHECK_STR_EQ(row.GetString("text", ""), "Family");
	CHECK(row.GetBool("on", false));
	CHECK(find_control(dump, kUiMainStatus, &control));
	CHECK(find_control(dump, kUiMainCalendarSync, &control));
	CHECK(control.GetBool("enabled", false));

	// A menu item switches the view; the title follows.
	CHECK_STATUS(run(hook, request("click", kUiWindowMain,
		kUiMainViewMonth), &reply), B_OK);
	BMessage wait = request("wait", kUiWindowMain, kUiMainToolbarViews);
	BString until("text-contains:Month");
	wait.AddString("until", until);
	CHECK_STATUS(run(hook, wait, &reply), B_OK);
	CHECK_STATUS(run(hook, request("dump", kUiWindowMain), &dump), B_OK);
	CHECK(find_control(dump, kUiMainViewMonth, &control));
	CHECK(control.GetBool("on", false));
	CHECK(find_control(dump, kUiMainToolbarTitle, &control));
	CHECK_STR_EQ(control.GetString("text", ""), CalPeriodTitle(rig.locale,
		CAL_PERIOD_MONTH, CalDate(2026, 11, 10)).String());

	// The toolbar's next button.
	CHECK_STATUS(run(hook, request("click", kUiWindowMain,
		kUiMainToolbarNext), &reply), B_OK);
	BMessage waitTitle = request("wait", kUiWindowMain, kUiMainToolbarTitle);
	BString december("text-contains:");
	december << CalPeriodTitle(rig.locale, CAL_PERIOD_MONTH,
		CalDate(2026, 12, 10));
	waitTitle.AddString("until", december);
	CHECK_STATUS(run(hook, waitTitle, &reply), B_OK);

	// A calendar row's check box: Family off hides its event.
	BMessage set = request("set", kUiWindowMain, kUiMainSidebarCalendars);
	set.AddInt32("index", 1);
	set.AddBool("on", false);
	CHECK_STATUS(run(hook, set, &reply), B_OK);
	CHECK(rig.WaitForEvents(CalDate(2026, 11, 10), 1));
	CHECK(!rig.settings.IsEnabled("Home/Family"));
	CHECK_STATUS(run(hook, request("dump", kUiWindowMain), &dump), B_OK);
	CHECK(find_control(dump, kUiMainSidebarCalendars, &control));
	CHECK_STATUS(control.FindMessage("row", 1, &row), B_OK);
	CHECK(!row.GetBool("on", true));
	// An account row has no check box.
	set.ReplaceInt32("index", 0);
	CHECK_STATUS(run(hook, set, &reply), B_NOT_SUPPORTED);

	// Errors.
	CHECK_STATUS(run(hook, request("click", kUiWindowMain,
		"main.nothing"), &reply), B_NAME_NOT_FOUND);
	CHECK_STATUS(run(hook, request("dump", "nowindow"), &reply),
		B_ENTRY_NOT_FOUND);
	// With the sidebar hidden its controls are not visible to the hook.
	CHECK_STATUS(run(hook, request("click", kUiWindowMain,
		kUiMainToolbarSidebar), &reply), B_OK);
	BMessage hidden = request("wait", kUiWindowMain, kUiMainViewSidebar);
	hidden.AddString("until", "visible");
	CHECK_STATUS(run(hook, hidden, &reply), B_OK);
	CHECK(wait_until([&]() {
		BMessage again;
		BMessage entry;
		return run(hook, request("dump", kUiWindowMain), &again) == B_OK
			&& find_control(again, kUiMainSidebarCalendars, &entry)
			&& !entry.GetBool("visible", true);
	}));
	set.ReplaceInt32("index", 1);
	set.ReplaceBool("on", true);
	CHECK_STATUS(run(hook, set, &reply), B_NOT_ALLOWED);
}
