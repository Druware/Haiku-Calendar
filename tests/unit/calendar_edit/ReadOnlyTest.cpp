/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// A subscription's mirror is never written (standalone-calendar.md 5.5,
// area calendar_edit): CalPimStore::CheckWritable reads the CAL:readonly
// marker; CalEventWriter::Load reports a marked file and a file in a
// marked directory as sourceReadOnly; and every write path (Update in
// place and with a move, Save, Delete, Trash, Create, PutBack) refuses
// with B_NOT_ALLOWED a marked file, a file in a marked directory and a
// marked target directory, leaving every file as it was. The mirror is
// the hand-made Subscriptions/Holidays (tests/support/holidays).


#include <stdlib.h>

#include <string>
#include <vector>

#include <Directory.h>
#include <Node.h>
#include <TypeConstants.h>

#include <HaikuCalendar/PimFiles.h>

#include "EditSupport.h"
#include "UnitTest.h"

#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalEventWriter.h"
#include "../../../src/calendar/model/CalTime.h"


namespace {


// A root with Local/Calendar holding one local event, the mirror, and a
// scratch Trash the writer uses.
struct World {
	CalFixedZone	zone;
	CalFixedClock	clock;
	CalEventWriter	writer;
	std::string		root;
	std::string		local;
	std::string		mirror;
	std::string		trash;
	CalSource		localSource;
	CalSource		mirrorSource;
	entry_ref		localEvent;

	World()
		:
		zone(3600),
		clock(kEdNoon),
		writer(zone, clock)
	{
	}

	bool SetUp(const char* name)
	{
		root = reset_scratch(name);
		local = root + "/Local/Calendar";
		trash = root + "/Trash";
		mirror = copy_holidays(root);
		if (mirror.empty() || !ed_make_dir(root + "/Local")
			|| !ed_make_dir(local) || !ed_make_dir(trash))
			return false;
		writer.SetTrashDirectory(trash.c_str());
		localSource = ed_source(local, "Calendar");
		mirrorSource = ed_source(mirror, "Holidays");
		CalEventDraft draft;
		draft.title = "Lunch";
		draft.start = zone.ToLocal(kEdNoon);
		draft.end = zone.ToLocal(kEdNoon + 3600);
		CalWriteResult created;
		if (writer.Create(localSource, draft, &created) != B_OK)
			return false;
		localEvent = created.ref;
		return true;
	}
};


// What a refusal must leave as it was: the content and node of every file
// of the mirror, the local calendar and the Trash.
struct Snapshot {
	std::vector<std::string>	paths;
	std::vector<std::string>	contents;
	std::vector<ino_t>			nodes;

	Snapshot(const World& world)
	{
		const std::string* dirs[] = { &world.mirror, &world.local,
			&world.trash };
		for (size_t d = 0; d < sizeof(dirs) / sizeof(dirs[0]); d++) {
			std::vector<std::string> names = ed_entries(*dirs[d]);
			for (size_t i = 0; i < names.size(); i++) {
				std::string path = *dirs[d] + "/" + names[i];
				paths.push_back(path);
				contents.push_back(ed_content(path));
				nodes.push_back(ed_inode(path));
			}
		}
	}

	bool operator==(const Snapshot& other) const
	{
		return paths == other.paths && contents == other.contents
			&& nodes == other.nodes;
	}
};


bool
set_marker(const std::string& path, type_code type, const void* data,
	size_t size)
{
	BNode node(path.c_str());
	return node.InitCheck() == B_OK
		&& node.WriteAttr(CAL_ATTR_READONLY, type, 0, data, size)
			== (ssize_t)size;
}


}	// namespace


