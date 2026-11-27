/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "Mirror.h"

#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Message.h>
#include <Node.h>
#include <Path.h>
#include <fs_attr.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/PimFiles.h>
#include <HaikuCalendar/PimTypes.h>
#include <HaikuCalendar/Recurrence.h>


const CalICalLimits CalMirror::kFeedLimits = { 16 * 1024 * 1024, 400000 };
const char* const CalMirror::kTag = "sync";


namespace {


const char* const kComponent = "sync.mirror";
const char* const kExtension = ".ics";
const size_t kMaxErrorBytes = 200;
const size_t kMaxStateString = 4096;
const size_t kKeptReasons = 3;
const int64 kDay = 86400;
// The expansion window around the refresh (standalone-calendar.md 5.6).
const int64 kWindowBefore = 30 * kDay;
const int64 kWindowAfter = 400 * kDay;
// Of the occurrence files of one refresh, held in memory until the apply:
// a series over it is written as a single master.
const size_t kMaxOccurrenceBytes = 64 * 1024 * 1024;


// One event of the feed, ready to be written.
struct Item {
	std::string		key;
	BString			content;
	BMessage		attributes;
	int64			start = 0;
	BString			summary;
};


// One file of the mirror (CAL:readonly 1).
struct MirrorFile {
	BString			name;
	std::string		key;
};


std::string
item_key(const BString& uid, bool hasRecurrenceId, int64 recurrenceId)
{
	std::string key(uid.String(), uid.Length());
	key += '\n';
	if (hasRecurrenceId)
		key += std::to_string(recurrenceId);
	return key;
}


BString
child_path(const char* directory, const char* name)
{
	BString path(directory);
	if (!path.EndsWith("/"))
		path << "/";
	path << name;
	return path;
}


BString
cut_utf8(const BString& text, size_t limit)
{
	if ((size_t)text.Length() <= limit)
		return text;
	BString result(text);
	int32 length = (int32)limit;
	while (length > 0 && ((uint8)result.ByteAt(length) & 0xc0) == 0x80)
		length--;
	result.Truncate(length);
	return result;
}


status_t
write_attr(BNode& node, const char* name, type_code type, const void* data,
	size_t size)
{
	ssize_t bytes = node.WriteAttr(name, type, 0, data, size);
	return bytes < 0 ? (status_t)bytes : B_OK;
}


status_t
write_string(BNode& node, const char* name, const BString& value)
{
	return write_attr(node, name, B_STRING_TYPE, value.String(),
		value.Length() + 1);
}


status_t
write_int32(BNode& node, const char* name, int32 value)
{
	return write_attr(node, name, B_INT32_TYPE, &value, sizeof(value));
}


status_t
write_int64(BNode& node, const char* name, int64 value)
{
	return write_attr(node, name, B_INT64_TYPE, &value, sizeof(value));
}


status_t
remove_attr(BNode& node, const char* name)
{
	status_t status = node.RemoveAttr(name);
	return status == B_ENTRY_NOT_FOUND ? B_OK : status;
}


// The raw value of an attribute of at most limit bytes; false when it is
// absent, larger or unreadable.
bool
read_raw(BNode& node, const char* name, type_code* type, std::string* data,
	size_t limit)
{
	attr_info info;
	if (node.GetAttrInfo(name, &info) != B_OK || info.size < 0
		|| (size_t)info.size > limit)
		return false;
	data->assign(info.size, '\0');
	if (info.size > 0 && node.ReadAttr(name, info.type, 0, &(*data)[0],
			info.size) != (ssize_t)info.size)
		return false;
	*type = info.type;
	return true;
}


// A string attribute; "" when absent or not a string.
BString
read_string(BNode& node, const char* name)
{
	type_code type;
	std::string data;
	if (!read_raw(node, name, &type, &data, kMaxStateString + 1)
		|| type != B_STRING_TYPE)
		return BString();
	return BString(data.c_str());
}


template<typename T>
bool
read_fixed(BNode& node, const char* name, type_code wanted, T* value)
{
	type_code type;
	std::string data;
	if (!read_raw(node, name, &type, &data, sizeof(T)) || type != wanted
		|| data.size() != sizeof(T))
		return false;
	memcpy(value, data.data(), sizeof(T));
	return true;
}


// An attribute of the request as WriteFile stores it (indexed strings
// capped, strings with their NUL); false when the request lacks it.
bool
encoded(const BMessage& attributes, const char* name, type_code* type,
	std::string* data)
{
	int32 count;
	if (attributes.GetInfo(name, type, &count) != B_OK)
		return false;
	switch (*type) {
		case B_STRING_TYPE:
		{
			BString value(attributes.FindString(name));
			if (CalPimIsIndexedString(name))
				value = CalPimCapIndexedString(value.String());
			data->assign(value.String(), value.Length() + 1);
			return true;
		}
		case B_INT32_TYPE:
		{
			int32 value = attributes.FindInt32(name);
			data->assign((const char*)&value, sizeof(value));
			return true;
		}
		case B_INT64_TYPE:
		{
			int64 value = attributes.FindInt64(name);
			data->assign((const char*)&value, sizeof(value));
			return true;
		}
		case B_BOOL_TYPE:
		{
			char value = attributes.FindBool(name) ? 1 : 0;
			data->assign(&value, 1);
			return true;
		}
	}
	return false;
}


bool
same_attribute(BNode& node, const char* name, const BMessage& attributes)
{
	type_code wantedType;
	std::string wanted;
	if (!encoded(attributes, name, &wantedType, &wanted)) {
		attr_info info;
		return node.GetAttrInfo(name, &info) == B_ENTRY_NOT_FOUND;
	}
	type_code type;
	std::string data;
	return read_raw(node, name, &type, &data, wanted.size())
		&& type == wantedType && data == wanted;
}


// The file at path has item's content and CAL:* attributes.
bool
same_file(const BString& path, const Item& item)
{
	BFile file(path.String(), B_READ_ONLY);
	off_t size;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK
		|| size != (off_t)item.content.Length())
		return false;
	std::string data(size, '\0');
	if (size > 0 && file.ReadAt(0, &data[0], size) != (ssize_t)size)
		return false;
	if (memcmp(data.data(), item.content.String(), size) != 0)
		return false;
	const char* const* names = CalEventAttributes::Names();
	for (int32 i = 0; names[i] != NULL; i++) {
		if (!same_attribute(file, names[i], item.attributes))
			return false;
	}
	return same_attribute(file, CAL_ATTR_READONLY, item.attributes)
		&& same_attribute(file, CAL_ATTR_PIM_READONLY, item.attributes);
}


