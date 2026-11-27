/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "SubsSupport.h"

#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <Directory.h>
#include <ListView.h>
#include <Menu.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Node.h>
#include <TextControl.h>
#include <TextView.h>

#include <HaikuCalendar/SyncProtocol.h>

#include "UnitTest.h"


const char* const kSubsSyncSignature
	= "application/x-vnd.Druware-EmTest-calendar_subs";
const char* const kSubsAbsentSignature
	= "application/x-vnd.Druware-EmTest-calendar_subs-absent";

// The client addresses the sync program by signature; the runner is one.
EM_TEST_APP(kSubsSyncSignature);


// #pragma mark - SubsServer


SubsServer::SubsServer()
	:
	BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE),
	error(B_OK)
{
	if (be_app->Lock()) {
		be_app->AddCommonFilter(this);
		be_app->Unlock();
	}
}


SubsServer::~SubsServer()
{
	if (be_app->Lock()) {
		be_app->RemoveCommonFilter(this);
		be_app->Unlock();
	}
}


filter_result
SubsServer::Filter(BMessage* message, BHandler** /*target*/)
{
	if (message->what != kCalSyncMsgRefresh
		&& message->what != kCalSyncMsgReload)
		return B_DISPATCH_MESSAGE;
	{
		BAutolock _(fLock);
		fMessages.push_back(*message);
	}
	BMessage reply(B_REPLY);
	reply.AddInt32(kCalSyncFieldError, error);
	message->SendReply(&reply);
	return B_SKIP_MESSAGE;
}


std::vector<BMessage>
SubsServer::Messages()
{
	BAutolock _(fLock);
	return fMessages;
}


int32
SubsServer::Count(uint32 what)
{
	BAutolock _(fLock);
	int32 count = 0;
	for (size_t i = 0; i < fMessages.size(); i++)
		count += fMessages[i].what == what;
	return count;
}


// #pragma mark - SubsRecorder


SubsRecorder::SubsRecorder()
	:
	BLooper("subs main window")
{
}


void
SubsRecorder::MessageReceived(BMessage* message)
{
	BAutolock _(fLock);
	fMessages.push_back(*message);
}


int32
SubsRecorder::Count(uint32 what)
{
	BAutolock _(fLock);
	int32 count = 0;
	for (size_t i = 0; i < fMessages.size(); i++)
		count += fMessages[i].what == what;
	return count;
}


bool
SubsRecorder::Last(uint32 what, BMessage* message)
{
	BAutolock _(fLock);
	for (size_t i = fMessages.size(); i-- > 0;) {
		if (fMessages[i].what == what) {
			*message = fMessages[i];
			return true;
		}
	}
	return false;
}


// #pragma mark - SubsPlainFontSize


SubsPlainFontSize::SubsPlainFontSize(float size)
	:
	fSaved(be_plain_font)
{
	BFont font(be_plain_font);
	font.SetSize(size);
	*const_cast<BFont*>(be_plain_font) = font;
}


SubsPlainFontSize::~SubsPlainFontSize()
{
	*const_cast<BFont*>(be_plain_font) = fSaved;
}


// #pragma mark - SubsRig


SubsRig::SubsRig()
	:
	clock(kHolidaysLastSync + 300),
	settingsLock("subs settings"),
	sourceLooper(NULL),
	sources(NULL),
	sync(NULL),
	io(NULL),
	handler(NULL),
	main(NULL),
	server(NULL)
{
}


SubsRig::~SubsRig()
{
	for (size_t i = 0; i < fWindows.size(); i++) {
		BLooper* looper = NULL;
		if (fWindows[i].Target(&looper) != NULL && looper->Lock())
			looper->Quit();
	}
	if (io != NULL && io->Lock()) {
		io->RemoveHandler(handler);
		io->Quit();
	}
	delete handler;
	delete sync;
	if (sourceLooper != NULL) {
		sources->StopMonitoring();
		if (sourceLooper->Lock()) {
			sourceLooper->RemoveHandler(sources);
			sourceLooper->Quit();
		}
		delete sources;
	}
	if (main != NULL && main->Lock())
		main->Quit();
	delete server;
}


