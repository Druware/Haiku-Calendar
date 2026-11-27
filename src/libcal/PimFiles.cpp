/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalPimStore, the event subset of the Enhanced Mail kit's EmPimStore:
// names, the atomic write of a file with its attributes, the edit and
// create of an event, and the Trash. Written from the Haiku storage kit
// documentation (BNode, BEntry, fs_attr) only.


#include <HaikuCalendar/PimFiles.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <string>

#include <Directory.h>
#include <FindDirectory.h>
#include <NodeInfo.h>
#include <OS.h>
#include <StorageDefs.h>
#include <TypeConstants.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <fs_attr.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/ICalendar.h>
#include <HaikuCalendar/PimTypes.h>



static const char* const kTempPrefix = ".em-pim-tmp-";
static const char* const kTrackerOriginalPath = "_trk/original_path";
static const char* const kTypeAttribute = "BEOS:TYPE";
static const size_t kMaxErrorBytes = 200;
static const size_t kMaxAttributeString = 64 * 1024;
static const int32 kMaxTagLength = 64;
// ids, change keys, etags, hashes (the kit's EM_PIM_MAX_ID_LENGTH).
static const size_t kMaxIdLength = 1024;

static std::atomic<int32> sWriteFault(CalPimStore::FAULT_NONE);


namespace {


status_t
errno_status()
{
	return errno != 0 ? (status_t)errno : B_ERROR;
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


bool
valid_tag(const BString& tag)
{
	if (tag.IsEmpty() || tag.Length() > kMaxTagLength || tag.ByteAt(0) == '.')
		return false;
	for (int32 i = 0; i < tag.Length(); i++) {
		char c = tag.ByteAt(i);
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9') || c == '.' || c == '_'
				|| c == '-'))
			return false;
	}
	return true;
}


bool
valid_leaf(const BString& name)
{
	return !name.IsEmpty() && name.Length() < B_FILE_NAME_LENGTH
		&& name.FindFirst('/') < 0 && name != "." && name != "..";
}


