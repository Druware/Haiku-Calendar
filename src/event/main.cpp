/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// EnhancedMailEvent: the Event application of the Enhanced Mail Daemon
// (docs/design/note-event-apps.md Part C).


#include "EventApp.h"


int
main()
{
	EventApp application;
	application.Run();
	return application.ExitStatus();
}
