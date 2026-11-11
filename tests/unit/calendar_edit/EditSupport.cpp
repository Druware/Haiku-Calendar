/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "EditSupport.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <Directory.h>
#include <Node.h>
#include <Path.h>
#include <TypeConstants.h>

#include <EnhancedMail/Defs.h>


const char* const kEdAccount = "em-00000000beef";
const char* const kEdCollection = "cal-ed";
const char* const kEdHref = "AAMkAGEdit1=";
const char* const kEdEtag = "ck-ed-1";
const int64 kEdNoon = 1794312000;
const int64 kEdLastModified = 1794312000 - 600;


std::string
ed_event_text(const char* summary, const char* extra)
{
	std::string text = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
		"PRODID:-//EmTest//EN\r\nBEGIN:VEVENT\r\nUID:uid-ed-1\r\n"
		"DTSTAMP:20261110T110000Z\r\n";
	text += std::string("SUMMARY:") + summary + "\r\n";
	text += "DTSTART:20261110T120000Z\r\nDTEND:20261110T130000Z\r\n"
		"X-EM-TEST;X-P=1:keep me\r\n";
	text += extra;
	text += "END:VEVENT\r\nEND:VCALENDAR\r\n";
	return text;
}


bool
ed_parse(const std::string& text, EmICalComponent* calendar)
{
	BString error;
	status_t status = EmICalendar::Parse(text.data(), text.size(), calendar,
		&error);
	if (status != B_OK)
		printf("    Parse: %s\n", error.String());
	return status == B_OK;
}


std::string
ed_written(const EmICalComponent& calendar)
{
	BString text;
	BString error;
	if (EmICalendar::Write(calendar, &text, &error) != B_OK) {
		printf("    Write: %s\n", error.String());
		return "";
	}
	return std::string(text.String(), text.Length());
}


BString
ed_hash(const std::string& text)
{
	return EmPimStore::ContentHash(text.data(), text.size());
}


namespace {


EmPimSyncAttributes
pulled_sync(bool readonly, const char* etag)
{
	EmPimSyncAttributes sync;
	sync.account = kEdAccount;
	sync.href = kEdHref;
	sync.etag = etag;
	sync.hasModified = true;
	sync.modified = kEdNoon;
	sync.synthesised = true;
	sync.readonly = readonly;
	return sync;
}


bool
split(const std::string& path, std::string* dir, std::string* name)
{
	BPath full(path.c_str());
	BPath parent;
	if (full.InitCheck() != B_OK || full.GetParent(&parent) != B_OK)
		return false;
	*dir = parent.Path();
	*name = full.Leaf();
	return true;
}


}	// namespace


std::string
ed_store_synced(const std::string& dir, const char* name,
	const std::string& text, bool readonly)
{
	EmICalComponent calendar;
	if (!ed_parse(text, &calendar))
		return "";
	EmPimWritten written;
	BString error;
	if (EmPimStore::WriteEvent(dir.c_str(), name, false, calendar, "Calendar",
			pulled_sync(readonly, kEdEtag), &written, &error) != B_OK) {
		printf("    WriteEvent: %s\n", error.String());
		return "";
	}
	std::string path = path_of(written.ref);
	BNode node(path.c_str());
	BString failure("push failed");
	BString user("fax");
	int64 lastModified = kEdLastModified;
	if (node.InitCheck() != B_OK
		|| node.WriteAttr("CAL:last_modified", B_INT64_TYPE, 0,
			&lastModified, sizeof(lastModified))
			!= (ssize_t)sizeof(lastModified)
		|| node.WriteAttrString(EM_ATTR_PIM_ERROR, &failure) != B_OK
		|| node.WriteAttrString("META:x", &user) != B_OK)
		return "";
	return path;
}


bool
ed_simulate_pull(const std::string& path, const std::string& text)
{
	std::string dir;
	std::string name;
	EmICalComponent calendar;
	if (!split(path, &dir, &name) || !ed_parse(text, &calendar))
		return false;
	EmPimWritten written;
	BString error;
	return EmPimStore::WriteEvent(dir.c_str(), name.c_str(), true, calendar,
		"Calendar", pulled_sync(false, "ck-ed-2"), &written, &error) == B_OK;
}


