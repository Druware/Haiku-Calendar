/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The event window in-process (docs/design/calendar-app.md 4.1 to 4.5 and
// 7, package CA-9), over scratch calendars and a real cal:io looper: the
// layout at two font sizes and the names; a new event, saved, is the file
// the library reads back, with no PIM:* identity and unique names; a
// synced event's edit keeps its identity and is marked dirty; a local
// event moves to another calendar; a view-only event shows the note with
// every control disabled and writes nothing; validation
// messages; Cancel with a changed draft asks; the delete confirmation; a
// stale save shows the bar and Keep my version / Reload; a push that only
// moved the sync attributes is taken silently; a live batch reloads an
// unchanged draft and shows the bar over a changed one; a failed write is
// shown inline and the draft is kept; the undo stack.


#include <NodeMonitor.h>
#include <Path.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/ICalendar.h>
#include <HaikuCalendar/PimFiles.h>

#include "EditorSupport.h"
#include "UnitTest.h"


namespace {


bool
contains(const std::string& text, const char* part)
{
	return text.find(part) != std::string::npos;
}


bool
contains(const BString& text, const char* part)
{
	return text.FindFirst(part) >= 0;
}


std::string
synced_key()
{
	return std::string(kEdtAccountDir) + "/" + kEdtSyncedName;
}


std::string
local_key(const char* calendar)
{
	return std::string(kEdtAccountDir) + "/" + calendar;
}


// A local event (no PIM:*) in directory, written as the app writes one.
std::string
store_local(EdtRig& rig, const std::string& directory, const char* title)
{
	CalEventWriter writer(rig.zone, rig.clock);
	CalSource source = ed_source(directory, kEdtLocalName);
	CalEventDraft draft;
	draft.title = title;
	draft.SetTimes(kEdNoon, kEdNoon + 3600, false, rig.zone);
	CalWriteResult result;
	if (writer.Create(source, draft, &result) != B_OK)
		return "";
	return path_of(result.ref);
}


bool
read_attributes(const std::string& path, CalEventAttributes* attributes)
{
	BNode node(path.c_str());
	return node.InitCheck() == B_OK
		&& CalEventAttributes::Read(node, attributes) == B_OK;
}


// The window's layout problems after laying it out.
std::vector<std::string>
layout_problems(EventWindow* window)
{
	std::vector<std::string> bad;
	with_lock(window, [&]() {
		window->ResizeToPreferred();
		window->Layout(true);
		BRect bounds = window->Bounds();
		for (int32 i = 0; i < window->CountChildren(); i++) {
			BView* child = window->ChildAt(i);
			if (child->IsHidden(child))
				continue;
			BRect frame = child->Frame();
			if (!frame.IsValid() || frame.Width() < 1 || frame.Height() < 1
					|| !bounds.Contains(frame))
				bad.push_back(child->Name() != NULL ? child->Name() : "?");
			edt_bad_frames(child, &bad);
		}
	});
	return bad;
}


void
post_live_batch(EventWindow* window)
{
	BMessage batch(kCalMsgEventsChanged);
	batch.AddBool(kCalFieldLive, true);
	batch.AddInt32(kCalFieldChanged, 1);
	BMessenger(window).SendMessage(&batch);
}


const char* const kAllNames[] = { kUiEventTitle, kUiEventCalendar,
	kUiEventAllDay, kUiEventStartDate, kUiEventStartTime, kUiEventEndDate,
	kUiEventEndTime, kUiEventLocation, kUiEventAlert, kUiEventNotes,
	kUiEventSave, kUiEventCancel, kUiEventDelete, kUiEventZone,
	kUiEventSync, kUiEventNote, kUiEventStale, kUiEventStaleText,
	kUiEventStaleReload, kUiEventStaleKeep, kUiEventError, kUiEventRepeat,
	kUiEventPeople };


}	// namespace


TEST(EditorLayoutAndNames)
{
	const float sizes[] = { 9, 20 };
	for (size_t s = 0; s < 2; s++) {
		EdtPlainFontSize font(sizes[s]);
		EdtRig rig;
		CHECK(rig.SetUp("editor-layout"));
		std::string path = ed_store_synced(rig.synced, kEdtFileName,
			ed_event_text("Lunch"));
		CHECK(!path.empty());

		EventWindow* existing = rig.Open(path);
		CHECK(edt_wait_ready(existing));
		EventWindow* fresh = rig.OpenNew(kEdNoon, kEdNoon + 3600);
		EventWindow* windows[] = { existing, fresh };
		for (int32 w = 0; w < 2; w++) {
			std::vector<std::string> bad = layout_problems(windows[w]);
			for (size_t i = 0; i < bad.size(); i++)
				printf("    size %.0f: %s\n", sizes[s], bad[i].c_str());
			CHECK(bad.empty());
			std::vector<std::string> names;
			with_lock(windows[w], [&]() {
				CHECK_STR_EQ(windows[w]->Name(), kUiWindowEvent);
				for (int32 i = 0; i < windows[w]->CountChildren(); i++) {
					BView* child = windows[w]->ChildAt(i);
					if (child->Name() != NULL)
						names.push_back(child->Name());
					edt_view_names(child, &names);
				}
			});
			for (size_t i = 0; i < sizeof(kAllNames) / sizeof(kAllNames[0]);
					i++) {
				int32 count = 0;
				for (size_t j = 0; j < names.size(); j++)
					count += names[j] == kAllNames[i];
				if (count != 1)
					printf("    %s: %d\n", kAllNames[i], (int)count);
				CHECK_EQ(count, (int32)1);
			}
		}
		edt_close(existing);
		edt_close(fresh);
	}
}


TEST(EditorNewEventSavesFile)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-new"));
	EventWindow* window = rig.OpenNew(kEdNoon, kEdNoon + 3600);
	CHECK(edt_state(window) == kEventWindowReady);
	bool isNew = false;
	with_lock(window, [&]() {
		isNew = window->IsNew();
		CHECK_STR_EQ(window->Title(), "New event");
	});
	CHECK(isNew);
	// The fields in the zone (UTC+1) and the locale's formats.
	CHECK_STR_EQ(edt_text(window, kUiEventTitle).String(), "");
	CHECK_STR_EQ(edt_text(window, kUiEventStartDate).String(), "10/11/2026");
	CHECK_STR_EQ(edt_text(window, kUiEventStartTime).String(), "13:00");
	CHECK_STR_EQ(edt_text(window, kUiEventEndDate).String(), "10/11/2026");
	CHECK_STR_EQ(edt_text(window, kUiEventEndTime).String(), "14:00");
	CHECK_STR_EQ(edt_marked(window, kUiEventCalendar).String(),
		kEdtSyncedName);
	CHECK_STR_EQ(edt_marked(window, kUiEventAlert).String(), "None");
	CHECK(edt_enabled(window, kUiEventCalendar));
	CHECK(!edt_visible(window, kUiEventDelete));
	CHECK(!edt_visible(window, kUiEventSync));
	CHECK(!edt_visible(window, kUiEventStale));
	CHECK(!edt_visible(window, kUiEventError));
	CHECK(edt_enabled(window, kUiEventSave));

	edt_set_text(window, kUiEventTitle, "Planning");
	edt_set_text(window, kUiEventLocation, "Room 4");
	edt_set_text(window, kUiEventNotes, "Agenda first");
	edt_set_text(window, kUiEventEndTime, "14:30");
	CHECK(edt_choose_alert(window, 15));
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));
	CHECK(rig.Asked().empty());

	std::vector<std::string> entries = ed_entries(rig.synced);
	CHECK_EQ(entries.size(), (size_t)1);
	std::string path = rig.synced + "/2026-11-10 Planning.ics";
	CHECK(path_exists(path));
	// The kit's reader sees what the window wrote; no PIM:* identity.
	CalEventAttributes attributes;
	CHECK(read_attributes(path, &attributes));
	CHECK_STR_EQ(attributes.summary.String(), "Planning");
	CHECK_STR_EQ(attributes.location.String(), "Room 4");
	CHECK_STR_EQ(attributes.description.String(), "Agenda first");
	CHECK_STR_EQ(attributes.calendar.String(), kEdtSyncedName);
	CHECK(attributes.hasStart);
	CHECK_EQ(attributes.start, kEdNoon);
	CHECK_EQ(attributes.end, kEdNoon + 5400);
	CHECK(!attributes.allDay);
	CHECK_EQ(ed_count_pim(path), (int32)0);
	std::string content = ed_content(path);
	CHECK(contains(content, "TRIGGER:-PT15M\r\n"));
	CHECK(contains(content, "DTSTART:20261110T120000Z\r\n"));
	CHECK(contains(content, "DTEND:20261110T133000Z\r\n"));
	CHECK(!contains(content, "LAST-MODIFIED"));

	// The application learns the calendar used; one undo step.
	CHECK(wait_until([&]() {
		return rig.app->Count(kEventWindowMsgCalendarUsed) == 1;
	}));
	std::vector<BMessage> messages = rig.app->Messages();
	CHECK_STR_EQ(messages[0].GetString("key", ""), synced_key().c_str());
	CHECK_EQ(rig.CountUndo(), (int32)1);
}


