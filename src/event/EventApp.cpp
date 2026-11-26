/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "EventApp.h"

#include <math.h>
#include <string.h>

#include <utility>

#include <Alert.h>
#include <Catalog.h>
#include <Font.h>
#include <Looper.h>

#include <HaikuCalendar/BuildConfig.h>
#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/Paths.h>

#include "model/CalClock.h"
#include "model/CalDaemon.h"
#include "model/CalEventWriter.h"
#include "model/CalImport.h"
#include "model/CalLocale.h"
#include "model/CalMode.h"
#include "model/CalSettings.h"
#include "model/CalSources.h"
#include "model/CalSyncNudge.h"
#include "model/CalTime.h"
#include "model/CalUndo.h"
#include "ui/EventWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "EventApp"


namespace {


enum {
	kMsgClosed	= 'EvCl'	// a window or an alert of the application
};


/*!	A window of the application that tells it when it is gone, so that the
	application quits after its last window (EventWindow and ImportWindow
	know nothing of the application's lifetime).
*/
template<class Window>
class AppWindow : public Window {
public:
	template<typename... Arguments>
	AppWindow(Arguments&&... arguments)
		:
		Window(std::forward<Arguments>(arguments)...)
	{
	}

	virtual void Quit()
	{
		be_app_messenger.SendMessage(kMsgClosed);
		Window::Quit();
	}
};


}	// namespace


EventOptions::EventOptions()
	:
	daemonSignature(kCalDaemonSignature)
{
}


EventApp::EventApp()
	:
	BApplication(kCalEventSignature),
	fArgvSeen(false),
	fOptionsStatus(B_OK),
	fExitStatus(0),
	fReady(false),
	fHadFiles(false),
	fAskBeforeDelete(true),
	fAccountCalendars(true),
	fZone(NULL),
	fClock(NULL),
	fLocale(NULL),
	fSources(NULL),
	fSyncSink(NULL),
	fIo(NULL),
	fWriter(NULL),
	fNudge(NULL),
	fUndo(NULL),
	fEventIo(NULL),
	fOpen(0),
	fCascade(0)
{
}


