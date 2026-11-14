/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The Event application (package EV-1, docs/design/note-event-apps.md
// Part C). In process: the options, the decision for a file, the next full
// hour and the settings the windows report. Cross process, the dev
// EnhancedMailEvent binary with a scratch calendar root: a file below the
// root opens one event window (a second open of the same file brings it
// forward), a file elsewhere the import window, no file a new event, and
// the application quits after its last window; the binary carries its
// icons and, in a dev build, no supported type.


#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>
#include <vector>

#include <AppFileInfo.h>
#include <Application.h>
#include <Bitmap.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Path.h>
#include <PropertyInfo.h>
#include <Resources.h>
#include <Roster.h>
#include <SymLink.h>

#include <EnhancedMail/BuildConfig.h>

#include "UnitTest.h"

#include "../../../src/event/EventApp.h"
#include "../../../src/calendar/model/CalSettings.h"
#include "../../../src/calendar/model/CalTime.h"
#include "../../../src/calendar/ui/CalIcons.h"


EM_TEST_APP("application/x-vnd.Druware-EmTest-event_app");


extern char** environ;


namespace {


const char* const kNoDaemonSignature
	= "application/x-vnd.Druware-EmTest-event_app-nodaemon";


std::string
scratch_dir(const char* name)
{
	std::string path = std::string(EM_BUILD_DIR)
		+ "/tests/scratch/event_app/" + name;
	std::string command = "rm -rf '" + path + "'";
	if (system(command.c_str()) != 0)
		return std::string();
	if (create_directory(path.c_str(), 0700) != B_OK)
		return std::string();
	return path;
}


bool
write_file(const std::string& path, const std::string& content)
{
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	return file.InitCheck() == B_OK
		&& file.Write(content.data(), content.size())
			== (ssize_t)content.size();
}


const char* const kIcs =
	"BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Druware//event_app//EN\r\n"
	"BEGIN:VEVENT\r\nUID:event-app-1\r\nDTSTAMP:20261101T080000Z\r\n"
	"DTSTART:20261110T100000Z\r\nDTEND:20261110T110000Z\r\n"
	"SUMMARY:Planning\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";


// root/Work/Team/event.ics, outside/import.ics and a folder.
bool
make_tree(const std::string& directory)
{
	return create_directory((directory + "/calendar/Work/Team").c_str(),
			0700) == B_OK
		&& create_directory((directory + "/settings").c_str(), 0700) == B_OK
		&& create_directory((directory + "/outside").c_str(), 0700) == B_OK
		&& write_file(directory + "/calendar/Work/Team/event.ics", kIcs)
		&& write_file(directory + "/outside/import.ics", kIcs);
}


entry_ref
ref_of(const std::string& path)
{
	entry_ref ref;
	get_ref_for_path(path.c_str(), &ref);
	return ref;
}


std::string
quote(const std::string& text)
{
	std::string quoted = "'";
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '\'')
			quoted += "'\\''";
		else
			quoted += text[i];
	}
	return quoted + "'";
}


std::string
event_binary()
{
	return std::string(EM_BUILD_DIR) + "/bin/EnhancedMailEvent";
}


template<typename Condition>
bool
wait_until(Condition condition, bigtime_t timeout = 10000000)
{
	bigtime_t deadline = system_time() + timeout;
	while (!condition()) {
		if (system_time() > deadline)
			return false;
		snooze(20000);
	}
	return true;
}


// The dev application as a child team, killed on destruction if it is
// still running.
class EventProcess {
public:
	EventProcess()
		:
		fTeam(-1)
	{
	}

	~EventProcess()
	{
		if (fTeam >= 0 && !WaitForExit(0, NULL)) {
			kill_team(fTeam);
			int status;
			waitpid(fTeam, &status, 0);
		}
	}

	bool Start(const std::string& directory,
		const std::vector<std::string>& files)
	{
		std::string command = "exec " + quote(event_binary())
			+ " --calendar-root " + quote(directory + "/calendar")
			+ " --settings-dir " + quote(directory + "/settings")
			+ " --daemon " + quote(kNoDaemonSignature);
		for (size_t i = 0; i < files.size(); i++)
			command += " " + quote(files[i]);
		command += " >/dev/null 2>/dev/null";
		const char* argv[] = { "/bin/sh", "-c", command.c_str(), NULL };
		fTeam = load_image(3, argv, (const char**)environ);
		if (fTeam < 0)
			return false;
		return resume_thread(fTeam) == B_OK;
	}

