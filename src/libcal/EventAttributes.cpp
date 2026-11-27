/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CAL:* attributes from an iCalendar object and the built-in zone table
// (package P5-4b, sections 3.6 and 3.12 of docs/design/phase5.md; the
// attribute list is docs/PLAN.md section 3.5). The daylight saving rules
// are typed from the public rules of the zones (US: Energy Policy Act of
// 2005, in force from 2007; EU: the summer-time directive, uniform from
// 1996); no data file is used.


#include <HaikuCalendar/EventAttributes.h>

#include <string.h>
#include <strings.h>

#include <string>
#include <vector>

#include <Message.h>
#include <Node.h>
#include <fs_attr.h>

#include <HaikuCalendar/ICalendar.h>


namespace {


enum DaylightRule {
	kNoDaylight,
	kUsRule,		// from 2007
	kEuRule			// from 1996
};


struct Zone {
	const char*		windowsName;
	const char*		ianaName;
	int32			standardOffset;		// seconds east of UTC
	DaylightRule	rule;
};


const Zone kZones[] = {
	{ "UTC", "Etc/UTC", 0, kNoDaylight },
	{ "Pacific Standard Time", "America/Los_Angeles", -8 * 3600, kUsRule },
	{ "Mountain Standard Time", "America/Denver", -7 * 3600, kUsRule },
	{ "Central Standard Time", "America/Chicago", -6 * 3600, kUsRule },
	{ "Eastern Standard Time", "America/New_York", -5 * 3600, kUsRule },
	{ "W. Europe Standard Time", "Europe/Berlin", 3600, kEuRule },
	{ "Central Europe Standard Time", "Europe/Budapest", 3600, kEuRule },
	{ "GMT Standard Time", "Europe/London", 0, kEuRule },
};


const Zone*
find_zone(const char* name)
{
	if (name == NULL)
		return NULL;
	for (size_t i = 0; i < sizeof(kZones) / sizeof(kZones[0]); i++) {
		if (strcasecmp(kZones[i].windowsName, name) == 0
			|| strcasecmp(kZones[i].ianaName, name) == 0)
			return &kZones[i];
	}
	return NULL;
}


// Epoch seconds of a date at a time of day, read as UTC.
int64
utc_seconds(int32 year, int32 month, int32 day, int32 hour)
{
	CalICalDateTime value;
	value.year = year;
	value.month = month;
	value.day = day;
	value.hour = hour;
	int64 seconds = 0;
	CalICalendar::ToEpoch(value, &seconds);
	return seconds;
}


// 0 for Sunday.
int32
weekday(int32 year, int32 month, int32 day)
{
	int64 days = utc_seconds(year, month, day, 0) / 86400;
	int64 result = (days + 4) % 7;		// 1970-01-01 was a Thursday
	if (result < 0)
		result += 7;
	return (int32)result;
}


int32
nth_sunday(int32 year, int32 month, int32 n)
{
	int32 first = 1 + (7 - weekday(year, month, 1)) % 7;
	return first + 7 * (n - 1);
}


int32
last_sunday_of_31_day_month(int32 year, int32 month)
{
	return 31 - weekday(year, month, 31);
}


// The UTC instants daylight time starts and ends in year.
void
daylight_period(const Zone& zone, int32 year, int64* start, int64* end)
{
	if (zone.rule == kUsRule) {
		// 02:00 local standard time and 02:00 local daylight time.
		*start = utc_seconds(year, 3, nth_sunday(year, 3, 2), 2)
			- zone.standardOffset;
		*end = utc_seconds(year, 11, nth_sunday(year, 11, 1), 2)
			- (zone.standardOffset + 3600);
	} else {
		*start = utc_seconds(year, 3, last_sunday_of_31_day_month(year, 3),
			1);
		*end = utc_seconds(year, 10, last_sunday_of_31_day_month(year, 10),
			1);
	}
}


void
set_error(BString* error, const char* text, const char* property)
{
	*error = text;
	if (property != NULL) {
		*error += " (";
		*error += property;
		*error += ")";
	}
}


// A date or time value of a property as UTC epoch seconds.
status_t
resolve(const CalICalDateTime& value, const char* floatingZone,
	const CalZoneResolver* resolver, const char* property, int64* seconds,
	BString* error)
{
	if (value.utc)
		return CalICalendar::ToEpoch(value, seconds);
	const char* zone = value.dateOnly || value.IsFloating()
		? floatingZone : value.tzid.String();
	if (zone == NULL || zone[0] == '\0')
		return CalICalendar::ToEpoch(value, seconds);
	status_t status = CalEventZones::ToUtc(zone, value, seconds);
	if (status == B_NAME_NOT_FOUND && resolver != NULL)
		status = resolver->ToUtc(zone, value, seconds);
	if (status == B_OK)
		return B_OK;
	if (status == B_NAME_NOT_FOUND || status == B_NOT_SUPPORTED) {
		BString text = "time zone '";
		text += zone;
		text += status == B_NAME_NOT_FOUND ? "' is not supported"
			: "' has no rules for that year";
		set_error(error, text.String(), property);
		return B_NOT_SUPPORTED;
	}
	set_error(error, "bad date or time", property);
	return B_BAD_DATA;
}


status_t
read_time(const CalICalComponent& event, const char* name,
	const char* floatingZone, const CalZoneResolver* resolver,
	CalICalDateTime* value, int64* seconds, BString* error)
{
	const CalICalProperty* property = event.Property(name);
	if (CalICalendar::ParseDateTime(*property, value) != B_OK) {
		set_error(error, "bad date or time", name);
		return B_BAD_DATA;
	}
	return resolve(*value, floatingZone, resolver, name, seconds, error);
}


BString
strip_mailto(const BString& value)
{
	if (value.Length() >= 7 && strncasecmp(value.String(), "mailto:", 7) == 0)
		return BString(value.String() + 7);
	return value;
}


void
append_item(BString& list, const BString& item)
{
	if (item.Length() == 0)
		return;
	if (list.Length() > 0)
		list += ", ";
	list += item;
}


const char* const kNames[] = {
	"CAL:uid",
	"CAL:summary",
	"CAL:location",
	"CAL:description",
	"CAL:start",
	"CAL:end",
	"CAL:allday",
	"CAL:tz",
	"CAL:rrule",
	"CAL:recurrence_id",
	"CAL:status",
	"CAL:organizer",
	"CAL:attendees",
	"CAL:categories",
	"CAL:calendar",
	"CAL:type",
	"CAL:last_modified",
	NULL
};


status_t
add_string(BMessage* message, const char* name, const BString& value)
{
	if (value.Length() == 0)
		return B_OK;
	message->RemoveName(name);
	return message->AddString(name, value);
}


status_t
add_int64(BMessage* message, const char* name, bool present, int64 value)
{
	if (!present)
		return B_OK;
	message->RemoveName(name);
	return message->AddInt64(name, value);
}


}	// namespace