std::string
ed_attr_text(const std::string& path, const char* name)
{
	std::string value;
	if (!read_string_attr(path, name, &value))
		return "(absent)";
	size_t nul = value.find('\0');
	if (nul != std::string::npos)
		value.resize(nul);
	return value;
}


int64
ed_attr_number(const std::string& path, const char* name)
{
	std::map<std::string, AttrValue> attributes;
	if (!read_attributes(path, &attributes))
		return -3;
	std::map<std::string, AttrValue>::const_iterator found
		= attributes.find(name);
	if (found == attributes.end())
		return -1;
	if (found->second.type == B_INT64_TYPE
		&& found->second.data.size() == sizeof(int64)) {
		int64 value;
		memcpy(&value, found->second.data.data(), sizeof(value));
		return value;
	}
	if (found->second.type == B_INT32_TYPE
		&& found->second.data.size() == sizeof(int32)) {
		int32 value;
		memcpy(&value, found->second.data.data(), sizeof(value));
		return value;
	}
	if (found->second.type == B_BOOL_TYPE && found->second.data.size() == 1)
		return found->second.data[0] != 0 ? 1 : 0;
	return -2;
}


bool
ed_has_attr(const std::string& path, const char* name)
{
	std::map<std::string, AttrValue> attributes;
	return read_attributes(path, &attributes)
		&& attributes.find(name) != attributes.end();
}


int32
ed_count_pim(const std::string& path)
{
	std::map<std::string, AttrValue> attributes;
	if (!read_attributes(path, &attributes))
		return -1;
	int32 count = 0;
	std::map<std::string, AttrValue>::const_iterator i;
	for (i = attributes.begin(); i != attributes.end(); i++) {
		if (i->first.compare(0, 4, "PIM:") == 0)
			count++;
	}
	return count;
}


ino_t
ed_inode(const std::string& path)
{
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return 0;
	return st.st_ino;
}


std::vector<std::string>
ed_entries(const std::string& dir)
{
	std::vector<std::string> names;
	BDirectory directory(dir.c_str());
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) == B_OK)
			names.push_back(name);
	}
	return names;
}


entry_ref
ed_ref(const std::string& path)
{
	entry_ref ref;
	get_ref_for_path(path.c_str(), &ref);
	return ref;
}


std::string
ed_content(const std::string& path)
{
	std::string content;
	if (!read_text_file(path, &content))
		return "(unreadable)";
	return content;
}


bool
ed_make_dir(const std::string& path)
{
	return mkdir(path.c_str(), 0755) == 0;
}


CalSource
ed_source(const std::string& path, const char* name)
{
	CalSource source;
	source.key = BString("account/") << name;
	source.accountName = "account";
	source.calendarName = name;
	source.path = path.c_str();
	source.lastSync = 0;
	source.enabled = true;
	source.colourIndex = 0;
	return source;
}


EmPimItem
ed_item(const std::string& path)
{
	EmPimItem item;
	item.href = kEdHref;
	item.kind = EM_PIM_ITEM_EVENT;
	item.collection = kEdCollection;
	item.name = BPath(path.c_str()).Leaf();
	struct stat st;
	if (stat(path.c_str(), &st) == 0) {
		item.device = st.st_dev;
		item.node = st.st_ino;
	}
	item.changeKey = kEdEtag;
	std::string hash;
	if (read_string_attr(path, EM_ATTR_PIM_HASH, &hash))
		item.hash = hash.c_str();
	return item;
}


EmPimScanRequest
ed_scan_request(const std::string& dir, const EmPimServiceState* state)
{
	EmPimScanRequest request;
	request.account = kEdAccount;
	request.service = EM_SERVICE_CALENDAR;
	request.state = state;
	EmPimScanRoot root;
	root.collection = kEdCollection;
	root.path = dir.c_str();
	request.roots.push_back(root);
	return request;
}
