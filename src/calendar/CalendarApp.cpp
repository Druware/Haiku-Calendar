/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalendarApp.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include <Alert.h>
#include <Autolock.h>
#include <Invoker.h>
#include <Catalog.h>
#include <Font.h>
#include <Looper.h>
#include <MessageRunner.h>
#include <Window.h>

#include <EnhancedMail/BuildConfig.h>
#include <EnhancedMail/Logger.h>
#include <EnhancedMail/Paths.h>

#include "MainWindow.h"
#include "model/CalClock.h"
#include "model/CalEventDraft.h"
#include "model/CalEventStore.h"
#include "model/CalEventWriter.h"
#include "model/CalLocale.h"
#include "model/CalQuery.h"
#include "model/CalSources.h"
#include "model/CalSyncNudge.h"
#include "model/CalTime.h"
#include "model/CalUndo.h"
#include "ui/EventWindow.h"
#include "ui/TimeGridView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CalendarApp"


namespace {


enum {
	kMsgActivate		= 'CaAw',
	kMsgMovePulse		= 'CaMp',
	kMsgDeleteAnswer	= 'CaDa'	// int32 "token", int32 "which"
};


// The buttons of the delete question, as EventWindow's (kEventAlertDelete).
enum {
	kDeleteCancel = 0,
	kDeleteNeverAsk,
	kDeleteMove
};


// The committed drags of every view, on cal:io (section 4.6): the file of
// the event's key as the store has it now, CalGridMoveWriter::Commit (a
// checked edit recorded on the undo stack, with the sync nudge), and the
// nudge's Pulse() once a folded nudge is due. Refusals and failures go to
// the main window's status line.
class MoveHandler : public BHandler {
public:
	MoveHandler(CalGridMoveWriter& writer, CalSyncNudge& nudge,
		CalEventStore& store)
		:
		BHandler("cal:io moves"),
		fWriter(writer),
		fNudge(nudge),
		fStore(store),
		fPulse(NULL)
	{
	}

	virtual ~MoveHandler()
	{
		delete fPulse;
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
			case kMsgMovePulse:
				delete fPulse;
				fPulse = NULL;
				fNudge.Pulse();
				if (fNudge.Pending())
					_SchedulePulse(fNudge.DelayUntilDue());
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
		int64 delay = -1;
		BString error;
		status_t status = fWriter.Commit(event.ref, times, NULL, &delay,
			&error);
		if (status == B_NOT_ALLOWED)
			_Hint(B_TRANSLATE("Repeating events cannot be changed yet"));
		else if (status == B_MISMATCHED_VALUES) {
			_Hint(B_TRANSLATE("The event was changed on the server "
				"meanwhile; it was not moved"));
		} else if (status != B_OK) {
			BString text(B_TRANSLATE("The event could not be moved: "
				"%error%"));
			text.ReplaceFirst("%error%", error.IsEmpty()
				? BString(strerror(status)) : error);
			_Hint(text);
		} else if (delay > 0)
			_SchedulePulse(delay);
	}

	void _SchedulePulse(int64 seconds)
	{
		if (fPulse != NULL)
			return;
		BMessage pulse(kMsgMovePulse);
		fPulse = new BMessageRunner(BMessenger(this), &pulse,
			std::max((int64)1, seconds) * 1000000, 1);
	}

	void _Hint(const BString& text)
	{
		BMessage hint(kCalMsgStatusHint);
		hint.AddString("text", text);
		fWindow.SendMessage(&hint);
	}

	CalGridMoveWriter&	fWriter;
	CalSyncNudge&		fNudge;
	CalEventStore&		fStore;
	BMessenger			fWindow;
	BMessageRunner*		fPulse;
};


}	// namespace


CalendarOptions::CalendarOptions()
	:
	daemonSignature(kEmDaemonSignature),
	hasNow(false),
	now(0),
	testHook(false)
{
}


CalendarApp::CalendarApp(CalViewFactory* views)
	:
	BApplication(kEmCalendarSignature),
	fViewFactory(views),
	fArgvSeen(false),
	fOptionsStatus(B_OK),
	fExitStatus(0),
	fZone(NULL),
	fClock(NULL),
	fLocale(NULL),
	fSources(NULL),
	fStore(NULL),
	fSyncSink(NULL),
	fIo(NULL),
	fWriter(NULL),
	fNudge(NULL),
	fUndo(NULL),
	fEventIo(NULL),
	fMoveWriter(NULL),
	fMoves(NULL),
	fSettingsLock("calendar settings"),
	fAskBeforeDelete(true),
	fNextDelete(1),
	fEventWindows(0)
#ifdef EM_DEV_BUILD
	, fHook(NULL)
#endif
{
}