TEST(EditorNewEventNamesAreUnique)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-unique"));
	for (int32 i = 0; i < 2; i++) {
		EventWindow* window = rig.OpenNew(kEdNoon, kEdNoon + 3600);
		edt_set_text(window, kUiEventTitle, "Lunch");
		CHECK(edt_choose_calendar(window, local_key(kEdtLocalName).c_str()));
		CHECK(edt_click(window, kUiEventSave));
		CHECK(edt_wait_closed(window));
	}
	CHECK(path_exists(rig.local + "/2026-11-10 Lunch.ics"));
	CHECK(path_exists(rig.local + "/2026-11-10 Lunch (2).ics"));
	CHECK_EQ(ed_entries(rig.local).size(), (size_t)2);
	CHECK_EQ(ed_entries(rig.synced).size(), (size_t)0);
	CHECK(ed_attr_text(rig.local + "/2026-11-10 Lunch.ics", "CAL:uid")
		!= ed_attr_text(rig.local + "/2026-11-10 Lunch (2).ics", "CAL:uid"));
	// The menu's choice is reported as the calendar used.
	std::vector<BMessage> messages = rig.app->Messages();
	CHECK_EQ(messages.size(), (size_t)2);
	CHECK_STR_EQ(messages[1].GetString("key", ""),
		local_key(kEdtLocalName).c_str());
}