bool
ends_with(const char* text, const char* suffix, bool ignoreCase)
{
	size_t length = strlen(text);
	size_t suffixLength = strlen(suffix);
	if (suffixLength > length)
		return false;
	const char* tail = text + length - suffixLength;
	return ignoreCase ? strcasecmp(tail, suffix) == 0
		: strcmp(tail, suffix) == 0;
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


bool
entry_exists(const char* path)
{
	struct stat st;
	return lstat(path, &st) == 0;
}


const char* const kSyncAttributes[] = {
	CAL_ATTR_PIM_ACCOUNT, CAL_ATTR_PIM_HREF, CAL_ATTR_PIM_ETAG,
	CAL_ATTR_PIM_MODIFIED, CAL_ATTR_PIM_DIRTY, CAL_ATTR_PIM_SYNTHESISED,
	CAL_ATTR_PIM_HASH, CAL_ATTR_PIM_READONLY, CAL_ATTR_PIM_ERROR,
	CAL_ATTR_PIM_CONFLICT_OF, NULL
};


bool
is_sync_attribute(const char* name)
{
	for (int32 i = 0; kSyncAttributes[i] != NULL; i++) {
		if (strcmp(name, kSyncAttributes[i]) == 0)
			return true;
	}
	return false;
}


bool
is_event_attribute(const char* name)
{
	const char* const* names = CalEventAttributes::Names();
	for (int32 i = 0; names[i] != NULL; i++) {
		if (strcmp(name, names[i]) == 0)
			return true;
	}
	return false;
}


// Reads a string attribute of at most limit bytes (a trailing NUL is
// dropped). B_ENTRY_NOT_FOUND when absent, B_BAD_TYPE for another type,
// B_BAD_DATA when longer.
status_t
read_string(BNode& node, const char* name, BString* value,
	size_t limit = kMaxAttributeString)
{
	attr_info info;
	status_t status = node.GetAttrInfo(name, &info);
	if (status != B_OK)
		return status;
	if (info.type != B_STRING_TYPE)
		return B_BAD_TYPE;
	if (info.size < 0 || (size_t)info.size > limit + 1)
		return B_BAD_DATA;
	std::string buffer(info.size, '\0');
	ssize_t bytes = node.ReadAttr(name, B_STRING_TYPE, 0, &buffer[0],
		info.size);
	if (bytes < 0)
		return (status_t)bytes;
	buffer.resize(bytes);
	size_t nul = buffer.find('\0');
	if (nul != std::string::npos)
		buffer.resize(nul);
	if (buffer.size() > limit)
		return B_BAD_DATA;
	value->SetTo(buffer.data(), (int32)buffer.size());
	return B_OK;
}


template<typename T>
status_t
read_fixed(BNode& node, const char* name, type_code type, T* value)
{
	attr_info info;
	status_t status = node.GetAttrInfo(name, &info);
	if (status != B_OK)
		return status;
	if (info.type != type || info.size != (off_t)sizeof(T))
		return B_BAD_TYPE;
	T found;
	ssize_t bytes = node.ReadAttr(name, type, 0, &found, sizeof(T));
	if (bytes < 0)
		return (status_t)bytes;
	if (bytes != (ssize_t)sizeof(T))
		return B_BAD_DATA;
	*value = found;
	return B_OK;
}


status_t
write_string(BNode& node, const char* name, const BString& value)
{
	ssize_t bytes = node.WriteAttr(name, B_STRING_TYPE, 0, value.String(),
		value.Length() + 1);
	return bytes < 0 ? (status_t)bytes : B_OK;
}


status_t
write_int32(BNode& node, const char* name, int32 value)
{
	ssize_t bytes = node.WriteAttr(name, B_INT32_TYPE, 0, &value,
		sizeof(value));
	return bytes < 0 ? (status_t)bytes : B_OK;
}


status_t
remove_attribute(BNode& node, const char* name)
{
	status_t status = node.RemoveAttr(name);
	return status == B_ENTRY_NOT_FOUND ? B_OK : status;
}


struct CarriedAttribute {
	std::string		name;
	type_code		type;
	std::string		data;
};


bool
is_dropped(const char* name, int32 mapping, const BMessage& written)
{
	if (strcmp(name, kTypeAttribute) == 0 || is_sync_attribute(name))
		return true;
	type_code type;
	int32 count;
	if (written.GetInfo(name, &type, &count) == B_OK)
		return true;
	if (mapping == CAL_PIM_MAPPING_EVENT)
		return is_event_attribute(name);
	return false;
}


// The attributes of the node being replaced that survive the rewrite.
status_t
read_carried(const char* path, int32 mapping, const BMessage& written,
	std::vector<CarriedAttribute>* carried)
{
	BNode node(path);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	char name[B_ATTR_NAME_LENGTH + 1];
	size_t total = 0;
	while (node.GetNextAttrName(name) == B_OK) {
		if (is_dropped(name, mapping, written))
			continue;
		attr_info info;
		status = node.GetAttrInfo(name, &info);
		if (status != B_OK)
			return status;
		if ((int32)carried->size() >= kCalMaxCarriedAttributes
			|| info.size < 0 || (size_t)info.size > kCalMaxCarriedBytes
			|| total + (size_t)info.size > kCalMaxCarriedBytes)
			return B_BUFFER_OVERFLOW;
		CarriedAttribute attribute;
		attribute.name = name;
		attribute.type = info.type;
		attribute.data.resize(info.size);
		if (info.size > 0) {
			ssize_t bytes = node.ReadAttr(name, info.type, 0,
				&attribute.data[0], info.size);
			if (bytes < 0)
				return (status_t)bytes;
			attribute.data.resize(bytes);
		}
		total += attribute.data.size();
		carried->push_back(attribute);
	}
	return B_OK;
}


// The request's attributes as raw values, indexed strings capped.
status_t
encode_attributes(const BMessage& message,
	std::vector<CarriedAttribute>* encoded)
{
	char* name;
	type_code type;
	int32 count;
	for (int32 index = 0; message.GetInfo(B_ANY_TYPE, index, &name, &type,
			&count) == B_OK; index++) {
		if (count != 1 || name[0] == '\0'
			|| strlen(name) > B_ATTR_NAME_LENGTH)
			return B_BAD_VALUE;
		CarriedAttribute attribute;
		attribute.name = name;
		attribute.type = type;
		switch (type) {
			case B_STRING_TYPE:
			{
				const char* text;
				if (message.FindString(name, &text) != B_OK)
					return B_BAD_VALUE;
				BString value(text);
				if (CalPimIsIndexedString(name))
					value = CalPimCapIndexedString(value.String());
				attribute.data.assign(value.String(), value.Length() + 1);
				break;
			}
			case B_INT32_TYPE:
			{
				int32 value;
				if (message.FindInt32(name, &value) != B_OK)
					return B_BAD_VALUE;
				attribute.data.assign((const char*)&value, sizeof(value));
				break;
			}
			case B_INT64_TYPE:
			{
				int64 value;
				if (message.FindInt64(name, &value) != B_OK)
					return B_BAD_VALUE;
				attribute.data.assign((const char*)&value, sizeof(value));
				break;
			}
			case B_BOOL_TYPE:
			{
				bool value;
				if (message.FindBool(name, &value) != B_OK)
					return B_BAD_VALUE;
				char byte = value ? 1 : 0;
				attribute.data.assign(&byte, 1);
				break;
			}
			default:
				return B_BAD_VALUE;
		}
		encoded->push_back(attribute);
	}
	return B_OK;
}


status_t
write_all(int fd, const char* data, size_t length)
{
	size_t written = 0;
	while (written < length) {
		ssize_t bytes = write(fd, data + written, length - written);
		if (bytes < 0) {
			if (errno == EINTR)
				continue;
			return errno_status();
		}
		written += bytes;
	}
	return B_OK;
}


status_t
write_attributes(int fd, const std::vector<CarriedAttribute>& attributes)
{
	for (size_t i = 0; i < attributes.size(); i++) {
		const CarriedAttribute& attribute = attributes[i];
		ssize_t bytes = fs_write_attr(fd, attribute.name.c_str(),
			attribute.type, 0, attribute.data.data(), attribute.data.size());
		if (bytes < 0)
			return errno_status();
	}
	return B_OK;
}


void
sync_directory(const char* directory)
{
	int fd = open(directory, O_RDONLY);
	if (fd >= 0) {
		fsync(fd);
		close(fd);
	}
}


}	// namespace


