# Feature and acceptance mapping

IDs follow the development blueprint. An implementation does not qualify every platform/environment; release acceptance records external/continuing checks.

## Current coverage

The standalone FTP directory flow discovers bounded MLSD trees and sends files,
with relative paths preserved, to existing paused batch review. It does not add
parallel FTP segments, empty-directory replication or atomic whole-tree publishing.
Explicit bounded Kad2 source discovery supplements TCP index lookup after a completed public baseline transfer. Task-level Tracker administration/subscriptions and bounded seeding are implemented with separate acceptance; selected real-site qualification remains the next ordered item. Public availability and long qualification stay separate.

The candidate covers core downloading but **does not complete the original full product goal**. An entry point alone cannot mark a blueprint item complete. Remaining work below requires implementation/independent acceptance, not an assumption that the user cancelled it.

| Capability | Implemented | Remaining |
|---|---|---|
| Segmentation | Initial and idle-connection tail splitting, up to 8 active connections/256 durable extents, single-stream fallback | Public-server throughput compatibility and current-version long runs |
| Queues/schedules | Named queues, concurrency/rates, manual versus policy waiting, fairness/priority, one-time start/stop, zoned weekly windows, UTC-day/conservative rolling HTTP/FTP/SFTP/ED2K/native-live budgets | BT/on-demand budgets, per-byte rolling timestamps, ISP traffic limits |
| Batches/sites | Multi-protocol batch preview/per-item request editing/durable paused receipts and retry, clipboard/MIME/local-torrent entry; text/templates/page discovery; bounded public same-origin recursion, depth/path/type filters, preview, offline rewrite, immutable revisions, manual/finite periodic full sync | Other-origin scope, dynamic/login reconstruction, incremental deduplication, old-version cleanup |
| Protocol/authentication | HTTP/HTTPS, explicit standalone single-attempt POST, FTP/FTPS, SHA-256-pinned SFTP password/key downloads, BT/magnets, native bounded RTMP(S)/RTSP(S) recording, standalone native ED2K with configured index/direct sources, custom headers/cookies, memory-only origin login, optional native proxy vault and profiles; isolated BT HTTP CONNECT/SOCKS5 TCP and explicit-origin media/live login | Interactive origin auth, BT HTTPS/UDP proxies, browser POST-body interception, RTSP2/UDP/advanced camera codecs, advanced DASH profiles, DRM, partial segments, unaligned audio |
| ED2K | Native TCP index and explicit direct-UDP Kad2 source discovery, remote queues, bounded classic/extended/compressed frames, 32/64-bit requests, MD4 parts/file and optional AICH, verified restart, Qt/CLI/store/import-export, shared per-route peer arbitration | Low-ID callbacks, upload/seeding, required encryption, IPv6, HTTP source fallback; broader public compatibility and long-run acceptance beyond the recorded TCP/Kad cohort |
| Browser/media | Chrome/Edge developer and Firefox 150+ temporary extensions; observed-GET interception/recovery, browser-retained POST, optional panel/resources, public and desktop-authorized origin media, actual format/ID/container checks | Store signatures, other browsers, private/partitioned login, POST-body interception, ongoing site qualification |
| Desktop | Categories/search/history/import/export/tray, English-default English/Simplified Chinese, external scan settings/results | Broader toolbar/column/theme customization |
| Completion scan | Trusted optional tool, staged pre-publication checks, durable requirement/results, bounded cancellable process group, Qt/CLI/detail/waiver controls | Disabled by default, no bundled antivirus/efficacy/network sandbox guarantee, no retroactive published-BT scan |
| Delivery | Windows local portable/current-user installation and independently hashed offline update/recovery/rollback; Linux native build/private tests/system-library local package | Online discovery/signing/store/clean-system qualification; no Linux installer/updater; current long runs required before release |

Master supports bounded HLS/HTTP-FLV/clear fMP4 DASH/native RTMP/RTMPS/RTSP/RTSPS recording, duration/size limits, finish/save, per-origin login, proxies, budgets, and scanning. Pause/restart records current live content afresh. HLS supports non-DRM AES-128, ranges, fMP4, aligned separate audio, discontinuities, and complete-segment low-latency fallback; complex containers need a trusted local muxer. DRM, partial/delta HLS, unaligned audio, advanced DASH profiles, webpage live extraction, and protected-media bypass are unsupported. macOS 15 arm64/x86_64 native builds and selected core/platform paths pass recorded CI; visual, optional media, browser installation, and formal distribution remain separate; Linux qualification is system/architecture-specific. Validate each version; this is not certification of complete equivalence with another product.

