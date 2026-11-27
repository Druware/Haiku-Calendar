/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSubscriptions: subscriptions.settings round trip, unknown fields,
// unreadable, empty and oversized files, the atomic write and its mode,
// validation of what is added and of what is read, DirectoryName
// (standalone-calendar.md 5.3, area sync_settings). Every file is in a
// scratch directory of the build tree.


#include <string.h>
#include <sys/stat.h>

#include <string>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Message.h>

#include <HaikuCalendar/Subscriptions.h>

#include "UnitTest.h"

#include "../../support/ScratchUtil.h"


namespace {


const char* const kTempName = ".subscriptions.settings.tmp";
const char* const kIdA = "0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d";
const char* const kIdB = "1b2c3d4e-5f6a-4b7c-9d8e-0f1a2b3c4d5e";


std::string
file_path(const std::string& directory)
{
	return directory + "/" + CalSubscriptions::kFileName;
}


status_t
write_raw(const std::string& path, const void* data, size_t size)
{
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	ssize_t written = size > 0 ? file.Write(data, size) : 0;
	if (written < 0)
		return (status_t)written;
	return (size_t)written == size ? B_OK : B_IO_ERROR;
}


status_t
write_message(const std::string& path, const BMessage& message)
{
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	return status == B_OK ? message.Flatten(&file) : status;
}


status_t
read_message(const std::string& path, BMessage* message)
{
	BFile file(path.c_str(), B_READ_ONLY);
	status_t status = file.InitCheck();
	return status == B_OK ? message->Unflatten(&file) : status;
}


int32
count_entries(const std::string& directory)
{
	BDirectory dir(directory.c_str());
	return dir.InitCheck() == B_OK ? dir.CountEntries() : -1;
}


CalSubscription
make(const char* name, const char* url = "https://example.com/a.ics",
	int32 interval = CalSubscriptions::kDefaultInterval)
{
	CalSubscription subscription;
	subscription.name = name;
	subscription.type = "ical";
	subscription.settings.AddString("url", url);
	subscription.interval = interval;
	return subscription;
}


BMessage
entry_message(const char* id, const char* name, const char* type = "ical",
	int32 interval = 3600)
{
	BMessage entry;
	if (id != NULL)
		entry.AddString("id", id);
	if (name != NULL)
		entry.AddString("name", name);
	if (type != NULL)
		entry.AddString("type", type);
	BMessage settings;
	settings.AddString("url", "https://example.com/feed.ics");
	entry.AddMessage("settings", &settings);
	entry.AddInt32("interval", interval);
	return entry;
}


// A loaded set that has subscriptions, to see that a failed load empties
// it.
void
preload(CalSubscriptions* subscriptions)
{
	CalSubscription one = make("One");
	subscriptions->Add(&one);
}


}	// namespace


TEST(SubscriptionsRoundTrip)
{
	std::string directory = reset_scratch("subs-round-trip");
	CalSubscriptions subscriptions;
	CHECK_EQ(subscriptions.Count(), (int32)0);
	CalSubscription holidays = make("Holidays",
		"webcal://example.com/holidays.ics");
	CalSubscription team = make("Team", "https://example.com/team.ics",
		CalSubscriptions::kMinInterval);
	CHECK_STATUS(subscriptions.Add(&holidays), B_OK);
	CHECK_STATUS(subscriptions.Add(&team), B_OK);
	CHECK_EQ(holidays.id.Length(), (int32)36);
	CHECK(holidays.id != team.id);
	CHECK_STATUS(subscriptions.Save(directory.c_str()), B_OK);

	CalSubscriptions loaded;
	CHECK_STATUS(loaded.Load(directory.c_str()), B_OK);
	CHECK_EQ(loaded.Count(), (int32)2);
	const CalSubscription* first = loaded.At(0);
	const CalSubscription* second = loaded.At(1);
	CHECK(first != NULL && second != NULL);
	CHECK(loaded.At(2) == NULL && loaded.At(-1) == NULL);
	CHECK_STR_EQ(first->id.String(), holidays.id.String());
	CHECK_STR_EQ(first->name.String(), "Holidays");
	CHECK_STR_EQ(first->type.String(), "ical");
	CHECK_STR_EQ(first->settings.GetString("url", ""),
		"webcal://example.com/holidays.ics");
	CHECK_EQ(first->interval, (int32)3600);
	CHECK_STR_EQ(second->name.String(), "Team");
	CHECK_EQ(second->interval, (int32)900);
	CHECK(loaded.FindById(team.id.String()) == second);
	CHECK(loaded.FindById("nope") == NULL);
	CHECK(loaded.FindById(NULL) == NULL);

	// The file format of section 5.3.
	BMessage raw;
	CHECK_STATUS(read_message(file_path(directory), &raw), B_OK);
	CHECK_EQ(raw.GetInt32("version", 0), (int32)1);
	BMessage entry;
	CHECK_STATUS(raw.FindMessage("subscription", 1, &entry), B_OK);
	CHECK_STR_EQ(entry.GetString("id", ""), team.id.String());
	CHECK_STR_EQ(entry.GetString("name", ""), "Team");
	CHECK_STR_EQ(entry.GetString("type", ""), "ical");
	CHECK_EQ(entry.GetInt32("interval", 0), (int32)900);
	BMessage settings;
	CHECK_STATUS(entry.FindMessage("settings", &settings), B_OK);
	CHECK_STR_EQ(settings.GetString("url", ""),
		"https://example.com/team.ics");

	remove_scratch("subs-round-trip");
}