// #pragma mark - CalPimSyncAttributes


static status_t
replace_string(BMessage* message, const char* name, const BString& value)
{
	message->RemoveName(name);
	return message->AddString(name, value);
}


static status_t
replace_int32(BMessage* message, const char* name, int32 value)
{
	message->RemoveName(name);
	return message->AddInt32(name, value);
}


status_t
CalPimSyncAttributes::AddTo(BMessage* attributes) const
{
	if (attributes == NULL)
		return B_BAD_VALUE;
	status_t status = B_OK;
	if (!account.IsEmpty())
		status = replace_string(attributes, CAL_ATTR_PIM_ACCOUNT, account);
	if (status == B_OK && !href.IsEmpty())
		status = replace_string(attributes, CAL_ATTR_PIM_HREF, href);
	if (status == B_OK && !etag.IsEmpty())
		status = replace_string(attributes, CAL_ATTR_PIM_ETAG, etag);
	if (status == B_OK && hasModified) {
		attributes->RemoveName(CAL_ATTR_PIM_MODIFIED);
		status = attributes->AddInt64(CAL_ATTR_PIM_MODIFIED, modified);
	}
	if (status == B_OK && dirty)
		status = replace_int32(attributes, CAL_ATTR_PIM_DIRTY, 1);
	if (status == B_OK && synthesised)
		status = replace_int32(attributes, CAL_ATTR_PIM_SYNTHESISED, 1);
	if (status == B_OK && !hash.IsEmpty())
		status = replace_string(attributes, CAL_ATTR_PIM_HASH, hash);
	if (status == B_OK && readonly)
		status = replace_int32(attributes, CAL_ATTR_PIM_READONLY, 1);
	if (status == B_OK && !error.IsEmpty()) {
		status = replace_string(attributes, CAL_ATTR_PIM_ERROR,
			cut_utf8(error, kMaxErrorBytes));
	}
	if (status == B_OK && !conflictOf.IsEmpty()) {
		status = replace_string(attributes, CAL_ATTR_PIM_CONFLICT_OF,
			conflictOf);
	}
	return status;
}


static status_t
absent_ok(status_t status)
{
	return status == B_ENTRY_NOT_FOUND ? B_OK : status;
}


/*static*/ status_t
CalPimSyncAttributes::Read(BNode& node, CalPimSyncAttributes* attributes)
{
	if (attributes == NULL || node.InitCheck() != B_OK)
		return B_BAD_VALUE;
	CalPimSyncAttributes read;
	int32 flag = 0;
	status_t status = absent_ok(read_string(node, CAL_ATTR_PIM_ACCOUNT,
		&read.account, kMaxIdLength));
	if (status == B_OK) {
		status = absent_ok(read_string(node, CAL_ATTR_PIM_HREF, &read.href,
			kMaxIdLength));
	}
	if (status == B_OK) {
		status = absent_ok(read_string(node, CAL_ATTR_PIM_ETAG, &read.etag,
			kMaxIdLength));
	}
	if (status == B_OK) {
		status_t found = read_fixed(node, CAL_ATTR_PIM_MODIFIED, B_INT64_TYPE,
			&read.modified);
		read.hasModified = found == B_OK;
		status = absent_ok(found);
	}
	if (status == B_OK) {
		flag = 0;
		status = absent_ok(read_fixed(node, CAL_ATTR_PIM_DIRTY, B_INT32_TYPE,
			&flag));
		read.dirty = flag != 0;
	}
	if (status == B_OK) {
		flag = 0;
		status = absent_ok(read_fixed(node, CAL_ATTR_PIM_SYNTHESISED,
			B_INT32_TYPE, &flag));
		read.synthesised = flag != 0;
	}
	if (status == B_OK) {
		status = absent_ok(read_string(node, CAL_ATTR_PIM_HASH, &read.hash,
			kMaxIdLength));
	}
	if (status == B_OK) {
		flag = 0;
		status = absent_ok(read_fixed(node, CAL_ATTR_PIM_READONLY,
			B_INT32_TYPE, &flag));
		read.readonly = flag != 0;
	}
	if (status == B_OK) {
		status = absent_ok(read_string(node, CAL_ATTR_PIM_ERROR, &read.error,
			kMaxAttributeString));
	}
	if (status == B_OK) {
		status = absent_ok(read_string(node, CAL_ATTR_PIM_CONFLICT_OF,
			&read.conflictOf, kMaxIdLength));
	}
	if (status == B_OK)
		*attributes = read;
	return status;
}


