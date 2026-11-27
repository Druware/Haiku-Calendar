/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The subscription windows in-process (standalone-calendar.md 9, phase 8):
// layout at two font sizes and the names; add (the settings file written,
// the colour set, the sync program told to reload, the main window told
// the count); what the dialog refuses (no name, a bad address, a duplicate
// name) and what the cal:io handler refuses; edit with a rename (the
// colour and tick re-keyed); remove after the question; Refresh now with
// the id, and the hints when the sync program does not know the id or is
// not running; the rows' state from the mirror directories' attributes
// (the Holidays fixture); and U8 (section 14): the attribute writes of a
// refresh reach the open window through the node monitor, timed.


#include <functional>

#include <Application.h>
#include <Autolock.h>
#include <Directory.h>
#include <File.h>
#include <ListView.h>
#include <Node.h>

#include <HaikuCalendar/PimFiles.h>
#include <HaikuCalendar/SyncProtocol.h>

#include "SubsSupport.h"
#include "../../../src/calendar/MainWindow.h"
#include "UnitTest.h"


namespace {


bool
select_row(SubscriptionsWindow* window, int32 index)
{
	bool selected = false;
	with_lock(window, [&]() {
		BListView* list = dynamic_cast<BListView*>(
			window->FindView(kUiSubscriptionsList));
		if (list != NULL && index < list->CountItems()) {
			list->Select(index);
			selected = true;
		}
	});
	return selected && subs_sync(window);
}


// Until the list window shows rows that satisfy condition.
template<typename Condition>
bool
wait_rows(SubscriptionsWindow* window, Condition condition,
	bigtime_t timeout = 5000000)
{
	return wait_until([&]() { return condition(subs_rows(window)); },
		timeout);
}


const char* const kListNames[] = { kUiSubscriptionsList, kUiSubscriptionsHint,
	kUiSubscriptionsAdd, kUiSubscriptionsEdit, kUiSubscriptionsRemove,
	kUiSubscriptionsRefresh, kUiSubscriptionsClose };
const char* const kEditorNames[] = { kUiSubscriptionName,
	kUiSubscriptionAddress, kUiSubscriptionInterval, kUiSubscriptionColour,
	kUiSubscriptionError, kUiSubscriptionCancel, kUiSubscriptionSave };


int32
count_name(const std::vector<std::string>& names, const char* name)
{
	int32 count = 0;
	for (size_t i = 0; i < names.size(); i++)
		count += names[i] == name;
	return count;
}


}	// namespace


TEST(SubscriptionWindowsLayOutAtFontSizes)
{
	const float sizes[] = { 9, 20 };
	for (size_t s = 0; s < 2; s++) {
		SubsPlainFontSize font(sizes[s]);
		SubsRig rig;
		CHECK(rig.Make("layout"));
		BString id = rig.AddSubscription("Holidays",
			"https://example.com/holidays.ics");
		CHECK(!id.IsEmpty());
		SubscriptionsWindow* list = rig.OpenList();
		SubscriptionEditWindow* fresh = rig.OpenEditor(NULL);
		SubscriptionEditWindow* existing = rig.OpenEditor(id.String());
		BWindow* windows[] = { list, fresh, existing };
		for (int32 w = 0; w < 3; w++) {
			std::vector<std::string> bad;
			std::vector<std::string> names;
			subs_layout(windows[w], &bad, &names);
			for (size_t i = 0; i < bad.size(); i++)
				printf("    size %.0f, %s: %s\n", sizes[s],
					windows[w]->Name(), bad[i].c_str());
			CHECK(bad.empty());
			const char* const* expected = w == 0 ? kListNames : kEditorNames;
			for (size_t i = 0; i < 7; i++) {
				// A text control and a menu field name their inner view
				// too; the control itself is there once at least.
				if (count_name(names, expected[i]) < 1)
					printf("    %s missing\n", expected[i]);
				CHECK(count_name(names, expected[i]) >= 1);
			}
		}
		CHECK_STR_EQ(list->Name(), kUiWindowSubscriptions);
		CHECK_STR_EQ(list->Title(), "Subscriptions");
		CHECK_STR_EQ(fresh->Name(), kUiWindowSubscription);
		CHECK_STR_EQ(fresh->Title(), "New subscription");
		CHECK_STR_EQ(existing->Title(), "Edit subscription");
	}
}


