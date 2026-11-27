/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SYNC_RECONCILER_H
#define CAL_SYNC_RECONCILER_H


// Makes the subscription directories match subscriptions.settings
// (standalone-calendar.md 5.3). The directories are the ones below
// <root>/Subscriptions with a CAL:subscription attribute. For every
// subscription of the list:
// - no directory with its id: <DirectoryName(name)> is made (mode 0755,
//   CAL:subscription and CAL:readonly 1) and the id is reported created;
// - a directory with its id under another name: renamed (BEntry::Rename)
//   and reported renamed;
// - a wanted name that is taken by another entry: nothing is made or
//   renamed (a WARNING; an existing directory keeps its old name).
// A directory whose id is not in the list is removed with CalMirror::Remove
// (the mirror's files; the directory too, unless a user's file is in it).
// UI-free; the worker thread only (it renames and deletes what a refresh
// writes).


#include <map>
#include <vector>

#include <String.h>

#include <HaikuCalendar/Subscriptions.h>


struct CalReconcileResult {
	std::map<BString, BString> directories;	// id -> path, for every subscription that has one
	std::vector<BString> created;			// ids
	std::vector<BString> renamed;			// ids
	std::vector<BString> removed;			// ids
};


class CalSyncReconciler {
public:
	// root is the calendar root (~/Calendar). B_OK, or the first error
	// (the rest is still done).
	static	status_t		Reconcile(const char* root,
								const CalSubscriptions& list,
								CalReconcileResult* result);
};


#endif	// CAL_SYNC_RECONCILER_H