TEST(EditorAllDayNewEvent)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-allday"));
	// 14 November, all day (UTC midnights, end exclusive).
	int64 day = kEdNoon - 12 * 3600 + 4 * kCalSecondsPerDay;
	EventWindow* window = rig.OpenNew(day, day + kCalSecondsPerDay, true);
	bool allDay = false;
	with_lock(window, [&]() {
		allDay = dynamic_cast<BCheckBox*>(window->FindView(kUiEventAllDay))
			->Value() == B_CONTROL_ON;
	});
	CHECK(allDay);
	CHECK(!edt_visible(window, kUiEventStartTime));
	CHECK(!edt_visible(window, kUiEventEndTime));
	CHECK_STR_EQ(edt_text(window, kUiEventStartDate).String(), "14/11/2026");
	CHECK_STR_EQ(edt_text(window, kUiEventEndDate).String(), "14/11/2026");
	edt_set_text(window, kUiEventTitle, "Trip");
	edt_set_text(window, kUiEventEndDate, "15/11/2026");
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));
	std::string path = rig.synced + "/2026-11-14 Trip.ics";
	std::string content = ed_content(path);
	CHECK(contains(content, "DTSTART;VALUE=DATE:20261114\r\n"));
	CHECK(contains(content, "DTEND;VALUE=DATE:20261116\r\n"));
	CalEventAttributes attributes;
	CHECK(read_attributes(path, &attributes));
	CHECK(attributes.allDay);
}


TEST(EditorSyncedEventEdit)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-synced"));
	std::string path = ed_store_synced(rig.synced, kEdtFileName,
		ed_event_text("Lunch", "ORGANIZER:mailto:boss@em.test\r\n"
			"ATTENDEE:mailto:ann@em.test\r\n"));
	CHECK(!path.empty());
	BString serverHash = ed_attr_text(path, CAL_ATTR_PIM_HASH).c_str();
	ino_t before = ed_inode(path);

	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	with_lock(window, [&]() {
		CHECK_STR_EQ(window->Title(), "Lunch");
		CHECK(!window->IsViewOnly());
	});
	CHECK_STR_EQ(edt_text(window, kUiEventTitle).String(), "Lunch");
	CHECK_STR_EQ(edt_text(window, kUiEventStartTime).String(), "13:00");
	// The calendar of a synced event cannot change.
	CHECK_STR_EQ(edt_marked(window, kUiEventCalendar).String(),
		kEdtSyncedName);
	CHECK(!edt_enabled(window, kUiEventCalendar));
	CHECK(edt_enabled(window, kUiEventTitle));
	CHECK(edt_enabled(window, kUiEventDelete));
	// The read-only lines: people and the sync line (the pull left an
	// error).
	CHECK(edt_visible(window, kUiEventPeople));
	BString people = edt_text(window, kUiEventPeople);
	CHECK(contains(people, "boss@em.test"));
	CHECK(contains(people, "ann@em.test"));
	CHECK_STR_EQ(edt_text(window, kUiEventSync).String(),
		"Not synced: push failed");
	CHECK(!edt_visible(window, kUiEventNote));
	CHECK(!edt_visible(window, kUiEventRepeat));

	edt_set_text(window, kUiEventTitle, "Lunch at one");
	edt_set_text(window, kUiEventStartTime, "14:00");
	edt_set_text(window, kUiEventEndTime, "15:00");
	CHECK(edt_choose_alert(window, 10));
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));

	// Same name, new node, the new content with the unknown property.
	CHECK_EQ(ed_entries(rig.synced).size(), (size_t)1);
	CHECK(path_exists(path));
	CHECK(ed_inode(path) != before);
	std::string content = ed_content(path);
	CHECK(contains(content, "SUMMARY:Lunch at one\r\n"));
	CHECK(contains(content, "DTSTART:20261110T130000Z\r\n"));
	CHECK(contains(content, "DTEND:20261110T140000Z\r\n"));
	CHECK(contains(content, "TRIGGER:-PT10M\r\n"));
	CHECK(contains(content, "X-EM-TEST;X-P=1:keep me\r\n"));
	CHECK(contains(content, "ATTENDEE:mailto:ann@em.test\r\n"));
	CHECK(!contains(content, "LAST-MODIFIED"));
	// The identity and the base hash kept; dirty; no error.
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_HREF), std::string(kEdHref));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_ETAG), std::string(kEdEtag));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_ACCOUNT),
		std::string(kEdAccount));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_HASH),
		std::string(serverHash.String()));
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);
	CHECK(!ed_has_attr(path, CAL_ATTR_PIM_ERROR));
	CHECK_EQ(ed_attr_text(path, "META:x"), std::string("fax"));
	CalEventAttributes attributes;
	CHECK(read_attributes(path, &attributes));
	CHECK_STR_EQ(attributes.summary.String(), "Lunch at one");
	CHECK_EQ(attributes.start, kEdNoon + 3600);

	CHECK_EQ(rig.CountUndo(), (int32)1);
	// No calendar report for an edit.
	CHECK_EQ(rig.app->Count(kEventWindowMsgCalendarUsed), (int32)0);
}


TEST(EditorUnchangedTimesStayExact)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-exact"));
	// A start with seconds: the fields show minutes only, an edit of the
	// title must not move it.
	std::string text = ed_event_text("Lunch");
	size_t at = text.find("DTSTART:20261110T120000Z");
	text.replace(at, 24, "DTSTART:20261110T120030Z");
	std::string path = ed_store_synced(rig.synced, kEdtFileName, text);
	CHECK(!path.empty());
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	edt_set_text(window, kUiEventTitle, "Lunch!");
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));
	std::string content = ed_content(path);
	CHECK(contains(content, "DTSTART:20261110T120030Z\r\n"));
	CHECK(contains(content, "SUMMARY:Lunch!\r\n"));
}


