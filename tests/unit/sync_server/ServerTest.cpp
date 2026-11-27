/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The sync server calendar_sync (src/sync, standalone-calendar.md 6, 7),
// area sync_server: the dev binary run as a child process with --root,
// --settings-dir, --addon-path, --log-dir, --now and --no-timer on scratch
// directories, and the fake add-on of fixtures/: the add-on loaded, an ABI
// major mismatch and bad ids refused and logged, a duplicate id won by
// the later root, the directories reconciled at the start and by a reload
// (add, rename, remove; an unusable file changes nothing), the refresh
// message with and without an id and with force, an unknown id, a refused
// create and an unknown type, cancel during a slow fetch, an add-on
// exception as a failed refresh, quit with a stuck fetch, the log file
// written and rotated, no address or path in the log, and a second launch
// refused. Every test first ends any running dev server, and every server
// a test starts is ended when the test ends, also on a failure.


#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <string>
#include <vector>

#include <Application.h>
#include <Directory.h>
#include <Entry.h>
#include <List.h>
#include <Message.h>
#include <Messenger.h>
#include <Node.h>
#include <Path.h>
#include <Roster.h>
#include <fs_attr.h>

#include <HaikuCalendar/BuildConfig.h>
#include <HaikuCalendar/PimFiles.h>
#include <HaikuCalendar/Subscriptions.h>
#include <HaikuCalendar/SyncProtocol.h>

#include "UnitTest.h"

#include "../../support/ScratchUtil.h"
#include "../../../src/sync/LogFile.h"


EM_TEST_APP("application/x-vnd.Druware-EmTest-sync_server");


extern char** environ;