// #pragma mark - names


/*static*/ BString
CalPimStore::SanitiseName(const char* text, const char* fallback, size_t limit)
{
	BString result;
	const uint8* bytes = (const uint8*)(text != NULL ? text : "");
	size_t length = strlen((const char*)bytes);
	for (size_t i = 0; i < length;) {
		uint8 c = bytes[i];
		int32 sequence = 0;
		if (c < 0x80)
			sequence = 1;
		else if (c >= 0xc2 && c <= 0xdf)
			sequence = 2;
		else if (c >= 0xe0 && c <= 0xef)
			sequence = 3;
		else if (c >= 0xf0 && c <= 0xf4)
			sequence = 4;
		bool valid = sequence > 0 && i + sequence <= length;
		for (int32 k = 1; valid && k < sequence; k++)
			valid = (bytes[i + k] & 0xc0) == 0x80;
		if (valid && sequence == 3) {
			// No overlong forms, no surrogates.
			valid = !(c == 0xe0 && bytes[i + 1] < 0xa0)
				&& !(c == 0xed && bytes[i + 1] >= 0xa0);
		} else if (valid && sequence == 4) {
			valid = !(c == 0xf0 && bytes[i + 1] < 0x90)
				&& !(c == 0xf4 && bytes[i + 1] >= 0x90);
		}
		if (!valid) {
			result << '_';
			i++;
			continue;
		}
		if (sequence == 1 && (c < 0x20 || c == 0x7f || c == '/'))
			result << '_';
		else
			result.Append((const char*)bytes + i, sequence);
		i += sequence;
	}

	result.Trim();
	if (result.Length() > 0 && result.ByteAt(0) == '.')
		result.SetByteAt(0, '_');
	result = cut_utf8(result, limit);
	result.Trim();
	if (result.IsEmpty()) {
		result = fallback != NULL ? fallback : "";
		result = cut_utf8(result, limit);
	}
	return result;
}


/*static*/ BString
CalPimStore::EventFileName(int64 startUtc, const char* subject)
{
	time_t when = (time_t)startUtc;
	struct tm parts;
	BString date;
	if (gmtime_r(&when, &parts) != NULL) {
		date.SetToFormat("%04d-%02d-%02d ", parts.tm_year + 1900,
			parts.tm_mon + 1, parts.tm_mday);
	}
	static const char* const kExtension = ".ics";
	size_t limit = kCalMaxNameBytes - date.Length() - strlen(kExtension);
	BString name(date);
	name << SanitiseName(subject, "Event", limit) << kExtension;
	return name;
}


/*static*/ status_t
CalPimStore::UniqueName(const char* directory, const char* stem,
	const char* extension, const std::set<BString>* reserved, BString* name)
{
	if (directory == NULL || stem == NULL || stem[0] == '\0' || name == NULL)
		return B_BAD_VALUE;
	BString ext(extension != NULL ? extension : "");
	if (ext.FindFirst('/') >= 0 || (size_t)ext.Length() >= kCalMaxNameBytes)
		return B_BAD_VALUE;

	for (int32 n = 1; n <= 9999; n++) {
		BString suffix;
		if (n > 1)
			suffix.SetToFormat(" (%" B_PRId32 ")", n);
		size_t room = kCalMaxNameBytes - ext.Length() - suffix.Length();
		BString candidate = cut_utf8(BString(stem), room);
		if (candidate.IsEmpty())
			return B_BAD_VALUE;
		candidate << suffix << ext;
		if (!valid_leaf(candidate))
			return B_BAD_VALUE;
		if (reserved != NULL && reserved->find(candidate) != reserved->end())
			continue;
		if (entry_exists(child_path(directory, candidate).String()))
			continue;
		*name = candidate;
		return B_OK;
	}
	return B_FILE_EXISTS;
}


