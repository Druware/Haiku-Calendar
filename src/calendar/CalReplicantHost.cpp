/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalReplicantHost.h"

#include <string.h>

#include <algorithm>
#include <new>

#include <Alert.h>
#include <Autolock.h>
#include <Catalog.h>
#include <Entry.h>
#include <Locker.h>
#include <MessageRunner.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <Roster.h>

#include <HaikuCalendar/BuildConfig.h>
#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/Paths.h>

#include "model/CalClock.h"
#include "model/CalEvent.h"
#include "model/CalEventStore.h"
#include "model/CalLocale.h"
#include "model/CalQuery.h"
#include "model/CalSources.h"
#include "model/CalTime.h"
#include "ui/CalReplicant.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Replicant"


namespace {


enum {
	kMsgStart	= 'crSt',
	kMsgRange	= 'crRa',
	kMsgGone	= 'crGo'
};

const bigtime_t kTickInterval = 60000000;

BLocker sLock("cal:replicant host");
CalReplicantHost* sHost = NULL;
int32 sCount = 0;
CalReplicantHostConfig sConfig;


CalQuerySource*
default_source(const char* root)
{
	dev_t device;
	status_t status = CalBQuerySource::DeviceOf(root, &device);
	if (status != B_OK) {
		BPath parent;
		if (BPath(root).GetParent(&parent) == B_OK)
			status = CalBQuerySource::DeviceOf(parent.Path(), &device);
	}
	return status == B_OK ? new(std::nothrow) CalBQuerySource(device) : NULL;
}


CalLocale*
make_locale(const CalReplicantHostConfig& config)
{
	return config.makeLocale != NULL ? config.makeLocale()
		: new CalSystemLocale();
}


// What a view draws with: the names, the first weekday and the formats.
bool
same_locale(const CalLocale& a, const CalLocale& b)
{
	CalDate sample(2026, 11, 10);
	return a.FirstWeekday() == b.FirstWeekday()
		&& a.Use24HourClock() == b.Use24HourClock()
		&& a.DayBeforeMonth() == b.DayBeforeMonth()
		&& a.MonthName(11, CAL_NAME_FULL) == b.MonthName(11, CAL_NAME_FULL)
		&& a.WeekdayName(2, CAL_NAME_ABBREVIATED)
			== b.WeekdayName(2, CAL_NAME_ABBREVIATED)
		&& a.FormatDate(sample, CAL_DATE_LONG)
			== b.FormatDate(sample, CAL_DATE_LONG)
		&& a.FormatTime(13, 5) == b.FormatTime(13, 5);
}


}	// namespace


CalReplicantHostConfig::CalReplicantHostConfig()
	:
	makeSource(NULL),
	makeClock(NULL),
	makeZone(NULL),
	makeLocale(NULL),
	launch(NULL)
{
}


/*static*/ CalReplicantHost*
CalReplicantHost::Acquire()
{
	BAutolock _(sLock);
	if (sHost == NULL) {
		BPath root;
		BPath settings;
		status_t status = sConfig.root.IsEmpty()
			? CalPaths::LocalRoot(&root) : root.SetTo(sConfig.root.String());
		if (status == B_OK) {
			status = sConfig.settingsDirectory.IsEmpty()
				? CalPaths::SettingsDirectory(&settings, false)
				: settings.SetTo(sConfig.settingsDirectory.String());
		}
		if (status != B_OK) {
			CalLog::Write(kCalLogWarning, "calendar.replicant", status,
				"no calendar root or settings directory");
			return NULL;
		}
		CalQuerySource* source = sConfig.makeSource != NULL
			? sConfig.makeSource(root.Path()) : default_source(root.Path());
		if (source == NULL) {
			CalLog::Write(kCalLogWarning, "calendar.replicant", B_ERROR,
				"no volume for the calendar root");
			return NULL;
		}
		sHost = new CalReplicantHost(sConfig, root.Path(), settings.Path(),
			source);
		sHost->Run();
		sHost->PostMessage(kMsgStart);
	}
	sCount++;
	return sHost;
}


/*static*/ void
CalReplicantHost::Release()
{
	BAutolock _(sLock);
	if (sCount == 0 || --sCount > 0)
		return;
	CalReplicantHost* host = sHost;
	sHost = NULL;
	// Quit from another thread waits for the looper's thread; the
	// destructor (on that thread) quits the store and waits for it too.
	if (host->Lock())
		host->Quit();
}


/*static*/ void
CalReplicantHost::SetConfig(const CalReplicantHostConfig& config)
{
	BAutolock _(sLock);
	sConfig = config;
}


BMessenger
CalReplicantHost::Messenger() const
{
	return BMessenger(this);
}


void
CalReplicantHost::ViewChanged(const CalView* view)
{
	int64 from;
	int64 to;
	view->GetVisibleRange(&from, &to);
	BMessage message(kMsgRange);
	message.AddPointer("view", view);
	message.AddInt64(kCalFieldFrom, from);
	message.AddInt64(kCalFieldTo, to);
	PostMessage(&message);
}


void
CalReplicantHost::ViewGone(const CalView* view)
{
	BMessage message(kMsgGone);
	message.AddPointer("view", view);
	PostMessage(&message);
}


