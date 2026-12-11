# Current architecture

This document describes the current source and CMake targets. See the [blueprint](../DEVELOPMENT_BLUEPRINT.md) for product/evolution rules and the [feature map](../product/feature-matrix.md) for support boundaries. Planned directories are not implemented modules.

## Directories and responsibilities

| Path | Current responsibility |
|---|---|
| `apps/desktop/` | Qt startup, single instance, dependency composition, user-data directory, and local IPC |
| `apps/cli/` | Verification client and site-project commands; not a headless background service |
| `apps/native_host/` | Browser native-message framing, identity checks, and desktop forwarding |
| `apps/media_guard/` | Restrict trusted media helpers to owned local input/output |
| `src/domain/` | Pure C++ task, request, queue, proxy, media, live, and context models/validation |
| `src/application/` | Use cases/ports, task coordination, queue/budget/context policy, site projects, and browser recovery |
| `src/infrastructure/src/` | Concrete adapters in `network/`, `transfer/`, `torrent/`, `ed2k/`, `media/`, `site/`, `persistence/`, `filesystem/`, `security/`, `process/`, `bridge/`, and `scheduling/` |
| `src/ui/src/` | Code-built Qt Widgets in `windows/`, `dialogs/`, `models/`, and `style/` |
| `browser_extension/` | TypeScript extension, browser manifests, build scripts, and Node tests; generated folders are ignored |
| `database/migrations/` | Ordered SQL migrations, upgrade backups, and future-schema rejection |
| `tests/` | Unit/integration/system tests, local services, and Linux/macOS fixtures |
| `resources/`, `packaging/` | Application assets, installation, and browser registration |
| `cmake/`, `scripts/` | Native dependencies, builds, validation, dependency sources, and packaging |
| `third_party/` | Actual dependency/distribution notices; retain names and licenses |
| `out/` | Ignored builds, packages, and local validation output |

Public headers live under each layer's `include/maskpilot/<layer>/`. CMake creates a target for each of the four layers. Do not add empty directories or placeholder implementations for hypothetical future features.

## Dependency direction

`maskpilot_domain` depends only on build options; `maskpilot_application` depends on domain; `maskpilot_ui` depends on application and Qt; `maskpilot_infrastructure` implements application ports using curl, SQLite, BT, crypto, content processing, and native APIs. Desktop/CLI composition roots combine application and infrastructure; UI does not implement protocol engines.

Domain/application source does not depend on QWidget, curl, SQLite, or OS credential APIs. Infrastructure does not depend on UI. Application objects receive transport, storage, clock, and scanner implementations through interfaces. Layer `CMakeLists.txt` files define the actual links; tests can compose real adapters or injected failures.

## Task flow and ownership

1. Desktop, CLI, or browser bridge validates inputs and explicitly determines ownership, route, login requirements, and output path.
2. The application coordinator owns state, scheduling, queue windows, budget reservations, and persistence. Workers transfer data and return events; UI consumes state and asynchronous command results through its event loop.
3. Routing selects native file, BT, trusted media helper, or native live adapters. Login material remains in memory/private input; persistence stores public configuration, requirement flags, and explicitly approved vault references.
4. Content is staged in owned files/directories, checked for resource identity/integrity, optionally scanned, and published without replacement. Pause, cancellation, errors, late callbacks, and restart are reconciled by the state machine rather than forced into success.

Site projects reuse the download coordinator and an atomic manifest for preview, children, and immutable revisions; there is no separate network engine. Committed summaries and changed immutable details are published under one view lock, preventing a completed detail from preceding its committed summary. Browser recovery uses bounded original-task sessions to refresh links/login without expanding context authority. See the [browser interface](../protocols/browser.md) and [task list contract](../protocols/task-list.md).

Standalone source extraction lives in `src/ui/src/models/batch_links.*`; the private `BatchDownloadDialog` reuses `AddDownloadDialog` and sequential `DownloadService::add` futures. MainWindow owns the transient draft, stable request IDs and acknowledged rows across dialog reopening. Accepted draft credentials are released after durable receipt; no additional engine, credential store or persisted batch is introduced. Clipboard/drop share this bounded input path. URL updates use the coordinator's request wrapper, validate a copy, persist before committing live state, and return an explicit future; the UI never infers durability from a changed snapshot alone.

FTP directory discovery uses the application `ftp_directory` contract and the
existing native remote-file adapter's TLS/proxy configuration. A private Qt dialog
owns a cancellable discovery worker; only a complete bounded MLSD tree reaches
MainWindow's retained batch review. Each file remains an ordinary independently
scheduled task with existing persistence, recovery, scan and publication gates.
There is no second transfer engine or directory-task schema. Listing creates no
filesystem output or tasks; empty directories and whole-tree atomicity are outside
this flow.

