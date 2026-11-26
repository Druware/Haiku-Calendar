/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The runner of the calendar_editor area: the event window runs in this
// process under a test application (spike S4: Run() without Show()). The
// Calendar's model sources and ui/EventWindow.cpp are linked as fixture
// objects (fixtures/fixtures.mk); the calendar_edit area's helpers (events
// written the way the daemon's pull writes them, the scan of a directory)
// and the mailstore scratch helpers are compiled in here.


#include "../calendar_edit/EditSupport.cpp"
#include "../../support/ScratchUtil.cpp"

#include "EditorSupport.h"

#include <Entry.h>
#include <Node.h>
#include <StringView.h>

#include <HaikuCalendar/PimFiles.h>
#include "../../../src/calendar/model/CalDaemon.h"

#include "UnitTest.h"


EM_TEST_APP("application/x-vnd.Druware-EmTest-calendar_editor");


void
edt_bad_frames(BView* view, std::vector<std::string>* bad)
{
	for (int32 i = 0; i < view->CountChildren(); i++) {
		BView* child = view->ChildAt(i);
		if (child->IsHidden(child))
			continue;
		BRect frame = child->Frame();
		if (!frame.IsValid() || frame.Width() < 1 || frame.Height() < 1
				|| !view->Bounds().Contains(frame)) {
			char text[160];
			snprintf(text, sizeof(text), "%s (%.0f,%.0f)-(%.0f,%.0f) in "
				"%.0fx%.0f", child->Name() != NULL ? child->Name()
				: "(unnamed)", frame.left, frame.top, frame.right,
				frame.bottom, view->Bounds().Width(),
				view->Bounds().Height());
			bad->push_back(text);
		}
		edt_bad_frames(child, bad);
	}
}


void
edt_view_names(BView* view, std::vector<std::string>* names)
{
	for (int32 i = 0; i < view->CountChildren(); i++) {
		BView* child = view->ChildAt(i);
		if (child->Name() != NULL)
			names->push_back(child->Name());
		edt_view_names(child, names);
	}
}


// #pragma mark - EdtPlainFontSize


EdtPlainFontSize::EdtPlainFontSize(float size)
	:
	fSaved(be_plain_font)
{
	BFont font(be_plain_font);
	font.SetSize(size);
	*const_cast<BFont*>(be_plain_font) = font;
}


EdtPlainFontSize::~EdtPlainFontSize()
{
	*const_cast<BFont*>(be_plain_font) = fSaved;
}


// #pragma mark - EdtRecorder


EdtRecorder::EdtRecorder()
	:
	BLooper("editor recorder")
{
}


void
EdtRecorder::MessageReceived(BMessage* message)
{
	BAutolock lock(fLock);
	fMessages.push_back(*message);
}


std::vector<BMessage>
EdtRecorder::Messages()
{
	BAutolock lock(fLock);
	return fMessages;
}


int32
EdtRecorder::Count(uint32 what)
{
	BAutolock lock(fLock);
	int32 count = 0;
	for (size_t i = 0; i < fMessages.size(); i++)
		count += fMessages[i].what == what;
	return count;
}


// #pragma mark - EdtNudgeSink


EdtNudgeSink::EdtNudgeSink()
	:
	fCount(0)
{
}


status_t
EdtNudgeSink::Send(BMessage* message)
{
	std::lock_guard<std::mutex> _(fLock);
	if (message->what == kCalDaemonMsgCheckNow)
		fCount++;
	return B_OK;
}


int32
EdtNudgeSink::Count()
{
	std::lock_guard<std::mutex> _(fLock);
	return fCount;
}


// #pragma mark - EdtQuerySource


status_t
EdtQuerySource::Fetch(int64 from, int64 to, std::vector<CalQueryHit>* hits)
{
	(void)from;
	(void)to;
	std::lock_guard<std::mutex> _(fLock);
	*hits = fHits;
	return B_OK;
}


status_t
EdtQuerySource::StartLive(int64 from, int64 to, const BMessenger& target,
	std::vector<CalQueryHit>* hits)
{
	{
		std::lock_guard<std::mutex> _(fLock);
		fTarget = target;
	}
	return Fetch(from, to, hits);
}


void
EdtQuerySource::StopLive()
{
}


