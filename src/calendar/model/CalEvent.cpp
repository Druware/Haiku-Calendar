/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalEvent.h"


// #pragma mark - CalKey


CalKey::CalKey()
	:
	hasRecurrenceId(false),
	recurrenceId(0)
{
}


CalKey::CalKey(const char* uid)
	:
	uid(uid),
	hasRecurrenceId(false),
	recurrenceId(0)
{
}


CalKey::CalKey(const char* uid, int64 recurrenceId)
	:
	uid(uid),
	hasRecurrenceId(true),
	recurrenceId(recurrenceId)
{
}


bool
CalKey::operator==(const CalKey& other) const
{
	return uid == other.uid && hasRecurrenceId == other.hasRecurrenceId
		&& (!hasRecurrenceId || recurrenceId == other.recurrenceId);
}


bool
CalKey::operator!=(const CalKey& other) const
{
	return !(*this == other);
}


bool
CalKey::operator<(const CalKey& other) const
{
	int compare = uid.Compare(other.uid);
	if (compare != 0)
		return compare < 0;
	if (hasRecurrenceId != other.hasRecurrenceId)
		return !hasRecurrenceId;
	return hasRecurrenceId && recurrenceId < other.recurrenceId;
}


// #pragma mark - CalEvent


CalEvent::CalEvent()
	:
	start(0),
	end(0),
	allDay(false),
	hasRrule(false),
	hasRecurrenceId(false),
	recurrenceId(0),
	readonly(false),
	dirty(false),
	synced(false),
	sourceReadOnly(false)
{
}


bool
CalEvent::IsSeriesMaster() const
{
	return readonly && !hasRecurrenceId;
}


bool
CalEvent::IsRepeatMember() const
{
	return hasRecurrenceId;
}


bool
CalEvent::IsCancelled() const
{
	return status == "CANCELLED";
}


bool
CalEvent::IsViewOnly() const
{
	return readonly || sourceReadOnly || IsSeriesMaster();
}


CalKey
CalEvent::Key() const
{
	if (hasRecurrenceId)
		return CalKey(uid.String(), recurrenceId);
	return CalKey(uid.String());
}


bool
CalEvent::Before(const CalEvent& a, const CalEvent& b)
{
	if (a.start != b.start)
		return a.start < b.start;
	if (a.end != b.end)
		return a.end < b.end;
	int compare = a.summary.Compare(b.summary);
	if (compare != 0)
		return compare < 0;
	return a.Key() < b.Key();
}
