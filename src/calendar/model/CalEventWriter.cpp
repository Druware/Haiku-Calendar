/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalEventWriter.h"

#include <strings.h>

#include <string>

#include <Directory.h>
#include <File.h>
#include <Node.h>
#include <Path.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/Util.h>

#include "CalClock.h"
#include "CalSources.h"
#include "CalTime.h"


namespace {


// Reads and parses the file at ref.
status_t
read_calendar(const entry_ref& ref, CalICalComponent* calendar, BString* error)
{
	BFile file(&ref, B_READ_ONLY);
	status_t status = file.InitCheck();
	off_t size = 0;
	if (status == B_OK)
		status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size > (off_t)kCalMaxFileBytes)
		return B_BUFFER_OVERFLOW;
	std::string text((size_t)size, '\0');
	if (size > 0) {
		ssize_t bytes = file.ReadAt(0, &text[0], (size_t)size);
		if (bytes < 0)
			return (status_t)bytes;
		if (bytes != (ssize_t)size)
			return B_IO_ERROR;
	}
	return CalICalendar::Parse(text.data(), text.size(), calendar, error);
}


// CalPimStore::CheckWritable of the directory of ref (ref need not
// exist).
status_t
check_directory(const entry_ref& ref)
{
	node_ref directoryRef;
	directoryRef.device = ref.device;
	directoryRef.node = ref.directory;
	BDirectory directory(&directoryRef);
	return CalPimStore::CheckWritable(directory);
}


bool
same_version(const CalPimEventVersion& a, const CalPimEventVersion& b)
{
	return a.href == b.href && a.hash == b.hash && a.node == b.node;
}


// Renames the file at from to to's directory and name (never over an
// existing entry: B_FILE_EXISTS).
status_t
move_entry(const entry_ref& from, const entry_ref& to, entry_ref* result)
{
	BEntry entry(&from);
	node_ref directoryNode;
	directoryNode.device = to.device;
	directoryNode.node = to.directory;
	BDirectory directory(&directoryNode);
	status_t status = entry.InitCheck();
	if (status == B_OK)
		status = directory.InitCheck();
	if (status == B_OK)
		status = entry.MoveTo(&directory, to.name, false);
	if (status == B_OK)
		status = entry.GetRef(result);
	return status;
}


// A free name in directory for a file named leaf elsewhere, with the
// " (2)" rule of CalPimStore::UniqueName.
status_t
unique_ref(const char* directory, const char* leaf, entry_ref* ref)
{
	BString stem(leaf);
	BString extension;
	if (stem.Length() > 4
		&& strcasecmp(stem.String() + stem.Length() - 4, ".ics") == 0) {
		extension.SetTo(stem.String() + stem.Length() - 4);
		stem.Truncate(stem.Length() - 4);
	}
	BString name;
	status_t status = CalPimStore::UniqueName(directory, stem.String(),
		extension.String(), NULL, &name);
	if (status != B_OK)
		return status;
	BPath path(directory, name.String());
	status = path.InitCheck();
	BEntry entry;
	if (status == B_OK)
		status = entry.SetTo(path.Path());
	if (status == B_OK)
		status = entry.GetRef(ref);
	return status;
}


}	// namespace


CalWriteResult::CalWriteResult()
	:
	kind(CAL_WRITE_EDIT)
{
}


CalEventWriter::CalEventWriter(const CalZone& zone, const CalClock& clock)
	:
	fZone(zone),
	fClock(clock)
{
}


void
CalEventWriter::SetTrashDirectory(const char* path)
{
	fTrashDirectory = path != NULL ? path : "";
}


status_t
CalEventWriter::Load(const entry_ref& ref, CalLoadedEvent* loaded,
	BString* error) const
{
	if (loaded == NULL)
		return B_BAD_VALUE;
	BString ignored;
	if (error == NULL)
		error = &ignored;

	// The version first: if a pull replaces the file before the content is
	// read, the newer content pairs with the older version and the next
	// save is refused, never the other way round.
	CalLoadedEvent result;
	status_t status = CalPimStore::ReadEventVersion(ref, &result.version);
	if (status == B_OK)
		status = read_calendar(ref, &result.calendar, error);
	if (status == B_OK)
		status = CalPimStore::ReadSyncAttributes(ref, &result.sync);
	if (status == B_OK)
		status = _CalendarName(ref, &result.calendarName);
	if (status == B_OK) {
		status = CalPimStore::CheckWritable(ref);
		result.sourceReadOnly = status == B_NOT_ALLOWED;
		if (result.sourceReadOnly)
			status = B_OK;
	}
	if (status == B_OK && result.sourceReadOnly) {
		// The sync program derived these with a zone resolver the apps do
		// not have (TZ is process-global); unreadable means none.
		BNode node(&ref);
		if (node.InitCheck() == B_OK)
			CalEventAttributes::Read(node, &result.stored);
	}
	if (status == B_OK) {
		status = CalEventDraft::FromCalendar(result.calendar, fZone,
			&result.draft, result.sourceReadOnly ? &result.stored : NULL);
	}
	if (status == B_OK)
		*loaded = result;
	return status;
}


