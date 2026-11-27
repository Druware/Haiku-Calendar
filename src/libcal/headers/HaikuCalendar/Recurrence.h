/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_RECURRENCE_H
#define HAIKU_CALENDAR_RECURRENCE_H


// Recurrence expansion of a feed's series (standalone-calendar.md 5.6,
// phase 10). Implemented in src/libcal. Pure code, no global state; the
// zone resolver given is the only thing called outside.
//
// The subset. RRULE with FREQ DAILY, WEEKLY, MONTHLY or YEARLY; INTERVAL,
// COUNT or UNTIL, BYDAY (an ordinal only with MONTHLY and YEARLY; relative
// to the month with MONTHLY or with BYMONTH, else to the year), BYMONTHDAY
// (not with WEEKLY), BYMONTH, WKST (default MO); EXDATE and RDATE (DATE or
// DATE-TIME values, no PERIOD). At most one RRULE. Everything else
// (BYSETPOS, BYWEEKNO, BYYEARDAY, BYHOUR, BYMINUTE, BYSECOND, a FREQ below
// DAILY, RSCALE, EXRULE, any other part, an override with RANGE) is
// B_NOT_SUPPORTED, and a malformed rule B_BAD_DATA: the caller then keeps
// the master as a single event (today's behaviour).
//
// Instances. DTSTART is always the first instance and counts for COUNT;
// the rule's own candidates on or before DTSTART's day are not instances.
// Every instance has DTSTART's wall-clock time of day in DTSTART's zone
// (or floating, or UTC, or a DATE), so a 09:00 Europe/Berlin series stays
// at 09:00 across a DST change; a date the rule names that does not exist
// (30 February) is no instance. UNTIL is inclusive. RDATE values are added
// (not counted for COUNT), EXDATE values removed (a DATE EXDATE removes
// that local day's instance of a timed series). Times are compared as UTC:
// a TZID through CalEventZones, else the resolver; a floating time or a
// DATE is read as UTC, as Derive does with no floating zone (the mirror).
// A generated instance whose UTC start is outside the window is dropped.
//
// Overrides. Each VEVENT of overrides (the master's UID, a RECURRENCE-ID)
// replaces the instance its RECURRENCE-ID names: that instance is not
// generated. An override with STATUS:CANCELLED cancels it and is not in
// the result; every other override is, whatever its time (it is the
// feed's own event). An override whose RECURRENCE-ID cannot be read is
// left out.
//
// Bounds. Expansion is linear in the days it examines, and they are
// counted: without COUNT the walk starts just before the window; with
// COUNT it starts at DTSTART; it always stops after the window's end. Over
// CalRecurrenceLimits (generated instances of one series, of every series
// of one limits object, days examined) is B_BUFFER_OVERFLOW and the series
// adds nothing to the totals but the days it examined.


#include <vector>

#include <String.h>
#include <SupportDefs.h>

#include <HaikuCalendar/ICalendar.h>


class CalZoneResolver;


// Generated instances whose UTC start is in [from, to).
struct CalRecurrenceWindow {
			int64			from = 0;
			int64			to = 0;
};


// Shared by every Expand of one calendar (one refresh of a subscription):
// Expand adds to the used counters.
struct CalRecurrenceLimits {
			int32			maxPerSeries = 2000;		// generated instances
			int32			maxTotal = 20000;			// generated instances
			int64			maxSeriesSteps = 1000000;	// days examined
			int64			maxSteps = 20000000;		// days examined
			int32			usedTotal = 0;
			int64			usedSteps = 0;
};


struct CalRecurrenceInstance {
			CalICalDateTime	start;		// the RECURRENCE-ID: in DTSTART's form, or an RDATE's
			int64			startUtc = 0;
			const CalICalComponent* override = NULL;	// NULL: generated from the master
};


class CalRecurrence {
public:
	// A VEVENT with RRULE, RDATE or EXRULE and no RECURRENCE-ID.
	static	bool			IsSeries(const CalICalComponent& event);

	// The instances of master (a VEVENT) with its overrides, sorted by
	// startUtc. B_OK (also with none), B_NOT_SUPPORTED, B_BAD_DATA,
	// B_BUFFER_OVERFLOW as above, B_BAD_VALUE for a NULL argument; *error
	// says why for every refusal and *instances is then empty.
	static	status_t		Expand(const CalICalComponent& master,
								const std::vector<const CalICalComponent*>&
									overrides,
								const CalRecurrenceWindow& window,
								const CalZoneResolver* resolver,
								CalRecurrenceLimits* limits,
								std::vector<CalRecurrenceInstance>* instances,
								BString* error);

	// The VEVENT of a generated instance: the master without RRULE, RDATE,
	// EXDATE and EXRULE, with DTSTART and RECURRENCE-ID of instance.start
	// and DTEND moved with it (the master's wall-clock length when DTEND
	// has DTSTART's form, else a DURATION of its exact length). DURATION
	// and everything else, VALARMs included, are kept. B_BAD_DATA when the
	// master's DTSTART or DTEND cannot be read or resolved.
	static	status_t		Occurrence(const CalICalComponent& master,
								const CalRecurrenceInstance& instance,
								const CalZoneResolver* resolver,
								CalICalComponent* event);
};


#endif	// HAIKU_CALENDAR_RECURRENCE_H