## Implementations and evidence boundaries

| ID | Entry point | Validation and boundary |
|---|---|---|
| F-01 | Native transport/request options | HTTP faults, redirects, credentials/proxies; authentication scope in support matrix |
| F-02 | Multi tail splitting/durable layout/fallback | Real uneven Range, forced exit after layout commit/resume, legacy migration, 64-bit/error boundaries; no universal speedup |
| F-03 | Offset/identity sidecars, SQLite | Forced restart, changed resource identity, no-ETag redownload |
| F-04 | Coordinator queue registry/settings/manage/move/priority | Global/queue/task limits, fairness, media reservations, transactional moves/manual intent; old stress results need current reruns |
| F-05 | History/categories/import/export | Full preview/validation then individual durable saves/retry; secrets excluded, v2 requirement flags retained |
| F-06 (partial) | Named queues, one-time start/stop, zoned weekly windows, UTC-day/1–168-hour conservative native/live budgets, completion actions | Rolling charge from attempt end; active reservations never expire early; BT/helper media require ordinary queues; explicit project-cycle opt-in; manual pauses never auto-resume; real sleep/shutdown not triggered |
| F-07 | MV3/native host/user IPC | Real interception/fallback; production policy/store installation remain external |
| F-07 recovery | Source-page action, trusted recovery page, ten-minute task token/durable receipt | Real Chromium/Firefox default/container Cookie recovery, same ID/path/full hash/no duplicate; cancellation/process stages also use fixtures; no private/partitioned Cookie or POST replay |
| F-08 | Qt windows/details/settings/tray | Actual control flows/native screenshots; multi-DPI/screens separate |
| F-09 | Batch/resources/project coordinator/atomic manifest/content handling/no-replace publish/Qt/CLI | Bounded public page/style/resource work, explicit start, origin/type limits, pause/restart, offline navigation, manual update/explicit finite full sync; app-open only, pause/failure disables cycles |
| F-10 | Independent inspection/private process/shared adapter and native live engine | Actual MP4/HLS/DASH IDs/containers/audio merge; public/explicit-origin login with authenticated HTTP/SOCKS5, guarded local processing, redownload on resume. TS/AES-128/ranges, optional local fMP4/aligned audio/discontinuities, complete low-latency fallback, HTTP-FLV, clear fMP4 DASH, classic RTMP(S) and supported TCP RTSP(S); live resumes afresh |
| F-11 (partial) | Optional parser/component management and selected-site qualification | [Measured resources/routes/tools](../testing/site-compatibility.md), missing/broken tools and actual output mismatch diagnosed; no universal extraction or general plugin ABI |
| F-12 | URL/request refresh/identity checks | Durable URL futures and explicit menu feedback; failed saves preserve memory/database; ED2K identity remains fixed. Changed URLs cannot mix resource versions; refreshed credentials remain process-local |
| F-13 | SHA/same-volume publication/error state | Bad ranges/digests never publish; no overwrite; full disk-failure environments separate |
| F-14 | Bilingual UI/install/uninstall/offline recovery/rollback/migrations | Upgrade backups; smoke removes development PATH; rollback covers files only; clean systems separate |
| F-15 (partial) | FTP/FTPS files and bounded recursive MLSD directory review | Local nested/TLS/cancellation/safe-path cases; no legacy LIST, empty-directory replication or atomic whole-tree publication |
| F-17 (partial) | Independent BT/unified tasks/selection/seeding/isolated TCP proxies | Local v1/v2/hybrid/magnets/tracker-only metadata/resume/rate-limited seeding, task-level Tracker lists/subscriptions and ratio/time policies; mirrors/remote control/plugins/BT HTTPS/UDP proxies missing |
| F-16 (partial) | Firefox 150+ temporary extension/panel/native bridge | Real local browser flows; signatures/production policy external |
| F-18 (partial) | Linux native build/adapters/local package; macOS native build/adapters/core CI | [Linux](../testing/linux-acceptance.md): Ubuntu 26.04 x64 and kernel 6.9+ scope only, not all systems/headless service. [macOS](../testing/macos-acceptance.md) macOS 15 arm64/x86_64 native core CI passes; manual visual/deployment/optional-tool and release qualification remain |

