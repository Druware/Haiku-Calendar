/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// Time-grid packing (section 6.2 of docs/design/calendar-app.md, area
// calendar_layout).


#include "UnitTest.h"

#include <string.h>

#include "LayoutTestSupport.h"


namespace {


struct Expected {
	const char*	uid;
	int32		column;
	int32		columns;
	int32		span;
};


// Packs the inputs and compares every slot with the expected table (one
// row per input, in the same order); returns false after reporting the
// first difference.
bool
packs_as(const std::vector<CalPackInput>& inputs, const Expected* expected)
{
	std::vector<CalPackSlot> slots = CalPackEvents(inputs);
	if (slots.size() != inputs.size()) {
		test_report_values(test_value_text(slots.size()).c_str(),
			test_value_text(inputs.size()).c_str());
		return false;
	}
	for (size_t i = 0; i < inputs.size(); i++) {
		const CalPackSlot& slot = slots[i];
		if (strcmp(inputs[i].key.uid.String(), expected[i].uid) != 0
			|| slot.column != expected[i].column
			|| slot.columns != expected[i].columns
			|| slot.span != expected[i].span) {
			BString actual, wanted;
			actual.SetToFormat("%s column %d of %d span %d",
				inputs[i].key.uid.String(), (int)slot.column,
				(int)slot.columns, (int)slot.span);
			wanted.SetToFormat("%s column %d of %d span %d",
				expected[i].uid, (int)expected[i].column,
				(int)expected[i].columns, (int)expected[i].span);
			test_report_values(actual.String(), wanted.String());
			return false;
		}
	}
	return true;
}


bool
intervals_overlap(const CalPackSlot& a, const CalPackSlot& b)
{
	return a.startMinute < b.endMinute && b.startMinute < a.endMinute;
}


// The invariants of section 6.2 for any input: overlapping events never
// share a column range, each column of a cluster is used, every slot lies
// inside its cluster's columns, and events of different clusters do not
// overlap in time.
bool
packing_is_sound(const std::vector<CalPackSlot>& slots)
{
	for (size_t i = 0; i < slots.size(); i++) {
		const CalPackSlot& a = slots[i];
		if (a.column < 0 || a.span < 1 || a.column + a.span > a.columns)
			return false;
		for (size_t j = 0; j < slots.size(); j++) {
			if (i == j)
				continue;
			const CalPackSlot& b = slots[j];
			if (!intervals_overlap(a, b))
				continue;
			if (a.cluster != b.cluster || a.columns != b.columns)
				return false;
			bool shareColumns = a.column < b.column + b.span
				&& b.column < a.column + a.span;
			if (shareColumns)
				return false;
		}
	}
	for (size_t i = 0; i < slots.size(); i++) {
		for (int32 column = 0; column < slots[i].columns; column++) {
			bool used = false;
			for (size_t j = 0; j < slots.size() && !used; j++) {
				used = slots[j].cluster == slots[i].cluster
					&& slots[j].column == column;
			}
			if (!used)
				return false;
		}
	}
	return true;
}


}	// namespace


TEST(PackNone)
{
	std::vector<CalPackInput> inputs;
	CHECK_EQ(CalPackEvents(inputs).size(), (size_t)0);
}


TEST(PackOne)
{
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("a", 9 * 60, 10 * 60));
	const Expected expected[] = { { "a", 0, 1, 1 } };
	CHECK(packs_as(inputs, expected));
	CalPackSlot slot = CalPackEvents(inputs)[0];
	CHECK_EQ(slot.startMinute, 9 * 60);
	CHECK_EQ(slot.endMinute, 10 * 60);
	CHECK_EQ(slot.cluster, 0);
}


TEST(PackTwoOverlapping)
{
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("b", 9 * 60 + 30, 11 * 60));
	inputs.push_back(pack_input("a", 9 * 60, 10 * 60));
	const Expected expected[] = { { "b", 1, 2, 1 }, { "a", 0, 2, 1 } };
	CHECK(packs_as(inputs, expected));
}