void
EdtQuerySource::SetHits(const std::vector<std::string>& paths)
{
	std::vector<CalQueryHit> hits;
	for (size_t i = 0; i < paths.size(); i++) {
		CalQueryHit hit;
		BNode node(paths[i].c_str());
		if (get_ref_for_path(paths[i].c_str(), &hit.ref) != B_OK
			|| node.GetNodeRef(&hit.node) != B_OK)
			continue;
		hits.push_back(hit);
	}
	std::lock_guard<std::mutex> _(fLock);
	fHits = hits;
}


BMessenger
EdtQuerySource::Target()
{
	std::lock_guard<std::mutex> _(fLock);
	return fTarget;
}


// #pragma mark - EdtRig


EdtRig::EdtRig()
	:
	zone(3600),
	locale(FakeCalLocale::GbLike()),
	clock(kEdNoon),
	sources(NULL),
	writer(zone, clock),
	nudge(clock, sink, 1),
	undo(writer),
	io(NULL),
	handler(NULL),
	app(NULL),
	fAnswer(0),
	fHasContext(false)
{
}


EdtRig::~EdtRig()
{
	// The looper first: it uses the writer, the nudge and the undo stack.
	// A looper does not delete its handlers.
	if (io != NULL && io->Lock())
		io->Quit();
	delete handler;
	if (app != NULL && app->Lock())
		app->Quit();
	delete sources;
	CalPimStore::SetWriteFaultForTesting(CalPimStore::FAULT_NONE);
	if (!name.empty())
		remove_scratch(name.c_str());
}


bool
EdtRig::SetUp(const char* testName)
{
	name = testName;
	root = reset_scratch(testName);
	if (root.empty())
		return false;
	std::string account = root + "/" + kEdtAccountDir;
	synced = account + "/" + kEdtSyncedName;
	local = account + "/" + kEdtLocalName;
	trips = account + "/" + kEdtTripsName;
	trash = root + "/Trash";
	if (!ed_make_dir(account) || !ed_make_dir(synced) || !ed_make_dir(local)
		|| !ed_make_dir(trips) || !ed_make_dir(trash))
		return false;
	if (CalPimStore::SetCollectionAttributes(synced.c_str(), kEdCollection,
			kEdNoon) != B_OK)
		return false;
	sources = new CalSourceModel(root.c_str());
	if (sources->Rescan() != B_OK)
		return false;
	writer.SetTrashDirectory(trash.c_str());

	io = new BLooper("cal:io");
	handler = new CalEventIo(writer, zone, &nudge, &undo);
	io->AddHandler(handler);
	io->Run();
	app = new EdtRecorder();
	app->Run();
	return true;
}


EventWindowContext
EdtRig::Context()
{
	if (fHasContext)
		return fContext;
	EventWindowContext context;
	context.zone = &zone;
	context.locale = &locale;
	context.sources = sources;
	context.io = BMessenger(handler, io);
	context.application = BMessenger(app);
	context.defaultCalendar = BString(kEdtAccountDir) << "/"
		<< kEdtSyncedName;
	context.confirmDeletes = true;
	return context;
}


void
EdtRig::UseContext(const EventWindowContext& context)
{
	fContext = context;
	fHasContext = true;
}


EventWindow*
EdtRig::_Prepare(EventWindow* window)
{
	window->SetAlertFunction([this](EventAlertKind kind,
			const BString& text) {
		BAutolock locker(fLock);
		fAsked.push_back(kind);
		fTexts.push_back(text);
		return fAnswer;
	});
	window->Run();
	return window;
}


EventWindow*
EdtRig::Open(const std::string& path)
{
	return _Prepare(new EventWindow(Context(), BRect(100, 100, 520, 460),
		ed_ref(path)));
}


EventWindow*
EdtRig::OpenNew(int64 start, int64 end, bool allDay)
{
	return _Prepare(new EventWindow(Context(), BRect(100, 100, 520, 460),
		start, end, allDay));
}


std::vector<EventAlertKind>
EdtRig::Asked()
{
	BAutolock locker(fLock);
	return fAsked;
}


std::vector<BString>
EdtRig::AskedTexts()
{
	BAutolock locker(fLock);
	return fTexts;
}


void
EdtRig::Answer(int32 value)
{
	BAutolock locker(fLock);
	fAnswer = value;
}


int32
EdtRig::CountUndo()
{
	int32 count = -1;
	with_lock(io, [&]() { count = undo.CountUndo(); });
	return count;
}


int32
EdtRig::CountNudges()
{
	return sink.Count();
}


void
EdtRig::AdvanceClock(int64 seconds)
{
	clock.Advance(seconds);
}