bool
SubsRig::Make(const char* name, bool present)
{
	dir = reset_scratch(name);
	if (dir.empty())
		return false;
	root = dir + "/calendar";
	settingsDir = dir + "/settings";
	if (create_directory(root.c_str(), 0700) != B_OK
			|| create_directory(settingsDir.c_str(), 0700) != B_OK)
		return false;

	main = new SubsRecorder();
	main->Run();

	sourceLooper = new BLooper("subs sources");
	sources = new CalSourceModel(root.c_str());
	sourceLooper->AddHandler(sources);
	sourceLooper->Run();
	if (sources->StartMonitoring(BMessenger(main)) != B_OK)
		return false;

	if (present)
		server = new SubsServer();
	sync = new CalSyncClient(present ? kSubsSyncSignature
		: kSubsAbsentSignature, &launcher);
	io = new BLooper("cal:io");
	handler = new CalSubscriptionIo(settingsDir.c_str(), *sync, settings,
		&settingsLock);
	handler->SetWindow(BMessenger(main));
	io->AddHandler(handler);
	io->Run();
	return true;
}


SubscriptionsContext
SubsRig::Context()
{
	SubscriptionsContext context;
	context.sources = sources;
	context.clock = &clock;
	context.io = BMessenger(handler, io);
	context.status = BMessenger(main);
	return context;
}


SubscriptionsWindow*
SubsRig::OpenList()
{
	SubscriptionsWindow* window = new SubscriptionsWindow(Context(),
		BRect(100, 100, 600, 400));
	window->Run();
	fWindows.push_back(BMessenger(window));
	bool loaded = wait_until([&]() {
		bool done = false;
		with_lock(window, [&]() { done = window->IsLoaded(); });
		return done;
	});
	if (!loaded)
		printf("    the list window did not load\n");
	return window;
}


SubscriptionEditWindow*
SubsRig::OpenEditor(const char* id, const BMessenger& owner)
{
	SubscriptionEditWindow* window = new SubscriptionEditWindow(Context(),
		BRect(120, 120, 400, 300), id, owner);
	window->Run();
	fWindows.push_back(BMessenger(window));
	if (!wait_until([&]() {
			return subs_state(window) != kSubscriptionEditLoading; }))
		printf("    the editor did not load\n");
	return window;
}


status_t
SubsRig::LoadList(CalSubscriptions* list)
{
	return list->Load(settingsDir.c_str());
}


BString
SubsRig::AddSubscription(const char* name, const char* url, int32 interval)
{
	CalSubscriptions list;
	list.Load(settingsDir.c_str());
	CalSubscription subscription;
	subscription.name = name;
	subscription.type = "ical";
	subscription.settings.AddString("url", url);
	subscription.interval = interval;
	if (list.Add(&subscription) != B_OK
			|| list.Save(settingsDir.c_str()) != B_OK)
		return BString();
	return subscription.id;
}


// #pragma mark - Views


BView*
subs_view(BWindow* window, const char* name)
{
	return window->FindView(name);
}


BString
subs_text(BWindow* window, const char* name)
{
	BString text;
	with_lock(window, [&]() {
		BView* view = window->FindView(name);
		if (BTextControl* control = dynamic_cast<BTextControl*>(view))
			text = control->Text();
		else if (BTextView* textView = dynamic_cast<BTextView*>(view))
			text = textView->Text();
		else if (BControl* other = dynamic_cast<BControl*>(view))
			text = other->Label();
	});
	return text;
}


void
subs_set_text(BWindow* window, const char* name, const char* text)
{
	with_lock(window, [&]() {
		BTextControl* control = dynamic_cast<BTextControl*>(
			window->FindView(name));
		if (control != NULL)
			control->SetText(text);
	});
}


bool
subs_enabled(BWindow* window, const char* name)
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
subs_visible(BWindow* window, const char* name)
{
	bool visible = false;
	with_lock(window, [&]() {
		BView* view = window->FindView(name);
		visible = view != NULL && !view->IsHidden(view);
	});
	return visible;
}