TEST(SubscriptionAddWritesTheListAndTheColour)
{
	SubsRig rig;
	CHECK(rig.Make("add"));
	SubscriptionsWindow* list = rig.OpenList();
	CHECK(subs_rows(list).empty());
	CHECK(subs_enabled(list, kUiSubscriptionsAdd));
	CHECK(!subs_enabled(list, kUiSubscriptionsEdit));

	SubscriptionEditWindow* editor = rig.OpenEditor(NULL, BMessenger(list));
	CHECK(subs_state(editor) == kSubscriptionEditReady);
	// The defaults.
	CHECK_STR_EQ(subs_marked(editor, kUiSubscriptionInterval).String(),
		"1 hour");
	CHECK_STR_EQ(subs_marked(editor, kUiSubscriptionColour).String(),
		"Automatic");
	subs_set_text(editor, kUiSubscriptionName, "  Holidays ");
	subs_set_text(editor, kUiSubscriptionAddress,
		"webcal://example.com/holidays.ics");
	CHECK(subs_choose(editor, kUiSubscriptionInterval, kCalSubFieldInterval,
		6 * 3600));
	CHECK(subs_choose(editor, kUiSubscriptionColour, kCalSubFieldColour, 3));
	CHECK(subs_click(editor, kUiSubscriptionSave));
	CHECK(subs_wait_closed(editor));

	CalSubscriptions saved;
	CHECK_STATUS(rig.LoadList(&saved), B_OK);
	CHECK_EQ(saved.Count(), (int32)1);
	const CalSubscription* subscription = saved.At(0);
	CHECK(subscription != NULL);
	CHECK_STR_EQ(subscription->name.String(), "Holidays");
	CHECK_STR_EQ(subscription->type.String(), "ical");
	// As typed: the add-on normalises it.
	CHECK_STR_EQ(subscription->settings.GetString("url", ""),
		"webcal://example.com/holidays.ics");
	CHECK_EQ(subscription->interval, (int32)(6 * 3600));
	{
		BAutolock _(rig.settingsLock);
		CHECK(rig.settings.HasColourOverride("Subscriptions/Holidays"));
		CHECK_EQ(rig.settings.ColourIndex("Subscriptions/Holidays"), 3);
	}
	CHECK(wait_until([&]() {
		return rig.server->Count(kCalSyncMsgReload) == 1; }));
	BMessage count;
	CHECK(wait_until([&]() {
		return rig.main->Last(kCalMsgSubscriptionsChanged, &count); }));
	CHECK_EQ(count.GetInt32(kCalSubFieldCount, -1), (int32)1);
	// The list window got the reply: a row, no mirror yet.
	CHECK(wait_rows(list, [](const std::vector<BString>& rows) {
		return rows.size() == 1; }));
	CHECK_STR_EQ(subs_rows(list)[0].String(),
		"Holidays · every 6 hours · Not refreshed yet");
	CHECK(!subs_visible(list, kUiSubscriptionsHint));
	// The file is the user's only (it holds the address).
	CHECK(!path_exists(rig.settingsDir + "/.subscriptions.settings.tmp"));
}