TEST(PackTouchingEventsAreSeparateClusters)
{
	// 09:00-10:00 and 10:00-11:00 do not overlap: two clusters, each the
	// full width.
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("a", 9 * 60, 10 * 60));
	inputs.push_back(pack_input("b", 10 * 60, 11 * 60));
	const Expected expected[] = { { "a", 0, 1, 1 }, { "b", 0, 1, 1 } };
	CHECK(packs_as(inputs, expected));
	std::vector<CalPackSlot> slots = CalPackEvents(inputs);
	CHECK_EQ(slots[0].cluster, 0);
	CHECK_EQ(slots[1].cluster, 1);
}


TEST(PackChainReusesFirstColumn)
{
	// a overlaps b, b overlaps c, a and c do not: one cluster of two
	// columns, c back in the first.
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("a", 9 * 60, 10 * 60));
	inputs.push_back(pack_input("b", 9 * 60 + 30, 10 * 60 + 30));
	inputs.push_back(pack_input("c", 10 * 60, 11 * 60));
	const Expected expected[] = { { "a", 0, 2, 1 }, { "b", 1, 2, 1 },
		{ "c", 0, 2, 1 } };
	CHECK(packs_as(inputs, expected));
	std::vector<CalPackSlot> slots = CalPackEvents(inputs);
	CHECK_EQ(slots[0].cluster, slots[2].cluster);
}


TEST(PackNested)
{
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("outer", 9 * 60, 12 * 60));
	inputs.push_back(pack_input("middle", 10 * 60, 11 * 60));
	inputs.push_back(pack_input("inner", 10 * 60 + 15, 10 * 60 + 45));
	const Expected expected[] = { { "outer", 0, 3, 1 },
		{ "middle", 1, 3, 1 }, { "inner", 2, 3, 1 } };
	CHECK(packs_as(inputs, expected));
}


TEST(PackLongerFirstAtEqualStart)
{
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("a-short", 9 * 60, 9 * 60 + 30));
	inputs.push_back(pack_input("z-long", 9 * 60, 11 * 60));
	const Expected expected[] = { { "a-short", 1, 2, 1 },
		{ "z-long", 0, 2, 1 } };
	CHECK(packs_as(inputs, expected));
}


TEST(PackIdenticalTimesOrderedByKey)
{
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("c", 14 * 60, 15 * 60));
	inputs.push_back(pack_input("a", 14 * 60, 15 * 60));
	inputs.push_back(pack_input("b", 14 * 60, 15 * 60));
	const Expected expected[] = { { "c", 2, 3, 1 }, { "a", 0, 3, 1 },
		{ "b", 1, 3, 1 } };
	CHECK(packs_as(inputs, expected));

	// The same uid: the occurrence without a recurrence id first, then by
	// recurrence id.
	std::vector<CalPackInput> series;
	series.push_back(pack_input("s", 8 * 60, 9 * 60));
	series.back().key.hasRecurrenceId = true;
	series.back().key.recurrenceId = 200;
	series.push_back(pack_input("s", 8 * 60, 9 * 60));
	series.back().key.hasRecurrenceId = true;
	series.back().key.recurrenceId = 100;
	series.push_back(pack_input("s", 8 * 60, 9 * 60));
	std::vector<CalPackSlot> slots = CalPackEvents(series);
	CHECK_EQ(slots[2].column, 0);
	CHECK_EQ(slots[1].column, 1);
	CHECK_EQ(slots[0].column, 2);
}


TEST(PackZeroLengthAndMinimum)
{
	// A zero-length event packs as 15 minutes: one at 10:00 and one at
	// 10:10 overlap; one at 10:20 overlaps only the second and takes the
	// first column again.
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("a", 10 * 60, 10 * 60));
	inputs.push_back(pack_input("b", 10 * 60 + 10, 10 * 60 + 10));
	inputs.push_back(pack_input("c", 10 * 60 + 20, 10 * 60 + 20));
	const Expected expected[] = { { "a", 0, 2, 1 }, { "b", 1, 2, 1 },
		{ "c", 0, 2, 1 } };
	CHECK(packs_as(inputs, expected));
	std::vector<CalPackSlot> slots = CalPackEvents(inputs);
	CHECK_EQ(slots[0].endMinute, 10 * 60 + 15);
	CHECK_EQ(slots[1].startMinute, 10 * 60 + 10);
	CHECK_EQ(slots[1].endMinute, 10 * 60 + 25);
}