TEST(SubscriptionsUnknownFieldsKept)
{
	std::string directory = reset_scratch("subs-unknown");
	BMessage raw;
	raw.AddInt32("version", 1);
	raw.AddString("future_top", "kept");
	BMessage entry = entry_message(kIdA, "Holidays");
	entry.AddInt64("future_entry", 42);
	raw.AddMessage("subscription", &entry);
	CHECK_STATUS(write_message(file_path(directory), raw), B_OK);

	CalSubscriptions subscriptions;
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_OK);
	CHECK_EQ(subscriptions.Count(), (int32)1);
	CHECK_EQ(subscriptions.At(0)->unknown.GetInt64("future_entry", 0),
		(int64)42);
	CHECK_STATUS(subscriptions.Save(directory.c_str()), B_OK);

	BMessage saved;
	CHECK_STATUS(read_message(file_path(directory), &saved), B_OK);
	CHECK_STR_EQ(saved.GetString("future_top", ""), "kept");
	BMessage savedEntry;
	CHECK_STATUS(saved.FindMessage("subscription", &savedEntry), B_OK);
	CHECK_EQ(savedEntry.GetInt64("future_entry", 0), (int64)42);
	CHECK_STR_EQ(savedEntry.GetString("id", ""), kIdA);
	// Known fields are written once, not duplicated from the unknown set.
	type_code type;
	int32 count = 0;
	CHECK_STATUS(savedEntry.GetInfo("name", &type, &count), B_OK);
	CHECK_EQ(count, (int32)1);
	CHECK_STATUS(saved.GetInfo("version", &type, &count), B_OK);
	CHECK_EQ(count, (int32)1);

	remove_scratch("subs-unknown");
}


TEST(SubscriptionsMissingFile)
{
	std::string directory = reset_scratch("subs-missing");
	CalSubscriptions subscriptions;
	preload(&subscriptions);
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_ENTRY_NOT_FOUND);
	CHECK_EQ(subscriptions.Count(), (int32)0);
	CHECK_STATUS(subscriptions.Load(NULL), B_BAD_VALUE);
	CHECK_STATUS(subscriptions.Load(""), B_BAD_VALUE);
	remove_scratch("subs-missing");
}


TEST(SubscriptionsUnusableFiles)
{
	std::string directory = reset_scratch("subs-unusable");
	std::string path = file_path(directory);
	CalSubscriptions subscriptions;

	// Empty.
	CHECK_STATUS(write_raw(path, "", 0), B_OK);
	preload(&subscriptions);
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_BAD_DATA);
	CHECK_EQ(subscriptions.Count(), (int32)0);

	// Not a flattened message.
	const char garbage[] = "this is not a flattened message";
	CHECK_STATUS(write_raw(path, garbage, sizeof(garbage)), B_OK);
	preload(&subscriptions);
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_BAD_DATA);
	CHECK_EQ(subscriptions.Count(), (int32)0);

	// A flattened message cut short.
	BMessage raw;
	raw.AddInt32("version", 1);
	BMessage entry = entry_message(kIdA, "Holidays");
	raw.AddMessage("subscription", &entry);
	ssize_t size = raw.FlattenedSize();
	std::string bytes(size, '\0');
	CHECK_STATUS(raw.Flatten(&bytes[0], size), B_OK);
	CHECK_STATUS(write_raw(path, bytes.data(), size / 2), B_OK);
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_BAD_DATA);
	CHECK_EQ(subscriptions.Count(), (int32)0);

	// Over the size limit, even if it starts like a message.
	std::string big(CalSubscriptions::kMaxFileSize + 1, 'x');
	memcpy(&big[0], bytes.data(), size);
	CHECK_STATUS(write_raw(path, big.data(), big.size()), B_OK);
	preload(&subscriptions);
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_BAD_DATA);
	CHECK_EQ(subscriptions.Count(), (int32)0);

	// No version, or another version.
	BMessage noVersion;
	noVersion.AddMessage("subscription", &entry);
	CHECK_STATUS(write_message(path, noVersion), B_OK);
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_BAD_DATA);
	BMessage version2;
	version2.AddInt32("version", 2);
	version2.AddMessage("subscription", &entry);
	CHECK_STATUS(write_message(path, version2), B_OK);
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_BAD_DATA);
	BMessage versionString;
	versionString.AddString("version", "1");
	CHECK_STATUS(write_message(path, versionString), B_OK);
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_BAD_DATA);
	CHECK_EQ(subscriptions.Count(), (int32)0);

	// A directory where the file should be.
	BEntry(path.c_str()).Remove();
	CHECK_STATUS(create_directory(path.c_str(), 0700), B_OK);
	preload(&subscriptions);
	CHECK(subscriptions.Load(directory.c_str()) != B_OK);
	CHECK_EQ(subscriptions.Count(), (int32)0);

	remove_scratch("subs-unusable");
}