TEST(EditorLocalEventMovesCalendar)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-local"));
	std::string path = store_local(rig, rig.local, "Dentist");
	CHECK(!path.empty());
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	CHECK_STR_EQ(edt_text(window, kUiEventSync).String(),
		"Local calendar, not synced");
	CHECK(edt_enabled(window, kUiEventCalendar));
	CHECK_STR_EQ(edt_marked(window, kUiEventCalendar).String(),
		kEdtLocalName);
	CHECK(edt_choose_calendar(window, local_key(kEdtTripsName).c_str()));
	bool changes = false;
	with_lock(window, [&]() { changes = window->HasChanges(); });
	CHECK(changes);
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));
	CHECK(!path_exists(path));
	std::string moved = rig.trips + "/" + BPath(path.c_str()).Leaf();
	CHECK(path_exists(moved));
	CHECK_EQ(ed_count_pim(moved), (int32)0);
	CHECK_EQ(ed_attr_text(moved, "CAL:calendar"), std::string(kEdtTripsName));
}


TEST(EditorViewOnlyEvent)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-viewonly"));
	std::string path = ed_store_synced(rig.synced, kEdtFileName,
		ed_event_text("Standup", "RECURRENCE-ID:20261110T120000Z\r\n"), true);
	CHECK(!path.empty());
	std::string original = ed_content(path);
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	bool viewOnly = false;
	with_lock(window, [&]() { viewOnly = window->IsViewOnly(); });
	CHECK(viewOnly);
	CHECK(edt_visible(window, kUiEventNote));
	CHECK_STR_EQ(edt_text(window, kUiEventNote).String(),
		"Repeating events cannot be changed yet.");
	// No master in reach: the repeat line just says so.
	CHECK_STR_EQ(edt_text(window, kUiEventRepeat).String(), "Repeats");
	const char* const controls[] = { kUiEventTitle, kUiEventCalendar,
		kUiEventAllDay, kUiEventStartDate, kUiEventStartTime,
		kUiEventEndDate, kUiEventEndTime, kUiEventLocation, kUiEventAlert,
		kUiEventNotes, kUiEventSave, kUiEventDelete };
	for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); i++) {
		if (edt_enabled(window, controls[i]))
			printf("    %s is enabled\n", controls[i]);
		CHECK(!edt_enabled(window, controls[i]));
	}
	CHECK(edt_enabled(window, kUiEventCancel));
	// The window's Save and Delete messages (Alt+S, Alt+Delete) do
	// nothing, closing asks nothing, nothing is written.
	window->PostMessage('EwSv');
	window->PostMessage('EwDl');
	CHECK(edt_sync(window));
	CHECK(edt_click(window, kUiEventCancel));
	CHECK(edt_wait_closed(window));
	CHECK(rig.Asked().empty());
	CHECK_EQ(ed_content(path), original);
	CHECK(!ed_has_attr(path, CAL_ATTR_PIM_DIRTY));
	CHECK_EQ(rig.CountUndo(), (int32)0);
}


TEST(EditorViewOnlyFindsMasterRule)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-master"));
	// The master (readonly, an RRULE, no RECURRENCE-ID) and one occurrence,
	// as the daemon materialises a series; the store holds both.
	std::string master = ed_store_synced(rig.synced, "2026-11-10 Standup.ics",
		ed_event_text("Standup", "RRULE:FREQ=WEEKLY;BYDAY=TU\r\n"), true);
	std::string occurrence = ed_store_synced(rig.synced,
		"2026-11-10 Standup (2).ics", ed_event_text("Standup",
			"RECURRENCE-ID:20261110T120000Z\r\n"), true);
	CHECK(!master.empty() && !occurrence.empty());
	EdtQuerySource* source = new EdtQuerySource();
	std::vector<std::string> hits;
	hits.push_back(master);
	hits.push_back(occurrence);
	source->SetHits(hits);
	CalEventStore* store = new CalEventStore(source, rig.root.c_str(),
		&rig.zone);
	store->Run();
	store->SetVisibleRange(kEdNoon - kCalSecondsPerDay,
		kEdNoon + kCalSecondsPerDay);
	CHECK(wait_until([&]() {
		CalStoreStatus status;
		store->GetStatus(&status);
		return status.loaded && status.count == 2;
	}));
	EventWindowContext context = rig.Context();
	context.store = store;
	rig.UseContext(context);

	EventWindow* window = rig.Open(occurrence);
	CHECK(edt_wait_ready(window));
	CHECK(wait_until([&]() {
		return edt_text(window, kUiEventRepeat)
			== "Repeats every week on Tuesday";
	}));
	edt_close(window);
	if (store->Lock())
		store->Quit();
}


