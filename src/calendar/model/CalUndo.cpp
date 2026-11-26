/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalUndo.h"


namespace {


BString
place_key(const entry_ref& ref)
{
	BString key;
	key.SetToFormat("%" B_PRIdDEV ":%" B_PRIdINO ":%s", ref.device,
		ref.directory, ref.name != NULL ? ref.name : "");
	return key;
}


}	// namespace


CalUndoOutcome::CalUndoOutcome()
	:
	kind(CAL_WRITE_EDIT),
	dropped(false)
{
}


CalUndoStack::CalUndoStack(CalEventWriter& writer, int32 depth)
	:
	fWriter(writer),
	fDepth(depth > 0 ? depth : 1)
{
}


void
CalUndoStack::Record(const CalWriteResult& result)
{
	Entry entry;
	entry.kind = result.kind;
	switch (result.kind) {
		case CAL_WRITE_EDIT:
			entry.refA = result.previousRef;
			entry.refB = result.ref;
			entry.contentA = result.before;
			entry.contentB = result.after;
			entry.calendarA = result.calendarNameBefore;
			entry.calendarB = result.calendarNameAfter;
			if (!(result.previousRef == result.ref))
				fKnown.erase(place_key(result.previousRef));
			_Remember(result.ref, result.version);
			break;
		case CAL_WRITE_CREATE:
			entry.outside = result.ref;
			_Remember(result.ref, result.version);
			break;
		case CAL_WRITE_DELETE:
			entry.outside = result.previousRef;
			entry.trashed = result.ref;
			break;
		default:
			return;
	}
	fUndo.push_back(entry);
	while ((int32)fUndo.size() > fDepth)
		fUndo.pop_front();
	fRedo.clear();
}


bool
CalUndoStack::CanUndo() const
{
	return !fUndo.empty();
}


bool
CalUndoStack::CanRedo() const
{
	return !fRedo.empty();
}


int32
CalUndoStack::CountUndo() const
{
	return (int32)fUndo.size();
}


int32
CalUndoStack::CountRedo() const
{
	return (int32)fRedo.size();
}


status_t
CalUndoStack::Undo(CalUndoOutcome* outcome)
{
	return _Step(fUndo, fRedo, true, outcome);
}


status_t
CalUndoStack::Redo(CalUndoOutcome* outcome)
{
	return _Step(fRedo, fUndo, false, outcome);
}


void
CalUndoStack::Clear()
{
	fUndo.clear();
	fRedo.clear();
	fKnown.clear();
}


status_t
CalUndoStack::_Step(std::deque<Entry>& from, std::deque<Entry>& to, bool undo,
	CalUndoOutcome* outcome)
{
	if (outcome == NULL || from.empty())
		return B_BAD_VALUE;
	*outcome = CalUndoOutcome();
	Entry entry = from.back();
	from.pop_back();
	outcome->kind = entry.kind;
	status_t status = _Replay(entry, undo, outcome);
	if (status == B_OK)
		to.push_back(entry);
	else if (status == B_MISMATCHED_VALUES || status == B_ENTRY_NOT_FOUND)
		outcome->dropped = true;
	else
		from.push_back(entry);
	return status;
}


status_t
CalUndoStack::_Replay(Entry& entry, bool undo, CalUndoOutcome* outcome)
{
	if (entry.kind == CAL_WRITE_EDIT) {
		const entry_ref& current = undo ? entry.refB : entry.refA;
		const entry_ref& target = undo ? entry.refA : entry.refB;
		std::map<BString, CalPimEventVersion>::const_iterator known
			= fKnown.find(place_key(current));
		// A file this stack does not know the state of was not left by
		// it: something else wrote it.
		if (known == fKnown.end())
			return B_MISMATCHED_VALUES;
		CalPimEventVersion expected = known->second;
		entry_ref written;
		CalPimEventVersion version;
		status_t status = fWriter.Save(current, expected,
			undo ? entry.contentA : entry.contentB,
			(undo ? entry.calendarA : entry.calendarB).String(),
			current == target ? NULL : &target, &written, &version, NULL);
		if (status != B_OK)
			return status;
		if (!(written == current))
			fKnown.erase(place_key(current));
		_Remember(written, version);
		outcome->ref = written;
		return B_OK;
	}

	// A create is undone into the Trash, a delete out of it.
	bool toTrash = (entry.kind == CAL_WRITE_CREATE) == undo;
	if (toTrash) {
		entry_ref trashed;
		status_t status = fWriter.Trash(entry.outside, &trashed);
		if (status != B_OK)
			return status;
		entry.trashed = trashed;
		outcome->ref = trashed;
		return B_OK;
	}
	entry_ref restored;
	status_t status = fWriter.PutBack(entry.trashed, entry.outside, &restored);
	if (status != B_OK)
		return status;
	entry.outside = restored;
	outcome->ref = restored;
	return B_OK;
}


void
CalUndoStack::_Remember(const entry_ref& ref, const CalPimEventVersion& version)
{
	fKnown[place_key(ref)] = version;
}
