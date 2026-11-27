/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalSources.h"

#include <algorithm>

#include <Autolock.h>
#include <Directory.h>
#include <Entry.h>
#include <Looper.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <TypeConstants.h>
#include <fs_attr.h>

#include <HaikuCalendar/PimFiles.h>


namespace {


bool
source_before(const CalSource& a, const CalSource& b)
{
	int compare = a.accountName.ICompare(b.accountName);
	if (compare == 0)
		compare = a.accountName.Compare(b.accountName);
	if (compare != 0)
		return compare < 0;
	compare = a.calendarName.ICompare(b.calendarName);
	if (compare == 0)
		compare = a.calendarName.Compare(b.calendarName);
	return compare < 0;
}


bool
same_listing(const std::vector<CalSource>& a,
	const std::vector<CalSource>& b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); i++) {
		if (a[i].key != b[i].key || a[i].node != b[i].node
			|| a[i].path != b[i].path
			|| a[i].collectionHref != b[i].collectionHref
			|| a[i].lastSync != b[i].lastSync
			|| a[i].readOnly != b[i].readOnly
			|| a[i].subscriptionId != b[i].subscriptionId
			|| a[i].subError != b[i].subError
			|| a[i].subFailures != b[i].subFailures
			|| a[i].busy != b[i].busy)
			return false;
	}
	return true;
}


// The directory entries worth listing: directories that are not hidden.
bool
listed_directory(BEntry& entry, BString* name)
{
	char leaf[B_FILE_NAME_LENGTH];
	if (entry.GetName(leaf) != B_OK || leaf[0] == '.')
		return false;
	if (!entry.IsDirectory())
		return false;
	name->SetTo(leaf);
	return true;
}


// A string attribute of node into *value; "" when absent, of another type
// or unreadable.
void
read_string_attribute(BNode& node, const char* name, BString* value)
{
	attr_info info;
	if (node.GetAttrInfo(name, &info) != B_OK || info.type != B_STRING_TYPE
		|| node.ReadAttrString(name, value) != B_OK)
		value->Truncate(0);
}


}	// namespace


// #pragma mark - CalSource


CalSource::CalSource()
	:
	lastSync(0),
	readOnly(false),
	subFailures(0),
	busy(false),
	enabled(true),
	colourIndex(-1)
{
}


bool
CalSource::IsLocal() const
{
	return collectionHref.IsEmpty();
}


// #pragma mark - CalSourceModel


CalSourceModel::CalSourceModel(const char* root)
	:
	BHandler("cal:sources"),
	fRoot(root),
	fLock("cal:sources"),
	fUnreadable(0),
	fWatching(false)
{
}


CalSourceModel::~CalSourceModel()
{
	if (fWatching)
		stop_watching(this);
}


const char*
CalSourceModel::Root() const
{
	return fRoot.String();
}


status_t
CalSourceModel::Rescan(bool* changed)
{
	BAutolock _(fLock);
	std::vector<CalSource> sources;
	int32 unreadable = 0;
	status_t watchStatus = B_OK;
	status_t status = _Scan(&sources, &unreadable,
		fWatching ? &watchStatus : NULL);
	std::sort(sources.begin(), sources.end(), source_before);

	for (size_t i = 0; i < sources.size(); i++) {
		std::map<BString, bool>::const_iterator enabled
			= fEnabled.find(sources[i].key);
		if (enabled != fEnabled.end())
			sources[i].enabled = enabled->second;
		std::map<BString, int32>::const_iterator colour
			= fColourIndex.find(sources[i].key);
		if (colour != fColourIndex.end())
			sources[i].colourIndex = colour->second;
	}
	bool differs = !same_listing(fSources, sources);
	fSources.swap(sources);
	fUnreadable = unreadable;
	if (changed != NULL)
		*changed = differs;
	return status == B_OK ? watchStatus : status;
}


void
CalSourceModel::GetSources(std::vector<CalSource>* sources) const
{
	BAutolock _(fLock);
	*sources = fSources;
}


bool
CalSourceModel::FindSource(const char* key, CalSource* source) const
{
	BAutolock _(fLock);
	for (size_t i = 0; i < fSources.size(); i++) {
		if (fSources[i].key == key) {
			if (source != NULL)
				*source = fSources[i];
			return true;
		}
	}
	return false;
}


int32
CalSourceModel::CountUnreadable() const
{
	BAutolock _(fLock);
	return fUnreadable;
}


