/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// Cross-process smoke of the dev Calendar binary (section 7 of
// docs/design/calendar-app.md, calendar_shell): started with --test-hook,
// a scratch calendar root and settings directory, a fixed clock and zone;
// its windows listed, a view
// switched through the hook, quit with status 0 within 5 s; the same
// binary without --test-hook ignores the hook's command; invalid options
// end it with status 2.


#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <Application.h>
#include <Directory.h>
#include <Node.h>
#include <Path.h>
#include <Roster.h>

#include <HaikuCalendar/BuildConfig.h>

#include "UnitTest.h"

#include "ShellSupport.h"
#include "../../../src/testhook/SettingsTestHook.h"


extern char** environ;


namespace {


std::string
calendar_binary()
{
	return std::string(EM_BUILD_DIR) + "/bin/Calendar";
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


// The dev application as a child team, killed on destruction if it is
// still running.
class CalendarProcess {
public:
	CalendarProcess()
		:
		fTeam(-1)
	{
	}

	~CalendarProcess()
	{
		if (fTeam >= 0 && !WaitForExit(0, NULL)) {
			kill_team(fTeam);
			int status;
			waitpid(fTeam, &status, 0);
		}
	}

	// Through the shell, so that its stderr goes to stderrPath.
	bool Start(const std::vector<std::string>& arguments,
		const std::string& stderrPath)
	{
		std::string command = "exec " + quote(calendar_binary());
		for (size_t i = 0; i < arguments.size(); i++)
			command += " " + quote(arguments[i]);
		command += " >/dev/null 2>" + quote(stderrPath);
		const char* argv[] = { "/bin/sh", "-c", command.c_str(), NULL };
		fTeam = load_image(3, argv, (const char**)environ);
		if (fTeam < 0)
			return false;
		return resume_thread(fTeam) == B_OK;
	}

	bool WaitForRegistration()
	{
		return wait_until([&]() { return Messenger().IsValid(); }, 10000000);
	}

	BMessenger Messenger() const
	{
		return BMessenger(kCalCalendarSignature, fTeam);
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


BMessage
hook_request(const char* command, const char* window = NULL,
	const char* control = NULL)
{
	BMessage request(kSettingsTestCommand);
	request.AddString("command", command);
	if (window != NULL)
		request.AddString("window", window);
	if (control != NULL)
		request.AddString("control", control);
	return request;
}


status_t
send(const BMessenger& messenger, BMessage request, BMessage* reply = NULL)
{
	BMessage localReply;
	if (reply == NULL)
		reply = &localReply;
	status_t status = messenger.SendMessage(&request, reply, 10000000,
		30000000);
	if (status != B_OK)
		return status;
	if (reply->what != B_REPLY)
		return B_BAD_REPLY;
	return reply->GetInt32("error", B_BAD_DATA);
}


status_t
wait_for(const BMessenger& messenger, const char* control, const char* until)
{
	BMessage wait = hook_request("wait", kUiWindowMain, control);
	wait.AddString("until", until);
	wait.AddInt32("timeout_ms", 10000);
	return send(messenger, wait);
}


bool
find_control(const BMessage& dump, const char* name, BMessage* control)
{
	BMessage entry;
	for (int32 i = 0; dump.FindMessage("control", i, &entry) == B_OK; i++) {
		if (strcmp(entry.GetString("name", ""), name) == 0) {
			*control = entry;
			return true;
		}
	}
	return false;
}


// A scratch tree with one synced calendar, Work/Team.
bool
make_tree(const std::string& directory)
{
	return create_directory((directory + "/calendar/Work").c_str(), 0700)
			== B_OK
		&& create_directory((directory + "/settings").c_str(), 0700) == B_OK
		&& make_calendar(directory + "/calendar", "Work", "Team",
			"AAMkTeam", kShellNow - 600);
}


std::vector<std::string>
arguments(const std::string& directory, bool hook)
{
	std::vector<std::string> list;
	if (hook)
		list.push_back("--test-hook");
	list.push_back("--calendar-root");
	list.push_back(directory + "/calendar");
	list.push_back("--settings-dir");
	list.push_back(directory + "/settings");
	list.push_back("--now");
	list.push_back("2026-11-10T10:20:00Z");
	list.push_back("--zone");
	list.push_back("+01:00");
	return list;
}


bool
path_exists_here(const std::string& path)
{
	return BEntry(path.c_str()).Exists();
}


}	// namespace


TEST(CalendarAppDrivenThroughTheHook)
{
	std::string directory = shell_scratch_dir("smoke");
	CHECK(!directory.empty());
	CHECK(make_tree(directory));
	std::string errors = directory + "/stderr.txt";
	CalendarProcess process;
	CHECK(process.Start(arguments(directory, true), errors));
	CHECK(process.WaitForRegistration());
	BMessenger app = process.Messenger();

	CHECK_STATUS(wait_for(app, kUiMainToolbarTitle, "visible"), B_OK);
	BMessage reply;
	CHECK_STATUS(send(app, hook_request("windows"), &reply), B_OK);
	BMessage window;
	bool listed = false;
	for (int32 i = 0; reply.FindMessage("window", i, &window) == B_OK; i++) {
		if (strcmp(window.GetString("name", ""), kUiWindowMain) == 0) {
			listed = true;
			CHECK_STR_EQ(window.GetString("title", ""), "Calendar");
			CHECK(window.GetBool("visible", false));
		}
	}
	CHECK(listed);

	// The week of 10 November 2026 (the --now day at UTC+1), in the
	// user's locale, which this process reads the same way.
	CalSystemLocale locale;
	BMessage dump;
	CHECK_STATUS(send(app, hook_request("dump", kUiWindowMain), &dump),
		B_OK);
	BMessage control;
	CHECK(find_control(dump, kUiMainToolbarTitle, &control));
	CHECK_STR_EQ(control.GetString("text", ""), CalPeriodTitle(locale,
		CAL_PERIOD_WEEK, CalDate(2026, 11, 10)).String());
	// The toolbar icons (CB-2): the real binary carries them, so the
	// buttons have no label and a tooltip.
	const char* const iconOnly[] = { kUiMainToolbarSidebar,
		kUiMainToolbarPrevious, kUiMainToolbarNext, kUiMainToolbarToday,
		kUiMainToolbarNew };
	for (size_t i = 0; i < sizeof(iconOnly) / sizeof(iconOnly[0]); i++) {
		CHECK(find_control(dump, iconOnly[i], &control));
		CHECK_STR_EQ(control.GetString("text", "?"), "");
		CHECK(control.GetBool("tooltip", false));
	}
	// The segments are icons; the control's text is still its segment.
	CHECK(find_control(dump, kUiMainToolbarViews, &control));
	CHECK_STR_EQ(control.GetString("text", ""), "Week");
	CHECK(find_control(dump, kUiMainSidebarCalendars, &control));
	BMessage row;
	CHECK_STATUS(control.FindMessage("row", 0, &row), B_OK);
	CHECK_STR_EQ(row.GetString("text", ""), "Work");
	CHECK_STATUS(control.FindMessage("row", 1, &row), B_OK);
	CHECK_STR_EQ(row.GetString("text", ""), "Team");
	CHECK(row.GetBool("on", false));
	CHECK(find_control(dump, kUiMainStatus, &control));
	CHECK(BString(control.GetString("text", "")).FindFirst(
		"Synced 10 minutes ago") >= 0);

	// A view switched through the menu.
	CHECK_STATUS(send(app, hook_request("click", kUiWindowMain,
		kUiMainViewMonth)), B_OK);
	BString month("text-contains:");
	month << CalPeriodTitle(locale, CAL_PERIOD_MONTH, CalDate(2026, 11, 10));
	CHECK_STATUS(wait_for(app, kUiMainToolbarTitle, month.String()), B_OK);

	// "+" in the month view opens the event window for a new all-day event
	// on the cursor's day; Save creates it in the first calendar through
	// cal:io, closes the window, and that calendar becomes the default for
	// the next new event.
	int64 day = kShellNow - (kShellNow % kCalSecondsPerDay);
	CHECK_STATUS(send(app, hook_request("click", kUiWindowMain,
		kUiMainToolbarNew)), B_OK);
	BMessage waitEvent = hook_request("wait", kUiWindowEvent, kUiEventSave);
	waitEvent.AddString("until", "enabled");
	waitEvent.AddInt32("timeout_ms", 10000);
	CHECK_STATUS(send(app, waitEvent), B_OK);
	BMessage title = hook_request("set", kUiWindowEvent, kUiEventTitle);
	title.AddString("value", "Smoke event");
	CHECK_STATUS(send(app, title), B_OK);
	CHECK_STATUS(send(app, hook_request("click", kUiWindowEvent,
		kUiEventSave)), B_OK);
	std::string team = directory + "/calendar/Work/Team";
	std::string created;
	CHECK(wait_until([&]() {
		BDirectory calendar(team.c_str());
		BEntry entry;
		while (calendar.GetNextEntry(&entry) == B_OK) {
			BPath path;
			entry.GetPath(&path);
			if (strstr(path.Leaf(), ".ics") != NULL
					&& path.Leaf()[0] != '.') {
				created = path.Path();
				return true;
			}
		}
		return false;
	}, 10000000));
	BNode node(created.c_str());
	BString summary;
	CHECK_STATUS(node.ReadAttrString("CAL:summary", &summary), B_OK);
	CHECK_STR_EQ(summary.String(), "Smoke event");
	int64 start = 0;
	CHECK_EQ(node.ReadAttr("CAL:start", B_INT64_TYPE, 0, &start,
		sizeof(start)), (ssize_t)sizeof(start));
	CHECK_EQ(start, day);
	int64 end = 0;
	CHECK_EQ(node.ReadAttr("CAL:end", B_INT64_TYPE, 0, &end, sizeof(end)),
		(ssize_t)sizeof(end));
	CHECK_EQ(end, day + kCalSecondsPerDay);
	BString uid;
	CHECK_STATUS(node.ReadAttrString("CAL:uid", &uid), B_OK);
	CHECK(wait_until([&]() {
		BMessage windows;
		if (send(app, hook_request("windows"), &windows) != B_OK)
			return false;
		BMessage entry;
		for (int32 i = 0; windows.FindMessage("window", i, &entry) == B_OK;
				i++) {
			if (strcmp(entry.GetString("name", ""), kUiWindowEvent) == 0)
				return false;
		}
		return true;
	}));
	CHECK(wait_until([&]() {
		CalSettings saved;
		return saved.Load((directory + "/settings").c_str()) == B_OK
			&& saved.DefaultCalendar() == "Work/Team";
	}));

	// kCalMsgOpenEvent with the event's key (as a view sends it), once the
	// store has found the file, opens its window with its title.
	BMessage openEvent(kCalMsgOpenEvent);
	openEvent.AddString(kCalFieldUid, uid);
	BMessage waitTitleText = hook_request("wait", kUiWindowEvent,
		kUiEventTitle);
	waitTitleText.AddString("until", "text-contains:Smoke event");
	waitTitleText.AddInt32("timeout_ms", 2000);
	bool opened = wait_until([&]() {
		return app.SendMessage(&openEvent) == B_OK
			&& send(app, waitTitleText) == B_OK;
	}, 20000000);
	if (!opened) {
		BMessage state;
		send(app, hook_request("dump", kUiWindowMain), &state);
		BMessage status;
		find_control(state, kUiMainStatus, &status);
		fprintf(stderr, "status line: %s\n", status.GetString("text", ""));
		BMessage windows;
		send(app, hook_request("windows"), &windows);
		BMessage entry;
		for (int32 i = 0; windows.FindMessage("window", i, &entry) == B_OK;
				i++)
			fprintf(stderr, "window: %s\n", entry.GetString("name", ""));
		BMessage event;
		if (send(app, hook_request("dump", kUiWindowEvent), &event) == B_OK) {
			for (int32 i = 0; event.FindMessage("control", i, &entry)
					== B_OK; i++) {
				fprintf(stderr, "event control %s: %s\n",
					entry.GetString("name", ""), entry.GetString("text", ""));
			}
		}
	}
	CHECK(opened);
	CHECK_STATUS(send(app, hook_request("click", kUiWindowEvent,
		kUiEventCancel)), B_OK);

	// A drop of a drag (kCalMsgMoveEvent with commit) makes it a timed
	// event from 13:00 to 14:00 at UTC+1 through cal:io (CalGridMoveWriter, the store's file of
	// the key), as a checked edit. A cancelled drag writes nothing.
	entry_ref ref;
	CHECK_STATUS(get_ref_for_path(created.c_str(), &ref), B_OK);
	BMessage move(kCalMsgMoveEvent);
	move.AddString(kCalFieldUid, uid);
	move.AddRef("ref", &ref);
	move.AddInt64(kCalFieldStart, day + 12 * 3600);
	move.AddInt64(kCalFieldEnd, day + 13 * 3600);
	move.AddBool(kCalFieldAllDay, false);
	move.AddBool(kCalFieldCommit, true);
	BMessage cancelled(move);
	cancelled.ReplaceInt64(kCalFieldStart, day + 15 * 3600);
	cancelled.ReplaceInt64(kCalFieldEnd, day + 16 * 3600);
	cancelled.ReplaceBool(kCalFieldCommit, false);
	cancelled.AddBool(kCalFieldCancelled, true);
	CHECK_STATUS(app.SendMessage(&cancelled), B_OK);
	CHECK_STATUS(app.SendMessage(&move), B_OK);
	CHECK(wait_until([&]() {
		BNode moved(created.c_str());
		int64 value = 0;
		return moved.ReadAttr("CAL:start", B_INT64_TYPE, 0, &value,
				sizeof(value)) == (ssize_t)sizeof(value)
			&& value == day + 12 * 3600;
	}, 10000000));

	// The same drop on a subscription's mirrored file (CAL:readonly,
	// standalone-calendar.md 5.5) is refused, and the status line says
	// why: not the series text.
	int32 marker = 1;
	CHECK_EQ(BNode(created.c_str()).WriteAttr("CAL:readonly", B_INT32_TYPE,
		0, &marker, sizeof(marker)), (ssize_t)sizeof(marker));
	BMessage refused(move);
	refused.ReplaceInt64(kCalFieldStart, day + 14 * 3600);
	refused.ReplaceInt64(kCalFieldEnd, day + 15 * 3600);
	CHECK_STATUS(app.SendMessage(&refused), B_OK);
	CHECK_STATUS(wait_for(app, kUiMainStatus,
		"text-contains:This event is part of a read-only subscription"),
		B_OK);
	BNode stayed(created.c_str());
	int64 kept = 0;
	CHECK_EQ(stayed.ReadAttr("CAL:start", B_INT64_TYPE, 0, &kept,
		sizeof(kept)), (ssize_t)sizeof(kept));
	CHECK_EQ(kept, day + 12 * 3600);

	// The subscriptions (standalone-calendar.md 9): with none, "Refresh
	// subscriptions" is disabled; "Subscriptions…" opens the list window,
	// Add… its dialog, Cancel closes that. Nothing is saved, so no sync
	// program is started.
	CHECK_STATUS(send(app, hook_request("click", kUiWindowMain,
		kUiMainCalendarRefresh)), B_NOT_ALLOWED);
	CHECK_STATUS(send(app, hook_request("click", kUiWindowMain,
		kUiMainCalendarSubscriptions)), B_OK);
	BMessage waitList = hook_request("wait", kUiWindowSubscriptions,
		kUiSubscriptionsAdd);
	waitList.AddString("until", "enabled");
	waitList.AddInt32("timeout_ms", 10000);
	CHECK_STATUS(send(app, waitList), B_OK);
	CHECK_STATUS(send(app, hook_request("click", kUiWindowSubscriptions,
		kUiSubscriptionsAdd)), B_OK);
	BMessage waitDialog = hook_request("wait", kUiWindowSubscription,
		kUiSubscriptionSave);
	waitDialog.AddString("until", "enabled");
	waitDialog.AddInt32("timeout_ms", 10000);
	CHECK_STATUS(send(app, waitDialog), B_OK);
	CHECK_STATUS(send(app, hook_request("click", kUiWindowSubscription,
		kUiSubscriptionCancel)), B_OK);
	CHECK_STATUS(send(app, hook_request("click", kUiWindowSubscriptions,
		kUiSubscriptionsClose)), B_OK);
	CHECK(!path_exists_here(directory + "/settings/subscriptions.settings"));

	// "open" main is answered; the hook knows no other Calendar target.
	BMessage open = hook_request("open");
	open.AddString("target", "main");
	CHECK_STATUS(send(app, open), B_OK);
	BMessage event = hook_request("open");
	event.AddString("target", "event");
	CHECK_STATUS(send(app, event), B_BAD_VALUE);

	CHECK_STATUS(send(app, hook_request("quit")), B_OK);
	int exitCode = -1;
	CHECK(process.WaitForExit(5000000, &exitCode));
	CHECK_EQ(exitCode, 0);

	// The window's state went to the scratch settings directory.
	CalSettings settings;
	CHECK_STATUS(settings.Load((directory + "/settings").c_str()), B_OK);
	CHECK_EQ(settings.View(), (int32)CAL_VIEW_MONTH);
	CHECK(settings.HasFrame());
	std::string output = shell_read_file(errors);
	if (!output.empty())
		fprintf(stderr, "stderr of Calendar:\n%s\n",
			output.c_str());
	CHECK(output.empty());
}


TEST(CalendarAppHookIsInertWithoutTheOption)
{
	std::string directory = shell_scratch_dir("inert");
	CHECK(make_tree(directory));
	std::string errors = directory + "/stderr.txt";
	CalendarProcess process;
	CHECK(process.Start(arguments(directory, false), errors));
	CHECK(process.WaitForRegistration());
	BMessenger app = process.Messenger();

	// Nothing handles the command: the reply is the automatic one, at once.
	BMessage request = hook_request("windows");
	BMessage reply;
	bigtime_t start = system_time();
	CHECK_STATUS(app.SendMessage(&request, &reply, 2000000, 2000000), B_OK);
	CHECK(system_time() - start < 2000000);
	CHECK(reply.what != (uint32)B_REPLY);
	CHECK(!reply.HasMessage("window"));

	CHECK_STATUS(app.SendMessage(B_QUIT_REQUESTED), B_OK);
	int exitCode = -1;
	CHECK(process.WaitForExit(5000000, &exitCode));
	CHECK_EQ(exitCode, 0);
	CHECK(shell_read_file(errors).empty());
}


TEST(CalendarAppRefusesInvalidOptions)
{
	std::string directory = shell_scratch_dir("badoptions");
	std::string errors = directory + "/stderr.txt";
	CalendarProcess process;
	CHECK(process.Start({ "--zone", "Mars/Olympus", "--settings-dir",
		directory + "/settings" }, errors));
	int exitCode = -1;
	CHECK(process.WaitForExit(5000000, &exitCode));
	CHECK_EQ(exitCode, 2);
	// One log line, the error of the options.
	std::string output = shell_read_file(errors);
	CHECK(output.find("calendar.app") != std::string::npos);
	CHECK(output.find("invalid options") != std::string::npos);
	CHECK_EQ(output.find('\n'), output.size() - 1);
	// Nothing was written.
	BEntry settings((directory + "/settings").c_str());
	CHECK(!settings.Exists());
}
