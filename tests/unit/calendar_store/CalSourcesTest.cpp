/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSourceModel over a scratch root: accounts, calendars, entries
// ignored at the wrong depth, a local calendar without
// PIM:collection_href, calendars appearing later and a root that does not
// exist yet (section 3.1 and 7 of docs/design/calendar-app.md, area
// calendar_store).


#include <stdio.h>
#include <unistd.h>

#include <Looper.h>
#include <Node.h>
#include <TypeConstants.h>

#include <HaikuCalendar/PimFiles.h>

#include "../../support/ScratchUtil.h"
#include "UnitTest.h"

#include "support/StoreTestSupport.h"
#include "../../../src/calendar/model/CalSources.h"


namespace {


const bigtime_t kWait = 5000000;


bool
set_calendar_attributes(const std::string& path, const char* href,
	int64 lastSync)
{
	BNode node(path.c_str());
	BString value(href);
	return node.InitCheck() == B_OK
		&& node.WriteAttrString(CAL_ATTR_PIM_COLLECTION_HREF, &value) == B_OK
		&& node.WriteAttr(CAL_ATTR_PIM_LAST_SYNC, B_INT64_TYPE, 0, &lastSync,
			sizeof(lastSync)) == (ssize_t)sizeof(lastSync);
}


std::string
keys_of(const CalSourceModel& model)
{
	std::vector<CalSource> sources;
	model.GetSources(&sources);
	std::string keys;
	for (size_t i = 0; i < sources.size(); i++) {
		if (i > 0)
			keys += " ";
		keys += sources[i].key.String();
	}
	return keys;
}


// A model on its own looper, watching, with a collector as listener.
struct WatchedModel {
	BLooper*		looper;
	CalSourceModel*	model;
	Collector*		collector;

	WatchedModel(const std::string& root)
	{
		looper = new BLooper("sources test");
		model = new CalSourceModel(root.c_str());
		looper->AddHandler(model);
		looper->Run();
		collector = start_collector(kCalMsgSourcesChanged);
	}

	status_t Start()
	{
		if (!looper->Lock())
			return B_ERROR;
		status_t status = model->StartMonitoring(BMessenger(collector));
		looper->Unlock();
		return status;
	}

	~WatchedModel()
	{
		if (looper->Lock()) {
			model->StopMonitoring();
			looper->RemoveHandler(model);
			delete model;
			looper->Quit();
		}
		quit_looper(collector);
	}
};


// Until the model lists key (sources change asynchronously).
bool
wait_for_key(CalSourceModel* model, const char* key, bool present = true)
{
	bigtime_t deadline = system_time() + kWait;
	while (model->FindSource(key, NULL) != present) {
		if (system_time() > deadline)
			return false;
		snooze(10000);
	}
	return true;
}


}	// namespace


TEST(CalSourcesListsCalendarsOfEachAccount)
{
	std::string root = reset_scratch("calendar_store-sources-list");
	CHECK(!make_directory(root + "/acct-b").empty());
	CHECK(!make_directory(root + "/acct-b/Work").empty());
	CHECK(!make_directory(root + "/acct-b/Home").empty());
	CHECK(!make_directory(root + "/Acct-a").empty());
	CHECK(!make_directory(root + "/Acct-a/Calendar").empty());
	CHECK(set_calendar_attributes(root + "/Acct-a/Calendar", "AAMkCal=",
		1794312000));
	// Ignored: files in the root and in an account directory, a hidden
	// account and a hidden calendar, a directory below a calendar (not a
	// calendar of its own), a symbolic link to a calendar.
	CHECK(write_file(root + "/stray.ics", "x"));
	CHECK(write_file(root + "/acct-b/stray.ics", "x"));
	CHECK(!make_directory(root + "/.hidden").empty());
	CHECK(!make_directory(root + "/.hidden/Cal").empty());
	CHECK(!make_directory(root + "/acct-b/.cache").empty());
	CHECK(!make_directory(root + "/acct-b/Work/sub").empty());
	CHECK(symlink((root + "/acct-b/Work").c_str(),
		(root + "/acct-b/Link").c_str()) == 0);

	CalSourceModel model(root.c_str());
	bool changed = false;
	CHECK_STATUS(model.Rescan(&changed), B_OK);
	CHECK(changed);
	CHECK_STR_EQ(keys_of(model).c_str(),
		"Acct-a/Calendar acct-b/Home acct-b/Work");
	CHECK_EQ(model.CountUnreadable(), (int32)0);

	CalSource source;
	CHECK(model.FindSource("Acct-a/Calendar", &source));
	CHECK_STR_EQ(source.accountName.String(), "Acct-a");
	CHECK_STR_EQ(source.calendarName.String(), "Calendar");
	CHECK_STR_EQ(source.collectionHref.String(), "AAMkCal=");
	CHECK_EQ(source.lastSync, (int64)1794312000);
	CHECK(!source.IsLocal());
	CHECK(source.enabled);
	CHECK_EQ(source.colourIndex, (int32)-1);
	CHECK_STR_EQ(source.path.String(), (root + "/Acct-a/Calendar").c_str());
	node_ref node;
	CHECK(node_of(root + "/Acct-a/Calendar", &node));
	CHECK(source.node == node);

	// A local, never-synced calendar is listed the same way.
	CHECK(model.FindSource("acct-b/Work", &source));
	CHECK(source.IsLocal());
	CHECK_STR_EQ(source.collectionHref.String(), "");
	CHECK_EQ(source.lastSync, (int64)0);
	CHECK(!model.FindSource("acct-b/Link", NULL));

	// Nothing changed: the second rescan says so.
	CHECK_STATUS(model.Rescan(&changed), B_OK);
	CHECK(!changed);
	remove_scratch("calendar_store-sources-list");
}