void
skip(CalMirrorCounts* counts, const BString& reason)
{
	counts->skipped++;
	if (counts->skipReasons.size() < kKeptReasons)
		counts->skipReasons.push_back(reason);
}


void
not_expanded(CalMirrorCounts* counts, const BString& reason)
{
	if (counts->notExpanded++ == 0)
		counts->notExpandedReason = reason;
}


// The file of one VEVENT of the feed: B_OK, B_NO_MEMORY (the refresh
// fails), else the event is skipped for *reason. A series' master and
// occurrences (series true) carry PIM:readonly (5.6).
status_t
make_item(const CalICalComponent& root, const CalICalComponent& event,
	const char* calendarName, const CalZoneResolver* resolver, bool series,
	Item* item, BString* reason)
{
	CalICalComponent calendar;
	CalICalendar::InitCalendar(&calendar);
	const char* const header[] = { "PRODID", "VERSION" };
	for (size_t k = 0; k < 2; k++) {
		const CalICalProperty* property = root.Property(header[k]);
		if (property != NULL)
			calendar.SetProperty(*property);
	}
	CalICalendar::SplitEvent(root, event, &calendar);

	CalEventAttributes derived;
	status_t status = CalEventAttributes::Derive(calendar, calendarName,
		&derived, reason, NULL, resolver);
	if (status == B_OK)
		status = CalICalendar::Write(calendar, &item->content, reason);
	if (status != B_OK)
		return B_BAD_DATA;
	if ((size_t)item->content.Length() > kCalMaxFileBytes) {
		*reason = "an event larger than 3 MiB";
		return B_BUFFER_OVERFLOW;
	}
	status = derived.ToMessage(&item->attributes);
	if (status == B_OK)
		status = item->attributes.AddInt32(CAL_ATTR_READONLY, 1);
	if (status == B_OK && series)
		status = item->attributes.AddInt32(CAL_ATTR_PIM_READONLY, 1);
	if (status != B_OK)
		return B_NO_MEMORY;
	item->key = item_key(derived.uid, derived.hasRecurrenceId,
		derived.recurrenceId);
	item->start = derived.start;
	item->summary = derived.summary;
	return B_OK;
}


