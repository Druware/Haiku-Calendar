/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalQuery.h"

#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#include <new>

#include <Entry.h>
#include <Node.h>
#include <Path.h>
#include <Query.h>
#include <TypeConstants.h>
#include <Volume.h>
#include <fs_index.h>
#include <fs_query.h>

#include <HaikuCalendar/PimFiles.h>

#include "CalEvent.h"
#include "CalEventReader.h"


namespace {


const char* const kStartAttribute = "CAL:start";
const char* const kEndAttribute = "CAL:end";


bool
starts_before(const entry_ref& ref, int64 to)
{
	BNode node(&ref);
	int64 start;
	return node.InitCheck() == B_OK
		&& node.ReadAttr(kStartAttribute, B_INT64_TYPE, 0, &start,
			sizeof(start)) == (ssize_t)sizeof(start)
		&& start < to;
}


// path normalised ("." and ".." removed, symbolic links resolved), the
// last component included when it exists; false when it cannot be
// normalised. BPath's own normalisation does not traverse a link in the
// last component, so a calendar root that is a link to another volume
// (~/calendar -> /OtherVolume/calendar) would never compare equal to the
// paths of the files below it, which entry_refs give on the volume itself.
bool
resolved_path(const char* path, BString* resolved)
{
	BEntry entry(path, true);
	BPath result;
	if (entry.InitCheck() == B_OK && entry.Exists()
		&& entry.GetPath(&result) == B_OK) {
		*resolved = result.Path();
		return true;
	}
	if (result.SetTo(path, NULL, true) != B_OK)
		return false;
	*resolved = result.Path();
	return true;
}


bool
is_below(const char* path, const BString& directory)
{
	int32 length = directory.Length();
	return length > 0 && strncmp(path, directory.String(), length) == 0
		&& path[length] == '/';
}


}	// namespace


// #pragma mark - CalQuerySource


CalQuerySource::~CalQuerySource()
{
}


status_t
CalQuerySource::Read(const entry_ref& ref, CalEvent* event)
{
	return CalEventReader::Read(ref, event);
}


bool
CalQuerySource::IndicesPresent()
{
	return true;
}


// #pragma mark - CalBQuerySource


CalBQuerySource::CalBQuerySource(dev_t device, CalQueryMode mode)
	:
	fDevice(device),
	fMode(mode),
	fLive(NULL)
{
}


CalBQuerySource::~CalBQuerySource()
{
	StopLive();
}


status_t
CalBQuerySource::DeviceOf(const char* path, dev_t* device)
{
	if (path == NULL || device == NULL)
		return B_BAD_VALUE;
	struct stat info;
	if (stat(path, &info) != 0)
		return errno;
	*device = info.st_dev;
	return B_OK;
}


status_t
CalBQuerySource::Fetch(int64 from, int64 to, std::vector<CalQueryHit>* hits)
{
	BQuery query;
	return _Open(&query, from, to, NULL, hits);
}


status_t
CalBQuerySource::StartLive(int64 from, int64 to, const BMessenger& target,
	std::vector<CalQueryHit>* hits)
{
	StopLive();
	BQuery* query = new(std::nothrow) BQuery;
	if (query == NULL)
		return B_NO_MEMORY;
	status_t status = _Open(query, from, to, &target, hits);
	if (status != B_OK) {
		delete query;
		return status;
	}
	fLive = query;
	return B_OK;
}


void
CalBQuerySource::StopLive()
{
	delete fLive;
	fLive = NULL;
}


bool
CalBQuerySource::IndicesPresent()
{
	index_info info;
	return fs_stat_index(fDevice, kStartAttribute, &info) == 0
		&& fs_stat_index(fDevice, kEndAttribute, &info) == 0;
}


