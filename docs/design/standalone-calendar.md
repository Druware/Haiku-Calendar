# Standalone Calendar: its own PIM library, no Mail daemon, and subscriptions through a background server with loadable source add-ons

Status: draft for orchestrator review, not yet approved. Date: 2026-11-26. Author: Researcher agent. Inputs: this tree at `948bf6a` (`config.mk`, `Makefile`, `src/calendar`, `src/event`, `src/testhook`, `tests/`, `tools/build-package.sh`, `tools/check-provenance.sh`, `tools/check-release-clean.sh`, `packaging/`, `docs/design/calendar-app.md`, `docs/design/event-app.md`, `docs/spikes/calendar-time.md`) and, read only, the Enhanced Mail repository at `../EnhancedEmailDaemon` (`src/kit/headers/EnhancedMail/{ICalendar,EventAttributes,PimFiles,PimTypes,Paths,AddOnAbi,AddOnManager,Http,Logger,NoteMessage,Defs}.h`, `src/kit/pim/*.cpp` sizes and includes, `src/kit/http/HttpClient.cpp` includes, `Makefile` BuildConfig generation, `packaging/launch/enhanced-mail`, `docs/design/packaging.md` F2 to F5, `docs/spikes/netservices-link.md`). Nothing in this document has been compiled or run. Anything not read in a source file is marked UNVERIFIED and collected in section 14. This document is normative for names, file layout and message names once approved; headers committed by the first package that creates them are authoritative over the sketches here after that.

The goal in one paragraph. Calendar and Event stop depending on the Enhanced Mail kit and daemon. The PIM code they use is copied into this repository as a static library, `libcal`. Calendar always works on `~/Calendar`. A small background server, `calendar_sync`, started by the Haiku launch daemon, mirrors read-only subscriptions (`.ics` files, `webcal`, `http(s)` URLs) into `~/Calendar/Subscriptions/<name>/` as ordinary event files, through source add-ons it loads at start. Calendar and Event keep reading files as they do now. Mail integration returns later as one more source add-on on the same API.

## 0. Facts established while writing this design

Read from the trees named above.