/*static*/ status_t
CalPimStore::SetCollectionAttributes(const char* directory, const char* id,
	int64 lastSync)
{
	if (directory == NULL || id == NULL || id[0] == '\0')
		return B_BAD_VALUE;
	BNode node(directory);
	status_t status = node.InitCheck();
	if (status == B_OK)
		status = write_string(node, CAL_ATTR_PIM_COLLECTION_HREF, id);
	if (status == B_OK) {
		ssize_t bytes = node.WriteAttr(CAL_ATTR_PIM_LAST_SYNC, B_INT64_TYPE,
			0, &lastSync, sizeof(lastSync));
		if (bytes < 0)
			status = (status_t)bytes;
	}
	return status;
}


// #pragma mark - writing


/*static*/ void
CalPimStore::SetWriteFaultForTesting(int32 fault)
{
	sWriteFault.store(fault);
}


/*static*/ status_t
CalPimStore::WriteFile(const CalPimFileWrite& request, CalPimWritten* written)
{
	if (!valid_leaf(request.name) || request.name.ByteAt(0) == '.'
		|| request.mimeType.IsEmpty() || !valid_tag(request.tag)
		|| request.directory.IsEmpty())
		return B_BAD_VALUE;
	if ((size_t)request.content.Length() > kCalMaxFileBytes)
		return B_BUFFER_OVERFLOW;

	std::vector<CarriedAttribute> attributes;
	status_t status = encode_attributes(request.attributes, &attributes);
	if (status != B_OK)
		return status;

	struct stat st;
	if (stat(request.directory.String(), &st) != 0)
		return errno_status();
	if (!S_ISDIR(st.st_mode))
		return B_NOT_A_DIRECTORY;

	BString target = child_path(request.directory.String(),
		request.name.String());
	std::vector<CarriedAttribute> carried;
	if (lstat(target.String(), &st) == 0) {
		if (!request.replace)
			return B_FILE_EXISTS;
		if (!S_ISREG(st.st_mode))
			return B_NOT_ALLOWED;
		status = read_carried(target.String(), request.mapping,
			request.attributes, &carried);
		if (status != B_OK)
			return status;
	} else if (errno != ENOENT)
		return errno_status();

	int32 fault = sWriteFault.exchange(FAULT_NONE);

	BString temp;
	int fd = -1;
	bigtime_t stamp = real_time_clock_usecs();
	for (int attempt = 0; attempt < 100 && fd < 0; attempt++) {
		BString leaf;
		leaf.SetToFormat("%s%s-%" B_PRId64, kTempPrefix,
			request.tag.String(), stamp + attempt);
		temp = child_path(request.directory.String(), leaf.String());
		fd = open(temp.String(), O_WRONLY | O_CREAT | O_EXCL, 0644);
		if (fd < 0 && errno != EEXIST)
			return errno_status();
	}
	if (fd < 0)
		return B_FILE_EXISTS;

	if (fault == FAULT_AFTER_CREATE) {
		close(fd);
		return B_INTERRUPTED;
	}

	size_t length = request.content.Length();
	if (fault == FAULT_PARTIAL_CONTENT)
		length /= 2;
	status = write_all(fd, request.content.String(), length);
	if (status == B_OK && (fault == FAULT_PARTIAL_CONTENT
			|| fault == FAULT_AFTER_CONTENT)) {
		close(fd);
		return B_INTERRUPTED;
	}

	// The carried attributes first: none of them has the name of one
	// written now (is_dropped), so each attribute is written once.
	if (status == B_OK)
		status = write_attributes(fd, carried);
	if (status == B_OK)
		status = write_attributes(fd, attributes);
	if (status == B_OK) {
		ssize_t bytes = fs_write_attr(fd, kTypeAttribute, B_MIME_STRING_TYPE,
			0, request.mimeType.String(), request.mimeType.Length() + 1);
		if (bytes < 0)
			status = errno_status();
	}
	if (status == B_OK && fault == FAULT_AFTER_ATTRIBUTES) {
		close(fd);
		return B_INTERRUPTED;
	}

	if (status == B_OK && fsync(fd) != 0)
		status = errno_status();
	if (close(fd) != 0 && status == B_OK)
		status = errno_status();
	if (status == B_OK && fault == FAULT_BEFORE_RENAME)
		return B_INTERRUPTED;
	if (status == B_OK && rename(temp.String(), target.String()) != 0)
		status = errno_status();
	if (status != B_OK) {
		unlink(temp.String());
		return status;
	}
	if (fault == FAULT_AFTER_RENAME)
		return B_INTERRUPTED;
	sync_directory(request.directory.String());

	if (written != NULL) {
		BEntry entry(target.String());
		status = entry.InitCheck();
		if (status == B_OK)
			status = entry.GetRef(&written->ref);
		if (status == B_OK)
			status = entry.GetNodeRef(&written->node);
	}
	return status;
}