	BMessenger Messenger() const
	{
		return BMessenger(kEmEventSignature, fTeam);
	}

	bool WaitForExit(bigtime_t timeout, int* exitCode)
	{
		bigtime_t deadline = system_time() + timeout;
		team_info info;
		while (get_team_info(fTeam, &info) == B_OK) {
			if (system_time() >= deadline)
				return false;
			snooze(20000);
		}
		int status = 0;
		pid_t waited = waitpid(fTeam, &status, 0);
		fTeam = -1;
		if (exitCode != NULL) {
			*exitCode = waited >= 0 && WIFEXITED(status)
				? WEXITSTATUS(status) : -1;
		}
		return true;
	}

private:
	team_id			fTeam;
};


// The names of the application's windows, through the standard scripting
// suites ("Window" of the application, "InternalName" of a window).
std::vector<std::string>
window_names(const BMessenger& app)
{
	std::vector<std::string> names;
	BMessage count(B_COUNT_PROPERTIES);
	count.AddSpecifier("Window");
	BMessage reply;
	int32 windows = 0;
	if (app.SendMessage(&count, &reply, 5000000, 5000000) != B_OK
		|| reply.FindInt32("result", &windows) != B_OK)
		return names;
	for (int32 i = 0; i < windows; i++) {
		BMessage get(B_GET_PROPERTY);
		get.AddSpecifier("InternalName");
		get.AddSpecifier("Window", i);
		BMessage answer;
		const char* name = NULL;
		if (app.SendMessage(&get, &answer, 5000000, 5000000) == B_OK
			&& answer.FindString("result", &name) == B_OK)
			names.push_back(name);
	}
	return names;
}


int
count_named(const BMessenger& app, const char* name)
{
	std::vector<std::string> names = window_names(app);
	int count = 0;
	for (size_t i = 0; i < names.size(); i++) {
		if (names[i] == name)
			count++;
	}
	return count;
}


// Asks every event and import window to close.
void
close_windows(const BMessenger& app)
{
	BMessage count(B_COUNT_PROPERTIES);
	count.AddSpecifier("Window");
	BMessage reply;
	int32 windows = 0;
	if (app.SendMessage(&count, &reply, 5000000, 5000000) != B_OK
		|| reply.FindInt32("result", &windows) != B_OK)
		return;
	for (int32 i = windows - 1; i >= 0; i--) {
		BMessage quit(B_QUIT_REQUESTED);
		quit.AddSpecifier("Window", i);
		app.SendMessage(&quit);
	}
}


}	// namespace


TEST(EventParsesOptions)
{
	const char* plain[] = { "EnhancedMailEvent", "a.ics", "", "/b.ics" };
	EventOptions options;
	CHECK_STATUS(EventApp::ParseOptions(4, plain, &options), B_OK);
	CHECK_EQ(options.files.CountStrings(), 2);
	CHECK_STR_EQ(options.files.StringAt(0).String(), "a.ics");
	CHECK_STR_EQ(options.daemonSignature.String(), kEmDaemonSignature);

	const char* all[] = { "EnhancedMailEvent", "--calendar-root", "/r",
		"--settings-dir", "/s", "--daemon", "application/x-test", "c.ics" };
	EventOptions full;
	CHECK_STATUS(EventApp::ParseOptions(8, all, &full), B_OK);
	CHECK_STR_EQ(full.calendarRoot.String(), "/r");
	CHECK_STR_EQ(full.settingsDir.String(), "/s");
	CHECK_STR_EQ(full.daemonSignature.String(), "application/x-test");
	CHECK_EQ(full.files.CountStrings(), 1);

	const char* relative[] = { "EnhancedMailEvent", "--calendar-root", "r" };
	EventOptions bad;
	CHECK_STATUS(EventApp::ParseOptions(3, relative, &bad), B_BAD_VALUE);
	const char* unknown[] = { "EnhancedMailEvent", "--zone", "+01:00" };
	CHECK_STATUS(EventApp::ParseOptions(3, unknown, &bad), B_BAD_VALUE);
	const char* missing[] = { "EnhancedMailEvent", "--settings-dir" };
	CHECK_STATUS(EventApp::ParseOptions(2, missing, &bad), B_BAD_VALUE);
}


