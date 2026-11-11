/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalSearch.h"

#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <map>
#include <set>

#include <Query.h>
#include <UnicodeChar.h>
#include <Volume.h>

#include <EnhancedMail/NoteMessage.h>

#include "CalTime.h"


namespace {


const char* const kAttrSummary = "CAL:summary";
const char* const kAttrLocation = "CAL:location";
const char* const kAttrStart = "CAL:start";


bool
is_space(uint32 c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'
		|| c == '\v';
}


void
append_code_point(BString* out, uint32 codePoint)
{
	char buffer[4];
	char* end = buffer;
	BUnicodeChar::ToUTF8(codePoint, &end);
	out->Append(buffer, end - buffer);
}


// The pattern text of one character of the search text.
BString
pattern_unit(uint32 c)
{
	BString unit;
	switch (c) {
		case '*':
			return "[*]";
		case '?':
			return "[?]";
		case '[':
			return "[[]";
		case '\\':
			// The file system drops every backslash of a query value, so
			// none can be matched literally; '?' matches it.
			return "?";
	}
	if (BUnicodeChar::IsAlpha(c)) {
		uint32 lower = BUnicodeChar::ToLower(c);
		uint32 upper = BUnicodeChar::ToUpper(c);
		if (lower != upper) {
			unit << "[";
			append_code_point(&unit, lower);
			append_code_point(&unit, upper);
			// A title-case letter (U+01C5) is neither of its cases.
			if (c != lower && c != upper)
				append_code_point(&unit, c);
			unit << "]";
			return unit;
		}
	}
	append_code_point(&unit, c);
	return unit;
}


// The instant an event starts or ends for the ordering: timed events as
// they are, all-day events at the local midnight of their civil date (D6).
int64
local_instant(const CalEvent& event, int64 utc, const CalZone& zone)
{
	if (!event.allDay)
		return utc;
	return zone.ToUtc(CalDateTime(CalUtcFields(utc).date));
}


bool
is_series_master(const CalEvent& event)
{
	// D5, the rule of CalEvent::IsSeriesMaster.
	return event.readonly && !event.hasRecurrenceId;
}


struct Candidate {
	const CalEvent*	event;
	int64			start;		// local_instant of its start
	int64			end;		// local_instant of its end
};


// Stable order inside a group and among rows with the same start.
bool
tie_less(const CalEvent& a, const CalEvent& b)
{
	int order = a.summary.Compare(b.summary);
	if (order != 0)
		return order < 0;
	order = a.uid.Compare(b.uid);
	if (order != 0)
		return order < 0;
	order = strcmp(a.ref.name != NULL ? a.ref.name : "",
		b.ref.name != NULL ? b.ref.name : "");
	if (order != 0)
		return order < 0;
	if (a.ref.device != b.ref.device)
		return a.ref.device < b.ref.device;
	return a.ref.directory < b.ref.directory;
}


struct Row {
	Candidate		shown;
	bool			ended;
	int32			count;
	bool			repeats;
};


bool
row_less(const Row& a, const Row& b)
{
	if (a.ended != b.ended)
		return !a.ended;
	if (a.shown.start != b.shown.start) {
		return a.ended ? a.shown.start > b.shown.start
			: a.shown.start < b.shown.start;
	}
	return tie_less(*a.shown.event, *b.shown.event);
}


}	// namespace


/*static*/ status_t
CalSearch::BuildPattern(const char* text, BString* pattern)
{
	if (pattern == NULL)
		return B_BAD_VALUE;
	pattern->SetTo("");
	if (text == NULL || !EmIsValidUtf8(text, strlen(text)))
		return B_BAD_VALUE;

	std::vector<uint32> characters;
	const char* cursor = text;
	while (uint32 c = BUnicodeChar::FromUTF8(&cursor))
		characters.push_back(c);
	size_t first = 0;
	size_t last = characters.size();
	while (first < last && is_space(characters[first]))
		first++;
	while (last > first && is_space(characters[last - 1]))
		last--;

	bool onlyWildcards = true;
	for (size_t i = first; i < last; i++) {
		uint32 c = characters[i];
		if (c != '*' && c != '?' && !is_space(c)) {
			onlyWildcards = false;
			break;
		}
	}
	if (first == last || onlyWildcards)
		return B_BAD_VALUE;

	BString result("*");
	for (size_t i = first; i < last; i++) {
		BString unit;
		if (is_space(characters[i])) {
			if (result.EndsWith("*"))
				continue;
			unit = "*";
		} else
			unit = pattern_unit(characters[i]);
		// Room for the unit and the closing '*'.
		if (result.Length() + unit.Length() + 1 > kMaxPatternBytes)
			break;
		result << unit;
	}
	if (!result.EndsWith("*"))
		result << "*";
	*pattern = result;
	return B_OK;
}


