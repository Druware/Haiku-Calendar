/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSettings: calendar.settings round trip, unreadable files, the atomic
// write, unknown fields, colour indices (section 5.7 of
// docs/design/calendar-app.md, area calendar_search). Every file is in a
// scratch directory of the build tree.


#include <string.h>
#include <sys/stat.h>

#include <string>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Message.h>
#include <Path.h>

#include "UnitTest.h"

#include "../../../src/calendar/ViewInterface.h"
#include "../../../src/calendar/model/CalSettings.h"
#include "support/SearchTestSupport.h"


namespace {


std::string
settings_path(const std::string& directory)
{
	return directory + "/" + CalSettings::kFileName;
}


status_t
write_raw(const std::string& path, const void* data, size_t size)
{
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	ssize_t written = file.Write(data, size);
	if (written < 0)
		return (status_t)written;
	return (size_t)written == size ? B_OK : B_IO_ERROR;
}


status_t
write_message(const std::string& path, const BMessage& message)
{
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	return message.Flatten(&file);
}


status_t
read_message(const std::string& path, BMessage* message)
{
	BFile file(path.c_str(), B_READ_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	return message->Unflatten(&file);
}


bool
exists(const std::string& path)
{
	BEntry entry(path.c_str());
	return entry.Exists();
}


int32
count_entries(const std::string& directory)
{
	BDirectory dir(directory.c_str());
	return dir.InitCheck() == B_OK ? dir.CountEntries() : -1;
}


bool
is_default(const CalSettings& settings)
{
	return !settings.HasFrame() && settings.View() == CAL_VIEW_WEEK
		&& settings.SidebarVisible() && settings.SidebarWidth() == 0
		&& settings.DisabledKeys().IsEmpty()
		&& !settings.HasColourOverride("a/b")
		&& settings.DefaultCalendar().IsEmpty()
		&& settings.ConfirmDeletes() && !settings.HasPreviousCalendarApp()
		&& settings.PreviousCalendarApp().IsEmpty();
}


void
fill(CalSettings* settings)
{
	settings->SetFrame(BRect(10, 20, 810, 620));
	settings->SetView(CAL_VIEW_MONTH);
	settings->SetSidebarVisible(false);
	settings->SetSidebarWidth(212.5f);
	settings->SetEnabled("work/Calendar", false);
	settings->SetEnabled("home/Birthdays", false);
	settings->SetColourIndex("work/Calendar", 5);
	settings->SetColourIndex("home/Family", 0);
	settings->SetDefaultCalendar("home/Family");
	settings->SetConfirmDeletes(false);
	settings->SetPreviousCalendarApp("application/x-vnd.Other-Calendar");
}


}	// namespace


TEST(CalSettingsDefaults)
{
	CalSettings settings;
	CHECK(is_default(settings));
	CHECK(settings.IsEnabled("any/calendar"));
	CHECK(settings.IsEnabled(NULL));
	CHECK_STR_EQ(CalSettings::kFileName, "calendar.settings");
}


TEST(CalSettingsRoundTrip)
{
	std::string directory = search_scratch("settings-round-trip");
	CHECK(!directory.empty());
	CalSettings settings;
	fill(&settings);
	CHECK_STATUS(settings.Save(directory.c_str()), B_OK);

	CalSettings loaded;
	CHECK_STATUS(loaded.Load(directory.c_str()), B_OK);
	CHECK(loaded.HasFrame());
	CHECK(loaded.Frame() == BRect(10, 20, 810, 620));
	CHECK_EQ(loaded.View(), (int32)CAL_VIEW_MONTH);
	CHECK(!loaded.SidebarVisible());
	CHECK_EQ(loaded.SidebarWidth(), 212.5f);
	CHECK(!loaded.IsEnabled("work/Calendar"));
	CHECK(!loaded.IsEnabled("home/Birthdays"));
	CHECK(loaded.IsEnabled("home/Family"));
	CHECK_EQ(loaded.DisabledKeys().CountStrings(), (int32)2);
	CHECK_EQ(loaded.ColourIndex("work/Calendar"), (int32)5);
	CHECK_EQ(loaded.ColourIndex("home/Family"), (int32)0);
	CHECK(loaded.HasColourOverride("work/Calendar"));
	CHECK(!loaded.HasColourOverride("home/Birthdays"));
	CHECK_STR_EQ(loaded.DefaultCalendar().String(), "home/Family");
	CHECK(!loaded.ConfirmDeletes());
	CHECK(loaded.HasPreviousCalendarApp());
	CHECK_STR_EQ(loaded.PreviousCalendarApp().String(),
		"application/x-vnd.Other-Calendar");

	// Saving what was loaded gives the same file content.
	CHECK_STATUS(loaded.Save(directory.c_str()), B_OK);
	CalSettings again;
	CHECK_STATUS(again.Load(directory.c_str()), B_OK);
	CHECK(again.Frame() == loaded.Frame());
	CHECK_EQ(again.DisabledKeys().CountStrings(), (int32)2);
	CHECK_EQ(again.ColourIndex("work/Calendar"), (int32)5);
}


TEST(CalSettingsPreviousAppNoneIsRemembered)
{
	// "There was no preferred application" is a remembered value too.
	std::string directory = search_scratch("settings-previous-none");
	CHECK(!directory.empty());
	CalSettings settings;
	settings.SetPreviousCalendarApp("");
	CHECK(settings.HasPreviousCalendarApp());
	CHECK_STATUS(settings.Save(directory.c_str()), B_OK);
	CalSettings loaded;
	CHECK_STATUS(loaded.Load(directory.c_str()), B_OK);
	CHECK(loaded.HasPreviousCalendarApp());
	CHECK(loaded.PreviousCalendarApp().IsEmpty());

	loaded.ClearPreviousCalendarApp();
	CHECK_STATUS(loaded.Save(directory.c_str()), B_OK);
	CHECK_STATUS(settings.Load(directory.c_str()), B_OK);
	CHECK(!settings.HasPreviousCalendarApp());
}


TEST(CalSettingsMissingFile)
{
	std::string directory = search_scratch("settings-missing");
	CHECK(!directory.empty());
	CalSettings settings;
	fill(&settings);
	CHECK_STATUS(settings.Load(directory.c_str()), B_ENTRY_NOT_FOUND);
	CHECK(is_default(settings));
	CHECK_STATUS(settings.Load((directory + "/no-such-dir").c_str()),
		B_ENTRY_NOT_FOUND);
	CHECK(is_default(settings));
	CHECK_STATUS(settings.Load(NULL), B_BAD_VALUE);
	CHECK_STATUS(settings.Load(""), B_BAD_VALUE);
	CHECK(is_default(settings));
}


TEST(CalSettingsUnreadableFiles)
{
	std::string directory = search_scratch("settings-unreadable");
	CHECK(!directory.empty());
	std::string path = settings_path(directory);

	// Empty.
	CHECK_STATUS(write_raw(path, "", 0), B_OK);
	CalSettings settings;
	fill(&settings);
	CHECK_STATUS(settings.Load(directory.c_str()), B_BAD_DATA);
	CHECK(is_default(settings));

	// Not a flattened message.
	const char garbage[] = "this is not a BMessage, just some text\n";
	CHECK_STATUS(write_raw(path, garbage, sizeof(garbage)), B_OK);
	fill(&settings);
	CHECK_STATUS(settings.Load(directory.c_str()), B_BAD_DATA);
	CHECK(is_default(settings));

	// A truncated message.
	BMessage message;
	message.AddInt32("view", CAL_VIEW_DAY);
	message.AddString("default_calendar", "home/Family");
	ssize_t size = message.FlattenedSize();
	char* buffer = new char[size];
	CHECK_STATUS(message.Flatten(buffer, size), B_OK);
	status_t status = write_raw(path, buffer, size / 2);
	delete[] buffer;
	CHECK_STATUS(status, B_OK);
	fill(&settings);
	CHECK_STATUS(settings.Load(directory.c_str()), B_BAD_DATA);
	CHECK(is_default(settings));

	// Larger than the limit.
	BFile big(path.c_str(), B_WRITE_ONLY | B_ERASE_FILE);
	CHECK_STATUS(big.InitCheck(), B_OK);
	CHECK_STATUS(big.SetSize(CalSettings::kMaxFileSize + 1), B_OK);
	big.Unset();
	fill(&settings);
	CHECK_STATUS(settings.Load(directory.c_str()), B_BAD_DATA);
	CHECK(is_default(settings));

	// A directory where the file should be.
	CHECK_STATUS(BEntry(path.c_str()).Remove(), B_OK);
	CHECK_STATUS(create_directory(path.c_str(), 0700), B_OK);
	fill(&settings);
	CHECK(settings.Load(directory.c_str()) != B_OK);
	CHECK(is_default(settings));
}


TEST(CalSettingsWrongTypesAndValuesAreIgnored)
{
	std::string directory = search_scratch("settings-wrong-types");
	CHECK(!directory.empty());
	BMessage message;
	message.AddString("frame", "10 20 30 40");		// wrong type
	message.AddInt32("view", 7);					// out of range
	message.AddInt32("sidebar_visible", 0);			// wrong type
	message.AddFloat("sidebar_width", -5);			// negative
	message.AddString("disabled", "");				// empty key dropped
	message.AddString("disabled", "a/b");
	message.AddString("disabled", "a/b");			// duplicate
	message.AddString("colour_key", "a/b");
	message.AddInt32("colour_index", 99);			// out of range
	message.AddString("colour_key", "c/d");
	message.AddInt32("colour_index", 4);
	message.AddString("colour_key", "e/f");			// no index
	message.AddBool("confirm_delete", false);
	message.AddInt32("previous_calendar_app", 1);	// wrong type
	CHECK_STATUS(write_message(settings_path(directory), message), B_OK);

	CalSettings settings;
	CHECK_STATUS(settings.Load(directory.c_str()), B_OK);
	CHECK(!settings.HasFrame());
	CHECK_EQ(settings.View(), (int32)CAL_VIEW_WEEK);
	CHECK(settings.SidebarVisible());
	CHECK_EQ(settings.SidebarWidth(), 0.0f);
	CHECK_EQ(settings.DisabledKeys().CountStrings(), (int32)1);
	CHECK(!settings.IsEnabled("a/b"));
	CHECK(!settings.HasColourOverride("a/b"));
	CHECK_EQ(settings.ColourIndex("c/d"), (int32)4);
	CHECK(!settings.HasColourOverride("e/f"));
	CHECK(!settings.ConfirmDeletes());
	CHECK(!settings.HasPreviousCalendarApp());

	// The known names are written back with their own types only.
	CHECK_STATUS(settings.Save(directory.c_str()), B_OK);
	BMessage saved;
	CHECK_STATUS(read_message(settings_path(directory), &saved), B_OK);
	type_code type;
	int32 count;
	CHECK_STATUS(saved.GetInfo("view", &type, &count), B_OK);
	CHECK_EQ(type, (type_code)B_INT32_TYPE);
	CHECK_EQ(saved.GetInt32("view", -1), (int32)CAL_VIEW_WEEK);
	CHECK(!saved.HasRect("frame") && !saved.HasString("frame"));
	CHECK_STATUS(saved.GetInfo("disabled", &type, &count), B_OK);
	CHECK_EQ(type, (type_code)B_STRING_TYPE);
	CHECK_EQ(count, (int32)1);
	CHECK(!saved.HasData("previous_calendar_app", B_ANY_TYPE));
}


TEST(CalSettingsUnknownFieldsAreKept)
{
	std::string directory = search_scratch("settings-unknown");
	CHECK(!directory.empty());
	BMessage message;
	message.AddInt32("view", CAL_VIEW_DAY);
	message.AddString("future_option", "kept");
	message.AddString("future_option", "twice");
	BMessage nested('nest');
	nested.AddInt64("value", 42);
	message.AddMessage("future_block", &nested);
	CHECK_STATUS(write_message(settings_path(directory), message), B_OK);

	CalSettings settings;
	CHECK_STATUS(settings.Load(directory.c_str()), B_OK);
	CHECK_EQ(settings.View(), (int32)CAL_VIEW_DAY);
	settings.SetView(CAL_VIEW_YEAR);
	CHECK_STATUS(settings.Save(directory.c_str()), B_OK);

	BMessage saved;
	CHECK_STATUS(read_message(settings_path(directory), &saved), B_OK);
	CHECK_STR_EQ(saved.GetString("future_option", 0, ""), "kept");
	CHECK_STR_EQ(saved.GetString("future_option", 1, ""), "twice");
	BMessage block;
	CHECK_STATUS(saved.FindMessage("future_block", &block), B_OK);
	CHECK_EQ(block.what, (uint32)'nest');
	CHECK_EQ(block.GetInt64("value", 0), (int64)42);
	type_code type;
	int32 count;
	CHECK_STATUS(saved.GetInfo("view", &type, &count), B_OK);
	CHECK_EQ(count, (int32)1);
	CHECK_EQ(saved.GetInt32("view", -1), (int32)CAL_VIEW_YEAR);

	// Reset forgets them.
	settings.Reset();
	CHECK_STATUS(settings.Save(directory.c_str()), B_OK);
	CHECK_STATUS(read_message(settings_path(directory), &saved), B_OK);
	CHECK(!saved.HasString("future_option"));
}


TEST(CalSettingsAtomicWrite)
{
	std::string base = search_scratch("settings-atomic");
	CHECK(!base.empty());
	// Save creates a missing directory, mode 0700, and the file, mode
	// 0600; no temporary is left behind.
	std::string directory = base + "/settings";
	CalSettings settings;
	fill(&settings);
	CHECK_STATUS(settings.Save(directory.c_str()), B_OK);
	struct stat info;
	CHECK_EQ(stat(directory.c_str(), &info), 0);
	CHECK_EQ((mode_t)(info.st_mode & 0777), (mode_t)0700);
	CHECK_EQ(stat(settings_path(directory).c_str(), &info), 0);
	CHECK_EQ((mode_t)(info.st_mode & 0777), (mode_t)0600);
	CHECK_EQ(count_entries(directory), (int32)1);
	CHECK(!exists(directory + "/.calendar.settings.tmp"));

	// A second save replaces the file: a new node, the same name.
	ino_t firstNode = info.st_ino;
	settings.SetView(CAL_VIEW_DAY);
	CHECK_STATUS(settings.Save(directory.c_str()), B_OK);
	CHECK_EQ(stat(settings_path(directory).c_str(), &info), 0);
	CHECK(info.st_ino != firstNode);
	CHECK_EQ((mode_t)(info.st_mode & 0777), (mode_t)0600);
	CHECK_EQ(count_entries(directory), (int32)1);

	// A failing write (the temporary's name is taken by a directory) leaves
	// the old file complete.
	CHECK_STATUS(create_directory((directory
		+ "/.calendar.settings.tmp").c_str(), 0700), B_OK);
	settings.SetView(CAL_VIEW_YEAR);
	CHECK(settings.Save(directory.c_str()) != B_OK);
	CalSettings loaded;
	CHECK_STATUS(loaded.Load(directory.c_str()), B_OK);
	CHECK_EQ(loaded.View(), (int32)CAL_VIEW_DAY);
	CHECK_STR_EQ(loaded.DefaultCalendar().String(), "home/Family");

	// A directory path that is a file cannot hold the settings.
	CHECK(settings.Save(settings_path(directory).c_str()) != B_OK);
	CHECK_STATUS(settings.Save(NULL), B_BAD_VALUE);
	CHECK_STATUS(settings.Save(""), B_BAD_VALUE);
}


TEST(CalSettingsEnabledKeys)
{
	CalSettings settings;
	CHECK(settings.IsEnabled("a/b"));
	settings.SetEnabled("a/b", false);
	settings.SetEnabled("a/b", false);
	CHECK(!settings.IsEnabled("a/b"));
	CHECK_EQ(settings.DisabledKeys().CountStrings(), (int32)1);
	settings.SetEnabled("a/b", true);
	CHECK(settings.IsEnabled("a/b"));
	CHECK(settings.DisabledKeys().IsEmpty());
	settings.SetEnabled("", false);
	settings.SetEnabled(NULL, false);
	CHECK(settings.DisabledKeys().IsEmpty());
}


TEST(CalSettingsColourIndices)
{
	// The default index is 32 bit FNV-1a of the key modulo 12: fixed
	// values, so a calendar keeps its colour across machines and versions.
	CHECK_EQ(CalSettings::DefaultColourIndex(""), (int32)1);
	CHECK_EQ(CalSettings::DefaultColourIndex("a"), (int32)4);
	CHECK_EQ(CalSettings::DefaultColourIndex("work/Calendar"), (int32)3);
	CHECK_EQ(CalSettings::DefaultColourIndex("me@example.com/Calendar"),
		(int32)1);
	CHECK_EQ(CalSettings::DefaultColourIndex("me@example.com/Birthdays"),
		(int32)7);
	CHECK_EQ(CalSettings::DefaultColourIndex("local/Family"), (int32)9);
	CHECK_EQ(CalSettings::DefaultColourIndex(NULL), (int32)1);
	for (int32 i = 0; i < 200; i++) {
		BString key;
		key << "account" << i << "/calendar";
		int32 index = CalSettings::DefaultColourIndex(key.String());
		CHECK(index >= 0 && index < CalSettings::kColourCount);
		CHECK_EQ(CalSettings::DefaultColourIndex(key.String()), index);
	}

	CalSettings settings;
	CHECK_EQ(settings.ColourIndex("work/Calendar"), (int32)3);
	CHECK_STATUS(settings.SetColourIndex("work/Calendar", 11), B_OK);
	CHECK_EQ(settings.ColourIndex("work/Calendar"), (int32)11);
	CHECK_STATUS(settings.SetColourIndex("work/Calendar", 12), B_BAD_VALUE);
	CHECK_STATUS(settings.SetColourIndex("work/Calendar", -1), B_BAD_VALUE);
	CHECK_STATUS(settings.SetColourIndex("", 1), B_BAD_VALUE);
	CHECK_STATUS(settings.SetColourIndex(NULL, 1), B_BAD_VALUE);
	CHECK_EQ(settings.ColourIndex("work/Calendar"), (int32)11);
	settings.ClearColourIndex("work/Calendar");
	CHECK(!settings.HasColourOverride("work/Calendar"));
	CHECK_EQ(settings.ColourIndex("work/Calendar"), (int32)3);
}


TEST(CalSettingsForgetOtherSources)
{
	CalSettings settings;
	settings.SetEnabled("gone/One", false);
	settings.SetEnabled("kept/Two", false);
	settings.SetColourIndex("gone/Three", 2);
	settings.SetColourIndex("kept/Two", 6);
	settings.SetDefaultCalendar("gone/One");
	BStringList present;
	present.Add("kept/Two");
	present.Add("new/Four");
	settings.ForgetOtherSources(present);
	CHECK(settings.IsEnabled("gone/One"));
	CHECK(!settings.IsEnabled("kept/Two"));
	CHECK(settings.IsEnabled("new/Four"));
	CHECK_EQ(settings.DisabledKeys().CountStrings(), (int32)1);
	CHECK(!settings.HasColourOverride("gone/Three"));
	CHECK_EQ(settings.ColourIndex("kept/Two"), (int32)6);
	// The default calendar is the window's to check against the sources.
	CHECK_STR_EQ(settings.DefaultCalendar().String(), "gone/One");
}


// A renamed subscription (standalone-calendar.md 5.3): the old key's
// unticked flag, colour and default-calendar choice move to the new key,
// replacing the new key's; other keys stay; a save keeps the result.
TEST(CalSettingsRenameKey)
{
	CalSettings settings;
	settings.SetEnabled("Subscriptions/Old", false);
	CHECK_STATUS(settings.SetColourIndex("Subscriptions/Old", 5), B_OK);
	settings.SetDefaultCalendar("Subscriptions/Old");
	CHECK_STATUS(settings.SetColourIndex("Subscriptions/New", 9), B_OK);
	settings.SetEnabled("Local/Calendar", false);
	CHECK_STATUS(settings.RenameKey("Subscriptions/Old", "Subscriptions/New"),
		B_OK);
	CHECK(settings.IsEnabled("Subscriptions/Old"));
	CHECK(!settings.HasColourOverride("Subscriptions/Old"));
	CHECK(!settings.IsEnabled("Subscriptions/New"));
	CHECK_EQ(settings.ColourIndex("Subscriptions/New"), (int32)5);
	CHECK_STR_EQ(settings.DefaultCalendar().String(), "Subscriptions/New");
	CHECK(!settings.IsEnabled("Local/Calendar"));
	CHECK_EQ(settings.DisabledKeys().CountStrings(), (int32)2);

	// A key with nothing set: the new key's state goes, as it would be the
	// old one's; the default calendar elsewhere stays.
	settings.SetDefaultCalendar("Local/Calendar");
	CHECK_STATUS(settings.RenameKey("Subscriptions/Plain",
		"Subscriptions/New"), B_OK);
	CHECK(settings.IsEnabled("Subscriptions/New"));
	CHECK(!settings.HasColourOverride("Subscriptions/New"));
	CHECK_STR_EQ(settings.DefaultCalendar().String(), "Local/Calendar");
	// The new key as the default, renamed over by a key that is not.
	settings.SetDefaultCalendar("Subscriptions/New");
	CHECK_STATUS(settings.RenameKey("Subscriptions/Plain",
		"Subscriptions/New"), B_OK);
	CHECK_STR_EQ(settings.DefaultCalendar().String(), "");

	// Equal keys change nothing; empty or NULL keys are refused.
	CHECK_STATUS(settings.SetColourIndex("a/b", 3), B_OK);
	CHECK_STATUS(settings.RenameKey("a/b", "a/b"), B_OK);
	CHECK_EQ(settings.ColourIndex("a/b"), (int32)3);
	CHECK_STATUS(settings.RenameKey("", "a/c"), B_BAD_VALUE);
	CHECK_STATUS(settings.RenameKey("a/b", NULL), B_BAD_VALUE);
	CHECK_STATUS(settings.RenameKey(NULL, "a/c"), B_BAD_VALUE);
	CHECK_EQ(settings.ColourIndex("a/b"), (int32)3);

	std::string dir = search_scratch("settings-rename");
	CHECK_STATUS(settings.RenameKey("a/b", "a/c"), B_OK);
	CHECK_STATUS(settings.Save(dir.c_str()), B_OK);
	CalSettings loaded;
	CHECK_STATUS(loaded.Load(dir.c_str()), B_OK);
	CHECK(!loaded.HasColourOverride("a/b"));
	CHECK_EQ(loaded.ColourIndex("a/c"), (int32)3);
	CHECK(!loaded.IsEnabled("Local/Calendar"));
}


TEST(CalSettingsSettersRefuseInvalidValues)
{
	CalSettings settings;
	settings.SetView(4);
	settings.SetView(-1);
	CHECK_EQ(settings.View(), (int32)CAL_VIEW_WEEK);
	settings.SetFrame(BRect());
	CHECK(!settings.HasFrame());
	settings.SetSidebarWidth(-1);
	settings.SetSidebarWidth(20000);
	CHECK_EQ(settings.SidebarWidth(), 0.0f);
	settings.SetSidebarWidth(180);
	CHECK_EQ(settings.SidebarWidth(), 180.0f);
}


// The one-time copy from the daemon's settings directory
// (standalone-calendar.md 3.3): only when the new directory has no file,
// and the old file is left.
TEST(CalSettingsCopyOnce)
{
	std::string from = search_scratch("settings-copy-from");
	std::string to = search_scratch("settings-copy-to");
	CHECK(!from.empty() && !to.empty());
	std::string target = to + "/new";

	// Nothing to copy: nothing written.
	CHECK_STATUS(CalSettings::CopyOnce(from.c_str(), target.c_str()), B_OK);
	CHECK(!exists(settings_path(target)));

	CalSettings old;
	old.SetDefaultCalendar("Local/Calendar");
	CHECK_STATUS(old.Save(from.c_str()), B_OK);
	CHECK_STATUS(CalSettings::CopyOnce(from.c_str(), target.c_str()), B_OK);
	CalSettings copied;
	CHECK_STATUS(copied.Load(target.c_str()), B_OK);
	CHECK_STR_EQ(copied.DefaultCalendar().String(), "Local/Calendar");
	CHECK(exists(settings_path(from)));

	// Once: a file of the new directory is never replaced.
	copied.SetDefaultCalendar("Home/Family");
	CHECK_STATUS(copied.Save(target.c_str()), B_OK);
	CHECK_STATUS(CalSettings::CopyOnce(from.c_str(), target.c_str()), B_OK);
	CalSettings kept;
	CHECK_STATUS(kept.Load(target.c_str()), B_OK);
	CHECK_STR_EQ(kept.DefaultCalendar().String(), "Home/Family");
}