- **What the apps take from the kit.** `grep -rhoE 'Em[A-Z]...|kEm...|EM_...' src tests` gives the symbol set of section 2.1 (about 40 distinct names). The apps include `EnhancedMail/` headers in 18 files under `src/` and 25 under `tests/`; the headers are `Account.h`, `AddOnAbi.h` (tests only, through `tests/support/MailStoreTestUtil.h`), `BuildConfig.h`, `Defs.h`, `EventAttributes.h`, `ICalendar.h`, `Logger.h`, `MailStore.h` (tests only, same helper), `NoteMessage.h`, `Paths.h`, `PimFiles.h`, `PimState.h` (through `PimFiles.h`), `PimTypes.h`, `Protocol.h`. `config.mk` finds the kit through `EM_KIT_DIR` and links `libenhancedmail.a -lnetservices -lshared -lbe -lmail -lbnetapi -lnetwork -lroot` (`LINK_KIT`); the top `Makefile` target `kit-check` builds the kit and refuses a kit of the other build kind.
- **Build kind and signatures come from the kit's generated `BuildConfig.h`** (mail `Makefile` lines 153 to 220): `EM_DEV_BUILD` or `EM_RELEASE_BUILD`, `kEmCalendarSignature`, `kEmEventSignature` (`application/x-vnd.Druware-EnhancedMailCalendar`, `...Event`, plus `-dev` in dev builds), `kEmSettingsDirName` (`EnhancedMail` or `EnhancedMail-dev`), `kEmCalendarRootDirName` (`calendar` or `calendar-dev`), `kEmDaemonSignature`, `kEmVersionString`, and in dev builds the `EM_DEV_ONLY_TRANSLATION_UNIT` marker macro that `tools/check-release-clean.sh` looks for (`EM_DEV_BUILD_MARKER`). `src/calendar/Makefile` reads the signature out of that file with `sed` for the rdef; `src/testhook/SettingsTestHook.{h,cpp}` includes it for the build kind.
- **Settings live in the mail daemon's settings directory today.** `CalendarApp::_Setup` calls `EmPaths::SettingsDirectory` (`~/config/settings/EnhancedMail`, dev `EnhancedMail-dev`) and keeps `calendar.settings` there (`CalSettings::kFileName`). The same directory is read by `CalMode.cpp` for `accounts/`.
- **Two modes today** (`src/calendar/model/CalMode.cpp`): `CalChooseRoot` uses `EmPaths::CalendarRoot` (`~/calendar`) when `CalDaemonSyncsCalendars` finds an enabled `EmAccount` with an enabled calendar service, else `~/Calendar` with `CalEnsureLocalCalendar` (creates `Local/Calendar` unless the root already lists a calendar, `CalSourceModel`) and `EmCreatePimIndices`. Both share the `<root>/<account>/<calendar>/<file>` layout (`CalSourceModel`, `CalHitFilter::Accept` in `CalQuery.cpp`).
- **Daemon-only code in the apps.** `CalSyncNudge`, `CalNudgeSink`, `CalDaemonNudgeSink` (`model/CalSyncNudge.{h,cpp}`, send `kEmMsgCheckNow` to `kEmDaemonSignature`), used by `CalendarApp.cpp` (`fSyncSink`, `fNudge`, `MoveHandler`), `EventApp.cpp`, `EventWindow` (constructor parameter `CalSyncNudge*`), `TimeGridView.cpp` (`CalGridMoveWriter`), `MainWindow::SyncNow` and the menu item `kMsgSync` ("Sync now", `kUiMainCalendarSync`, shortcut R); `SidebarView::ShowContextMenu` adds "Sync now" for every source whose `CalSource::IsLocal()` is false (`kMsgMenuSync`, `SidebarView::SyncNow(key)`); `--daemon <signature>` option in `CalendarApp.cpp:324` and `EventApp.cpp:164`; `fAccountCalendars` in both apps; texts that mention the server, the daemon or `emctl` at `CalendarApp.cpp:176, 864, 919`, `EventWindow.cpp:1232, 1630, 1639, 1838`, `MainWindow.cpp:593`, `Calendar.rdef.in:51`, `Event.rdef.in:48`; `MainWindow.cpp:72` (the daemon's 180 day sync window).
- **The sync identity attributes are inert in local mode.** `CalEventReader` reads `PIM:readonly`, `PIM:dirty`, `PIM:error`, `PIM:etag`, `PIM:href` into `CalEvent`; `CalSourceModel` reads `PIM:collection_href` and `PIM:last_sync` of a calendar directory (`CalSources.cpp:324-332`); `MainWindow.cpp:908-917` shows "Synced N minutes ago" from the largest `PIM:last_sync` of the enabled calendars. `CalEvent::IsSeriesMaster()` is `readonly && !hasRecurrenceId` (`CalEvent.cpp:87`) and hides the file from every view and from search (`CalEventStore::_Shown`, `CalSearch.cpp:102`); `IsViewOnly()` is `readonly || IsSeriesMaster()`. This matters in section 5.5: marking every mirrored event `PIM:readonly = 1` would hide all its single events.
- **The MIME type of an event file is `text/calendar`** (`EM_PIM_EVENT_TYPE`, set as `BEOS:TYPE` by `EmPimStore::WriteFile`, checked by `CalEventReader` with `strcasecmp`). Nothing in this repository or its package registers the type or its `CAL:*` attr-info: `EmRegisterPimTypes` (merges the `CAL:*` columns into the `text/calendar` type) is called only by the mail daemon at its start (`DaemonCore.cpp:720`); the apps call only `EmCreatePimIndices` in local mode. The post-install script and the rdefs only list `text/calendar` as a supported type. So existing `~/Calendar` files keep working if `libcal` keeps writing the same type and attribute names.
- **The kit's iCalendar parser has limits that a feed exceeds**: 4 MiB input and 20000 content lines (`ICalendar.h` header comment); a feed with a few thousand events has more lines. `EmEventZones` knows eight zone names; `EmEventAttributes::Derive` returns `B_NOT_SUPPORTED` for any other TZID ("never guessed"), and real feeds use IANA names. `docs/spikes/calendar-time.md` found that `localtime_r` with `TZ=:<IANA name>` applies any zone's rules through libroot's ICU backend (an unknown name silently gives GMT), which `CalSystemZone` already relies on for the system zone.
- **HTTP in the kit** is `EmHttpClient` (`src/kit/http/HttpClient.cpp`, 655 lines): the legacy `BHttpRequest` / `BUrlProtocolRoster` of the private `libnetservices.a`, which needs the private `libshared.a` as well and the private headers through `-isystem` (mail spike S3 `docs/spikes/netservices-link.md`: PIC link into a shared object works with `-Wl,--exclude-libs=libnetservices.a:libshared.a -lnetservices -lshared`; strict certificate refusal works; redirects are not followed by the kit). `config.mk` of this repository already links `-lnetservices -lshared` for the apps and builds arm64 packages (`948bf6a`), so the archives exist in `haiku_devel` on both architectures; running HTTPS on arm64 is UNVERIFIED. Whether the public `netservices2` API (`BHttpSession`) is installed on the boxes is UNVERIFIED (U1).
- **Launch.** The mail repository established (`docs/design/packaging.md` F2, F5) that a package in the user installation location puts a job definition in `data/launch/<file>`, which `launch_daemon` reads at step 2 of its user-session list (`~/config/data/launch`), and that `data/user_launch` is read from the system locations only (`/boot/system/data/user_launch`, `/boot/system/non-packaged/data/user_launch`), so a user package cannot use it. This design therefore uses `data/launch`, not `data/user_launch` as the request suggested. Job files are read once per session: a newly installed package starts nothing until the next login.
- **The mail add-on pattern** (`AddOnAbi.h`, `AddOnManager.h`): extern "C" entry points `em_addon_abi_version`, `em_addon_info` (static `EmAddOnInfo`), optional `em_addon_init` / `em_addon_fini`, a `em_<role>_create(host, config, &instance, &ops)`; every struct starts with `uint32 size` and a consumer reads a member only if `EM_HAS(ptr, member)`; the host passes a table of callbacks (`EmHost`: `log`, `cancel_requested`, ...); ops table with `run_job`, `cancel`, `destroy`; add-on id equals the file name; search roots ordered, later wins by id; the manager loads a private snapshot copy for hot reload and wraps calls in try/catch with quarantine. This design copies the entry-point and `size`-prefix pattern and leaves out hot reload, snapshots and quarantine.

## 1. Decision summary

| # | Decision |
|---|---|
| D1 | A new static library `libcal` in `src/libcal/` holds every PIM function the apps use, copied from the Enhanced Mail kit, renamed `Em*` to `Cal*` and trimmed to calendar events (section 2). The package builds and runs with no Enhanced Mail headers, library or package, and `EM_KIT_DIR`, `enhanced_mail_devel`, `HC_KIT_MIN` and `--kit-min` disappear. |
| D2 | Attribute names (`CAL:*`, `PIM:*`), the MIME type `text/calendar`, the file layout and the file names stay exactly as they are, so every existing `~/Calendar` file keeps working. Two new attribute names are added (section 5.5): `CAL:readonly` and `CAL:subscription`. |
| D3 | The build kind and the names come from a `BuildConfig.h` this repository generates (`build/<config>/gen/HaikuCalendar/BuildConfig.h`), with `CAL_DEV_BUILD` / `CAL_RELEASE_BUILD` and constants `kCal*`. |
| D4 | Calendar and Event always work on `~/Calendar`. Daemon mode, the `EmAccountStore` check, the nudge classes, "Sync now" for daemon calendars, `--daemon` and every daemon or `emctl` text are removed. An existing `~/calendar` tree is left alone and not shown (section 4). |
| D5 | Subscriptions are read-only mirrors in `~/Calendar/Subscriptions/<name>/`, same `<root>/<account>/<calendar>/<file>` layout. Each refresh replaces the mirror's events with the source's, per event file, idempotently (section 5). |
| D6 | The subscription list is `~/config/settings/HaikuCalendar/subscriptions.settings`, a flattened BMessage written atomically by the Calendar only (the desired state). The server reads it and reconciles directories to it; it writes only state attributes on the mirror directories (section 5.3). |
| D7 | One background program `calendar_sync` (signature `application/x-vnd.Druware-CalendarSync`, `B_SINGLE_LAUNCH`, background app), started by `launch_daemon` from `data/launch/haiku-calendar-sync` and, if it is not running, by the Calendar on demand. It loads source add-ons, schedules refreshes, mirrors, logs (section 6). |
| D8 | Source add-ons are Haiku add-ons with a small versioned C ABI, `HaikuCalendar/SourceAbi.h` (section 7): an info struct (id, name, URL schemes, file types), a create function that validates the settings, and one `fetch` op that returns a raw iCalendar blob with cache validators. The server parses, expands and mirrors; the add-on only fetches. |
| D9 | The first add-on `ical` (file `add-ons/HaikuCalendar/sources/ical`) fetches `file://` and local paths, `http(s)://`, `webcal://` and `webcals://` (both over https) with the legacy `BHttpRequest` behind one small seam (section 8). |
| D10 | Read-only is a marker on the files (`CAL:readonly` = 1, new `CalEvent::sourceReadOnly`) and on the calendar directory (`CAL:readonly`, new `CalSource::readOnly`), not `PIM:readonly`, which keeps its meaning "series member or master" (section 5.5). |
| D11 | The apps keep reading files only. The Calendar talks to the server with three messages (refresh, reload, quit) and learns the state from directory attributes it already watches (section 6.3). |
| D12 | Recurrence: the mirror first ships with the reader's existing behaviour (a series master is drawn once), then an expander in `libcal` materialises occurrences in the convention the reader already understands (hidden master with `PIM:readonly` = 1 plus occurrence files with `CAL:recurrence_id`), last and droppable (phase 10, section 5.6). |
| D13 | Signatures: rename to `application/x-vnd.Druware-Calendar`, `-CalendarEvent`, `-CalendarSync` (recommended; open question Q1). Settings move to `~/config/settings/HaikuCalendar`. |
| D14 | Mail integration later is an add-on for the same API, not part of this work (section 10). |
| D15 | Test policy as in the existing tree: each phase runs only the areas it touches; the one release build, `check-release-clean` and `make package` come at the end. |

## 2. The library `libcal`

### 2.1 Inventory: what the apps use, and what happens to it

The count is from `grep` over `src/` and `tests/` (uses in parentheses where large). "Keep" means copied with the rename of 2.3 and the existing behaviour and tests; "trim" means copied with parts dropped; "drop" means not copied.

| Kit symbol or file | Used by | Decision |
|---|---|---|
| `ICalendar.h`, `pim/ICalendar.cpp` (1572 lines): `EmICalendar`, `EmICalComponent` (71), `EmICalProperty` (14), `EmICalDateTime` (9) | model, `EventWindow`, `CalImport`, `CalEventDraft`, tests | Keep as `CalICalendar` etc. Add an optional `CalICalLimits` argument to `Parse` (defaults are today's values) so the server can raise the 4 MiB / 20000-line limits for a feed (section 5.2). `InitCalendar` writes `PRODID:-//Druware//HaikuCalendar//EN` (today `-//Druware//EnhancedMail//EN`); existing files keep theirs. |
| `EventAttributes.h`, `pim/EventAttributes.cpp` (638): `EmEventAttributes` (`Derive`, `ToMessage`, `Read`, `Names`), `EmEventZones` (`IsKnown`, `ToUtc`) | reader, writer, draft, tests | Keep. Add a zone resolver hook to `Derive` for TZIDs the table does not know (section 5.7). `CAL:type` stays "event". |
| `PimFiles.h`, `pim/PimFiles.cpp` (2548 lines): `EmPimStore` | writer, undo, import, tests | Trim to the event subset: `WriteFile` and its private helpers (atomic write, `read_carried`, `is_dropped`, indexed-string cap, fault injection `SetWriteFaultForTesting` for the tests that use it), `WriteEvent`, `CreateLocalEvent`, `SaveEventEdit`, `ReadEventVersion`, `ReadSyncAttributes`, `SetDirty`, `SetError`, `SanitiseName`, `EventFileName`, `UniqueName`, `TrashDirectories`, `MoveToTrash`, `RemoveStaleTemporaries`. Drop: `Scan`, `AdoptFromScan`, `EmPimScan*`, `ContactFileName`, `WriteContact`, `WriteNote`, `WriteConflictCopy`, `ReadNoteVersion`, `SaveNoteEdit`, `CreateLocalNote`, `Claim`, `ClearIdentity`, `FindInTrash`, `FindCollectionDirectory`, `CollectionDirectoryName`, the `NOTE:*` and contact parts, `EmPimNoteAttributes`, `EmPimNoteVersion`, the `EM_PIM_MAPPING_CONTACT`/`NOTE` values. `ContentHash` (SHA-256 from the kit's `OAuth.h`) is dropped: the mirror compares file bytes (section 5.4) and `WriteEvent` no longer sets `PIM:hash` from a hash it cannot compute (it writes `PIM:hash` only when the caller passes one in `CalPimSyncAttributes::hash`, as the kit does with the value it is given). `SetCollectionAttributes` is kept (the server uses it for `PIM:last_sync`). |
| `EmPimSyncAttributes` (23), `EmPimEventVersion` (30), `EmPimWritten` (8), the `EM_ATTR_PIM_*` names (about 60), `EM_PIM_EVENT_TYPE` (10), `kEmPimMaxFileBytes` (3 MiB), `EM_PIM_ITEM_EVENT` | model, window, tests | Keep as `CalPimSyncAttributes`, `CalPimEventVersion`, `CalPimWritten`, `CAL_ATTR_PIM_*`, `CAL_EVENT_TYPE`, `kCalMaxFileBytes`. All fields stay (account, href, etag, modified, dirty, synthesised, hash, readonly, error, conflictOf): they are the identity a future Mail or CalDAV add-on will write, and they are inert for local and mirrored files. `EM_PIM_ITEM_EVENT` (only a test fixture constant from `PimState.h`) goes. |
| `PimTypes.h`, `pim/PimTypes.cpp` (415): `EmCreatePimIndices`, `EmCreatePimIndicesWith`, `EmPimIsIndexedString`, `EmPimCapIndexedString`, `kEmPimIndexedStringLimit`; `EmRegisterPimTypes`, `EmRegisterPimType` | `CalMode.cpp`, `WriteFile` | Keep the indices (`CAL:start`, `CAL:end` int64; `CAL:uid`, `CAL:summary`, `CAL:calendar` string; `PIM:dirty` int32; drop the `NOTE:*` and `META:*` entries) and the string cap. Drop `EmRegisterPimTypes` (note and contact types). A `CalRegisterEventType` that merges the `CAL:*` columns into `text/calendar` (so Tracker shows them) is not part of this work (the apps never did it): Q8. |
| `NoteMessage.h`: `EmNewUuid`, `EmIsValidUtf8` (`EmIsValidUtf` in the request) | writer, draft, `CalImport` | Copy only these two functions (about 60 lines of `NoteMessage.cpp`, lines 1984 to 2029) into `libcal/Util.{h,cpp}` as `CalNewUuid`, `CalIsValidUtf8`. The rest of `NoteMessage` (2029 lines of RFC 822) is not copied. |
| `Paths.h`: `EmPaths::CalendarRoot`, `SettingsDirectory` | `CalendarApp`, `EventApp`, tests | Drop `EmPaths`. New `libcal/Paths.{h,cpp}` with `CalPaths::LocalRoot` (`~/Calendar`, name `kCalLocalRootName`), `SettingsDirectory` (`~/config/settings/<kCalSettingsDirName>`, mode 0700, creates), `SubscriptionsAccount` (`"Subscriptions"`), `LogFile`, `AddOnSearchPaths` (section 7.5). No `CalendarRoot` for `~/calendar`. |
| `Logger.h`: `EmLogger::Write` (10 sites), `kEmLogWarning`, `kEmLogError`, `EmLogSink`, `EmLogEntry`, `EmLogLevelName`; `log/*.cpp` (Logger 399, Redactor 1352, LogBus 815, LogClient, LogFile, ProtocolTrace) | apps, tests (`SetSink`) | Drop the lot. New `libcal/Log.{h,cpp}` (about 120 lines): `CalLog::Write(level, component, status, format, ...)`, `SetSink(CalLogSink*)`, `SetMinLevel`, a stderr sink for dev builds and no sink for release builds (as the kit: "dropped in release"), and a file sink used by the server only (section 6.6). No redactor: the rule is that callers never pass a URL, a path or a title to the log (a subscription URL is a credential: section 8.4). `tools/check-provenance.sh` rule 4 forbids `printf`, `fputs` and friends under `src/`; the stderr sink uses `write(2, ...)`. |
| `Defs.h`: `EM_SERVICE_CALENDAR` (12), `EM_SERVICE_MAIL_IN`, `EmService` | `CalMode`, `CalSyncNudge`, tests | Drop (daemon-only). |
| `Account.h`: `EmAccount`, `EmAccountStore`, `EmServiceConfig` | `CalMode.cpp`, `ModeTest.cpp` | Drop. |
| `Protocol.h`: `kEmMsgCheckNow`, `kEmMsgSyncStatus`, ... | `CalSyncNudge.cpp`, tests | Drop. Replaced by `HaikuCalendar/SyncProtocol.h` (section 6.3). |
| `MailStore.h`, `AddOnAbi.h` | `tests/support/MailStoreTestUtil.{h,cpp}` only (fake mail filter, `reset_scratch`, `read_text_file`, ...) | Drop the filter fakes; keep `reset_scratch`, `remove_scratch`, `write_file`, `read_text_file` in a renamed `tests/support/ScratchUtil.{h,cpp}`; the six includes of `MailStoreTestUtil.h` change. |
| `BuildConfig.h` (generated): `kEmCalendarSignature` (10), `kEmEventSignature` (8), `kEmDaemonSignature` (7), `kEmVersionString`, `EM_DEV_BUILD` (16), `EM_RELEASE_BUILD`, `EM_DEV_ONLY_TRANSLATION_UNIT` | apps, rdef, `SettingsTestHook`, `tools/` | Replaced by this repository's generated header, D3 and section 3.1. |
| `EmFilter`, `EmFilterOps`, `EmTest*`, `EM_TEST_*`, `EM_TOP_DIR`, `EM_BUILD_DIR`, `EM_IT_HOST`, `EM_PKG_*` | tests only | `EmFilter*` goes with the fakes. The test harness names (`EM_TEST_FIXTURE_DIR`, `EM_TEST_APP`, `EM_TEST_TIMEOUT`, `EM_TOP_DIR`, `EM_BUILD_DIR`, `EmTest`) and the `EM_PKG_ROOT` / `EM_PKG_DRY_RUN` variables of the package scripts are this repository's own harness, not the kit; they stay (renaming them is churn, Q9). |
| Everything else in the kit: `Http.h` (kept in spirit by the add-on, section 8), `Tls.h`, `Json.h`, `Xml.h`, `OAuth.h`, `Auth.h`, `Sasl.h`, `Provider.h`, `SecretStore.h`, `Scheduler.h`, `SyncState.h`, `PimState.h`, `PimPass.h`, `PimQueries.h`, `PimSyncBase.h`, `VCard.h`, `ContactAttributes.h`, `FolderRoles.h`, `MailIdentity.h`, `LogBus.h`, `LogClient.h`, `AddOnManager.h` | not used | Not copied. |

Size of what is copied: `ICalendar.cpp` 1572 + `EventAttributes.cpp` 638 + the trimmed `PimFiles.cpp` (estimate 800 to 1000 of 2548) + indices (estimate 150) + util 60 + log 120 + paths 80. About 3500 lines, almost all existing and tested code.

### 2.2 Layout

```
src/libcal/
  Makefile                       builds build/<config>/lib/libcal.a (position independent: -fPIC, it goes into the add-on's neighbours and the server)
  headers/HaikuCalendar/         public headers, included as <HaikuCalendar/ICalendar.h>
    BuildConfig.h                (generated, in build/<config>/gen, not here)
    ICalendar.h  EventAttributes.h  PimFiles.h  PimTypes.h  Util.h  Paths.h  Log.h
    Subscriptions.h              CalSubscriptions: the settings file (section 5.3)
    SyncProtocol.h               message constants of the server (section 6.3)
    SourceAbi.h                  the add-on ABI (section 7), header only
  ICalendar.cpp  EventAttributes.cpp  PimFiles.cpp  PimTypes.cpp  Util.cpp  Paths.cpp  Log.cpp  Subscriptions.cpp
  Recurrence.{h,cpp}             phase 10 only
src/sync/                        calendar_sync (section 6)
src/addons/sources/ical/         the iCalendar subscription add-on (section 8)
```

`config.mk` includes `-I$(TOP)/src/libcal/headers -I$(GEN_DIR)` and `LINK_LIB := $(LIB_DIR)/libcal.a`; the top `Makefile` builds `libcal` before the apps (replacing `kit-check`). The apps include `<HaikuCalendar/...>` where they included `<EnhancedMail/...>`. `tests/Makefile` links `libcal.a` instead of `LINK_KIT` (the netservices archives are linked only by the add-on and its tests).

### 2.3 Rename map

A mechanical `sed` over `src/` and `tests/` plus the copied files, listed so the review can check it:

`EmICalendar`, `EmICalComponent`, `EmICalProperty`, `EmICalDateTime` to `CalICalendar`, `CalICalComponent`, `CalICalProperty`, `CalICalDateTime`; `EmEventAttributes`, `EmEventZones` to `CalEventAttributes`, `CalEventZones`; `EmPimStore`, `EmPimSyncAttributes`, `EmPimEventVersion`, `EmPimWritten`, `EmPimFileWrite` to `CalPimStore`, `CalPimSyncAttributes`, `CalPimEventVersion`, `CalPimWritten`, `CalPimFileWrite`; `EmNewUuid`, `EmIsValidUtf8`, `EmCreatePimIndices`, `EmLogger`, `kEmLogWarning`, `kEmLogError` to `CalNewUuid`, `CalIsValidUtf8`, `CalCreatePimIndices`, `CalLog`, `kCalLogWarning`, `kCalLogError`; `EM_ATTR_PIM_*` to `CAL_ATTR_PIM_*`; `EM_PIM_EVENT_TYPE` to `CAL_EVENT_TYPE`; `kEmPimMaxFileBytes`, `kEmPimIndexedStringLimit` to `kCalMaxFileBytes`, `kCalIndexedStringLimit`; `EM_DEV_BUILD`, `EM_RELEASE_BUILD`, `EM_DEV_ONLY_TRANSLATION_UNIT`, marker text `EM_DEV_BUILD_MARKER` to `CAL_DEV_BUILD`, `CAL_RELEASE_BUILD`, `CAL_DEV_ONLY_TRANSLATION_UNIT`, `CAL_DEV_BUILD_MARKER` (the `MARKERS` line of `tools/check-release-clean.sh` and the strings in `tools/build-package.sh`'s scan, which reads that line, change with it). Collisions were checked against the app's own names: `CalICalDateTime` vs `CalDateTime`, `CalEventZones` vs `CalZone`, `CalEventAttributes` vs `CalEvent` are distinct; there is no existing `CalPimStore`, `CalLog` or `CalPaths`. The rename is not cosmetic: the mail add-on of section 10 will link the real kit into `calendar_sync`'s neighbourhood, and two definitions of `EmICalendar` in one process would clash.

### 2.4 License and provenance

Both repositories are MIT, copyright Druware, and the copied files carry `Copyright 2026, Druware.` and the MIT notice already. `THIRD_PARTY.md` says "None" for vendored code and treats `src/testhook` and `tests/harness` as copies of the same author's files; `libcal` is the same kind of copy. `tools/check-provenance.sh` polices only files containing `Derived from Haiku` (none of `ICalendar.cpp`, `PimFiles.cpp`, `EventAttributes.cpp`, `NoteMessage.cpp` contains it, checked), forbidden includes (`crypt.h`, `ProtocolConfigView.h`, `FileConfigView.h`), libmail class names (none in the copied files) and print calls under `src/` (rule 4: the copied `PimFiles.cpp` and `Logger.cpp` must be checked for `fprintf`/`fputs`; the new `Log.cpp` uses `write`). Work for the first phase: add one sentence to `THIRD_PARTY.md` ("`src/libcal` is copied from the same author's Enhanced Mail repository at commit `<hash>`, same license"), record that commit in the header of `src/libcal/Makefile`, and run `make check-provenance`.

## 3. Names, build kinds, paths

### 3.1 Generated `BuildConfig.h`

Generated by a rule in the top `Makefile` (a copy of the mail rule, `FORCE` target, rewritten only if the content changes) into `build/<config>/gen/HaikuCalendar/BuildConfig.h`. Dev builds define `CAL_DEV_BUILD`, release builds `CAL_RELEASE_BUILD`. Constants (release value, dev value in parentheses): `kCalCalendarSignature` = `application/x-vnd.Druware-Calendar` (`-dev` suffix), `kCalEventSignature` = `...-CalendarEvent`, `kCalSyncSignature` = `...-CalendarSync`, `kCalSettingsDirName` = `HaikuCalendar` (`HaikuCalendar-dev`), `kCalLogFileName` = `HaikuCalendarSync.log` (`-dev.log`), `kCalVersionString` (from `HC_VERSION`), and in dev builds `kCalDevAddOnRoot` (`$(BUILD_DIR)/addons`) and the `CAL_DEV_ONLY_TRANSLATION_UNIT` macro. The `RDEF` rules of `src/calendar/Makefile` and `src/event/Makefile` read the signature from this file with the same `sed`, with the variable name changed. There is no `kCalCalendarRootDirName`: the root is `~/Calendar` in both build kinds (dev tests pass `--calendar-root`, as they do today).

### 3.2 Signatures: keep or rename (recommendation: rename, Q1)

Keeping `application/x-vnd.Druware-EnhancedMailCalendar` and `-Event` costs nothing in migration: the user-database app hints, the preferred application of `text/calendar` the user may have chosen (`CalPreferredApp`, remembered by signature in `calendar.settings`), the catalog signature and `B_SINGLE_LAUNCH` behave as now. Against it: the product is no longer an Enhanced Mail part, the name will confuse once the mail add-on exists (which is a Mail feature of the Calendar, not the reverse), and the old `enhanced_mail` test4 package still ships a program with the same signature (`packaging/TESTING.txt`, `tests/packaging/VM-CHECKLIST.md` U-HC2 already records this as a problem). Recommended: rename now, while only test packages exist: `application/x-vnd.Druware-Calendar`, `application/x-vnd.Druware-CalendarEvent`, `application/x-vnd.Druware-CalendarSync` (dev: `-dev`). Costs, all one-time and small: (1) a user who made the Calendar the preferred application of `text/calendar` loses that binding and clicks the menu item again; the post-install script cannot fix it without touching a type the project does not own (it never has); (2) `CATALOG_SIGNATURE` in the two Makefiles, `tests/` references (`AppOpenTest`, `PreferredAppTest`, `package-check.sh`, `scripts-check.sh`, `VM-CHECKLIST.md`), the `CALENDAR_SIG`/`EVENT_SIG` of `pre-uninstall.sh`; (3) settings: the file moves to the new directory (section 3.3). The settings file's own contents do not mention the signature except `PreviousCalendarApp` (a signature of another program, unchanged).

### 3.3 Paths

| What | Path | Notes |
|---|---|---|
| Events | `~/Calendar/<account>/<calendar>/<file>.ics` | `kCalLocalRootName`, unchanged. `Local/Calendar` is the user's calendar; `Subscriptions/<name>` the mirrors. |
| App settings | `~/config/settings/HaikuCalendar/calendar.settings` (dev `HaikuCalendar-dev`) | Today in `~/config/settings/EnhancedMail`. On first start, if the new file is missing and the old `EnhancedMail/calendar.settings` exists, `CalendarApp::_Setup` copies it once (about 8 lines, `CalSettings::Load` then `Save` on the new directory; the old file is left). Q1 covers whether to do it at all. |
| Subscriptions | `~/config/settings/HaikuCalendar/subscriptions.settings` | Mode 0600 (it holds feed URLs that can be secrets); the directory is 0700 as `CalSettings::Save` already creates it. |
| Server log | `<B_USER_LOG_DIRECTORY>/HaikuCalendarSync.log` | one backup `.1`, section 6.6. |
| Add-ons | `<addons dir>/HaikuCalendar/sources/<id>` | section 7.5. |
| Old daemon tree | `~/calendar` | not read, not touched. |

## 4. Removing daemon mode

What changes in the apps (each item is a file the implementer owns in phase 2). Nothing here deletes user data.

- `model/CalMode.{h,cpp}` becomes `model/CalRoot.{h,cpp}`: keep `kCalLocalRootName`, `kCalLocalAccountName`, `kCalLocalCalendarName`, `CalEnsureLocalCalendar`; drop `CalAccountSyncsCalendars`, `CalDaemonSyncsCalendars`, `EmAccount` and `EmAccountStore`; `CalChooseRoot(settingsDirectory, &root, &accountCalendars)` becomes `CalLocalRoot(BPath* root)` (find `B_USER_DIRECTORY`, append `Calendar`, ensure the local calendar, `CalCreatePimIndices`, log a warning as now). `CalEnsureLocalCalendar` must create `Local/Calendar` unless the root lists a writable calendar: today it returns early when `CalSourceModel` lists any calendar, which with a `Subscriptions/<name>` present and no `Local` would leave the user with nowhere to create events (the check becomes `!source.readOnly`, section 5.5).
- `model/CalSyncNudge.{h,cpp}` is deleted with `CalNudgeSink`, `CalDaemonNudgeSink` and `tests/unit/calendar_search/CalSyncNudgeTest.cpp`. A local write needs no nudge. The constructor parameters and members that carried it go: `EventWindow` (`CalSyncNudge* nudge` in `CalEventIo`, `EventWindow.h:153, 198`; the "A failed send" comment at `EventWindow.cpp:970`), `CalGridMoveWriter` (`TimeGridView.{h,cpp}`), `MoveHandler` and `fSyncSink`/`fNudge` in `CalendarApp.cpp`, the same in `EventApp.cpp`, `MainWindowContext::sync` (`MainWindow.h:133`), the `kMsgSync` item and `fSyncItem` (`MainWindow.cpp:665`), `MainWindow::SyncNow` and the "The mail daemon is not running" hint (`MainWindow.cpp:588-600`).
- A new `model/CalSyncClient.{h,cpp}` (section 6.3) replaces `SyncNow` for subscriptions: "Refresh subscriptions" in the Calendar menu (shortcut R, keeps the old shortcut) sends `kCalSyncMsgRefresh` with no id; the sidebar context menu item "Sync now" (`SidebarView.cpp:387`, `kMsgMenuSync`, `SidebarView::SyncNow`) is shown only for a source with a `subscriptionId` and reads "Refresh now"; it sends `kCalSyncMsgRefresh` with `id`.
- Options: remove `--daemon <signature>` (`CalendarApp.cpp:324`, `EventApp.cpp:164`, `CalendarApp.h:94-121`, `EventApp.h:60-68`); add the dev option `--sync <signature>` for the tests' fake server.
- `fAccountCalendars` and its uses: the delete confirmation at `CalendarApp.cpp:861-868` and `EventWindow.cpp:1834-1841` always says "The event is moved to the Trash." The `PIM:href` branches go.
- Texts to reword (all `B_TRANSLATE` keys, so `locales/en.catkeys` is regenerated by `make catkeys`): `CalendarApp.cpp:176, 919` and `EventWindow.cpp:1232` "changed on the server" to "changed outside this window" (the stale-version bar still exists for edits by another program, the check is `CalPimEventVersion`); `EventWindow.cpp:1630` ("use Outlook on the web to change it") to "Repeating events cannot be changed yet." for a series member, and a new text for a mirrored event: "This event is part of the subscription "%name%", which is read-only." ; `EventWindow.cpp:1639` (a note about formatting "added on the server" in the description) removed or neutral; `MainWindow.cpp:72` (the 180 day sync window, and its status-line note "Events this far ahead are not synced yet") removed; `Calendar.rdef.in:51` and `Event.rdef.in:48` `long_info` ("of the Enhanced Mail Daemon"); the `README.md` files of `src/calendar` and `src/event`, the header comments that cite the daemon, and the doc comments in `CalEventWriter.h`, `CalImport.h`, `CalSources.h`, `CalQuery.h` are updated where they would now be false (comments only, no behaviour). `docs/design/calendar-app.md` and `event-app.md` get a one-paragraph "Superseded in part by standalone-calendar.md" note at the top; they are not rewritten.
- What stays for future add-ons: all `CalPimSyncAttributes` fields and their reads in `CalEventReader`, `CalEventWriter::Load` (`sync`), the dirty marker semantics of `SaveEventEdit`, `PIM:collection_href` and `PIM:last_sync` on directories (section 5.3 reuses `PIM:last_sync`), the series-master rule `PIM:readonly && !CAL:recurrence_id`, `CalSource::IsLocal`. They cost nothing and keep the file format open for the mail add-on.
- The existing `~/calendar` tree (daemon accounts' calendars): nothing happens. The app never lists it because the root is `~/Calendar`; the event query is volume-wide but `CalHitFilter::Accept` drops hits outside the root. The package notes (`TESTING.txt`) say so in one sentence and that events can be copied into `~/Calendar/Local/Calendar` by hand if the user wants them.
- Tests that change: `tests/unit/calendar_editor/ModeTest.cpp` (rewritten for `CalLocalRoot` and `CalEnsureLocalCalendar` with a read-only calendar present), `CalSyncNudgeTest.cpp` (deleted), every test that includes `EnhancedMail/Protocol.h` only for `kEmMsgCheckNow` (`calendar_editor/Support.cpp`, `calendar_shell/MainWindowTest.cpp`, `calendar_open/Support.cpp`, `calendar_month/DragWriteTest.cpp`) loses the recorder sink, and `calendar_month/NudgeSources.cpp` goes.

## 5. Subscriptions: storage, mirror, read-only

### 5.1 Layout on disk

```
~/Calendar/
  Local/Calendar/…                      the user's calendar (writable)
  Subscriptions/                        account directory; one calendar directory per subscription
    <name>/                             attributes below
      2026-11-10 Team meeting.ics       one VEVENT (plus its VTIMEZONEs) per file, type text/calendar, CAL:* attributes
```

The account directory name `Subscriptions` makes the sidebar group them under that heading with no change to `CalSourceModel` (accounts are the directories two levels up). A calendar's source key is `Subscriptions/<name>`; colour overrides and the ticked state in `CalSettings` use it unchanged.

Directory attributes (on `Subscriptions/<name>`), written by the server:

| Attribute | Type | Meaning |
|---|---|---|
| `CAL:subscription` | string | the subscription id (UUID) from `subscriptions.settings`; identifies the directory when the name changes |
| `CAL:readonly` | int32 = 1 | the calendar cannot be written by the apps (section 5.5) |
| `PIM:last_sync` | int64 | epoch seconds of the last successful refresh (including a 304); already read by `CalSourceModel` and shown by `MainWindow` ("Synced N minutes ago") |
| `CAL:sub_attempt` | int64 | epoch seconds of the last attempt (success or failure); schedules the next one |
| `CAL:sub_error` | string, at most 200 bytes | last failure, removed on success; shown in the dialog and the status line |
| `CAL:sub_busy` | int32 = 1 | present while a refresh runs (the dialog and sidebar show "Refreshing") |
| `CAL:sub_etag`, `CAL:sub_modified` | string | the validators of the last 200 answer, returned to the add-on as `etag` and `last_modified` |
| `CAL:sub_failures` | int32 | consecutive failures, for the back-off (section 6.4) |

Directory attributes are chosen over a state file so the existing node monitor in `CalSourceModel` (it watches every calendar directory with `B_WATCH_ATTR` for `PIM:last_sync`, `CalSources.h`) already tells the UI when anything changes, and a deleted directory takes its state with it.

### 5.2 Refresh algorithm (the server, per subscription)

Run on the server's worker thread, one subscription at a time. All steps before 4 touch nothing on disk but the state attributes.

1. Set `CAL:sub_busy`; read `CAL:sub_etag`, `CAL:sub_modified`.
2. `fetch` on the add-on instance (section 7) with those validators. `NOT_MODIFIED`: set `PIM:last_sync`, `CAL:sub_attempt`, clear busy and error and failures; done. Failure: set `CAL:sub_error`, `CAL:sub_attempt`, increment `CAL:sub_failures`, clear busy; the mirror is untouched; done.
3. Parse the blob with `CalICalendar::Parse(…, CalICalLimits{16 MiB, 400000 lines})`; a parse failure is a failure as in 2 (error text "The feed is not valid iCalendar: <parser message, line N>"). Split it into items keyed by (UID, RECURRENCE-ID): each `VEVENT` becomes the content of one file, a `VCALENDAR` holding the feed's `VERSION` and `PRODID`, the `VTIMEZONE` components its TZID parameters name (the extraction `CalImport.cpp` already has, `CalImport.cpp:117-240`, moves to `libcal` so the server reuses it) and the `VEVENT`. `VTODO`, `VJOURNAL`, `VFREEBUSY` are ignored. A `VEVENT` without UID is skipped and counted; two with the same key keep the last. Derive the attributes with `CalEventAttributes::Derive(calendar, name, …, floatingZone = NULL)` with the resolver of 5.7; an item Derive refuses is skipped and counted (reason kept for the log, first three). If the feed is a valid `VCALENDAR` with no usable event and the mirror has files, nothing is applied and the error is "The feed contains no events" (a shortcut against an empty answer wiping the mirror; the user can remove and re-add the subscription; Q7).
4. List the directory. For every file with `CAL:readonly` = 1 read `CAL:uid` and `CAL:recurrence_id` (attributes only; N small reads) into a map key -> `entry_ref`. Files without `CAL:readonly` are not the server's: they are left alone (a user's `.ics` dropped into the folder stays, shown, editable, and never deleted).
5. Plan: for each new item, a create; for each key present in both, compare the new file content (`CalICalendar::Write` output) byte for byte with the file's current content and the new `CAL:calendar` and `CAL:*` attribute set with the node's; equal means unchanged, else a replace; for each file whose key is not in the feed, a delete; duplicate files for one key (left by a crash) are all deletes except the first.
6. Apply: creates and replaces first, deletes last, one `CalPimStore::WriteEvent` each (`replace` true for a replace, name kept; new names `EventFileName(start, summary)` made unique with `UniqueName` and a reserved set of the names of this run). Each `WriteEvent` is the kit's atomic write (temporary dot file with its attributes, `fsync`, rename), so a live query sees one file's node replaced under the same name, which the store coalesces by `CalKey` (`CalEventStore` already treats removed-old plus created-new as an update, `calendar-app.md` 3.3). Deletes use `BEntry::Remove`, not the Trash: a mirror file is not user data and Trash entries would pile up. A write error aborts the apply (disk full, permission): the error is recorded (`B_DEVICE_FULL` and the text), the state keeps the old validators so the next run retries everything, and nothing is rolled back; a partial mirror is converged by the next refresh because the algorithm is idempotent. Files written carry `CAL:readonly` = 1 and, for a feed event, no `PIM:*` attribute.
7. Set `CAL:sub_etag`, `CAL:sub_modified` (from the result), `PIM:last_sync`, `CAL:sub_attempt`; remove `CAL:sub_error`, set `CAL:sub_failures` to 0 (or a warning text "N events skipped: <first reason>" in `CAL:sub_error` with failures 0 when items were skipped), clear busy; log one INFO line with the counts (created, replaced, deleted, skipped).

The mirror is "atomic enough" in the sense that every file is individually atomic, the answer is fully parsed before anything is written, a failed or empty fetch changes nothing, and any interruption is repaired by the next run. It is not a transaction: a viewer can briefly see some events at their new version and others at the old.

`CalPimStore::WriteFile` keeps every attribute of a replaced node except the dropped ones; since the mirror never gets user attributes this is harmless.

### 5.3 The settings file and who writes what

`~/config/settings/HaikuCalendar/subscriptions.settings`, a flattened `BMessage` with the same handling as `CalSettings` (atomic write: dot-named temporary, mode 0600, `fsync`, rename; unreadable or oversized means "no subscriptions" and the error is returned; unknown fields are kept and written back). Class `CalSubscriptions` in `libcal` (UI-free, shared by the Calendar and the server):

```
int32   "version"        = 1
message "subscription"   (repeated, in list order)
    string  "id"         UUID (CalNewUuid), never changes
    string  "name"       what the user typed; the directory is CalPimStore::SanitiseName(name, "Subscription")
    string  "type"       the add-on id; "ical" for the first one
    message "settings"   private to the add-on; for "ical": string "url"
    int32   "interval"   refresh interval in seconds; default 3600
```

`CalSubscriptions` API (sketch): `Load(dir)`, `Save(dir)`, `Count()`, `At(i)`, `FindById`, `Add(CalSubscription*)` (assigns the id, refuses an empty name, a name whose sanitised form equals another's case-insensitively, and an `interval` below 900 or above 30 days), `Update`, `Remove`, `static BString DirectoryName(name)`. Colour is not here: the dialog stores the colour with `CalSettings::SetColourIndex("Subscriptions/<DirectoryName>", index)` (the sidebar already has the colour menu), and a rename re-keys the `CalSettings` entries (a small `CalSettings::RenameKey(old, new)`).

Writers: the Calendar writes `subscriptions.settings` (it is the desired state); the server only reads it and never writes it. The server reconciles on start and on `kCalSyncMsgReload`: a subscription without a directory gets one (`Subscriptions/<DirectoryName>`, mode 0755, with `CAL:subscription` and `CAL:readonly`) and an immediate refresh; a directory whose `CAL:subscription` id has a different name is renamed (`BEntry::Rename`; the next refresh rewrites `CAL:calendar` on the files because the attribute set differs); a directory with a `CAL:subscription` id that is no longer in the file is deleted with its contents, but only files carrying `CAL:readonly` are removed and the directory only if it is then empty (a user's foreign file keeps it alive; the directory loses `CAL:subscription` so it becomes an ordinary read-only-less folder; Q7 asks nothing about this, it is the safe default). Two writers never touch one file; the apps never write inside a subscription directory.

### 5.4 Why raw bytes and not a hash

The kit's `PIM:hash` is a SHA-256 from the OAuth code, not copied. Reading the current file (a few hundred bytes to a few kilobytes) and comparing it with the new content costs the same I/O as the attribute reads of step 4 and needs no digest; for a feed of 3000 events a refresh reads 3000 small files, a second or two. The 304 path avoids it entirely for sources with validators.

### 5.5 Read-only in the apps

`PIM:readonly` cannot be used: it also means "series member or master" and `CalEvent::IsSeriesMaster()` is `readonly && !hasRecurrenceId`, so every non-recurring subscription event would be hidden by `CalEventStore::_Shown` and `CalSearch`. New, separate markers:

- File attribute `CAL:readonly` (int32 1), written by the server, not part of `CalEventAttributes::Names()` so `WriteFile` does not treat it as a stale mapped name (it is written again on every replace anyway). `CalEventReader::Read` reads it into a new `CalEvent::sourceReadOnly`; `CalEvent::IsViewOnly()` becomes `readonly || sourceReadOnly || IsSeriesMaster()`. `IsSeriesMaster()` is unchanged. Every existing guard keys off `IsViewOnly()` (`TimeGridView.cpp:397, 785, 1167`, `MonthView.cpp:300, 534, 596`), so selection of a read-only event, no drag, no delete key, no resize and the event window's `fViewOnly` need no new code except the window: `CalEventWriter::Load` fills `CalLoadedEvent` with a new `bool sourceReadOnly`, and `EventWindow.cpp:1555` becomes `fViewOnly = fSync.readonly || loaded.sourceReadOnly`, with the note text of section 4.
- The writer refuses at the lowest level: `CalEventWriter::Update`, `Save`, `Delete` and the move in `Save` return `B_NOT_ALLOWED` for a file with `CAL:readonly` (as they do for `sync.readonly`), so a stale window or `Event` opening a mirror file cannot write it.
- Directory attribute `CAL:readonly` is read by `CalSourceModel::Rescan` into `CalSource::readOnly`, and `CAL:subscription` into `CalSource::subscriptionId`. Uses: the new-event calendar menu and the default calendar skip them (`EventWindow.cpp:1349-1379, 2166-2179`: `source.enabled` becomes `source.enabled && !source.readOnly`), `CalImport` "Add to calendar" lists writable calendars only, `CalEnsureLocalCalendar` counts writable ones, the sidebar draws a small lock after the name (`CalendarListItem`) and shows "Refresh now" and the dialog entries in its context menu (section 9). `SettingsTestHook` is generic and needs nothing.
- Search results include mirrored events (they are events) and open the view-only window.
- A series: before phase 10, a feed event with `RRULE` is a file with `CAL:rrule`, not `PIM:readonly`, so the reader draws it once at its first instance with the repeat glyph and the window says "This calendar entry repeats; the repeats are not shown in this version" (existing behaviour, `calendar-app.md` 3.4). Its `RECURRENCE-ID` overrides are separate files (each with `CAL:recurrence_id`), drawn at their own instance; the master is also drawn once, possibly on a day an override moved away. This is visibly incomplete, not wrong, until phase 10.

### 5.6 Recurrence (phase 10)

`libcal/Recurrence.{h,cpp}`: `CalRecurrence::Expand(master VEVENT, overrides, window, zone resolver, limits, &occurrences)` for the RFC 5545 subset real feeds use: `FREQ` DAILY, WEEKLY, MONTHLY, YEARLY; `INTERVAL`, `COUNT`, `UNTIL`, `BYDAY` (with an ordinal for MONTHLY and YEARLY), `BYMONTHDAY`, `BYMONTH`, `WKST` (default MO), `EXDATE`, `RDATE`; wall-clock repetition in the event's own zone (a 09:00 Europe/Berlin series stays at 09:00 across the DST change, so it needs the resolver of 5.7 per occurrence); `RECURRENCE-ID` overrides replace or cancel their instance. Not supported (the master is then written the old way, drawn once, and counted as a warning): `BYSETPOS`, `BYWEEKNO`, `BYYEARDAY`, `BYHOUR`/`BYMINUTE`/`BYSECOND`, `FREQ` below DAILY, `RSCALE`. The window is 30 days back to 400 days ahead of the refresh (rolled by every refresh; older occurrence files are deleted by the normal "not in the feed" step since they are no longer produced), at most 2000 occurrences per series and 20000 per subscription (beyond that the series is written as a single master and counted).

Output, in the convention the reader already implements for the daemon's Graph series (`calendar-app.md` 3.4, D5): the master file gets `PIM:readonly` = 1 and keeps `CAL:rrule`, so `IsSeriesMaster()` hides it; each occurrence is a file with `RECURRENCE-ID`, `CAL:recurrence_id` = the instance start, `PIM:readonly` = 1 and `CAL:readonly` = 1, its `DTSTART`/`DTEND` of that instance, the master's UID (so `CalKey` is (uid, recurrence id) and `CalSearch` groups them). The reader needs no change. Cost: a daily event is about 430 files. If this phase is dropped, the limitation above stays; the plan is ordered so everything else ships first.

### 5.7 Time zones in feeds

`CalEventAttributes::Derive` gains an optional `const CalZoneResolver*` (`virtual status_t ToUtc(const char* tzid, const CalICalDateTime& local, int64* utc)`), consulted only when `CalEventZones::IsKnown(tzid)` is false; without one the behaviour is today's. The server supplies `CalIcuZoneResolver`: `setenv("TZ", ":<tzid>")`, `tzset()`, then the same offset search `CalSystemZone::ToUtc` does with `localtime_r` (try the offsets in effect a day before and a day after, the first occurrence of a repeated time, the offset before the change for a skipped one; no `mktime`), and restores `TZ` afterwards. libroot gives GMT silently for an unknown name, so the resolver first checks `BTimeZone(tzid).ID()` is not `Etc/Unknown` (both facts from `docs/spikes/calendar-time.md`, re-verified in phase 0). `TZ` is process-global and libroot's `tzset` is not thread-safe, so the resolver is used on the server's single worker thread only and the server never calls the system-zone `localtime_r` elsewhere while it runs. Windows zone names ("Eastern Standard Time", used by Outlook feeds) are not IANA: the resolver maps the dozen most common to IANA names through a static table (Q6 asks whether to include it) and anything else is an unresolved zone: the event is skipped and counted, never guessed. The `X-WR-TIMEZONE` calendar property is not honoured in this version.

## 6. The server `calendar_sync`

### 6.1 Identity and files

Program `calendar_sync`, installed `~/config/apps/HaikuCalendar/calendar_sync`, signature `kCalSyncSignature` (`application/x-vnd.Druware-CalendarSync`, dev `-dev`), rdef flags `B_SINGLE_LAUNCH | B_BACKGROUND_APP` (no Deskbar entry, no window), no supported types. `src/sync/`: `main.cpp`, `SyncApp.{h,cpp}` (the `BApplication`, message handling), `Scheduler.{h,cpp}` (pure: due times from state and an injected clock), `Mirror.{h,cpp}` (steps 3 to 7 of 5.2, pure over an injected "source blob" so it is testable without add-ons or a network), `Reconciler.{h,cpp}` (5.3), `AddOnLoader.{h,cpp}` (7.5), `Worker.{h,cpp}` (the one fetch thread), `Makefile`. Dev options (compiled only with `CAL_DEV_BUILD`): `--root <dir>`, `--settings-dir <dir>`, `--addon-path <dir>[:<dir>]`, `--now <epoch>` (fixed clock), `--no-timer`.

### 6.2 How it is started

1. **Launch daemon.** Package file `data/launch/haiku-calendar-sync` (installed to `~/config/data/launch/haiku-calendar-sync`, step 2 of `launch_daemon`'s user list, mail `packaging.md` F2/F5), modelled on `EnhancedEmailDaemon/packaging/launch/enhanced-mail`:

   ```
   service x-vnd.Druware-CalendarSync {
   	launch /boot/home/config/apps/HaikuCalendar/calendar_sync
   	on initial_volumes_mounted
   	if file_exists /boot/home/config/apps/HaikuCalendar/calendar_sync
   	no_safemode
   }
   ```

   The job name is the lower-cased signature as in mail's file. The mail file has no `on` line because it amends Haiku's own job, which has one; a new job needs an event, and `initial_volumes_mounted` is the one Haiku's stock `user_launch/user` uses for the mail daemon (read on the box by the mail repo). Whether a new job in `data/launch` without a `target` runs in the desktop target, and whether `on initial_volumes_mounted` fires for a user job, is UNVERIFIED (U3): phase 0 checks it on a box and phase 9's manual checklist repeats it after a real install and login. The path is the absolute installed path, no `~`, as the mail repo found necessary.
2. **On demand.** A package installed in the running session starts nothing until the next login (job files are read once per session). So `CalSyncClient` (in the apps) sends the message to `BMessenger(kCalSyncSignature)`; if the server is not running it launches it with `BRoster::Launch(const entry_ref*)` using the `calendar_sync` sitting next to the running Calendar (`be_roster->GetRunningAppInfo(be_app->Team(), &info)`, `info.ref`'s directory; this also finds the dev build's server in `build/dev/bin`), waits up to 3 s for the messenger, then sends. The Calendar does this when the user adds, edits, removes or refreshes a subscription and at its own start if `subscriptions.settings` lists any (so the first start after an install brings the server up). It never starts the server when there are no subscriptions.
3. **Single instance.** `B_SINGLE_LAUNCH` plus the signature: a second launch from either route is refused by the registrar and the first keeps running.
4. **Stopping.** `B_QUIT_REQUESTED` (the `quit` command, used by `pre-uninstall.sh`, which gains `application/x-vnd.Druware-CalendarSync`). The server cancels the running fetch (`ops->cancel`), waits up to 10 s for the worker, then quits. It is not restarted by `launch_daemon` until the next login unless the Calendar starts it again.

### 6.3 Messages (`HaikuCalendar/SyncProtocol.h`)

| `what` | Fields | Reply | Meaning |
|---|---|---|---|
| `kCalSyncMsgRefresh` = `'CsRf'` | optional string `id` (a subscription id; absent means all); optional bool `force` (ignore validators: clear `CAL:sub_etag` and `CAL:sub_modified` first) | `B_REPLY` with int32 `error`: `B_OK` queued, `B_NAME_NOT_FOUND` unknown id, `B_BUSY` already queued or running (still fine) | refresh now |
| `kCalSyncMsgReload` = `'CsRl'` | none | `B_REPLY` with int32 `error` | `subscriptions.settings` changed: re-read it, reconcile directories (5.3), refresh the new and changed ones, recompute the schedule |
| `B_QUIT_REQUESTED` | | | stop |

Status is not a message: the server writes the directory attributes of 5.1 and the apps' existing node monitor on calendar directories (`CalSourceModel`, `B_WATCH_ATTR`) sees them. The dialog and the status line read `CalSource` fields (`lastSync`, new `subError`, new `busy`). This keeps the protocol to the two commands above, works while the server is down (the last state stays visible), and needs no registration of watchers. The apps send with no reply wait (`SendMessage(&msg, &reply, 1000000, 1000000)` from the dialog to learn `B_NAME_NOT_FOUND`; asynchronous elsewhere). A send to a server that is not running is `B_BAD_VALUE` or `B_BAD_PORT_ID` from the messenger and is shown as "The calendar sync program is not running" in the hint line after one launch attempt failed.

`CalSyncClient` (`model/CalSyncClient.{h,cpp}`) wraps this: `EnsureRunning()`, `Refresh(const char* idOrNull, bool force)`, `Reload()`, with the signature injectable (the dev `--sync` option) so tests use a fake server `BLooper` registered under a test signature.

### 6.4 Scheduling

`Scheduler` is pure: `NextDue(const SubscriptionState&, now)` and `Due(list, now)`. A subscription is due when `now >= attempt + delay` where `attempt` is `CAL:sub_attempt` (0 = never) and `delay` is `interval` after a success or after a "not modified", and after a failure `min(interval, 600 s << min(failures - 1, 6))` (10 minutes, then doubling, never longer than the interval), or the add-on's `retry_after` (HTTP `Retry-After`, capped at 24 h) if given. At start every due subscription is queued (so a stopped server catches up at once; one jittered by up to 30 s per subscription so that several do not fetch in the same second). The server holds one `BMessageRunner` one-shot for the earliest due time, re-armed after every refresh and every reload; between wake-ups it does nothing (no polling). The wall clock is the injected `CalClock` of the apps' model (`CalSystemClock`; copied to `libcal`? it is in `src/calendar/model/CalClock.h` and has no dependencies, so the server compiles that one file directly, as the Event app compiles the Calendar's model files through `shared.mk`). One worker thread (`Worker`) runs refreshes serially from a queue; a manual refresh of one id goes to the front. The window thread never fetches.

### 6.5 Add-on loading

Section 7.5.

### 6.6 Logging

`CalLog` file sink for the server only: `<B_USER_LOG_DIRECTORY>/HaikuCalendarSync.log` (dev `-dev.log`), created 0600, one line per entry `YYYY-MM-DD HH:MM:SS LEVEL component message (status name)`, flushed per line; at start and when it passes 1 MiB the file is renamed to `.log.1` (replacing the old backup) and a new one started (about 25 lines). Components: `sync.app`, `sync.sched`, `sync.mirror`, `sync.addon`, and the add-on's own through `host->log` as `addon.<id>`. Levels: INFO for start, stop, loaded add-ons, one line per refresh with the counts, WARNING for skipped events and a failed fetch, ERROR for an unusable settings file or a failed write; DEBUG (dev builds only) for the plan; release builds log INFO and above with no switch (Q10). Never logged: a subscription URL, a path, an event title, a header value (a feed URL can be a bearer secret, section 8.4); a subscription is named in the log by its id and by the host name of its URL, which the add-on reports through `host->log`. The apps use `CalLog` with no file sink (stderr in dev, nothing in release, as the kit did).

### 6.7 What the server is not

It does not watch the file system, does not write user events, does not open windows, does not talk to the network itself (the add-ons do), and does not keep state outside the directory attributes and the log.

## 7. The source add-on API

### 7.1 Shape

`HaikuCalendar/SourceAbi.h`, header only, the pattern of `AddOnAbi.h` reduced: every struct starts with `uint32 size`, a consumer reads a member only if its `size` covers it (`CAL_HAS(ptr, member)`, the same macro as `EM_HAS`), fields are only appended in minor versions, a major mismatch refuses the add-on.

```cpp
#define CAL_SOURCE_ABI_MAJOR   1
#define CAL_SOURCE_ABI_MINOR   0
#define CAL_SOURCE_ABI_VERSION ((CAL_SOURCE_ABI_MAJOR << 16) | CAL_SOURCE_ABI_MINOR)

struct CalSourceInfo {
	uint32       size;
	uint32       abi_major, abi_minor;      // the version the add-on was built against
	uint32       abi_min_host_minor;        // lowest host minor it works with
	uint32       capabilities;              // CalSourceCapability bits, 0 in 1.0 (reserved: e.g. a push or auth capability for the mail add-on)
	const char*  id;                        // [a-z0-9][a-z0-9._-]{0,63}, equals the file name, e.g. "ical"
	const char*  display_name;              // shown in the dialog's Type menu when more than one exists
	const char*  version;
	const char*  copyright;                 // optional
	const char*  schemes;                   // comma-separated URL schemes it handles: "http,https,webcal,webcals,file"; "" for a source without URLs (the mail add-on)
	const char*  file_types;                // comma-separated MIME types and extensions: "text/calendar,.ics"; may be ""
	int32        min_interval;              // seconds; the server never schedules it faster (ical: 900)
};

struct CalSourceHost {                      // one per instance, valid until destroy returns
	uint32       size;
	uint32       abi_version;               // the host's CAL_SOURCE_ABI_VERSION
	const char*  subscription_id;
	const char*  addon_id;
	void*        cookie;                    // host-private
	void       (*log)(const CalSourceHost*, int32 level, const char* message);   // any thread; message free of URLs and titles (rule of 6.6)
	void       (*set_error)(const CalSourceHost*, const char* text);              // user-visible reason a create is refused; free of URLs and secrets
	bool       (*cancel_requested)(const CalSourceHost*);                        // any thread, cheap
};

struct CalFetchRequest {
	uint32       size;
	const char*  etag;                      // validators of the last 200 answer, "" when none
	const char*  last_modified;
	uint32       max_bytes;                 // answer limit chosen by the host: 16 MiB
	bigtime_t    deadline;                  // system_time() after which the fetch must give up
};

struct CalFetchResult {
	uint32       size;
	int32        outcome;                   // CAL_FETCH_OK (blob filled), CAL_FETCH_NOT_MODIFIED
	BString*     calendar;                  // OK: one iCalendar text, possibly many VEVENTs and VTIMEZONEs; owned by the host
	char         etag[256];                 // new validators; empty keeps none
	char         last_modified[64];
	int32        retry_after;               // seconds, 0 if none; a hint after a failure
	int32        error_class;               // on failure: CAL_ERR_NETWORK, _TIMEOUT, _TLS, _HTTP, _TOO_LARGE, _FORMAT, _CONFIG, _CANCELLED, _LOCAL
	char         text[200];                 // human text of a failure, free of URLs and secrets; shown to the user
};

struct CalSourceOps {
	uint32       size;
	status_t   (*fetch)(CalSourceInstance*, const CalFetchRequest*, CalFetchResult*);  // synchronous on the worker thread; B_OK with outcome set, else an error status with error_class and text
	void       (*cancel)(CalSourceInstance*);                                          // any thread, non-blocking: makes fetch return B_CANCELED soon
	void       (*destroy)(CalSourceInstance*);
};

#pragma GCC visibility push(default)
extern "C" {
uint32                cal_source_abi_version(void);                                    // required, called first
const CalSourceInfo*  cal_source_info(void);                                           // required, static storage
status_t              cal_source_init(const CalSourceHost* globalHost);                // optional
void                  cal_source_fini(void);                                           // optional
status_t              cal_source_create(const CalSourceHost* host, const BMessage* settings,
                          CalSourceInstance** instance, const CalSourceOps** ops);     // validates the settings: B_BAD_VALUE plus host->set_error(text) (see Validation)
}
#pragma GCC visibility pop
```

Validation. A failing `cal_source_create` returns `B_BAD_VALUE` and, through `CalSourceHost::set_error(host, text)`, a text for the user; `create` must not do network I/O and must return within 1 s. The server calls `create` when it reconciles (5.3) and before each refresh, so a bad URL shows as `CAL:sub_error` within a second of saving the dialog and never reaches a fetch. There is no separate validate entry point: one function fewer, and the add-on cannot validate differently from how it will fetch.

Why a raw blob and not objects. The server needs one parser, one zone resolver, one recurrence expander and one mirror writer for every source; an add-on that returns events as `CalICalComponent` would have to share `libcal`'s C++ types across the image boundary (the kit passes only `BMessage` and PODs). A text blob is also the natural output of CalDAV (`calendar-data` bodies concatenated into one `VCALENDAR`) and of a file. A source that has no iCalendar form (the mail add-on's events come from files the daemon already wrote) is not a fetch source at all (section 10).

### 7.2 Threading and lifetime

`cal_source_init` once after load, `cal_source_create` per subscription refresh run (an instance is created, one `fetch` is called, `destroy`; instances are not kept between runs in 1.0, so an add-on has no state to leak or invalidate when settings change), `cal_source_fini` never (no unloading in 1.0). All calls from the worker thread except `cancel` and the host callbacks, which any thread may call.

### 7.3 Errors

Every call into an add-on is wrapped in `try { } catch (...)` by the server; an exception or a status other than the documented ones makes that refresh a failure ("The add-on 'ical' failed unexpectedly") and is logged ERROR. There is no quarantine or in-process protection against a crash or a hang inside an add-on: a crash ends the server (it is restarted at the next login, or by the Calendar's next message); a fetch that ignores `cancel` and the `deadline` is abandoned by the worker after 10 s past the deadline and the server exits itself to be restarted (`B_QUIT_REQUESTED` is not honoured by a stuck thread, so it calls `_exit(1)`, logged first). Out-of-process add-ons are a possible later step, not designed here.

### 7.4 Versioning

Major mismatch: refused and logged. Newer minor of the add-on than the host (`abi_minor > host minor`) is accepted if `abi_min_host_minor <= host minor`. The host table the add-on sees is sized to the lower minor (the `size` rule).

### 7.5 Finding and loading

`CalPaths::AddOnSearchPaths(std::vector<BPath>*)`: for each of `B_SYSTEM_ADDONS_DIRECTORY`, `B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY`, `B_USER_ADDONS_DIRECTORY`, `B_USER_NONPACKAGED_ADDONS_DIRECTORY` (`find_directory`, in this order, later wins by add-on id) the subdirectory `HaikuCalendar/sources`; a package installs `add-ons/HaikuCalendar/sources/ical` into the user location (`~/config/add-ons/...`), a hand-built one goes to `~/config/non-packaged/add-ons/HaikuCalendar/sources/`. Dev builds use `kCalDevAddOnRoot` plus the `--addon-path` option and `CAL_ADDON_PATH` (colon separated), and no system roots, as the kit's dev builds do. At start the server lists each root (regular files only), `load_add_on(path)`, `get_image_symbol` for `cal_source_abi_version`, `cal_source_info` (`B_SYMBOL_TYPE_TEXT`), checks the major, that `id` is valid and equals the leaf name, and that `size` covers the members it reads; any failure unloads the image and logs one WARNING with the file name. A duplicate id: the later root wins. Loaded images stay loaded for the life of the process (no hot reload, no snapshot copy: packagefs files are immutable while mounted and an update restarts the server with the next login or an explicit `quit`). `kCalSyncMsgReload` rescans for add-on ids not yet loaded, so an add-on installed later is found without a restart; a replaced add-on needs a restart. The type of a subscription chooses its add-on by `type`; an unknown type is a failure "No add-on for this subscription type" (the subscription and its mirror are kept).

Add-ons are built `-fPIC -fvisibility=hidden` with the entry points under the visibility pragma (as `addon.mk` of the mail repo does) as `build/<config>/addons/sources/<id>` (the directory `tools/check-release-clean.sh` already scans), linked `-shared -lbe -lroot` plus what they need, and with `libcal.a` for the shared parts of `CalPaths` if any; `-Wl,--exclude-libs` for private static archives as in section 8.2.

## 8. The `ical` add-on

### 8.1 Settings and URL handling

Settings message: `string "url"` (required, at most 2048 bytes). Normalisation (pure function `IcalNormaliseUrl(const char*, BString* out, BString* error)`, unit tested): trim; `webcal://` and `webcals://` become `https://` (the same host and path; a feed that serves webcal only on plain http must be entered as `http://`, no silent downgrade); `http://` and `https://` kept; `file://` followed by an absolute path (percent-decoded, `file:///boot/home/x.ics`), an absolute path (`/...`) and `~/...` (expanded with `B_USER_DIRECTORY`'s home) are local files; a relative path, any other scheme, an empty host, userinfo (`user:pass@`) and control characters are `B_BAD_VALUE` with a text ("The address must start with https://, http://, webcal:// or a file path"). `info.schemes` = `"http,https,webcal,webcals,file"`, `file_types` = `"text/calendar,.ics"`, `min_interval` 900.

### 8.2 HTTP

Behind one seam, `IcalHttpGet(const IcalHttpRequest&, IcalHttpResponse*)`, the only file of the add-on that includes network headers, so a later move to the public `netservices2` API (`BHttpSession`) is one file (Q4, U1). Implementation: the kit's approach, the legacy `BHttpRequest` through `BUrlProtocolRoster::MakeRequest` with a fresh `BUrlContext` and a `BUrlProtocolListener` whose `CertificateVerificationFailed` returns false (strict TLS, the mail spike S3's result), derived from `EnhancedEmailDaemon/src/kit/http/HttpClient.cpp` (655 lines, with the OAuth, PATCH and `RawHttp` parts left out). Linked as the kit's spike prescribes: `-isystem $(HAIKU_PRIVATE_HEADERS)/netservices -isystem .../shared` for that one translation unit, `-Wl,--exclude-libs=libnetservices.a:libshared.a -lnetservices -lshared` (the `HTTP_PRIVATE_INCLUDES` and `KIT_HTTP_LIBS` of the mail `config.mk`, lines 102 to 113, copied into this `config.mk` and used only for the add-on and its tests). The apps and the server no longer link netservices at all. Behaviour:

- `GET` with `Accept: text/calendar, text/plain;q=0.5, */*;q=0.1` and `User-Agent: HaikuCalendar/<kCalVersionString>`; `If-None-Match: <etag>` and `If-Modified-Since: <last_modified>` when the request has them; `Accept-Encoding: gzip` is handled by the legacy client if it does so itself (UNVERIFIED, U2: otherwise the add-on does not send it).
- Redirects: followed by the add-on, at most 5, status 301, 302, 303, 307, 308 with a `Location` (resolved against the current URL when relative); an `https` to `http` hop is refused ("The address redirects to an unencrypted page"); a permanent redirect does not rewrite the stored URL. The kit's client never follows (`Location header, never followed`), so this is the add-on's loop around the seam.
- Timeouts: connect 15 s, total 120 s, also bounded by `request->deadline` (the server sets it to now + 150 s); `cancel_requested` polled every 100 ms as the kit's `cancelCheck`.
- Size: `max_bytes` (16 MiB); the body is cut and the fetch fails with `CAL_ERR_TOO_LARGE` ("The calendar is larger than 16 MB").
- Status: 200 reads the body; 304 is `CAL_FETCH_NOT_MODIFIED`; 401 and 403 are `CAL_ERR_HTTP` "The server refused access (HTTP 403)"; 404 "Not found (HTTP 404)"; 410 "The calendar no longer exists (HTTP 410)"; 429 and 503 set `retry_after` from `Retry-After` (seconds or HTTP date) with "The server is busy (HTTP 503)"; other 4xx and 5xx "HTTP error 500". TLS failure: `CAL_ERR_TLS` "The server's certificate was refused"; no way to accept it in this version.
- Content check: after an optional UTF-8 BOM and white space the body must start with `BEGIN:VCALENDAR` (case-insensitive), else `CAL_ERR_FORMAT` "The address did not return a calendar" (the usual HTML login or error page answered with 200).
- Validators out: the `ETag` (first field, quotes and `W/` kept) and `Last-Modified` headers as sent.

### 8.3 Files

`file://` and plain paths: `BFile`, `GetSize`, refuse over `max_bytes`, read; the validator is the modification time, `last_modified` = `"mtime:<epoch>"`; equal to the request's means `NOT_MODIFIED`; a missing file is `CAL_ERR_LOCAL` "The file was not found", unreadable "The file cannot be read". The same content check applies.

### 8.4 Secrets

A feed URL is a credential in practice (private calendar addresses carry a token in the path or query). It is stored only in `subscriptions.settings` (0600 in a 0700 directory), shown in the dialog field, and never logged, never put in an attribute or an error text, and never in a Tracker-visible name. Userinfo in the URL is refused. HTTP authentication (Basic, a password) is not supported in this version, which also keeps the add-on free of the secret-store design the mail repo needed.

## 9. User interface

Minimal, reusing what exists. All strings go through `B_TRANSLATE`, names through `UiNames.h`, layout through `BLayoutBuilder`, per the rules of `calendar-app.md` 2.7 and P4 3.9.

- **Calendar menu** (`MainWindow::_BuildMenus`): after "New event", "Subscriptions…" (`kUiMainCalendarSubscriptions`, opens the dialog) replaces the old "Sync now" slot; "Refresh subscriptions" (shortcut R) follows, enabled when at least one subscription exists.
- **Sidebar** (`SidebarView::ShowContextMenu`): for a source with a `subscriptionId`: "Refresh now" (replaces "Sync now" and is shown only for those), "Edit subscription…" (opens the dialog on that row), "Remove subscription…" (confirms; removes it from the settings and sends `Reload`; the server deletes the mirror). The colour submenu is unchanged and is the only colour control, so the add dialog's colour picker writes the same `CalSettings` entry. A read-only calendar shows a lock glyph after its name (`CalendarListItem`). Its sidebar tooltip shows `subError` when set.
- **Subscriptions window** (`ui/SubscriptionsWindow.{h,cpp}`, name `subscriptions`): a `BListView` of subscriptions (name, interval, "Synced 5 minutes ago" or the error in the failure colour, from `CalSource` state), buttons "Add…", "Edit…", "Remove", "Refresh now", "Close". "Add…" and "Edit…" open a small `SubscriptionEditWindow`: name (`BTextControl`), address (`BTextControl`, placeholder "https://example.com/calendar.ics"), refresh every (`BMenuField`: 15 minutes, 30 minutes, 1 hour, 6 hours, 12 hours, 1 day; default 1 hour), colour (a `BMenuField` of "Automatic" and the eight swatches, the code of `ColourMenuItem` in `SidebarView.cpp` factored into a shared helper or the same class reused), "Save" and "Cancel". The type is not shown (one add-on); `type` is stored as `"ical"`. Save validates only what the dialog can (name not empty and not a duplicate by `CalSubscriptions::DirectoryName`, address not empty, scheme prefix as `IcalNormaliseUrl` would check: the pure function is shared through `libcal`'s header so the dialog and the add-on agree), writes `subscriptions.settings` through `CalSubscriptions` (on `cal:io`, atomically), sets the colour in `CalSettings`, then `CalSyncClient::EnsureRunning()` and `Reload()`. The result (a bad address the add-on rejects, an HTTP error) appears as the row's error text within seconds, from the directory attribute `CAL:sub_error`.
- **Status line** (`MainWindow.cpp:900-930`): "Synced N minutes ago" stays as it is (it already takes the largest `PIM:last_sync` of the enabled calendars, which a subscription now provides); the daemon-specific notes are removed (section 4); a subscription in error adds "A subscription could not be refreshed" (one string, no names).
- **Event window** for a mirrored event: all fields disabled, the note of section 4, Delete disabled (as for a series member today).

Test hook: `SettingsTestHook` finds views by name, so the new windows need only the names in `UiNames.h`.

## 10. The Mail add-on later (sketch, out of scope)

The daemon integration returns as a source add-on that the same server loads, in one of two forms, to be decided when it is built. (a) A fetch-less "tree" source: the Mail daemon keeps writing its calendar tree under `~/Calendar/<account>/<calendar>/` itself (that is what its Graph and CalDAV add-ons do; only the root would change from `~/calendar` to `~/Calendar`, a one-line daemon setting), and the add-on's job is only the Calendar-to-daemon side: it needs `CalSourceInfo.capabilities` bits for "local sync" and a `CalSourceOps` extension (a `size`-guarded `local_changed` or `sync` op called on a watched directory), which is why `capabilities` and the size-prefix rule exist in 1.0. The files already carry the identity the daemon needs (`PIM:href`, `PIM:etag`, `PIM:dirty`, `PIM:account`, `PIM:readonly` series rule), which is why section 2 keeps those fields. (b) An add-on that links the real kit, `libenhancedmail.a`, and calls `EmAccountStore` and the daemon's messages (`kEmMsgCheckNow`) to nudge it after a local write; this is where the rename of section 2.3 matters, so the kit's `EmICalendar` and `libcal`'s `CalICalendar` coexist in one process. In both forms the mail add-on supplies the "Sync now" and the nudge the apps used to carry, through the server (a new server message that the apps already send after a write when a source declares it wants nudges). Nothing in 1.0 depends on this; the API reserves `capabilities`, `size` prefixes and the optional `init`/`fini`.

## 11. Phased implementation plan

Each phase is small, ends with a green test run of its areas, and leaves the tree buildable. Roles per the project rules: the Implementer writes code and runs the tests, the Researcher writes specs and notes, the orchestrator reviews and commits. "Tests" names areas under `tests/unit/` (the existing harness, `tests/Makefile` areas with optional `fixtures/fixtures.mk`) and `make` targets.

| Phase | Work | Proves it |
|---|---|---|
| 0 | **Spikes on a box** (x86_64 and arm64, notes in `docs/spikes/standalone-calendar.md`): U1 the netservices variants installed (`ls /boot/system/develop/headers/os/netservices2 /boot/system/develop/headers/private/netservices`, `libnetservices.a`, `libshared.a`), a 30 line `BHttpRequest` GET of an https feed on arm64 with strict TLS, a redirect, `If-None-Match`, `Accept-Encoding` behaviour (U2); U3 a throw-away `data/launch` job with `on initial_volumes_mounted` in a scratch package or `~/config/settings/launch/` file, observed after login with `launch_roster info`; U4 `localtime_r` with `TZ=:Asia/Tokyo`, `BTimeZone` unknown-name check, from a non-main thread. | Written results; the plan's assumptions in sections 5.7, 6.2, 8.2 confirmed or amended. No code in the product. |
| 1 | **`libcal` and the generated config, no daemon behaviour change.** Create `src/libcal` (2.1, 2.2, 2.3), the `BuildConfig.h` rule (3.1), `config.mk` and `Makefile` without `EM_KIT_DIR`, `kit-check`, `KIT_LIB`, `LINK_KIT`, `HC_KIT_MIN`; rename the apps and tests; `CalLog` and `CalPaths` replace `EmLogger` and `EmPaths` (settings directory still `HaikuCalendar` per 3.3 — the file copy of 3.3 lands here); `tests/support/ScratchUtil`; `THIRD_PARTY.md`; copy the kit's own unit tests for what was copied (the mail repo has them under `tests/unit/pim*`; copy and rename the ICalendar, EventAttributes, PimFiles event, PimTypes index and write-fault tests as area `cal_lib`). The apps still have both modes and the nudge in this phase, calling `CalPimStore` and friends. Signatures renamed here if Q1 says so (generated constants). | `make` builds with the mail checkout absent (rename `../EnhancedEmailDaemon` to test); `grep -rn 'EnhancedMail\|enhanced_mail\|EM_KIT_DIR' src tests tools packaging config.mk Makefile` has no hits other than historic docs; `make test` unchanged results: all existing areas (`calendar_*`, `event_app`, `appicons`) and the new `cal_lib`; `make check-provenance`; `make RELEASE=1 check-release-clean`. `tests/packaging/package-check.sh` fixtures lose the kit `BuildConfig.h` in a follow-up inside this phase. |
| 2 | **Daemon mode removed** (section 4): `CalRoot`, nudge deletion, option and text edits, `CalSyncClient` stub not yet (menu item "Sync now" removed, the sidebar item hidden until phase 8), `ModeTest` rewritten, `CalSyncNudgeTest` and `NudgeSources.cpp` deleted, catkeys regenerated, READMEs. | `make test-calendar_editor test-calendar_shell test-calendar_open test-calendar_month test-calendar_search test-event_app`; a new test that `CalLocalRoot` never reads `~/calendar`; a text scan test (extend `calendar_shell/LiteralCheckTest`) that no source or catkey contains "emctl", "daemon", "mail daemon" or "server". Calendar is now standalone and shippable on its own. |
| 3 | **Read-only mirrors in the apps** (5.5): `CAL:readonly` markers, `CalEvent::sourceReadOnly`, `CalSource::readOnly`/`subscriptionId`/`subError`/`busy`, `CalEventReader`, `CalEventWriter` refusals and `Load`, `EventWindow` view-only and picker, `CalEnsureLocalCalendar`, `CalendarListItem` lock, `CalSettings::RenameKey`. Fixture: a hand-made `Subscriptions/Holidays` directory with attributes and files (`fixtures.mk` in the store, edit and editor areas). | `calendar_store` (reader reads the marker, `CalSourceModel` lists `readOnly`), `calendar_edit` (every write path refuses a marked file and a file in a marked directory), `calendar_editor` (window view-only, picker excludes it, note text), `calendar_grid` and `calendar_month` (no drag, no delete on a marked event; single events of a read-only calendar still drawn, not hidden as masters), `calendar_search` (results include it). |
| 4 | **Subscription settings and protocol constants** (5.3, 6.3): `CalSubscriptions`, `SyncProtocol.h`, `IcalNormaliseUrl` header (pure), `CalSyncClient`. | New area `sync_settings`: round trip, unknown fields kept, unreadable/empty/oversized file, atomic write leaves no temporary and mode 0600, duplicate and sanitised-name refusal, interval bounds, `DirectoryName` table; `CalSyncClient` against a fake looper registered under a test signature (refresh with and without id, reload, server absent returns the error and `EnsureRunning` launch path with an injected launcher). |
| 5 | **The mirror engine** (5.2, 5.7 resolver hook, parse limits, split extraction from `CalImport`): `libcal` `CalICalLimits`, `CalZoneResolver`, the split helper (moved out of `CalImport.cpp` with its tests intact), `src/sync/Mirror` over an injected blob. | New area `sync_mirror` with scratch directories: create, unchanged (files untouched: node ids equal), replace (same name, new node), delete, rename of the subscription directory, remove, foreign file kept, duplicate files collapsed, a parse failure and an empty feed change nothing, a write fault (`CalPimStore::SetWriteFaultForTesting`) aborts and the next run converges, 3000-event feed over the old limits, skipped events counted (no UID, unknown zone, end before start), resolver with `TZ` (Europe/Paris, Asia/Tokyo) against `CalEventZones` for the zones both know (the two pin each other, as `calendar_time` does for `CalSystemZone`), directory attributes set and cleared as 5.1. |
| 6 | **The server** (section 6, 7): `SourceAbi.h`, `AddOnLoader`, `Scheduler`, `Worker`, `Reconciler`, `SyncApp`, `CalLog` file sink, the rdef and Makefile; a **fake add-on** built by the test Makefile (a shared object in `tests/unit/sync_server/fixtures/`, `fixtures.mk`) returning canned blobs, validators, failures and a slow fetch. | New areas `sync_sched` (pure: due times after success, 304, failure back-off 10/20/40 min capped at the interval, `retry_after`, startup catch-up with jitter bound, earliest-due timer) and `sync_server` (the server run as a dev process with `--root`, `--settings-dir`, `--addon-path`, `--now`: loads the fake add-on, ABI major mismatch and bad id refused and logged, duplicate id later wins, reload reconciles directories (add, rename, remove), refresh message with and without id and `force`, unknown id `B_NAME_NOT_FOUND`, cancel during a slow fetch, add-on exception becomes a failed refresh, quit with a stuck fetch, log file written and rotated, no URL in the log, single launch refused). |
| 7 | **The `ical` add-on** (section 8): `IcalNormaliseUrl`, `IcalHttpGet` seam with the legacy implementation, files, redirect loop, content check; private-header and `KIT_HTTP_LIBS` flags in `config.mk`. | New area `sync_ical`: URL normalisation table (webcal, webcals, http, https, file, absolute, `~/`, relative, userinfo, other scheme, control characters, length); `file://` and path fetch including mtime validators and size limit; against a tiny in-test HTTP/1.1 server on 127.0.0.1 (about 60 lines in the test, `BNetworkAddress`/`BSocket`): 200 with validators, 304 on matching `If-None-Match` and `If-Modified-Since`, 301 then 200, redirect loop over 5, https-to-http refusal (by a fake transport at the seam), 404/410/403/503 with `Retry-After`, an HTML 200 body, an over-limit body, a slow body against the deadline, cancel. Manual on both boxes, listed in `TESTING.txt`: a real https feed (strict TLS, `badssl` expired certificate refused) on x86_64 and arm64. |
| 8 | **UI** (section 9): `SubscriptionsWindow`, `SubscriptionEditWindow`, menu and sidebar items, status-line text, `UiNames.h`, catkeys. | New area `calendar_subs` with the test hook and a fake server looper: add (settings file written, colour set, reload sent), duplicate name refused, edit with rename (colour re-keyed), remove with confirmation, refresh now sends the id, row shows error and last sync from the fixture directory attributes, menu items enabled by state; `calendar_shell` (menu names), `LiteralCheckTest`. |
| 9 | **Packaging** (section 12): `calendar_sync` and `ical` staged, launch file, `PackageInfo.in`, `build-package.sh`, post-install and pre-uninstall scripts, `TESTING.txt`, `VM-CHECKLIST.md`, README. | `make test-package` (extend `tests/packaging/package-check.sh` and `scripts-check.sh`: three programs, the add-on and the launch file staged with the right paths, modes and attributes; no `requires` naming enhanced_mail; dev strings absent; the launch file's `launch` path equals the staged path as the old check does; scripts dry-run list the third program); then on the Haiku VM `tests/packaging/VM-CHECKLIST.md` U-HC1..3 amended: fresh install, login, `launch_roster info x-vnd.druware-calendarsync`, add a subscription from the Calendar, remove the package with the server running (pre-uninstall quits it), x86_64 and arm64. |
| 10 | **Recurrence expansion** (5.6), droppable: `libcal/Recurrence`, the mirror writes master plus occurrences. | New area `cal_recurrence`: the RFC 5545 section 3.8.5 examples within the supported subset (daily with COUNT, weekly BYDAY, monthly by day and by last Friday, yearly, UNTIL, INTERVAL, EXDATE, RDATE, an override that moves and one that cancels, a DST change in Europe/Berlin and America/Los_Angeles keeping wall-clock time, a series ending before the window, the 2000 and 20000 caps, an unsupported rule falling back to a master drawn once); `sync_mirror` (series produce hidden master + occurrences, a second refresh rewrites nothing, a shortened series deletes the extra occurrences); `calendar_grid` / `calendar_month` with a fixture series (occurrences drawn, master not, all view-only). |

Dependencies: 1 before everything; 2 after 1; 3 after 1; 4 after 1; 5 after 1 and 4; 6 after 4 and 5; 7 after 6's header (`SourceAbi.h`; it can start once phase 6 has committed that header); 8 after 3, 4, 6; 9 after 7 and 8 (the package can be built earlier with the pieces that exist); 10 after 5. 2, 3 and 4 are independent of each other. After phase 2 the Calendar is standalone; after phase 8 it has subscriptions; phase 10 improves feeds with repeating events.

## 12. Packaging and migration

Package contents (user installation location, as now):

```
apps/HaikuCalendar/Calendar
apps/HaikuCalendar/Event
apps/HaikuCalendar/calendar_sync
add-ons/HaikuCalendar/sources/ical
data/launch/haiku-calendar-sync
data/deskbar/menu/Applications/Haiku Calendar, Haiku Calendar Event   (symlinks, unchanged)
documentation/packages/haiku_calendar/{LICENSE,THIRD_PARTY.md,TESTING.txt}
boot/post-install/haiku_calendar.sh, boot/pre-uninstall/haiku_calendar.sh
```

- `packaging/PackageInfo.in`: summary and description rewritten ("Calendar and Event applications with calendar subscriptions", no daemon text); `provides` adds `app:haiku_calendar_sync` (and the existing two); `requires` loses the comment about the kit but keeps `haiku`, `lib:libstdc++`, `lib:libgcc_s` (no `lib:libnetservices`: the legacy client is statically linked from `libnetservices.a` into the add-on, as the kit's was into the apps; if phase 0 chooses `netservices2` the requirement would become a shared library and is amended then). No `enhanced_mail`, `enhanced_mail_devel`.
- `tools/build-package.sh`: `PROGRAMS="Calendar Event calendar_sync"`; stage the add-on from `$BUILD/addons/sources/ical` into `add-ons/HaikuCalendar/sources/ical` (mode 755, `cp -a` keeps attributes); stage `packaging/launch/haiku-calendar-sync` into `data/launch/` mode 644 and, as the mail script does, refuse unless its `launch` line equals `/boot/home/config/$APP_REL/calendar_sync`; remove `--kit-min`, `--build-config`, the kit version check, `KIT_VERSION` and the `kEmVersionString` parsing, and the `grep EM_DEV_BUILD` refusal becomes a check on the new generated header (`CAL_DEV_BUILD`) or on the signatures (`*-dev` refused, which already exists); the signature check loops over the three programs; the `MARKERS` read stays. `Makefile` target `package` stops passing `--kit-min`/`--build-config`; `config.mk` drops `HC_KIT_MIN`; `check-release-clean` already scans `$BUILD/addons`.
- `packaging/scripts/post-install.sh`: `PROGRAMS="Calendar Event calendar_sync"` (the `mimeset --apps -f` loop; the server needs its app hint so `BRoster` can find it by signature; it also tries to start nothing). `pre-uninstall.sh`: add `application/x-vnd.Druware-CalendarSync` to `SIGS` (`quit`, waiting up to 30 s) so the packaged add-on and binary are not held, and remove its hint. If Q1 renames signatures, these scripts, `scripts-check.sh`, `package-check.sh` and `VM-CHECKLIST.md` change in the same phase.
- `tests/packaging/package-check.sh` fixture: no kit `BuildConfig.h`; a fixture build tree with `bin/calendar_sync` and `addons/sources/ical`.
- `docs/design/calendar-app.md`, `event-app.md`, `README.md`, `packaging/TESTING.txt` (the "WHAT THIS IS", "WHAT YOU NEED" and upgrade paragraphs: no enhanced_mail needed or recommended; `~/calendar` is no longer shown; subscriptions; first login after install starts the server), `src/calendar/README.md`, `src/event/README.md` updated in the phase that changes them.

Migration notes (for `TESTING.txt` and the phase 9 checklist):

- Local events in `~/Calendar/Local/Calendar` need nothing: same files, same attributes, same type.
- The daemon tree `~/calendar` is no longer shown; its files are untouched. A user who synced calendars with the Enhanced Mail daemon can copy the events into `~/Calendar/Local/Calendar` (they are plain `.ics` files with attributes; Tracker copy keeps the attributes) and the daemon, if still installed, keeps syncing `~/calendar` independently.
- Settings: first start copies `~/config/settings/EnhancedMail/calendar.settings` to `~/config/settings/HaikuCalendar/calendar.settings` if the latter does not exist (window frame, last view, ticked calendars and colours of `Local/Calendar`; daemon calendar keys are ignored, `ForgetOtherSources` drops them at the next save).
- If signatures are renamed (Q1): the preferred application of `text/calendar` set from the Calendar's menu must be set again; the old app hints in the user's MIME database under the old signatures are left (the old `enhanced_mail` test4 package, if installed, still owns them).
- Installing over an older `haiku_calendar` test package: the new package replaces the old one by name; the server starts at the next login or when the Calendar starts it.
- Both `enhanced_mail` test4 (which ships its own Calendar with the old signature) and this package installed: unchanged from today's TESTING note; with the renamed signatures there is no clash at all.

## 13. Out of scope (said once)

CalDAV, Google/Microsoft sources, HTTP authentication, editing a subscribed event, "copy to my calendar" for a mirrored event, push of any kind, an add-on settings view (`BView` from the add-on), per-subscription alarms, unloading or hot-reloading add-ons, out-of-process add-ons, `X-WR-TIMEZONE`, `VTODO`, importing a `.ics` file as a subscription from Tracker (the `ical` add-on accepts a `file://` path, the dialog does not browse), registering the `CAL:*` attr-info columns on `text/calendar` (Q8), the mail add-on.

## 14. UNVERIFIED items

| # | Item | Where | Checked by |
|---|---|---|---|
| U1 | Which HTTP client API is installed and usable on both architectures: the private `libnetservices.a` + `libshared.a` (proved on x86_64 by the mail spike S3, built for arm64 by `948bf6a`, run on arm64 unknown) versus the public `netservices2`/`BHttpSession`. | 0, 8.2 | phase 0, then phase 7 manual check on both boxes |
| U2 | Whether the legacy `BHttpRequest` sends `Accept-Encoding: gzip` and decodes the answer by itself; whether it exposes `Retry-After`, `ETag`, `Last-Modified` and a `Location` without following it (the kit's `EmHttpResponse` has these, read in `HttpClient.cpp` includes only, the body of the file was not read). | 8.2 | phase 0 and phase 7 tests |
| U3 | A new `data/launch` job with `on initial_volumes_mounted` and no `target` starts in the user's session at login; the exact condition syntax. | 6.2 | phase 0, phase 9 VM checklist |
| U4 | `setenv("TZ", ":<IANA name>")` + `tzset` + `localtime_r` is correct from a worker thread with no other thread calling `localtime_r` meanwhile; `BTimeZone(name).ID()` equals `Etc/Unknown` for unknown names on arm64 as on x86_64. (`calendar-time.md` measured both on x86_64, hrev60382.) | 5.7 | phase 0, `sync_mirror` resolver tests |
| U5 | A `launch_daemon` job that exits (a crash or `_exit(1)` of 7.3) is not restarted during the session; so the Calendar's on-demand start is the recovery path. | 7.3 | phase 9 manual |
| U6 | `BRoster::Launch(const entry_ref*)` of a `B_BACKGROUND_APP` + `B_SINGLE_LAUNCH` program from the Calendar returns once it is running and a second call is a no-op. | 6.2 | phase 6 `sync_server`, phase 9 manual |
| U7 | The line count of the trimmed `PimFiles.cpp` (800 to 1000) is an estimate; the file was read through its header and `grep`, not end to end. | 2.1 | phase 1 |
| U8 | `CalSourceModel`'s `B_WATCH_ATTR` on calendar directories delivers `CAL:sub_*` attribute changes with the same latency as `PIM:last_sync`; the sidebar refresh cost with many attribute writes during a refresh (set busy, set result: four to six writes per refresh, not per event). | 6.3 | phase 8 test with the fixture, manual check |

## 15. Open questions for the user

Only genuine decisions; each has a recommendation, and the plan proceeds on it unless told otherwise.

- **Q1. Rename the application signatures?** Keep `application/x-vnd.Druware-EnhancedMailCalendar` and `-Event` (no migration, but the name keeps pointing at Enhanced Mail and still clashes with the old `enhanced_mail` test4 package) or rename to `...-Calendar`, `...-CalendarEvent`, `...-CalendarSync` now (the user re-selects the Calendar as the preferred application of `text/calendar` once; settings are copied once from `~/config/settings/EnhancedMail/`). Recommendation: rename now, while only test packages exist, and copy the settings.
- **Q2. Is `webcal://` always `https://`?** `webcal` has no defined transport; browsers and most hosts treat it as https. Recommendation: yes, https only, with no automatic fallback to http; a user whose feed is plain http types `http://`.
- **Q3. Default and minimum refresh interval.** Recommendation: default 1 hour, choices 15 minutes to 1 day, minimum 15 minutes (enforced by the add-on's `min_interval`), back-off 10 minutes doubling up to the interval after a failure.
- **Q4. HTTP client: the legacy private `libnetservices.a` (what the kit proved, hrev-bound private static archives) or the public `netservices2` if phase 0 finds it on both boxes?** Recommendation: whichever phase 0 shows works on both architectures; if both do, prefer the public one (no private headers or static private archives, a normal `requires`), at the cost of one rewrite of the single seam file.
- **Q5. Repeating events in a subscription: ship phases 1 to 9 first with a repeating event drawn once, then add the expander (phase 10), or hold the release for phase 10?** Real feeds (school terms, sports, office calendars) are full of `RRULE`; holiday feeds mostly are not. Recommendation: do phase 10 before telling anyone to subscribe, but let phases 1 to 9 land and ship as a test package meanwhile.
- **Q6. Windows time zone names** ("Eastern Standard Time", from Outlook feeds): include a small mapping table to IANA names in the resolver, or treat them as unknown zones (skip the event, count it)? Recommendation: include the dozen most common; anything else skipped and counted, never guessed.
- **Q7. Safety rules of the mirror**: (a) a feed that is valid but empty never wipes an existing mirror (stated in 5.2); (b) deleting a subscription deletes its mirror files but leaves a user's own files in that folder. Confirm both, or say that an empty feed should be honoured.
- **Q8. Register the `CAL:*` columns on `text/calendar`** (so Tracker shows Start, End, Summary for event files and the mirror folders)? The apps never did; the mail daemon did it at its start. About 100 lines of `PimTypes.cpp` plus a call in the server and the Calendar. Recommendation: yes, but as a separate small follow-up after phase 9, not in this plan.
- **Q9. Rename the test harness prefixes** (`EM_TEST_*`, `EM_TOP_DIR`, `EM_BUILD_DIR`, `EM_PKG_*`, `EmTest`) to `CAL_*`? Pure churn, no behaviour. Recommendation: no, leave them.
- **Q10. Log level control**: the server logs INFO in release builds with no switch. Recommendation: no switch now (a setting can be added with the first support request).
