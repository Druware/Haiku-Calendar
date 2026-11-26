/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_QUERY_H
#define CAL_QUERY_H


// The range and live queries behind an interface the store uses
// (docs/design/calendar-app.md section 3.3): CalQuerySource, its
// production implementation CalBQuerySource over BQuery, and CalHitFilter,
// which keeps the hits that are events of a calendar below the root. The
// tests have a fake source (tests/unit/calendar_store/support).
//
// What BFS reports, pinned on the box by tests/unit/calendar_store/
// CalBQuerySourceTest.cpp (hrev60382, section 11 item 2 of the design):
//
// - A live query sends B_QUERY_UPDATE with an "opcode". Without
//   B_QUERY_WATCH_ALL: B_ENTRY_CREATED when a file starts to match (also
//   when a later attribute write completes the match), B_ENTRY_REMOVED when
//   it stops matching or is deleted, and nothing at all for an attribute
//   change on a file that matches before and after; a rename or a move of
//   a matching file is B_ENTRY_REMOVED for the old name, then
//   B_ENTRY_CREATED for the new one, with the same node.
// - With B_QUERY_WATCH_ALL (BQuery::SetFlags) an attribute change on a
//   file that matches before and after is B_ATTR_CHANGED ("device",
//   "directory", "node", "attr", "cause"; no "name"), and a rename or move
//   of a matching file is one B_ENTRY_MOVED ("device", "from directory",
//   "to directory", "node", "name", "from name"). Every attribute write
//   counts, indexed or not (BFS updates live queries before it looks for
//   the index), and so do the size and last_modified changes of a write to
//   the file; a write of the same value does not.
// - The daemon's rewrite (CalPimStore::WriteFile: a dot-named temporary
//   with all its attributes, renamed over the final name) is
//   B_ENTRY_CREATED for the temporary, B_ENTRY_REMOVED for the replaced
//   node (under the final name), then B_ENTRY_MOVED from the temporary to
//   the final name (or REMOVED temporary plus CREATED final without
//   B_QUERY_WATCH_ALL). When another BNode holds the replaced node open,
//   its B_ENTRY_REMOVED comes only when that node is closed, after the new
//   node arrived under the same name: a removal is applied by node, never
//   by name.
// - A node watch (watch_node with B_WATCH_STAT | B_WATCH_ATTR) on a node
//   that a rename replaces reports nothing about the replacement; with
//   B_WATCH_NAME it gets B_ENTRY_REMOVED. Inode numbers are reused at once
//   (a rewrite's new node may get the number of a file deleted just
//   before), and a watch on a freed number went on reporting for the next
//   file given it (seen in the CA-2 spike). The store therefore uses no
//   node watches at all: its live query has B_QUERY_WATCH_ALL, which
//   reports attribute changes of every matching file with no per-file
//   budget (the 1500-watch budget and its 20-second re-read fallback of
//   section 3.3 are not needed).
// - The compound predicate (CAL:end > from) && (CAL:start < to) answers
//   exactly the overlapping files, the same set as the single-predicate
//   fallback CAL:end > from with the start test applied in memory.


#include <vector>

#include <Entry.h>
#include <Messenger.h>
#include <Node.h>
#include <String.h>
#include <SupportDefs.h>


class BQuery;
struct CalEvent;


struct CalQueryHit {
	entry_ref	ref;
	node_ref	node;
};


enum CalQueryMode {
	CAL_QUERY_COMPOUND = 0,		// (CAL:end > from) && (CAL:start < to)
	CAL_QUERY_SINGLE			// CAL:end > from, the start test in memory
};


class CalQuerySource {
public:
	virtual						~CalQuerySource();

	// Every file of the volume whose [CAL:start, CAL:end) overlaps
	// [from, to): CAL:end > from and CAL:start < to. Not filtered by path
	// (the store applies CalHitFilter). *hits is replaced.
	virtual	status_t			Fetch(int64 from, int64 to,
									std::vector<CalQueryHit>* hits) = 0;
	// The same as Fetch, and from then on the B_QUERY_UPDATE messages of a
	// live query for that range (B_QUERY_WATCH_ALL, see above) go to
	// target. Replaces the previous live query. Updates may name files that
	// do not overlap [from, to) (the single-predicate mode) or that changed
	// again since; the receiver re-reads and checks.
	virtual	status_t			StartLive(int64 from, int64 to,
									const BMessenger& target,
									std::vector<CalQueryHit>* hits) = 0;
	virtual	void				StopLive() = 0;

	// Reads one file; CalEventReader::Read unless a test replaces it.
	virtual	status_t			Read(const entry_ref& ref, CalEvent* event);
	// Whether the CAL:start and CAL:end indices exist (searches still run
	// without them, slowly). True unless a source knows better.
	virtual	bool				IndicesPresent();
};


class CalBQuerySource : public CalQuerySource {
public:
								CalBQuerySource(dev_t device,
									CalQueryMode mode = CAL_QUERY_COMPOUND);
	virtual						~CalBQuerySource();

	// The volume that holds path.
	static	status_t			DeviceOf(const char* path, dev_t* device);

	virtual	status_t			Fetch(int64 from, int64 to,
									std::vector<CalQueryHit>* hits);
	virtual	status_t			StartLive(int64 from, int64 to,
									const BMessenger& target,
									std::vector<CalQueryHit>* hits);
	virtual	void				StopLive();
	virtual	bool				IndicesPresent();

			CalQueryMode		Mode() const { return fMode; }

private:
			status_t			_Open(BQuery* query, int64 from, int64 to,
									const BMessenger* target,
									std::vector<CalQueryHit>* hits);

			dev_t				fDevice;
			CalQueryMode		fMode;
			BQuery*				fLive;
};


// Keeps the hits that are events of a calendar: a file directly in a
// directory two levels below the root (<root>/<account>/<calendar>/<file>),
// no part of that path starting with a dot (the daemon's temporaries are
// dot-named), and not below a Trash directory.
class CalHitFilter {
public:
								CalHitFilter();
								CalHitFilter(const char* root,
									const std::vector<BString>& trash);

	// The root and the Trash directories are normalised (BPath, symbolic
	// links resolved) when they exist.
			void				SetRoot(const char* root);
			void				SetTrashDirectories(
									const std::vector<BString>& trash);

	// path is absolute and normalised (as BPath gives it for an entry_ref).
	// *sourceKey (may be NULL) gets "<account>/<calendar>".
			bool				Accept(const char* path,
									BString* sourceKey) const;
			bool				Accept(const entry_ref& ref,
									BString* sourceKey) const;

	// The default Trash directories: CalPimStore::TrashDirectories.
	static	std::vector<BString> SystemTrashDirectories();

private:
			BString				fRoot;
			std::vector<BString> fTrash;
};


#endif	// CAL_QUERY_H
