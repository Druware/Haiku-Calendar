/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalImport.h"

#include <string.h>
#include <strings.h>

#include <Entry.h>
#include <File.h>
#include <Mime.h>
#include <Node.h>
#include <Path.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/Util.h>
#include <HaikuCalendar/PimFiles.h>

#include "CalEventWriter.h"
#include "CalSettings.h"
#include "CalSources.h"
#include "CalTime.h"


namespace {


// path normalised ("." and ".." removed, symbolic links resolved), the
// last component included when it exists; false when it cannot be
// normalised. BPath's own normalisation does not traverse a link in the
// last component, so a calendar root that is a link to another volume
// (~/calendar -> /OtherVolume/calendar) would never compare equal to the
// paths of the files below it, which entry_refs give on the volume itself.
bool
resolved_import_path(const char* path, BString* resolved)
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


// The properties that make a VEVENT a series or a part of one.
const char* const kRepeatProperties[] = {
	"RRULE", "RDATE", "EXRULE", "RECURRENCE-ID"
};


bool
is_repeating(const CalICalComponent& event)
{
	for (size_t i = 0; i < sizeof(kRepeatProperties)
			/ sizeof(kRepeatProperties[0]); i++) {
		if (event.Property(kRepeatProperties[i]) != NULL)
			return true;
	}
	return false;
}


// A floating DTSTART or DTEND read as wall-clock time in zone and written
// as UTC. A DATE, a UTC value, a value with a TZID and one that does not
// parse are left as they are (Derive judges them).
void
anchor_floating(CalICalComponent* event, const CalZone& zone)
{
	std::vector<CalICalProperty>& properties = event->Properties();
	for (size_t i = 0; i < properties.size(); i++) {
		CalICalProperty& property = properties[i];
		if (property.Name() != "DTSTART" && property.Name() != "DTEND")
			continue;
		CalICalDateTime value;
		if (CalICalendar::ParseDateTime(property, &value) != B_OK
			|| value.dateOnly || !value.IsFloating())
			continue;
		CalDateTime local(CalDate(value.year, value.month, value.day),
			value.hour, value.minute, value.second);
		if (!local.IsValid())
			continue;
		CalICalDateTime utc;
		if (CalICalendar::FromEpoch(zone.ToUtc(local), &utc) != B_OK)
			continue;
		BString name(property.Name());
		properties[i] = CalICalendar::DateTimeProperty(name.String(), utc);
	}
}


// The TZID parameter values of the event's properties.
void
zones_named(const CalICalComponent& event, std::vector<BString>* zones)
{
	const std::vector<CalICalProperty>& properties = event.Properties();
	for (size_t i = 0; i < properties.size(); i++) {
		const char* tzid = properties[i].Parameter("TZID");
		if (tzid == NULL || tzid[0] == '\0')
			continue;
		bool known = false;
		for (size_t j = 0; j < zones->size() && !known; j++)
			known = (*zones)[j] == tzid;
		if (!known)
			zones->push_back(tzid);
	}
}


// The TZID of a raw VTIMEZONE: its first line "TZID:<value>" or
// "TZID;<parameters>:<value>" outside a nested component.
BString
vtimezone_id(const CalICalComponent& component)
{
	const std::vector<BString>& lines = component.RawLines();
	int32 depth = 0;
	for (size_t i = 0; i < lines.size(); i++) {
		const BString& line = lines[i];
		if (line.IFindFirst("BEGIN:") == 0) {
			depth++;
			continue;
		}
		if (line.IFindFirst("END:") == 0) {
			depth--;
			continue;
		}
		if (depth != 0 || line.Length() < 5
			|| strncasecmp(line.String(), "TZID", 4) != 0
			|| (line[4] != ':' && line[4] != ';'))
			continue;
		int32 colon = line.FindFirst(':');
		if (colon < 0)
			return BString();
		BString value;
		line.CopyInto(value, colon + 1, line.Length() - colon - 1);
		return value;
	}
	return BString();
}


bool
is_absent(status_t status)
{
	return status == B_ENTRY_NOT_FOUND || status == B_NAME_NOT_FOUND;
}


}	// namespace


// #pragma mark - CalImportItem


CalImportItem::CalImportItem()
	:
	index(-1),
	problem(CAL_IMPORT_OK),
	hasTimes(false),
	start(0),
	end(0),
	allDay(false)
{
}


// #pragma mark - CalImport


