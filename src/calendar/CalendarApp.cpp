/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalendarApp.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <Alert.h>
#include <Autolock.h>
#include <Invoker.h>
#include <Catalog.h>
#include <Font.h>
#include <Looper.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <StringFormat.h>
#include <Window.h>

#include <HaikuCalendar/BuildConfig.h>
#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/Paths.h>
#include <HaikuCalendar/PimFiles.h>
#include <HaikuCalendar/Subscriptions.h>

#include "MainWindow.h"
#include "UiNames.h"
#include "model/CalClock.h"
#include "model/CalEvent.h"
#include "model/CalEventDraft.h"
#include "model/CalEventReader.h"
#include "model/CalEventStore.h"
#include "model/CalEventWriter.h"
#include "model/CalLocale.h"
#include "model/CalQuery.h"
#include "model/CalRoot.h"
#include "model/CalSources.h"
#include "model/CalSubscriptionIo.h"
#include "model/CalSyncClient.h"
#include "model/CalTime.h"
#include "model/CalUndo.h"
#include "ui/EventWindow.h"
#include "ui/SearchResultsView.h"
#include "ui/SubscriptionsWindow.h"
#include "ui/TimeGridView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CalendarApp"


namespace {


// The hint for a write refused with B_NOT_ALLOWED: the file at ref (or its
// directory) is a subscription's mirror (standalone-calendar.md 5.5), else
// it is a series.
BString
refused_note(const entry_ref& ref)
{
	return CalPimStore::CheckWritable(ref) == B_NOT_ALLOWED
		? B_TRANSLATE("This event is part of a read-only subscription")
		: B_TRANSLATE("Repeating events cannot be changed yet");
}


enum {
	kMsgActivate		= 'CaAw',
	kMsgDeleteAnswer	= 'CaDa',	// int32 "token", int32 "which"
	kMsgFilesAnswer		= 'CaFa',	// int32 "which"
	kMsgRemoveAnswer	= 'CaRa'	// string "id", int32 "which"
};


// The buttons of the calendar files question.
enum {
	kFilesCancel = 0,
	kFilesUse
};


// The menu item of menu (or of a submenu) whose message names it.
BMenuItem*
find_named_item(BMenu* menu, const char* name)
{
	for (int32 i = 0; BMenuItem* item = menu->ItemAt(i); i++) {
		BMessage* message = item->Message();
		const char* itemName = NULL;
		if (message != NULL
			&& message->FindString(kUiNameField, &itemName) == B_OK
			&& strcmp(itemName, name) == 0)
			return item;
		if (item->Submenu() != NULL) {
			BMenuItem* found = find_named_item(item->Submenu(), name);
			if (found != NULL)
				return found;
		}
	}
	return NULL;
}


// The buttons of the delete question, as EventWindow's (kEventAlertDelete).
enum {
	kDeleteCancel = 0,
	kDeleteNeverAsk,
	kDeleteMove
};


// The committed drags of every view, on cal:io (section 4.6): the file of
// the event's key as the store has it now, CalGridMoveWriter::Commit (a
// checked edit recorded on the undo stack). Refusals and failures go to
// the main window's status line.
class MoveHandler : public BHandler {
public:
	MoveHandler(CalGridMoveWriter& writer, CalEventStore& store)
		:
		BHandler("cal:io moves"),
		fWriter(writer),
		fStore(store)
	{
	}

	// Before the first move arrives.
	void SetWindow(const BMessenger& window)
	{
		fWindow = window;
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kCalMsgMoveEvent:
				_Commit(message);
				break;
			default:
				BHandler::MessageReceived(message);
				break;
		}
	}

private:
	void _Commit(BMessage* message)
	{
		CalKey key;
		CalMoveTimes times;
		bool commit = false;
		if (CalReadMoveRequest(*message, &key, &times, &commit) != B_OK) {
			_Hint(B_TRANSLATE("The event could not be moved"));
			return;
		}
		if (!commit || message->GetBool(kCalFieldCancelled, false))
			return;
		CalEvent event;
		if (!fStore.FindEvent(key, &event)) {
			_Hint(B_TRANSLATE("The event is not shown any more"));
			return;
		}
		BString error;
		status_t status = fWriter.Commit(event.ref, times, NULL, &error);
		if (status == B_NOT_ALLOWED)
			_Hint(refused_note(event.ref));
		else if (status == B_MISMATCHED_VALUES) {
			_Hint(B_TRANSLATE("The event was changed outside this window "
				"meanwhile; it was not moved"));
		} else if (status != B_OK) {
			BString text(B_TRANSLATE("The event could not be moved: "
				"%error%"));
			text.ReplaceFirst("%error%", error.IsEmpty()
				? BString(strerror(status)) : error);
			_Hint(text);
		}
	}

	void _Hint(const BString& text)
	{
		BMessage hint(kCalMsgStatusHint);
		hint.AddString("text", text);
		fWindow.SendMessage(&hint);
	}

	CalGridMoveWriter&	fWriter;
	CalEventStore&		fStore;
	BMessenger			fWindow;
};


}	// namespace


CalendarOptions::CalendarOptions()
	:
	syncSignature(kCalSyncSignature),
	hasNow(false),
	now(0),
	testHook(false)
{
}