bool
subs_click(BWindow* window, const char* name)
{
	bool found = false;
	with_lock(window, [&]() {
		BButton* button = dynamic_cast<BButton*>(window->FindView(name));
		if (button != NULL && button->IsEnabled()) {
			found = true;
			button->Invoke();
		}
	});
	return found;
}


bool
subs_choose(BWindow* window, const char* name, const char* field,
	int32 value)
{
	bool found = false;
	with_lock(window, [&]() {
		BMenuField* menuField = dynamic_cast<BMenuField*>(
			window->FindView(name));
		if (menuField == NULL)
			return;
		BMenu* menu = menuField->Menu();
		for (int32 i = 0; BMenuItem* item = menu->ItemAt(i); i++) {
			if (item->Message() != NULL
				&& item->Message()->GetInt32(field, -100) == value) {
				item->SetMarked(true);
				found = true;
				return;
			}
		}
	});
	return found;
}


BString
subs_marked(BWindow* window, const char* name)
{
	BString label;
	with_lock(window, [&]() {
		BMenuField* field = dynamic_cast<BMenuField*>(window->FindView(name));
		BMenuItem* marked = field != NULL ? field->Menu()->FindMarked()
			: NULL;
		if (marked != NULL)
			label = marked->Label();
	});
	return label;
}


bool
subs_sync(BWindow* window)
{
	BMessage request('syNc');
	BMessage reply;
	return BMessenger(window).SendMessage(&request, &reply, 5000000,
		5000000) == B_OK;
}


bool
subs_wait_closed(BWindow* window, bigtime_t timeout)
{
	BMessenger messenger(window);
	return wait_until([&]() { return !messenger.IsValid(); }, timeout);
}


SubscriptionEditState
subs_state(SubscriptionEditWindow* window)
{
	SubscriptionEditState state = kSubscriptionEditFailed;
	with_lock(window, [&]() { state = window->State(); });
	return state;
}


std::vector<BString>
subs_rows(SubscriptionsWindow* window)
{
	std::vector<BString> rows;
	with_lock(window, [&]() {
		for (int32 i = 0; i < window->CountRows(); i++)
			rows.push_back(window->RowText(i));
	});
	return rows;
}


namespace {


void
bad_frames(BView* view, std::vector<std::string>* bad)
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
		bad_frames(child, bad);
	}
}


void
view_names(BView* view, std::vector<std::string>* names)
{
	if (view->Name() != NULL)
		names->push_back(view->Name());
	for (int32 i = 0; i < view->CountChildren(); i++)
		view_names(view->ChildAt(i), names);
}


}	// namespace


void
subs_layout(BWindow* window, std::vector<std::string>* bad,
	std::vector<std::string>* names)
{
	with_lock(window, [&]() {
		window->ResizeToPreferred();
		window->Layout(true);
		BRect bounds = window->Bounds();
		for (int32 i = 0; i < window->CountChildren(); i++) {
			BView* child = window->ChildAt(i);
			view_names(child, names);
			if (child->IsHidden(child))
				continue;
			BRect frame = child->Frame();
			if (!frame.IsValid() || frame.Width() < 1 || frame.Height() < 1
					|| !bounds.Contains(frame))
				bad->push_back(child->Name() != NULL ? child->Name() : "?");
			bad_frames(child, bad);
		}
	});
}


bool
subs_set_int32(const std::string& path, const char* name, const int32* value)
{
	BNode node(path.c_str());
	if (node.InitCheck() != B_OK)
		return false;
	if (value == NULL)
		return node.RemoveAttr(name) == B_OK;
	return node.WriteAttr(name, B_INT32_TYPE, 0, value, sizeof(*value))
		== (ssize_t)sizeof(*value);
}


bool
subs_set_string(const std::string& path, const char* name, const char* value)
{
	BNode node(path.c_str());
	if (node.InitCheck() != B_OK)
		return false;
	if (value == NULL)
		return node.RemoveAttr(name) == B_OK;
	BString text(value);
	return node.WriteAttrString(name, &text) == B_OK;
}
