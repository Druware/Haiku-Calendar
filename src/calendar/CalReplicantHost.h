/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_REPLICANT_HOST_H
#define CAL_REPLICANT_HOST_H


// What the Calendar's views need when they are replicants in another team
// (Tracker's Desktop; docs/design/replicants.md sections 3.3 to 3.6): one
// host per team, reference counted, made by the first Acquire and torn down
// by the last Release. It is the looper "cal:replicant" and owns the zone,
// the clock, the locale, a CalSourceModel (a handler of this looper), a
// CalEventStore over the calendar root's volume and a private, read-only
// CalSettings. It never writes a file and never makes the root or a
// calendar, so it works with the Calendar closed and shows nothing when
// there is no root.
//
// The views (desktop style) take Context() and post their requests to
// Messenger(): kCalMsgOpenEvent (the host adds the event's "ref") and
// kCalMsgShowDate go to the Calendar with BRoster::Launch, which starts it
// or hands the message to the running one; B_ABOUT_REQUESTED shows the
// About window. ViewChanged and ViewGone tell the host the range a view
// shows; the store holds their union.
//
// The calendars shown and their colours are the Calendar's: the host
// watches the settings directory and applies calendar.settings again
// whenever the file is replaced (the Calendar saves it on every tick and
// colour change), and on every change of the calendar list. Applying ends
// in CalEventStore::SetHiddenSources, whose kCalMsgEventsChanged makes
// every view read its events and colours again. The locale is compared
// with a new CalSystemLocale on each minute tick (B_LOCALE_CHANGED reaches
// applications only); a changed one replaces it the same way, the old
// object being kept until the host goes (views may still read it).
//
// Threads. Acquire, Release, ViewChanged and ViewGone are called on the
// view's window thread and never block on another team: the first scan,
// the settings and every launch run on this looper. The last Release
// quits this looper and the store's and waits for both, so no thread of
// this image runs once it returns (the shelf unloads the image after
// deleting the last replicant).


#include <map>
#include <set>
#include <vector>

#include <Looper.h>
#include <Messenger.h>
#include <String.h>

#include "ViewInterface.h"
#include "model/CalSettings.h"


class BMessageRunner;
class CalQuerySource;


// What a host is made of. Every field left empty or NULL takes the system
// default given after it; the tests replace them (SetConfig).
struct CalReplicantHostConfig {
								CalReplicantHostConfig();

	BString		root;				// CalPaths::LocalRoot
	BString		settingsDirectory;	// CalPaths::SettingsDirectory, not
									// created
	// A CalBQuerySource on the root's volume (its parent's while it does
	// not exist).
	CalQuerySource*	(*makeSource)(const char* root);
	CalClock*	(*makeClock)();		// CalSystemClock
	CalZone*	(*makeZone)();		// CalSystemZone
	CalLocale*	(*makeLocale)();	// CalSystemLocale, also for the poll
	// BRoster::Launch of be_roster. B_OK and B_ALREADY_RUNNING are a
	// success.
	status_t	(*launch)(const char* signature, BMessage* message);
};


class CalReplicantHost : public BLooper {
public:
	// The host of this team, made and run by the first call; NULL when it
	// cannot be made (no root path, no volume).
	static	CalReplicantHost*	Acquire();
	// Ends one Acquire; the last one tears the host down and waits for its
	// threads.
	static	void				Release();
	// The configuration of the next host made (tests; no host may exist).
	static	void				SetConfig(const CalReplicantHostConfig& config);

			CalContext*			Context() { return &fContext; }
			BMessenger			Messenger() const;

	// The range a view shows now (CalView::GetVisibleRange), at attach and
	// whenever it changes; ViewGone forgets it. Any thread.
			void				ViewChanged(const CalView* view);
			void				ViewGone(const CalView* view);

	virtual	void				MessageReceived(BMessage* message);

	// The minute tick (sent by the host's own runner; public for tests).
	static	const uint32		kMsgTick = 'crTk';

private:
								CalReplicantHost(
									const CalReplicantHostConfig& config,
									const char* root, const char* settings,
									CalQuerySource* source);
	virtual						~CalReplicantHost();

			void				_Start();
			void				_LoadSettings();
			void				_Apply();
			void				_PollLocale();
			void				_UpdateRange();
			void				_Launch(BMessage* message);

			CalReplicantHostConfig fConfig;
			BString				fSettingsDirectory;
			bool				fWatching;
			CalZone*			fZone;
			CalClock*			fClock;
			CalLocale*			fLocale;
			std::vector<CalLocale*> fOldLocales;
			CalSourceModel*		fSources;
			CalEventStore*		fStore;
			CalSettings			fSettings;
			CalContext			fContext;
			BMessageRunner*		fTicker;
			// The ranges of the views, by view (never dereferenced).
			std::map<const void*, std::pair<int64, int64> > fRanges;
};


#endif	// CAL_REPLICANT_HOST_H
