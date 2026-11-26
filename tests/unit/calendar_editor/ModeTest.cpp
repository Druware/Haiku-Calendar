/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// Local mode (model/CalMode.h): only an enabled account with its calendar
// service enabled makes the apps use the daemon's tree; a local root gets
// a calendar when it has none; and the event window hides its calendar
// menu when there are no account calendars.


#include <File.h>
#include <Message.h>

#include "../../../src/calendar/model/CalMode.h"
#include "EditorSupport.h"
#include "UnitTest.h"


namespace {


// The daemon's account archive (EmAccount::Archive) with what the check
// reads: bool "enabled" and the "mail_in" and "calendar" services.
BMessage
account(bool enabled, bool mailIn, bool calendar)
{
	BMessage services;
	BMessage service;
	service.AddBool("enabled", mailIn);
	services.AddMessage("mail_in", &service);
	service.MakeEmpty();
	service.AddBool("enabled", calendar);
	services.AddMessage("calendar", &service);
	BMessage archive;
	archive.AddInt32("format", 1);
	archive.AddString("id", "id");
	archive.AddBool("enabled", enabled);
	archive.AddMessage("services", &services);
	return archive;
}


bool
write_account(const std::string& path, const BMessage& archive)
{
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	return file.InitCheck() == B_OK && archive.Flatten(&file) == B_OK;
}


}	// namespace


TEST(ModeAccountSyncsCalendars)
{
	CHECK(!CalAccountSyncsCalendars(BMessage()));
	CHECK(!CalAccountSyncsCalendars(account(true, true, false)));
	CHECK(CalAccountSyncsCalendars(account(true, false, true)));
	CHECK(!CalAccountSyncsCalendars(account(false, false, true)));
	// "enabled" absent: enabled, as the daemon reads it.
	BMessage noFlag = account(true, false, true);
	noFlag.RemoveName("enabled");
	CHECK(CalAccountSyncsCalendars(noFlag));
}


TEST(ModeDaemonSyncsCalendars)
{
	std::string settings = reset_scratch("mode-settings");
	CHECK(!settings.empty());
	CHECK(!CalDaemonSyncsCalendars(settings.c_str()));

	std::string accounts = settings + "/accounts";
	CHECK(ed_make_dir(accounts));
	CHECK(write_account(accounts + "/mail.account", account(true, true,
		false)));
	CHECK(write_account(accounts + "/off.account", account(false, false,
		true)));
	// Not account files: a temporary, another suffix, no message.
	CHECK(write_account(accounts + "/.work.account.tmp-1", account(true,
		false, true)));
	CHECK(write_account(accounts + "/work.account.corrupt", account(true,
		false, true)));
	CHECK(write_file(accounts + "/bad.account", "not a message"));
	CHECK(!CalDaemonSyncsCalendars(settings.c_str()));

	CHECK(write_account(accounts + "/work.account", account(true, false,
		true)));
	CHECK(CalDaemonSyncsCalendars(settings.c_str()));
	remove_scratch("mode-settings");
}


TEST(ModeEnsureLocalCalendar)
{
	std::string root = reset_scratch("mode-root") + "/Calendar";
	CHECK_STATUS(CalEnsureLocalCalendar(root.c_str()), B_OK);
	CHECK(path_exists(root + "/Local/Calendar"));
	// Idempotent, and an existing calendar is enough.
	CHECK_STATUS(CalEnsureLocalCalendar(root.c_str()), B_OK);

	std::string other = reset_scratch("mode-other");
	CHECK(ed_make_dir(other + "/Home"));
	CHECK(ed_make_dir(other + "/Home/Family"));
	CHECK_STATUS(CalEnsureLocalCalendar(other.c_str()), B_OK);
	CHECK(!path_exists(other + "/Local"));
}


TEST(ModeLocalHidesCalendarMenu)
{
	EdtRig rig;
	CHECK(rig.SetUp("mode-editor"));
	EventWindow* shown = rig.OpenNew(kEdNoon, kEdNoon + 3600);
	CHECK(edt_visible(shown, kUiEventCalendar));
	edt_close(shown);

	EventWindowContext context = rig.Context();
	context.accountCalendars = false;
	rig.UseContext(context);
	EventWindow* window = rig.OpenNew(kEdNoon, kEdNoon + 3600);
	CHECK(!edt_visible(window, kUiEventCalendar));
	// The event still goes to the default calendar.
	edt_set_text(window, kUiEventTitle, "Planning");
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));
	CHECK(path_exists(rig.synced + "/2026-11-10 Planning.ics"));
}