/*static*/ status_t
CalPimStore::WriteEvent(const char* directory, const char* name,
	bool replace, const CalICalComponent& calendar, const char* calendarName,
	const CalPimSyncAttributes& sync, CalPimWritten* written, BString* error)
{
	BString ignored;
	if (error == NULL)
		error = &ignored;

	CalPimFileWrite request;
	request.directory = directory;
	request.name = name;
	request.replace = replace;
	request.mimeType = CAL_EVENT_TYPE;
	request.mapping = CAL_PIM_MAPPING_EVENT;
	request.tag = sync.account;

	status_t status = CalICalendar::Write(calendar, &request.content, error);
	if (status != B_OK)
		return status;
	CalEventAttributes derived;
	status = CalEventAttributes::Derive(calendar, calendarName, &derived,
		error, NULL);
	if (status != B_OK)
		return status;
	status = derived.ToMessage(&request.attributes);
	if (status == B_OK)
		status = sync.AddTo(&request.attributes);
	if (status != B_OK)
		return status;
	return WriteFile(request, written);
}


/*static*/ int32
CalPimStore::RemoveStaleTemporaries(const char* directory, const char* tag)
{
	if (directory == NULL || !valid_tag(BString(tag)))
		return 0;
	BDirectory dir(directory);
	if (dir.InitCheck() != B_OK)
		return 0;
	BString prefix;
	prefix << kTempPrefix << tag << "-";
	int32 removed = 0;
	BEntry entry;
	std::vector<BString> names;
	while (dir.GetNextEntry(&entry, false) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) == B_OK
			&& strncmp(name, prefix.String(), prefix.Length()) == 0)
			names.push_back(name);
	}
	for (size_t i = 0; i < names.size(); i++) {
		if (unlink(child_path(directory, names[i].String()).String()) == 0)
			removed++;
	}
	return removed;
}


// #pragma mark - attribute changes


/*static*/ status_t
CalPimStore::CheckWritable(BNode& node)
{
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	attr_info info;
	status = node.GetAttrInfo(CAL_ATTR_READONLY, &info);
	if (status == B_ENTRY_NOT_FOUND)
		return B_OK;
	if (status != B_OK)
		return status;
	int32 marker = 1;
	status = read_fixed(node, CAL_ATTR_READONLY, B_INT32_TYPE, &marker);
	if (status == B_BAD_TYPE || status == B_BAD_DATA)
		return B_NOT_ALLOWED;
	if (status != B_OK)
		return status;
	return marker != 0 ? B_NOT_ALLOWED : B_OK;
}


/*static*/ status_t
CalPimStore::CheckWritable(const entry_ref& ref)
{
	node_ref directoryRef;
	directoryRef.device = ref.device;
	directoryRef.node = ref.directory;
	BDirectory directory(&directoryRef);
	status_t status = CheckWritable(directory);
	if (status != B_OK)
		return status;
	BNode file(&ref);
	if (file.InitCheck() == B_ENTRY_NOT_FOUND)
		return B_OK;
	return CheckWritable(file);
}


/*static*/ status_t
CalPimStore::ReadSyncAttributes(const entry_ref& ref,
	CalPimSyncAttributes* attributes)
{
	BNode node(&ref);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	return CalPimSyncAttributes::Read(node, attributes);
}


/*static*/ status_t
CalPimStore::SetDirty(const entry_ref& ref, bool dirty)
{
	BNode node(&ref);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	if (dirty)
		return write_int32(node, CAL_ATTR_PIM_DIRTY, 1);
	return remove_attribute(node, CAL_ATTR_PIM_DIRTY);
}


/*static*/ status_t
CalPimStore::SetError(const entry_ref& ref, const char* error)
{
	BNode node(&ref);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	if (error == NULL || error[0] == '\0')
		return remove_attribute(node, CAL_ATTR_PIM_ERROR);
	return write_string(node, CAL_ATTR_PIM_ERROR,
		cut_utf8(BString(error), kMaxErrorBytes));
}


// #pragma mark - editing