TEST(SubscriptionDialogRefusesWhatItCanCheck)
{
	SubsRig rig;
	CHECK(rig.Make("refuse"));
	CHECK(!rig.AddSubscription("Holidays", "https://example.com/h.ics")
		.IsEmpty());
	SubscriptionEditWindow* editor = rig.OpenEditor(NULL);
	CHECK(subs_state(editor) == kSubscriptionEditReady);
	CHECK(!subs_visible(editor, kUiSubscriptionError));

	struct Case {
		const char*	name;
		const char*	address;
		const char*	error;
	} const cases[] = {
		{ "  ", "https://example.com/x.ics",
			"Enter a name for the subscription." },
		{ "Sports", "", "Enter the address of the calendar." },
		{ "Sports", "ftp://secret-token@example.com/x.ics",
			"The address must start with https://, http://, webcal:// or a "
			"file path" },
		{ "Sports", "https://user:pw@example.com/x.ics",
			"The address must not contain a user name or password" },
		{ "Sports", "calendar.ics",
			"The address must start with https://, http://, webcal:// or a "
			"file path" },
		// The directory name, ignoring case.
		{ "holidays", "https://example.com/x.ics",
			"Another subscription has this name." }
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		subs_set_text(editor, kUiSubscriptionName, cases[i].name);
		subs_set_text(editor, kUiSubscriptionAddress, cases[i].address);
		CHECK(subs_click(editor, kUiSubscriptionSave));
		CHECK(subs_sync(editor));
		CHECK(subs_visible(editor, kUiSubscriptionError));
		BString error = subs_text(editor, kUiSubscriptionError);
		if (error != cases[i].error)
			printf("    case %d: %s\n", (int)i, error.String());
		CHECK_STR_EQ(error.String(), cases[i].error);
		// Never the address or a part of it.
		CHECK(error.FindFirst("secret-token") < 0);
		CHECK(subs_state(editor) == kSubscriptionEditReady);
	}
	CalSubscriptions saved;
	CHECK_STATUS(rig.LoadList(&saved), B_OK);
	CHECK_EQ(saved.Count(), (int32)1);
	CHECK_EQ(rig.server->Count(kCalSyncMsgReload), (int32)0);

	// The handler checks again (a stale dialog, a second window).
	BMessage request(kCalSubIoAdd);
	request.AddString(kCalSubFieldName, "HOLIDAYS");
	request.AddString(kCalSubFieldUrl, "https://example.com/x.ics");
	request.AddInt32(kCalSubFieldInterval, 3600);
	BMessage reply;
	CHECK_STATUS(BMessenger(rig.handler, rig.io).SendMessage(&request,
		&reply, 5000000, 5000000), B_OK);
	CHECK_EQ(reply.what, (uint32)kCalSubIoReply);
	CHECK_STATUS(reply.GetInt32(kCalSubFieldStatus, B_OK), B_NAME_IN_USE);
	CHECK_STR_EQ(reply.GetString(kCalSubFieldError, ""),
		"Another subscription has this name.");
	request.ReplaceString(kCalSubFieldName, "Sports");
	request.ReplaceInt32(kCalSubFieldInterval, 60);
	CHECK_STATUS(BMessenger(rig.handler, rig.io).SendMessage(&request,
		&reply, 5000000, 5000000), B_OK);
	CHECK_STATUS(reply.GetInt32(kCalSubFieldStatus, B_OK), B_BAD_VALUE);
	CHECK_STATUS(rig.LoadList(&saved), B_OK);
	CHECK_EQ(saved.Count(), (int32)1);

	// An unreadable list is never written over.
	CHECK(write_file(rig.settingsDir + "/subscriptions.settings", "junk"));
	request.ReplaceInt32(kCalSubFieldInterval, 3600);
	CHECK_STATUS(BMessenger(rig.handler, rig.io).SendMessage(&request,
		&reply, 5000000, 5000000), B_OK);
	CHECK_STATUS(reply.GetInt32(kCalSubFieldStatus, B_OK), B_BAD_DATA);
	CHECK_STR_EQ(reply.GetString(kCalSubFieldError, ""),
		"The list of subscriptions cannot be read.");
	std::string junk;
	CHECK(read_text_file(rig.settingsDir + "/subscriptions.settings", &junk));
	CHECK_EQ(junk, std::string("junk"));
}


