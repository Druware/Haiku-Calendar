/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalEventDraft.h"

#include <vector>

#include <EnhancedMail/EventAttributes.h>
#include <EnhancedMail/ICalendar.h>


namespace {


// The event of a VCALENDAR as EmEventAttributes::Derive picks it: the first
// VEVENT without RECURRENCE-ID, else the first VEVENT; NULL if none.
template<typename Component>
Component*
event_of(Component* calendar)
{
	Component* first = NULL;
	for (size_t i = 0; i < calendar->Components().size(); i++) {
		Component* child = &calendar->Components()[i];
		if (child->Name() != "VEVENT")
			continue;
		if (child->Property("RECURRENCE-ID") == NULL)
			return child;
		if (first == NULL)
			first = child;
	}
	return first;
}


// The text of property name of event, "" when absent.
BString
text_of(const EmICalComponent& event, const char* name)
{
	const EmICalProperty* property = event.Property(name);
	return property != NULL ? property->Text() : BString();
}


int32
count_alarms(const EmICalComponent& event)
{
	int32 count = 0;
	for (size_t i = 0; i < event.Components().size(); i++) {
		if (event.Components()[i].Name() == "VALARM")
			count++;
	}
	return count;
}


// The alert of event as the editor shows it: none, the minutes of its one
// alarm when that is a duration before the start, else custom.
int32
alert_of(const EmICalComponent& event)
{
	int32 count = count_alarms(event);
	if (count == 0)
		return kCalAlertNone;
	int32 minutes;
	if (count == 1 && EmICalendar::AlarmMinutesBefore(event, &minutes) == B_OK)
		return minutes;
	return kCalAlertCustom;
}


// Sets the TEXT property name to text (cut to limit), removes it when text
// is empty, and leaves it alone when it already reads text.
void
set_text(EmICalComponent* event, const char* name, const BString& text,
	int32 limit)
{
	const EmICalProperty* existing = event->Property(name);
	if (existing != NULL ? existing->Text() == text : text.IsEmpty())
		return;
	if (text.IsEmpty()) {
		event->RemoveProperties(name);
		return;
	}
	EmICalProperty property(name, "");
	property.SetText(CalEventDraft::CutUtf8(text.String(), limit).String());
	event->SetProperty(property);
}


status_t
date_time_of(int64 utc, bool allDay, EmICalDateTime* value)
{
	if (!allDay)
		return EmICalendar::FromEpoch(utc, value);
	CalDate date = CalUtcFields(utc).date;
	*value = EmICalDateTime();
	value->year = date.year;
	value->month = date.month;
	value->day = date.day;
	value->dateOnly = true;
	return value->IsValid() ? B_OK : B_BAD_VALUE;
}


status_t
set_times(EmICalComponent* event, int64 start, int64 end, bool allDay)
{
	EmICalDateTime startValue;
	EmICalDateTime endValue;
	status_t status = date_time_of(start, allDay, &startValue);
	if (status == B_OK)
		status = date_time_of(end, allDay, &endValue);
	if (status != B_OK)
		return status;
	event->SetProperty(EmICalendar::DateTimeProperty("DTSTART", startValue));
	event->SetProperty(EmICalendar::DateTimeProperty("DTEND", endValue));
	event->RemoveProperties("DURATION");
	return B_OK;
}


// The alarm rule of the header: a custom alarm is never touched.
void
apply_alarm(EmICalComponent* event, int32 minutes, const BString& title)
{
	int32 current = alert_of(*event);
	if (current == kCalAlertCustom || minutes == kCalAlertCustom
		|| current == minutes)
		return;

	std::vector<EmICalComponent>& children = event->Components();
	if (minutes == kCalAlertNone) {
		for (size_t i = children.size(); i-- > 0;) {
			if (children[i].Name() == "VALARM")
				children.erase(children.begin() + i);
		}
		return;
	}

	BString trigger = EmICalendar::FormatDuration(-(int64)minutes * 60);
	if (current != kCalAlertNone) {
		// The one plain alarm: only its trigger changes.
		for (size_t i = 0; i < children.size(); i++) {
			EmICalProperty* property = children[i].Name() == "VALARM"
				? children[i].Property("TRIGGER") : NULL;
			if (property != NULL)
				property->SetValue(trigger.String());
		}
		return;
	}

	EmICalComponent alarm("VALARM");
	alarm.AddProperty(EmICalProperty("ACTION", "DISPLAY"));
	alarm.AddProperty(EmICalProperty("TRIGGER", trigger.String()));
	// RFC 5545 3.6.6: a DISPLAY alarm needs a DESCRIPTION.
	EmICalProperty description("DESCRIPTION", "");
	description.SetText(CalEventDraft::CutUtf8(title.String(),
		kCalTitleLimit).String());
	alarm.AddProperty(description);
	event->AddComponent(alarm);
}


bool
same_time(bool allDay, const CalDateTime& a, const CalDateTime& b)
{
	return allDay ? a.date == b.date : a == b;
}


}	// namespace


CalEventDraft::CalEventDraft()
	:
	allDay(false),
	alertMinutes(kCalAlertNone),
	fHasBase(false),
	fBaseAllDay(false),
	fBaseStartUtc(0),
	fBaseEndUtc(0)
{
}