/*static*/ status_t
CalImport::ReadFile(const entry_ref& ref, BString* text)
{
	if (text == NULL)
		return B_BAD_VALUE;
	BEntry entry(&ref, true);
	status_t status = entry.InitCheck();
	if (status == B_OK && !entry.Exists())
		status = B_ENTRY_NOT_FOUND;
	if (status != B_OK)
		return status;
	if (!entry.IsFile())
		return B_BAD_VALUE;
	BFile file(&entry, B_READ_ONLY);
	off_t size = 0;
	status = file.InitCheck();
	if (status == B_OK)
		status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size > kMaxFileBytes)
		return B_BUFFER_OVERFLOW;
	BString content;
	if (size > 0) {
		char* buffer = content.LockBuffer((int32)size);
		if (buffer == NULL)
			return B_NO_MEMORY;
		ssize_t read = file.ReadAt(0, buffer, size);
		content.UnlockBuffer(read >= 0 ? (int32)read : 0);
		if (read < 0)
			return (status_t)read;
		// Shorter than its size: it changed while it was read.
		if (read != size)
			return B_IO_ERROR;
	}
	*text = content;
	return B_OK;
}


/*static*/ status_t
CalImport::Parse(const char* text, size_t length, const CalZone& zone,
	std::vector<CalImportItem>* items, BString* error)
{
	if (items == NULL || error == NULL)
		return B_BAD_VALUE;
	items->clear();
	error->Truncate(0);
	CalICalComponent root;
	status_t status = CalICalendar::Parse(text, length, &root, error);
	if (status != B_OK)
		return status;

	std::vector<const CalICalComponent*> zones
		= root.ComponentsNamed("VTIMEZONE");
	std::vector<const CalICalComponent*> events
		= root.ComponentsNamed("VEVENT");
	for (size_t i = 0; i < events.size(); i++) {
		CalImportItem item;
		item.index = (int32)i;
		CalICalComponent event(*events[i]);
		if (is_repeating(event))
			item.problem = CAL_IMPORT_REPEATING;
		anchor_floating(&event, zone);

		CalICalendar::InitCalendar(&item.calendar);
		std::vector<BString> named;
		zones_named(event, &named);
		for (size_t j = 0; j < zones.size(); j++) {
			BString id = vtimezone_id(*zones[j]);
			for (size_t k = 0; k < named.size(); k++) {
				if (!id.IsEmpty() && id == named[k]) {
					item.calendar.AddComponent(*zones[j]);
					break;
				}
			}
		}
		item.calendar.AddComponent(event);

		const CalICalProperty* summary = event.Property("SUMMARY");
		if (summary != NULL)
			item.summary = summary->Text();
		const CalICalProperty* location = event.Property("LOCATION");
		if (location != NULL)
			item.location = location->Text();

		CalEventAttributes attributes;
		BString derived;
		if (CalEventAttributes::Derive(item.calendar, "", &attributes,
				&derived) == B_OK && attributes.hasStart) {
			item.hasTimes = true;
			item.start = attributes.start;
			item.end = attributes.end;
			item.allDay = attributes.allDay;
		} else if (item.problem == CAL_IMPORT_OK) {
			item.problem = CAL_IMPORT_UNUSABLE;
			item.error = derived;
		}
		items->push_back(item);
	}
	return B_OK;
}


/*static*/ int32
CalImport::CountAddable(const std::vector<CalImportItem>& items)
{
	int32 count = 0;
	for (size_t i = 0; i < items.size(); i++) {
		if (items[i].problem == CAL_IMPORT_OK)
			count++;
	}
	return count;
}


/*static*/ status_t
CalImport::MakeEvent(const CalImportItem& item, int64 now,
	CalICalComponent* calendar)
{
	if (calendar == NULL)
		return B_BAD_VALUE;
	if (item.problem != CAL_IMPORT_OK)
		return B_NOT_ALLOWED;
	CalICalComponent result(item.calendar);
	CalICalComponent* event = NULL;
	std::vector<CalICalComponent>& components = result.Components();
	for (size_t i = 0; i < components.size(); i++) {
		if (components[i].Name() == "VEVENT") {
			event = &components[i];
			break;
		}
	}
	if (event == NULL)
		return B_BAD_DATA;

	CalICalDateTime stamp;
	status_t status = CalICalendar::FromEpoch(now, &stamp);
	if (status != B_OK)
		return status;
	CalICalProperty uid("UID", "");
	uid.SetText(CalNewUuid().String());
	event->SetProperty(uid);
	event->SetProperty(CalICalendar::DateTimeProperty("DTSTAMP", stamp));
	*calendar = result;
	return B_OK;
}