EventApp::~EventApp()
{
	if (fSources != NULL) {
		fSources->StopMonitoring();
		if (Lock()) {
			RemoveHandler(fSources);
			Unlock();
		}
		delete fSources;
	}
	if (fIo != NULL && fIo->Lock()) {
		// A write folded into a nudge that is not due yet would otherwise
		// wait for the daemon's own interval: send it now.
		if (fNudge->Pending()) {
			BMessage nudge;
			CalSyncNudge::MakeMessage(&nudge);
			fSyncSink->Send(&nudge);
		}
		fIo->RemoveHandler(fEventIo);
		fIo->Quit();
	}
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
EventApp::ExitStatus() const
{
	return fExitStatus;
}


status_t
EventApp::ParseOptions(int32 argc, const char* const* argv,
	EventOptions* options)
{
#ifdef CAL_DEV_BUILD
	for (int32 i = 1; i < argc; i++) {
		const char* option = argv[i];
		if (strncmp(option, "--", 2) != 0) {
			if (option[0] != '\0')
				options->files.Add(option);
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
		else
			return B_BAD_VALUE;
	}
	if ((!options->calendarRoot.IsEmpty() && options->calendarRoot[0] != '/')
		|| (!options->settingsDir.IsEmpty()
			&& options->settingsDir[0] != '/'))
		return B_BAD_VALUE;
	return B_OK;
#else
	for (int32 i = 1; i < argc; i++) {
		if (argv[i][0] != '\0' && strncmp(argv[i], "--", 2) != 0)
			options->files.Add(argv[i]);
	}
	return B_OK;
#endif
}


EventOpenKind
EventApp::Classify(const char* root, const entry_ref& ref, entry_ref* target,
	status_t* error)
{
	BEntry entry(&ref, true);
	BPath path;
	status_t status = entry.InitCheck();
	if (status == B_OK && !entry.Exists())
		status = B_ENTRY_NOT_FOUND;
	if (status == B_OK)
		status = entry.GetRef(target);
	if (status == B_OK)
		status = entry.GetPath(&path);
	*error = status;
	if (status != B_OK)
		return kEventOpenMissing;
	if (entry.IsDirectory())
		return kEventOpenFolder;
	return CalImport::IsBelow(root, path.Path())
		? kEventOpenEvent : kEventOpenImport;
}


int64
EventApp::NextFullHour(const CalZone& zone, int64 now)
{
	CalDateTime local = zone.ToLocal(now);
	CalDate date = local.date;
	int32 hour = local.hour + 1;
	if (hour > 23) {
		date = date.AddDays(1);
		hour = 0;
	}
	int64 start = zone.ToUtc(CalDateTime(date, hour));
	// A local hour that a clock change skips or repeats.
	if (start <= now)
		start += 3600;
	return start;
}


status_t
EventApp::RememberCalendar(const char* directory, const char* key)
{
	if (key == NULL || key[0] == '\0')
		return B_BAD_VALUE;
	// A missing file leaves the defaults, which are then written.
	CalSettings settings;
	settings.Load(directory);
	settings.SetDefaultCalendar(key);
	return settings.Save(directory);
}


status_t
EventApp::RememberNoDeleteQuestion(const char* directory)
{
	CalSettings settings;
	settings.Load(directory);
	settings.SetConfirmDeletes(false);
	return settings.Save(directory);
}


void
EventApp::ArgvReceived(int32 argc, char** argv)
{
	// Options count only for the first start; a later launch only opens
	// its files.
	EventOptions later;
	EventOptions* options = fArgvSeen ? &later : &fOptions;
	status_t status = ParseOptions(argc, argv, options);
	if (!fArgvSeen)
		fOptionsStatus = status;

	const char* cwd = NULL;
	BMessage* message = CurrentMessage();
	if (message == NULL || message->FindString("cwd", &cwd) != B_OK)
		cwd = NULL;
	for (int32 i = 0; i < options->files.CountStrings(); i++) {
		fHadFiles = true;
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
				_Problem(text);
			else
				CalLog::Write(kCalLogWarning, "event.app",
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
EventApp::RefsReceived(BMessage* message)
{
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		fHadFiles = true;
		if (fReady)
			_OpenFile(ref);
		else
			fPendingFiles.push_back(ref);
	}
}


void
EventApp::ReadyToRun()
{
	fArgvSeen = true;
	if (fOptionsStatus != B_OK) {
		CalLog::Write(kCalLogError, "event.app", B_BAD_VALUE,
			"invalid options");
		fExitStatus = 2;
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	status_t status = _Setup();
	if (status != B_OK) {
		CalLog::Write(kCalLogError, "event.app", status, "cannot start");
		fExitStatus = 1;
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	fReady = true;
	std::vector<entry_ref> files;
	files.swap(fPendingFiles);
	for (size_t i = 0; i < files.size(); i++)
		_OpenFile(files[i]);
	if (!fHadFiles)
		_NewEvent();
	else if (fOpen == 0)
		PostMessage(B_QUIT_REQUESTED);	// every argument failed
}


void
EventApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_SILENT_RELAUNCH:
			if (fReady)
				_NewEvent();
			break;
		case kMsgClosed:
			_Closed();
			break;
		case kEventWindowMsgCalendarUsed:
		{
			status_t status = RememberCalendar(fSettingsDirectory.Path(),
				message->GetString("key", ""));
			if (status != B_OK && status != B_BAD_VALUE) {
				CalLog::Write(kCalLogWarning, "event.app",
					status, "cannot save the settings");
			}
			break;
		}
		case kEventWindowMsgDeleteConfirmed:
			// Asked once per session, and never again when the user said
			// so (docs/design/calendar-app.md 4.5).
			fAskBeforeDelete = false;
			if (!message->GetBool("ask_again", true)
				&& RememberNoDeleteQuestion(fSettingsDirectory.Path())
					!= B_OK) {
				CalLog::Write(kCalLogWarning, "event.app",
					B_ERROR, "cannot save the settings");
			}
			break;
		case kImportWindowMsgImported:
			// The import window closes itself; there is no view to show.
		case kCalMsgSourcesChanged:
			// The windows read the calendars when they open.
		case B_REPLY:
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


status_t
EventApp::_Setup()
{
	// The settings directories first: the daemon's accounts choose the
	// root. --settings-dir stands for both; otherwise calendar.settings is
	// copied once from the daemon's directory (standalone-calendar.md 3.3).
	BPath daemonSettings;
	if (!fOptions.settingsDir.IsEmpty()) {
		fSettingsDirectory.SetTo(fOptions.settingsDir.String());
		daemonSettings = fSettingsDirectory;
	} else if (CalPaths::SettingsDirectory(&fSettingsDirectory, true) != B_OK
		|| CalDaemonSettingsDirectory(&daemonSettings) != B_OK)
		return B_ENTRY_NOT_FOUND;
	else
		CalSettings::CopyOnce(daemonSettings.Path(), fSettingsDirectory.Path());
	if (fSettingsDirectory.InitCheck() != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (!fOptions.calendarRoot.IsEmpty())
		fRoot.SetTo(fOptions.calendarRoot.String());
	else if (CalChooseRoot(daemonSettings.Path(), &fRoot,
			&fAccountCalendars) != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (fRoot.InitCheck() != B_OK)
		return B_ENTRY_NOT_FOUND;

	fZone = new CalSystemZone();
	fClock = new CalSystemClock();
	fLocale = new CalSystemLocale();

	fSources = new CalSourceModel(fRoot.Path());
	AddHandler(fSources);
	fSources->StartMonitoring(BMessenger(this));

	// cal:io, as in the Calendar (CalendarApp::_Setup) without the drags.
	fIo = new BLooper("cal:io");
	fSyncSink = new CalDaemonNudgeSink(fOptions.daemonSignature.String(),
		BMessenger(fIo));
	fWriter = new CalEventWriter(*fZone, *fClock);
	fNudge = new CalSyncNudge(*fClock, *fSyncSink);
	fUndo = new CalUndoStack(*fWriter);
	fEventIo = new CalEventIo(*fWriter, *fZone, fNudge, fUndo, fClock);
	fIo->AddHandler(fEventIo);
	fIo->Run();
	return B_OK;
}


EventWindowContext
EventApp::_Context()
{
	// The Calendar may have changed them since the last window.
	CalSettings settings;
	settings.Load(fSettingsDirectory.Path());
	EventWindowContext context;
	context.zone = fZone;
	context.locale = fLocale;
	context.sources = fSources;
	context.store = NULL;
	context.io = BMessenger(fEventIo, fIo);
	context.application = BMessenger(this);
	context.defaultCalendar = settings.DefaultCalendar();
	context.confirmDeletes = fAskBeforeDelete && settings.ConfirmDeletes();
	context.accountCalendars = fAccountCalendars;
	return context;
}


BRect
EventApp::_Frame()
{
	font_height height;
	be_plain_font->GetHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	float offset = 20 * (fCascade++ % 8);
	BRect frame(0, 0, ceilf(line * 30), ceilf(line * 24));
	frame.OffsetTo(100 + offset, 80 + offset);
	return frame;
}


void
EventApp::_OpenFile(const entry_ref& ref)
{
	entry_ref target;
	status_t error = B_OK;
	EventOpenKind kind = Classify(fRoot.Path(), ref, &target, &error);
	if (kind == kEventOpenMissing) {
		BString text(B_TRANSLATE("%file% cannot be opened: %error%"));
		text.ReplaceFirst("%file%", ref.name != NULL ? ref.name : "");
		text.ReplaceFirst("%error%", strerror(error));
		_Problem(text);
		return;
	}
	if (kind == kEventOpenFolder) {
		BString text(B_TRANSLATE("%file% is a folder, not a calendar file"));
		text.ReplaceFirst("%file%", target.name);
		_Problem(text);
		return;
	}

	// The window of that file, when one is open, comes forward.
	for (int32 i = 0; BWindow* window = WindowAt(i); i++) {
		EventWindow* event = dynamic_cast<EventWindow*>(window);
		ImportWindow* preview = dynamic_cast<ImportWindow*>(window);
		if ((event == NULL && preview == NULL) || !window->Lock())
			continue;
		bool same = event != NULL
			? kind == kEventOpenEvent && !event->IsNew()
				&& event->Ref() == target
			: kind == kEventOpenImport && preview->Ref() == target;
		if (same)
			window->Activate();
		window->Unlock();
		if (same)
			return;
	}

	BWindow* window;
	if (kind == kEventOpenEvent)
		window = new AppWindow<EventWindow>(_Context(), _Frame(), target);
	else
		window = new AppWindow<ImportWindow>(_Context(), _Frame(), target);
	_Opened();
	window->Show();
}


void
EventApp::_NewEvent()
{
	int64 start = NextFullHour(*fZone, fClock->Now());
	EventWindow* window = new AppWindow<EventWindow>(_Context(), _Frame(),
		start, start + 3600, false);
	_Opened();
	window->Show();
}


// Without a main window, a file that cannot be opened is named in an alert.
void
EventApp::_Problem(const BString& text)
{
	BAlert* alert = new AppWindow<BAlert>(B_TRANSLATE("Event"),
		text.String(), B_TRANSLATE("OK"), (const char*)NULL,
		(const char*)NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	_Opened();
	// Asynchronous; closing it (by its button or otherwise) is kMsgClosed.
	alert->Go((BInvoker*)NULL);
}


void
EventApp::_Opened()
{
	fOpen++;
}


void
EventApp::_Closed()
{
	if (--fOpen <= 0)
		PostMessage(B_QUIT_REQUESTED);
}
