/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "Reconciler.h"

#include <errno.h>
#include <sys/stat.h>

#include <Directory.h>
#include <Entry.h>
#include <Node.h>
#include <Path.h>

#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/PimFiles.h>

#include "Mirror.h"


namespace {


const char* const kComponent = "sync.app";
const char* const kAccountName = "Subscriptions";


BString
read_id(const char* path)
{
	BNode node(path);
	char id[128];
	ssize_t bytes = node.InitCheck() == B_OK
		? node.ReadAttr(CAL_ATTR_SUBSCRIPTION, B_STRING_TYPE, 0, id,
			sizeof(id) - 1) : -1;
	if (bytes <= 0)
		return BString();
	id[bytes] = '\0';
	return BString(id);
}


status_t
make_directory(const char* path, const BString& id)
{
	if (mkdir(path, 0755) != 0)
		return errno;
	BNode node(path);
	int32 readOnly = 1;
	status_t status = node.InitCheck();
	if (status == B_OK) {
		ssize_t bytes = node.WriteAttr(CAL_ATTR_SUBSCRIPTION, B_STRING_TYPE,
			0, id.String(), id.Length() + 1);
		if (bytes >= 0)
			bytes = node.WriteAttr(CAL_ATTR_READONLY, B_INT32_TYPE, 0,
				&readOnly, sizeof(readOnly));
		if (bytes < 0)
			status = (status_t)bytes;
	}
	return status;
}


}	// namespace


/*static*/ status_t
CalSyncReconciler::Reconcile(const char* root, const CalSubscriptions& list,
	CalReconcileResult* result)
{
	*result = CalReconcileResult();
	BPath account(root, kAccountName);
	status_t status = account.InitCheck();
	if (status != B_OK)
		return status;
	if (list.Count() > 0) {
		status = create_directory(account.Path(), 0755);
		if (status != B_OK) {
			CalLog::Write(kCalLogError, kComponent, status,
				"the subscriptions folder cannot be made");
			return status;
		}
	}

	// id -> leaf of the existing directories (the first by name order of
	// the listing wins; another one with the same id is left alone).
	std::map<BString, BString> existing;
	BDirectory directory(account.Path());
	BEntry entry;
	while (directory.InitCheck() == B_OK
		&& directory.GetNextEntry(&entry, false) == B_OK) {
		char leaf[B_FILE_NAME_LENGTH];
		BPath path;
		if (!entry.IsDirectory() || entry.GetName(leaf) != B_OK
			|| entry.GetPath(&path) != B_OK)
			continue;
		BString id = read_id(path.Path());
		if (!id.IsEmpty() && existing.count(id) == 0)
			existing[id] = leaf;
	}

	status_t firstError = B_OK;
	for (int32 i = 0; i < list.Count(); i++) {
		const CalSubscription* subscription = list.At(i);
		BString wanted = CalSubscriptions::DirectoryName(
			subscription->name.String());
		BPath target(account.Path(), wanted.String());
		std::map<BString, BString>::iterator found
			= existing.find(subscription->id);
		if (found != existing.end() && found->second == wanted) {
			result->directories[subscription->id] = target.Path();
			continue;
		}
		BEntry taken(target.Path());
		if (taken.Exists()) {
			// Someone else's entry has the name: keep what there is.
			CalLog::Write(kCalLogWarning, kComponent, B_FILE_EXISTS,
				"subscription %s: its folder name is taken",
				subscription->id.String());
			if (found != existing.end()) {
				BPath old(account.Path(), found->second.String());
				result->directories[subscription->id] = old.Path();
			}
			continue;
		}
		if (found != existing.end()) {
			BPath old(account.Path(), found->second.String());
			BEntry from(old.Path());
			status = from.Rename(target.Path());
			if (status == B_OK) {
				result->directories[subscription->id] = target.Path();
				result->renamed.push_back(subscription->id);
				CalLog::Write(kCalLogInfo, kComponent, B_OK,
					"subscription %s: folder renamed",
					subscription->id.String());
			} else {
				result->directories[subscription->id] = old.Path();
				CalLog::Write(kCalLogError, kComponent, status,
					"subscription %s: the folder cannot be renamed",
					subscription->id.String());
			}
		} else {
			status = make_directory(target.Path(), subscription->id);
			if (status == B_OK) {
				result->directories[subscription->id] = target.Path();
				result->created.push_back(subscription->id);
				CalLog::Write(kCalLogInfo, kComponent, B_OK,
					"subscription %s: folder made",
					subscription->id.String());
			} else {
				CalLog::Write(kCalLogError, kComponent, status,
					"subscription %s: the folder cannot be made",
					subscription->id.String());
			}
		}
		if (status != B_OK && firstError == B_OK)
			firstError = status;
	}

	for (std::map<BString, BString>::iterator it = existing.begin();
			it != existing.end(); it++) {
		if (list.FindById(it->first.String()) != NULL)
			continue;
		BPath path(account.Path(), it->second.String());
		status = CalMirror::Remove(path.Path());
		result->removed.push_back(it->first);
		if (status == B_OK) {
			CalLog::Write(kCalLogInfo, kComponent, B_OK,
				"subscription %s: removed", it->first.String());
		} else {
			CalLog::Write(kCalLogError, kComponent, status,
				"subscription %s: the mirror cannot be removed",
				it->first.String());
			if (firstError == B_OK)
				firstError = status;
		}
	}
	return firstError;
}