CalDraftProblem
CalEventDraft::Validate() const
{
	if (allDay) {
		if (!start.date.IsValid())
			return CAL_DRAFT_BAD_START;
		// The exclusive end must still be a valid date.
		if (!end.date.IsValid() || end.date >= CalDate(9999, 12, 31))
			return CAL_DRAFT_BAD_END;
		if (end.date < start.date)
			return CAL_DRAFT_LAST_DAY_BEFORE_FIRST;
	} else {
		if (!start.IsValid())
			return CAL_DRAFT_BAD_START;
		if (!end.IsValid())
			return CAL_DRAFT_BAD_END;
		if (end < start)
			return CAL_DRAFT_END_BEFORE_START;
	}
	if (alertMinutes < 0 && alertMinutes != kCalAlertNone
		&& alertMinutes != kCalAlertCustom)
		return CAL_DRAFT_BAD_ALERT;
	return CAL_DRAFT_VALID;
}


/*static*/ status_t
CalEventDraft::FromCalendar(const EmICalComponent& calendar,
	const CalZone& zone, CalEventDraft* draft)
{
	if (draft == NULL || calendar.Name() != "VCALENDAR")
		return B_BAD_VALUE;
	EmEventAttributes derived;
	BString error;
	status_t status = EmEventAttributes::Derive(calendar, "", &derived,
		&error);
	if (status != B_OK)
		return status;
	const EmICalComponent* event = event_of(&calendar);
	if (event == NULL || !derived.hasStart)
		return B_BAD_DATA;

	CalEventDraft result;
	result.title = text_of(*event, "SUMMARY");
	result.location = text_of(*event, "LOCATION");
	result.notes = text_of(*event, "DESCRIPTION");
	result.alertMinutes = alert_of(*event);
	result.SetTimes(derived.start, derived.end, derived.allDay, zone);
	*draft = result;
	return B_OK;
}


void
CalEventDraft::SetTimes(int64 startUtc, int64 endUtc, bool isAllDay,
	const CalZone& zone)
{
	allDay = isAllDay;
	if (allDay) {
		start = CalDateTime(CalUtcFields(startUtc).date);
		CalDate last = CalUtcFields(endUtc - kCalSecondsPerDay).date;
		end = CalDateTime(last < start.date ? start.date : last);
	} else {
		start = zone.ToLocal(startUtc);
		end = zone.ToLocal(endUtc);
	}
	fHasBase = true;
	fBaseAllDay = allDay;
	fBaseStart = start;
	fBaseEnd = end;
	fBaseStartUtc = startUtc;
	fBaseEndUtc = endUtc;
}


status_t
CalEventDraft::GetTimes(const CalZone& zone, int64* startUtc,
	int64* endUtc) const
{
	if (startUtc == NULL || endUtc == NULL || Validate() != CAL_DRAFT_VALID)
		return B_BAD_VALUE;
	if (fHasBase && allDay == fBaseAllDay
		&& same_time(allDay, start, fBaseStart)
		&& same_time(allDay, end, fBaseEnd)) {
		*startUtc = fBaseStartUtc;
		*endUtc = fBaseEndUtc;
		return B_OK;
	}
	if (allDay) {
		*startUtc = CalUtcSeconds(CalDateTime(start.date));
		*endUtc = CalUtcSeconds(CalDateTime(end.date.AddDays(1)));
		return B_OK;
	}
	*startUtc = zone.ToUtc(start);
	*endUtc = zone.ToUtc(end);
	// An end inside the hour skipped in spring reads with the offset before
	// the change and can land before a start just ahead of it.
	if (*endUtc < *startUtc)
		*endUtc = *startUtc;
	return B_OK;
}


status_t
CalEventDraft::ApplyTo(EmICalComponent* calendar, const CalZone& zone) const
{
	if (calendar == NULL || calendar->Name() != "VCALENDAR")
		return B_BAD_VALUE;
	int64 startUtc;
	int64 endUtc;
	status_t status = GetTimes(zone, &startUtc, &endUtc);
	if (status != B_OK)
		return status;

	EmICalComponent result(*calendar);
	EmICalComponent* event = event_of(&result);
	if (event == NULL)
		return B_BAD_DATA;

	// The times as the file has them now; unchanged ones stay as written
	// (a TZID, a DURATION).
	EmEventAttributes current;
	BString error;
	bool sameTimes = EmEventAttributes::Derive(*calendar, "", &current,
			&error) == B_OK
		&& current.hasStart && current.allDay == allDay
		&& current.start == startUtc && current.end == endUtc;
	if (!sameTimes) {
		status = set_times(event, startUtc, endUtc, allDay);
		if (status != B_OK)
			return status;
	}
	set_text(event, "SUMMARY", title, kCalTitleLimit);
	set_text(event, "LOCATION", location, kCalLocationLimit);
	set_text(event, "DESCRIPTION", notes, kCalNotesLimit);
	apply_alarm(event, alertMinutes, title);

	*calendar = result;
	return B_OK;
}


/*static*/ BString
CalEventDraft::CutUtf8(const char* text, int32 limit)
{
	BString result(text != NULL ? text : "");
	if (limit < 0)
		limit = 0;
	if (result.Length() <= limit)
		return result;
	int32 cut = limit;
	while (cut > 0 && ((uint8)result.String()[cut] & 0xc0) == 0x80)
		cut--;
	result.Truncate(cut);
	return result;
}