bool
is_cancelled(const CalICalComponent& event)
{
	const CalICalProperty* status = event.Property("STATUS");
	return status != NULL
		&& strcasecmp(status->Value().String(), "CANCELLED") == 0;
}


// The files of a series (5.6): the hidden master, then its occurrences in
// the window and its overrides. B_OK with *series empty when it is not
// expanded (the master is then written once, as before), B_NO_MEMORY.
status_t
expand_series(const CalICalComponent& root, const CalICalComponent& master,
	const std::vector<const CalICalComponent*>& overrides,
	const char* calendarName, const CalZoneResolver* resolver,
	const CalRecurrenceWindow& window, CalRecurrenceLimits* limits,
	size_t* occurrenceBytes, std::vector<Item>* series,
	CalMirrorCounts* counts)
{
	series->clear();
	Item masterItem;
	BString reason;
	status_t status = make_item(root, master, calendarName, resolver, true,
		&masterItem, &reason);
	if (status != B_OK)
		return status == B_NO_MEMORY ? status : B_OK;	// skipped later

	std::vector<CalRecurrenceInstance> instances;
	status = CalRecurrence::Expand(master, overrides, window, resolver,
		limits, &instances, &reason);
	if (status != B_OK) {
		not_expanded(counts, reason);
		return B_OK;
	}
	int32 generated = 0;
	for (size_t i = 0; i < instances.size(); i++)
		generated += instances[i].override == NULL ? 1 : 0;
	size_t bytes = (size_t)generated * masterItem.content.Length();
	if (bytes > kMaxOccurrenceBytes - *occurrenceBytes) {
		limits->usedTotal -= generated;
		not_expanded(counts, "the occurrences are too large");
		return B_OK;
	}
	*occurrenceBytes += bytes;

	series->push_back(masterItem);
	std::set<const CalICalComponent*> used;
	for (size_t i = 0; i < instances.size(); i++) {
		CalICalComponent occurrence;
		const CalICalComponent* event = instances[i].override;
		if (event != NULL)
			used.insert(event);
		else if (CalRecurrence::Occurrence(master, instances[i], resolver,
				&occurrence) == B_OK)
			event = &occurrence;
		else {
			skip(counts, "an occurrence could not be made");
			continue;
		}
		Item item;
		status = make_item(root, *event, calendarName, resolver, true, &item,
			&reason);
		if (status == B_NO_MEMORY)
			return status;
		if (status != B_OK)
			skip(counts, reason);
		else
			series->push_back(item);
	}
	for (size_t i = 0; i < overrides.size(); i++) {
		if (used.count(overrides[i]) == 0 && !is_cancelled(*overrides[i]))
			skip(counts, "an override with a bad RECURRENCE-ID");
	}
	return B_OK;
}


void
add_item(const Item& item, std::map<std::string, size_t>* index,
	std::vector<Item>* items)
{
	std::map<std::string, size_t>::iterator found = index->find(item.key);
	if (found != index->end())
		(*items)[found->second] = item;
	else {
		(*index)[item.key] = items->size();
		items->push_back(item);
	}
}