// #pragma mark - CalEventZones


bool
CalEventZones::IsKnown(const char* name)
{
	return find_zone(name) != NULL;
}


status_t
CalEventZones::ToUtc(const char* zoneName, const CalICalDateTime& local,
	int64* utcSeconds)
{
	if (utcSeconds == NULL)
		return B_BAD_VALUE;
	const Zone* zone = find_zone(zoneName);
	if (zone == NULL)
		return B_NAME_NOT_FOUND;
	CalICalDateTime wallClock = local;
	wallClock.dateOnly = false;
	wallClock.utc = true;
	wallClock.tzid = "";
	int64 localSeconds;
	if (CalICalendar::ToEpoch(wallClock, &localSeconds) != B_OK)
		return B_BAD_VALUE;
	if (zone->rule == kNoDaylight) {
		*utcSeconds = localSeconds - zone->standardOffset;
		return B_OK;
	}
	if ((zone->rule == kUsRule && local.year < 2007)
		|| (zone->rule == kEuRule && local.year < 1996))
		return B_NOT_SUPPORTED;

	int64 start;
	int64 end;
	daylight_period(*zone, local.year, &start, &end);
	int64 asDaylight = localSeconds - (zone->standardOffset + 3600);
	int64 asStandard = localSeconds - zone->standardOffset;
	bool daylightFits = asDaylight >= start && asDaylight < end;
	bool standardFits = asStandard < start || asStandard >= end;
	if (daylightFits) {
		// Also the first of the two readings of the repeated hour.
		*utcSeconds = asDaylight;
	} else if (standardFits) {
		*utcSeconds = asStandard;
	} else {
		// The skipped hour: the offset before the change, standard time.
		*utcSeconds = asStandard;
	}
	return B_OK;
}