TEST(EventClassifiesFiles)
{
	std::string directory = scratch_dir("classify");
	CHECK(!directory.empty());
	CHECK(make_tree(directory));
	std::string root = directory + "/calendar";
	std::string own = root + "/Work/Team/event.ics";
	std::string link = directory + "/outside/link.ics";
	BDirectory outside((directory + "/outside").c_str());
	BSymLink symlink;
	CHECK_STATUS(outside.CreateSymLink("link.ics", own.c_str(), &symlink),
		B_OK);

	entry_ref target;
	status_t error;
	CHECK_EQ(EventApp::Classify(root.c_str(), ref_of(own), &target, &error),
		kEventOpenEvent);
	CHECK(target == ref_of(own));
	// A link outside the root to an event below it is that event.
	CHECK_EQ(EventApp::Classify(root.c_str(), ref_of(link), &target,
		&error), kEventOpenEvent);
	CHECK(target == ref_of(own));
	CHECK_EQ(EventApp::Classify(root.c_str(),
		ref_of(directory + "/outside/import.ics"), &target, &error),
		kEventOpenImport);
	CHECK_EQ(EventApp::Classify(root.c_str(),
		ref_of(root + "/Work"), &target, &error), kEventOpenFolder);
	entry_ref gone = ref_of(directory + "/outside/import.ics");
	CHECK_STATUS(BEntry(&gone).Remove(), B_OK);
	CHECK_EQ(EventApp::Classify(root.c_str(), gone, &target, &error),
		kEventOpenMissing);
	CHECK(error != B_OK);
}


TEST(EventNextFullHour)
{
	CalFixedZone zone(3600);
	// 2026-11-10 10:20 UTC is 11:20 local: 12:00 local, 11:00 UTC.
	int64 now = CalUtcSeconds(CalDateTime(CalDate(2026, 11, 10), 10, 20));
	CHECK_EQ(EventApp::NextFullHour(zone, now),
		CalUtcSeconds(CalDateTime(CalDate(2026, 11, 10), 11, 0)));
	// On the hour: the next one.
	int64 onTheHour = CalUtcSeconds(CalDateTime(CalDate(2026, 11, 10), 11));
	CHECK_EQ(EventApp::NextFullHour(zone, onTheHour), onTheHour + 3600);
	// 23:30 local: midnight of the next day.
	int64 late = CalUtcSeconds(CalDateTime(CalDate(2026, 11, 10), 22, 30));
	CHECK_EQ(EventApp::NextFullHour(zone, late),
		CalUtcSeconds(CalDateTime(CalDate(2026, 11, 10), 23, 0)));
}


TEST(EventSettingsReadModifyWrite)
{
	std::string directory = scratch_dir("settings");
	CHECK(!directory.empty());
	CalSettings before;
	before.SetView(2);
	before.SetDefaultCalendar("old");
	before.SetPreviousCalendarApp("application/x-previous");
	CHECK_STATUS(before.Save(directory.c_str()), B_OK);

	CHECK_STATUS(EventApp::RememberCalendar(directory.c_str(), "new"), B_OK);
	CalSettings after;
	CHECK_STATUS(after.Load(directory.c_str()), B_OK);
	CHECK_STR_EQ(after.DefaultCalendar().String(), "new");
	CHECK_EQ(after.View(), 2);
	CHECK(after.ConfirmDeletes());
	// The Calendar's remembered application is never touched.
	CHECK_STR_EQ(after.PreviousCalendarApp().String(),
		"application/x-previous");

	CHECK_STATUS(EventApp::RememberNoDeleteQuestion(directory.c_str()),
		B_OK);
	CHECK_STATUS(after.Load(directory.c_str()), B_OK);
	CHECK(!after.ConfirmDeletes());
	CHECK_STR_EQ(after.DefaultCalendar().String(), "new");
	CHECK_STATUS(EventApp::RememberCalendar(directory.c_str(), ""),
		B_BAD_VALUE);
}