// The events of the feed, in feed order, the last of a key kept; a series
// expanded in the window around now (5.6).
status_t
split_feed(const BString& text, const char* calendarName,
	const CalZoneResolver* resolver, int64 now, std::vector<Item>* items,
	CalMirrorCounts* counts, BString* error)
{
	CalICalComponent root;
	BString parseError;
	if (CalICalendar::Parse(text.String(), text.Length(), &root, &parseError,
			CalMirror::kFeedLimits) != B_OK) {
		*error = "The feed is not valid iCalendar: ";
		*error << parseError;
		return B_BAD_DATA;
	}

	std::vector<const CalICalComponent*> events
		= root.ComponentsNamed("VEVENT");
	// Per UID: the master (the last without RECURRENCE-ID) and overrides.
	std::map<BString, size_t> masters;
	std::map<BString, std::vector<const CalICalComponent*> > overrides;
	for (size_t i = 0; i < events.size(); i++) {
		const CalICalProperty* uid = events[i]->Property("UID");
		if (uid == NULL || uid->Text().IsEmpty())
			continue;
		if (events[i]->Property("RECURRENCE-ID") != NULL)
			overrides[uid->Text()].push_back(events[i]);
		else
			masters[uid->Text()] = i;
	}

	CalRecurrenceWindow window;
	window.from = now - kWindowBefore;
	window.to = now + kWindowAfter;
	CalRecurrenceLimits limits;
	size_t occurrenceBytes = 0;
	std::map<BString, std::vector<Item> > series;
	// In feed order, so the caps keep the feed's first series.
	for (size_t i = 0; i < events.size(); i++) {
		const CalICalProperty* uid = events[i]->Property("UID");
		if (uid == NULL || uid->Text().IsEmpty()
			|| masters[uid->Text()] != i
			|| !CalRecurrence::IsSeries(*events[i]))
			continue;
		std::vector<Item> files;
		status_t status = expand_series(root, *events[i],
			overrides[uid->Text()], calendarName, resolver, window, &limits,
			&occurrenceBytes, &files, counts);
		if (status != B_OK) {
			*error = "The feed could not be read: out of memory";
			return status;
		}
		if (!files.empty())
			series[uid->Text()].swap(files);
	}

	std::map<std::string, size_t> index;
	for (size_t i = 0; i < events.size(); i++) {
		const CalICalComponent& event = *events[i];
		const CalICalProperty* uid = event.Property("UID");
		if (uid == NULL || uid->Text().IsEmpty()) {
			skip(counts, "a VEVENT without UID");
			continue;
		}
		std::map<BString, std::vector<Item> >::const_iterator expanded
			= series.find(uid->Text());
		if (expanded != series.end()) {
			// Written with its master, once.
			if (masters[uid->Text()] == i) {
				for (size_t k = 0; k < expanded->second.size(); k++)
					add_item(expanded->second[k], &index, items);
			}
			continue;
		}
		Item item;
		BString reason;
		status_t status = make_item(root, event, calendarName, resolver,
			false, &item, &reason);
		if (status == B_NO_MEMORY) {
			*error = "The feed could not be read: out of memory";
			return status;
		}
		if (status != B_OK) {
			skip(counts, reason);
			continue;
		}
		add_item(item, &index, items);
	}
	return B_OK;
}


// The mirror's files of directory, sorted by name.
status_t
list_mirror(const char* directory, std::vector<MirrorFile>* files)
{
	BDirectory dir(directory);
	status_t status = dir.InitCheck();
	if (status != B_OK)
		return status;
	BEntry entry;
	while ((status = dir.GetNextEntry(&entry, false)) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		struct stat st;
		if (entry.GetName(name) != B_OK || name[0] == '.'
			|| entry.GetStat(&st) != B_OK || !S_ISREG(st.st_mode))
			continue;
		BNode node(&entry);
		int32 marker = 0;
		if (node.InitCheck() != B_OK
			|| !read_fixed(node, CAL_ATTR_READONLY, B_INT32_TYPE, &marker)
			|| marker != 1)
			continue;
		int64 recurrenceId = 0;
		bool hasRecurrenceId = read_fixed(node, "CAL:recurrence_id",
			B_INT64_TYPE, &recurrenceId);
		MirrorFile file;
		file.name = name;
		file.key = item_key(read_string(node, "CAL:uid"), hasRecurrenceId,
			recurrenceId);
		files->push_back(file);
	}
	if (status != B_ENTRY_NOT_FOUND)
		return status;
	std::sort(files->begin(), files->end(),
		[](const MirrorFile& a, const MirrorFile& b) {
			return strcmp(a.name.String(), b.name.String()) < 0;
		});
	return B_OK;
}