// #pragma mark - CalZoneResolver


CalZoneResolver::~CalZoneResolver()
{
}


// #pragma mark - CalEventAttributes


CalEventAttributes::CalEventAttributes()
	:
	hasStart(false),
	start(0),
	end(0),
	allDay(false),
	hasRecurrenceId(false),
	recurrenceId(0),
	hasLastModified(false),
	lastModified(0)
{
}


status_t
CalEventAttributes::Derive(const CalICalComponent& calendar,
	const char* calendarName, CalEventAttributes* out, BString* error,
	const char* floatingZone, const CalZoneResolver* resolver)
{
	if (out == NULL || error == NULL || calendar.Name() != "VCALENDAR")
		return B_BAD_VALUE;
	*out = CalEventAttributes();
	*error = "";

	std::vector<const CalICalComponent*> events
		= calendar.ComponentsNamed("VEVENT");
	if (events.empty()) {
		set_error(error, "no VEVENT", NULL);
		return B_BAD_DATA;
	}
	const CalICalComponent* event = events[0];
	for (size_t i = 0; i < events.size(); i++) {
		if (events[i]->Property("RECURRENCE-ID") == NULL) {
			event = events[i];
			break;
		}
	}

	CalEventAttributes result;
	const CalICalProperty* property;
	if ((property = event->Property("UID")) != NULL)
		result.uid = property->Text();
	if ((property = event->Property("SUMMARY")) != NULL)
		result.summary = property->Text();
	if ((property = event->Property("LOCATION")) != NULL)
		result.location = property->Text();
	if ((property = event->Property("DESCRIPTION")) != NULL) {
		result.description = property->Text();
		if ((size_t)result.description.Length() > kDescriptionLimit) {
			const char* text = result.description.String();
			int32 cut = (int32)kDescriptionLimit;
			while (cut > 0 && ((unsigned char)text[cut] & 0xc0) == 0x80)
				cut--;
			result.description.Truncate(cut);
		}
	}

	if (event->Property("DTSTART") == NULL) {
		set_error(error, "VEVENT without DTSTART", NULL);
		return B_BAD_DATA;
	}
	CalICalDateTime startValue;
	status_t status = read_time(*event, "DTSTART", floatingZone, resolver,
		&startValue, &result.start, error);
	if (status != B_OK)
		return status;
	result.hasStart = true;
	result.allDay = startValue.dateOnly;

	if (event->Property("DTEND") != NULL) {
		CalICalDateTime endValue;
		status = read_time(*event, "DTEND", floatingZone, resolver, &endValue,
			&result.end, error);
		if (status != B_OK)
			return status;
	} else if ((property = event->Property("DURATION")) != NULL) {
		int64 duration;
		if (CalICalendar::ParseDuration(property->Value().String(), &duration)
				!= B_OK) {
			set_error(error, "bad duration", "DURATION");
			return B_BAD_DATA;
		}
		result.end = result.start + duration;
	} else
		result.end = result.start + (startValue.dateOnly ? 86400 : 0);
	if (result.end < result.start) {
		set_error(error, "the event ends before it starts", NULL);
		return B_BAD_DATA;
	}

	if (startValue.tzid.Length() > 0)
		result.tz = startValue.tzid;
	else if ((property = event->Property("X-EM-TZID")) != NULL)
		result.tz = property->Text();

	if ((property = event->Property("RRULE")) != NULL)
		result.rrule = property->Value();

	if (event->Property("RECURRENCE-ID") != NULL) {
		CalICalDateTime value;
		status = read_time(*event, "RECURRENCE-ID", floatingZone, resolver,
			&value, &result.recurrenceId, error);
		if (status != B_OK)
			return status;
		result.hasRecurrenceId = true;
	}

	if ((property = event->Property("STATUS")) != NULL) {
		result.status = property->Value();
		result.status.ToUpper();
	}
	if ((property = event->Property("ORGANIZER")) != NULL)
		result.organizer = strip_mailto(property->Value());
	std::vector<const CalICalProperty*> list
		= event->PropertiesNamed("ATTENDEE");
	for (size_t i = 0; i < list.size(); i++)
		append_item(result.attendees, strip_mailto(list[i]->Value()));
	list = event->PropertiesNamed("CATEGORIES");
	for (size_t i = 0; i < list.size(); i++) {
		std::vector<BString> items = list[i]->TextList();
		for (size_t k = 0; k < items.size(); k++)
			append_item(result.categories, items[k]);
	}

	if (event->Property("LAST-MODIFIED") != NULL) {
		CalICalDateTime value;
		status = read_time(*event, "LAST-MODIFIED", floatingZone, resolver,
			&value, &result.lastModified, error);
		if (status != B_OK)
			return status;
		result.hasLastModified = true;
	}

	if (calendarName != NULL)
		result.calendar = calendarName;
	result.type = "event";
	*out = result;
	return B_OK;
}