TEST(SubscriptionsLoadValidatesEntries)
{
	std::string directory = reset_scratch("subs-validate");
	BMessage raw;
	raw.AddInt32("version", 1);
	BMessage entries[] = {
		entry_message(kIdA, "Holidays"),				// kept
		entry_message("not-a-uuid", "Bad id"),
		entry_message(NULL, "No id"),
		entry_message("0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4", "Short id"),
		entry_message("0a1b2c3d_4e5f-4a6b-8c7d-9e0f1a2b3c4d", "Bad dash"),
		entry_message("0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4g", "Not hex"),
		entry_message(kIdA, "Same id"),
		entry_message("2c3d4e5f-6a7b-4c8d-ae9f-1a2b3c4d5e6f", "HOLIDAYS"),
		entry_message("3d4e5f6a-7b8c-4d9e-bf0a-2b3c4d5e6f7a", NULL),
		entry_message("4e5f6a7b-8c9d-4eaf-80b1-3c4d5e6f7a8b", "   "),
		entry_message("5f6a7b8c-9d0e-4fb0-91c2-4d5e6f7a8b9c", "No type", NULL),
		entry_message("6a7b8c9d-0e1f-40c1-a2d3-5e6f7a8b9c0d", "Bad type",
			"ICal"),
		entry_message(kIdB, "Long interval", "ical", 31 * 24 * 3600),	// kept
		entry_message("7b8c9d0e-1f2a-41d2-b3e4-6f7a8b9c0d1e", "Short", "ical",
			60),	// kept
	};
	for (size_t i = 0; i < sizeof(entries) / sizeof(entries[0]); i++)
		raw.AddMessage("subscription", &entries[i]);
	// A name of the wrong type, and invalid UTF-8.
	BMessage wrongType = entry_message("8c9d0e1f-2a3b-42e3-84f5-7a8b9c0d1e2f",
		NULL);
	wrongType.AddInt32("name", 7);
	raw.AddMessage("subscription", &wrongType);
	BMessage badUtf8 = entry_message("9d0e1f2a-3b4c-43f4-9506-8b9c0d1e2f3a",
		"bad \xc3\x28 name");
	raw.AddMessage("subscription", &badUtf8);
	CHECK_STATUS(write_message(file_path(directory), raw), B_OK);

	CalSubscriptions subscriptions;
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_OK);
	CHECK_EQ(subscriptions.Count(), (int32)3);
	CHECK_STR_EQ(subscriptions.At(0)->name.String(), "Holidays");
	CHECK_STR_EQ(subscriptions.At(0)->id.String(), kIdA);
	// An interval out of bounds becomes the default.
	CHECK_STR_EQ(subscriptions.At(1)->name.String(), "Long interval");
	CHECK_EQ(subscriptions.At(1)->interval,
		CalSubscriptions::kDefaultInterval);
	CHECK_STR_EQ(subscriptions.At(2)->name.String(), "Short");
	CHECK_EQ(subscriptions.At(2)->interval,
		CalSubscriptions::kDefaultInterval);

	// A missing settings message is an empty one.
	BMessage noSettings;
	noSettings.AddInt32("version", 1);
	BMessage bare;
	bare.AddString("id", kIdB);
	bare.AddString("name", "Bare");
	bare.AddString("type", "ical");
	noSettings.AddMessage("subscription", &bare);
	CHECK_STATUS(write_message(file_path(directory), noSettings), B_OK);
	CHECK_STATUS(subscriptions.Load(directory.c_str()), B_OK);
	CHECK_EQ(subscriptions.Count(), (int32)1);
	CHECK(subscriptions.At(0)->settings.IsEmpty());
	CHECK_EQ(subscriptions.At(0)->interval,
		CalSubscriptions::kDefaultInterval);

	remove_scratch("subs-validate");
}