void
CalReplicantHost::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgStart:
			_Start();
			break;
		case kMsgRange:
		case kMsgGone:
		{
			const void* view = NULL;
			if (message->FindPointer("view", (void**)&view) != B_OK)
				break;
			if (message->what == kMsgGone)
				fRanges.erase(view);
			else {
				fRanges[view] = std::make_pair(
					message->GetInt64(kCalFieldFrom, 0),
					message->GetInt64(kCalFieldTo, 0));
			}
			_UpdateRange();
			break;
		}
		case B_NODE_MONITOR:
		{
			// The settings directory: the file replaced, or removed (no
			// name).
			const char* name = message->GetString("name", NULL);
			if (name == NULL || strcmp(name, CalSettings::kFileName) == 0)
				_LoadSettings();
			break;
		}
		case kCalMsgSourcesChanged:
			_Apply();
			break;
		case kMsgTick:
			_PollLocale();
			break;
		case kCalMsgOpenEvent:
		{
			BMessage request(*message);
			const char* uid = NULL;
			entry_ref ref;
			if (request.FindRef("ref", &ref) != B_OK
				&& request.FindString(kCalFieldUid, &uid) == B_OK) {
				int64 recurrenceId;
				CalKey key = request.FindInt64(kCalFieldRecurrenceId,
						&recurrenceId) == B_OK
					? CalKey(uid, recurrenceId) : CalKey(uid);
				CalEvent event;
				if (fStore->FindEvent(key, &event))
					request.AddRef("ref", &event.ref);
			}
			_Launch(&request);
			break;
		}
		case kCalMsgShowDate:
			_Launch(message);
			break;
		case B_ABOUT_REQUESTED:
			CalShowAbout();
			break;
		default:
			BLooper::MessageReceived(message);
			break;
	}
}


// #pragma mark - private


CalReplicantHost::CalReplicantHost(const CalReplicantHostConfig& config,
	const char* root, const char* settings, CalQuerySource* source)
	:
	BLooper("cal:replicant"),
	fConfig(config),
	fSettingsDirectory(settings),
	fWatching(false),
	fTicker(NULL)
{
	fZone = config.makeZone != NULL ? config.makeZone() : new CalSystemZone();
	fClock = config.makeClock != NULL ? config.makeClock()
		: new CalSystemClock();
	fLocale = make_locale(config);
	fStore = new CalEventStore(source, root, fZone);
	fStore->Run();
	fSources = new CalSourceModel(root);
	AddHandler(fSources);

	fContext.store = fStore;
	fContext.zone = fZone;
	fContext.locale = fLocale;
	fContext.clock = fClock;
	fContext.sources = fSources;
}


CalReplicantHost::~CalReplicantHost()
{
	delete fTicker;
	if (fWatching)
		stop_watching(BMessenger(this));
	fSources->StopMonitoring();
	RemoveHandler(fSources);
	delete fSources;
	if (fStore->Lock())
		fStore->Quit();
	delete fLocale;
	for (size_t i = 0; i < fOldLocales.size(); i++)
		delete fOldLocales[i];
	delete fClock;
	delete fZone;
}


void
CalReplicantHost::_Start()
{
	fSources->StartMonitoring(BMessenger(this));
	// shortcut: a settings directory that does not exist yet (the Calendar
	// never ran) is not watched; the replicant then shows every calendar
	// until Tracker restarts. Watch its parent if that matters.
	node_ref node;
	if (BEntry(fSettingsDirectory.String()).GetNodeRef(&node) == B_OK)
		fWatching = watch_node(&node, B_WATCH_DIRECTORY,
			BMessenger(this)) == B_OK;
	_LoadSettings();
	BMessage tick(kMsgTick);
	fTicker = new(std::nothrow) BMessageRunner(BMessenger(this), &tick,
		kTickInterval);
}


void
CalReplicantHost::_LoadSettings()
{
	// A missing or unreadable file means the defaults: every calendar
	// shown in its automatic colour.
	fSettings.Load(fSettingsDirectory.String());
	_Apply();
}


// MainWindow::_ReloadSources and _UpdateHidden, from the private settings.
void
CalReplicantHost::_Apply()
{
	std::vector<CalSource> sources;
	fSources->GetSources(&sources);
	std::set<BString> hidden;
	for (size_t i = 0; i < sources.size(); i++) {
		const char* key = sources[i].key.String();
		fSources->SetEnabled(key, fSettings.IsEnabled(key));
		fSources->SetColourIndex(key, fSettings.HasColourOverride(key)
			? fSettings.ColourIndex(key) : -1);
		if (!fSettings.IsEnabled(key))
			hidden.insert(sources[i].key);
	}
	// Also when the set is the same: its notification makes the views
	// read the colours again.
	fStore->SetHiddenSources(hidden);
}


void
CalReplicantHost::_PollLocale()
{
	CalLocale* fresh = make_locale(fConfig);
	if (fresh == NULL || same_locale(*fresh, *fLocale)) {
		delete fresh;
		return;
	}
	// The views may be reading the old one on their own thread.
	fOldLocales.push_back(fLocale);
	fLocale = fresh;
	fContext.locale = fresh;
	_Apply();
}


void
CalReplicantHost::_UpdateRange()
{
	int64 from = 0;
	int64 to = 0;
	for (std::map<const void*, std::pair<int64, int64> >::const_iterator
			i = fRanges.begin(); i != fRanges.end(); i++) {
		if (i->second.second <= i->second.first)
			continue;
		if (to <= from) {
			from = i->second.first;
			to = i->second.second;
		} else {
			from = std::min(from, i->second.first);
			to = std::max(to, i->second.second);
		}
	}
	if (to > from)
		fStore->SetVisibleRange(from, to);
}


void
CalReplicantHost::_Launch(BMessage* message)
{
	status_t status = fConfig.launch != NULL
		? fConfig.launch(kCalCalendarSignature, message)
		: be_roster->Launch(kCalCalendarSignature, message);
	if (status == B_OK || status == B_ALREADY_RUNNING)
		return;
	CalLog::Write(kCalLogWarning, "calendar.replicant", status,
		"the Calendar could not be started");
	BAlert* alert = new BAlert(B_TRANSLATE("Calendar"),
		B_TRANSLATE("The Calendar could not be started."),
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}
