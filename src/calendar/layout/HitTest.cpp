/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "HitTest.h"

#include <math.h>

#include <algorithm>


CalGridHit
CalHitTestGrid(const CalGridLayout& layout, BPoint where)
{
	CalGridHit hit;
	hit.kind = CAL_GRID_HIT_NONE;
	hit.chip = -1;
	hit.event = -1;
	hit.column = layout.ColumnAt(where.x);
	hit.minute = 0;
	if (hit.column < 0 || where.y < 0
		|| where.y >= layout.metrics.gridHeight) {
		hit.column = -1;
		return hit;
	}
	hit.date = layout.columns[hit.column].date;
	int32 minute = (int32)floorf(layout.MinuteForY(where.y));
	hit.minute = std::max((int32)0, std::min(
		minute / kCalSnapMinutes * kCalSnapMinutes,
		kCalMinutesPerDay - kCalSnapMinutes));
	hit.kind = CAL_GRID_HIT_SLOT;

	for (size_t i = layout.chips.size(); i-- > 0;) {
		const CalGridChip& chip = layout.chips[i];
		if (!CalFrameContains(chip.frame, where))
			continue;
		hit.chip = (int32)i;
		hit.event = chip.event;
		hit.kind = CAL_GRID_HIT_EVENT;
		float height = chip.frame.Height() + 1;
		if (height >= kCalResizeMinimumHeight) {
			if (!chip.continuesBefore
				&& where.y < chip.frame.top + kCalResizeZone) {
				hit.kind = CAL_GRID_HIT_EVENT_TOP;
			} else if (!chip.continuesAfter
				&& where.y >= chip.frame.bottom + 1 - kCalResizeZone) {
				hit.kind = CAL_GRID_HIT_EVENT_BOTTOM;
			}
		}
		break;
	}
	return hit;
}


CalBandHit
CalHitTestBand(const CalGridLayout& layout, BPoint where)
{
	CalBandHit hit;
	hit.kind = CAL_BAND_HIT_NONE;
	hit.bar = -1;
	hit.event = -1;
	hit.column = layout.ColumnAt(where.x);
	hit.lane = -1;
	if (hit.column < 0 || where.y < 0
		|| where.y >= layout.bandContentHeight) {
		hit.column = -1;
		return hit;
	}
	hit.date = layout.columns[hit.column].date;
	hit.lane = (int32)floorf(where.y / layout.metrics.laneHeight);
	hit.kind = CAL_BAND_HIT_DAY;
	for (size_t i = layout.bars.size(); i-- > 0;) {
		if (CalFrameContains(layout.bars[i].frame, where)) {
			hit.kind = CAL_BAND_HIT_BAR;
			hit.bar = (int32)i;
			hit.event = layout.bars[i].event;
			break;
		}
	}
	return hit;
}


CalMonthHit
CalHitTestMonth(const CalMonthLayout& layout, BPoint where)
{
	CalMonthHit hit;
	hit.kind = CAL_MONTH_HIT_NONE;
	hit.cell = -1;
	hit.item = -1;
	hit.event = -1;
	hit.slot = -1;
	for (size_t i = 0; i < layout.cells.size(); i++) {
		if (CalFrameContains(layout.cells[i].frame, where)) {
			hit.cell = (int32)i;
			break;
		}
	}
	if (hit.cell < 0)
		return hit;

	const CalMonthCell& cell = layout.cells[hit.cell];
	hit.kind = CAL_MONTH_HIT_CELL;
	hit.date = cell.date;
	if (cell.hasMore && CalFrameContains(cell.moreFrame, where)) {
		hit.kind = CAL_MONTH_HIT_MORE;
		hit.slot = cell.capacity - 1;
		return hit;
	}
	for (size_t i = layout.items.size(); i-- > 0;) {
		const CalMonthItem& item = layout.items[i];
		if (item.week != cell.week || !CalFrameContains(item.frame, where))
			continue;
		hit.kind = CAL_MONTH_HIT_ITEM;
		hit.item = (int32)i;
		hit.event = item.event;
		hit.slot = item.slot;
		return hit;
	}
	float below = where.y - cell.frame.top - layout.numberHeight;
	if (below >= 0 && layout.rowHeight > 0)
		hit.slot = (int32)floorf(below / layout.rowHeight);
	return hit;
}


CalMiniHit
CalHitTestMiniMonth(const CalMiniMonthLayout& layout, BPoint where)
{
	CalMiniHit hit;
	hit.kind = CAL_MINI_HIT_NONE;
	hit.cell = -1;
	hit.inMonth = false;
	if (layout.previousFrame.IsValid()
		&& CalFrameContains(layout.previousFrame, where)) {
		hit.kind = CAL_MINI_HIT_PREVIOUS;
		return hit;
	}
	if (layout.nextFrame.IsValid()
		&& CalFrameContains(layout.nextFrame, where)) {
		hit.kind = CAL_MINI_HIT_NEXT;
		return hit;
	}
	if (CalFrameContains(layout.titleFrame, where)) {
		hit.kind = CAL_MINI_HIT_TITLE;
		return hit;
	}
	for (int32 i = 0; i < kCalMiniMonthWeeks * 7; i++) {
		if (CalFrameContains(layout.cells[i].frame, where)) {
			hit.kind = CAL_MINI_HIT_DAY;
			hit.cell = i;
			hit.date = layout.cells[i].date;
			hit.inMonth = layout.cells[i].inMonth;
			break;
		}
	}
	return hit;
}


CalYearHit
CalHitTestYear(const CalYearLayout& layout, BPoint where)
{
	CalYearHit hit;
	hit.kind = CAL_MINI_HIT_NONE;
	hit.month = 0;
	for (int32 i = 0; i < 12; i++) {
		const CalMiniMonthLayout& month = layout.months[i];
		if (!CalFrameContains(month.frame, where))
			continue;
		CalMiniHit mini = CalHitTestMiniMonth(month, where);
		if (mini.kind == CAL_MINI_HIT_TITLE) {
			hit.kind = CAL_MINI_HIT_TITLE;
			hit.month = i + 1;
		} else if (mini.kind == CAL_MINI_HIT_DAY && mini.inMonth) {
			hit.kind = CAL_MINI_HIT_DAY;
			hit.month = i + 1;
			hit.date = mini.date;
		}
		break;
	}
	return hit;
}