TEST(SubscriptionsAtomicWrite)
{
	std::string base = reset_scratch("subs-atomic");
	// Save creates a missing directory, mode 0700, and the file, mode
	// 0600; no temporary is left behind.
	std::string directory = base + "/settings";
	CalSubscriptions subscriptions;
	CalSubscription holidays = make("Holidays");
	CHECK_STATUS(subscriptions.Add(&holidays), B_OK);
	CHECK_STATUS(subscriptions.Save(directory.c_str()), B_OK);
	struct stat info;
	CHECK_EQ(stat(directory.c_str(), &info), 0);
	CHECK_EQ((mode_t)(info.st_mode & 0777), (mode_t)0700);
	CHECK_EQ(stat(file_path(directory).c_str(), &info), 0);
	CHECK_EQ((mode_t)(info.st_mode & 0777), (mode_t)0600);
	CHECK_EQ(count_entries(directory), (int32)1);
	CHECK(!path_exists(directory + "/" + kTempName));

	// A second save replaces the file: a new node, the same name, 0600
	// also over a stale temporary of a crashed save.
	ino_t firstNode = info.st_ino;
	CHECK_STATUS(write_raw(directory + "/" + kTempName, "x", 1), B_OK);
	chmod((directory + "/" + kTempName).c_str(), 0644);
	CalSubscription team = make("Team");
	CHECK_STATUS(subscriptions.Add(&team), B_OK);
	CHECK_STATUS(subscriptions.Save(directory.c_str()), B_OK);
	CHECK_EQ(stat(file_path(directory).c_str(), &info), 0);
	CHECK(info.st_ino != firstNode);
	CHECK_EQ((mode_t)(info.st_mode & 0777), (mode_t)0600);
	CHECK_EQ(count_entries(directory), (int32)1);

	// A failing write (the temporary's name is taken by a directory) leaves
	// the old file complete.
	CHECK_STATUS(create_directory((directory + "/" + kTempName).c_str(),
		0700), B_OK);
	CHECK_STATUS(subscriptions.Remove(holidays.id.String()), B_OK);
	CHECK(subscriptions.Save(directory.c_str()) != B_OK);
	CalSubscriptions loaded;
	CHECK_STATUS(loaded.Load(directory.c_str()), B_OK);
	CHECK_EQ(loaded.Count(), (int32)2);

	// A directory path that is a file cannot hold the settings.
	CHECK(subscriptions.Save(file_path(directory).c_str()) != B_OK);
	CHECK_STATUS(subscriptions.Save(NULL), B_BAD_VALUE);
	CHECK_STATUS(subscriptions.Save(""), B_BAD_VALUE);

	remove_scratch("subs-atomic");
}


TEST(SubscriptionsDuplicateNamesRefused)
{
	CalSubscriptions subscriptions;
	CalSubscription holidays = make("Holidays");
	CHECK_STATUS(subscriptions.Add(&holidays), B_OK);
	// The same directory name, ignoring case or after sanitising.
	const char* const clashes[] = { "Holidays", "holidays", "HOLIDAYS",
		"  Holidays  " };
	for (size_t i = 0; i < sizeof(clashes) / sizeof(clashes[0]); i++) {
		CalSubscription clash = make(clashes[i]);
		CHECK_STATUS(subscriptions.Add(&clash), B_NAME_IN_USE);
		CHECK(clash.id.IsEmpty());
	}
	CalSubscription slash = make("Work/Team");
	CHECK_STATUS(subscriptions.Add(&slash), B_OK);
	CalSubscription underscore = make("work_team");
	CHECK_STATUS(subscriptions.Add(&underscore), B_NAME_IN_USE);
	CHECK_EQ(subscriptions.Count(), (int32)2);

	// Update: a rename onto another's name is refused, to its own name
	// (in another case) is fine, and an unknown id is not found.
	CalSubscription renamed = *subscriptions.At(1);
	renamed.name = "HOLIDAYS";
	CHECK_STATUS(subscriptions.Update(renamed), B_NAME_IN_USE);
	CHECK_STR_EQ(subscriptions.At(1)->name.String(), "Work/Team");
	renamed.name = "work/team";
	CHECK_STATUS(subscriptions.Update(renamed), B_OK);
	CHECK_STR_EQ(subscriptions.At(1)->name.String(), "work/team");
	renamed.id = "no such id";
	CHECK_STATUS(subscriptions.Update(renamed), B_NAME_NOT_FOUND);
	CHECK_STATUS(subscriptions.Remove("no such id"), B_NAME_NOT_FOUND);
	CHECK_STATUS(subscriptions.Remove(NULL), B_NAME_NOT_FOUND);
	CHECK_STATUS(subscriptions.Remove(holidays.id.String()), B_OK);
	CHECK_EQ(subscriptions.Count(), (int32)1);
	// Removed, the name is free again.
	CalSubscription again = make("holidays");
	CHECK_STATUS(subscriptions.Add(&again), B_OK);
}