CalendarApp::~CalendarApp()
{
#ifdef EM_DEV_BUILD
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
		fIo->Quit();
	}
	delete fMoves;
	delete fMoveWriter;
	delete fEventIo;
	delete fUndo;
	delete fNudge;
	delete fWriter;
	delete fSyncSink;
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
#ifdef EM_DEV_BUILD
	for (int32 i = 1; i < argc; i++) {
		const char* option = argv[i];
		if (strncmp(option, "--", 2) != 0)
			continue;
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
		else if (strcmp(option, "--daemon") == 0)
			options->daemonSignature = value;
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
	(void)argc;
	(void)argv;
	(void)options;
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


void
CalendarApp::ArgvReceived(int32 argc, char** argv)
{
	// Options count only for the first start; a later launch of the
	// running application (B_SINGLE_LAUNCH) only brings it to the front.
	if (fArgvSeen)
		return;
	fOptionsStatus = ParseOptions(argc, argv, &fOptions);
}


void
CalendarApp::ReadyToRun()
{
	fArgvSeen = true;
	if (fOptionsStatus != B_OK) {
		EmLogger::Write(kEmLogError, NULL, NULL, "calendar.app", B_BAD_VALUE,
			NULL, 0, "invalid options");
		fExitStatus = 2;
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	status_t status = _Setup();
	if (status != B_OK) {
		EmLogger::Write(kEmLogError, NULL, NULL, "calendar.app", status,
			NULL, 0, "cannot start");
		fExitStatus = 1;
		PostMessage(B_QUIT_REQUESTED);
	}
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
			_OpenEventWindow(message);
			break;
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

		case B_REPLY:
			// The daemon's answer to a sync request: nothing to do.
			break;

#ifdef EM_DEV_BUILD
		case kSettingsTestCommand:
			if (fHook != NULL) {
				fHook->HandleDetached(DetachCurrentMessage());
				break;
			}
			// Without --test-hook the command is not understood.
			BApplication::MessageReceived(message);
			break;
#endif

		default:
			BApplication::MessageReceived(message);
			break;
	}
}


#ifdef EM_DEV_BUILD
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
	if (!fOptions.calendarRoot.IsEmpty())
		fRoot.SetTo(fOptions.calendarRoot.String());
	else if (EmPaths::CalendarRoot(&fRoot) != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (!fOptions.settingsDir.IsEmpty())
		fSettingsDirectory.SetTo(fOptions.settingsDir.String());
	else if (EmPaths::SettingsDirectory(&fSettingsDirectory, true) != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (fRoot.InitCheck() != B_OK || fSettingsDirectory.InitCheck() != B_OK)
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

	// The root may not exist before the daemon's first sync: its parent's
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
	// drags, through one writer, one nudge and one undo stack. The daemon's
	// answers to the nudges go to this looper, which drops them.
	fIo = new BLooper("cal:io");
	fSyncSink = new CalDaemonNudgeSink(fOptions.daemonSignature.String(),
		BMessenger(fIo));
	fWriter = new CalEventWriter(*fZone, *fClock);
	fNudge = new CalSyncNudge(*fClock, *fSyncSink);
	fUndo = new CalUndoStack(*fWriter);
	fEventIo = new CalEventIo(*fWriter, *fZone, fNudge, fUndo);
	fIo->AddHandler(fEventIo);
	fMoveWriter = new CalGridMoveWriter(*fWriter, *fUndo, *fNudge, *fZone);
	fMoves = new MoveHandler(*fMoveWriter, *fNudge, *fStore);
	fIo->AddHandler(fMoves);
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
	context.sync = fSyncSink;
	context.application = BMessenger(this);
	MainWindow* window = new MainWindow(context);
	fWindow = BMessenger(window);
	static_cast<MoveHandler*>(fMoves)->SetWindow(fWindow);

	fSources->StartMonitoring(fWindow);

#ifdef EM_DEV_BUILD
	if (fOptions.testHook)
		fHook = new SettingsTestHook(this);
#endif

	window->Show();
	return B_OK;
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
		B_TRANSLATE("The event is moved to the Trash and removed from the "
			"server at the next sync. The first removal after setting up "
			"the account has to be approved with emctl or Settings."),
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
	if (deleted) {
		BString text(B_TRANSLATE("The event could not be deleted: %error%"));
		text.ReplaceFirst("%error%", status == B_NOT_ALLOWED
			? BString(B_TRANSLATE("repeating events cannot be changed yet"))
			: error.IsEmpty() ? BString(strerror(status)) : error);
		_Hint(text);
	} else if (status == B_NOT_ALLOWED)
		_Hint(B_TRANSLATE("Repeating events cannot be changed yet"));
	else if (status == B_MISMATCHED_VALUES) {
		_Hint(B_TRANSLATE("The event was changed on the server meanwhile; "
			"it was not moved"));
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


void
CalendarApp::_SaveSettings()
{
	BAutolock lock(fSettingsLock);
	status_t status = fSettings.Save(fSettingsDirectory.Path());
	if (status != B_OK) {
		EmLogger::Write(kEmLogWarning, NULL, NULL, "calendar.app", status,
			NULL, 0, "cannot save the settings");
	}
}