/*static*/ status_t
CalImport::Add(const CalImportItem& item, const CalSource& calendar,
	int64 now, CalWriteResult* result)
{
	if (result == NULL || calendar.path.IsEmpty())
		return B_BAD_VALUE;
	// A subscription's mirror is never written (CalEventWriter.h); other
	// errors are CreateLocalEvent's.
	BNode directory(calendar.path.String());
	if (CalPimStore::CheckWritable(directory) == B_NOT_ALLOWED)
		return B_NOT_ALLOWED;
	CalWriteResult written;
	written.kind = CAL_WRITE_CREATE;
	written.calendarNameAfter = calendar.calendarName;
	status_t status = MakeEvent(item, now, &written.after);
	if (status != B_OK)
		return status;

	// No account id, as for a new event: a local calendar's event stays
	// without PIM:*.
	CalPimWritten done;
	status = CalPimStore::CreateLocalEvent(calendar.path.String(), "",
		written.after, calendar.calendarName.String(), &done, &written.error);
	if (status != B_OK) {
		result->error = written.error;
		return status;
	}
	written.ref = done.ref;
	written.previousRef = done.ref;
	// Unreadable right after the write: an empty version, so that a later
	// save of it is refused as a mismatch (as CalEventWriter::Create).
	if (CalPimStore::ReadEventVersion(done.ref, &written.version) != B_OK)
		written.version = CalPimEventVersion();
	*result = written;
	return B_OK;
}


/*static*/ bool
CalImport::IsBelow(const char* root, const char* path)
{
	if (root == NULL || path == NULL || root[0] == '\0' || path[0] == '\0')
		return false;
	BString rootText;
	if (!resolved_import_path(root, &rootText))
		rootText = root;
	BString pathText;
	if (!resolved_import_path(path, &pathText))
		pathText = path;
	while (rootText.Length() > 1 && rootText.EndsWith("/"))
		rootText.Truncate(rootText.Length() - 1);
	if (rootText != "/")
		rootText << "/";
	return pathText.Length() > rootText.Length()
		&& pathText.StartsWith(rootText);
}


// #pragma mark - CalMimeDatabase


CalMimeDatabase::~CalMimeDatabase()
{
}


status_t
CalSystemMimeDatabase::GetPreferredApp(const char* type, BString* signature)
{
	signature->Truncate(0);
	BMimeType mime(type);
	status_t status = mime.InitCheck();
	if (status != B_OK)
		return status;
	char buffer[B_MIME_TYPE_LENGTH];
	buffer[0] = '\0';
	status = mime.GetPreferredApp(buffer);
	if (is_absent(status))
		return B_OK;
	if (status == B_OK)
		signature->SetTo(buffer);
	return status;
}


status_t
CalSystemMimeDatabase::SetPreferredApp(const char* type,
	const char* signature)
{
	BMimeType mime(type);
	status_t status = mime.InitCheck();
	if (status != B_OK)
		return status;
	status = mime.SetPreferredApp(signature);
	// Removing what is not there leaves the type as asked.
	if ((signature == NULL || signature[0] == '\0') && is_absent(status))
		return B_OK;
	return status;
}


// #pragma mark - CalPreferredApp


/*static*/ bool
CalPreferredApp::InEffect(const CalSettings& settings)
{
	return settings.HasPreviousCalendarApp();
}


/*static*/ status_t
CalPreferredApp::Use(CalMimeDatabase& database, const char* type,
	const char* signature, CalSettings* settings)
{
	if (type == NULL || signature == NULL || signature[0] == '\0'
		|| settings == NULL)
		return B_BAD_VALUE;
	BString previous;
	if (!InEffect(*settings)) {
		status_t status = database.GetPreferredApp(type, &previous);
		if (status != B_OK)
			return status;
		// Ours already (chosen in FileTypes, say): there is nothing else
		// to give back.
		if (previous.ICompare(signature) == 0)
			previous.Truncate(0);
	} else
		previous = settings->PreviousCalendarApp();
	status_t status = database.SetPreferredApp(type, signature);
	if (status != B_OK)
		return status;
	settings->SetPreviousCalendarApp(previous.String());
	return B_OK;
}


/*static*/ status_t
CalPreferredApp::StopUsing(CalMimeDatabase& database, const char* type,
	const char* signature, CalSettings* settings, bool* restored)
{
	if (restored != NULL)
		*restored = false;
	if (type == NULL || signature == NULL || settings == NULL)
		return B_BAD_VALUE;
	if (!InEffect(*settings))
		return B_OK;
	BString current;
	status_t status = database.GetPreferredApp(type, &current);
	if (status != B_OK)
		return status;
	if (current.ICompare(signature) == 0) {
		status = database.SetPreferredApp(type,
			settings->PreviousCalendarApp().String());
		if (status != B_OK)
			return status;
		if (restored != NULL)
			*restored = true;
	}
	settings->ClearPreviousCalendarApp();
	return B_OK;
}