CalendarApp::CalendarApp(CalViewFactory* views)
	:
	BApplication(kCalCalendarSignature),
	fViewFactory(views),
	fArgvSeen(false),
	fOptionsStatus(B_OK),
	fExitStatus(0),
	fZone(NULL),
	fClock(NULL),
	fLocale(NULL),
	fSources(NULL),
	fStore(NULL),
	fIo(NULL),
	fWriter(NULL),
	fUndo(NULL),
	fEventIo(NULL),
	fSync(NULL),
	fSubscriptionIo(NULL),
	fMoveWriter(NULL),
	fMoves(NULL),
	fSettingsLock("calendar settings"),
	fAskBeforeDelete(true),
	fNextDelete(1),
	fEventWindows(0),
	fReady(false)
#ifdef CAL_DEV_BUILD
	, fHook(NULL)
#endif
{
}


CalendarApp::~CalendarApp()
{
#ifdef CAL_DEV_BUILD
	delete fHook;
#endif
	// The window is gone (it quit before Run() returned), so nothing
	// listens any more.
	if (fSources != NULL) {
		fSources->StopMonitoring();
		if (Lock()) {
			RemoveHandler(fSources);
			Unlock();
		}
		delete fSources;
	}
	if (fStore != NULL && fStore->Lock())
		fStore->Quit();
	// No event window is left to send to cal:io.
	if (fIo != NULL && fIo->Lock()) {
		fIo->RemoveHandler(fEventIo);
		fIo->RemoveHandler(fMoves);
		if (fSubscriptionIo != NULL)
			fIo->RemoveHandler(fSubscriptionIo);
		fIo->Quit();
	}
	delete fSubscriptionIo;
	delete fSync;
	delete fMoves;
	delete fMoveWriter;
	delete fEventIo;
	delete fUndo;
	delete fWriter;
	delete fLocale;
	delete fClock;
	delete fZone;
}


int
CalendarApp::ExitStatus() const
{
	return fExitStatus;
}


status_t
CalendarApp::ParseOptions(int32 argc, const char* const* argv,
	CalendarOptions* options)
{
#ifdef CAL_DEV_BUILD
	for (int32 i = 1; i < argc; i++) {
		const char* option = argv[i];
		if (strncmp(option, "--", 2) != 0) {
			if (option[0] != '\0')
				options->files.Add(option);
			continue;
		}
		if (strcmp(option, "--test-hook") == 0) {
			options->testHook = true;
			continue;
		}
		if (i + 1 >= argc || argv[i + 1][0] == '\0')
			return B_BAD_VALUE;
		const char* value = argv[++i];
		if (strcmp(option, "--calendar-root") == 0)
			options->calendarRoot = value;
		else if (strcmp(option, "--settings-dir") == 0)
			options->settingsDir = value;
		else if (strcmp(option, "--sync") == 0)
			options->syncSignature = value;
		else if (strcmp(option, "--now") == 0) {
			if (ParseTime(value, &options->now) != B_OK)
				return B_BAD_VALUE;
			options->hasNow = true;
		} else if (strcmp(option, "--zone") == 0) {
			CalZone* zone = NULL;
			if (MakeZone(value, &zone) != B_OK)
				return B_BAD_VALUE;
			delete zone;
			options->zone = value;
		} else
			return B_BAD_VALUE;
	}
	if ((!options->calendarRoot.IsEmpty() && options->calendarRoot[0] != '/')
		|| (!options->settingsDir.IsEmpty()
			&& options->settingsDir[0] != '/'))
		return B_BAD_VALUE;
	return B_OK;
#else
	// No options: an argument starting with "--" is ignored.
	for (int32 i = 1; i < argc; i++) {
		if (argv[i][0] != '\0' && strncmp(argv[i], "--", 2) != 0)
			options->files.Add(argv[i]);
	}
	return B_OK;
#endif
}


status_t
CalendarApp::ParseTime(const char* text, int64* utc)
{
	if (text == NULL || strlen(text) != 20)
		return B_BAD_VALUE;
	int year, month, day, hour, minute, second;
	int length = 0;
	if (sscanf(text, "%4d-%2d-%2dT%2d:%2d:%2dZ%n", &year, &month, &day,
			&hour, &minute, &second, &length) != 6 || length != 20)
		return B_BAD_VALUE;
	for (int i = 0; i < 20; i++) {
		bool digit = text[i] >= '0' && text[i] <= '9';
		bool separator = i == 4 || i == 7 || i == 10 || i == 13 || i == 16
			|| i == 19;
		if (digit == separator)
			return B_BAD_VALUE;
	}
	CalDateTime fields(CalDate(year, month, day), hour, minute, second);
	if (!fields.IsValid())
		return B_BAD_VALUE;
	*utc = CalUtcSeconds(fields);
	return B_OK;
}