// #pragma mark - Window helpers


EventWindowState
edt_state(EventWindow* window)
{
	EventWindowState state = kEventWindowFailed;
	with_lock(window, [&]() { state = window->State(); });
	return state;
}


bool
edt_wait_ready(EventWindow* window)
{
	return wait_until([&]() {
		return edt_state(window) == kEventWindowReady;
	});
}


bool
edt_wait_closed(EventWindow* window, bigtime_t timeout)
{
	BMessenger messenger(window);
	return wait_until([&]() { return !messenger.IsValid(); }, timeout);
}


bool
edt_sync(EventWindow* window)
{
	// The window does not handle this code: the message is dropped and
	// the automatic B_NO_REPLY answers.
	BMessage request('EdSy');
	BMessage reply;
	return BMessenger(window).SendMessage(&request, &reply, 5000000,
		5000000) == B_OK;
}


void
edt_close(EventWindow* window)
{
	BMessenger messenger(window);
	if (!messenger.IsValid())
		return;
	if (messenger.LockTargetWithTimeout(5000000) != B_OK)
		return;
	window->Quit();
	wait_until([&]() { return !messenger.IsValid(); });
}


BView*
edt_view(EventWindow* window, const char* name)
{
	return window->FindView(name);
}


BString
edt_text(EventWindow* window, const char* name)
{
	BString text("(missing)");
	with_lock(window, [&]() {
		BView* view = window->FindView(name);
		if (BTextControl* control = dynamic_cast<BTextControl*>(view))
			text = control->Text();
		else if (BTextView* textView = dynamic_cast<BTextView*>(view))
			text = textView->Text();
		else if (BStringView* stringView = dynamic_cast<BStringView*>(view))
			text = stringView->Text();
	});
	return text;
}


void
edt_set_text(EventWindow* window, const char* name, const char* text)
{
	with_lock(window, [&]() {
		BView* view = window->FindView(name);
		if (BTextControl* control = dynamic_cast<BTextControl*>(view))
			control->SetText(text);
		else if (BTextView* textView = dynamic_cast<BTextView*>(view))
			textView->SetText(text);
	});
}


bool
edt_enabled(EventWindow* window, const char* name)
{
	bool enabled = false;
	with_lock(window, [&]() {
		BView* view = window->FindView(name);
		if (BControl* control = dynamic_cast<BControl*>(view))
			enabled = control->IsEnabled();
		else if (BMenuField* field = dynamic_cast<BMenuField*>(view))
			enabled = field->IsEnabled();
		else if (BTextView* textView = dynamic_cast<BTextView*>(view))
			enabled = textView->IsEditable();
	});
	return enabled;
}


bool
edt_visible(EventWindow* window, const char* name)
{
	bool visible = false;
	with_lock(window, [&]() {
		BView* view = window->FindView(name);
		visible = view != NULL && !view->IsHidden(view);
	});
	return visible;
}


bool
edt_click(EventWindow* window, const char* name)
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


namespace {


bool
choose(EventWindow* window, const char* fieldName, const char* key,
	int32 minutes)
{
	bool found = false;
	with_lock(window, [&]() {
		BMenuField* field = dynamic_cast<BMenuField*>(
			window->FindView(fieldName));
		BMenu* menu = field != NULL ? field->Menu() : NULL;
		for (int32 i = 0; menu != NULL && i < menu->CountItems(); i++) {
			BMenuItem* item = menu->ItemAt(i);
			BMessage* message = item->Message();
			if (message == NULL)
				continue;
			bool match = key != NULL
				? strcmp(message->GetString("key", ""), key) == 0
				: message->GetInt32("minutes", -1000) == minutes;
			if (match) {
				item->SetMarked(true);
				found = true;
				break;
			}
		}
	});
	return found;
}


}	// namespace


bool
edt_choose_alert(EventWindow* window, int32 minutes)
{
	return choose(window, kUiEventAlert, NULL, minutes);
}


bool
edt_choose_calendar(EventWindow* window, const char* key)
{
	return choose(window, kUiEventCalendar, key, 0);
}


BString
edt_marked(EventWindow* window, const char* name)
{
	BString label("(none)");
	with_lock(window, [&]() {
		BMenuField* field = dynamic_cast<BMenuField*>(window->FindView(name));
		BMenuItem* item = field != NULL && field->Menu() != NULL
			? field->Menu()->FindMarked() : NULL;
		if (item != NULL)
			label = item->Label();
	});
	return label;
}
