/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// Local mode (model/CalMode.h): only an enabled account with its calendar
// service enabled makes the apps use the daemon's tree; a local root gets
// a calendar when it has none; and the event window hides its calendar
// menu when there are no account calendars.


#include <EnhancedMail/Account.h>
#include <EnhancedMail/Defs.h>

#include "../../../src/calendar/model/CalMode.h"
#include "EditorSupport.h"
#include "UnitTest.h"


TEST(ModeAccountSyncsCalendars)
{
	EmAccount account;
	CHECK(!CalAccountSyncsCalendars(account));
	account.Service(EM_SERVICE_MAIL_IN)->enabled = true;
	CHECK(!CalAccountSyncsCalendars(account));
	account.Service(EM_SERVICE_CALENDAR)->enabled = true;
	CHECK(CalAccountSyncsCalendars(account));
	account.enabled = false;
	CHECK(!CalAccountSyncsCalendars(account));
}


TEST(ModeDaemonSyncsCalendars)
{
	std::string settings = reset_scratch("mode-settings");
	CHECK(!settings.empty());
	CHECK(!CalDaemonSyncsCalendars(settings.c_str()));

	EmAccountStore store(settings.c_str());
	CHECK_STATUS(store.Load(), B_OK);
	EmAccount mail;
	mail.name = "Mail only";
	mail.Service(EM_SERVICE_MAIL_IN)->enabled = true;
	mail.Service(EM_SERVICE_MAIL_IN)->addOn = "imap";
	CHECK_STATUS(store.Create(&mail), B_OK);
	EmAccount off;
	off.name = "Disabled";
	off.enabled = false;
	off.Service(EM_SERVICE_CALENDAR)->enabled = true;
	off.Service(EM_SERVICE_CALENDAR)->addOn = "dav";
	CHECK_STATUS(store.Create(&off), B_OK);
	CHECK(!CalDaemonSyncsCalendars(settings.c_str()));

	EmAccount work;
	work.name = "Work";
	work.Service(EM_SERVICE_CALENDAR)->enabled = true;
	work.Service(EM_SERVICE_CALENDAR)->addOn = "dav";
	CHECK_STATUS(store.Create(&work), B_OK);
	CHECK(CalDaemonSyncsCalendars(settings.c_str()));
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