/*static*/ status_t
CalSearch::Build(const char* text, BQuery* query)
{
	if (query == NULL)
		return B_BAD_VALUE;
	BString pattern;
	status_t status = BuildPattern(text, &pattern);
	if (status != B_OK)
		return status;

	// (CAL:summary == p) || ((CAL:start >= INT64_MIN) && (CAL:location == p))
	if ((status = query->PushAttr(kAttrSummary)) != B_OK
		|| (status = query->PushString(pattern.String(), false)) != B_OK
		|| (status = query->PushOp(B_EQ)) != B_OK
		|| (status = query->PushAttr(kAttrStart)) != B_OK
		|| (status = query->PushInt64(INT64_MIN)) != B_OK
		|| (status = query->PushOp(B_GE)) != B_OK
		|| (status = query->PushAttr(kAttrLocation)) != B_OK
		|| (status = query->PushString(pattern.String(), false)) != B_OK
		|| (status = query->PushOp(B_EQ)) != B_OK
		|| (status = query->PushOp(B_AND)) != B_OK
		|| (status = query->PushOp(B_OR)) != B_OK) {
		return status;
	}
	return B_OK;
}


/*static*/ void
CalSearch::Group(const std::vector<CalEvent>& events, int64 now,
	const CalZone& zone, CalSearchResult* result)
{
	result->rows.clear();
	result->totalRows = 0;
	result->truncated = false;

	// Events with a uid by uid; each event without one is its own group.
	std::map<BString, std::vector<Candidate> > byUid;
	std::vector<std::vector<Candidate> > groups;
	for (size_t i = 0; i < events.size(); i++) {
		const CalEvent& event = events[i];
		if (is_series_master(event))
			continue;
		Candidate candidate = { &event, local_instant(event, event.start,
			zone), local_instant(event, event.end, zone) };
		if (event.uid.IsEmpty())
			groups.push_back(std::vector<Candidate>(1, candidate));
		else
			byUid[event.uid].push_back(candidate);
	}
	for (std::map<BString, std::vector<Candidate> >::iterator it
			= byUid.begin(); it != byUid.end(); ++it) {
		groups.push_back(it->second);
	}

	std::vector<Row> rows;
	rows.reserve(groups.size());
	for (size_t g = 0; g < groups.size(); g++) {
		const std::vector<Candidate>& group = groups[g];
		const Candidate* nearest = NULL;	// not ended, earliest start
		const Candidate* latest = NULL;		// ended, latest start
		bool repeats = group.size() > 1;
		for (size_t i = 0; i < group.size(); i++) {
			const Candidate& candidate = group[i];
			if (candidate.event->hasRecurrenceId || candidate.event->hasRrule)
				repeats = true;
			if (candidate.end > now) {
				if (nearest == NULL || candidate.start < nearest->start
					|| (candidate.start == nearest->start
						&& tie_less(*candidate.event, *nearest->event))) {
					nearest = &candidate;
				}
			} else if (latest == NULL || candidate.start > latest->start
				|| (candidate.start == latest->start
					&& tie_less(*candidate.event, *latest->event))) {
				latest = &candidate;
			}
		}
		Row row = { nearest != NULL ? *nearest : *latest, nearest == NULL,
			(int32)group.size(), repeats };
		rows.push_back(row);
	}
	std::sort(rows.begin(), rows.end(), row_less);

	result->totalRows = (int32)rows.size();
	size_t kept = std::min(rows.size(), (size_t)kCalSearchMaxRows);
	result->truncated = kept < rows.size();
	result->rows.reserve(kept);
	for (size_t i = 0; i < kept; i++) {
		CalSearchRow row;
		row.event = *rows[i].shown.event;
		row.count = rows[i].count;
		row.repeats = rows[i].repeats;
		result->rows.push_back(row);
	}
}


// #pragma mark - CalBQuerySearch


/*static*/ status_t
CalBQuerySearch::Find(const BVolume& volume, const char* text,
	std::vector<entry_ref>* refs)
{
	if (refs == NULL)
		return B_BAD_VALUE;
	refs->clear();
	status_t status = volume.InitCheck();
	if (status != B_OK)
		return status;

	BQuery query;
	if ((status = query.SetVolume(&volume)) != B_OK
		|| (status = CalSearch::Build(text, &query)) != B_OK
		|| (status = query.Fetch()) != B_OK) {
		return status;
	}

	std::set<entry_ref> seen;
	entry_ref ref;
	while ((status = query.GetNextRef(&ref)) == B_OK) {
		if (ref.name == NULL || ref.name[0] == '.')
			continue;
		if (!seen.insert(ref).second)
			continue;
		refs->push_back(ref);
	}
	return status == B_ENTRY_NOT_FOUND ? B_OK : status;
}
