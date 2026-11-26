/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The runner of the calendar_open area and the helpers of OpenSupport.h.
// The Calendar's model sources and ui/EventWindow.cpp are linked as fixture
// objects (fixtures/fixtures.mk).


#include "../calendar_edit/EditSupport.cpp"
#include "../../support/ScratchUtil.cpp"

#include "OpenSupport.h"

#include <Button.h>
#include <Directory.h>
#include <ListItem.h>
#include <ListView.h>
#include <Menu.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <TextControl.h>
#include <TextView.h>

#include <HaikuCalendar/PimFiles.h>
#include "../../../src/calendar/model/CalDaemon.h"

#include "UnitTest.h"


EM_TEST_APP("application/x-vnd.Druware-EmTest-calendar_open");


std::string
opn_calendar(const std::string& body)
{
	std::string text = "BEGIN:VCALENDAR\nVERSION:2.0\n"
		"PRODID:-//Druware//calendar_open test//EN\nMETHOD:REQUEST\n" + body
		+ "END:VCALENDAR\n";
	return to_crlf(text);
}


std::string
opn_event(const char* uid, const char* summary, const char* start,
	const char* end, const char* extra)
{
	std::string text = std::string("BEGIN:VEVENT\nUID:") + uid
		+ "\nDTSTAMP:20261101T080000Z\n";
	if (start[0] != '\0')
		text += std::string("DTSTART") + start + "\n";
	if (end[0] != '\0')
		text += std::string("DTEND") + end + "\n";
	text += std::string("SUMMARY:") + summary + "\n" + extra
		+ "END:VEVENT\n";
	return text;
}


std::vector<std::string>
opn_ics_files(const std::string& dir)
{
	std::vector<std::string> files;
	std::vector<std::string> names = ed_entries(dir);
	for (size_t i = 0; i < names.size(); i++) {
		const std::string& name = names[i];
		if (name.size() > 4 && name.compare(name.size() - 4, 4, ".ics") == 0)
			files.push_back(dir + "/" + name);
	}
	return files;
}


// #pragma mark - OpnRecorder


OpnRecorder::OpnRecorder()
	:
	BLooper("open recorder")
{
}


void
OpnRecorder::MessageReceived(BMessage* message)
{
	BAutolock lock(fLock);
	fMessages.push_back(*message);
}


std::vector<BMessage>
OpnRecorder::Messages()
{
	BAutolock lock(fLock);
	return fMessages;
}


int32
OpnRecorder::Count(uint32 what)
{
	BAutolock lock(fLock);
	int32 count = 0;
	for (size_t i = 0; i < fMessages.size(); i++)
		count += fMessages[i].what == what;
	return count;
}


// #pragma mark - OpnNudgeSink


OpnNudgeSink::OpnNudgeSink()
	:
	fCount(0)
{
}


status_t
OpnNudgeSink::Send(BMessage* message)
{
	std::lock_guard<std::mutex> _(fLock);
	if (message->what == kCalDaemonMsgCheckNow)
		fCount++;
	return B_OK;
}


int32
OpnNudgeSink::Count()
{
	std::lock_guard<std::mutex> _(fLock);
	return fCount;
}


// #pragma mark - OpnRig


OpnRig::OpnRig()
	:
	zone(3600),
	locale(FakeCalLocale::GbLike()),
	clock(kOpnNow),
	sources(NULL),
	writer(zone, clock),
	nudge(clock, sink, 1),
	undo(writer),
	io(NULL),
	handler(NULL),
	app(NULL)
{
}


OpnRig::~OpnRig()
{
	// The looper first: it uses the writer, the nudge and the undo stack.
	if (io != NULL && io->Lock())
		io->Quit();
	delete handler;
	if (app != NULL && app->Lock())
		app->Quit();
	delete sources;
	if (!name.empty())
		remove_scratch(name.c_str());
}


bool
OpnRig::SetUp(const char* testName)
{
	name = std::string("calendar_open-") + testName;
	std::string scratch = reset_scratch(name.c_str());
	if (scratch.empty())
		return false;
	root = scratch + "/calendar";
	std::string account = root + "/" + kOpnAccountDir;
	synced = account + "/" + kOpnSyncedName;
	local = account + "/" + kOpnLocalName;
	downloads = scratch + "/downloads";
	std::string trash = scratch + "/Trash";
	if (!ed_make_dir(root) || !ed_make_dir(account) || !ed_make_dir(synced)
		|| !ed_make_dir(local) || !ed_make_dir(downloads)
		|| !ed_make_dir(trash))
		return false;
	if (CalPimStore::SetCollectionAttributes(synced.c_str(), kEdCollection,
			kOpnNow) != B_OK)
		return false;
	sources = new CalSourceModel(root.c_str());
	if (sources->Rescan() != B_OK)
		return false;
	writer.SetTrashDirectory(trash.c_str());
	defaultCalendar = BString(kOpnAccountDir) << "/" << kOpnLocalName;

	io = new BLooper("cal:io");
	handler = new CalEventIo(writer, zone, &nudge, &undo, &clock);
	io->AddHandler(handler);
	io->Run();
	app = new OpnRecorder();
	app->Run();
	return true;
}