// A subscription's mirror (the hand-made Subscriptions/Holidays,
// standalone-calendar.md 5.5): a marked file and the user's own file in
// the marked directory open view-only with the subscription's note, no
// sync line, every control but Cancel disabled, and nothing is written.
TEST(EditorMirroredEventIsViewOnly)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-mirror"));
	std::string mirror = copy_holidays(rig.root);
	CHECK(!mirror.empty());
	CHECK_STATUS(rig.sources->Rescan(), B_OK);
	const char* const names[] = { kHolidaysMarket, kHolidaysNote };
	for (size_t n = 0; n < sizeof(names) / sizeof(names[0]); n++) {
		std::string path = mirror + "/" + names[n];
		std::string original = ed_content(path);
		EventWindow* window = rig.Open(path);
		CHECK(edt_wait_ready(window));
		bool viewOnly = false;
		with_lock(window, [&]() { viewOnly = window->IsViewOnly(); });
		CHECK(viewOnly);
		CHECK(edt_visible(window, kUiEventNote));
		CHECK_STR_EQ(edt_text(window, kUiEventNote).String(),
			"This event is part of the subscription \"Holidays\", which "
			"is read-only.");
		CHECK(!edt_visible(window, kUiEventSync));
		CHECK_STR_EQ(edt_marked(window, kUiEventCalendar).String(),
			"Holidays");
		const char* const controls[] = { kUiEventTitle, kUiEventCalendar,
			kUiEventAllDay, kUiEventStartDate, kUiEventStartTime,
			kUiEventEndDate, kUiEventEndTime, kUiEventLocation,
			kUiEventAlert, kUiEventNotes, kUiEventSave, kUiEventDelete };
		for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); i++) {
			if (edt_enabled(window, controls[i]))
				printf("    %s is enabled\n", controls[i]);
			CHECK(!edt_enabled(window, controls[i]));
		}
		CHECK(edt_enabled(window, kUiEventCancel));
		window->PostMessage('EwSv');
		window->PostMessage('EwDl');
		CHECK(edt_sync(window));
		CHECK(edt_click(window, kUiEventCancel));
		CHECK(edt_wait_closed(window));
		CHECK(rig.Asked().empty());
		CHECK_EQ(ed_content(path), original);
		CHECK(path_exists(path));
	}
	CHECK_EQ(rig.CountUndo(), (int32)0);
	CHECK_EQ(ed_entries(rig.trash).size(), (size_t)0);
}


// A mirrored event whose zone only the sync program's resolver knows (a
// Windows name outside CalEventZones; fixtures/tokyo-zone.ics): Derive
// refuses it, so the view-only window takes the times the sync program
// stored in CAL:start and CAL:end. The same file outside a mirror still
// fails to open: nothing but a mirror's own attributes is trusted.
TEST(EditorMirroredEventInAResolverOnlyZone)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-mirror-zone"));
	std::string mirror = copy_holidays(rig.root);
	CHECK(!mirror.empty());
	std::string text;
	CHECK(read_text_file(std::string(EM_TOP_DIR)
		+ "/tests/unit/calendar_editor/fixtures/tokyo-zone.ics", &text));
	CalICalComponent calendar;
	CalEventAttributes derived;
	BString error;
	CHECK_STATUS(CalICalendar::Parse(text.c_str(), text.size(), &calendar,
		&error), B_OK);
	CHECK_STATUS(CalEventAttributes::Derive(calendar, "", &derived, &error),
		B_NOT_SUPPORTED);

	// 2026-11-10 23:00 to 24:00 in Tokyo (UTC+9) is 14:00 to 15:00 UTC.
	const int64 start = 1794319200;
	const int64 end = start + 3600;
	std::string path = mirror + "/2026-11-10 Call with Tokyo.ics";
	CHECK(write_file(path, text));
	{
		BNode node(path.c_str());
		CHECK_STATUS(node.InitCheck(), B_OK);
		int32 marked = 1;
		bool allDay = false;
		BString type("text/calendar");
		CHECK(node.WriteAttrString("BEOS:TYPE", &type) == B_OK);
		CHECK(node.WriteAttr(CAL_ATTR_READONLY, B_INT32_TYPE, 0, &marked,
			sizeof(marked)) == (ssize_t)sizeof(marked));
		CHECK(node.WriteAttr("CAL:start", B_INT64_TYPE, 0, &start,
			sizeof(start)) == (ssize_t)sizeof(start));
		CHECK(node.WriteAttr("CAL:end", B_INT64_TYPE, 0, &end, sizeof(end))
			== (ssize_t)sizeof(end));
		CHECK(node.WriteAttr("CAL:allday", B_BOOL_TYPE, 0, &allDay,
			sizeof(allDay)) == (ssize_t)sizeof(allDay));
	}
	CHECK_STATUS(rig.sources->Rescan(), B_OK);

	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	bool viewOnly = false;
	with_lock(window, [&]() { viewOnly = window->IsViewOnly(); });
	CHECK(viewOnly);
	CHECK_STR_EQ(edt_text(window, kUiEventTitle).String(), "Call with Tokyo");
	// In the rig's zone, UTC+1.
	CHECK_STR_EQ(edt_text(window, kUiEventStartDate).String(), "10/11/2026");
	CHECK_STR_EQ(edt_text(window, kUiEventStartTime).String(), "15:00");
	CHECK_STR_EQ(edt_text(window, kUiEventEndDate).String(), "10/11/2026");
	CHECK_STR_EQ(edt_text(window, kUiEventEndTime).String(), "16:00");
	CHECK(!edt_enabled(window, kUiEventSave));
	edt_close(window);

	std::string local = rig.local + "/2026-11-10 Call with Tokyo.ics";
	CHECK(write_file(local, text));
	window = rig.Open(local);
	CHECK(wait_until([&]() {
		return edt_state(window) == kEventWindowFailed; }));
	edt_close(window);
}