TEST(SubscriptionEditRenamesAndReKeysTheColour)
{
	SubsRig rig;
	CHECK(rig.Make("edit"));
	BString id = rig.AddSubscription("Holidays",
		"https://example.com/holidays.ics", 12 * 3600);
	CHECK(!id.IsEmpty());
	CHECK(!rig.AddSubscription("Sports", "https://example.com/s.ics")
		.IsEmpty());
	rig.settings.SetColourIndex("Subscriptions/Holidays", 2);
	rig.settings.SetEnabled("Subscriptions/Holidays", false);

	SubscriptionsWindow* list = rig.OpenList();
	CHECK_EQ(subs_rows(list).size(), (size_t)2);
	// Edit… opens the dialog of the selected row.
	CHECK(select_row(list, 0));
	CHECK(subs_enabled(list, kUiSubscriptionsEdit));
	CHECK(subs_click(list, kUiSubscriptionsEdit));
	CHECK(subs_sync(list));
	SubscriptionEditWindow* opened = NULL;
	CHECK(wait_until([&]() {
		if (be_app->Lock()) {
			for (int32 i = 0; BWindow* window = be_app->WindowAt(i); i++) {
				SubscriptionEditWindow* editor
					= dynamic_cast<SubscriptionEditWindow*>(window);
				if (editor != NULL)
					opened = editor;
			}
			be_app->Unlock();
		}
		return opened != NULL;
	}));
	CHECK(wait_until([&]() {
		return subs_state(opened) == kSubscriptionEditReady; }));
	BString openedId;
	with_lock(opened, [&]() { openedId = opened->Id(); });
	CHECK_STR_EQ(openedId.String(), id.String());
	opened->PostMessage(B_QUIT_REQUESTED);
	CHECK(subs_wait_closed(opened));

	SubscriptionEditWindow* editor = rig.OpenEditor(id.String(),
		BMessenger(list));
	CHECK(subs_state(editor) == kSubscriptionEditReady);
	CHECK_STR_EQ(subs_text(editor, kUiSubscriptionName).String(), "Holidays");
	CHECK_STR_EQ(subs_text(editor, kUiSubscriptionAddress).String(),
		"https://example.com/holidays.ics");
	CHECK_STR_EQ(subs_marked(editor, kUiSubscriptionInterval).String(),
		"12 hours");
	CHECK_STR_EQ(subs_marked(editor, kUiSubscriptionColour).String(),
		"Colour 3");
	// Renaming to the other's name is refused, to its own case is not.
	subs_set_text(editor, kUiSubscriptionName, "sports");
	CHECK(subs_click(editor, kUiSubscriptionSave));
	CHECK(subs_sync(editor));
	CHECK_STR_EQ(subs_text(editor, kUiSubscriptionError).String(),
		"Another subscription has this name.");
	subs_set_text(editor, kUiSubscriptionName, "Feiertage");
	subs_set_text(editor, kUiSubscriptionAddress,
		"https://example.com/feiertage.ics");
	CHECK(subs_click(editor, kUiSubscriptionSave));
	CHECK(subs_wait_closed(editor));

	CalSubscriptions saved;
	CHECK_STATUS(rig.LoadList(&saved), B_OK);
	const CalSubscription* subscription = saved.FindById(id.String());
	CHECK(subscription != NULL);
	CHECK_STR_EQ(subscription->name.String(), "Feiertage");
	CHECK_STR_EQ(subscription->settings.GetString("url", ""),
		"https://example.com/feiertage.ics");
	CHECK_EQ(subscription->interval, (int32)(12 * 3600));
	{
		BAutolock _(rig.settingsLock);
		CHECK(!rig.settings.HasColourOverride("Subscriptions/Holidays"));
		CHECK(rig.settings.IsEnabled("Subscriptions/Holidays"));
		CHECK_EQ(rig.settings.ColourIndex("Subscriptions/Feiertage"), 2);
		CHECK(!rig.settings.IsEnabled("Subscriptions/Feiertage"));
	}
	CHECK(wait_until([&]() {
		return rig.server->Count(kCalSyncMsgReload) == 1; }));
	CHECK(wait_rows(list, [](const std::vector<BString>& rows) {
		return rows.size() == 2 && rows[0].FindFirst("Feiertage") == 0; }));

	// An id that is gone: the dialog says so and saves nothing.
	SubscriptionEditWindow* gone = rig.OpenEditor("no-such-id");
	CHECK(subs_state(gone) == kSubscriptionEditFailed);
	CHECK_STR_EQ(subs_text(gone, kUiSubscriptionError).String(),
		"This subscription does not exist any more.");
	CHECK(!subs_enabled(gone, kUiSubscriptionSave));
}