status_t
write_item(const char* directory, const BString& name, bool replace,
	const Item& item)
{
	CalPimFileWrite request;
	request.directory = directory;
	request.name = name;
	request.replace = replace;
	request.mimeType = CAL_EVENT_TYPE;
	request.content = item.content;
	request.attributes = item.attributes;
	request.mapping = CAL_PIM_MAPPING_EVENT;
	request.tag = CalMirror::kTag;
	return CalPimStore::WriteFile(request, NULL);
}


BString
write_error(status_t status)
{
	BString text("The calendar could not be written: ");
	text << strerror(status);
	return text;
}


// Steps 5 and 6 of standalone-calendar.md 5.2.
status_t
apply(const char* directory, const std::vector<Item>& items,
	const std::vector<MirrorFile>& files, CalMirrorCounts* counts,
	BString* error)
{
	std::set<std::string> keys;
	for (size_t i = 0; i < items.size(); i++)
		keys.insert(items[i].key);
	std::map<std::string, size_t> kept;
	std::vector<size_t> deletes;
	for (size_t i = 0; i < files.size(); i++) {
		if (keys.count(files[i].key) != 0 && kept.count(files[i].key) == 0)
			kept[files[i].key] = i;
		else
			deletes.push_back(i);
	}

	std::set<BString> reserved;
	for (size_t i = 0; i < items.size(); i++) {
		const Item& item = items[i];
		std::map<std::string, size_t>::const_iterator found
			= kept.find(item.key);
		status_t status;
		if (found != kept.end()) {
			const BString& name = files[found->second].name;
			if (same_file(child_path(directory, name.String()), item)) {
				counts->unchanged++;
				continue;
			}
			status = write_item(directory, name, true, item);
			if (status == B_OK)
				counts->replaced++;
		} else {
			BString stem = CalPimStore::EventFileName(item.start,
				item.summary.String());
			stem.Truncate(stem.Length() - strlen(kExtension));
			BString name;
			status = CalPimStore::UniqueName(directory, stem.String(),
				kExtension, &reserved, &name);
			if (status == B_OK) {
				reserved.insert(name);
				status = write_item(directory, name, false, item);
			}
			if (status == B_OK)
				counts->created++;
		}
		if (status != B_OK) {
			*error = write_error(status);
			return status;
		}
	}

	for (size_t i = 0; i < deletes.size(); i++) {
		BEntry entry(child_path(directory,
			files[deletes[i]].name.String()).String());
		status_t status = entry.InitCheck();
		if (status == B_OK)
			status = entry.Remove();
		if (status != B_OK) {
			*error = write_error(status);
			return status;
		}
		counts->deleted++;
	}
	return B_OK;
}


// A failed refresh: the error and the attempt recorded, the failures
// counted; the validators and the files stay.
status_t
record_failure(BNode& node, int64 now, const BString& text,
	status_t failure)
{
	int32 failures = 0;
	if (!read_fixed(node, CAL_ATTR_SUB_FAILURES, B_INT32_TYPE, &failures)
		|| failures < 0)
		failures = 0;
	if (failures < INT32_MAX)
		failures++;
	BString error = cut_utf8(text, kMaxErrorBytes);
	status_t status = write_string(node, CAL_ATTR_SUB_ERROR, error);
	if (status == B_OK)
		status = write_int64(node, CAL_ATTR_SUB_ATTEMPT, now);
	if (status == B_OK)
		status = write_int32(node, CAL_ATTR_SUB_FAILURES, failures);
	CalLog::Write(kCalLogWarning, kComponent, failure, "refresh failed: %s",
		error.String());
	if (status != B_OK) {
		CalLog::Write(kCalLogError, kComponent, status,
			"the refresh state could not be written");
	}
	return failure;
}