namespace {


// The steps an application's edit or create of an item file shares
// (calendar-app.md 4.3): the version check, the sync attributes of an edit,
// the temporary-file tag and the create under a unique name.


static const int32 kCreateRetries = 10;
static const char* const kLocalTag = "local";


bool
is_directory(const char* path)
{
	struct stat st;
	return path != NULL && path[0] != '\0' && stat(path, &st) == 0
		&& S_ISDIR(st.st_mode);
}


// The temporary-file tag of an application's write: the account, else
// "local" (a file nobody has stamped yet).
BString
write_tag(const BString& account)
{
	return valid_tag(account) ? account : BString(kLocalTag);
}


// The node and the sync attributes of an item file.
status_t
read_version(BNode& node, CalPimSyncAttributes* sync, node_ref* nodeRef)
{
	status_t status = node.InitCheck();
	if (status == B_OK)
		status = node.GetNodeRef(nodeRef);
	if (status == B_OK)
		status = CalPimSyncAttributes::Read(node, sync);
	return status;
}


// Whether an edit may replace node, whose sync attributes it reads:
// B_NOT_ALLOWED for a read-only item, B_MISMATCHED_VALUES when its
// PIM:href, PIM:hash or node is not the one the editor loaded.
status_t
check_edit(BNode& node, const BString& href, const BString& hash,
	const node_ref& expected, CalPimSyncAttributes* sync)
{
	node_ref current;
	status_t status = read_version(node, sync, &current);
	if (status != B_OK)
		return status;
	if (sync->readonly)
		return B_NOT_ALLOWED;
	if (sync->href != href || sync->hash != hash || current != expected)
		return B_MISMATCHED_VALUES;
	return B_OK;
}


// The sync attributes an edit writes: the old ones with the base hash
// kept, the error cleared and the dirty mark set.
CalPimSyncAttributes
edited_sync(const CalPimSyncAttributes& old)
{
	CalPimSyncAttributes sync(old);
	sync.error = "";
	sync.dirty = true;
	return sync;
}


// The directory and leaf name of ref.
status_t
split_ref(const entry_ref& ref, BString* directory, BString* name)
{
	BPath path(&ref);
	BPath parent;
	status_t status = path.InitCheck();
	if (status == B_OK)
		status = path.GetParent(&parent);
	if (status != B_OK)
		return status;
	*directory = parent.Path();
	*name = path.Leaf();
	return B_OK;
}


// Writes request as a new file "<stem><extension>" of its directory, made
// unique; a name taken between the check and the write is retried with
// the next one, at most kCreateRetries times.
status_t
create_unique(CalPimFileWrite& request, const char* stem,
	const char* extension, CalPimWritten* written)
{
	request.replace = false;
	std::set<BString> tried;
	status_t status = B_FILE_EXISTS;
	for (int32 attempt = 0; attempt <= kCreateRetries
			&& status == B_FILE_EXISTS; attempt++) {
		status = CalPimStore::UniqueName(request.directory.String(), stem,
			extension, &tried, &request.name);
		if (status != B_OK)
			return status;
		tried.insert(request.name);
		status = CalPimStore::WriteFile(request, written);
	}
	return status;
}


// What an editor loaded of the file at ref: its PIM:href, PIM:hash and
// node (CalPimEventVersion).
template<typename Version>
status_t
read_item_version(const entry_ref& ref, Version* version)
{
	if (version == NULL)
		return B_BAD_VALUE;
	BNode node(&ref);
	CalPimSyncAttributes sync;
	node_ref nodeRef;
	status_t status = read_version(node, &sync, &nodeRef);
	if (status != B_OK)
		return status;
	version->href = sync.href;
	version->hash = sync.hash;
	version->node = nodeRef;
	return B_OK;
}


static const char* const kEventLastModified = "CAL:last_modified";


}	// namespace


/*static*/ status_t
CalPimStore::ReadEventVersion(const entry_ref& ref, CalPimEventVersion* version)
{
	return read_item_version(ref, version);
}


/*static*/ status_t
CalPimStore::SaveEventEdit(const entry_ref& ref,
	const CalPimEventVersion& expected, const CalICalComponent& calendar,
	const char* calendarName, CalPimWritten* written, BString* error)
{
	BString ignored;
	if (error == NULL)
		error = &ignored;

	CalPimFileWrite request;
	status_t status = CalICalendar::Write(calendar, &request.content, error);
	if (status != B_OK)
		return status;
	CalEventAttributes derived;
	status = CalEventAttributes::Derive(calendar, calendarName, &derived,
		error, NULL);
	if (status != B_OK)
		return status;
	if ((size_t)request.content.Length() > kCalMaxFileBytes)
		return B_BUFFER_OVERFLOW;

	BNode node(&ref);
	CalPimSyncAttributes sync;
	status = check_edit(node, expected.href, expected.hash, expected.node,
		&sync);
	if (status != B_OK)
		return status;
	// Not in the content (a sync writes it from its source's
	// modification time), so the mapping would drop it.
	int64 lastModified;
	status = read_fixed(node, kEventLastModified, B_INT64_TYPE,
		&lastModified);
	if (status == B_OK) {
		derived.hasLastModified = true;
		derived.lastModified = lastModified;
	} else if (status != B_ENTRY_NOT_FOUND)
		return status;

	status = split_ref(ref, &request.directory, &request.name);
	if (status != B_OK)
		return status;
	request.replace = true;
	request.mimeType = CAL_EVENT_TYPE;
	request.mapping = CAL_PIM_MAPPING_EVENT;
	request.tag = write_tag(sync.account);

	status = derived.ToMessage(&request.attributes);
	// An event of a local calendar has no identity and gets none.
	if (status == B_OK && (!sync.account.IsEmpty() || !sync.href.IsEmpty()))
		status = edited_sync(sync).AddTo(&request.attributes);
	if (status != B_OK)
		return status;
	return WriteFile(request, written);
}