status_t
CalendarApp::MakeZone(const char* spec, CalZone** _zone)
{
	if (spec == NULL || spec[0] == '\0') {
		*_zone = new CalSystemZone();
		return B_OK;
	}
	if (spec[0] == '+' || spec[0] == '-') {
		int hours = 0;
		int minutes = 0;
		int length = 0;
		if (strlen(spec) != 6 || sscanf(spec + 1, "%2d:%2d%n", &hours,
				&minutes, &length) != 2 || length != 5 || spec[3] != ':'
			|| spec[1] < '0' || spec[1] > '9' || spec[2] < '0'
			|| spec[2] > '9' || spec[4] < '0' || spec[4] > '9'
			|| spec[5] < '0' || spec[5] > '9'
			|| hours > 18 || minutes > 59 || (hours == 18 && minutes > 0))
			return B_BAD_VALUE;
		int32 offset = hours * 3600 + minutes * 60;
		*_zone = new CalFixedZone(spec[0] == '-' ? -offset : offset);
		return B_OK;
	}
	CalKitZone* zone = new CalKitZone(spec);
	if (zone->InitCheck() != B_OK) {
		delete zone;
		return B_BAD_VALUE;
	}
	*_zone = zone;
	return B_OK;
}


/*static*/ BString
CalendarApp::CalendarFilesLabel(bool inEffect)
{
	return inEffect
		? BString(B_TRANSLATE("Stop using Calendar for calendar files"))
		: BString(B_TRANSLATE("Use Calendar for calendar files"));
}


void
CalendarApp::ArgvReceived(int32 argc, char** argv)
{
	// Options count only for the first start; a later launch of the
	// running application (B_SINGLE_LAUNCH) only brings it to the front
	// and opens its files.
	CalendarOptions later;
	CalendarOptions* options = fArgvSeen ? &later : &fOptions;
	status_t status = ParseOptions(argc, argv, options);
	if (!fArgvSeen)
		fOptionsStatus = status;

	const char* cwd = NULL;
	BMessage* message = CurrentMessage();
	if (message == NULL || message->FindString("cwd", &cwd) != B_OK)
		cwd = NULL;
	for (int32 i = 0; i < options->files.CountStrings(); i++) {
		BString name = options->files.StringAt(i);
		BPath path;
		status = name[0] == '/' || cwd == NULL
			? path.SetTo(name.String()) : path.SetTo(cwd, name.String());
		entry_ref ref;
		if (status == B_OK)
			status = get_ref_for_path(path.Path(), &ref);
		if (status != B_OK) {
			BString text(B_TRANSLATE("%file% cannot be opened: %error%"));
			text.ReplaceFirst("%file%", name);
			text.ReplaceFirst("%error%", strerror(status));
			if (fReady)
				_Hint(text);
			CalLog::Write(kCalLogWarning, "calendar.app",
				status, "cannot open an argument");
			continue;
		}
		if (fReady)
			_OpenFile(ref);
		else
			fPendingFiles.push_back(ref);
	}
}


void
CalendarApp::RefsReceived(BMessage* message)
{
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		if (fReady)
			_OpenFile(ref);
		else
			fPendingFiles.push_back(ref);
	}
}


void
CalendarApp::ReadyToRun()
{
	fArgvSeen = true;
	if (fOptionsStatus != B_OK) {
		CalLog::Write(kCalLogError, "calendar.app", B_BAD_VALUE,
			"invalid options");
		fExitStatus = 2;
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	status_t status = _Setup();
	if (status != B_OK) {
		CalLog::Write(kCalLogError, "calendar.app", status,
			"cannot start");
		fExitStatus = 1;
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	fReady = true;
	std::vector<entry_ref> files;
	files.swap(fPendingFiles);
	for (size_t i = 0; i < files.size(); i++)
		_OpenFile(files[i]);
	std::vector<BMessage> requests;
	requests.swap(fPendingRequests);
	for (size_t i = 0; i < requests.size(); i++)
		MessageReceived(&requests[i]);
}


void
CalendarApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kCalMsgMainWindowClosed:
			PostMessage(B_QUIT_REQUESTED);
			break;

		case B_SILENT_RELAUNCH:
		case kMsgActivate:
		{
			BWindow* window = NULL;
			BLooper* looper = NULL;
			if (fWindow.Target(&looper) != NULL
					&& (window = dynamic_cast<BWindow*>(looper)) != NULL
					&& window->Lock()) {
				window->Activate();
				window->Unlock();
			}
			break;
		}

		case kCalMsgOpenEvent:
			if (!fReady) {
				fPendingRequests.push_back(*message);
				break;
			}
			_OpenEventWindow(message);
			break;
		case kCalMsgShowDate:
		{
			if (!fReady) {
				fPendingRequests.push_back(*message);
				break;
			}
			BLooper* looper = NULL;
			BWindow* window = NULL;
			if (fWindow.Target(&looper) == NULL
				|| (window = dynamic_cast<BWindow*>(looper)) == NULL)
				break;
			window->PostMessage(message);
			if (window->Lock()) {
				window->Activate();
				window->Unlock();
			}
			break;
		}
		case kCalMsgNewEvent:
			_NewEventWindow(message);
			break;
		case kCalMsgMoveEvent:
			// A drop; a cancelled drag writes nothing.
			if (message->GetBool(kCalFieldCommit, false)
				&& !message->GetBool(kCalFieldCancelled, false))
				BMessenger(fMoves, fIo).SendMessage(message);
			break;
		case kCalIoWritten:
			_Written(message);
			break;
		case kCalMsgDeleteEvent:
			_Delete(message);
			break;
		case kMsgDeleteAnswer:
			_DeleteAnswered(message);
			break;
		case kEventWindowMsgCalendarUsed:
			_CalendarUsed(message);
			break;
		case kEventWindowMsgDeleteConfirmed:
			_DeleteConfirmed(message);
			break;
		case kImportWindowMsgImported:
			_Imported(message);
			break;
		case kCalMsgCalendarFiles:
			_CalendarFiles();
			break;
		case kMsgFilesAnswer:
			_CalendarFilesAnswered(message);
			break;
		case kCalMsgSubscriptions:
			_OpenSubscriptions();
			break;
		case kCalMsgRefreshSubscriptions:
		{
			BMessage request(kCalSubIoRefresh);
			const char* id = message->GetString(kCalFieldSubscriptionId,
				NULL);
			if (id != NULL)
				request.AddString(kCalSubFieldId, id);
			BMessenger(fSubscriptionIo, fIo).SendMessage(&request, this);
			break;
		}
		case kCalMsgEditSubscription:
			_OpenSubscriptionEditor(
				message->GetString(kCalFieldSubscriptionId, ""));
			break;
		case kCalMsgRemoveSubscription:
			_RemoveSubscription(message);
			break;
		case kMsgRemoveAnswer:
			if (message->GetInt32("which", 0) == 1) {
				BMessage request(kCalSubIoRemove);
				request.AddString(kCalSubFieldId,
					message->GetString(kCalSubFieldId, ""));
				BMessenger(fSubscriptionIo, fIo).SendMessage(&request, this);
			}
			break;
		case kCalSubIoReply:
			_SubscriptionReplied(message);
			break;

		case B_REPLY:
			// An answer nobody waits for: nothing to do.
			break;

#ifdef CAL_DEV_BUILD
		case kSettingsTestCommand:
			if (fHook != NULL) {
				fHook->HandleDetached(DetachCurrentMessage());
				break;
			}
			// Without --test-hook the command is not understood.
			BApplication::MessageReceived(message);
			break;
		case kCalMsgTestDescribe:
			if (fHook != NULL) {
				_TestDescribe(message);
				break;
			}
			BApplication::MessageReceived(message);
			break;
#endif

		default:
			BApplication::MessageReceived(message);
			break;
	}
}