status_t
CalEventWriter::Update(const entry_ref& ref, const CalEventDraft& draft,
	const CalPimEventVersion& baseVersion, CalWriteResult* result,
	const CalSource* calendar)
{
	if (result == NULL || draft.Validate() != CAL_DRAFT_VALID)
		return B_BAD_VALUE;

	CalWriteResult written;
	written.kind = CAL_WRITE_EDIT;
	written.previousRef = ref;
	written.ref = ref;
	status_t status = read_calendar(ref, &written.before, &written.error);
	if (status == B_OK)
		status = _CalendarName(ref, &written.calendarNameBefore);
	if (status == B_OK) {
		written.after = written.before;
		status = draft.ApplyTo(&written.after, fZone);
	}
	written.calendarNameAfter = written.calendarNameBefore;

	entry_ref target;
	bool move = false;
	if (status == B_OK && calendar != NULL) {
		BDirectory directory(calendar->path.String());
		node_ref directoryNode;
		status = directory.InitCheck();
		if (status == B_OK)
			status = directory.GetNodeRef(&directoryNode);
		if (status == B_OK && (directoryNode.device != ref.device
				|| directoryNode.node != ref.directory)) {
			move = true;
			written.calendarNameAfter = calendar->calendarName;
			status = unique_ref(calendar->path.String(), ref.name, &target);
		}
	}
	if (status == B_OK) {
		status = Save(ref, baseVersion, written.after,
			written.calendarNameAfter.String(), move ? &target : NULL,
			&written.ref, &written.version, &written.error);
	}
	if (status != B_OK) {
		result->ref = written.ref;
		result->error = written.error;
		return status;
	}
	*result = written;
	return B_OK;
}


status_t
CalEventWriter::Create(const CalSource& calendar, const CalEventDraft& draft,
	CalWriteResult* result)
{
	if (result == NULL || draft.Validate() != CAL_DRAFT_VALID)
		return B_BAD_VALUE;

	// Only the marker is refused here: a missing directory is
	// CreateLocalEvent's B_BAD_VALUE.
	BNode directory(calendar.path.String());
	if (CalPimStore::CheckWritable(directory) == B_NOT_ALLOWED)
		return B_NOT_ALLOWED;

	CalWriteResult written;
	written.kind = CAL_WRITE_CREATE;
	written.calendarNameAfter = calendar.calendarName;
	CalICalendar::InitCalendar(&written.after);

	CalICalDateTime stamp;
	status_t status = CalICalendar::FromEpoch(fClock.Now(), &stamp);
	if (status != B_OK)
		return status;
	CalICalComponent event("VEVENT");
	CalICalProperty uid("UID", "");
	uid.SetText(CalNewUuid().String());
	event.AddProperty(uid);
	event.AddProperty(CalICalendar::DateTimeProperty("DTSTAMP", stamp));
	written.after.AddComponent(event);
	status = draft.ApplyTo(&written.after, fZone);
	if (status != B_OK)
		return status;

	// No account id: a local calendar's event stays without PIM:*.
	CalPimWritten done;
	status = CalPimStore::CreateLocalEvent(calendar.path.String(), "",
		written.after, calendar.calendarName.String(), &done, &written.error);
	if (status != B_OK) {
		result->error = written.error;
		return status;
	}
	written.ref = done.ref;
	written.previousRef = done.ref;
	// Unreadable right after the write (it was replaced or removed): an
	// empty version, so the next save of it is refused as a mismatch.
	if (CalPimStore::ReadEventVersion(done.ref, &written.version) != B_OK)
		written.version = CalPimEventVersion();
	*result = written;
	return B_OK;
}


