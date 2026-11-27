/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SOURCES_H
#define CAL_SOURCES_H


// The calendars: the directories two levels below the calendar root,
// grouped by account directory (docs/design/calendar-app.md section 3.1).
//
// Only directories count: files directly in the root or in an account
// directory are ignored, and so are entries whose name starts with a dot
// and symbolic links. A directory without PIM:collection_href is a local,
// never-synced calendar and is listed the same way. A directory with
// CAL:readonly is a subscription's read-only mirror (standalone-calendar.md
// 5.1, 5.5): listed, but never offered for writing. An account or
// calendar directory that cannot be opened is skipped and counted
// (CountUnreadable).


#include <map>
#include <vector>

#include <Handler.h>
#include <Locker.h>
#include <Messenger.h>
#include <Node.h>
#include <String.h>
#include <SupportDefs.h>


// Sent to the listener after a rescan that changed the list (no fields).
enum {
	kCalMsgSourcesChanged	= 'CaSc'
};


struct CalSource {
								CalSource();

	BString		key;				// <account directory>/<calendar directory>
	BString		accountName;		// the account directory's name
	BString		calendarName;		// the calendar directory's name
	node_ref	node;
	BString		path;
	BString		collectionHref;		// PIM:collection_href, "" for a local
									// calendar
	int64		lastSync;			// PIM:last_sync, 0 when absent
	bool		readOnly;			// CAL:readonly (CalPimStore::
									// CheckWritable refuses the directory)
	BString		subscriptionId;		// CAL:subscription, "" when absent
	BString		subError;			// CAL:sub_error, "" when absent
	int32		subFailures;		// CAL:sub_failures, 0 when absent: with
									// subError set, a failed refresh; without,
									// a warning (events skipped)
	bool		busy;				// CAL:sub_busy set: a refresh runs
	bool		enabled;			// true unless SetEnabled turned it off
	int32		colourIndex;		// -1: automatic (the settings' choice
									// otherwise, SetColourIndex)

			bool				IsLocal() const;	// no collection href
};


class CalSourceModel : public BHandler {
public:
								CalSourceModel(const char* root);
	virtual						~CalSourceModel();

			const char*			Root() const;

	// Lists the tree again. B_OK, or the error of opening the root (the
	// list is then empty; B_ENTRY_NOT_FOUND when it does not exist).
	// *changed (may be NULL) tells whether the list differs from the
	// previous one. Called by the handler itself on every
	// node monitor message once watching.
			status_t			Rescan(bool* changed = NULL);

	// Sorted by account name, then calendar name. Safe from any thread.
			void				GetSources(std::vector<CalSource>* sources)
									const;
			bool				FindSource(const char* key,
									CalSource* source) const;
			int32				CountUnreadable() const;

	// Kept by key across rescans (a source that disappears and returns
	// keeps them). B_NAME_NOT_FOUND for a key not listed now; no message
	// is sent.
			status_t			SetEnabled(const char* key, bool enabled);
			status_t			SetColourIndex(const char* key,
									int32 colourIndex);

	// Watches the root (or, while it does not exist, its parent), every
	// account directory (B_WATCH_DIRECTORY) and every calendar directory
	// (B_WATCH_ATTR, for PIM:last_sync and the CAL:* markers), rescans on each notification and
	// sends kCalMsgSourcesChanged to listener when the list changed. The
	// handler must be attached to a running looper; StartMonitoring rescans
	// first. Returns the watch_node error, if any (B_BAD_VALUE without a
	// looper).
			status_t			StartMonitoring(const BMessenger& listener);
			void				StopMonitoring();
	// One more messenger that gets kCalMsgSourcesChanged while monitoring
	// (a window that shows subscription state); one that is no longer
	// valid is dropped at the next notification.
			void				AddListener(const BMessenger& listener);

	virtual	void				MessageReceived(BMessage* message);

private:
			status_t			_Scan(std::vector<CalSource>* sources,
									int32* unreadable,
									status_t* watchStatus);
			void				_Watch(const node_ref& node, uint32 flags,
									status_t* watchStatus);

			BString				fRoot;
	mutable	BLocker				fLock;
			std::vector<CalSource> fSources;
			int32				fUnreadable;
			std::map<BString, bool> fEnabled;
			std::map<BString, int32> fColourIndex;
			bool				fWatching;
			std::vector<BMessenger> fListeners;
};


#endif	// CAL_SOURCES_H