// The calendar menu offers no read-only calendar: not for a new event,
// even when it is the default calendar, and not as a move target of a
// local event.
TEST(EditorPickerSkipsReadOnlyCalendars)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-picker"));
	std::string mirror = copy_holidays(rig.root);
	CHECK(!mirror.empty());
	CHECK_STATUS(rig.sources->Rescan(), B_OK);
	CHECK(rig.sources->FindSource(kHolidaysKey, NULL));
	EventWindowContext context = rig.Context();
	context.defaultCalendar = kHolidaysKey;
	rig.UseContext(context);

	EventWindow* window = rig.OpenNew(kEdNoon, kEdNoon + 3600);
	CHECK(edt_state(window) == kEventWindowReady);
	CHECK(!edt_choose_calendar(window, kHolidaysKey));
	// The first writable calendar instead; one account, so plain names.
	CHECK_STR_EQ(edt_marked(window, kUiEventCalendar).String(),
		kEdtSyncedName);
	CHECK(edt_choose_calendar(window, (BString(kEdtAccountDir) << "/"
		<< kEdtTripsName).String()));
	edt_close(window);

	std::string path = rig.local + "/" + kEdtFileName;
	CHECK(write_file(path, ed_event_text("Lunch")));
	window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	CHECK(edt_enabled(window, kUiEventCalendar));
	CHECK(!edt_choose_calendar(window, kHolidaysKey));
	edt_close(window);
	CHECK_EQ(ed_entries(mirror).size(), (size_t)3);
}


TEST(EditorValidationMessages)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-validate"));
	EventWindow* window = rig.OpenNew(kEdNoon, kEdNoon + 3600);

	struct Case {
		const char*	field;
		const char*	text;
		const char*	message;
	};
	const Case cases[] = {
		{ kUiEventEndDate, "09/11/2026", "The event ends before it starts." },
		{ kUiEventEndTime, "12:00", "The event ends before it starts." },
		{ kUiEventStartDate, "31/02/2026",
			"The start is not a valid date and time." },
		{ kUiEventStartTime, "25:00",
			"The start is not a valid date and time." },
		{ kUiEventEndTime, "noon", "The end is not a valid date and time." },
		{ kUiEventEndDate, "tomorrow",
			"The end is not a valid date and time." }
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		std::string previous = edt_text(window, cases[i].field).String();
		edt_set_text(window, cases[i].field, cases[i].text);
		CHECK(edt_click(window, kUiEventSave));
		CHECK(edt_sync(window));
		CHECK(edt_visible(window, kUiEventError));
		CHECK_STR_EQ(edt_text(window, kUiEventError).String(),
			cases[i].message);
		edt_set_text(window, cases[i].field, previous.c_str());
	}

	// All-day: the last day before the first.
	with_lock(window, [&]() {
		dynamic_cast<BCheckBox*>(window->FindView(kUiEventAllDay))
			->SetValue(B_CONTROL_ON);
	});
	edt_set_text(window, kUiEventEndDate, "09/11/2026");
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_sync(window));
	CHECK_STR_EQ(edt_text(window, kUiEventError).String(),
		"The last day is before the first day.");

	// Nothing was written; the window is still open and ready.
	CHECK_EQ(ed_entries(rig.synced).size(), (size_t)0);
	CHECK(edt_state(window) == kEventWindowReady);
	edt_close(window);
}


TEST(EditorCancelWithChangesAsks)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-cancel"));
	std::string path = ed_store_synced(rig.synced, kEdtFileName,
		ed_event_text("Lunch"));
	std::string original = ed_content(path);

	// Unchanged: Cancel closes without a question.
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	CHECK(edt_click(window, kUiEventCancel));
	CHECK(edt_wait_closed(window));
	CHECK(rig.Asked().empty());

	// Changed: Cancel asks; "Keep editing" keeps the window and the draft.
	window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	edt_set_text(window, kUiEventLocation, "Canteen");
	rig.Answer(0);
	CHECK(edt_click(window, kUiEventCancel));
	CHECK(wait_until([&]() { return rig.Asked().size() == 1; }));
	CHECK(edt_sync(window));
	CHECK(BMessenger(window).IsValid());
	CHECK_STR_EQ(edt_text(window, kUiEventLocation).String(), "Canteen");
	CHECK(rig.Asked()[0] == kEventAlertDiscard);
	CHECK_STR_EQ(rig.AskedTexts()[0].String(),
		"Discard the changes to this event?");

	// "Discard" closes and writes nothing.
	rig.Answer(1);
	CHECK(edt_click(window, kUiEventCancel));
	CHECK(edt_wait_closed(window));
	CHECK_EQ(rig.Asked().size(), (size_t)2);
	CHECK_EQ(ed_content(path), original);
	CHECK(!ed_has_attr(path, CAL_ATTR_PIM_DIRTY));
	CHECK_EQ(rig.CountUndo(), (int32)0);
}