namespace {


const int64 kNow = 1794312000;
const char* const kSecretHost = "secret.example.org";
const char* const kSecretToken = "s3cr3t-token";


std::string
addon_root(const char* name)
{
	return std::string(EM_TEST_FIXTURE_DIR) + "/addons/" + name;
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


template<typename Condition>
bool
wait_until(Condition condition, bigtime_t timeout = 15000000)
{
	bigtime_t deadline = system_time() + timeout;
	while (!condition()) {
		if (system_time() > deadline)
			return false;
		snooze(20000);
	}
	return true;
}


// Ends every running team of the dev server's signature.
void
kill_servers()
{
	BList teams;
	be_roster->GetAppList(kCalSyncSignature, &teams);
	for (int32 i = 0; i < teams.CountItems(); i++) {
		team_id team = (team_id)(addr_t)teams.ItemAt(i);
		kill_team(team);
		team_info info;
		wait_until([&] { return get_team_info(team, &info) != B_OK; },
			5000000);
	}
}


int32
count_servers()
{
	BList teams;
	be_roster->GetAppList(kCalSyncSignature, &teams);
	return teams.CountItems();
}


std::string
vevent(const char* uid, const char* summary, const char* start)
{
	return std::string("BEGIN:VEVENT\r\nUID:") + uid
		+ "\r\nDTSTAMP:20261101T000000Z\r\nDTSTART:" + start
		+ "\r\nDTEND:" + start + "\r\nSUMMARY:" + summary
		+ "\r\nEND:VEVENT\r\n";
}


std::string
feed(const std::string& events)
{
	return "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Druware//sync_server//EN"
		"\r\n" + events + "END:VCALENDAR\r\n";
}


const std::string kTwoEvents = feed(
	vevent("one@test", "First", "20261110T090000Z")
	+ vevent("two@test", "Second", "20261111T090000Z"));


int32
count_files(const std::string& directory)
{
	BDirectory dir(directory.c_str());
	if (dir.InitCheck() != B_OK)
		return -1;
	int32 count = 0;
	BEntry entry;
	while (dir.GetNextEntry(&entry) == B_OK) {
		if (entry.IsFile())
			count++;
	}
	return count;
}


int32
count_text(const std::string& text, const std::string& part)
{
	int32 count = 0;
	for (size_t at = text.find(part); at != std::string::npos;
			at = text.find(part, at + part.size()))
		count++;
	return count;
}


bool
has_attr(const std::string& path, const char* name)
{
	BNode node(path.c_str());
	attr_info info;
	return node.InitCheck() == B_OK && node.GetAttrInfo(name, &info) == B_OK;
}


int64
read_int64_attr(const std::string& path, const char* name)
{
	BNode node(path.c_str());
	int64 value = -1;
	if (node.ReadAttr(name, B_INT64_TYPE, 0, &value, sizeof(value))
			!= (ssize_t)sizeof(value))
		return -1;
	return value;
}


std::string
string_attr(const std::string& path, const char* name)
{
	std::string value;
	read_string_attr(path, name, &value);
	// read_string_attr keeps the terminating NUL.
	if (!value.empty() && value[value.size() - 1] == '\0')
		value.erase(value.size() - 1);
	return value;
}


CalSubscription
subscription(const char* name, const char* mode, const char* type = "fake")
{
	CalSubscription result;
	result.name = name;
	result.type = type;
	result.settings.AddString("url",
		std::string("https://").append(kSecretHost)
			.append("/feed.ics?token=").append(kSecretToken).c_str());
	result.settings.AddString("mode", mode);
	result.settings.AddString("blob", kTwoEvents.c_str());
	result.settings.AddString("etag", "\"v1\"");
	return result;
}


// The scratch tree of one test: root (the calendar root), settings, log.
struct Tree {
	std::string	base;
	std::string	root;
	std::string	settings;
	std::string	logDir;

	explicit Tree(const char* name)
	{
		base = reset_scratch(name);
		root = base + "/Calendar";
		settings = base + "/settings";
		logDir = base + "/log";
		create_directory(root.c_str(), 0755);
		create_directory(settings.c_str(), 0700);
	}

	std::string Log() const
	{
		return logDir + "/" + kCalLogFileName;
	}

	std::string LogText() const
	{
		std::string text;
		read_text_file(Log(), &text);
		return text;
	}

	bool LogHas(const std::string& part,
		bigtime_t timeout = 15000000) const
	{
		return wait_until([&] {
			return LogText().find(part) != std::string::npos; }, timeout);
	}

	std::string Folder(const char* name) const
	{
		return root + "/Subscriptions/" + name;
	}
};


// The dev server as a child team; ended on destruction if it still runs.
class Server {
public:
	Server()
		:
		fTeam(-1)
	{
	}

	~Server()
	{
		if (fTeam >= 0 && !WaitForExit(0, NULL)) {
			kill_team(fTeam);
			int status;
			waitpid(fTeam, &status, 0);
		}
		kill_servers();
	}

	bool Start(const Tree& tree, const std::string& addOnPath = addon_root("a"),
		bool timer = false)
	{
		std::string command = "unset CAL_ADDON_PATH; exec "
			+ quote(std::string(EM_BUILD_DIR) + "/bin/calendar_sync")
			+ " --root " + quote(tree.root)
			+ " --settings-dir " + quote(tree.settings)
			+ " --log-dir " + quote(tree.logDir)
			+ " --addon-path " + quote(addOnPath)
			// The timer needs a clock that moves.
			+ (timer ? "" : " --now " + std::to_string(kNow) + " --no-timer")
			+ " >/dev/null 2>/dev/null";
		const char* argv[] = { "/bin/sh", "-c", command.c_str(), NULL };
		fTeam = load_image(3, argv, (const char**)environ);
		if (fTeam < 0 || resume_thread(fTeam) != B_OK)
			return false;
		return true;
	}

	// Started and through its start-up reconcile.
	bool StartReady(const Tree& tree,
		const std::string& addOnPath = addon_root("a"))
	{
		return Start(tree, addOnPath) && tree.LogHas(" subscriptions; ");
	}

	team_id Team() const { return fTeam; }

	bool Running() const
	{
		team_info info;
		return fTeam >= 0 && get_team_info(fTeam, &info) == B_OK;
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

	// The reply's error, or the send's.
	status_t Send(uint32 what, const char* id = NULL, bool force = false)
	{
		BMessenger messenger(kCalSyncSignature, fTeam);
		BMessage message(what);
		if (id != NULL)
			message.AddString(kCalSyncFieldId, id);
		if (force)
			message.AddBool(kCalSyncFieldForce, true);
		BMessage reply;
		status_t status = messenger.SendMessage(&message, &reply, 2000000,
			2000000);
		if (status != B_OK)
			return status;
		return reply.GetInt32(kCalSyncFieldError, B_ERROR);
	}

	status_t Quit()
	{
		BMessenger messenger(kCalSyncSignature, fTeam);
		return messenger.SendMessage(B_QUIT_REQUESTED);
	}

private:
	team_id		fTeam;
};


// Writes the subscriptions; their new ids are set in list.
bool
write_settings(const Tree& tree, std::vector<CalSubscription>* list)
{
	CalSubscriptions subscriptions;
	for (size_t i = 0; i < list->size(); i++) {
		(*list)[i].interval = 3600;
		if (subscriptions.Add(&(*list)[i]) != B_OK)
			return false;
	}
	return subscriptions.Save(tree.settings.c_str()) == B_OK;
}


}	// namespace


TEST(ServerLoadsTheFakeAddOn)
{
	kill_servers();
	Tree tree("loads");
	Server server;
	CHECK(server.StartReady(tree));
	CHECK(tree.LogHas("INFO sync.addon add-on 'fake' 1-a loaded"));
	CHECK(server.Running());
}


TEST(ServerRefusesBadAddOns)
{
	kill_servers();
	Tree tree("refuses");
	Server server;
	CHECK(server.StartReady(tree));
	CHECK(tree.LogHas("WARNING sync.addon add-on file 'fake2' refused: its "
		"ABI major version is not the server's"));
	CHECK(tree.LogHas("WARNING sync.addon add-on file 'Bad' refused: its id "
		"is not valid"));
	CHECK(tree.LogHas("WARNING sync.addon add-on file 'mismatch' refused: "
		"its id is not its file name"));
	// fake, and the ical add-on of this dev build (kCalDevAddOnRoot).
	std::string log = tree.LogText();
	CHECK(tree.LogHas("add-on 'fake' 1-a loaded"));
	CHECK(tree.LogHas("add-on 'ical' "));
	CHECK_EQ(count_text(log, " loaded"), (int32)2);
}


TEST(ServerDuplicateIdLaterRootWins)
{
	kill_servers();
	Tree tree("duplicate");
	Server server;
	CHECK(server.StartReady(tree, addon_root("a") + ":" + addon_root("b")));
	CHECK(tree.LogHas("add-on 'fake' 1-b loaded"));
	CHECK(tree.LogText().find("add-on 'fake' 1-a loaded")
		== std::string::npos);
}


TEST(ServerStartMakesAndRefreshesFolders)
{
	kill_servers();
	Tree tree("start");
	std::vector<CalSubscription> list(1, subscription("Holidays", "ok"));
	CHECK(write_settings(tree, &list));
	Server server;
	CHECK(server.StartReady(tree));
	std::string folder = tree.Folder("Holidays");
	CHECK(wait_until([&] { return count_files(folder) == 2; }));
	CHECK(wait_until([&] {
		return read_int64_attr(folder, CAL_ATTR_PIM_LAST_SYNC) == kNow; }));
	CHECK_STR_EQ(string_attr(folder, CAL_ATTR_SUBSCRIPTION).c_str(),
		list[0].id.String());
	int32 readOnly = 0;
	CHECK(read_int32_attr(folder, CAL_ATTR_READONLY, &readOnly));
	CHECK_EQ(readOnly, (int32)1);
	CHECK_STR_EQ(string_attr(folder, CAL_ATTR_SUB_ETAG).c_str(), "\"v1\"");
	CHECK(!has_attr(folder, CAL_ATTR_SUB_ERROR));
	CHECK(!has_attr(folder, CAL_ATTR_SUB_BUSY));
}


TEST(ServerReloadReconcilesFolders)
{
	kill_servers();
	Tree tree("reload");
	std::vector<CalSubscription> list(1, subscription("Holidays", "ok"));
	CHECK(write_settings(tree, &list));
	Server server;
	CHECK(server.StartReady(tree));
	CHECK(wait_until([&] {
		return count_files(tree.Folder("Holidays")) == 2; }));

	// Add one, rename the other.
	CalSubscriptions subscriptions;
	CHECK_STATUS(subscriptions.Load(tree.settings.c_str()), B_OK);
	CalSubscription renamed = *subscriptions.At(0);
	renamed.name = "School";
	CHECK_STATUS(subscriptions.Update(renamed), B_OK);
	CalSubscription added = subscription("Sports", "ok");
	CHECK_STATUS(subscriptions.Add(&added), B_OK);
	CHECK_STATUS(subscriptions.Save(tree.settings.c_str()), B_OK);
	CHECK_STATUS(server.Send(kCalSyncMsgReload), B_OK);
	CHECK(wait_until([&] {
		return count_files(tree.Folder("Sports")) == 2; }));
	CHECK(wait_until([&] {
		return count_files(tree.Folder("School")) == 2; }));
	CHECK(!path_exists(tree.Folder("Holidays")));
	CHECK_STR_EQ(string_attr(tree.Folder("School"),
		CAL_ATTR_SUBSCRIPTION).c_str(), renamed.id.String());
	// The rename rewrites CAL:calendar on the files.
	CHECK(wait_until([&] {
		BDirectory dir(tree.Folder("School").c_str());
		BEntry entry;
		while (dir.GetNextEntry(&entry) == B_OK) {
			BPath path;
			entry.GetPath(&path);
			if (string_attr(path.Path(), "CAL:calendar") != "School")
				return false;
		}
		return true;
	}));

	// An unusable file changes nothing.
	CHECK(write_file(tree.settings + "/" + CalSubscriptions::kFileName,
		"not a message"));
	CHECK_STATUS(server.Send(kCalSyncMsgReload), B_BAD_DATA);
	CHECK(tree.LogHas("ERROR sync.app the subscriptions file cannot be used"));
	snooze(300000);
	CHECK(path_exists(tree.Folder("School")));
	CHECK(path_exists(tree.Folder("Sports")));

	// Remove one.
	CHECK_STATUS(subscriptions.Remove(renamed.id.String()), B_OK);
	CHECK_STATUS(subscriptions.Save(tree.settings.c_str()), B_OK);
	CHECK_STATUS(server.Send(kCalSyncMsgReload), B_OK);
	CHECK(wait_until([&] { return !path_exists(tree.Folder("School")); }));
	CHECK(path_exists(tree.Folder("Sports")));
	CHECK(tree.LogHas("subscription " + std::string(renamed.id.String())
		+ ": removed"));
}


TEST(ServerRefreshMessages)
{
	kill_servers();
	Tree tree("refresh");
	std::vector<CalSubscription> list;
	list.push_back(subscription("First", "ok"));
	list.push_back(subscription("Second", "ok"));
	CHECK(write_settings(tree, &list));
	Server server;
	CHECK(server.StartReady(tree));
	std::string first = "subscription " + std::string(list[0].id.String())
		+ ": refresh";
	std::string second = "subscription " + std::string(list[1].id.String())
		+ ": refresh";
	CHECK(wait_until([&] {
		return count_text(tree.LogText(), "fetch without validators") == 2
			&& count_text(tree.LogText(), "refreshed: ") == 2; }));

	// One id: the validators are sent, the answer is a 304.
	CHECK_STATUS(server.Send(kCalSyncMsgRefresh, list[0].id.String()), B_OK);
	CHECK(wait_until([&] {
		return count_text(tree.LogText(), "fetch with validators") == 1
			&& count_text(tree.LogText(), "not modified") == 1; }));
	CHECK_EQ(count_text(tree.LogText(), first), (int32)2);
	CHECK_EQ(count_text(tree.LogText(), second), (int32)1);

	// force: the validators are dropped first.
	CHECK_STATUS(server.Send(kCalSyncMsgRefresh, list[0].id.String(), true),
		B_OK);
	CHECK(wait_until([&] {
		return count_text(tree.LogText(), "fetch without validators") == 3; }));
	CHECK(tree.LogHas(first + " (forced)"));

	// No id: every subscription.
	CHECK_STATUS(server.Send(kCalSyncMsgRefresh), B_OK);
	CHECK(wait_until([&] {
		return count_text(tree.LogText(), first) == 4
			&& count_text(tree.LogText(), second) == 2
			&& count_text(tree.LogText(), "not modified") == 3; }));

	CHECK_STATUS(server.Send(kCalSyncMsgRefresh, "no-such-id"),
		B_NAME_NOT_FOUND);
}


TEST(ServerRefusedCreateAndUnknownType)
{
	kill_servers();
	Tree tree("create");
	std::vector<CalSubscription> list;
	list.push_back(subscription("Refused", "refuse"));
	list.push_back(subscription("Unknown", "ok", "nosuch"));
	list.push_back(subscription("Failing", "fail"));
	CHECK(write_settings(tree, &list));
	Server server;
	CHECK(server.StartReady(tree));
	CHECK(wait_until([&] {
		return string_attr(tree.Folder("Refused"), CAL_ATTR_SUB_ERROR)
			== "The address is not valid"; }));
	CHECK(wait_until([&] {
		return string_attr(tree.Folder("Unknown"), CAL_ATTR_SUB_ERROR)
			== "No add-on for this subscription type"; }));
	CHECK(wait_until([&] {
		return string_attr(tree.Folder("Failing"), CAL_ATTR_SUB_ERROR)
			== "The server answered 503"; }));
	int32 failures = 0;
	CHECK(read_int32_attr(tree.Folder("Failing"), CAL_ATTR_SUB_FAILURES,
		&failures));
	CHECK_EQ(failures, (int32)1);
	CHECK_EQ(read_int64_attr(tree.Folder("Failing"), CAL_ATTR_SUB_ATTEMPT),
		kNow);
	CHECK_EQ(count_files(tree.Folder("Failing")), (int32)0);
	CHECK(server.Running());
}


TEST(ServerCancelDuringSlowFetch)
{
	kill_servers();
	Tree tree("cancel");
	std::vector<CalSubscription> list(1, subscription("Slow", "slow"));
	CHECK(write_settings(tree, &list));
	Server server;
	CHECK(server.StartReady(tree));
	CHECK(tree.LogHas("fetch started"));
	CHECK(has_attr(tree.Folder("Slow"), CAL_ATTR_SUB_BUSY));
	// Already running.
	CHECK_STATUS(server.Send(kCalSyncMsgRefresh, list[0].id.String()),
		B_BUSY);

	bigtime_t start = system_time();
	CHECK_STATUS(server.Quit(), B_OK);
	int exitCode = -1;
	CHECK(server.WaitForExit(5000000, &exitCode));
	CHECK(system_time() - start < 5000000);
	CHECK_EQ(exitCode, 0);
	std::string log = tree.LogText();
	CHECK(log.find("cancel seen") != std::string::npos);
	CHECK(log.find("calendar_sync stopped") != std::string::npos);
	CHECK(!has_attr(tree.Folder("Slow"), CAL_ATTR_SUB_BUSY));
	CHECK_STR_EQ(string_attr(tree.Folder("Slow"), CAL_ATTR_SUB_ERROR).c_str(),
		"The refresh was cancelled");
}


TEST(ServerAddOnExceptionIsAFailedRefresh)
{
	kill_servers();
	Tree tree("exception");
	std::vector<CalSubscription> list(1, subscription("Thrower", "throw"));
	CHECK(write_settings(tree, &list));
	Server server;
	CHECK(server.StartReady(tree));
	// The error is written before busy is cleared: wait for both.
	CHECK(wait_until([&] {
		return string_attr(tree.Folder("Thrower"), CAL_ATTR_SUB_ERROR)
				== "The add-on 'fake' failed unexpectedly"
			&& !has_attr(tree.Folder("Thrower"), CAL_ATTR_SUB_BUSY); }));
	CHECK(tree.LogHas("ERROR sync.sched subscription "
		+ std::string(list[0].id.String())
		+ ": add-on 'fake' failed unexpectedly"));
	CHECK(!has_attr(tree.Folder("Thrower"), CAL_ATTR_SUB_BUSY));
	// The server goes on.
	CHECK(server.Running());
	CHECK_STATUS(server.Send(kCalSyncMsgRefresh, list[0].id.String()), B_OK);
	CHECK(wait_until([&] {
		return count_text(tree.LogText(), "failed unexpectedly") >= 4; }));
	CHECK(server.Running());
}


TEST_WITH_TIMEOUT(ServerQuitWithStuckFetch, 60)
{
	kill_servers();
	Tree tree("stuck");
	std::vector<CalSubscription> list(1, subscription("Stuck", "stuck"));
	CHECK(write_settings(tree, &list));
	Server server;
	CHECK(server.StartReady(tree));
	CHECK(tree.LogHas("fetch started"));
	bigtime_t start = system_time();
	CHECK_STATUS(server.Quit(), B_OK);
	int exitCode = -1;
	CHECK(server.WaitForExit(20000000, &exitCode));
	bigtime_t took = system_time() - start;
	// The worker gets 10 s.
	CHECK(took >= 9000000);
	CHECK(took < 20000000);
	CHECK_EQ(exitCode, 1);
	CHECK(tree.LogText().find(
		"ERROR sync.app the worker did not stop; the server ends")
		!= std::string::npos);
	CHECK_EQ(count_servers(), (int32)0);
}


TEST(ServerLogWrittenAndRotated)
{
	kill_servers();
	Tree tree("log");
	create_directory(tree.logDir.c_str(), 0700);
	// Over 1 MiB at the start: moved to .1.
	std::string old(CalLogFile::kMaxBytes + 10, 'x');
	old.replace(0, 4, "OLD\n");
	CHECK(write_file(tree.Log(), old));
	Server server;
	CHECK(server.StartReady(tree));
	std::string backup;
	CHECK(read_text_file(tree.Log() + ".1", &backup));
	CHECK(backup.compare(0, 4, "OLD\n") == 0);
	std::string log = tree.LogText();
	CHECK(log.find("OLD") == std::string::npos);
	CHECK(log.size() < 4096);

	// One line per entry: date, time, level, component, message.
	std::string first = log.substr(0, log.find('\n'));
	CHECK(first.size() > 20);
	CHECK(first[4] == '-' && first[7] == '-' && first[10] == ' '
		&& first[13] == ':' && first[16] == ':' && first[19] == ' ');
	CHECK(first.find(" INFO sync.app calendar_sync ") == 19);
	struct stat st;
	CHECK(stat(tree.Log().c_str(), &st) == 0);
	CHECK_EQ(st.st_mode & 0777, (mode_t)0600);
}


TEST(ServerLogRotatesWhileWriting)
{
	std::string directory = reset_scratch("rotate");
	std::string path = directory + "/test.log";
	{
		CalLogFile file;
		CHECK_STATUS(file.Open(path.c_str()), B_OK);
		std::string message(500, 'm');
		for (int i = 0; i < 2200; i++)
			file.Consume(kCalLogInfo, "sync.test", B_OK, message.c_str());
		file.Consume(kCalLogError, "sync.test", B_DEVICE_FULL, "last\nline");
	}
	struct stat st;
	CHECK(stat((path + ".1").c_str(), &st) == 0);
	CHECK(st.st_size > CalLogFile::kMaxBytes);
	CHECK(st.st_size < CalLogFile::kMaxBytes + 1024);
	std::string text;
	CHECK(read_text_file(path, &text));
	CHECK(text.size() < (size_t)CalLogFile::kMaxBytes);
	std::string last = text.substr(text.rfind('\n', text.size() - 2) + 1);
	CHECK(last.find(" ERROR sync.test last line (") != std::string::npos);
	CHECK(last[last.size() - 1] == '\n');
	CHECK(last.find(strerror(B_DEVICE_FULL)) != std::string::npos);
}


TEST(ServerLogHasNoAddressOrPath)
{
	kill_servers();
	Tree tree("secret");
	std::vector<CalSubscription> list;
	list.push_back(subscription("Good", "ok"));
	list.push_back(subscription("Failing", "fail"));
	list.push_back(subscription("Refused", "refuse"));
	list.push_back(subscription("Thrower", "throw"));
	CHECK(write_settings(tree, &list));
	Server server;
	CHECK(server.StartReady(tree));
	CHECK(wait_until([&] {
		// All four first refreshes done, so none is busy for the forced ones.
		return count_text(tree.LogText(), ": refresh") == 4
			&& !has_attr(tree.Folder("Good"), CAL_ATTR_SUB_BUSY)
			&& !has_attr(tree.Folder("Failing"), CAL_ATTR_SUB_BUSY)
			&& !has_attr(tree.Folder("Refused"), CAL_ATTR_SUB_BUSY)
			&& !has_attr(tree.Folder("Thrower"), CAL_ATTR_SUB_BUSY)
			&& has_attr(tree.Folder("Thrower"), CAL_ATTR_SUB_ERROR); }));
	CHECK_STATUS(server.Send(kCalSyncMsgRefresh, NULL, true), B_OK);
	CHECK(wait_until([&] {
		return count_text(tree.LogText(), ": refresh (forced)") == 4; }));
	CHECK_STATUS(server.Quit(), B_OK);
	CHECK(server.WaitForExit(5000000, NULL));

	std::string log = tree.LogText();
	CHECK(log.find(kSecretHost) == std::string::npos);
	CHECK(log.find(kSecretToken) == std::string::npos);
	CHECK(log.find("https://") == std::string::npos);
	CHECK(log.find(tree.base) == std::string::npos);
	CHECK(log.find("/Subscriptions") == std::string::npos);
	CHECK(log.find("First") == std::string::npos);	// an event title
}


TEST(ServerSecondLaunchRefused)
{
	kill_servers();
	Tree tree("single");
	Server first;
	CHECK(first.StartReady(tree));
	CHECK_EQ(count_servers(), (int32)1);
	Server second;
	CHECK(second.Start(tree));
	CHECK(second.WaitForExit(10000000, NULL));
	CHECK(first.Running());
	CHECK_EQ(count_servers(), (int32)1);
	CHECK_EQ(count_text(tree.LogText(), "calendar_sync 0"), (int32)1);
	CHECK_STATUS(first.Send(kCalSyncMsgRefresh, "no-such-id"),
		B_NAME_NOT_FOUND);
}


// Spike U6 on this box: BRoster::Launch of the server returns once it is
// running, a second Launch is B_ALREADY_RUNNING with no second team.
TEST(ServerRosterLaunchTwice)
{
	kill_servers();
	Tree tree("roster");
	std::string binary = std::string(EM_BUILD_DIR) + "/bin/calendar_sync";
	entry_ref ref;
	CHECK_STATUS(get_ref_for_path(binary.c_str(), &ref), B_OK);
	std::string now = std::to_string(kNow);
	const char* args[] = {
		"--root", tree.root.c_str(), "--settings-dir", tree.settings.c_str(),
		"--log-dir", tree.logDir.c_str(), "--now", now.c_str(), "--no-timer"
	};
	team_id team = -1;
	status_t status = be_roster->Launch(&ref, 9, args, &team);
	// Ended whatever happens below. Launch can return before the team has
	// registered, when GetAppList does not list it yet.
	struct Ender {
		team_id team;
		~Ender()
		{
			if (team >= 0)
				kill_team(team);
			kill_servers();
		}
	} ender = { team };
	CHECK_STATUS(status, B_OK);
	CHECK(team >= 0);
	CHECK(wait_until([] { return count_servers() == 1; }));
	CHECK(BMessenger(kCalSyncSignature).IsValid());
	team_id second = -1;
	CHECK_STATUS(be_roster->Launch(&ref, 9, args, &second),
		B_ALREADY_RUNNING);
	CHECK_EQ(count_servers(), (int32)1);
	CHECK(tree.LogHas(" subscriptions; "));
	CHECK_EQ(count_text(tree.LogText(), "calendar_sync 0"), (int32)1);
}


// The start-up catch-up through the timer: a due subscription is
// refreshed within the jitter, one refreshed recently is not.
TEST_WITH_TIMEOUT(ServerTimerCatchesUpAtStart, 90)
{
	kill_servers();
	Tree tree("timer");
	std::vector<CalSubscription> list;
	list.push_back(subscription("Due", "ok"));
	list.push_back(subscription("Fresh", "ok"));
	CHECK(write_settings(tree, &list));
	{
		Server server;
		CHECK(server.StartReady(tree));
		CHECK(wait_until([&] {
			return count_text(tree.LogText(), "refreshed: ") == 2; }));
		CHECK_STATUS(server.Quit(), B_OK);
		CHECK(server.WaitForExit(5000000, NULL));
	}
	// Due an hour ago; refreshed just now.
	int64 now = time(NULL);
	int64 old = now - 7200;
	BNode dueNode(tree.Folder("Due").c_str());
	CHECK(dueNode.WriteAttr(CAL_ATTR_SUB_ATTEMPT, B_INT64_TYPE, 0, &old,
		sizeof(old)) == (ssize_t)sizeof(old));
	BNode freshNode(tree.Folder("Fresh").c_str());
	CHECK(freshNode.WriteAttr(CAL_ATTR_SUB_ATTEMPT, B_INT64_TYPE, 0, &now,
		sizeof(now)) == (ssize_t)sizeof(now));

	std::string due = "subscription " + std::string(list[0].id.String())
		+ ": refresh";
	std::string fresh = "subscription " + std::string(list[1].id.String())
		+ ": refresh";
	Server server;
	CHECK(server.Start(tree, addon_root("a"), true));
	CHECK(tree.LogHas(" subscriptions; "));
	CHECK(wait_until([&] { return count_text(tree.LogText(), due) == 2; },
		45000000));
	CHECK(read_int64_attr(tree.Folder("Due"), CAL_ATTR_SUB_ATTEMPT) >= now);
	snooze(1000000);
	CHECK_EQ(count_text(tree.LogText(), fresh), (int32)1);
}