TEST(SubscriptionRemoveAsksFirst)
{
	SubsRig rig;
	CHECK(rig.Make("remove"));
	CHECK(!rig.AddSubscription("Holidays", "https://example.com/h.ics")
		.IsEmpty());
	SubscriptionsWindow* list = rig.OpenList();
	std::vector<BString> asked;
	int32 answer = 0;
	with_lock(list, [&]() {
		list->SetAlertFunction([&](const BString& text) {
			asked.push_back(text);
			return answer;
		});
	});
	CHECK(!subs_enabled(list, kUiSubscriptionsRemove));
	CHECK(select_row(list, 0));

	// Cancel: nothing changes.
	CHECK(subs_click(list, kUiSubscriptionsRemove));
	CHECK(subs_sync(list));
	CHECK_EQ(asked.size(), (size_t)1);
	CHECK_STR_EQ(asked[0].String(), "Remove the subscription \"Holidays\"? "
		"Its events are removed from the Calendar.");
	snooze(100000);
	CalSubscriptions saved;
	CHECK_STATUS(rig.LoadList(&saved), B_OK);
	CHECK_EQ(saved.Count(), (int32)1);
	CHECK_EQ(rig.server->Count(kCalSyncMsgReload), (int32)0);

	answer = 1;
	CHECK(subs_click(list, kUiSubscriptionsRemove));
	CHECK(wait_rows(list, [](const std::vector<BString>& rows) {
		return rows.empty(); }));
	CHECK_STATUS(rig.LoadList(&saved), B_OK);
	CHECK_EQ(saved.Count(), (int32)0);
	CHECK(wait_until([&]() {
		return rig.server->Count(kCalSyncMsgReload) == 1; }));
	BMessage count;
	CHECK(rig.main->Last(kCalMsgSubscriptionsChanged, &count));
	CHECK_EQ(count.GetInt32(kCalSubFieldCount, -1), (int32)0);
	CHECK(!subs_enabled(list, kUiSubscriptionsRemove));
}


TEST(SubscriptionRefreshNowSendsTheId)
{
	SubsRig rig;
	CHECK(rig.Make("refresh"));
	BString id = rig.AddSubscription("Holidays", "https://example.com/h.ics");
	SubscriptionsWindow* list = rig.OpenList();
	CHECK(!subs_enabled(list, kUiSubscriptionsRefresh));
	CHECK(select_row(list, 0));
	CHECK(subs_click(list, kUiSubscriptionsRefresh));
	CHECK(wait_until([&]() {
		return rig.server->Count(kCalSyncMsgRefresh) == 1; }));
	std::vector<BMessage> messages = rig.server->Messages();
	CHECK_STR_EQ(messages.back().GetString(kCalSyncFieldId, ""),
		id.String());
	CHECK(!messages.back().GetBool(kCalSyncFieldForce, false));
	CHECK(subs_sync(list));
	snooze(100000);
	CHECK(!subs_visible(list, kUiSubscriptionsHint));
	// Already queued is fine.
	rig.server->error = B_BUSY;
	CHECK(subs_click(list, kUiSubscriptionsRefresh));
	CHECK(wait_until([&]() {
		return rig.server->Count(kCalSyncMsgRefresh) == 2; }));
	snooze(100000);
	CHECK(!subs_visible(list, kUiSubscriptionsHint));
	// Not read by the sync program yet.
	rig.server->error = B_NAME_NOT_FOUND;
	CHECK(subs_click(list, kUiSubscriptionsRefresh));
	CHECK(wait_until([&]() {
		return subs_visible(list, kUiSubscriptionsHint); }));
	CHECK_STR_EQ(subs_text(list, kUiSubscriptionsHint).String(),
		"The subscription is not refreshed yet.");
	CHECK_EQ(rig.launcher.calls, (int32)0);
}


TEST(SubscriptionHintsWhenTheSyncProgramIsNotRunning)
{
	SubsRig rig;
	CHECK(rig.Make("absent", false));
	SubscriptionsWindow* list = rig.OpenList();
	SubscriptionEditWindow* editor = rig.OpenEditor(NULL, BMessenger(list));
	subs_set_text(editor, kUiSubscriptionName, "Holidays");
	subs_set_text(editor, kUiSubscriptionAddress, "/boot/home/holidays.ics");
	CHECK(subs_click(editor, kUiSubscriptionSave));
	CHECK(subs_wait_closed(editor));
	// Saved anyway; the launch was tried once.
	CalSubscriptions saved;
	CHECK_STATUS(rig.LoadList(&saved), B_OK);
	CHECK_EQ(saved.Count(), (int32)1);
	CHECK_EQ(rig.launcher.calls, (int32)1);
	CHECK(wait_until([&]() {
		return subs_visible(list, kUiSubscriptionsHint); }));
	CHECK_STR_EQ(subs_text(list, kUiSubscriptionsHint).String(),
		"The calendar sync program is not running.");

	// Without a list window the hint goes to the main window.
	SubscriptionEditWindow* second = rig.OpenEditor(NULL);
	subs_set_text(second, kUiSubscriptionName, "Sports");
	subs_set_text(second, kUiSubscriptionAddress, "https://example.com/s.ics");
	CHECK(subs_click(second, kUiSubscriptionSave));
	CHECK(subs_wait_closed(second));
	BMessage hint;
	CHECK(wait_until([&]() {
		return rig.main->Last(kCalMsgStatusHint, &hint); }));
	CHECK_STR_EQ(hint.GetString("text", ""),
		"The calendar sync program is not running.");
}