status_t
CalSourceModel::SetEnabled(const char* key, bool enabled)
{
	BAutolock _(fLock);
	for (size_t i = 0; i < fSources.size(); i++) {
		if (fSources[i].key == key) {
			fSources[i].enabled = enabled;
			fEnabled[key] = enabled;
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


status_t
CalSourceModel::SetColourIndex(const char* key, int32 colourIndex)
{
	BAutolock _(fLock);
	for (size_t i = 0; i < fSources.size(); i++) {
		if (fSources[i].key == key) {
			fSources[i].colourIndex = colourIndex;
			fColourIndex[key] = colourIndex;
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


status_t
CalSourceModel::StartMonitoring(const BMessenger& listener)
{
	if (Looper() == NULL)
		return B_BAD_VALUE;
	{
		BAutolock _(fLock);
		fListeners.assign(1, listener);
		fWatching = true;
	}
	status_t status = Rescan();
	// The root missing is a state the watch covers (its parent is watched),
	// not a failure to watch.
	return status == B_ENTRY_NOT_FOUND ? B_OK : status;
}


void
CalSourceModel::StopMonitoring()
{
	BAutolock _(fLock);
	if (fWatching)
		stop_watching(this);
	fWatching = false;
	fListeners.clear();
}


void
CalSourceModel::AddListener(const BMessenger& listener)
{
	BAutolock _(fLock);
	fListeners.push_back(listener);
}


void
CalSourceModel::MessageReceived(BMessage* message)
{
	if (message->what != B_NODE_MONITOR) {
		BHandler::MessageReceived(message);
		return;
	}
	std::vector<BMessenger> listeners;
	{
		BAutolock _(fLock);
		if (!fWatching)
			return;
		// The first is the StartMonitoring one; it stays.
		for (size_t i = fListeners.size(); i-- > 1;) {
			if (!fListeners[i].IsValid())
				fListeners.erase(fListeners.begin() + i);
		}
		listeners = fListeners;
	}
	bool changed = false;
	Rescan(&changed);
	for (size_t i = 0; changed && i < listeners.size(); i++) {
		if (listeners[i].IsValid())
			listeners[i].SendMessage(kCalMsgSourcesChanged);
	}
}


// Each directory is watched before it is listed, so that an entry made
// while the tree is read is either listed or announced.
status_t
CalSourceModel::_Scan(std::vector<CalSource>* sources, int32* unreadable,
	status_t* watchStatus)
{
	if (watchStatus != NULL)
		stop_watching(this);

	BDirectory root(fRoot.String());
	status_t status = root.InitCheck();
	if (status != B_OK) {
		// Watch the parent so that the root's creation is seen.
		BPath path(fRoot.String());
		BPath parent;
		node_ref parentRef;
		if (watchStatus != NULL && path.InitCheck() == B_OK
			&& path.GetParent(&parent) == B_OK
			&& BNode(parent.Path()).GetNodeRef(&parentRef) == B_OK)
			_Watch(parentRef, B_WATCH_DIRECTORY, watchStatus);
		return status;
	}
	node_ref rootRef;
	if (watchStatus != NULL && root.GetNodeRef(&rootRef) == B_OK)
		_Watch(rootRef, B_WATCH_DIRECTORY, watchStatus);

	BEntry accountEntry;
	while (root.GetNextEntry(&accountEntry, false) == B_OK) {
		BString accountName;
		if (!listed_directory(accountEntry, &accountName))
			continue;
		BDirectory account(&accountEntry);
		node_ref accountRef;
		if (account.InitCheck() != B_OK
			|| account.GetNodeRef(&accountRef) != B_OK) {
			(*unreadable)++;
			continue;
		}
		if (watchStatus != NULL)
			_Watch(accountRef, B_WATCH_DIRECTORY, watchStatus);

		BEntry calendarEntry;
		while (account.GetNextEntry(&calendarEntry, false) == B_OK) {
			BString calendarName;
			if (!listed_directory(calendarEntry, &calendarName))
				continue;
			BDirectory calendar(&calendarEntry);
			BPath path;
			CalSource source;
			if (calendar.InitCheck() != B_OK
				|| calendar.GetNodeRef(&source.node) != B_OK
				|| calendarEntry.GetPath(&path) != B_OK) {
				(*unreadable)++;
				continue;
			}
			if (watchStatus != NULL)
				_Watch(source.node, B_WATCH_ATTR, watchStatus);
			source.key << accountName << "/" << calendarName;
			source.accountName = accountName;
			source.calendarName = calendarName;
			source.path = path.Path();
			attr_info info;
			read_string_attribute(calendar, CAL_ATTR_PIM_COLLECTION_HREF,
				&source.collectionHref);
			int64 lastSync;
			if (calendar.GetAttrInfo(CAL_ATTR_PIM_LAST_SYNC, &info) == B_OK
				&& info.type == B_INT64_TYPE && info.size == sizeof(lastSync)
				&& calendar.ReadAttr(CAL_ATTR_PIM_LAST_SYNC, B_INT64_TYPE, 0,
					&lastSync, sizeof(lastSync)) == (ssize_t)sizeof(lastSync))
				source.lastSync = lastSync;
			source.readOnly
				= CalPimStore::CheckWritable(calendar) == B_NOT_ALLOWED;
			read_string_attribute(calendar, CAL_ATTR_SUBSCRIPTION,
				&source.subscriptionId);
			read_string_attribute(calendar, CAL_ATTR_SUB_ERROR,
				&source.subError);
			int32 failures;
			if (calendar.GetAttrInfo(CAL_ATTR_SUB_FAILURES, &info) == B_OK
				&& info.type == B_INT32_TYPE && info.size == sizeof(failures)
				&& calendar.ReadAttr(CAL_ATTR_SUB_FAILURES, B_INT32_TYPE, 0,
					&failures, sizeof(failures)) == (ssize_t)sizeof(failures))
				source.subFailures = failures;
			int32 busy;
			source.busy = calendar.GetAttrInfo(CAL_ATTR_SUB_BUSY, &info)
					== B_OK && info.type == B_INT32_TYPE
				&& info.size == sizeof(busy)
				&& calendar.ReadAttr(CAL_ATTR_SUB_BUSY, B_INT32_TYPE, 0, &busy,
					sizeof(busy)) == (ssize_t)sizeof(busy)
				&& busy != 0;
			sources->push_back(source);
		}
	}
	return B_OK;
}


void
CalSourceModel::_Watch(const node_ref& node, uint32 flags,
	status_t* watchStatus)
{
	status_t status = watch_node(&node, flags, this);
	if (status != B_OK && *watchStatus == B_OK)
		*watchStatus = status;
}