TEST(CalSourcesKeepsEnabledAndColourByKey)
{
	std::string root = reset_scratch("calendar_store-sources-state");
	CHECK(!make_directory(root + "/acct").empty());
	CHECK(!make_directory(root + "/acct/Cal").empty());
	CalSourceModel model(root.c_str());
	CHECK_STATUS(model.Rescan(), B_OK);
	CHECK_STATUS(model.SetEnabled("acct/Cal", false), B_OK);
	CHECK_STATUS(model.SetColourIndex("acct/Cal", 3), B_OK);
	CHECK_STATUS(model.SetEnabled("acct/None", false), B_NAME_NOT_FOUND);
	CHECK_STATUS(model.SetColourIndex("acct/None", 1), B_NAME_NOT_FOUND);

	CalSource source;
	CHECK(model.FindSource("acct/Cal", &source));
	CHECK(!source.enabled);
	CHECK_EQ(source.colourIndex, (int32)3);

	// The calendar goes and comes back: its state is kept.
	CHECK(rmdir((root + "/acct/Cal").c_str()) == 0);
	CHECK_STATUS(model.Rescan(), B_OK);
	CHECK(!model.FindSource("acct/Cal", NULL));
	CHECK(!make_directory(root + "/acct/Cal").empty());
	CHECK_STATUS(model.Rescan(), B_OK);
	CHECK(model.FindSource("acct/Cal", &source));
	CHECK(!source.enabled);
	CHECK_EQ(source.colourIndex, (int32)3);
	remove_scratch("calendar_store-sources-state");
}


TEST(CalSourcesSeesCalendarsAppearAndSyncTimesChange)
{
	std::string root = reset_scratch("calendar_store-sources-live");
	CHECK(!make_directory(root + "/acct").empty());
	CHECK(!make_directory(root + "/acct/Cal").empty());

	WatchedModel watched(root);
	// Watching needs a looper.
	CalSourceModel loose(root.c_str());
	CHECK_STATUS(loose.StartMonitoring(BMessenger(watched.collector)),
		B_BAD_VALUE);

	CHECK_STATUS(watched.Start(), B_OK);
	CHECK_STR_EQ(keys_of(*watched.model).c_str(), "acct/Cal");

	// A calendar the daemon creates on its first sync.
	CHECK(!make_directory(root + "/acct/New").empty());
	CHECK(wait_for_key(watched.model, "acct/New"));
	CHECK(watched.collector->WaitFor(1, kWait));

	// A new account directory, then a calendar in it.
	CHECK(!make_directory(root + "/acct2").empty());
	CHECK(!make_directory(root + "/acct2/Team").empty());
	CHECK(wait_for_key(watched.model, "acct2/Team"));

	// The daemon stamps a sync time on a calendar directory.
	int32 before = watched.collector->Count();
	CHECK(set_calendar_attributes(root + "/acct/Cal", "AAMkCal=", 1234));
	bigtime_t deadline = system_time() + kWait;
	CalSource source;
	while (!(watched.model->FindSource("acct/Cal", &source)
			&& source.lastSync == 1234)) {
		CHECK(system_time() < deadline);
		snooze(10000);
	}
	CHECK_STR_EQ(source.collectionHref.String(), "AAMkCal=");
	CHECK(watched.collector->WaitFor(before + 1, kWait));

	// A calendar removed.
	CHECK(rmdir((root + "/acct/New").c_str()) == 0);
	CHECK(wait_for_key(watched.model, "acct/New", false));
	remove_scratch("calendar_store-sources-live");
}