## Context increments

Native credential storage, actor-owned contexts, and v2 broker composition are separate foundations. One coordinator owns identity/deduplication/route snapshots/source grants/revocation; ordinary interfaces expose only current-context summaries. Existing extensions remain v1 standalone clients. Real Qt/native regressions cover vault save/forget, profile management/filtering/creation/rebind/revoke/reactivate/import retry. Successful revocation clears durable references; failures are retryable. Browser-project issuance, multi-DPI, and clean-system acceptance remain separate.


## Standalone development priorities

Fingerprint-browser integration is deferred by the maintainer. Existing browser interfaces stay available, but current development first completes independent desktop/CLI workflows. Online discovery, signing and formal distribution are also deferred. The priorities below are a backlog, not claims that every item is implemented or already a confirmed defect.

| Order | Work | Acceptance before completion |
|---|---|---|
| 1 | Qualify the existing native cohort | Matching-source full Windows/Linux/both-macOS CI; frozen runtime preflight followed by renewed eight-hour acceptance, exact bytes/hashes and owned cleanup. Include explicit direct/proxy route cases; short/loopback checks do not qualify every public source. The retained failed soak remains failed. |
| 2 | Finish daily standalone interaction | Batch review, per-request settings, partial-save retry, clipboard/drop and URL receipts now have real Qt/service/store checks. Independently inspect large queues, actionable task diagnostics, keyboard access and native high-DPI/narrow-window behavior before declaring remaining defects or adding UI changes. |
| 3 | Qualify manifest and mirror profiles | Bounded Metalink v4/v3 review, anonymous HTTP(S) parallel mirror ranges and SHA-256-verified source-specific fallback are implemented. Exact-commit multi-platform CI and broader public qualification remain separate. Authentication/signature/P2P mirror profiles remain outside scope. |
| 4 | Extend P2P only with explicit engine contracts | Full Kad hosting/publishing, low-ID callbacks, ED2K upload/encryption/IPv6 and BT HTTPS/UDP proxy support remain separate designs. Require deterministic peer fixtures, isolation, pause/restart and file integrity; a recognized URL alone is insufficient. |
| 5 | Expand recording/site compatibility selectively | Classic native RTMP(S), supported TCP RTSP(S) and clear fMP4 DASH are implemented within explicit profiles. UDP/SRTP/HEVC and advanced DASH/HLS variants remain separate; require bounded source/failure acceptance before broadening. Maintain explicit tested site/tool combinations rather than promising universal extraction. |

Architecture, migrations and output protection evolve through focused verified commits on `master`. Keep existing engines independent and use the shared task coordinator; feature additions cannot substitute for repairing or qualifying existing paths.

## Metalink and verified HTTP mirrors

Standalone desktop/CLI tasks support bounded Metalink v4/v3 import and manual HTTP(S) alternatives, parallel Range assembly for eligible sources and ordered single-source fallback. Files require SHA-256; optional exact sizes and whole-file hashes precede scan/publication. Existing paused batch receipts, queues, persistence, selected proxies and native controls remain authoritative. Browser/context/project mirrors, publisher signatures and HTTP header discovery remain outside scope. Browser setup now includes current-user Chromium registration, explicit store-ID allowlists, Linux/macOS host setup with restoration, and deterministic unsigned store/review-source packages. Store approval, signed-copy installation and each browser brand's actual-machine acceptance remain separate. See [support bounds](support-matrix.md#metalink-and-mirror-scope) and [browser setup](../../browser_extension/README.md).

## Clear fMP4 DASH live

Native live tasks add MPD refresh/addressing and stable aligned audio/video, with local-only MP4 packaging and schema 24 persistence. Qt, CLI and v2 interchange retain mode 2. See [DASH limits](support-matrix.md#dash-live-recording); recognized `.mpd` URLs alone do not qualify arbitrary DASH/DRM/low-latency or multi-period profiles.

Native RTMP/RTMPS classic AVC/AAC/MP3 recordings retain the shared task engine; see the support matrix for explicit protocol/codec/trust limits and current acceptance for actual validation.

Native RTSP/RTSPS supports explicit TCP camera profiles (H264/AAC-LC/G711), private source authentication, synchronized complete units and common task controls; unsupported codec/clock/transport profiles remain explicit in the support matrix.