status_t
CalEventAttributes::ToMessage(BMessage* attributes) const
{
	if (attributes == NULL)
		return B_BAD_VALUE;
	status_t result = add_string(attributes, "CAL:uid", uid);
	if (result == B_OK)
		result = add_string(attributes, "CAL:summary", summary);
	if (result == B_OK)
		result = add_string(attributes, "CAL:location", location);
	if (result == B_OK)
		result = add_string(attributes, "CAL:description", description);
	if (result == B_OK)
		result = add_int64(attributes, "CAL:start", hasStart, start);
	if (result == B_OK)
		result = add_int64(attributes, "CAL:end", hasStart, end);
	if (result == B_OK && hasStart) {
		attributes->RemoveName("CAL:allday");
		result = attributes->AddBool("CAL:allday", allDay);
	}
	if (result == B_OK)
		result = add_string(attributes, "CAL:tz", tz);
	if (result == B_OK)
		result = add_string(attributes, "CAL:rrule", rrule);
	if (result == B_OK) {
		result = add_int64(attributes, "CAL:recurrence_id", hasRecurrenceId,
			recurrenceId);
	}
	if (result == B_OK)
		result = add_string(attributes, "CAL:status", status);
	if (result == B_OK)
		result = add_string(attributes, "CAL:organizer", organizer);
	if (result == B_OK)
		result = add_string(attributes, "CAL:attendees", attendees);
	if (result == B_OK)
		result = add_string(attributes, "CAL:categories", categories);
	if (result == B_OK)
		result = add_string(attributes, "CAL:calendar", calendar);
	if (result == B_OK)
		result = add_string(attributes, "CAL:type", type);
	if (result == B_OK) {
		result = add_int64(attributes, "CAL:last_modified", hasLastModified,
			lastModified);
	}
	return result;
}


const char* const*
CalEventAttributes::Names()
{
	return kNames;
}


// #pragma mark - Reading