/*static*/ status_t
CalPimStore::CreateLocalEvent(const char* directory, const char* accountId,
	const CalICalComponent& calendar, const char* calendarName,
	CalPimWritten* written, BString* error)
{
	BString ignored;
	if (error == NULL)
		error = &ignored;
	BString account(accountId != NULL ? accountId : "");
	if (!is_directory(directory)
		|| (!account.IsEmpty() && !valid_tag(account)))
		return B_BAD_VALUE;

	CalPimFileWrite request;
	request.directory = directory;
	request.mimeType = CAL_EVENT_TYPE;
	request.mapping = CAL_PIM_MAPPING_EVENT;
	request.tag = write_tag(account);

	status_t status = CalICalendar::Write(calendar, &request.content, error);
	if (status != B_OK)
		return status;
	CalEventAttributes derived;
	if (CalEventAttributes::Derive(calendar, calendarName, &derived, error,
			NULL) != B_OK)
		return B_BAD_VALUE;
	status = derived.ToMessage(&request.attributes);
	if (status == B_OK && !account.IsEmpty()) {
		CalPimSyncAttributes sync;
		sync.account = account;
		sync.dirty = true;
		status = sync.AddTo(&request.attributes);
	}
	if (status != B_OK)
		return status;

	static const char* const kExtension = ".ics";
	BString stem = EventFileName(derived.start, derived.summary.String());
	if (stem.EndsWith(kExtension))
		stem.Truncate(stem.Length() - strlen(kExtension));
	return create_unique(request, stem.String(), kExtension, written);
}


// #pragma mark - Trash


/*static*/ status_t
CalPimStore::TrashDirectories(std::vector<BPath>* directories)
{
	if (directories == NULL)
		return B_BAD_VALUE;
	directories->clear();
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		BPath path;
		struct stat st;
		if (find_directory(B_TRASH_DIRECTORY, &path, false, &volume) == B_OK
			&& stat(path.Path(), &st) == 0 && S_ISDIR(st.st_mode))
			directories->push_back(path);
	}
	return B_OK;
}


/*static*/ status_t
CalPimStore::MoveToTrash(const entry_ref& ref, const char* trashDirectory,
	entry_ref* result)
{
	BEntry entry(&ref);
	BPath original;
	status_t status = entry.InitCheck();
	if (status == B_OK)
		status = entry.GetPath(&original);
	if (status != B_OK)
		return status;

	BPath trash;
	if (trashDirectory != NULL && trashDirectory[0] != '\0')
		status = trash.SetTo(trashDirectory);
	else {
		BVolume volume(ref.device);
		status = volume.InitCheck();
		if (status == B_OK)
			status = find_directory(B_TRASH_DIRECTORY, &trash, true, &volume);
	}
	if (status != B_OK)
		return status;
	BDirectory directory(trash.Path());
	status = directory.InitCheck();
	if (status != B_OK)
		return status;

	BString leaf(original.Leaf());
	BString stem(leaf);
	BString extension;
	if (ends_with(leaf.String(), ".ics", false) && leaf.Length() > 4) {
		stem.Truncate(leaf.Length() - 4);
		extension = ".ics";
	}
	BString name;
	status = UniqueName(trash.Path(), stem.String(), extension.String(), NULL,
		&name);
	if (status != B_OK)
		return status;

	// Put Back moves it to where it was.
	BNode node(&ref);
	status = node.InitCheck();
	if (status == B_OK)
		status = write_string(node, kTrackerOriginalPath,
			BString(original.Path()));
	node.Unset();
	if (status != B_OK)
		return status;
	status = entry.MoveTo(&directory, name.String());
	if (status == B_OK && result != NULL)
		status = entry.GetRef(result);
	return status;
}