TEST(EditorDeleteConfirmation)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-delete"));
	std::string path = ed_store_synced(rig.synced, kEdtFileName,
		ed_event_text("Lunch"));

	// Cancel: nothing moves.
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	rig.Answer(0);
	CHECK(edt_click(window, kUiEventDelete));
	CHECK(wait_until([&]() { return rig.Asked().size() == 1; }));
	CHECK(rig.Asked()[0] == kEventAlertDelete);
	CHECK_STR_EQ(rig.AskedTexts()[0].String(),
		"The event is moved to the Trash.");
	CHECK(edt_sync(window));
	CHECK(path_exists(path));
	CHECK(BMessenger(window).IsValid());

	// Move to Trash: the file goes to the scratch Trash with its identity,
	// the window closes, the application hears that it may ask again.
	rig.Answer(2);
	CHECK(edt_click(window, kUiEventDelete));
	CHECK(edt_wait_closed(window));
	CHECK(!path_exists(path));
	std::string trashed = rig.trash + "/" + kEdtFileName;
	CHECK(path_exists(trashed));
	CHECK_EQ(ed_attr_text(trashed, CAL_ATTR_PIM_HREF), std::string(kEdHref));
	CHECK(wait_until([&]() {
		return rig.app->Count(kEventWindowMsgDeleteConfirmed) == 1;
	}));
	CHECK(rig.app->Messages()[0].GetBool("ask_again", false));
	CHECK_EQ(rig.CountUndo(), (int32)1);

	// A local event: the same text; "Don't ask again" is reported.
	std::string local = store_local(rig, rig.local, "Dentist");
	window = rig.Open(local);
	CHECK(edt_wait_ready(window));
	rig.Answer(1);
	CHECK(edt_click(window, kUiEventDelete));
	CHECK(edt_wait_closed(window));
	CHECK_STR_EQ(rig.AskedTexts()[2].String(),
		"The event is moved to the Trash.");
	CHECK(!path_exists(local));
	CHECK(wait_until([&]() {
		return rig.app->Count(kEventWindowMsgDeleteConfirmed) == 2;
	}));
	CHECK(!rig.app->Messages()[1].GetBool("ask_again", true));

	// Not asked when the application says so.
	std::string third = store_local(rig, rig.local, "Haircut");
	EventWindowContext context = rig.Context();
	context.confirmDeletes = false;
	rig.UseContext(context);
	window = rig.Open(third);
	CHECK(edt_wait_ready(window));
	CHECK(edt_click(window, kUiEventDelete));
	CHECK(edt_wait_closed(window));
	CHECK_EQ(rig.Asked().size(), (size_t)3);
	CHECK(!path_exists(third));
}


TEST(EditorStaleSaveKeepMine)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-stale-keep"));
	std::string path = ed_store_synced(rig.synced, kEdtFileName,
		ed_event_text("Lunch"));
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	edt_set_text(window, kUiEventTitle, "Lunch at one");

	// A pull replaces the file meanwhile: the save is refused, the bar
	// shows, nothing is overwritten.
	CHECK(ed_simulate_pull(path, ed_event_text("Lunch (server)")));
	std::string pulled = ed_content(path);
	CHECK(edt_click(window, kUiEventSave));
	CHECK(wait_until([&]() { return edt_visible(window, kUiEventStale); }));
	bool stale = false;
	with_lock(window, [&]() { stale = window->IsStale(); });
	CHECK(stale);
	CHECK(BMessenger(window).IsValid());
	CHECK_EQ(ed_content(path), pulled);
	CHECK(!ed_has_attr(path, CAL_ATTR_PIM_DIRTY));
	CHECK(!edt_enabled(window, kUiEventSave));
	CHECK_STR_EQ(edt_text(window, kUiEventTitle).String(), "Lunch at one");
	CHECK_STR_EQ(edt_text(window, kUiEventStaleText).String(),
		"This event was changed outside this window.");
	CHECK_EQ(rig.CountUndo(), (int32)0);

	// Keep my version: the draft stays, the next save goes on top of the
	// server's version.
	CHECK(edt_click(window, kUiEventStaleKeep));
	CHECK(wait_until([&]() {
		return !edt_visible(window, kUiEventStale)
			&& edt_state(window) == kEventWindowReady;
	}));
	CHECK_STR_EQ(edt_text(window, kUiEventTitle).String(), "Lunch at one");
	CHECK(edt_enabled(window, kUiEventSave));
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));
	std::string content = ed_content(path);
	CHECK(contains(content, "SUMMARY:Lunch at one\r\n"));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_ETAG), std::string("ck-ed-2"));
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);
	CHECK_EQ(rig.CountUndo(), (int32)1);
}


TEST(EditorStaleSaveReload)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-stale-reload"));
	std::string path = ed_store_synced(rig.synced, kEdtFileName,
		ed_event_text("Lunch"));
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	edt_set_text(window, kUiEventTitle, "Lunch at one");
	CHECK(ed_simulate_pull(path, ed_event_text("Lunch (server)")));
	std::string pulled = ed_content(path);
	CHECK(edt_click(window, kUiEventSave));
	CHECK(wait_until([&]() { return edt_visible(window, kUiEventStale); }));

	// Reload: the server's version, the draft dropped, nothing written.
	CHECK(edt_click(window, kUiEventStaleReload));
	CHECK(wait_until([&]() {
		return edt_text(window, kUiEventTitle) == "Lunch (server)";
	}));
	CHECK(!edt_visible(window, kUiEventStale));
	bool changes = true;
	with_lock(window, [&]() { changes = window->HasChanges(); });
	CHECK(!changes);
	CHECK(edt_click(window, kUiEventCancel));
	CHECK(edt_wait_closed(window));
	CHECK(rig.Asked().empty());
	CHECK_EQ(ed_content(path), pulled);
}


TEST(EditorPushedSameContentIsTaken)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-same"));
	std::string text = ed_event_text("Lunch");
	std::string path = ed_store_synced(rig.synced, kEdtFileName, text);
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	edt_set_text(window, kUiEventTitle, "Lunch at one");
	// The daemon rewrote the file with the same content and a new change
	// key (a new node): not a change the user has to decide on.
	ino_t before = ed_inode(path);
	CHECK(ed_simulate_pull(path, text));
	CHECK(ed_inode(path) != before);
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));
	CHECK(contains(ed_content(path), "SUMMARY:Lunch at one\r\n"));
	CHECK_EQ(ed_attr_text(path, CAL_ATTR_PIM_ETAG), std::string("ck-ed-2"));
	CHECK_EQ(ed_attr_number(path, CAL_ATTR_PIM_DIRTY), (int64)1);
}