status_t
CalBQuerySource::_Open(BQuery* query, int64 from, int64 to,
	const BMessenger* target, std::vector<CalQueryHit>* hits)
{
	if (hits == NULL)
		return B_BAD_VALUE;
	hits->clear();

	BVolume volume(fDevice);
	status_t status = volume.InitCheck();
	if (status != B_OK)
		return status;
	if ((status = query->SetVolume(&volume)) != B_OK
		|| (status = query->PushAttr(kEndAttribute)) != B_OK
		|| (status = query->PushInt64(from)) != B_OK
		|| (status = query->PushOp(B_GT)) != B_OK)
		return status;
	if (fMode == CAL_QUERY_COMPOUND) {
		if ((status = query->PushAttr(kStartAttribute)) != B_OK
			|| (status = query->PushInt64(to)) != B_OK
			|| (status = query->PushOp(B_LT)) != B_OK
			|| (status = query->PushOp(B_AND)) != B_OK)
			return status;
	}
	if (target != NULL) {
		if ((status = query->SetTarget(*target)) != B_OK
			|| (status = query->SetFlags(B_QUERY_WATCH_ALL)) != B_OK)
			return status;
	}
	if ((status = query->Fetch()) != B_OK)
		return status;

	// Room for a few entries per call; a dirent carries its name.
	char buffer[4096];
	dirent* entries = (dirent*)buffer;
	while (true) {
		int32 count = query->GetNextDirents(entries, sizeof(buffer));
		if (count < 0)
			return count;
		if (count == 0)
			break;
		dirent* entry = entries;
		for (int32 i = 0; i < count; i++) {
			CalQueryHit hit;
			hit.ref = entry_ref(entry->d_pdev, entry->d_pino, entry->d_name);
			hit.node.device = entry->d_dev;
			hit.node.node = entry->d_ino;
			if (fMode == CAL_QUERY_COMPOUND || starts_before(hit.ref, to))
				hits->push_back(hit);
			entry = (dirent*)((uint8*)entry + entry->d_reclen);
		}
	}
	return B_OK;
}


// #pragma mark - CalHitFilter


CalHitFilter::CalHitFilter()
{
}


CalHitFilter::CalHitFilter(const char* root,
	const std::vector<BString>& trash)
{
	SetRoot(root);
	SetTrashDirectories(trash);
}


void
CalHitFilter::SetRoot(const char* root)
{
	if (root == NULL || !resolved_path(root, &fRoot))
		fRoot = root;
	if (fRoot == "/")
		fRoot = "";
}


void
CalHitFilter::SetTrashDirectories(const std::vector<BString>& trash)
{
	fTrash.clear();
	for (size_t i = 0; i < trash.size(); i++) {
		BString path;
		if (resolved_path(trash[i].String(), &path))
			fTrash.push_back(path);
		else
			fTrash.push_back(trash[i]);
	}
}


bool
CalHitFilter::Accept(const char* path, BString* sourceKey) const
{
	if (path == NULL || !is_below(path, fRoot))
		return false;
	for (size_t i = 0; i < fTrash.size(); i++) {
		if (is_below(path, fTrash[i]))
			return false;
	}

	// Exactly <account>/<calendar>/<file>, none of them hidden.
	const char* rest = path + fRoot.Length() + 1;
	const char* parts[3];
	int32 count = 0;
	const char* part = rest;
	while (true) {
		const char* slash = strchr(part, '/');
		if (*part == '\0' || *part == '/' || *part == '.' || count == 3)
			return false;
		parts[count++] = part;
		if (slash == NULL)
			break;
		part = slash + 1;
	}
	if (count != 3)
		return false;
	if (sourceKey != NULL)
		sourceKey->SetTo(rest, parts[2] - rest - 1);
	return true;
}


bool
CalHitFilter::Accept(const entry_ref& ref, BString* sourceKey) const
{
	BPath path;
	if (path.SetTo(&ref) != B_OK)
		return false;
	return Accept(path.Path(), sourceKey);
}


std::vector<BString>
CalHitFilter::SystemTrashDirectories()
{
	std::vector<BString> result;
	std::vector<BPath> directories;
	if (CalPimStore::TrashDirectories(&directories) == B_OK) {
		for (size_t i = 0; i < directories.size(); i++)
			result.push_back(directories[i].Path());
	}
	return result;
}