// A successful refresh; fetch is NULL for a 304 (the validators stay).
status_t
record_success(BNode& node, int64 now, const CalMirrorFetch* fetch,
	const CalMirrorCounts& counts)
{
	status_t status = B_OK;
	if (fetch != NULL) {
		status = fetch->etag.IsEmpty()
			? remove_attr(node, CAL_ATTR_SUB_ETAG)
			: write_string(node, CAL_ATTR_SUB_ETAG,
				cut_utf8(fetch->etag, kMaxStateString));
		if (status == B_OK) {
			status = fetch->lastModified.IsEmpty()
				? remove_attr(node, CAL_ATTR_SUB_MODIFIED)
				: write_string(node, CAL_ATTR_SUB_MODIFIED,
					cut_utf8(fetch->lastModified, kMaxStateString));
		}
	}
	if (status == B_OK)
		status = write_int64(node, CAL_ATTR_PIM_LAST_SYNC, now);
	if (status == B_OK)
		status = write_int64(node, CAL_ATTR_SUB_ATTEMPT, now);
	if (status == B_OK)
		status = write_int32(node, CAL_ATTR_SUB_FAILURES, 0);
	if (status == B_OK) {
		if (counts.skipped > 0) {
			BString warning;
			warning << counts.skipped
				<< (counts.skipped == 1 ? " event skipped: "
					: " events skipped: ")
				<< counts.skipReasons[0];
			status = write_string(node, CAL_ATTR_SUB_ERROR,
				cut_utf8(warning, kMaxErrorBytes));
		} else if (counts.notExpanded > 0) {
			BString warning;
			warning << counts.notExpanded
				<< (counts.notExpanded == 1 ? " repeating event shown once: "
					: " repeating events shown once: ")
				<< counts.notExpandedReason;
			status = write_string(node, CAL_ATTR_SUB_ERROR,
				cut_utf8(warning, kMaxErrorBytes));
		} else
			status = remove_attr(node, CAL_ATTR_SUB_ERROR);
	}
	if (status != B_OK) {
		CalLog::Write(kCalLogError, kComponent, status,
			"the refresh state could not be written");
	}
	return status;
}


status_t
refresh(const char* directory, BNode& node, CalMirrorSource& source,
	const CalZoneResolver* resolver, int64 now, CalMirrorCounts* counts)
{
	BString etag = read_string(node, CAL_ATTR_SUB_ETAG);
	BString modified = read_string(node, CAL_ATTR_SUB_MODIFIED);
	CalMirrorFetch fetch;
	source.Fetch(etag.String(), modified.String(), &fetch);
	if (fetch.outcome == CalMirrorFetch::FETCH_NOT_MODIFIED) {
		CalLog::Write(kCalLogInfo, kComponent, B_OK, "not modified");
		return record_success(node, now, NULL, *counts);
	}
	if (fetch.outcome != CalMirrorFetch::FETCH_OK) {
		BString text = fetch.errorText.IsEmpty()
			? BString("The calendar could not be fetched") : fetch.errorText;
		return record_failure(node, now, text,
			fetch.error != B_OK ? fetch.error : B_ERROR);
	}

	BPath path(directory);
	status_t status = path.InitCheck();
	if (status != B_OK)
		return record_failure(node, now, write_error(status),
			status);
	std::vector<Item> items;
	BString error;
	status = split_feed(fetch.data, path.Leaf(), resolver, now, &items,
		counts, &error);
	if (status != B_OK)
		return record_failure(node, now, error, status);

	CalPimStore::RemoveStaleTemporaries(directory, CalMirror::kTag);
	std::vector<MirrorFile> files;
	status = list_mirror(directory, &files);
	if (status != B_OK) {
		BString text("The calendar folder could not be read: ");
		text << strerror(status);
		return record_failure(node, now, text, status);
	}
	// An empty answer never wipes a mirror (standalone-calendar.md Q7).
	if (items.empty() && !files.empty()) {
		return record_failure(node, now,
			"The feed contains no events", B_BAD_DATA);
	}

	status = apply(directory, items, files, counts, &error);
	if (status != B_OK)
		return record_failure(node, now, error, status);

	BString once;
	if (counts->notExpanded > 0)
		once << ", " << counts->notExpanded << " repeating shown once";
	BString reasons;
	for (size_t i = 0; i < counts->skipReasons.size(); i++)
		reasons << (i == 0 ? "; skipped: " : "; ") << counts->skipReasons[i];
	CalLog::Write(kCalLogInfo, kComponent, B_OK,
		"refreshed: %" B_PRId32 " created, %" B_PRId32 " replaced, %"
		B_PRId32 " deleted, %" B_PRId32 " unchanged, %" B_PRId32
		" skipped%s%s", counts->created, counts->replaced, counts->deleted,
		counts->unchanged, counts->skipped, once.String(), reasons.String());
	return record_success(node, now, &fetch, *counts);
}


}	// namespace