status_t
CalEventWriter::Delete(const entry_ref& ref, CalWriteResult* result)
{
	if (result == NULL)
		return B_BAD_VALUE;
	CalPimSyncAttributes sync;
	status_t status = CalPimStore::ReadSyncAttributes(ref, &sync);
	if (status != B_OK)
		return status;
	// A synced series is not changed here (P5 3.10).
	if (sync.readonly)
		return B_NOT_ALLOWED;

	CalWriteResult written;
	written.kind = CAL_WRITE_DELETE;
	written.previousRef = ref;
	status = Trash(ref, &written.ref);
	if (status != B_OK)
		return status;
	*result = written;
	return B_OK;
}


status_t
CalEventWriter::Save(const entry_ref& ref, const CalPimEventVersion& expected,
	const CalICalComponent& calendar, const char* calendarName,
	const entry_ref* moveTo, entry_ref* written, CalPimEventVersion* version,
	BString* error)
{
	if (written == NULL || version == NULL)
		return B_BAD_VALUE;
	BString ignored;
	if (error == NULL)
		error = &ignored;
	*written = ref;

	status_t writable = CalPimStore::CheckWritable(ref);
	if (writable == B_OK && moveTo != NULL)
		writable = check_directory(*moveTo);
	if (writable != B_OK)
		return writable;

	entry_ref target = ref;
	bool moved = false;
	if (moveTo != NULL && !(*moveTo == ref)) {
		// Only a file without a sync identity may change calendar: a sync
		// has no move between calendars (section 4.1).
		CalPimSyncAttributes sync;
		CalPimEventVersion current;
		status_t status = CalPimStore::ReadSyncAttributes(ref, &sync);
		if (status != B_OK)
			return status;
		if (sync.readonly || !sync.account.IsEmpty() || !sync.href.IsEmpty())
			return B_NOT_ALLOWED;
		status = CalPimStore::ReadEventVersion(ref, &current);
		if (status != B_OK)
			return status;
		if (!same_version(current, expected))
			return B_MISMATCHED_VALUES;
		status = move_entry(ref, *moveTo, &target);
		if (status != B_OK)
			return status;
		moved = true;
	}

	CalPimWritten done;
	status_t status = CalPimStore::SaveEventEdit(target, expected, calendar,
		calendarName, &done, error);
	if (status != B_OK) {
		if (moved) {
			entry_ref back;
			// If it cannot go back, *written says where it is.
			if (move_entry(target, ref, &back) != B_OK)
				*written = target;
		}
		return status;
	}
	*written = done.ref;
	// As in Create: an unreadable version makes the next save a mismatch.
	if (CalPimStore::ReadEventVersion(done.ref, version) != B_OK)
		*version = CalPimEventVersion();
	return B_OK;
}


status_t
CalEventWriter::Trash(const entry_ref& ref, entry_ref* trashed)
{
	if (trashed == NULL)
		return B_BAD_VALUE;
	status_t status = CalPimStore::CheckWritable(ref);
	if (status != B_OK)
		return status;
	return CalPimStore::MoveToTrash(ref,
		fTrashDirectory.IsEmpty() ? NULL : fTrashDirectory.String(), trashed);
}


status_t
CalEventWriter::PutBack(const entry_ref& trashed, const entry_ref& original,
	entry_ref* restored)
{
	if (restored == NULL)
		return B_BAD_VALUE;
	status_t status = CalPimStore::CheckWritable(trashed);
	if (status == B_OK)
		status = check_directory(original);
	if (status != B_OK)
		return status;
	return move_entry(trashed, original, restored);
}


// CAL:calendar of the file, else the name of its directory.
status_t
CalEventWriter::_CalendarName(const entry_ref& ref, BString* name) const
{
	BNode node(&ref);
	CalEventAttributes attributes;
	status_t status = node.InitCheck();
	if (status == B_OK)
		status = CalEventAttributes::Read(node, &attributes);
	if (status != B_OK)
		return status;
	if (!attributes.calendar.IsEmpty()) {
		*name = attributes.calendar;
		return B_OK;
	}
	BEntry entry(&ref);
	BEntry parent;
	char leaf[B_FILE_NAME_LENGTH];
	status = entry.InitCheck();
	if (status == B_OK)
		status = entry.GetParent(&parent);
	if (status == B_OK)
		status = parent.GetName(leaf);
	if (status == B_OK)
		*name = leaf;
	return status;
}