TEST(EventCarriesItsIcons)
{
	BFile file(event_binary().c_str(), B_READ_ONLY);
	CHECK_STATUS(file.InitCheck(), B_OK);
	BResources resources;
	CHECK_STATUS(resources.SetTo(&file), B_OK);
	for (int i = 0; i < kCalIconCount; i++) {
		BBitmap* icon = CalLoadIcon(kCalIconNames[i], 16, &resources);
		CHECK(icon != NULL);
		delete icon;
	}
	BAppFileInfo info(&file);
	CHECK_STATUS(info.InitCheck(), B_OK);
	char signature[B_MIME_TYPE_LENGTH];
	CHECK_STATUS(info.GetSignature(signature), B_OK);
	CHECK_STR_EQ(signature, kEmEventSignature);
	uint32 flags = 0;
	CHECK_STATUS(info.GetAppFlags(&flags), B_OK);
	CHECK_EQ(flags & B_LAUNCH_MASK, (uint32)B_SINGLE_LAUNCH);
	// Dev builds declare no supported type (mimeset would register the dev
	// application for text/calendar).
	BMessage types;
	if (info.GetSupportedTypes(&types) == B_OK)
		CHECK(types.GetString("types", 0, NULL) == NULL);
}


TEST(EventAppOpensOneWindowPerFile)
{
	std::string directory = scratch_dir("windows");
	CHECK(!directory.empty());
	CHECK(make_tree(directory));
	std::string own = directory + "/calendar/Work/Team/event.ics";
	EventProcess process;
	CHECK(process.Start(directory, std::vector<std::string>(1, own)));
	CHECK(wait_until([&]() { return process.Messenger().IsValid(); }));
	BMessenger app = process.Messenger();
	CHECK(wait_until([&]() { return count_named(app, "event") == 1; }));

	// The same file again, and a file outside the root, as Tracker sends
	// them to the running application.
	BMessage refs(B_REFS_RECEIVED);
	entry_ref ownRef = ref_of(own);
	refs.AddRef("refs", &ownRef);
	CHECK_STATUS(app.SendMessage(&refs), B_OK);
	BMessage outside(B_REFS_RECEIVED);
	entry_ref importRef = ref_of(directory + "/outside/import.ics");
	outside.AddRef("refs", &importRef);
	CHECK_STATUS(app.SendMessage(&outside), B_OK);
	CHECK(wait_until([&]() { return count_named(app, "import") == 1; }));
	CHECK_EQ(count_named(app, "event"), 1);

	// Quits after its last window.
	close_windows(app);
	int exitCode = -1;
	CHECK(process.WaitForExit(10000000, &exitCode));
	CHECK_EQ(exitCode, 0);
}


TEST(EventAppWithoutFilesOpensANewEvent)
{
	std::string directory = scratch_dir("new");
	CHECK(!directory.empty());
	CHECK(make_tree(directory));
	EventProcess process;
	CHECK(process.Start(directory, std::vector<std::string>()));
	CHECK(wait_until([&]() { return process.Messenger().IsValid(); }));
	BMessenger app = process.Messenger();
	CHECK(wait_until([&]() { return count_named(app, "event") == 1; }));
	BMessage get(B_GET_PROPERTY);
	get.AddSpecifier("Title");
	get.AddSpecifier("Window", (int32)0);
	BMessage reply;
	CHECK_STATUS(app.SendMessage(&get, &reply, 5000000, 5000000), B_OK);
	CHECK_STR_EQ(reply.GetString("result", ""), "New event");

	close_windows(app);
	int exitCode = -1;
	CHECK(process.WaitForExit(10000000, &exitCode));
	CHECK_EQ(exitCode, 0);
}


TEST(EventAppRefusesAFolder)
{
	std::string directory = scratch_dir("folder");
	CHECK(!directory.empty());
	CHECK(make_tree(directory));
	EventProcess process;
	CHECK(process.Start(directory,
		std::vector<std::string>(1, directory + "/calendar/Work")));
	CHECK(wait_until([&]() { return process.Messenger().IsValid(); }));
	BMessenger app = process.Messenger();
	// The alert names it; no event or import window opens.
	CHECK(wait_until([&]() { return !window_names(app).empty(); }));
	CHECK_EQ(count_named(app, "event"), 0);
	CHECK_EQ(count_named(app, "import"), 0);
	close_windows(app);
	int exitCode = -1;
	CHECK(process.WaitForExit(10000000, &exitCode));
	CHECK_EQ(exitCode, 0);
}