TEST(EditorLiveBatchReloadsUnchangedDraft)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-live"));
	std::string path = ed_store_synced(rig.synced, kEdtFileName,
		ed_event_text("Lunch"));
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	CHECK(ed_simulate_pull(path, ed_event_text("Lunch moved")));
	post_live_batch(window);
	CHECK(wait_until([&]() {
		return edt_text(window, kUiEventTitle) == "Lunch moved";
	}));
	CHECK(!edt_visible(window, kUiEventStale));
	with_lock(window, [&]() { CHECK_STR_EQ(window->Title(), "Lunch moved"); });

	// With a changed draft the same news shows the bar instead.
	edt_set_text(window, kUiEventLocation, "Canteen");
	CHECK(ed_simulate_pull(path, ed_event_text("Lunch moved again")));
	post_live_batch(window);
	CHECK(wait_until([&]() { return edt_visible(window, kUiEventStale); }));
	CHECK_STR_EQ(edt_text(window, kUiEventTitle).String(), "Lunch moved");
	CHECK_STR_EQ(edt_text(window, kUiEventLocation).String(), "Canteen");
	edt_close(window);
}


TEST(EditorStoreBatchTriggersCheck)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-store"));
	std::string path = ed_store_synced(rig.synced, kEdtFileName,
		ed_event_text("Lunch"));
	EdtQuerySource* source = new EdtQuerySource();
	std::vector<std::string> hits(1, path);
	source->SetHits(hits);
	CalEventStore* store = new CalEventStore(source, rig.root.c_str(),
		&rig.zone);
	store->Run();
	store->SetVisibleRange(kEdNoon - kCalSecondsPerDay,
		kEdNoon + kCalSecondsPerDay);
	CHECK(wait_until([&]() {
		CalStoreStatus status;
		store->GetStatus(&status);
		return status.loaded && status.count == 1;
	}));
	EventWindowContext context = rig.Context();
	context.store = store;
	rig.UseContext(context);
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));

	// The daemon's rewrite reaches the store's live query; the window
	// rereads its file.
	CHECK(ed_simulate_pull(path, ed_event_text("Lunch moved")));
	source->SetHits(hits);
	entry_ref ref = ed_ref(path);
	BMessage update(B_QUERY_UPDATE);
	update.AddInt32("opcode", B_ENTRY_CREATED);
	update.AddInt32("device", ref.device);
	update.AddInt64("directory", ref.directory);
	update.AddInt64("node", ed_inode(path));
	update.AddString("name", ref.name);
	source->Target().SendMessage(&update);
	CHECK(wait_until([&]() {
		return edt_text(window, kUiEventTitle) == "Lunch moved";
	}));
	edt_close(window);
	if (store->Lock())
		store->Quit();
}


TEST(EditorFailedWriteShownInline)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-fault"));
	std::string path = ed_store_synced(rig.synced, kEdtFileName,
		ed_event_text("Lunch"));
	std::string original = ed_content(path);
	EventWindow* window = rig.Open(path);
	CHECK(edt_wait_ready(window));
	edt_set_text(window, kUiEventTitle, "Lunch at one");

	CalPimStore::SetWriteFaultForTesting(CalPimStore::FAULT_BEFORE_RENAME);
	CHECK(edt_click(window, kUiEventSave));
	CHECK(wait_until([&]() { return edt_visible(window, kUiEventError); }));
	BString error = edt_text(window, kUiEventError);
	CHECK(contains(error, "Could not save the event: "));
	CHECK(contains(error, strerror(B_INTERRUPTED)));
	// The window stays, the draft is kept, the old file is complete.
	CHECK(BMessenger(window).IsValid());
	CHECK(edt_state(window) == kEventWindowReady);
	CHECK_STR_EQ(edt_text(window, kUiEventTitle).String(), "Lunch at one");
	CHECK_EQ(ed_content(path), original);
	CHECK_EQ(rig.CountUndo(), (int32)0);

	// The kept draft saves once the fault is gone.
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));
	CHECK(contains(ed_content(path), "SUMMARY:Lunch at one\r\n"));
	CHECK_EQ(rig.CountUndo(), (int32)1);
}


TEST(EditorFailedCreateShownInline)
{
	EdtRig rig;
	CHECK(rig.SetUp("editor-fault-create"));
	EventWindow* window = rig.OpenNew(kEdNoon, kEdNoon + 3600);
	edt_set_text(window, kUiEventTitle, "Planning");
	CalPimStore::SetWriteFaultForTesting(CalPimStore::FAULT_AFTER_CONTENT);
	CHECK(edt_click(window, kUiEventSave));
	CHECK(wait_until([&]() { return edt_visible(window, kUiEventError); }));
	CHECK(contains(edt_text(window, kUiEventError), strerror(B_INTERRUPTED)));
	CHECK(BMessenger(window).IsValid());
	CHECK_STR_EQ(edt_text(window, kUiEventTitle).String(), "Planning");
	CHECK(!path_exists(rig.synced + "/2026-11-10 Planning.ics"));
	CHECK(edt_click(window, kUiEventSave));
	CHECK(edt_wait_closed(window));
	CHECK(path_exists(rig.synced + "/2026-11-10 Planning.ics"));
}