// #pragma mark - CalMirrorSource


CalMirrorSource::~CalMirrorSource()
{
}


// #pragma mark - CalMirror


/*static*/ status_t
CalMirror::Refresh(const char* directory, CalMirrorSource& source,
	const CalZoneResolver* resolver, int64 now, CalMirrorCounts* counts)
{
	CalMirrorCounts ignored;
	if (counts == NULL)
		counts = &ignored;
	*counts = CalMirrorCounts();
	if (directory == NULL)
		return B_BAD_VALUE;
	BEntry entry(directory);
	if (entry.InitCheck() != B_OK || !entry.IsDirectory())
		return B_BAD_VALUE;
	BNode node(directory);
	status_t status = node.InitCheck();
	if (status == B_OK)
		status = write_int32(node, CAL_ATTR_SUB_BUSY, 1);
	if (status != B_OK)
		return status;
	status = refresh(directory, node, source, resolver, now, counts);
	status_t cleared = remove_attr(node, CAL_ATTR_SUB_BUSY);
	return status != B_OK ? status : cleared;
}


/*static*/ status_t
CalMirror::Remove(const char* directory)
{
	if (directory == NULL)
		return B_BAD_VALUE;
	CalPimStore::RemoveStaleTemporaries(directory, kTag);
	std::vector<MirrorFile> files;
	status_t result = list_mirror(directory, &files);
	if (result != B_OK)
		return result;
	for (size_t i = 0; i < files.size(); i++) {
		BEntry entry(child_path(directory, files[i].name.String()).String());
		status_t status = entry.InitCheck();
		if (status == B_OK)
			status = entry.Remove();
		if (status != B_OK && result == B_OK)
			result = status;
	}

	BDirectory dir(directory);
	status_t status = dir.InitCheck();
	if (status == B_OK && dir.CountEntries() == 0) {
		BEntry entry(directory);
		status = entry.Remove();
		return result != B_OK ? result : status;
	}
	// A user's own file keeps the folder: it becomes an ordinary one.
	const char* const state[] = {
		CAL_ATTR_SUBSCRIPTION, CAL_ATTR_READONLY, CAL_ATTR_SUB_ERROR,
		CAL_ATTR_SUB_BUSY, CAL_ATTR_SUB_ATTEMPT, CAL_ATTR_SUB_ETAG,
		CAL_ATTR_SUB_MODIFIED, CAL_ATTR_SUB_FAILURES, CAL_ATTR_PIM_LAST_SYNC
	};
	for (size_t i = 0; status == B_OK && i < sizeof(state) / sizeof(state[0]);
			i++)
		status = remove_attr(dir, state[i]);
	return result != B_OK ? result : status;
}