TEST(ReadOnlyCheckWritableReadsTheMarker)
{
	std::string root = reset_scratch("calendar-edit-ro-marker");
	std::string mirror = copy_holidays(root);
	CHECK(!mirror.empty());
	std::string plain = root + "/plain";
	CHECK(ed_make_dir(plain));
	CHECK(write_file(plain + "/a.ics", "x"));

	BNode plainNode(plain.c_str());
	CHECK_STATUS(CalPimStore::CheckWritable(plainNode), B_OK);
	BNode mirrorNode(mirror.c_str());
	CHECK_STATUS(CalPimStore::CheckWritable(mirrorNode), B_NOT_ALLOWED);
	// int32 0 is no marker; another type or size is still one.
	int32 zero = 0;
	CHECK(set_marker(plain, B_INT32_TYPE, &zero, sizeof(zero)));
	CHECK_STATUS(CalPimStore::CheckWritable(plainNode), B_OK);
	CHECK(set_marker(plain + "/a.ics", B_STRING_TYPE, "1", 2));
	BNode marked((plain + "/a.ics").c_str());
	CHECK_STATUS(CalPimStore::CheckWritable(marked), B_NOT_ALLOWED);
	int64 wide = 1;
	CHECK(set_marker(plain + "/a.ics", B_INT64_TYPE, &wide, sizeof(wide)));
	CHECK_STATUS(CalPimStore::CheckWritable(marked), B_NOT_ALLOWED);
	BNode unset;
	CHECK(CalPimStore::CheckWritable(unset) != B_OK);

	// The ref form: the file, or its directory; the leaf need not exist.
	CHECK_STATUS(CalPimStore::CheckWritable(
		ed_ref(mirror + "/" + kHolidaysMarket)), B_NOT_ALLOWED);
	CHECK_STATUS(CalPimStore::CheckWritable(
		ed_ref(mirror + "/" + kHolidaysNote)), B_NOT_ALLOWED);
	CHECK_STATUS(CalPimStore::CheckWritable(ed_ref(mirror + "/new.ics")),
		B_NOT_ALLOWED);
	CHECK_STATUS(CalPimStore::CheckWritable(ed_ref(plain + "/new.ics")),
		B_OK);
	CHECK_STATUS(CalPimStore::CheckWritable(ed_ref(plain + "/a.ics")),
		B_NOT_ALLOWED);
	remove_scratch("calendar-edit-ro-marker");
}


TEST(ReadOnlyLoadReportsTheMirror)
{
	World world;
	CHECK(world.SetUp("calendar-edit-ro-load"));
	CalLoadedEvent loaded;
	CHECK_STATUS(world.writer.Load(
		ed_ref(world.mirror + "/" + kHolidaysMarket), &loaded), B_OK);
	CHECK(loaded.sourceReadOnly);
	CHECK(!loaded.sync.readonly);
	CHECK_STR_EQ(loaded.calendarName.String(), "Holidays");
	CHECK_STR_EQ(loaded.draft.title.String(), "Market Day");
	CHECK_STATUS(world.writer.Load(
		ed_ref(world.mirror + "/" + kHolidaysNote), &loaded), B_OK);
	CHECK(loaded.sourceReadOnly);
	CHECK_STATUS(world.writer.Load(world.localEvent, &loaded), B_OK);
	CHECK(!loaded.sourceReadOnly);
	remove_scratch("calendar-edit-ro-load");
}