## Platform and validation boundaries

Platform differences live mainly in native dependencies, credential vaults, process lifetime, and publication adapters. Windows uses Credential Manager/job objects; Linux uses Secret Service/session/pidfd protection; macOS has Keychain, EOF guardian, and exclusive publication code, with compilation and selected core/platform paths qualified on macOS 15 arm64/x86_64; visual, clean-deployment, and formal release checks remain separate. No plaintext vault fallback is provided. Helpers must be trusted; lifetime controls are not a hostile-code sandbox.

The desktop defaults to English, honors saved English/Simplified Chinese choices, and applies a language change after restart. Application labels and Qt translator startup share the same fallback.

See [source builds](../../README.md#building-from-source), [Linux](../testing/linux-acceptance.md)/[macOS](../testing/macos-acceptance.md) qualification, [testing](../testing/scenarios.md), and [decisions](decisions.md). Source boundaries and historical results do not replace current-commit machine/browser/long-run/release qualification.

## ED2K transport

Domain `ed2k.h/.cpp` owns bounded file-link/proof parsing and the common endpoint grammar. `DownloadSpec::ed2k` carries public servers/sources; kind 6 and the appended source-wait/remote-queue states preserve earlier numeric values. Migration 0020 appends `ed2k_servers` and `ed2k_sources` to schema 20, with the existing pre-upgrade backup. Their canonical newline grammar is independent of Qt and reused by UI/CLI/storage. Version-2 task lists use an optional strict `ed2k` object with `servers`/`sources` string arrays.

Infrastructure `src/ed2k/` separates bounded framing/messages, explicit-route connections, peer negotiation/queues, identity, integrity, checkpoint and orchestration. One `Ed2kResources` belongs to each unified transport factory: FIFO endpoint leases prevent competing tasks from evicting each other's stable owner/public-route identity; a shared eight-part memory allowance bounds concurrent buffers. Connections and proxy credentials remain task-local. No index defaults, incoming TCP listener or upload service is started. Explicit Kad bootstrap endpoints enable only an outbound UDP lookup socket; proxy routes refuse this option before opening it.

Each task caches only verified parts in a native-file-identified sparse payload, an immutable hash proof and a bounded checkpoint bitmap. Reopen rehashes cached candidates. A separately identified exclusive stage is streamed, checked, optionally scanned and published without replacement. The coordinator delegates ED2K cleanup before generic stage removal, preserving unknown/replaced files. Persistent route identity contains no proxy credentials and survives task removal. Unbudgeted queues use the existing null budget contract; configured budgets charge received payload, including corrupt, duplicate and compressed wire data. Displayed speed uses logical file progress for ETA.

Domain `kad.h/.cpp` owns canonical IPv4 and bounded versioned bootstrap-file
interpretation. Schema 21 appends `ed2k_kad_nodes` with the existing pre-upgrade
backup; strict task-list `kadNodes` and Qt/CLI inputs share endpoint validation.
Private `kad_protocol` handles bounded wire IDs, contact/source packets and
compressed replies. `kad_lookup` tracks endpoint/type/target requests, walks XOR
neighbors and feeds the existing TCP peer path. Per-task routing/contact state
is not shared; factory resources share only a four-datagram/second send gate.
No implicit bootstrap download or proxy-to-direct fallback occurs. Learned public
contacts cannot redirect discovery into private address ranges; explicitly local
bootstrap inputs retain LAN fixture/use cases. This is source discovery, without
publishing, callbacks, obfuscation or a replacement transfer engine.

## BT administration

Task-level management extends domain TorrentOptions with explicit and subscribed
Tracker lists and ratio/time stop policies. Private torrent_tracker_lists owns
asynchronous, cancelable curl-multi requests on the task route. Initial failure
stops before torrent announcements; failed active refresh preserves the accepted
live list. Accepted changes replace native handle Trackers and request announce.
Subscription destinations never become original metainfo sources at handoff/resume.

The manual task queue remains authoritative; library auto-management stays off.
Native observed upload/selected-byte ratio and active post-publication milliseconds
determine completion. The service saves running seed counters at five-second
intervals and on normal pause/termination. Schema22 appends policy/counter columns
with pre-upgrade backup. Qt editors, Details, strict task-list configuration and
CLI reuse domain semantics. Known private metainfo refuses subscriptions; magnets
cannot establish privacy before their initial explicit Tracker announcements.

## Media output verification and site adaptation

The existing optional parser remains the site-adaptation component; measured
[site/resource cohorts](../testing/site-compatibility.md) guide compatibility work
without introducing a general plugin ABI. Inventory metadata is provisional.
Domain MediaOutputInfo validates actual modes, container families and constrained
codecs. Private media_output invokes companion ffprobe through the existing local
media guard and owned process group, with sanitized environment, cancellation,
30-second/256-KiB/64-stream bounds and no network input. MediaTransfer verifies
before staging, completion scanning or publication. The default factory always
uses the native probe; explicit composition injection supports isolated mock-only
orchestration tests. No persisted task schema or source authority changes.

## Verified mirror routing

`domain/mirrors` owns bounded public source/expected-size policy and its plain-text codec. `application/metalink` defines the cancellable inspection port. Infrastructure's private `metalink` module reads bounded XML through libxml2 and fetches remote metadata through the existing HTTP transport. The UI passes inspected specs into retained paused batch review; the coordinator remains the sole task/queue authority.

`network/mirror_transfer` reuses the native HTTP adapter for both parallel ranges and ordered fallback. Parallel mode probes reviewed anonymous origins for matching size/Range support/strong source-specific validators, then assigns extents round-robin within the existing task connection cap. Each response checks its source's ETag and exact range. Failed sources retire for the attempt; other sources continue unfinished extents. No source ETag is treated as another host's content identity.

Combined recovery uses a separate configuration/digest-hashed directory, a declared-SHA identity and the existing durable layout/checkpoint rules. Only a matching whole-file SHA-256 can authorize publication. Hash refusal invalidates that combined manifest before individual-source fallback; individual caches remain URL-isolated. Disk/scanner/configuration failures and control/budget stops prohibit fallback. All probes/payload share the selected proxy and budget, dynamic rate allocation and final scanner/no-replace publication. No second network stack, task schema or authority expansion is introduced. Browser/context/project mirror tasks remain rejected.

Discovery chooses the first two eligible reviewed origins, retaining the normal primary-probe timeout. Alternatives share a three-second deadline with at most 1.5 seconds per origin, including redirects. Small primary files use the ordinary path without probing alternatives. Raw source validators must also fit the normal recovery-layout policy; the shared digest manifest cannot bypass those checks. Unselected URLs remain ordered fallback sources.

## Native DASH live coordination

Private `media/live_session` shares the existing Recording/HTTP controls across HLS, FLV and DASH. `dash_manifest` is a bounded, side-effect-free MPD interpreter; `dash_recording` owns refresh/contiguous unit selection and stable representation/clock checks. Both use existing exact-origin grants, proxy and received-byte control. No subprocess fetches MPDs or remote segments.

The local Assembly validates fMP4 units, deduplicates initialization files, retains track timing and stream-copies DASH into MP4 using generated local playlists and `file,pipe` only. Existing HLS packaging remains MPEG-TS. Final hash/scan/exclusive staging/publication stays in the live transport. Schema24 transactionally widens the released format constraint; a canonical named task projection prevents physical column movement from changing field meanings.

## Native RTMP transport boundary

`network/stream_connection` owns curl multi/easy connect-only TCP/TLS, selected proxy authentication and bounded cancellation-aware IO. `media/rtmp_protocol` owns bounded chunks/AMF/FLV serialization without sockets; `rtmp_recording` owns negotiation, stream selection, control/ack/ping and complete media tags. Received payload credits and rates are applied during native reads, including incomplete units. Common Recording and live transport remain the only filesystem/publication authority. RTMP URLs use existing FLV format1, preserving schema24 and old task-list values. Optional private CA trust is explicit process configuration, never a task-list trust override.

## Native RTSP session and RTP assembly

`media/stream_session` now owns the shared native exact-read received-byte policy, dynamic rates, stop precedence, request deadlines and bounded closing writes for RTMP and RTSP. All callback-observed state is constructed before connection setup can invoke control checks. The underlying curl-managed channel remains worker-owned with verified TLS/selected proxy negotiation; nonblocking first-byte polling lets RTSP keepalive run while media is idle.

`rtsp_auth` parses bounded private credentials/challenges and builds Basic/Digest responses. `rtsp_protocol` interprets same-origin SDP/control URLs, supported codec initialization, RTP sequence/SSRC/extensions/padding, complete AVC/AAC/G711 units and RTP-Info/RTCP clock alignment. `rtsp_recording` bounds RTSP1.0 headers/body/CSeq/session/transport/auth retries, negotiates TCP channels, owns keepalive and feeds complete interleaved packets into the pure assembler. Generic errors exclude source/proxy secrets. Original common Recording/hash/scan/no-replace owns filesystem publication.

Protocol selection follows the source scheme, while FLV stays persisted format1. Qt protocol indexes3/4 are presentation choices, not domain enum values. Private username/password convenience uses the existing in-memory Authorization carrier and required-auth marker, with no schema or export authority expansion. Bounded initial synchronization buffering and explicit unsupported codec/transport/clock profiles prevent guessed timing or silent missing tracks.