#ifdef CAL_DEV_BUILD
void
CalendarApp::_TestDescribe(BMessage* message)
{
	static const char* const kViewNames[] = { "day", "week", "month",
		"year" };
	BMessage reply(B_REPLY);
	status_t status = B_NO_INIT;
	BLooper* looper = NULL;
	MainWindow* window = NULL;
	if (fWindow.Target(&looper) != NULL
		&& (window = dynamic_cast<MainWindow*>(looper)) != NULL)
		status = window->LockWithTimeout(5000000);
	if (status == B_OK) {
		BString text;
		const char* view = "";
		if (window->IsSearchShown()) {
			view = "search";
			if (window->SearchResults() != NULL)
				text = window->SearchResults()->DescribeForTest();
		} else {
			int32 kind = window->ViewKind();
			if (kind >= 0 && kind < 4)
				view = kViewNames[kind];
			if (window->ActiveView() != NULL)
				text = window->ActiveView()->DescribeForTest();
		}
		window->Unlock();
		reply.AddString("view", view);
		reply.AddString("text", text);
	} else if (status == B_TIMED_OUT || status == B_WOULD_BLOCK)
		status = B_TIMED_OUT;
	reply.AddInt32("error", status);
	message->SendReply(&reply);
}


status_t
CalendarApp::TestOpen(const BMessage& request)
{
	const char* target = request.GetString("target", "");
	if (!fWindow.IsValid())
		return B_NO_INIT;
	// The hook (unchanged from Settings) passes "main" only; an event
	// window is opened with kCalMsgOpenEvent sent to the application.
	if (strcmp(target, "main") == 0)
		return PostMessage(kMsgActivate);
	return B_BAD_VALUE;
}
#endif