// A marked file (Market Day) and the user's own file in the marked
// directory (My own note): every write of the file is refused.
TEST(ReadOnlyWritesRefuseAMarkedFileAndAFileInAMarkedDirectory)
{
	World world;
	CHECK(world.SetUp("calendar-edit-ro-file"));
	const char* const names[] = { kHolidaysMarket, kHolidaysNote };
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		entry_ref ref = ed_ref(world.mirror + "/" + names[i]);
		Snapshot before(world);
		CalLoadedEvent loaded;
		CHECK_STATUS(world.writer.Load(ref, &loaded), B_OK);
		CalEventDraft draft = loaded.draft;
		draft.title = "Changed";
		CalWriteResult result;
		CHECK_STATUS(world.writer.Update(ref, draft, loaded.version,
			&result), B_NOT_ALLOWED);
		CHECK_STATUS(world.writer.Update(ref, draft, loaded.version,
			&result, &world.localSource), B_NOT_ALLOWED);
		entry_ref written;
		CalPimEventVersion version;
		CHECK_STATUS(world.writer.Save(ref, loaded.version, loaded.calendar,
			"Holidays", NULL, &written, &version, NULL), B_NOT_ALLOWED);
		entry_ref target = ed_ref(world.local + "/moved.ics");
		CHECK_STATUS(world.writer.Save(ref, loaded.version, loaded.calendar,
			"Calendar", &target, &written, &version, NULL), B_NOT_ALLOWED);
		CHECK_STATUS(world.writer.Delete(ref, &result), B_NOT_ALLOWED);
		entry_ref trashed;
		CHECK_STATUS(world.writer.Trash(ref, &trashed), B_NOT_ALLOWED);
		CHECK(Snapshot(world) == before);
		CHECK(!ed_has_attr(path_of(ref), CAL_ATTR_PIM_DIRTY));
	}
	remove_scratch("calendar-edit-ro-file");
}


// The marked directory as a target: no create in it, no move into it, no
// put back into it; and a marked file is not put back anywhere.
TEST(ReadOnlyWritesRefuseAMarkedTargetDirectory)
{
	World world;
	CHECK(world.SetUp("calendar-edit-ro-target"));
	Snapshot before(world);

	CalEventDraft draft;
	draft.title = "Mine";
	draft.start = world.zone.ToLocal(kEdNoon);
	draft.end = world.zone.ToLocal(kEdNoon + 3600);
	CalWriteResult result;
	CHECK_STATUS(world.writer.Create(world.mirrorSource, draft, &result),
		B_NOT_ALLOWED);

	CalLoadedEvent loaded;
	CHECK_STATUS(world.writer.Load(world.localEvent, &loaded), B_OK);
	CHECK_STATUS(world.writer.Update(world.localEvent, loaded.draft,
		loaded.version, &result, &world.mirrorSource), B_NOT_ALLOWED);
	entry_ref target = ed_ref(world.mirror + "/moved.ics");
	entry_ref written;
	CalPimEventVersion version;
	CHECK_STATUS(world.writer.Save(world.localEvent, loaded.version,
		loaded.calendar, "Holidays", &target, &written, &version, NULL),
		B_NOT_ALLOWED);
	CHECK(Snapshot(world) == before);

	// Trashed from the local calendar, it does not go back into the
	// mirror, but does go back where it was.
	entry_ref trashed;
	CHECK_STATUS(world.writer.Trash(world.localEvent, &trashed), B_OK);
	entry_ref restored;
	CHECK_STATUS(world.writer.PutBack(trashed, target, &restored),
		B_NOT_ALLOWED);
	CHECK(path_exists(path_of(trashed)));
	CHECK(!path_exists(path_of(target)));
	CHECK_STATUS(world.writer.PutBack(trashed, world.localEvent, &restored),
		B_OK);
	CHECK(Snapshot(world) == before);

	// A marked file in the Trash (Tracker put it there) is not put back.
	std::string copy = world.trash + "/" + kHolidaysMarket;
	std::string command = "cp '" + world.mirror + "/" + kHolidaysMarket
		+ "' '" + copy + "'";
	CHECK(system(command.c_str()) == 0);
	CHECK(ed_has_attr(copy, CAL_ATTR_READONLY));
	CHECK_STATUS(world.writer.PutBack(ed_ref(copy),
		ed_ref(world.local + "/" + kHolidaysMarket), &restored),
		B_NOT_ALLOWED);
	CHECK(path_exists(copy));
	CHECK(!path_exists(world.local + "/" + kHolidaysMarket));
	remove_scratch("calendar-edit-ro-target");
}