EventWindowContext
OpnRig::Context()
{
	EventWindowContext context;
	context.zone = &zone;
	context.locale = &locale;
	context.sources = sources;
	context.io = BMessenger(handler, io);
	context.application = BMessenger(app);
	context.defaultCalendar = defaultCalendar;
	return context;
}


ImportWindow*
OpnRig::Open(const std::string& path)
{
	ImportWindow* window = new ImportWindow(Context(),
		BRect(100, 100, 560, 420), ed_ref(path));
	window->Run();
	return window;
}


int32
OpnRig::CountUndo()
{
	int32 count = -1;
	with_lock(io, [&]() { count = undo.CountUndo(); });
	return count;
}


// #pragma mark - Window helpers


ImportWindowState
opn_state(ImportWindow* window)
{
	ImportWindowState state = kImportWindowLoading;
	with_lock(window, [&]() { state = window->State(); });
	return state;
}


bool
opn_wait_settled(ImportWindow* window)
{
	return wait_until([&]() {
		ImportWindowState state = opn_state(window);
		return state == kImportWindowReady || state == kImportWindowFailed;
	});
}


bool
opn_wait_closed(ImportWindow* window, bigtime_t timeout)
{
	BMessenger messenger(window);
	return wait_until([&]() { return !messenger.IsValid(); }, timeout);
}


void
opn_close(ImportWindow* window)
{
	BMessenger messenger(window);
	if (!messenger.IsValid())
		return;
	if (messenger.LockTargetWithTimeout(5000000) != B_OK)
		return;
	window->Quit();
	wait_until([&]() { return !messenger.IsValid(); });
}


BString
opn_text(BWindow* window, const char* name)
{
	BString text("(missing)");
	with_lock(window, [&]() {
		BView* view = window->FindView(name);
		if (BTextControl* control = dynamic_cast<BTextControl*>(view))
			text = control->Text();
		else if (BTextView* textView = dynamic_cast<BTextView*>(view))
			text = textView->Text();
	});
	return text;
}


bool
opn_enabled(BWindow* window, const char* name)
{
	bool enabled = false;
	with_lock(window, [&]() {
		BView* view = window->FindView(name);
		if (BControl* control = dynamic_cast<BControl*>(view))
			enabled = control->IsEnabled();
		else if (BMenuField* field = dynamic_cast<BMenuField*>(view))
			enabled = field->IsEnabled();
	});
	return enabled;
}


bool
opn_visible(BWindow* window, const char* name)
{
	bool visible = false;
	with_lock(window, [&]() {
		BView* view = window->FindView(name);
		visible = view != NULL && !view->IsHidden(view);
	});
	return visible;
}


std::vector<std::string>
opn_rows(BWindow* window)
{
	std::vector<std::string> rows;
	with_lock(window, [&]() {
		BListView* list = dynamic_cast<BListView*>(
			window->FindView(kUiImportEvents));
		for (int32 i = 0; list != NULL && i < list->CountItems(); i++) {
			BStringItem* item = dynamic_cast<BStringItem*>(list->ItemAt(i));
			rows.push_back(item != NULL && item->Text() != NULL
				? item->Text() : "(not a string item)");
		}
	});
	return rows;
}


BString
opn_marked(BWindow* window, const char* name)
{
	BString label("(none)");
	with_lock(window, [&]() {
		BMenuField* field = dynamic_cast<BMenuField*>(
			window->FindView(name));
		BMenuItem* marked = field != NULL && field->Menu() != NULL
			? field->Menu()->FindMarked() : NULL;
		if (marked != NULL)
			label = marked->Label();
	});
	return label;
}


bool
opn_choose_calendar(BWindow* window, const char* key)
{
	bool found = false;
	with_lock(window, [&]() {
		BMenuField* field = dynamic_cast<BMenuField*>(
			window->FindView(kUiImportCalendar));
		BMenu* menu = field != NULL ? field->Menu() : NULL;
		for (int32 i = 0; menu != NULL && i < menu->CountItems(); i++) {
			BMenuItem* item = menu->ItemAt(i);
			BMessage* message = item->Message();
			if (message != NULL
				&& strcmp(message->GetString("key", ""), key) == 0) {
				item->SetMarked(true);
				// As the menu does after a choice (Invoke is protected).
				window->PostMessage(message);
				found = true;
				break;
			}
		}
	});
	return found;
}


bool
opn_click(BWindow* window, const char* name)
{
	bool found = false;
	with_lock(window, [&]() {
		BButton* button = dynamic_cast<BButton*>(window->FindView(name));
		if (button != NULL) {
			found = true;
			button->Invoke();
		}
	});
	return found;
}