TEST(PackIntervalClipping)
{
	int32 start, end;
	CalPackInterval(600, 660, &start, &end);
	CHECK_EQ(start, 600);
	CHECK_EQ(end, 660);
	CalPackInterval(600, 605, &start, &end);
	CHECK_EQ(end, 615);
	CalPackInterval(1439, 1439, &start, &end);
	CHECK_EQ(start, 1425);
	CHECK_EQ(end, 1440);
	CalPackInterval(-30, 20, &start, &end);
	CHECK_EQ(start, 0);
	CHECK_EQ(end, 20);
	CalPackInterval(1400, 2000, &start, &end);
	CHECK_EQ(start, 1400);
	CHECK_EQ(end, 1440);
	CalPackInterval(700, 650, &start, &end);
	CHECK_EQ(start, 700);
	CHECK_EQ(end, 715);
}


TEST(PackThirtyInOneCluster)
{
	// Thirty events that all overlap: thirty columns, each its own.
	std::vector<CalPackInput> inputs;
	for (int32 i = 0; i < 30; i++) {
		BString uid;
		uid.SetToFormat("e%02d", (int)i);
		inputs.push_back(pack_input(uid.String(), 9 * 60 + i, 12 * 60));
	}
	std::vector<CalPackSlot> slots = CalPackEvents(inputs);
	CHECK_EQ(slots.size(), (size_t)30);
	for (int32 i = 0; i < 30; i++) {
		CHECK_EQ(slots[i].column, i);
		CHECK_EQ(slots[i].columns, 30);
		CHECK_EQ(slots[i].span, 1);
		CHECK_EQ(slots[i].cluster, 0);
	}
	CHECK(packing_is_sound(slots));
}


TEST(PackSpanOverFreeColumns)
{
	// big holds column 0 all morning; b and c take columns 1 and 2 until
	// 10:00; d (10:00-11:00) takes column 1 and spans into column 2, which
	// holds nothing that overlaps it; e after the cluster is full width.
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("big", 9 * 60, 12 * 60));
	inputs.push_back(pack_input("b", 9 * 60, 10 * 60));
	inputs.push_back(pack_input("c", 9 * 60, 10 * 60));
	inputs.push_back(pack_input("d", 10 * 60, 11 * 60));
	inputs.push_back(pack_input("e", 13 * 60, 14 * 60));
	const Expected expected[] = { { "big", 0, 3, 1 }, { "b", 1, 3, 1 },
		{ "c", 2, 3, 1 }, { "d", 1, 3, 2 }, { "e", 0, 1, 1 } };
	CHECK(packs_as(inputs, expected));
}


TEST(PackLoneLateEventIsWide)
{
	// a and b overlap at the start of the cluster; c overlaps only a, in
	// column 0, so it lands in column 1 and stays one column; a short x
	// in column 2 next to b leaves column 2 free for late, which spans.
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("a", 9 * 60, 11 * 60));
	inputs.push_back(pack_input("b", 9 * 60, 10 * 60));
	inputs.push_back(pack_input("x", 9 * 60, 9 * 60 + 30));
	inputs.push_back(pack_input("late", 10 * 60, 10 * 60 + 30));
	std::vector<CalPackSlot> slots = CalPackEvents(inputs);
	CHECK(packing_is_sound(slots));
	CHECK_EQ(slots[3].columns, 3);
	CHECK_EQ(slots[3].column, 1);
	CHECK_EQ(slots[3].span, 2);
	CHECK_EQ(slots[2].column, 2);
	CHECK_EQ(slots[2].span, 1);
}