TEST(SubscriptionRowsShowTheMirrorState)
{
	SubsRig rig;
	CHECK(rig.Make("rows"));
	// The fixture: CAL:subscription kHolidaysId, PIM:last_sync 5 minutes
	// before the rig's clock.
	std::string holidays = copy_holidays(rig.root);
	CHECK(!holidays.empty());
	// Written as the Calendar writes it, with the fixture's fixed id (Add
	// would make a new one).
	BMessage settings;
	settings.AddString("url", "https://example.com/h.ics");
	BMessage file;
	file.AddInt32("version", 1);
	BMessage item;
	item.AddString("id", kHolidaysId);
	item.AddString("name", "Holidays");
	item.AddString("type", "ical");
	item.AddMessage("settings", &settings);
	item.AddInt32("interval", 3600);
	file.AddMessage("subscription", &item);
	// Three more mirrors made as the sync program makes them.
	const char* const names[] = { "Broken", "Busy", "Skipped", "New" };
	const char* const ids[] = { "11111111-1111-4111-8111-111111111111",
		"22222222-2222-4222-8222-222222222222",
		"33333333-3333-4333-8333-333333333333",
		"44444444-4444-4444-8444-444444444444" };
	for (int32 i = 0; i < 4; i++) {
		BMessage other;
		other.AddString("id", ids[i]);
		other.AddString("name", names[i]);
		other.AddString("type", "ical");
		other.AddMessage("settings", &settings);
		other.AddInt32("interval", 900);
		file.AddMessage("subscription", &other);
		if (i == 3)
			break;		// "New" has no mirror yet
		std::string path = rig.root + "/Subscriptions/" + names[i];
		CHECK_STATUS(create_directory(path.c_str(), 0755), B_OK);
		int32 one = 1;
		CHECK(subs_set_int32(path, CAL_ATTR_READONLY, &one));
		CHECK(subs_set_string(path, CAL_ATTR_SUBSCRIPTION, ids[i]));
	}
	std::string broken = rig.root + "/Subscriptions/Broken";
	int32 failures = 3;
	CHECK(subs_set_string(broken, CAL_ATTR_SUB_ERROR,
		"The server refused access (HTTP 403)"));
	CHECK(subs_set_int32(broken, CAL_ATTR_SUB_FAILURES, &failures));
	int32 one = 1;
	CHECK(subs_set_int32(rig.root + "/Subscriptions/Busy", CAL_ATTR_SUB_BUSY,
		&one));
	CHECK(subs_set_string(rig.root + "/Subscriptions/Skipped",
		CAL_ATTR_SUB_ERROR, "2 events skipped: unknown time zone"));
	{
		BFile out((rig.settingsDir + "/subscriptions.settings").c_str(),
			B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
		CHECK_STATUS(file.Flatten(&out), B_OK);
	}
	CHECK_STATUS(rig.sources->Rescan(), B_OK);

	SubscriptionsWindow* window = rig.OpenList();
	std::vector<BString> rows = subs_rows(window);
	CHECK_EQ(rows.size(), (size_t)5);
	const char* const expected[] = {
		"Holidays · every 1 hour · Synced 5 minutes ago",
		"Broken · every 15 minutes · The server refused access (HTTP 403)",
		"Busy · every 15 minutes · Refreshing…",
		"Skipped · every 15 minutes · Not synced yet · 2 events skipped: "
			"unknown time zone",
		"New · every 15 minutes · Not refreshed yet"
	};
	for (size_t i = 0; i < rows.size() && i < 5; i++) {
		if (rows[i] != expected[i])
			printf("    row %d: %s\n", (int)i, rows[i].String());
		CHECK_STR_EQ(rows[i].String(), expected[i]);
	}
	bool failed[5] = {};
	with_lock(window, [&]() {
		for (int32 i = 0; i < 5; i++)
			failed[i] = window->RowFailed(i);
	});
	CHECK(!failed[0]);
	CHECK(failed[1]);
	CHECK(!failed[2]);
	CHECK(!failed[3]);
	CHECK(!failed[4]);

	// The minutes move on with the clock (the window's pulse).
	rig.clock.Advance(3600);
	window->PostMessage('SwPu');
	CHECK(wait_rows(window, [](const std::vector<BString>& now) {
		return !now.empty() && now[0].FindFirst("Synced 1 hour ago") >= 0;
	}));
}


// U8 (standalone-calendar.md 14): the sync program's attribute writes on a
// mirror directory (busy set, the result, busy cleared: four to six per
// refresh) reach the open window through CalSourceModel's B_WATCH_ATTR as
// fast as PIM:last_sync does. Each step is timed and printed.
TEST(SubscriptionStateFollowsTheAttributes)
{
	SubsRig rig;
	CHECK(rig.Make("u8"));
	std::string holidays = copy_holidays(rig.root);
	CHECK(!holidays.empty());
	BMessage file;
	file.AddInt32("version", 1);
	BMessage item;
	BMessage settings;
	settings.AddString("url", "https://example.com/h.ics");
	item.AddString("id", kHolidaysId);
	item.AddString("name", "Holidays");
	item.AddString("type", "ical");
	item.AddMessage("settings", &settings);
	item.AddInt32("interval", 3600);
	file.AddMessage("subscription", &item);
	{
		BFile out((rig.settingsDir + "/subscriptions.settings").c_str(),
			B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
		CHECK_STATUS(file.Flatten(&out), B_OK);
	}
	// A new watch: the mirror was copied after the model started.
	CHECK_STATUS(rig.sources->StartMonitoring(BMessenger(rig.main)), B_OK);
	SubscriptionsWindow* window = rig.OpenList();
	CHECK(wait_rows(window, [](const std::vector<BString>& rows) {
		return rows.size() == 1
			&& rows[0].FindFirst("Synced 5 minutes ago") >= 0; }));

	int32 one = 1;
	int64 synced = kHolidaysLastSync + 240;
	struct Step {
		const char*	what;
		std::function<bool()> write;
		const char*	shows;
	} const steps[] = {
		{ "CAL:sub_busy set", [&]() {
			return subs_set_int32(holidays, CAL_ATTR_SUB_BUSY, &one); },
			"Refreshing…" },
		{ "CAL:sub_error, CAL:sub_failures set", [&]() {
			return subs_set_string(holidays, CAL_ATTR_SUB_ERROR,
					"Not found (HTTP 404)")
				&& subs_set_int32(holidays, CAL_ATTR_SUB_FAILURES, &one)
				&& subs_set_int32(holidays, CAL_ATTR_SUB_BUSY, NULL); },
			"Not found (HTTP 404)" },
		{ "PIM:last_sync written, error cleared", [&]() {
			BNode node(holidays.c_str());
			return node.WriteAttr(CAL_ATTR_PIM_LAST_SYNC, B_INT64_TYPE, 0,
					&synced, sizeof(synced)) == (ssize_t)sizeof(synced)
				&& subs_set_string(holidays, CAL_ATTR_SUB_ERROR, NULL)
				&& subs_set_int32(holidays, CAL_ATTR_SUB_FAILURES, NULL); },
			"Synced 1 minute ago" }
	};
	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
		bigtime_t start = system_time();
		CHECK(steps[i].write());
		const char* shows = steps[i].shows;
		bool seen = wait_rows(window, [&](const std::vector<BString>& rows) {
			return rows.size() == 1 && rows[0].FindFirst(shows) >= 0; },
			2000000);
		bigtime_t latency = system_time() - start;
		printf("    U8: %s -> \"%s\" in %.1f ms\n", steps[i].what, shows,
			latency / 1000.0);
		CHECK(seen);
	}
	CHECK(rig.main->Count(kCalMsgSourcesChanged) >= 3);
}
