/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The calendar root (model/CalRoot.h): a root gets a calendar when it has
// none, and CalLocalRoot is ~/Calendar and never reads the old daemon tree
// (~/calendar, dev builds ~/calendar-dev; standalone-calendar.md 3.3).


#include <vector>

#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Path.h>

#include "../../../src/calendar/model/CalRoot.h"
#include "../../../src/calendar/model/CalSources.h"
#include "EditorSupport.h"
#include "UnitTest.h"


TEST(RootEnsureLocalCalendar)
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
	remove_scratch("mode-root");
	remove_scratch("mode-other");
}


// A subscription's read-only mirror is no calendar for new events: a root
// holding only Subscriptions/Holidays gets Local/Calendar (and keeps it).
TEST(RootEnsureLocalCalendarCountsWritableCalendarsOnly)
{
	std::string root = reset_scratch("mode-readonly");
	CHECK(!copy_holidays(root).empty());
	CHECK_STATUS(CalEnsureLocalCalendar(root.c_str()), B_OK);
	CHECK(path_exists(root + "/Local/Calendar"));
	CalSourceModel sources(root.c_str());
	CHECK_STATUS(sources.Rescan(), B_OK);
	CalSource local;
	CHECK(sources.FindSource("Local/Calendar", &local));
	CHECK(!local.readOnly);
	CalSource mirror;
	CHECK(sources.FindSource(kHolidaysKey, &mirror));
	CHECK(mirror.readOnly);
	CHECK_STATUS(CalEnsureLocalCalendar(root.c_str()), B_OK);
	remove_scratch("mode-readonly");
}


// A calendar in each old tree (made for the test when the tree is missing,
// left alone when it exists): CalLocalRoot answers ~/Calendar, which lists
// a calendar of its own and none of the old trees'.
TEST(RootLocalRootNeverReadsTheOldTree)
{
	BPath home;
	CHECK_STATUS(find_directory(B_USER_DIRECTORY, &home), B_OK);
	static const char* const kOldRoots[] = { "calendar", "calendar-dev" };
	static const char* const kMarker = "RootTestAccount/RootTestCalendar";
	std::vector<std::string> made;
	for (size_t i = 0; i < sizeof(kOldRoots) / sizeof(kOldRoots[0]); i++) {
		std::string old = std::string(home.Path()) + "/" + kOldRoots[i];
		if (!path_exists(old))
			made.push_back(old);
		CHECK(path_exists(old) || ed_make_dir(old));
		CHECK(ed_make_dir(old + "/RootTestAccount"));
		CHECK(ed_make_dir(old + "/" + kMarker));
	}
	std::string local = std::string(home.Path()) + "/Calendar";
	bool hadLocal = path_exists(local);

	BPath root;
	CHECK_STATUS(CalLocalRoot(&root), B_OK);
	CHECK_EQ(std::string(root.Path()), local);
	CalSourceModel sources(root.Path());
	CHECK_STATUS(sources.Rescan(), B_OK);
	std::vector<CalSource> list;
	sources.GetSources(&list);
	CHECK(!list.empty());
	for (size_t i = 0; i < list.size(); i++)
		CHECK(list[i].key != kMarker);

	// Only what this test made goes.
	for (size_t i = 0; i < sizeof(kOldRoots) / sizeof(kOldRoots[0]); i++) {
		std::string old = std::string(home.Path()) + "/" + kOldRoots[i];
		BEntry((old + "/" + kMarker).c_str()).Remove();
		BEntry((old + "/RootTestAccount").c_str()).Remove();
	}
	for (size_t i = 0; i < made.size(); i++)
		BEntry(made[i].c_str()).Remove();
	if (!hadLocal) {
		BEntry((local + "/Local/Calendar").c_str()).Remove();
		BEntry((local + "/Local").c_str()).Remove();
		BEntry(local.c_str()).Remove();
	}
}