TEST(CalSourcesWaitsForTheRootToExist)
{
	std::string scratch = reset_scratch("calendar_store-sources-noroot");
	std::string root = scratch + "/calendar-dev";
	CalSourceModel model(root.c_str());
	CHECK_STATUS(model.Rescan(), B_ENTRY_NOT_FOUND);
	CHECK_STR_EQ(keys_of(model).c_str(), "");

	WatchedModel watched(root);
	CHECK_STATUS(watched.Start(), B_OK);
	CHECK(!make_directory(root).empty());
	CHECK(!make_directory(root + "/acct").empty());
	CHECK(!make_directory(root + "/acct/Cal").empty());
	CHECK(wait_for_key(watched.model, "acct/Cal"));
	CHECK(watched.collector->WaitFor(1, kWait));
	remove_scratch("calendar_store-sources-noroot");
}


// The hand-made mirror next to a local calendar: CAL:readonly,
// CAL:subscription, CAL:sub_error and CAL:sub_busy of the directory are
// listed (standalone-calendar.md 5.1, 5.5), and a change of any of them is
// a change of the list.
TEST(CalSourcesListsReadOnlySubscriptions)
{
	std::string root = reset_scratch("calendar_store-sources-mirror");
	CHECK(!make_directory(root + "/Local").empty());
	CHECK(!make_directory(root + "/Local/Calendar").empty());
	std::string dir = copy_holidays(root);
	CHECK(!dir.empty());

	CalSourceModel model(root.c_str());
	CHECK_STATUS(model.Rescan(), B_OK);
	CHECK_STR_EQ(keys_of(model).c_str(),
		"Local/Calendar Subscriptions/Holidays");
	CalSource local;
	CHECK(model.FindSource("Local/Calendar", &local));
	CHECK(!local.readOnly);
	CHECK_STR_EQ(local.subscriptionId.String(), "");
	CalSource mirror;
	CHECK(model.FindSource(kHolidaysKey, &mirror));
	CHECK(mirror.readOnly);
	CHECK_STR_EQ(mirror.accountName.String(), "Subscriptions");
	CHECK_STR_EQ(mirror.calendarName.String(), "Holidays");
	CHECK_STR_EQ(mirror.subscriptionId.String(), kHolidaysId);
	CHECK_EQ(mirror.lastSync, kHolidaysLastSync);
	CHECK_STR_EQ(mirror.subError.String(), "");
	CHECK(!mirror.busy);
	// No PIM:collection_href: local in the daemon's sense, which is not
	// what read-only means.
	CHECK(mirror.IsLocal());

	BNode node(dir.c_str());
	CHECK_STATUS(node.InitCheck(), B_OK);
	BString error("The feed contains no events");
	CHECK_STATUS(node.WriteAttrString(CAL_ATTR_SUB_ERROR, &error), B_OK);
	int32 busy = 1;
	CHECK_EQ(node.WriteAttr(CAL_ATTR_SUB_BUSY, B_INT32_TYPE, 0, &busy,
		sizeof(busy)), (ssize_t)sizeof(busy));
	bool changed = false;
	CHECK_STATUS(model.Rescan(&changed), B_OK);
	CHECK(changed);
	CHECK(model.FindSource(kHolidaysKey, &mirror));
	CHECK_STR_EQ(mirror.subError.String(), "The feed contains no events");
	CHECK(mirror.busy);

	busy = 0;
	CHECK_EQ(node.WriteAttr(CAL_ATTR_SUB_BUSY, B_INT32_TYPE, 0, &busy,
		sizeof(busy)), (ssize_t)sizeof(busy));
	CHECK_STATUS(model.Rescan(&changed), B_OK);
	CHECK(changed);
	CHECK(model.FindSource(kHolidaysKey, &mirror));
	CHECK(!mirror.busy);

	// The marker removed: writable again, and a change.
	CHECK_STATUS(node.RemoveAttr(CAL_ATTR_READONLY), B_OK);
	CHECK_STATUS(model.Rescan(&changed), B_OK);
	CHECK(changed);
	CHECK(model.FindSource(kHolidaysKey, &mirror));
	CHECK(!mirror.readOnly);
	remove_scratch("calendar_store-sources-mirror");
}