TEST(SubscriptionsInvalidAddRefused)
{
	CalSubscriptions subscriptions;
	CHECK_STATUS(subscriptions.Add(NULL), B_BAD_VALUE);
	const char* const names[] = { "", "   ", "\t", "bad \xc3\x28 name" };
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		CalSubscription bad = make(names[i]);
		CHECK_STATUS(subscriptions.Add(&bad), B_BAD_VALUE);
	}
	std::string longest(CalSubscriptions::kMaxNameBytes, 'n');
	CalSubscription tooLong = make((longest + "n").c_str());
	CHECK_STATUS(subscriptions.Add(&tooLong), B_BAD_VALUE);
	CalSubscription justFits = make(longest.c_str());
	CHECK_STATUS(subscriptions.Add(&justFits), B_OK);

	const char* const types[] = { "", "ICAL", "-ical", ".ical", "ic al",
		"ical/x" };
	for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
		CalSubscription bad = make("Typed");
		bad.type = types[i];
		CHECK_STATUS(subscriptions.Add(&bad), B_BAD_VALUE);
	}
	std::string longType(65, 'a');
	CalSubscription badType = make("Typed");
	badType.type = longType.c_str();
	CHECK_STATUS(subscriptions.Add(&badType), B_BAD_VALUE);
	CalSubscription goodType = make("Typed");
	goodType.type = "my-source.v2_x";
	CHECK_STATUS(subscriptions.Add(&goodType), B_OK);
	CHECK_EQ(subscriptions.Count(), (int32)2);
}


TEST(SubscriptionsIntervalBounds)
{
	CHECK_EQ(CalSubscriptions::kDefaultInterval, (int32)3600);
	CHECK_EQ(CalSubscriptions::kMinInterval, (int32)900);
	CHECK_EQ(CalSubscriptions::kMaxInterval, (int32)(30 * 24 * 3600));
	CHECK_EQ(CalSubscription().interval, (int32)3600);

	CalSubscriptions subscriptions;
	const int32 refused[] = { 0, -1, 899, 30 * 24 * 3600 + 1 };
	for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
		CalSubscription bad = make("Interval", "https://x.example/",
			refused[i]);
		CHECK_STATUS(subscriptions.Add(&bad), B_BAD_VALUE);
	}
	CalSubscription low = make("Low", "https://x.example/", 900);
	CalSubscription high = make("High", "https://x.example/",
		30 * 24 * 3600);
	CHECK_STATUS(subscriptions.Add(&low), B_OK);
	CHECK_STATUS(subscriptions.Add(&high), B_OK);
	low.interval = 899;
	CHECK_STATUS(subscriptions.Update(low), B_BAD_VALUE);
	CHECK_EQ(subscriptions.FindById(low.id.String())->interval, (int32)900);
}


TEST(SubscriptionsDirectoryNameTable)
{
	struct {
		const char*	name;
		const char*	directory;
	} const table[] = {
		{ "Holidays", "Holidays" },
		{ "Work/Team", "Work_Team" },
		{ "  padded  ", "padded" },
		{ ".hidden", "_hidden" },
		{ "", "Subscription" },
		{ "   ", "Subscription" },
		{ "tab\there", "tab_here" },
		{ "ctl\x7f", "ctl_" },
		{ "F\xc3\xa9tes", "F\xc3\xa9tes" },
		{ "bad \xc3\x28", "bad _(" },
	};
	for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
		CHECK_STR_EQ(CalSubscriptions::DirectoryName(table[i].name).String(),
			table[i].directory);
	}
	CHECK_STR_EQ(CalSubscriptions::DirectoryName(NULL).String(),
		"Subscription");
	// Cut to the file name limit.
	std::string longName(300, 'x');
	CHECK_EQ(CalSubscriptions::DirectoryName(longName.c_str()).Length(),
		(int32)200);
	CHECK_STR_EQ(CalSubscriptions::kFileName, "subscriptions.settings");
}