status_t
CalendarApp::_Setup()
{
	// The settings directory first. Without --settings-dir calendar.settings
	// is copied once from the old directory (standalone-calendar.md 3.3).
	BPath oldSettings;
	if (!fOptions.settingsDir.IsEmpty())
		fSettingsDirectory.SetTo(fOptions.settingsDir.String());
	else if (CalPaths::SettingsDirectory(&fSettingsDirectory, true) != B_OK
		|| CalOldSettingsDirectory(&oldSettings) != B_OK)
		return B_ENTRY_NOT_FOUND;
	else
		CalSettings::CopyOnce(oldSettings.Path(), fSettingsDirectory.Path());
	if (fSettingsDirectory.InitCheck() != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (!fOptions.calendarRoot.IsEmpty())
		fRoot.SetTo(fOptions.calendarRoot.String());
	else if (CalLocalRoot(&fRoot) != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (fRoot.InitCheck() != B_OK)
		return B_ENTRY_NOT_FOUND;

	// A missing or unreadable file leaves every setting at its default.
	fSettings.Load(fSettingsDirectory.Path());
	fAskBeforeDelete = fSettings.ConfirmDeletes();

	status_t status = MakeZone(fOptions.zone.String(), &fZone);
	if (status != B_OK)
		return status;
	if (fOptions.hasNow)
		fClock = new CalFixedClock(fOptions.now);
	else
		fClock = new CalSystemClock();
	fLocale = new CalSystemLocale();

	// The root may not exist (a --calendar-root not made yet): its parent's
	// volume is the one it will be on.
	dev_t device;
	status = CalBQuerySource::DeviceOf(fRoot.Path(), &device);
	if (status != B_OK) {
		BPath parent;
		if (fRoot.GetParent(&parent) == B_OK)
			status = CalBQuerySource::DeviceOf(parent.Path(), &device);
	}
	if (status != B_OK)
		return status;
	fStore = new CalEventStore(new CalBQuerySource(device), fRoot.Path(),
		fZone);
	fStore->Run();

	fSources = new CalSourceModel(fRoot.Path());
	AddHandler(fSources);
	fSources->Rescan();

	// cal:io: every file write of the event windows and of the views'
	// drags, through one writer and one undo stack.
	fIo = new BLooper("cal:io");
	fWriter = new CalEventWriter(*fZone, *fClock);
	fUndo = new CalUndoStack(*fWriter);
	fEventIo = new CalEventIo(*fWriter, *fZone, fUndo, fClock);
	fIo->AddHandler(fEventIo);
	fMoveWriter = new CalGridMoveWriter(*fWriter, *fUndo, *fZone);
	fMoves = new MoveHandler(*fMoveWriter, *fStore);
	fIo->AddHandler(fMoves);
	fSync = new CalSyncClient(fOptions.syncSignature.String());
	fSubscriptionIo = new CalSubscriptionIo(fSettingsDirectory.Path(), *fSync,
		fSettings, &fSettingsLock);
	fIo->AddHandler(fSubscriptionIo);
	fIo->Run();

	fContext.store = fStore;
	fContext.zone = fZone;
	fContext.locale = fLocale;
	fContext.clock = fClock;
	fContext.sources = fSources;

	MainWindowContext context;
	context.calendar = &fContext;
	context.settings = &fSettings;
	context.settingsLock = &fSettingsLock;
	context.settingsDirectory = fSettingsDirectory.Path();
	context.views = fViewFactory;
	context.application = BMessenger(this);
	MainWindow* window = new MainWindow(context);
	fWindow = BMessenger(window);
	static_cast<MoveHandler*>(fMoves)->SetWindow(fWindow);
	fSubscriptionIo->SetWindow(fWindow);

	fSources->StartMonitoring(fWindow);
	_UpdateCalendarFilesItem();

#ifdef CAL_DEV_BUILD
	if (fOptions.testHook)
		fHook = new SettingsTestHook(this);
#endif

	window->Show();
	_StartSync();
	return B_OK;
}


// At start, when subscriptions.settings lists any, the sync server is
// started if it is not running (standalone-calendar.md 6.2 step 2: a newly
// installed package starts nothing until the next login). The main window
// learns whether "Refresh subscriptions" has anything to refresh.
void
CalendarApp::_StartSync()
{
	CalSubscriptions subscriptions;
	subscriptions.Load(fSettingsDirectory.Path());
	BMessage count(kCalMsgSubscriptionsChanged);
	count.AddInt32(kCalSubFieldCount, subscriptions.Count());
	fWindow.SendMessage(&count);
	if (subscriptions.Count() == 0)
		return;
	status_t status = fSync->EnsureRunning();
	if (status != B_OK) {
		CalLog::Write(kCalLogWarning, "calendar.app", status,
			"the calendar sync program could not be started");
	}
}


SubscriptionsContext
CalendarApp::_SubscriptionsContext()
{
	SubscriptionsContext context;
	context.sources = fSources;
	context.clock = fClock;
	context.io = BMessenger(fSubscriptionIo, fIo);
	context.status = fWindow;
	return context;
}


// The Subscriptions window, or the one already open brought forward.
void
CalendarApp::_OpenSubscriptions()
{
	BLooper* looper = NULL;
	BWindow* open = NULL;
	if (fSubscriptionsWindow.Target(&looper) != NULL
		&& (open = dynamic_cast<BWindow*>(looper)) != NULL && open->Lock()) {
		open->Activate();
		open->Unlock();
		return;
	}
	SubscriptionsWindow* window = new SubscriptionsWindow(
		_SubscriptionsContext(), _EventWindowFrame());
	fSubscriptionsWindow = BMessenger(window);
	window->Show();
}


// The dialog of one subscription (the sidebar's "Edit subscription…"); its
// saved reply goes to the Subscriptions window when one is open.
void
CalendarApp::_OpenSubscriptionEditor(const char* id)
{
	if (id == NULL || id[0] == '\0')
		return;
	SubscriptionEditWindow* window = new SubscriptionEditWindow(
		_SubscriptionsContext(), _EventWindowFrame(), id,
		fSubscriptionsWindow);
	window->Show();
}


void
CalendarApp::_RemoveSubscription(BMessage* message)
{
	const char* id = message->GetString(kCalFieldSubscriptionId, "");
	if (id[0] == '\0')
		return;
	BString text(B_TRANSLATE("Remove the subscription \"%name%\"? Its events "
		"are removed from the Calendar."));
	text.ReplaceFirst("%name%",
		message->GetString(kCalFieldSubscriptionName, ""));
	BMessage* answer = new BMessage(kMsgRemoveAnswer);
	answer->AddString(kCalSubFieldId, id);
	BAlert* alert = new BAlert(B_TRANSLATE("Remove subscription"),
		text.String(), B_TRANSLATE("Cancel"), B_TRANSLATE("Remove"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	alert->Go(new BInvoker(answer, this));
}


// A refresh or remove asked from the menu or the sidebar: what it says
// goes to the status line, the list to the Subscriptions window.
void
CalendarApp::_SubscriptionReplied(BMessage* reply)
{
	BString text = reply->GetString(kCalSubFieldError, "");
	if (text.IsEmpty())
		text = reply->GetString(kCalSubFieldHint, "");
	if (!text.IsEmpty())
		_Hint(text);
	if (fSubscriptionsWindow.IsValid())
		fSubscriptionsWindow.SendMessage(reply);
}


EventWindowContext
CalendarApp::_EventWindowContext()
{
	EventWindowContext context;
	context.zone = fZone;
	context.locale = fLocale;
	context.sources = fSources;
	context.store = fStore;
	context.io = BMessenger(fEventIo, fIo);
	context.application = BMessenger(this);
	{
		BAutolock lock(fSettingsLock);
		context.defaultCalendar = fSettings.DefaultCalendar();
	}
	context.confirmDeletes = fAskBeforeDelete;
	return context;
}


BRect
CalendarApp::_EventWindowFrame()
{
	font_height height;
	be_plain_font->GetHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	float offset = 20 * (fEventWindows++ % 8);
	BRect frame(0, 0, ceilf(line * 30), ceilf(line * 24));
	BRect main(100, 100, 100, 100);
	BLooper* looper = NULL;
	BWindow* window = NULL;
	if (fWindow.Target(&looper) != NULL
		&& (window = dynamic_cast<BWindow*>(looper)) != NULL
		&& window->Lock()) {
		main = window->Frame();
		window->Unlock();
	}
	frame.OffsetTo(main.left + 40 + offset, main.top + 40 + offset);
	return frame;
}


bool
CalendarApp::_FindRef(const BMessage* message, entry_ref* ref) const
{
	if (message->FindRef("ref", ref) == B_OK)
		return true;
	const char* uid = NULL;
	if (fStore == NULL || message->FindString(kCalFieldUid, &uid) != B_OK)
		return false;
	int64 recurrenceId;
	CalKey key = message->FindInt64(kCalFieldRecurrenceId, &recurrenceId)
		== B_OK ? CalKey(uid, recurrenceId) : CalKey(uid);
	CalEvent event;
	if (!fStore->FindEvent(key, &event))
		return false;
	*ref = event.ref;
	return true;
}


void
CalendarApp::_OpenEventWindow(BMessage* message)
{
	entry_ref ref;
	if (!_FindRef(message, &ref)) {
		_Hint(B_TRANSLATE("The event is not shown any more"));
		return;
	}
	// The window of that file, when one is open, comes forward.
	for (int32 i = 0; BWindow* window = WindowAt(i); i++) {
		EventWindow* event = dynamic_cast<EventWindow*>(window);
		if (event == NULL || !event->Lock())
			continue;
		bool same = !event->IsNew() && event->Ref() == ref;
		if (same)
			event->Activate();
		event->Unlock();
		if (same)
			return;
	}
	EventWindow* window = new EventWindow(_EventWindowContext(),
		_EventWindowFrame(), ref);
	window->Show();
}


void
CalendarApp::_NewEventWindow(BMessage* message)
{
	int64 start;
	int64 end;
	if (message->FindInt64(kCalFieldStart, &start) != B_OK
		|| message->FindInt64(kCalFieldEnd, &end) != B_OK || end < start)
		return;
	EventWindow* window = new EventWindow(_EventWindowContext(),
		_EventWindowFrame(), start, end,
		message->GetBool(kCalFieldAllDay, false));
	window->Show();
}


void
CalendarApp::_Delete(BMessage* message)
{
	entry_ref ref;
	if (!_FindRef(message, &ref)) {
		_Hint(B_TRANSLATE("The event is not shown any more"));
		return;
	}
	int32 token = fNextDelete++;
	fDeletes[token] = ref;
	BMessage* answer = new BMessage(kMsgDeleteAnswer);
	answer->AddInt32("token", token);
	if (!fAskBeforeDelete) {
		answer->AddInt32("which", kDeleteMove);
		PostMessage(answer);
		delete answer;
		return;
	}
	BAlert* alert = new BAlert(B_TRANSLATE("Delete event"),
		B_TRANSLATE("The event is moved to the Trash."),
		B_TRANSLATE("Cancel"), B_TRANSLATE("Move to Trash, do not ask again"),
		B_TRANSLATE("Move to Trash"), B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(kDeleteCancel, B_ESCAPE);
	alert->Go(new BInvoker(answer, this));
}


void
CalendarApp::_DeleteAnswered(BMessage* message)
{
	int32 token = message->GetInt32("token", 0);
	std::map<int32, entry_ref>::iterator found = fDeletes.find(token);
	if (found == fDeletes.end())
		return;
	entry_ref ref = found->second;
	fDeletes.erase(found);
	int32 which = message->GetInt32("which", kDeleteCancel);
	if (which == kDeleteCancel)
		return;
	// Asked once per session, and never again when the user said so.
	fAskBeforeDelete = false;
	if (which == kDeleteNeverAsk) {
		{
			BAutolock lock(fSettingsLock);
			fSettings.SetConfirmDeletes(false);
		}
		_SaveSettings();
	}
	BMessage request(kCalIoDelete);
	request.AddRef(kCalIoFieldRef, &ref);
	BMessenger(fEventIo, fIo).SendMessage(&request, this);
}


void
CalendarApp::_Written(BMessage* reply)
{
	status_t status = reply->GetInt32(kCalIoFieldStatus, B_ERROR);
	if (status == B_OK)
		return;
	BString error = reply->GetString(kCalIoFieldError, "");
	bool deleted = reply->GetInt32(kCalIoFieldKind, CAL_WRITE_EDIT)
		== CAL_WRITE_DELETE;
	// A refused write of a subscription's mirror (the reply names the file).
	entry_ref ref;
	bool mirror = status == B_NOT_ALLOWED
		&& reply->FindRef(kCalIoFieldRef, &ref) == B_OK
		&& CalPimStore::CheckWritable(ref) == B_NOT_ALLOWED;
	if (mirror)
		_Hint(B_TRANSLATE("This event is part of a read-only subscription"));
	else if (deleted) {
		BString text(B_TRANSLATE("The event could not be deleted: %error%"));
		text.ReplaceFirst("%error%", status == B_NOT_ALLOWED
			? BString(B_TRANSLATE("repeating events cannot be changed yet"))
			: error.IsEmpty() ? BString(strerror(status)) : error);
		_Hint(text);
	} else if (status == B_NOT_ALLOWED)
		_Hint(B_TRANSLATE("Repeating events cannot be changed yet"));
	else if (status == B_MISMATCHED_VALUES) {
		_Hint(B_TRANSLATE("The event was changed outside this window "
			"meanwhile; it was not moved"));
	} else {
		BString text(B_TRANSLATE("The event could not be moved: %error%"));
		text.ReplaceFirst("%error%", error.IsEmpty()
			? BString(strerror(status)) : error);
		_Hint(text);
	}
}


void
CalendarApp::_Hint(const BString& text)
{
	BMessage hint(kCalMsgStatusHint);
	hint.AddString("text", text);
	fWindow.SendMessage(&hint);
}


void
CalendarApp::_CalendarUsed(BMessage* message)
{
	const char* key = NULL;
	if (message->FindString("key", &key) != B_OK || key[0] == '\0')
		return;
	{
		BAutolock lock(fSettingsLock);
		fSettings.SetDefaultCalendar(key);
	}
	_SaveSettings();
}


void
CalendarApp::_DeleteConfirmed(BMessage* message)
{
	// Asked once per session (section 4.5), and never again when the user
	// said so.
	fAskBeforeDelete = false;
	if (message->GetBool("ask_again", true))
		return;
	{
		BAutolock lock(fSettingsLock);
		fSettings.SetConfirmDeletes(false);
	}
	_SaveSettings();
}


status_t
CalendarApp::_SaveSettings()
{
	BAutolock lock(fSettingsLock);
	status_t status = fSettings.Save(fSettingsDirectory.Path());
	if (status != B_OK) {
		CalLog::Write(kCalLogWarning, "calendar.app", status,
			"cannot save the settings");
	}
	return status;
}


void
CalendarApp::_OpenFile(const entry_ref& ref)
{
	BEntry entry(&ref, true);
	entry_ref target;
	BPath path;
	status_t status = entry.InitCheck();
	if (status == B_OK && !entry.Exists())
		status = B_ENTRY_NOT_FOUND;
	if (status == B_OK)
		status = entry.GetRef(&target);
	if (status == B_OK)
		status = entry.GetPath(&path);
	if (status != B_OK) {
		BString text(B_TRANSLATE("%file% cannot be opened: %error%"));
		text.ReplaceFirst("%file%", ref.name != NULL ? ref.name : "");
		text.ReplaceFirst("%error%", strerror(status));
		_Hint(text);
		return;
	}
	if (entry.IsDirectory()) {
		BString text(B_TRANSLATE("%file% is a folder, not a calendar file"));
		text.ReplaceFirst("%file%", target.name);
		_Hint(text);
		return;
	}
	if (CalImport::IsBelow(fRoot.Path(), path.Path())) {
		_OpenOwnEvent(target);
		return;
	}

	// The preview of that file, when one is open, comes forward.
	for (int32 i = 0; BWindow* window = WindowAt(i); i++) {
		ImportWindow* preview = dynamic_cast<ImportWindow*>(window);
		if (preview == NULL || !preview->Lock())
			continue;
		bool same = preview->Ref() == target;
		if (same)
			preview->Activate();
		preview->Unlock();
		if (same)
			return;
	}
	ImportWindow* window = new ImportWindow(_EventWindowContext(),
		_EventWindowFrame(), target);
	window->Show();
}


// A file of the calendar root: its day in the main window, selected, and
// its event window (which says so when the file is not an event).
void
CalendarApp::_OpenOwnEvent(const entry_ref& ref)
{
	CalEvent event;
	if (CalEventReader::Read(ref, &event) == B_OK)
		_ShowInMainWindow(&event, event.start, event.allDay);
	BMessage open(kCalMsgOpenEvent);
	open.AddRef("ref", &ref);
	_OpenEventWindow(&open);
}


// The main window's cursor to the local day of start (all-day: its UTC
// day), and event (when not NULL) selected in the view shown.
void
CalendarApp::_ShowInMainWindow(const CalEvent* event, int64 start,
	bool allDay)
{
	CalDate date = allDay ? CalUtcFields(start).date
		: fZone->ToLocal(start).date;
	BLooper* looper = NULL;
	MainWindow* window = NULL;
	if (fWindow.Target(&looper) == NULL
		|| (window = dynamic_cast<MainWindow*>(looper)) == NULL
		|| !window->Lock())
		return;
	window->SetCursor(date);
	if (event != NULL) {
		CalKey key = event->Key();
		if (window->ActiveView() != NULL)
			window->ActiveView()->SelectEvent(&key);
		// The window's own record of the selection (and its status line).
		BMessage selection(kCalMsgSelection);
		selection.AddString(kCalFieldUid, event->uid);
		if (event->hasRecurrenceId)
			selection.AddInt64(kCalFieldRecurrenceId, event->recurrenceId);
		window->PostMessage(&selection);
	}
	window->Unlock();
}


void
CalendarApp::_Imported(BMessage* message)
{
	int32 count = message->GetInt32("count", 0);
	if (count <= 0)
		return;
	int64 start;
	if (message->FindInt64(kCalFieldStart, &start) == B_OK)
		_ShowInMainWindow(NULL, start,
			message->GetBool(kCalFieldAllDay, false));
	BString text;
	BStringFormat format(B_TRANSLATE("{0, plural, one{Added # event to "
		"%calendar%} other{Added # events to %calendar%}}"));
	format.Format(text, count);
	text.ReplaceFirst("%calendar%", message->GetString("calendar", ""));
	_Hint(text);
}


void
CalendarApp::_CalendarFiles()
{
	bool inEffect;
	{
		BAutolock lock(fSettingsLock);
		inEffect = CalPreferredApp::InEffect(fSettings);
	}
	if (!inEffect) {
		BAlert* alert = new BAlert(B_TRANSLATE("Calendar files"),
			B_TRANSLATE("Calendar files (.ics) will open in Calendar when "
				"you double-click them. The application that opens them now "
				"is remembered: \"Stop using Calendar for calendar files\" "
				"in the same menu gives them back to it."),
			B_TRANSLATE("Cancel"), B_TRANSLATE("Use Calendar"), NULL,
			B_WIDTH_AS_USUAL, B_IDEA_ALERT);
		alert->SetShortcut(kFilesCancel, B_ESCAPE);
		alert->Go(new BInvoker(new BMessage(kMsgFilesAnswer), this));
		return;
	}

	CalSettings before;
	bool restored = false;
	status_t status;
	{
		BAutolock lock(fSettingsLock);
		before = fSettings;
		status = CalPreferredApp::StopUsing(fMime, CAL_EVENT_TYPE,
			kCalCalendarSignature, &fSettings, &restored);
	}
	if (status == B_OK && _SaveSettings() != B_OK) {
		// Not remembered on disk: the settings keep the choice in effect,
		// so that the next start still offers to stop.
		BAutolock lock(fSettingsLock);
		fSettings = before;
	}
	if (status != B_OK) {
		BString text(B_TRANSLATE("Calendar files could not be changed: "
			"%error%"));
		text.ReplaceFirst("%error%", strerror(status));
		_Hint(text);
	} else if (restored) {
		_Hint(B_TRANSLATE("Calendar files open with the application they "
			"opened with before"));
	} else {
		_Hint(B_TRANSLATE("Calendar files were already given to another "
			"application; that choice is kept"));
	}
	_UpdateCalendarFilesItem();
}


void
CalendarApp::_CalendarFilesAnswered(BMessage* message)
{
	if (message->GetInt32("which", kFilesCancel) != kFilesUse)
		return;
	CalSettings before;
	status_t status;
	{
		BAutolock lock(fSettingsLock);
		before = fSettings;
		status = CalPreferredApp::Use(fMime, CAL_EVENT_TYPE,
			kCalCalendarSignature, &fSettings);
	}
	if (status == B_OK) {
		status = _SaveSettings();
		if (status != B_OK) {
			// The previous application could not be remembered: give the
			// type back now rather than lose it.
			BAutolock lock(fSettingsLock);
			if (fMime.SetPreferredApp(CAL_EVENT_TYPE,
					fSettings.PreviousCalendarApp().String()) == B_OK)
				fSettings = before;
		}
	}
	if (status != B_OK) {
		BString text(B_TRANSLATE("Calendar files could not be changed: "
			"%error%"));
		text.ReplaceFirst("%error%", strerror(status));
		_Hint(text);
	} else
		_Hint(B_TRANSLATE("Calendar files now open in Calendar"));
	_UpdateCalendarFilesItem();
}


void
CalendarApp::_UpdateCalendarFilesItem()
{
	bool inEffect;
	{
		BAutolock lock(fSettingsLock);
		inEffect = CalPreferredApp::InEffect(fSettings);
	}
	BLooper* looper = NULL;
	BWindow* window = NULL;
	if (fWindow.Target(&looper) == NULL
		|| (window = dynamic_cast<BWindow*>(looper)) == NULL
		|| !window->Lock())
		return;
	BMenuBar* menuBar = dynamic_cast<BMenuBar*>(
		window->FindView(kUiMainMenuBar));
	BMenuItem* item = menuBar != NULL
		? find_named_item(menuBar, kUiMainCalendarFiles) : NULL;
	if (item != NULL)
		item->SetLabel(CalendarFilesLabel(inEffect).String());
	window->Unlock();
}
