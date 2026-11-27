/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalEventReader.h"

#include <strings.h>
#include <unistd.h>

#include <Mime.h>
#include <Node.h>
#include <NodeInfo.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/PimFiles.h>

#include "CalEvent.h"


namespace {


status_t
read_once(const entry_ref& ref, CalEvent* event)
{
	BNode node(&ref);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;

	char type[B_MIME_TYPE_LENGTH];
	BNodeInfo info(&node);
	status = info.InitCheck();
	if (status != B_OK)
		return status;
	status = info.GetType(type);
	if (status == B_ENTRY_NOT_FOUND)
		return B_BAD_TYPE;
	if (status != B_OK)
		return status;
	if (strcasecmp(type, CAL_EVENT_TYPE) != 0)
		return B_BAD_TYPE;

	CalEventAttributes attributes;
	status = CalEventAttributes::Read(node, &attributes);
	if (status != B_OK)
		return status;
	if (!attributes.hasStart)
		return B_NAME_NOT_FOUND;

	CalPimSyncAttributes sync;
	status = CalPimSyncAttributes::Read(node, &sync);
	if (status != B_OK)
		return status;

	node_ref nodeRef;
	status = node.GetNodeRef(&nodeRef);
	if (status != B_OK)
		return status;

	event->ref = ref;
	event->node = nodeRef;
	event->uid = attributes.uid;
	event->summary = attributes.summary;
	event->location = attributes.location;
	event->tz = attributes.tz;
	event->status = attributes.status;
	event->error = sync.error;
	event->etag = sync.etag;
	event->start = attributes.start;
	event->end = attributes.end;
	event->allDay = attributes.allDay;
	event->hasRrule = !attributes.rrule.IsEmpty();
	event->hasRecurrenceId = attributes.hasRecurrenceId;
	event->recurrenceId = attributes.hasRecurrenceId
		? attributes.recurrenceId : 0;
	event->readonly = sync.readonly;
	event->dirty = sync.dirty;
	event->synced = !sync.href.IsEmpty();
	event->sourceReadOnly
		= CalPimStore::CheckWritable(node) == B_NOT_ALLOWED;
	return B_OK;
}


}	// namespace


status_t
CalEventReader::Read(const entry_ref& ref, CalEvent* event)
{
	if (event == NULL)
		return B_BAD_VALUE;
	status_t status = B_BUSY;
	for (int32 attempt = 0; attempt < kBusyRetries; attempt++) {
		if (attempt > 0)
			usleep(1000);
		status = read_once(ref, event);
		if (status != B_BUSY)
			break;
	}
	return status;
}