TEST(PackOrderIndependent)
{
	std::vector<CalPackInput> inputs;
	inputs.push_back(pack_input("a", 8 * 60, 9 * 60));
	inputs.push_back(pack_input("b", 8 * 60 + 30, 10 * 60));
	inputs.push_back(pack_input("c", 8 * 60 + 30, 10 * 60));
	inputs.push_back(pack_input("d", 9 * 60, 9 * 60));
	inputs.push_back(pack_input("e", 9 * 60 + 45, 13 * 60));
	inputs.push_back(pack_input("f", 11 * 60, 12 * 60));
	inputs.push_back(pack_input("g", 11 * 60, 12 * 60));
	inputs.push_back(pack_input("h", 15 * 60, 16 * 60));
	inputs.push_back(pack_input("i", 23 * 60 + 50, 24 * 60));
	std::vector<CalPackSlot> reference = CalPackEvents(inputs);
	CHECK(packing_is_sound(reference));

	LayoutRandom random(20261111);
	for (int32 round = 0; round < 50; round++) {
		std::vector<CalPackInput> shuffled = inputs;
		layout_shuffle(shuffled, random);
		std::vector<CalPackSlot> slots = CalPackEvents(shuffled);
		for (size_t i = 0; i < shuffled.size(); i++) {
			size_t original = 0;
			while (strcmp(inputs[original].key.uid.String(),
					shuffled[i].key.uid.String()) != 0) {
				original++;
			}
			CHECK_EQ(slots[i].column, reference[original].column);
			CHECK_EQ(slots[i].columns, reference[original].columns);
			CHECK_EQ(slots[i].span, reference[original].span);
			CHECK_EQ(slots[i].cluster, reference[original].cluster);
		}
	}
}


TEST(PackRandomSetsAreSound)
{
	LayoutRandom random(42);
	for (int32 round = 0; round < 200; round++) {
		std::vector<CalPackInput> inputs;
		int32 count = 1 + (int32)random.Next(25);
		for (int32 i = 0; i < count; i++) {
			int32 start = (int32)random.Next(kCalMinutesPerDay);
			int32 length = (int32)random.Next(240);
			BString uid;
			uid.SetToFormat("r%d", (int)i);
			inputs.push_back(pack_input(uid.String(), start, start + length));
		}
		std::vector<CalPackSlot> slots = CalPackEvents(inputs);
		CHECK_EQ(slots.size(), inputs.size());
		CHECK(packing_is_sound(slots));
	}
}


TEST(LayoutKeyOrder)
{
	CalKey a = layout_key("a");
	CalKey b = layout_key("b");
	CHECK(CalLayoutKeyCompare(a, b) < 0);
	CHECK(CalLayoutKeyCompare(b, a) > 0);
	CHECK_EQ(CalLayoutKeyCompare(a, layout_key("a")), 0);
	CalKey a1 = a;
	a1.hasRecurrenceId = true;
	a1.recurrenceId = 5;
	CalKey a2 = a1;
	a2.recurrenceId = 7;
	CHECK(CalLayoutKeyCompare(a, a1) < 0);
	CHECK(CalLayoutKeyCompare(a1, a2) < 0);
	CHECK(CalLayoutKeyCompare(a2, a1) > 0);
	CHECK_EQ(CalLayoutKeyCompare(a1, a1), 0);
	// A key without a recurrence id ignores the stale recurrenceId field.
	CalKey stale = a;
	stale.recurrenceId = 99;
	CHECK_EQ(CalLayoutKeyCompare(a, stale), 0);
}


TEST(SpanningEventRule)
{
	CalFixedZone utc(0);
	CalDate day(2026, 11, 10);
	CHECK(CalIsSpanningEvent(all_day_event("a", day, 1)));
	CHECK(CalIsSpanningEvent(timed_event("t", utc, day, 9, 0,
		day.AddDays(1), 9, 0)));
	CHECK(!CalIsSpanningEvent(timed_event("t", utc, day, 9, 0,
		day.AddDays(1), 8, 59)));
	CHECK(!CalIsSpanningEvent(timed_event("t", utc, day, 22, 0,
		day.AddDays(1), 2, 0)));
}