namespace {


// B_ENTRY_NOT_FOUND when absent (the caller treats that as absent).
status_t
read_string_attribute(BNode& node, const char* name, BString* value)
{
	attr_info info;
	status_t status = node.GetAttrInfo(name, &info);
	if (status != B_OK)
		return status;
	if (info.type != B_STRING_TYPE)
		return B_BAD_TYPE;
	if (info.size < 0
		|| (size_t)info.size > CalEventAttributes::kReadStringLimit + 1)
		return B_BAD_DATA;
	std::string buffer((size_t)info.size, '\0');
	ssize_t bytes = info.size == 0 ? 0
		: node.ReadAttr(name, B_STRING_TYPE, 0, &buffer[0], info.size);
	if (bytes < 0)
		return (status_t)bytes;
	buffer.resize(bytes);
	size_t nul = buffer.find('\0');
	if (nul != std::string::npos)
		buffer.resize(nul);
	if (buffer.size() > CalEventAttributes::kReadStringLimit)
		return B_BAD_DATA;
	value->SetTo(buffer.data(), (int32)buffer.size());
	return B_OK;
}


template<typename T>
status_t
read_fixed_attribute(BNode& node, const char* name, type_code type, T* value)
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


// Absent is not an error; *present says which it was.
status_t
absent_is_ok(status_t status, bool* present)
{
	*present = status == B_OK;
	return status == B_ENTRY_NOT_FOUND ? B_OK : status;
}


}	// namespace


/*static*/ status_t
CalEventAttributes::Read(BNode& node, CalEventAttributes* out)
{
	if (out == NULL || node.InitCheck() != B_OK)
		return B_BAD_VALUE;

	CalEventAttributes read;
	struct StringField {
		const char*	name;
		BString*	value;
	} strings[] = {
		{ "CAL:uid", &read.uid },
		{ "CAL:summary", &read.summary },
		{ "CAL:location", &read.location },
		{ "CAL:description", &read.description },
		{ "CAL:tz", &read.tz },
		{ "CAL:rrule", &read.rrule },
		{ "CAL:status", &read.status },
		{ "CAL:organizer", &read.organizer },
		{ "CAL:attendees", &read.attendees },
		{ "CAL:categories", &read.categories },
		{ "CAL:calendar", &read.calendar },
		{ "CAL:type", &read.type },
	};
	bool present;
	for (size_t i = 0; i < sizeof(strings) / sizeof(strings[0]); i++) {
		status_t status = absent_is_ok(read_string_attribute(node,
			strings[i].name, strings[i].value), &present);
		if (status != B_OK)
			return status;
	}

	bool hasEnd;
	status_t status = absent_is_ok(read_fixed_attribute(node, "CAL:start",
		B_INT64_TYPE, &read.start), &read.hasStart);
	if (status == B_OK) {
		status = absent_is_ok(read_fixed_attribute(node, "CAL:end",
			B_INT64_TYPE, &read.end), &hasEnd);
	}
	if (status == B_OK) {
		// One byte, as WriteFile stores a B_BOOL_TYPE field.
		uint8 allDay = 0;
		status = absent_is_ok(read_fixed_attribute(node, "CAL:allday",
			B_BOOL_TYPE, &allDay), &present);
		read.allDay = allDay != 0;
	}
	if (status == B_OK) {
		status = absent_is_ok(read_fixed_attribute(node, "CAL:recurrence_id",
			B_INT64_TYPE, &read.recurrenceId), &read.hasRecurrenceId);
	}
	if (status == B_OK) {
		status = absent_is_ok(read_fixed_attribute(node, "CAL:last_modified",
			B_INT64_TYPE, &read.lastModified), &read.hasLastModified);
	}
	if (status != B_OK)
		return status;

	if (!read.hasStart || !hasEnd) {
		read.hasStart = false;
		read.start = 0;
		read.end = 0;
	}
	*out = read;
	return B_OK;
}
