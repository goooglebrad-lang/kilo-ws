# HTTP/JSON API Contract

Two separate host listeners expose the real backend APIs. Both are fixed-route
HTTP/1.1, strict on bodies/headers, with bounded buffers. Mutations return
operation state; malformed input returns `400 {"error":"bad_request"}`; unknown
routes return `404 {"error":"not_found"}`. SSE is chunked `text/event-stream`.

### HTTP boundary (GP-05 increment) (UI-T-004)

Both browser UIs use relative URLs on their own HTTP listener. No wildcard CORS
or `file://` mutation access is supported. POST and OPTIONS reject foreign/null
Origin or `Sec-Fetch-Site: cross-site` with 403 before routing; a supplied Origin
must use the listener's current plaintext `http://` scheme and exact Host
authority (case-insensitive, including port). The host server additionally enforces
its configured host allowlist and actual listener port. Session-token enforcement,
authentication and target-transport qualification remain GP-26 work.

Nonempty POST bodies require `application/json` or `application/octet-stream`
(media parameters permitted); other media types return 415. Existing bodyless
commands may omit Content-Type. Origin-less non-browser clients remain supported.
Duplicate security/framing headers, malformed/overflowed Content-Length,
request Transfer-Encoding and truncated request targets are rejected with 400;
body overflow returns 413. Header count/aggregate byte limits return 431. These
framing/media rejections have plain-text reason bodies. Host-access denials return
403 JSON with `layer:"transport"`, an explicit reason and
`mutation_dispatched:false`. That describes this request only, never an older
attempt's outcome. The request still has a 32 KiB host body bound.

The host allowlist defaults to `localhost` and `127.0.0.1`. A specific bind IP and
up to eight explicit trusted DNS/IPv4 names can be added. Host names are bounded,
ASCII/case-normalized and reject ports, wildcards, userinfo and ambiguous numeric
aliases. Explicit Host ports must match the listener. Bare Host names remain a
compatibility option only for native requests without Origin/Fetch-Metadata
(or the actual default port 80). Forwarded-Host headers are not trusted.

API reads, mutations and OPTIONS reject foreign/null/wrong-scheme origins and
cross-site/same-site/unknown fetch-site metadata; `same-origin` and `none` are
supported. Origin-less native clients remain supported with a trusted Host.
Public static GET navigation may originate elsewhere, but Host policy still
applies. The optional shared HTTP guard runs before body handling or routing;
the host ingress still frames requests with its existing deadlines/bounds.
This is browser containment, not authentication or Internet safety. The
supported deployment is explicitly local/loopback/LAN-only with no account
authentication, session cookies, CSRF token or TLS; the UI states this and
loopback/Origin/passwordless AP is never authentication. Do not expose the
listener to the Internet. Non-browser
clients can forge headers. No TLS/proxy trust or new watering permission is implied.

Retained START metadata now persists a versioned in-flight/ambiguity marker before
dispatch. A lost response or reload during flight remains ambiguous through later
transport and actor refusals. Only a recognized actor rejection with no earlier
ambiguous attempt or known admission may permit an explicit new request. Legacy rejection metadata
is not silently trusted. Same-key retry or qualified readback must resolve the
intent; matching authority/key/zone/revision can bind a previously lost operation
ID, without issuing another START. Missing/mismatched evidence stays blocked.
This neither guarantees cross-tab transactions nor adds audited reconciliation,
automatic enable or permission to discard an unconfirmed attempt.

`irr_http_sse_send` accepts explicit bounded event/data spans, returns failure
instead of dropping oversized content, uses hexadecimal chunk lengths, and
normalizes multiline data into separate SSE `data:` fields. Chunk boundaries do
not delimit SSE events. The first header/body/chunk transport failure is latched
on the response: later writes, terminal chunks and SSE events are suppressed;
serving returns failure. Invalid event arguments do not poison healthy transport.
The host event feed is a one-shot full snapshot, not an ordered event journal.
Event sequence/backlog/replay guarantees remain GP-26 work.

### Portable admission gate (GP-09/GP-11/GP-18 component) (SYS-T-003)

The CCU C++ owner requires explicit commissioned `bindZone(stable_zone_id,
destination, pc_serial, vc_serial, outlet)` before durable admission. Device
discovery/arming does not supply that map. Requests must match it; replacements
preserve the stable ID but retire the old logical identity and cannot retarget
already admitted work. The typed effective-config/CAS publisher is connected to
the launched host through the owner routes below; complete target adapters and
arbitrary legacy migration remain separate work.

`irr_operation_store_admit` accepts an owner-resolved admission envelope, not a
bare operation request. V4 ADMIT extends the retained V1/V2 evidence with a nonzero
128-bit client key and explicit derived-window semantics. Matching retained keys
return the original operation, not a second dispatch; a different intent conflicts.
V5 ADMIT additionally commits an actual shared-ledger reservation and profile
identity atomically with the operation. Qualified normal-irrigation terminals
settle that ledger; unknown exposure fences it. Policy checkpoints record local
moisture debits and scheduler claims through the same writer, but are not complete
clean-run or compaction-adoption checkpoints.
Consumers of the changed C structs/API must rebuild; no external binary ABI is
promised. V1 journal evidence remains recoverable without fabricated targets.

Terminal v3 records whether a result was produced during unclean recovery. A
known FAILED/CANCELLED result does not itself clear that condition. Readable
storage and safe-to-actuate readiness are separate: the C bridge exposes
`irr_ccu_runtime_recovery_required`, and derived RECOVERY boot check 5 cannot be
overridden by an acknowledgement. Safety completion remains available while
ordinary admission is blocked. No audited unknown-water recovery-clear endpoint
exists; the explicit idle-only recovery checkpoint below cannot clear that latch.

This protection requires retained journal evidence. The product owner now
requires an independent identity input and matching first-record marker, as
described below. Known retained targets
now schedule bounded boot STOP/CLOSE intents before ordinary readiness; unbound
or evicted targets are not guessed. Attempts do not clear uncertainty or qualify
physical recovery, and erasing state is not an authorized recovery operation.

`commandRequest()` and the C order preserve the old operation ID/outlet during
recovery, with zero new permit. `recoveryCommandsPending()` reports pending
attempts only, not physical recovery success. The owner-thread
`irr_ccu_runtime_note_recovery_status` port correlates replies for any pending
target; identity-less live Feedback is not accepted as recovery evidence. Target VC messages use
this port, but unsolicited target PC status stays disabled until qualified
single-master transaction/freshness handling exists. Hardware/session/send
completion and full-journal target projection remain open.

### Required journal identity (GP-11 component)

`configureStorageIdentity` / `irr_ccu_runtime_configure_storage_identity` accepts
exactly 16 opaque nonempty/nonerased bytes from trusted durable provisioning
outside the replaceable journal. No product default or journal-derived expected
identifier is supplied. The configured identity cannot change within that owner.
Runtime/coordinator instances cannot copy/move, and an attached coordinator
cannot detach or replace its store with bare/volatile state.

`configureOperationStore` now requires the matching IDENTITY first record.
Missing, foreign, malformed, duplicate or late markers fail closed without
initializing/reformatting storage. Low-level bare recovery is diagnostic/codec
compatibility only, not a product control fallback. Legacy journals without a
marker therefore need a separately authorized non-destructive migration, not
automatic adoption or a fabricated identity.

`irr_operation_store_provision_empty` is an explicit commissioning primitive for
a fully erased fresh/quiescent region after the authority has independently
provisioned a fresh unique identifier. It refuses existing/torn evidence and
does not expose a reset/recovery-clear endpoint. Generic append may prepare its
already-verified blank bytes. Failed provisioning can have persisted a complete
marker: recover and verify, never assume failure means the region is still empty.

This is not authentication or rollback protection. A real authority loader,
same-identity generation/high-water, complete run checkpoint/resume and physical
commissioning remain required. No hardware identifier is generated or installed
by these changes; absent authority keeps the product runtime unavailable.

### Explicit run authority (GP-11 component)

`beginControlRun` / `irr_ccu_runtime_begin_control_run` is explicit first-run
intent, not automatic startup recovery. It can publish a BOOT_RUN_GUARD only on
a verified provisioned identity-only journal. Sync/readback must succeed before
ordinary admission. It does not assert hardware readiness; derived RUN_GUARD
check 6 and the other checks still gate dispatch. Guard sequence is not an
operation ID, cryptographic credential or wire-session nonce.

`irr_ccu_runtime_control_suspended` is distinct from readable storage and physical
uncertainty. A recovered unclosed run remains suspended even if every operation
finished successfully. PASS, replay, idle re-verification, repaired I/O, matching
handles or changed backing/context/size cannot restore authority. Internal safety
quiescence and first platform reset evidence do not equal operator ABORT; an
existing claim or explicit ABORT/reset revokes future ordinary admission.

ABORT_ALL revokes in RAM before cancellation I/O; the previously durable open
guard preserves cold suspension. Read-only diagnostics, reconciliation and
recovery STOP/isolation remain available. Qualified clean checkpoints are now
available through the typed owner endpoints described below; unclean work never resumes.
Other authorities/standalone, UI approval of the conservative policy, same-ID
rollback/high-water and real hardware qualification remain open.

### Master Transport Limits

The current master runtime has a finite 65,535-token fresh-sequence context.
Sequence allocation never wraps or publishes zero; uncertain partial TX consumes
its token. Exhaustion/zero session and malformed receive-count contracts fail
closed. The last outstanding valid reply can complete, but subsequent work faults
instead of reusing an old token. No API reset, automatic re-session or receiver
deduplication guarantee is implied. Exact retransmission is a caller-owned wire
primitive, not a fresh allocation or permission to repeat watering.

Master and service polling bound one-byte read attempts and preserve partial
parsing across budgets. These are software work bounds, not physical idle or
stop-time qualification. Fatal producer faults revoke the run before returning
to HTTP, even when discovered by the command produced in that same owner step.
Loss of bus communication cannot count as terminal or hydraulic evidence.
Qualified persistent session handover remains a deployment/long-run gate.

### Recent Owner Operation History

`GET /api/v1/operations/history` captures a read-only recent projection; optional
canonical `offset=0` is equivalent. Responses contain at most four records in
descending operation-ID order, `authority`, a 64-character lowercase hex
`generation`, `total_projected`, `offset`, nullable `next_offset` and string
`retained_highwater_id`. Continuations require offset and the previous generation.
Optional filters are `zone_id` (nonzero decimal), `trigger` (0..5), `outcome`
(0..4), and half-open `start`/`end` on the recorded `accepted_us`. Unknown,
duplicate, empty, signed, fractional or out-of-range parameters, and an inverted
range, fail as typed `invalid_query` before owner access. A filtered response
adds `filtered`, `filters`, `range` (with
`time_basis:"per_operation_monotonic_us_not_utc"`, `utc:false`) and bounded
`scan` limits; the filtered empty result is still 200 with `entries:[]`, distinct
from 503, and never means complete history. Unknown/duplicate parameters, bodies,
noncanonical offsets and malformed tokens fail before owner access. Changed projection/identity returns 409
`snapshot_changed`; unavailable evidence returns 503, not legacy logs or empty
successful results.

The digest covers identity and canonical projected records, not native padding
or unrelated journal traffic. It is continuity evidence, not authentication or
rollback protection. Fixed result slots do not enumerate every record retained
in the journal. Responses always state `coverage: "recent_owner_projection"` and
`complete_history: false`. Retained high-water is not complete allocation history.

Records separate requested/reserved, recorded common-meter, estimated destination
and uncertain volumes. Unknown remains null and known zero remains zero. IDs and
quantities are exact decimal strings; records are not admission acknowledgements.
Operation-local monotonic timestamps are not civil dates or comparable calendar
times across cold boots. Common-meter readings are not per-plant receipts.

Recent rows, typed retained-ID views and browser CSV/JSON exports preserve
`rejection` (integer 0..12), `isolation_quality` (integer 0..3) and
`effective_revision` (canonical uint32 decimal string, including `"0"`). The browser
rejects missing, malformed or out-of-range evidence instead of supplying defaults.
Isolation values mean no evidence, electrical, hydraulic and mechanical respectively;
they describe recorded evidence, not current permission or a live safety guarantee.
Electrical evidence does not establish hydraulic isolation or mechanical closure.

`/budget` also publishes available owner `authority`, or null. The history screen
requires matching provenance before showing the separate current ledger. It never
sums recent rows into lifetime usage, calls conservative charge measured
consumption or converts unknown inventory to zero. Changed/invalid pages discard
old rows and require refresh; late responses cannot replace a newer view.
Explicitly unattached legacy history remains supported, never as owner-error fallback.

The product browser can prepare CSV/JSON from this exact displayed snapshot. It
re-reads every page with the displayed generation, checks authority, high-water,
total, descending IDs and canonical fields across pages, and offers a download
only after all records validate. The current projection/export bound is eight
records, two pages; this does not scan the full journal or pause watering. A 409,
failed/invalid page, refresh or route disposal discards incomplete output. Requests
have five-second deadlines and cancellation; prepared object URLs are revoked on
replacement/refresh/disposal. Download is an explicit link, not an automatic POST.

Export schema is `irr.owner.recent-operations.export.v1`. JSON carries metadata
and an `entries` array; decimal IDs/quantities/times remain strings and unknowns
remain null. CSV has quoted two-column metadata rows prefixed `# `, a blank row,
then the operation-column header and records; unknown cells are empty. Metadata
always identifies owner authority/generation/high-water, recent/incomplete coverage,
projected/exported counts, uL units, per-operation monotonic (not UTC) time, and
shared-meter (not destination receipt) scope. Known zero is distinct from unknown.
Metadata also declares `isolation_scope:"recorded_evidence_not_live_safety_guarantee"`
and `electrical_evidence_scope:"not_hydraulic_isolation_or_mechanical_closure"`.
Import wide CSV integers as text; JSON is preferable for preserving string types.
The separately observed current ledger is not embedded as a snapshot total. Its
in-flight read cannot be left permanently loading by preparing an export.

### Typed Retained Operation Lookup

`GET /api/v1/operations?id=N` accepts one canonical nonzero uint64 decimal ID and
no body. The configured owner now forwards the exact retained-store lookup status,
including a full retained-journal scan beyond the RAM view. Only typed NOT_FOUND
is HTTP404 `not_retained`; storage/corruption/identity failures are HTTP503
`storage_failure`, `corrupt_storage`, `identity_unavailable` or `lookup_unavailable`.
Unknown, suspended or otherwise unavailable evidence is never converted to absence
or zero delivery. The optional typed `get_status` callback preserves old boolean
source compatibility: boolean success is `legacy_unspecified`, boolean failure is
503, not a proof of absence. `/operations/authority` advertises `retained_lookup`
only for the typed contract. Unavailable/zero identity is never fabricated.

Typed success adds `read_only:true`, `permission:false`, `complete_history:false`,
`lookup_scope:"retained_journal"`, trigger and exact nullable monotonic timestamp
strings with `time_basis:"per_operation_monotonic_us_not_utc"`. Existing owner/key/
revision/requested/reserved/observed-volume fields remain exact. Actual-start times
stay null when unavailable; no UTC date, live execution or destination receipt is
inferred. A journal read may detect corruption and fence the owner as existing
safety requires; it never repairs the journal or performs a control request.

The History page has a separate explicit ID lookup, not another recent page or a
multi-operation queue manager. It verifies typed capability and the same nonzero
owner identity before and after the read, rejects mismatched IDs/metadata/wide
values, and preserves unknowns. Even a 404 requires post-read identity validation.
Each full-body request is deadline-bounded; input change/refresh/disposal cancels
old work, and hidden acquisition cannot start follow-up reads or publish a result.
Export and lookup use independent generations: neither changes the other's rows,
coverage, file or control intent. Failed reads remain unavailable, never absence.
Verified absence means only not found in this validated retained image at that
observation, not that an operation never existed. Readable historical outcomes can
still be inspected while new admission is inhibited. This is not a full archive
browse index, unlimited retention, physical-source proof or reboot authority.

Diagnostics now offers the same retained-ID evidence through an explicit form
submission only. It performs GET authority, GET record, GET authority, requiring
typed lookup capability and the same nonzero identity even for absence. It shares
History's strict validator and renderer, including rejection, isolation quality
and effective revision. Only a typed 404 `not_retained` with boolean `ready` and
`durable` metadata is absence; 503, malformed errors and failed reads are unknown.
Each full-body read has a three-second deadline. Input edits, superseding lookup,
owner/zone refresh, hiding, reload and disposal invalidate old results and prevent
follow-up reads. Available owner discovery is required, not admission readiness.
Loading, refreshing or reconnecting never automatically queries an operation ID;
historical results neither alter readiness nor submit mutations or recovery.

### Content-Pinned Scalar History Pages

`GET /api/v1/history/pages` is a separate schema-1 read-only JSON contract;
legacy history routes and qualified export are unchanged. Optional selectors are
`source=hot|sd` (default SD when ready, otherwise hot),
`channel=any|telemetry|event|checkrun|watering` (default any), canonical signed-int64
`start`/`end` UTC epoch seconds (half-open, `start < end` when both supplied), and
canonical `limit=1..32` (default 16). Continuations require both `snapshot` (exactly
64 lowercase hex characters) and canonical uint32 `cursor`, including zero;
neither may appear alone. Unknown, duplicate, empty, noncanonical or encoded
selector spellings are rejected. Keep source/channel/range fixed across pages.

The cursor counts matching readable samples in retained physical ring order,
not timestamps or physical slot offsets. `cursor == matching_count` is an empty
terminal page; larger cursors return 400 `invalid_cursor`. Limit is not part of
the digest and may change between pages. Source/filter/content changes return
409 `snapshot_changed`; unavailable selected media returns 503
`history_unavailable`, never fallback to another source.

The stateless SHA-256 token covers canonical source/range/channel selectors, ring
metadata and the read status and decoded logical contents of every physical slot,
including nonmatching samples and recovered holes. Two O(capacity) scans per page
must agree, including with a supplied token, before any response is emitted.
The first scan's bounded page is then serialized; it is not rescanned during
output. This is logical continuity, not byte-media authentication, writer locking,
full history or low-latency target qualification (the SD region is about 3.4 MiB).

Responses expose `snapshot_basis:"sha256_logical_projection_not_media_authentication"`,
`source_policy:"selected_source_not_merged"`, string `cursor`/nullable
`next_cursor`, numeric `limit`, `page_complete`, channel and nullable string range
bounds. Entries retain numeric `seq`, `channel_id`, signed scalar `value`, `flags`,
string `ts_epoch`, channel label and explicit `time_valid`/`sample_valid` flags.
Invalid samples remain visible; unknown-time samples are included only without
range bounds. `unit:null`, `owner_ledger:false` and `per_zone:false` prohibit
relabeling these legacy scalars as typed owner usage or destination receipts.
Coverage includes reported retained count, capacity, evictions, recorded gaps,
readable/unreadable/empty slots, unknown-time/invalid counts, matching/returned
counts and unknown-time policy. Scan counters describe the full selected source;
`returned_count` describes this page. `scan_complete:true` and terminal
`page_complete:true` never override
`coverage.complete:false` or `qualification:"retained_only"`.

### Live Delivery FIFO And Queued-Only Cancellation

`GET /api/v1/operations/queue` accepts no query or body. It returns a pure
owner-thread copy with `source:"owner"`, `read_only:true`, `permission:false`,
nullable `active` (position 0) and `waiting` in current logical FIFO order
(positions 1..N). Reads never tick, expire, dispatch, reserve, write or repair.
An overdue row can remain visible until the owner advances. This is not recent
history, a retained queue-position field or an admission/physical-health promise.
Unavailable identity/store/source returns 503 `queue_unavailable`, never empty success.

Metadata includes authority, run token, boot ID, effective revision, clock generation,
observation instant, observed fixed offset and separate store/run/recovery flags.
`waiting_capacity` and `durable_live_capacity` are both 4, but the latter bounds
active plus waiting durable operations, not four extra waiting slots. Counts remain
separate. Entries preserve exact string IDs, requested uL, effective revision and
original `deadline_us`, `not_before_us`, `window_close_us`, `civil_open_epoch_s`
and `civil_close_epoch_s`; absent bounds are null. Civil epoch zero can be present.

`time_basis:"live_owner_run_monotonic_us_not_utc"` scopes monotonic bounds to
this live run; `civil_time_basis:"original_local_calendar_epoch_s_not_utc"`
labels original local-calendar components, not UTC or a conversion using today's
offset. `clock_valid` is separate from `monotonic_valid`. Qualified
`deadline_reached` and `remaining_at_observation_us` mean only `now >= deadline`
and `max(0, deadline-now)` at `observed_at_us`, not a running browser countdown,
lease or guaranteed start window. Invalid/reset time domains yield null observation
and comparison evidence while preserving original bounds; reset cannot relabel them.

`POST /api/v1/operations/cancel-queued` accepts exactly
`{"authority":"<32 lowercase hex characters>","id":"<canonical nonzero uint64>"}`
with no query. Unknown/duplicate fields, numeric IDs and malformed values are 400.
On the owner thread it independently replays retained media into bounded workspace,
checks identity/tail/run/ID/ledger continuity and current undispatched waiting
membership, then commits the existing terminal/reservation release before removal.
Survivor FIFO order is preserved and reservation credit occurs once. Authority is
continuity evidence, not authentication or a client-supplied permission proof.

HTTP200 echoes authority/ID with `queued_cancellation:"committed"` and
`physical_isolation_confirmed:false`. HTTP409 `not_queued` includes a row that
became active or already terminal; `owner_changed` means continuity mismatch.
Neither falls back to active STOP or affects a different operation. HTTP503
`cancel_unavailable` reports unavailable validation; `cancel_commit_unknown`
means terminal persistence is ambiguous, not proof of no write. The existing
storage fence retains conservative accounting and the active safety-stop path.
This is not hydraulic isolation, recovery-clear, resume or automatic rearm.

The Watering view shows active and FIFO rows with original evidence, not a local
countdown. Reads have three-second full-body deadlines and a 6144-byte bound;
observations expire after five seconds and require fresh owner live transport.
Repeated/regressing source times cannot renew stale evidence. Hidden/disposed views
cancel acquisition; changed authority/run/boot or stable intent invalidates queued-cancel review.
Advancing owner observations can restore freshness after long visibility/connection
gaps; observation-only remaining-time changes preserve unchanged intent review and
acknowledgement. Cancellation requires explicit acknowledgement via an initially unchecked checkbox for that intent;
it never delays the separate immediate STOP/ABORT controls. Lost/malformed outcomes
remain ambiguous, block further queued mutations in that view and trigger reads
only, never automatic POST replay, START or active-STOP fallback. Native-browser,
target HTTP/media and physical qualification remain open.

### Owner Policy And Service Views

`POST /api/v1/config/owner/validate` accepts the same strict writable
`{expected_revision,zone}` body as zone upsert, not an entire readback envelope.
Derived `moisture.dose_ul` is read-only and must be omitted from this body. It
returns `revision`, `valid`, stable first `field`/`reason`, `permission:false`,
`reservation:false`, and nullable `normalized_candidate`/`effective_dose_ul`.
Malformed/narrowing/unknown/duplicate fields are 400, stale CAS 409 and unavailable
authority 503; a structurally valid but semantically rejected draft is 200 with
`valid:false`. Normalization and semantic checks are shared with save, including
shape, scaled-dose overflow, hysteresis, binding/conflict, projection and static
profile-budget feasibility. Inspection never calls mutation preparation, flushes
policy, rebinds journals, disarms devices, reserves water or allocates an ID.
A normalized candidate/proposed ID is not a reservation or guarantee of later
save/admission. Busy/recovery/storage state can still refuse a subsequent save.

`GET /api/v1/config/owner/explain?zone_id=1&expected_revision=2` requires exactly
those canonical selectors and returns saved `zone_id`, `revision`,
`effective_revision`, `zone`, `recurrence_role`, `plant_multiplier`, exact-string
`effective_dose_ul`, `permission:false` and bounded `classifications`. The effective
dose uses the same canonical zone-to-entry projection as control, including plant
basis and configured moisture dose; live caps can further bound a release. OFF is
inactive, and moisture recurrence is eligibility-only, never forecast dose timing.
Current identity/binding/policy values are stored; effective/moisture values may be
derived; unused groups are inactive. `presence_history:"unsupported"` is explicit:
schema 1 did not preserve original explicit/omitted/default/inherited input, so no
such historical provenance is invented. Stale revision is 409, missing zone 404,
unavailable effective state 503. These reads do not arm or save anything.

The response also includes `moisture_elapsed_cap`, pinned to the requested saved
and effective revision. Its `time_basis` is `controller_local_civil`: the epoch
values encode the controller's local civil clock, not UTC or monotonic time. Any
such civil-time observation is not authoritative for the monotonic cap: clock or
offset changes can alter the apparent elapsed time without changing that cap.
The current owner returns `runtime_unavailable` for an enabled cap rather than
presenting a civil difference as the safety budget. This is read-only information,
not an admission decision, permission or a stop cause.

`cap_s` is the configured cap as a decimal string for moisture policy (including
`"0"` when disabled), and null for other policies. The remaining fields are
decimal strings when present, otherwise null:

| `status` | Meaning | `elapsed_s` | `observed_local_epoch_s` | `campaign_start_local_epoch_s` |
| --- | --- | --- | --- | --- |
| `runtime_unavailable` | No matching usable moisture runtime evidence; current owner also uses this for enabled caps and non-moisture policies | null | null | null |
| `disabled` | Matching moisture runtime has a zero cap | null | null | null |
| `clock_unavailable` | Enabled cap, but local civil clock is invalid or unavailable | null | null | null |
| `start_unknown` | Enabled cap and valid clock, but no usable campaign start | null | string | null |
| `known` | Enabled cap, valid clock and usable campaign start | string | string | string |

For `known`, `elapsed_s` is `max(observed_local_epoch_s -
campaign_start_local_epoch_s, 0)`. Inconsistent runtime evidence or a mismatch
with the saved/effective revision fails with 503 rather than returning a partial
or misleading explanation. The revision pins configuration, not the clock or
runtime observation, which can change between reads at the same revision.

The structured editor exposes separate explicit Validate draft and Explain saved
zone actions, with full-response deadlines, byte bounds and cancellation. Validation
is bound to the exact serialized draft/CAS base, including silent edits/imports;
saved explanation is bound to the selected saved zone/revision and never overwrites
unsaved work. Unknown/failed/malformed/stale results do not become valid or safe.
Revision/selection/remount/route disposal cancels stale observations; no inspection
automatically saves, arms, reserves, starts watering or previews an unsaved draft.

The product Diagnostics page inspects global and configured-zone owner readiness
using the existing pure `/control/readiness` projection. Zone pages and response
revisions are checked; a returned zone must match the selection. It displays stable
global/zone inhibitor codes and observation/revision/health flags separately from
device-reported faults and optional legacy services. Missing `degraded`, absent
fault reports, malformed/incomplete readiness or a failed optional history query
cannot imply healthy owner eligibility or hide independent owner evidence.
Reads have three-second full-body deadlines and six-second browser freshness;
repeated/regressing source observations cannot renew expired evidence. Selection,
reload and route-disposal generations reject old replies and cancel subscriptions,
timers and reads. Fresh snapshots trigger only needed visible re-reads, not mutation
retries or hidden polling. Visibility is rechecked at every read entry and after
owner/zone/readiness awaits, so hiding during acquisition cannot start follow-up
requests or publish a newly healthy observation. Read age is not proof of absolute upstream sample age.
No arm/clear/recover/resume is performed by diagnostic inspection. Full typed fleet
fault lifecycle, physical source-age and native-browser qualification remain gates.

The owner watering editor uses the existing OFF/schedule/moisture single-recurrence
schema and CAS upserts. Saving neither arms nor enables control. Drafts remain
separate from acknowledged saved/effective configuration and survive refusals or
uncertain responses. Advanced JSON is optional, not the normal workflow.

`GET /api/v1/config/owner/preview?zone_id=1&expected_revision=2` requires exactly
those two canonical parameters. It returns exact string IDs/revisions,
`eligibility_only:true`, `permission:false`, policy, reason and nullable string
`occurrence_utc_epoch_s` and `window_close_utc_epoch_s`. Reasons distinguish
`occurrence_available`, `invalid_clock`, `off`, `moisture_no_scheduled_dose`,
`pending_scan` and `no_occurrence`. The owner clock/offset and claim/watermark-aware
scheduler govern preview; no unsaved draft, claim allocation, policy mutation,
admission promise or moisture-window-as-dose interpretation is supported.

With an owner attached, `/control` and `/events` expose owner phase, authority,
scoped reasons and eligibility completeness, not legacy mode or unconditional
ready. `eligibility_unknown` means incomplete checks without a known blocker, not
permission or a definitive inhibit. Existing pump/valve fields in `/control` are
separate registered-world observations: missing source means unknown/null, not
cached defaults; valve state is electrical-only, not mechanical/hydraulic proof.

Owner `/maintenance` is read-only and uses the same budget/profile callback as
`/budget`, preserving exact ledger inventory, reserve and uncertainty. Missing
facts remain unavailable/null; legacy maintenance inventory and LEVEL measurements
are never substituted. Wet-job capabilities are false; direct wet mutations remain
refused. Owner browser views hide unsupported raw mode/actuator and wet-job actions.
Unattached legacy views retain their previous behavior.

The control screen exposes deliberate existing clean-close/open decisions with an
explicit restart-enable choice. CLOSE is not an emergency STOP. A lost response
requires readback before another deliberate request; enable is never automatically
replayed on reconnect. Revoked/interrupted runs remain blocked. ABORT and watering's
scoped STOP remain independently accessible.

### Current Validity And Readiness

`GET /api/v1/status` reads the attached owner's current clock snapshot. The
`time_valid`, `time_source`, `time_age_us` and `time_uncertainty_us` fields reflect
holdover and persistence fencing; unavailable evidence is invalid/null, not a
cached bring-up success. The host's explicitly authorized system-time sample is
represented as a manual source, never as installed RTC/NTP qualification. Reads
do not resynchronize the clock or refresh the sample acquisition time.

`GET /api/v1/control/readiness` returns global diagnostics.
`GET /api/v1/control/readiness?zone_id=<positive uint64>` adds a selected-zone
projection. IDs and revisions are decimal strings; `observed_at_us` is the owner's
monotonic observation instant. Unknown/duplicate query parameters, noncanonical
IDs and request bodies are rejected. The response separates store/configuration,
boot/run ownership/revocation, recovery, budget, clock and selected-zone binding,
arming and reachability, with stable `code`/`scope` reasons.

This is a read-only snapshot, not an admission dry-run, reservation or authority
token. `eligibility_complete:false` and `admission_eligible:false` deliberately
avoid promising that every policy, rolling-budget, capacity or transaction check
has passed. Admission independently checks current conditions. Calendar clock
inhibits must not be applied to otherwise valid manual monotonic watering. Safety
controls and retained-key lookup/retry remain accessible while new starts are
inhibited. No GET arms a device, claims a run or clears recovery.

WC target commands now use the existing bounded transaction service through the
portable bus adapter. Feedback must match the wire tuple and operation; simulator
PC delivery feedback follows decoded PC_STATUS, not a private-core fallback.
PC_STATUS does not contain raw Hall counters. Host-model flow/session evidence
remains separate and explicit, and target hydraulic/session proof stays unavailable.
Missing target PC drivers expose unsupported sensor quality and unverified
isolation; zero meter calibration is uncommissioned and cannot admit START/RENEW.

### Node Command Results

The portable RS-485 catalog uses identified VC OPEN (operation ID, initial lease
in microseconds, maximum total duration), CLOSE (operation ID), and VC_RENEW
(operation ID, renewal sequence, permit milliseconds). Their exact payload lengths
are 24, 8 and 16 bytes. Payloadless legacy OPEN/CLOSE frames are refused by length.
The local node derives its hard deadline once; duplicate OPEN and renewal retries
cannot extend it. Expiry is checked before actuation and status handling. This is
a live-runtime replay fence, not reboot-persistent session admission.

COMMAND_RESULT carries the command type, operation ID and acceptance/refusal code.
The link response echoes the request's session and sequence. A master must match
destination, source, session, sequence, command and operation before using a
result. APPLIED or DUPLICATE means accepted, not physically completed; absent or
torn responses remain unacknowledged even if the command reached the node.
STOP_ALL is an explicit protective command, not a wildcard ordinary CLOSE/STOP.
It never enables control or clears faults. Protective stops can execute while a
previous response is backpressured, without overwriting or fabricating an ACK.

PC binding keeps eight accepted command identities in an allocation-free volatile
FIFO cache. START/STOP key on command, operation ID and validated ingress source/
session; RENEW additionally keys on renewal sequence. Exact retained wire intent
returns historical DUPLICATE without calling the core; changed retained intent is
CONFLICT. Frame sequence is response correlation, not cache identity. Old STOP or
RENEW replay cannot alter a newer operation or extend a permit/deadline. Eviction
falls back to existing core high-water/intent fences; replay does not refresh FIFO
age. Ordinary local/fault re-arm keeps history. New-boot `irr_pc_node_init` clears
it, so this is not authenticated or reboot-persistent replay protection. STOP_ALL
always reaches protection. Live operation-matched PC_STATUS remains required for
running, dose and completion evidence; cached acceptance supplies none of these.

`irr_node_set_apply_from` optionally forwards validated ingress source/session to
the PC binding on normal and protective dispatch, including TX backpressure/fault.
It runs only after the existing envelope/capacity guards; a queued response retains
its original token. Init clears the hook, and NULL retains the legacy callback.
Firmware and simulator PC wire bindings register it; VC callbacks are unchanged.

Node ingress requires master source address and nonzero session/sequence for
every request, including protective commands. Response-direction messages are
never applied as commands. Only HELLO discovery and explicit STOP_ALL may be
broadcast; OPEN, START, RENEW, scoped CLOSE/STOP, status and address assignment
must be unicast to a nonmaster node. Broadcast STOP_ALL applies without creating
a response (avoiding simultaneous protective ACKs) and cannot overwrite an older
pending response, including when TX is faulted. This is structural protocol
validation, not authentication, session freshness or collision-safe discovery.

A safe idle/OFF PC retains an identified scoped STOP as a volatile cancellation
high-water mark even before START arrives. The same/older ID cannot subsequently
start; a distinct newer ID can still be admitted by normal safety gates. An idle
STOP changes no active identity, outputs, fault, measurement or completion/stop
evidence. It does not clear uncertain STOPPED/FAULT/locked state. A mismatched
STOP never disturbs an active operation or fences an unrelated future ID. An
APPLIED cancellation means fenced, not physically stopped or successfully dosed.
The fence survives local reset, not a reboot or loss of RAM.

PC START retries with the same active ID must match original outlet, volume,
deadline and initial permit. The wire adapter compares relative durations against
the original receipt time, not the retry time or a later renewed permit. Exact
retries change no meter/deadline/permit; changed valid parameters return CONFLICT.
Renewal sequence zero is INVALID; sequences are monotonically increasing without
wrap. Same-sequence renewal requires its original duration even if both durations
would clamp to the same deadline. Exact duplicates retain the accepted expiry;
they never reactivate expired, stopped or faulted work. A sequence at UINT32_MAX
cannot obtain another fresh renewal, including through the convenience helper.
No wire payload changed and no historical node-result cache is implied.

PC requested volume must be positive and finite: zero and
`IRR_OPERATION_VOLUME_UNKNOWN` (`UINT64_MAX`) are INVALID at the wire boundary
and refused without mutation in the core, even with a zero minimum-pulse guard.
Saturated pulse-to-volume conversion is not finite evidence. During an operation
it invalidates metering, suppresses completion and takes the existing sensor-fault
stop path. Pulse-accumulator precision loss remains sticky across local reset;
re-basing a new dose cannot reconstruct lost counts. Getter/status validity cannot
be VALID with the unknown-volume sentinel. A saturated lifetime *volume* alone
does not invalidate an exactly representable relative dose.

PC/VC task clocks extend unsigned 32-bit, 1 ms tick deltas before converting to
saturating monotonic microseconds. Leases, deadlines and startup transitions keep
their elapsed-time meaning across tick rollover. The adapter is single-task owned,
starts at zero and must be sampled at least once per complete 32-bit tick period;
it does not recover multiple unobserved wraps, prove task liveness, persist time
across reboot, or qualify actual oscillator/stop latency. Firmware compilation
checks tick width and rate rather than silently assuming them.

Identity records retain their existing 16-byte format and CRC, but validation also
requires role VC=0/PC=1 and unicast address 1..254. PC/VC firmware adopts only its
expected role; invalid records retain the compile-time fallback. Invalid stores
return before erasing media. Reserved SET_ADDRESS 0/255 never mutates or rebinds
the receiver. The host builder validates roles, full-width numeric arguments,
duplicates, image capacity and offset alignment before opening an image; malformed
values cannot become valid through narrowing. This is semantic integrity, not
fleet-unique provisioning, authenticated assignment or durable session authority.

VC status separates operation ID, electrical state, fault and active lease from
mechanical-position validity. Commanded/energized state alone never proves valve
position or hydraulic isolation. The installed hardware has no added position
sensor. Target UART/transaction arbitration and persistent session authority remain
qualification gates; compile-level target changes do not claim those gates closed.

### Qualified clean checkpoints

`GET /api/v1/control/run` exposes phase, ownership, revocation, token high-water,
bound configuration digest and persisted CLOSE metadata. CLOSED is eligibility,
not continuing ownership. `POST /api/v1/control/clean-close` accepts exactly
`expected_revision` (canonical uint64 string) and `desired_enable_on_restart`
(boolean). Busy work is refused, not implicitly canceled. After qualified
quiescence and final policy flush, durable CLOSE relinquishes and freezes control.
`POST /api/v1/control/clean-open` accepts exactly `expected_revision` and
`explicit_enable` (boolean). Fresh checks and durable v2 OPEN precede ownership.
Strict parsers reject unknown/duplicate fields, including client-supplied proofs.

Responses distinguish `transition_acknowledged` from `durable_acknowledged`;
failure never asserts that no bytes reached storage. Conflicts return 409 and
storage failures 503. Revoked cold history can return storage failure while its
read-only diagnostics still report revoked. CLOSED cold budget readiness remains
false until OPEN commits its staged time rebase, without changing known inventory.

The host profile must explicitly set `clean_model_session_qualified: true` and
qualified `flow_observation` for synthetic fresh-session/quiescence evidence.
Actual samples and a fresh OS nonce are required; profile presence alone is not
evidence. Startup may automatically open only a valid desired-enabled CLOSED
checkpoint after fresh checks. Desired-disabled needs explicit enable; revoked or
unclean history remains fenced. This host model does not qualify target sessions,
wire-level observations or installed hydraulic isolation.

### Explicit Idle Crash Recovery

`POST /api/v1/control/recover` accepts exactly three canonical uint64 strings:
`expected_revision`, `expected_run_token` (nonzero), and
`expected_operation_highwater`. Unknown/duplicate fields, numeric JSON values,
client proofs and queries are rejected. The run response reports
`recovery_supported` as capability only, not current eligibility; `run.recovered`
distinguishes the durable recovery audit from an ordinary clean CLOSE.

Recovery requires an unowned, non-revoked interrupted run with exact prior guard
and high-water IDs, validated configuration and retained policy; no active/queued
operations, unresolved dispatches, unknown debits or uncertain inventory; current
clock/budget/configuration/boot checks; and fresh session-bound quiescence. It
appends a distinct versioned RECOVER record through write/sync/readback and leaves
the run CLOSED, desired-enable false, all devices disarmed and permission frozen.
A separate explicit clean OPEN with fresh checks is required. No interrupted dose
is resumed, uncertain delivery reconciled, tank refilled or ABORT/revocation cleared.

An identical retry reads the immutable committed checkpoint; it does not mint a
new proof or append another record. Storage failure is ambiguous, not proof of no
commit. Cold reopen and offline compaction preserve the audit and disabled state.
The browser requires an unchecked explicit recovery choice bound to the displayed
revision, prior token and high-water ID; it never retries or enables on reconnect.
This qualifies host/model software behavior only, not installed hydraulic evidence
or hardware power-loss/rollback resistance.

Bound-run configuration edits use a durable two-phase rebind: exact old/new
configuration bindings are committed to the operation journal before the separate
configuration write. Pending rebind fences admission. Startup restores policy and
resolves only the exact old or exact proposed configuration, then flushes policy
evidence before completing the rebind. Other configuration images remain fenced.
Idle dose/global-revision edits therefore remain supported without resetting
occurrence exclusions or stranding the run on its old digest. Pending and completed
transactions survive offline compaction. Torn/corrupt tails are not auto-repaired.
Both first-enable paths persist the full policy baseline before the first guard;
strictly validated pristine policy prefixes remain bootstrap-only across a crash,
including OFF and multizone configurations. Unknown/non-pristine evidence cannot
bootstrap authority.

### Durable Scheduled Occurrences

Scheduled identity is `(stable zone ID, local_civil_open_epoch_s)`, not an operation
ID, global config revision, UTC event ID or elapsed timer. The claim/admission
barrier checks the authoritative current window; a durable policy claim precedes
ADMIT and the existing durable dispatch barrier still precedes actuation. A crash
after a claim but before admission conservatively consumes that occurrence, never
repeats it. Invalid/backward clocks cannot grant a new window.

New 98-byte OP_POLICY v2 binds exact recurrence semantics, independently of dose
and unrelated global revision changes. Incompatible recurrence restoration fails
closed. Shipped 80-byte v1 is still decoded with its original retained digest;
because it lacks recurrence provenance, legacy scan/claim epochs migrate as
conservative exclusion barriers rather than authorizing reinterpretation. Evaluated
scheduled entries cannot be deleted/re-added to reset claims. Compaction retains
each supported codec unchanged. Routine scanning persists first evaluation and
changed exclusion evidence, not every elapsed second; claim barriers remain durable.
No catch-up, missed-schedule preference or automatic rearm was added.

### Live Snapshot Freshness

The product browser consumes full owner projections without merging legacy
`degraded:false` into owner health. Closed/suspended/revoked/inhibited states are
warnings; unavailable/incomplete eligibility is unknown, never healthy by default.
Only a validated snapshot refreshes transport freshness. Normal one-shot EOF
requests a full resnapshot after two seconds; silent streams expire after six
monotonic seconds, and a failed refresh or malformed snapshot invalidates health.
Old-connection callbacks cannot freshen newer state. Visibility/BFCache restoration
invalidates cached freshness before reconnect. These are browser transport budgets,
not sensor-age or target STOP-timing qualification.

Dashboard reading receipts have independent six-second freshness and must retain
source quality; a new SSE receipt cannot refresh old telemetry. Ordinary run
transitions require current complete owner/configuration readback, bounded read
I/O and fresh live transport. ABORT remains available when observations are stale.
ABORT, transport loss and route disposal invalidate in-flight reads so a late
response cannot restore permission. Reconnection performs reads only: no START,
recovery, OPEN, enable or unresolved command is replayed automatically.

Calendar-bound operations require current authoritative local epoch seconds at
hydraulic start as well as their original monotonic bound. Clock corrections
cannot extend queued permission; unavailable calendar authority does not grant
a start. Already-delivering stop/isolation paths and bounded manual work remain
available when guard/authority gates permit. The launched host uses the shared
owner for typed configuration, keyed operations and the water ledger; overlapping
legacy writers are refused. This does not qualify every legacy route or hardware.

## 1. WC product API — `sim_wc_server` (default port 8080) (WC-T-011)

Backed by the real S12–S16 primitives (`check_run_c_api`, `query`, `update`).
When the host bridge is active (the merged `sim_wc_server`), `pump` and `valves`
are projected from actual simulated PC output pins, not initial fixture hints.
Product RUN/OPEN bypasses are refused; STOP/close requests use the same owner.
The projected field mapping is in §2.

### Status / devices (UI-F-002)

- `GET /api/v1/status` → `{"ok":true,"state":"ready","time_valid":true,"degraded":false}`
- `GET /api/v1/devices` → with the host bridge active:
  `{"devices":[{"id":"pc","serial":"PC-0001","online":true}, ...],
   "found":{"pc":N,"vc":M}}` (real discovered PCs/VCs; `online` is never fabricated).
  Without a source the unchanged stub
  `{"devices":[{"id":"ccu","online":true},{"id":"pc","online":true},
   {"id":"vc","online":true},{"id":"psu","online":true}]}` is returned.
  The response has no explicit source-availability or observation-freshness
  field, so its `online` values alone cannot qualify current device observations.
- `GET /api/v1/network` → `{"bus":"ok|degraded|fault","pc_count":N,"vc_count":M,
   "pcs":[{"id","serial","online","address"},...],
   "vcs":[{"id","serial","line","online","open","address"},...]}`.
  `bus` = `fault` when the WC `rs485` fault is set, else `degraded` when any
  node is offline, else `ok`. Without a source the stub
  `{"bus":"fault","pc_count":0,"vc_count":0,"pcs":[],"vcs":[]}` is returned.

### Telemetry / control (UI-F-002)

Reads are `GET`; all mutations are `POST` (the router matches exact
method+path pairs and accepts only `GET, POST, OPTIONS`, so there is no
`PUT`/`DELETE` and identifiers ride in the JSON body or query string, never in
the path).

- `GET /api/v1/telemetry/current` →
  `{"uptime_s":<n>,"battery_pct":<n|null>,"flow_ml_min":<n|null>,
   "capacity_pct":<n|null>,"capacity_ml":<n|null>,"water_ml":<n|null>,
   "valid":{"battery":bool,"flow":bool,"capacity":bool}}`.
   Any reading the host cannot report is `null` (never a fabricated `0`).
- `GET /api/v1/telemetry/devices` → per-VC sensor snapshot:
  `{"devices":[{"serial":"VC-0001","pc":1,"line":1,"online":true,
   "light_lux":<n|null>,"temp_mc":<n|null>,"moisture_pct":<n|null>,
   "pressure_pa":<n|null>,
   "valid":{"light":bool,"temp":bool,"moisture":bool,"pressure":bool}}, ...]}`.
  Without a source the stub `{"devices":[]}` is returned.
  On the supported simulator host path, both nested and flattened VC snapshot
  forms suppress model pressure: `pressure_pa` is zero internally with validity
  false (HTTP telemetry renders null), and VC pressure-sensor fault is false.
  Fixed VC hardware has no pressure sensor. Supported PC pressure remains a
  separate observation; this does not qualify target sensing or physical calibration.
- `GET /api/v1/telemetry/catalog[?end=<s>]` → schema-1 typed catalog:
  `{"schema":1,"value_model":"legacy_signed_scalar_with_typed_identity",
   "bounds":{"basis":"utc_epoch_s","start_inclusive":true,"end_exclusive":true},
   "end_anchor":{"kind":"caller_supplied|retained_latest|unknown","epoch":<n|null>,
   "channel":"any","end_exclusive":true},"ranges":[…],"buckets":{…},
   "devices_status":"supported|unsupported","devices":[…],"parameters":[…],
   "coverage":{…},"unsupported":[…]}`.
  `parameters[]` carries a unique `quantity` per parameter (for example
  `battery_state_of_charge`, `tank_fill_fraction`, `soil_moisture_fraction`),
  `canonical_unit`, `interchangeable:false`, an empty `compatible_with` list,
  `conversion`, `calibration`, and `measurement`. A shared unit such as percent
  is never a compatibility claim. `devices[]` lists topology PCs/VCs as
  `online` plus `lifecycle:"online|offline"` and `retired:null`; the host
  topology projection has no retired flag, so `unsupported:["retired_identity"]`
  is explicit rather than inferred. `ranges[]` declares rolling ranges computed
  from the end anchor and calendar ranges as `supported:false` with a reason.
  `coverage` is the hot-ring retained-window evidence, always
  `complete:false`; `ring_exhausted:true` means prior samples were evicted.
  `buckets` bounds scalar (16) and sensor (64) output. Calibration revisions are
  `unsupported` because the retained scalar store carries none.
- `GET /api/v1/control` →
  `{"mode":"auto|slave|test","pump":{"running":bool,"available":bool},
   "valves":[{"id":<n>,"open":bool,"available":bool}]}`.
- `POST /api/v1/control/mode` — body `{"mode":"auto|slave|test"}` → `200 {"mode":"…"}`
  or `400`.
- `POST /api/v1/control/pump` — body `{"run":bool}` → `200 {"running":bool}` or `400`.
- `POST /api/v1/control/valves` — body `{"id":<n>,"open":bool}` → `200 {"id":<n>,"open":bool}`;
  `400` malformed; `404 {"error":"not_found"}` for an unknown valve id.

### Configuration (UI-F-004)

- `GET /api/v1/config/watering` →
  `{"mode":"maintenance|portion","humidity_target_pct":<n>,"portion_ml":<n>}`.
- `POST /api/v1/config/watering` — accepts any subset of
  `{mode,humidity_target_pct,portion_ml}`; missing keys keep their value.
  Validation: `humidity_target_pct` 0..100, `portion_ml` > 0 → `200` full object or `400`.
- `GET /api/v1/config/schedule` →
  `{"period":"night|day|allday","start_time":"HH:MM","frequency_times":<n>,
   "frequency_per_days":<n>}`.
- `POST /api/v1/config/schedule` — accepts any subset of
  `{period,start_time,frequency_times,frequency_per_days}`. Validation: `period`
  token; `start_time` exactly `HH:MM` (0..23/0..59); `frequency_times`/`frequency_per_days`
  ≥ 1 → `200` full object or `400`.
- `GET /api/v1/config/lanes` →
  `{"lanes":[{"id":<n>,"valve":"V01"..,"volume_ml":<n>,"time":"HH:MM","status":"ok|partial|full"}]}`.
  With the host bridge active, lanes are derived one per discovered network
  (read-only); without a source the WC-local stub lanes are returned.
- `POST /api/v1/config/lanes` — body `{"id":<n>,"volume_ml":<n>,"time":"HH:MM"}`; `id` is
  required; `volume_ml` > 0 and `time` parse per `HH:MM` → `200` updated lane, `400`
  malformed, `404` unknown lane id.
- `GET /api/v1/config/zones` → network/VC tree plus the per-zone irrigation
  config. With the host bridge active the WC runs an RS-485 discovery search over
  the single simulated bus (all PCs + VCs, role-aware) and reports:
  `{"configured":true,"zones":[{"id":<line 1..4>,
  "vcs":[{"id":<n>,"serial":"VC-%04d","online":bool,"open":bool},…]},…],
  "irrigation":[{kind:"vc"|"line",vc_serial|pc_id+line_id,irrigation_mode:
  "volume"|"moisture",volume_ml,target_moisture_pct,max_duration_s,
  schedule:{period,start_time,weekday_mask,interval_days,interval_basis}},…]}`.
  `open` is the real VC valve state driven by OPEN/CLOSE commands over the bus.
  Without a source registered the unchanged stub `{"configured":false,
  "zones":[],"irrigation":[…]}` is returned (seeded from the legacy lanes).
- `POST /api/v1/config/zones` — subset-patch one irrigation zone, targeted by
  `kind` + (`vc_serial` | `pc_id`+`line_id`); accepts `irrigation_mode`,
  `volume_ml`, `target_moisture_pct`, `max_duration_s`, and a nested `schedule`
  object. Unknown zone kinds are upserted. `400` on out-of-range values.
- `POST /api/v1/config/zones/add|remove|retype` and
  `/api/v1/config/zones/vc/replace|reassign` — topology mutations forwarded to
  the simulator world model (add/remove a VC, replace its serial, move it across
  lines) and resynced. `retype` body `{"pc":1,"line":1,"kind":1}` changes the
  line network type (`0=line`, `1=trunk`, `2=pyramid`); unknown ids/types `404`.
  `GET /config/zones` reports each line's `network_type` and each irrigation
  zone's `network_type`.
- `GET /api/v1/config/network` exposes `revision` from the dedicated network
  commit counter alongside `ssid`, `passphrase_set`, state/status and URL. POST
  requires `{"ssid":"...","expected_revision":0}` and optionally `passphrase`
  (SSID 1..32, passphrase empty or 8..64). Revision is an exact JSON integer;
  the persisted counter is bounded to 32 bits, independently of zone revisions.
  Missing/duplicate/unknown fields, malformed encoding or trailing input are 400.
  A stale revision is 409 before writes/publication. Omitted passphrase preserves
  the saved secret; explicit empty clears it only with matching CAS. The secret
  is never returned. UI concurrent submission is blocked; stale/uncertain results
  require explicit readback, never automatic rebasing or POST replay.
  Readback also exposes `persistence_scope` (`host_snapshot`, `ephemeral` or
  `unconfigured`) and `write_fenced`. Persistent host success follows synchronous
  atomic snapshot publication with file and parent-directory fsync, before RAM
  credentials/revision are published. This path does not flush unrelated SD
  history. Missing persistence setup rejects writes; explicit ephemeral mode is
  nondurable. Ambiguous host commit retains old published state and fences further
  writes AND periodic/shutdown snapshots. RAM readback, callback replacement or a
  missing-file load cannot clear this uncertainty; actual disk reload/restart is
  required. An uncertain failed request may still have committed: readback, never
  blind replay. This is host network durability, not a target-storage, radio,
  authentication, anti-rollback or general per-response durability guarantee.
- `GET /api/v1/watering/status` also carries `plan:[{destination,vc_serial,
  recur,day_of_month}]` (the bound WateringLoop schedules; `recur=4` is
  monthly).
- `GET /api/v1/config/vc` → per-VC configuration (bounded store, ≤ 32 entries,
  keyed by serial): `{"vcs":[{"serial","calib_gain","calib_offset",
  "valve_cycles","valve_open_us","tolerance_pct","alarm_pct",
  "diag_pressure_low","diag_pressure_high"}, …]}`.
- `POST /api/v1/config/vc` — subset-patch, `serial` required in the body; any
  subset of the other fields updates the entry (missing keys keep their value).
  Validation: `calib_gain` > 0; `tolerance_pct`/`alarm_pct` 0..100;
  `diag_pressure_low` ≤ `diag_pressure_high`; `valve_cycles` ≥ 0 →
  `200` full entry, `400` malformed. With a source registered, a `serial` not
  among the discovered VCs → `404`.

### Controller settings (SYS-T-008)

Legacy `watering`, `schedule`, `settings` and `zones` POST handlers validate a
complete candidate before publishing it. They reject narrowing overflow,
duplicate recognized keys, malformed recognized structures/trailing tokens and
unsupported `expected_revision` with `400`; they do not implement CAS. Missing
fields preserve the current value. An empty zone `schedule` object does not set
`explicit_schedule`, and volume-only edits preserve a monthly schedule basis.
Unseeded zone bindings return `404` instead of allocating an implicit zone.

Settings and zone no-ops do not write storage. Their GET responses include
`write_fenced`: an ambiguous erase/write/sync/readback failure blocks further
writes to that region in the live owner until explicit recovery/reinitialization.
The confirmed RAM candidate is retained, but an error response is **not** a
crash-atomic rejection: recovery may find a completely written newer record.
These legacy stores are host RAM until explicit file persistence; watering and
schedule remain volatile. Topology commands are not an atomic durable batch.

The separate portable `irr_config_service_*` owner requires CAS on every
mutation, owns stable IDs and publishes verified records unarmed. It is not a
new HTTP route and is not yet the authority behind the legacy routes above.

`CcuRuntime` now attaches that service through `configureConfigurationStore`
(borrowed media, validated region, caller-owned recovery staging and commissioned
capability validator). Its owner-thread `upsertZoneConfiguration` and
`deleteZoneConfiguration` require global revision CAS; `configurationSnapshot`
and `effectiveConfigurationRevision` distinguish diagnostic records from the
installed projection. Failed ambiguous commits fence new automatic/manual loop
admission; exact no-ops preserve effective state. Configuration never arms devices.
Logical capacity is 36, independent of the physical limit of one PC and 32 VCs.
Pyramid group count is nonzero/power-of-two within the existing byte representation;
actual calibrated split and all physical capabilities still require validation.
Unsafe evaluated structural transitions are refused, not history-resetting edits.
This portable integration does not migrate the legacy HTTP writers or supply
production durable claim/budget recovery.

### Launched Typed Configuration Port

The launched host binds `configuration_api.c` callbacks to its **same** durable
`CcuRuntime`; neither the HTTP adapter nor simulator owns another configuration
snapshot/coordinator. Without explicit control commissioning, status remains
inspectable but writes/actuation remain inhibited. This is a host integration,
not target peripheral or hydraulic qualification.

| Method / route | Contract |
| --- | --- |
| GET `/api/v1/config/owner` | `attached` identifies owner mode independently of availability; also reports ready/durable, current/committed/effective revision and count; not an arming action |
| GET `/api/v1/config/owner/zones?offset=0` | At most four complete typed records; total and next offset plus revision. Follow-up pages require matching revision; no read-time seeding |
| GET `/api/v1/config/owner/preview?zone_id=1&expected_revision=2` | Pure saved/effective-zone preview at the owner clock; stale revision 409, unknown zone 404; never admission permission |
| POST `/api/v1/config/owner/validate` | Pure strict upsert-shaped draft inspection, stable first reason and exact normalized/effective values; no state mutation or permission |
| GET `/api/v1/config/owner/explain?zone_id=1&expected_revision=2` | Revision-bound saved configuration/projection/current classifications; historical input presence unsupported |
| POST `/api/v1/config/owner/zones` | Complete `{expected_revision, zone}` transaction; ID `"0"` requests allocation, a nonzero ID updates an existing commissioned binding |
| POST `/api/v1/config/owner/zones/delete` | `{expected_revision, id}`; safe owner deletion only, no history-erasing reset |
| GET `/api/v1/config/owner/export` | Canonical whole-configuration export document (see below); no query/body, no secrets or history |
| POST `/api/v1/config/owner/import/validate` | Strict bounded import validation plus a server-side diff; read-only, never commits, reserves IDs or advances revisions |
| POST `/api/v1/config/owner/import/apply` | Strict bounded import with revision CAS and identity check; staged-generation commit returns 200 only after a durable committed revision, 409 stale, 503 busy/not-ready |
| GET `/api/v1/history/usage/canonical?start=&end=` | Retained terminal-event usage: deduplicated qualified common-meter volume, separate zero/unknown counts, half-open owner-monotonic range, retained/truncated and `complete:false`; never total consumption |
| GET `/api/v1/history/telemetry/series?series=<dev>:<sensor>,…` | Bounded 1–4 sensor series over one shared rolling/calendar/caller range, bucket and continuation; aligned buckets, per-series identity/optional parameter+unit/quality/coverage; typed 400/503, no partial JSON |
| GET `/api/v1/history/events?limit=&cursor=` | Newest-first durable canonical events (fault raised/cleared/acknowledged) with exclusive event-id cursor, retained/truncated metadata and `complete:false`; strict query, 503 unready |
| POST `/api/v1/config/soil-calibrations` | Strict operator-entered per-sensor calibration capture; durable monotonic revision, identical capture returns `unchanged:true`, 400/503 typed |
| GET `/api/v1/config/soil-calibrations` | Bounded current per-sensor calibration table with revision/capture time/operator source |
| GET `/api/v1/diagnostics/fault-acks` | Bounded durable informational fault acknowledgements; 503 when unattached/unready |
| POST `/api/v1/diagnostics/fault-acks/ack` | Strict `{source:"wc"\|"pc"\|"vc",serial?,code}` ack; 200 only after a durable append; never changes fault/readiness/safety |
| POST `/api/v1/config/owner/import/reset` | Irrigation reset: strict `{expected_revision,confirm:"RESET_IRRIGATION"}`, one empty-set atomic commit; deletes all zones and preserves network, history, budget, counters and highwater |
| POST `/api/v1/control/arm` | `{expected_revision}`; explicit owner enable/re-arm only after readiness/recovery checks; no blind latch clearing |

The export document is
`{"format":"irr.config.export","schema":1,"units":"ul_us","source_revision":"…","source_highwater":"…","identity":"<64 lowercase hex>","expected_revision":"…","zones":[…]}`
with zones sorted by ascending ID. It is a **commissioned zone-set backup only**:
network/provisioning credentials and settings, controller time policy, retained
history and operation records, tank/budget inventory, line enable state and
lifetime/service counters are excluded and are not replaced by import., canonical decimal strings, and the derived
moisture dose omitted so strict import accepts it verbatim. `identity` is an
unkeyed content digest over canonical zones and metadata: it detects mismatch,
not authentication or provenance. Import validation requires that shape, the
current expected revision, nonzero explicit zone IDs, in-set binding validity and
the owner capability callback. It returns a bounded `diff` with sorted
added/removed IDs and changed field classes only when valid; invalid, stale or
detached results never include a diff. A full 36-zone document now fits the
raised 32 KiB host cap and round-trips through validate/apply (proved
by a 36-zone native test); larger bodies are rejected with 413 before dispatch.
The service-level apply validates the
whole candidate, preflights every prepare, appends staged zones plus a commit
frame, and publishes only after the commit frame is durable; recovery ignores
uncommitted staged suffixes. The owner runtime preflights every projection and
watering-loop transaction, disarms affected scopes, writes one rebind WAL for
the whole candidate, commits, then publishes the preflighted sequence in one
owner step; a post-commit publish failure freezes configuration authority
without rolling back the durable generation. Apply refuses while work is
active/queued, recovery is required or a rebind is pending (503 busy). Reset
scopes, protected counters, a UI commit workflow and a whole-system (not
zone-set) backup contract are not implemented. Irrigation reset reuses the
atomic empty-set commit: it deletes all commissioned zones, disarms affected
scopes and advances the revision once, while network credentials, retained
history, tank/budget inventory, operation records, highwater and lifetime/
service counters are not written or erased. Typed confirmation is required and
oversize/malformed/stale requests never mutate.

Fault acknowledgements are informational only. Records are bounded, stored in the
operation journal and rebuilt at recovery; `POST /diagnostics/fault-acks/ack`
accepts exact `source`/`serial`/`code` keys (WC omits serial; PC/VC require a
nonzero canonical serial and a known printable code). The WC API reports
observed faults only from known-online devices with valid fault lists and
durably clears unobserved acks; offline/unknown devices retain theirs. A 200
means the key was durably appended, not that the fault cleared; acknowledgement
never suppresses faults, readiness, safety, disarm or control, and a reappearing
fault needs a new ack. Canonical event severity is `unknown` unless the source
(not the code name) declares it.

Canonical events are a durable newest-first stream with an exclusive event-id
cursor. Fields: `event_id`, `event_type` (fault raised/cleared/acknowledged,
operation admitted/started/terminal, config committed/reset), `severity`
(`unknown` unless the source declares it), `source` (`wc`/`pc`/`vc`/`owner`),
`serial` (omitted for WC/owner), exact `code`, `link` and `link_kind`
(`operation` id or committed `revision`; null for fault/ack events), `volume_ul`
(decimal string or null; only terminal operations may carry the committed
qualified common-meter volume, zero is a known zero), `volume_basis`
(`"common_meter"` or null), `time_us` and the explicit
`time_basis:"owner_monotonic_us_not_utc"`. Responses report
`retained`, `truncated` and `complete:false`; an empty page is not complete
history. Rejected/refused operations emit no event, and replay never emits.

Zone configuration is schema 6; zones carry `soil_calibration_revision` (0
explicitly means uncalibrated; nonzero must match a stored per-sensor calibration
for the zone's soil serial). Operator calibration is durable and revisioned; a
capture with identical values returns the existing revision without appending.
Capture is qualified to a known own-VC soil sensor: zero/unknown/foreign serials
are rejected with `400 unknown_soil_sensor`, and a deployment without a
qualification callback refuses with 503, in both cases without writing.
A captured calibration is global to that sensor, not part of an unsaved zone
draft, and is never claimed as device readback.
Moisture zones also carry `campaign_max_elapsed_s` (canonical decimal string;
0 disables; must be >= soak and < UINT32_MAX-1). The first recorded dose anchors
campaign age to this boot's monotonic clock. An enabled cap gates subsequent
moisture dose admissions when that age reaches the limit; it does not stop or
bound an already admitted or physically active delivery. A valid civil clock is
also required for cap-enabled dosing; otherwise the policy reports a
clock-unavailable limit when applicable. After recovery of a campaign with doses,
its previous monotonic age is unknown, so an enabled cap fails closed rather
than treating reboot downtime or the persisted civil start as elapsed-time proof.
During soak the limit prevents another dose, but the terminal transition remains
conservative until soak and its required observation complete. The internal
rearm primitive is not an operator rearm endpoint. Volume/dose caps are unchanged.

Wide IDs, revisions, volume (`*_ul`) and duration (`*_us`) values are canonical
unsigned/signed decimal **strings** as appropriate, not JavaScript floating-point
numbers. Narrow enum/count/serial fields are checked integers. Unknown/duplicate
keys, missing fields, overflow, trailing input and unsupported shapes are rejected.
The exact schema and valid/invalid examples are exercised by
`tests/unit/test_configuration_api.cpp`. Recurrence is an explicit object, and
moisture policy additionally requires its complete bounded campaign parameters;
no sensor/cap/warm-up default is inferred from legacy state.

The host commissioning callback also validates permanent dose feasibility on
mutation and recovery. `irr_config_zone_budget_feasible()` uses the effective
per-zone dose, or checked per-plant dose times plant count. An active policy must
fit both its commissioned rolling cap and tank capacity minus protected reserve;
equality is allowed. The configured volume ceiling is not treated as the actual
dose. OFF has no dose requirement. Invalid or unknown limits fail closed. This
pure check uses neither transient inventory nor recent consumption: low current
water remains an admission-time refusal, not a reason to reject valid settings.
Invalid candidates are rejected before prepare/journal publication, preserving
revision, media and effective configuration; incompatible recovery stays unready.

Snapshot/readback exposes availability separately from readiness. A failed
ambiguous append can leave an old diagnostic/current snapshot but no authoritative
readiness. Effective revision is separate from committed/current revision. A
successful mutation follows owner commit and prepared runtime installation;
no-op CAS retains revision. `409` distinguishes stale/busy conflicts, `400` invalid
input, `507` exhausted/full capacity and `503` unavailable/I/O according to the
adapter result. Error bodies retain machine-readable reason/status; a failed
response never promises physical rollback of bytes that may already be visible.

With this port attached, old global watering/schedule/zone/settings writers and
topology/maintenance/update/check paths that would bypass the owner return
`unsupported_in_owner_mode`, rather than apparently succeeding against a shadow
store. Product pump RUN and valve OPEN are refused; STOP/close use the owner
protection path. Manual watering uses the selected owner entry's checked dose,
not the legacy global portion. The legacy manual serial route deliberately
rejects zero/ambiguous line-only targets. The launched product instead requires
the keyed stable-zone operation interface below; the old serial-only START returns
`idempotency_key_required`. Start/stop/abort responses contain strict JSON without
a trailing NUL.

Durable host media is separately paged and explicitly provisioned. Compatibility
snapshot files cannot alias typed media, lock files or the control profile. Real
launched HTTP/SIGKILL/reopen coverage belongs to `test_host_owner_http`; unit
adapter tests alone do not prove that composition. Persistent occurrence/budget/
soak state, journal compaction, arbitrary legacy migration, full typed UI and
physical wire-status qualification remain open requirements.

### Keyed Product Operations

The launched application attaches `operation_api.c` to the same runtime, not an
API-local queue or key cache. Mutations use a caller-supplied nonzero 128-bit key,
encoded as exactly 32 lowercase hexadecimal characters. `zone_id` and
`expected_revision` are canonical decimal strings. The owner resolves its original
retained request before checking whether a new operation can be admitted.

| Method / route | Contract |
| --- | --- |
| POST `/api/v1/operations/start` | `{zone_id, expected_revision, idempotency_key}`; request the commissioned zone dose, not a legacy/global or caller-invented volume |
| GET `/api/v1/operations?id=N` | Typed retained-journal outcome by canonical uint64 ID; verified absence 404, unavailable/corrupt storage 503; no admission |
| GET `/api/v1/operations/history?offset=0` | At most four recent owner records; optional strict `zone_id`/`trigger`/`outcome`/`start`/`end` filters; continuations require matching generation; explicit scan gap and incomplete coverage, never admission or complete lifetime history |
| GET `/api/v1/operations/authority` | Validated nonzero store identity as 32 lowercase hex characters and `retained_lookup` typed capability; no query; unavailable identity 503 |
| POST `/api/v1/operations/stop` | `{id}`; operation-scoped stop. Accepted response says `completion: pending`; terminal/physical completion comes from later readback |
| GET `/api/v1/operations/queue` | Pure bounded live active/FIFO snapshot with original deadline/window evidence; no query/body; unavailable is 503 |
| POST `/api/v1/operations/cancel-queued` | Exact `{authority,id}`; atomic queued-only durable cancellation, never active STOP fallback; classified 409/503 outcomes |
| POST `/api/v1/operations/abort` | Strict empty object `{}` with no query; global protective abort, suspension and committed-revocation diagnostics; never automatic re-enable |

Successful START returns wide IDs/volumes as strings, enum phase/outcome/rejection,
effective revision, uncertainty/isolation evidence, `duplicate`, `new_admission`,
`ready` and backing `durable` metadata. Unknown measured quantities are JSON null,
not zero. A matching retry returns the original operation and
`new_admission: false`, including readable suspended recovery. Invalid/mismatched
keys are not silently replaced with a fresh key. `ready` is diagnostic; the HTTP
adapter does not suppress the owner's retry lookup or safe STOP merely because
new admissions are inhibited. The owner still fences unsafe fresh admission.

Operation views also contain their actual `client_key` and validated store
`authority` (or null when unavailable). The browser persists authority and the exact
keyed START body before sending, preflights authority before retry and requires
matching authority/key/zone/effective revision before resolving retained work.
Missing or changed provenance remains ambiguous and cannot silently permit
discard, replacement START or retained-operation STOP. Stale responses cannot
overwrite a newer retained intent or terminal metadata. Browser preflight is not
an atomic cross-tab transaction or a lock against server replacement between
requests, authentication, or rollback protection.

ABORT reports dispatch separately from `completion: pending`, suspension,
recovery requirements and durable-store result. The host derives durable success
from committed revocation rather than the RAM suspension latch. It does not prove
terminal electrical or hydraulic isolation. Repeated ABORT stays protective;
revoked cold history cannot be rearmed or clean-opened implicitly.

Conflict, suspension, full/exhausted storage and unavailable/corrupt identity have
explicit machine-readable errors. Distinct fresh manual requests may join the same
durable FIFO as automatic work while unrelated delivery continues. All existing
revision, binding, commissioning, boot/run, budget and policy barriers still apply;
moisture's single-pending/campaign protections are not bypassed. Durable reservation
and ADMIT precede publication, and dispatch still requires its existing barrier.
Retained-key lookup runs before new-admission capacity/safety guards, so retries
return the original queued/terminal operation without reserving or enqueueing twice.

The waiting FIFO has four slots; the durable store separately permits only four
unfinished operations in total, including the active operation. Thus an active
delivery normally permits at most three admitted waiting operations. HTTP409
`queue_full` is distinct from media `capacity_exhausted`/507 and allocates no new
ID, policy debit or reservation. It is definitive only for an unambiguous initial
refusal; a client with an earlier lost response must retain ambiguity.

Readiness adds `queue:{waiting,capacity,admitted,admission_capacity,has_capacity,
deadline_includes_wait:true}`. These are pure occupancy facts, not permission or a
delivery promise. The global `busy` reason and incomplete eligibility remain.
The browser may offer an explicit Queue request despite global busy only when
bounded, internally consistent queue metadata has space; other inhibitors remain.
One browser still retains one unresolved intent; there is no multi-intent manager,
automatic resend, deadline extension, priority override or catch-up policy.

Every coordinator tick sweeps waiting entries while active or idle. At the original
monotonic deadline (`now >= deadline`) or definitive closed eligibility window it
commits CANCELLED/EXPIRED or CANCELLED/WINDOW before FIFO removal. Successful
terminal commit releases the shared reservation exactly once with zero charge;
it does not refund conservative policy/campaign debits or prove hydraulic receipt.
Survivor order and active/dispatched work are unchanged. Write/sync/readback failure
fences dispatch/admission and takes active delivery through existing stop/isolation;
it never silently drops a reservation. Committed reasons survive replay and keyed
readback. Queue/setup time consumes the original delivery deadline and grant.
Uncommitted waiting work remains cancelled, never resumed, after restart.

Confirmed queued cancellation and active-stop acceptance remain distinct; HTTP
never misrepresents either as verified physical isolation. Target qualification of
clean checkpoints/cold re-enable, unknown-water recovery, publication, persistent
authority and physical timing remains open. Actual-start timestamps remain null
when unavailable; ordered dispatch is checked using coherent owner phases, not
invented physical-start times.

### Shared Water Ledger and Isolation Evidence

`GET /api/v1/budget` reads the same owner's committed profile/projection. It reports
profile ID, capacity, protected reserve, spendable water, explicit readiness,
uncertainty and ledger high-water identity. Unknown inventory is JSON null, not
zero. `conservative_inventory_ul` and `lifetime_conservative_charge_ul` are ledger
exposure/accounting values, not claims of measured tank level or measured lifetime
consumption. Unknown settlement can conservatively charge the reservation while
retaining a measured lower bound and fencing additional water.

Schema `2` host profiles require explicit budget configuration, zone rolling limits
and minimum intervals. Initial inventory is applied only during explicit first
provisioning; ordinary reopen never refills or resets it. Profile changes remain
refused without coordinated migration. Current wet maintenance/self-test/update
bypasses are unsupported rather than unbudgeted exceptions.

ADMIT V5 commits the store-selected ID, real shared reservation and profile ID in
one 121-byte payload before publishing acceptance. Dispatch intent requires its
live reservation. Only a committed pre-dispatch zero-water cancellation refunds;
an accepted STOP or a post-dispatch cancellation is not a refund. Terminal evidence
settles qualified common-meter volume plus bounded uncertainty, or persists the
unknown-water fence. All 16 ledger entries replay independently of the eight-result
cache, and a durable monotonic rebase precedes new-boot classifications. Unknown
downtime replenishes no cap, inventory or interval.

Electrical ACK/voltage alone is not hydraulic proof. With absent observation
qualification the terminal remains electrical/uncertain. Optional explicit meter
qualification additionally requires fresh, distinct post-stop/post-close common
counter samples spanning the configured quiet interval. Stale/replayed/future or
pre-stop samples, counter increments/wrap and contradictory observations fail
closed. The producer uses the live common Hall input, not the frozen operation
dose. This host-core adapter and its synthetic sensor model are not wire-level or
installed hydraulic qualification. `/budget` does not provide an unknown-water
clear/refill/recovery backdoor.

The portable offline `operation_compact` API exports only to an explicitly blank/disjoint
destination. It validates all original history, prunes only superseded approved
policy snapshots, preserves every other payload/order/key/ID/guard/ledger event,
and verifies the resulting stream and cold semantics. This primitive does not
publish a runtime generation, clear authority, age downtime or erase source bytes.
The separate host `--compact-control` publisher now validates configuration-aware
semantics without normal startup, independently reopens the verified sibling,
atomically replaces the operations image, and exits. It retains namespace/inode
locks and reports postrename barrier or journal-close failures as publication
uncertainty, never rollback or success. It is not an HTTP operation or authority
adoption. No clean restart, interrupted-work re-enable or target backend is implied.

Legacy lane IDs/volumes and VC integer fields reject values outside destination
types before narrowing; merged pressure bounds are checked atomically. Network
credentials stage and verify an inactive record before RAM publication, reject
counter exhaustion and fence ambiguous retries. `500` does not assert that no
new bytes reached media. Snapshot saving no longer changes credential records
after saving the image. These stores are still RAM-backed: no HTTP success is
declared process-crash durable merely because periodic snapshots are enabled.

- `GET /api/v1/config/settings` →
  `{"diagnostic_mode":bool,"battery_alarm_pct":<n>,"battery_warn_pct":<n>,
  "pressure_tolerance_pct":<n>,"pressure_alarm_pct":<n>,"flow_tolerance_pct":<n>,
  "temp_tolerance_mc":<n>,"poll_period_ms":<n>,"timeout_ms":<n>,
  "retry_delay_ms":<n>,"write_fenced":bool}`.
- `POST /api/v1/config/settings` — accepts any subset; `diagnostic_mode` is a
  bool, the numeric fields must be ≥ 0 → `200` full object or `400`. The
  diagnostic-mode toggle persists to a dedicated durable config store.

### Watering + power + pump selection (UI-F-004)

- `POST /api/v1/watering/start` — body `{vc_serial|line_id,volume_ml?}`; resolves
  the target VC and enqueues a manual delivery through the same `WateringLoop`
  the schedules use → `{"active":true}` or `404` (no source / unknown target).
- `POST /api/v1/watering/stop` — `{vc_serial|line_id}` aborts the active delivery
  → `{"active":false}`.
- `POST /api/v1/watering/abort` — hard-abort the active delivery → `{"active":false}`.
- `POST /api/v1/control/pump/select` — body `{"pump":"auto|main|reserve"}` →
  `{"active_pump":<0|1|2>}`.
- `POST /api/v1/control/power` — body `{"line":"pwr1|pwr2","on":bool}` → `{"ok":true}`.
- `POST /api/v1/control/poweroff` — ready-for-power-off → `{"ready_for_power_off":true}`.
- `POST /api/v1/stats/reset` — body `{"scope":"pumps|valves|diagnostics|all"}` →
  `{"ok":true}`.

### Maintenance (fill / blow-out / load) (WC-F-006)

- `GET /api/v1/maintenance` →
  `{"capacity_ul":<n>,"available_ul":<n>,"commissioned_ul":<n>,"op":"none|fill|blowout",
  "op_applied_ul":<n>,"op_limit_ul":<n>,"ready_for_power_off":bool,"empty_tank_fault":bool}`.
- `POST /api/v1/maintenance/fill` — body `{"volume_ml":<n>}` → bounded fill
  (`irr_maint_begin/apply/end`), `200` state, `400` malformed, `409` busy.
- `POST /api/v1/maintenance/blowout` — body `{"volume_ml":<n>}` → bounded blow-out.
- `POST /api/v1/maintenance/load` — body `{"volume_ml":<n>}` → tank refill
  (`irr_tank_refill`).

### Watering run state (WC-T-008)

- `GET /api/v1/watering/status` → `{"active":bool,"accounted_ul":<n>,"entries":<n>,
  "schedules_claimed":<n>,"doses_released":<n>,"config_pending":bool,
  "config_unsupported":bool}`. With the host bridge active it
  reflects the live `WateringLoop`; without a source the zeroed stub is returned.
  The simulator sets `config_pending` when a requested configuration would replace
  an active/queued owner or discard moisture restrictions. The effective owner
  continues feedback/STOP/isolation and pending-result tracking, but new automatic
  admission is suspended; a successful config-save response does not prove that
  the new plan is effective. Restoring the prior effective fingerprint resumes
  admission without resetting its retained policy state. This is a conservative
  simulator guard, not a collision-proof configuration revision/arming protocol.
  `config_unsupported` blocks new automatic/manual watering when the simulator's
  single-PC owner cannot represent the topology, a serial is malformed or
  role-colliding, or discovery truncates the configured inventory. No first-PC
  or first-32-VC partial plan is silently enabled. STOP/abort remains available;
  this does not claim multi-PC execution or qualified product commissioning.

### History / logs / export (UI-T-001)

- `GET /api/v1/history/logs?channel=telemetry|event|checkrun|watering|any&start=<s>&end=<s>&cursor=<n>&limit=<n>`
  → `{"entries":[{"seq","channel","ts_epoch","value","time_valid"}],"next_cursor":<n|null>}`.
  `limit` defaults 16 and is clamped to ≤ 64; `limit=0` → `400`. `next_cursor` is `null`
  when the range is exhausted (the frontend stops paging on `null`).
- `GET /api/v1/history/export?start=<s>&end=<s>&format=csv|json` — chunked
  streaming serialization from the long-term SD ring (falls back to the hot
  ring); pages are bounded and RAM does not scale with retained samples.
  Shipped `text/csv` (`seq,channel,ts,value,valid\n`) and `application/json`
  (array of entries) formats and legacy parsing remain unchanged; unsupported
  `format` → `400`. Use the separate qualified endpoint for coverage evidence.
- `GET /api/v1/history/export/qualified[?start=<s>&end=<s>]` streams a read-only
  JSON object with numeric `schema:1`. Only optional, independently supplied
  canonical signed-int64 UTC epoch-second `start`/`end` fields are accepted;
  bounds are half-open, equal bounds are empty, and inverted/duplicate/unknown/
  noncanonical/overflowing fields or any body return 400. There is no `format`
  option. Missing media returns 503 `history_unavailable` before streaming.
  Metadata identifies `source:"sd"|"hot"`,
  `source_policy:"sd_else_hot_not_merged"`,
  `value_kind:"legacy_signed_scalar"`, `unit:null`, `owner_ledger:false`,
  `per_zone:false`, `ordering:"retained_physical_ring_order"` and a `range`
  with exact string-or-null bounds, `basis:"utc_epoch_s"`, `end_exclusive:true`.
  No universal scalar unit or channel-independent water total is implied.
  `entries` carry `seq`, `channel`, `channel_id`, exact-string `ts_epoch`, signed
  numeric `value`, `time_valid:true` and explicit `sample_valid`. Invalid scalar
  values remain present when time/range qualifies; unknown-time rows are always
  excluded, including without bounds, and counted instead.
  The exporter scans the selected source's full physical capacity from the oldest
  slot, preserving survivors after recovered holes; it never merges hot and SD.
  The final `coverage` object reports retained count/capacity, evictions, recorded
  gaps, readable/unreadable/empty slots, unknown-time/invalid/outside-range/returned
  counts, `unknown_time_policy:"excluded"`, `source_counters_unchanged` and
  `scan_complete`. Counters describe the scanned source, not just returned rows.
  Source identity/geometry/counter changes make both guards false.
  `scan_complete:true` means traversal finished with unchanged metadata, not that
  media bytes were pinned or every slot was readable. `complete` is always false,
  with `qualification:"retained_only_not_media_snapshot"`. Normal writers are
  owner-serialized, but this is not an immutable snapshot. Transport failure can
  leave missing JSON coverage/footer or HTTP chunk terminator; discard truncated
  output rather than treating partial rows as a successful export.
- `GET /api/v1/history/usage[?start=<s>&end=<s>]` aggregates valid signed legacy
  `watering` scalars from the hot ring only, never the owner ledger or a per-zone
  delivery total. Optional independently supplied bounds are canonical signed
  int64 UTC epoch seconds, with `[start,end)` semantics. Equal bounds are empty;
  inverted/duplicate/unknown/noncanonical/overflowing query fields or bodies fail
  with 400. Ranged aggregation requires both valid time and valid sample flags.
  No-range compatibility includes valid unknown-time and signed scalar values;
  it does not turn them into verified physical consumption. Checked int64 addition
  refuses overflow; current 64-slot/int32 storage cannot reach that bound.
  Existing `total_ml`, `count`, `min_ml`, `max_ml`, `mean_ml` remain numeric fields.
  `range` echoes start/end (or null), `[start,end)` and `applied`. `coverage` reports
  `source:"hot"`, `source_policy:"hot_only"`, retained count/capacity, evictions,
  gaps, unreadable records, retained watering/unknown-time/invalid counts,
  `unknown_time_policy` (`excluded` or `included_legacy_no_range`),
  `complete:false`, `qualification:"retained_only"`,
  `aggregation:"legacy_watering_scalar"`, `owner_ledger:false`, `per_zone:false`.
  Unknown/invalid counts describe the whole retained source, not a fabricated
  attribution to the requested range. Physical slots are inspected so surviving
  records after recovered corrupt slots are not skipped. No hot/SD merge occurs;
  legacy SD export can legitimately contain different records. Empty statistics
  never imply complete coverage or zero lifetime use. The browser has separate
  optional usage-range controls, restricts inputs to exact JS-safe integers,
  validates the echoed range/source/coverage/numbers, and rejects late replies.

### SSE (WC-T-011)

- `GET /api/v1/events` — `text/event-stream`; emits `event: snapshot` carrying the
  full current state on (re)connect, now including `mode` and `watering_active`
  (host-model approximation of `pump_running`).

### System Checks (check-runs) (WC-T-009)

- `POST /api/v1/check-runs` — body `{"checks":[1,2,3]}`. Check `6`
  (`COMM_LOAD`) is evaluated from the real wire budget for the 32-VC / 115200
  8N1 worst case; its result carries `poll_cycle_us`, `lease_us` and
  `utilization_permille`.
  - `201 {"run_id":<n>,"status":"running"}`, or `409 {"error":"busy"}` when a run
    is already active.
- `GET /api/v1/check-runs` — `{"run_id":<n>,"status":"running|completed|incomplete|
  cancelled|idle","planned":[ids],"results":[{"id","pass","skipped","supported"}]}`.
- `POST /api/v1/check-runs/cancel` — `200 {"status":"cancelled"}` or `409`.

### History / telemetry (UI-T-001)

- `GET /api/v1/history/telemetry?start=<s>&end=<s>&bucket=<s>` →
  `{"bucket_sec":<n>,"range":{…},"bucket_bounds":{…},"coverage":{…},
   "series":{…},"uncertain":<n>,
   "buckets":[{"t","count","gaps","quality","min","max","mean"}]}`.
  Bounds are half-open UTC epoch seconds with `end_exclusive:true`; buckets have
  exact edges `start + i*bucket`. `bucket_bounds` reports the requested bucket
  total, returned count and `truncated` rather than hiding the 16-bucket bound.
  `quality` is `measured`, `partial`, `gap_only` or `empty`. Invalid samples show
  as `gaps`, uncertain-time samples are reported separately and never bucketed. `coverage` is typed hot-ring retained evidence
  (`ring_exhausted`, evictions, corruption, unknown-time/invalid counts) and is
  always `complete:false`; the scalar `series` is explicitly
  `unclassified_scalar` with no canonical unit, conversion or calibration.
- `GET /api/v1/history/telemetry?range=<rolling_300s|rolling_3600s|rolling_86400s|rolling_604800s>&end=<s>&bucket=<s>`

The multi-series endpoint shares one range/bucket/page across up to four unique
device/sensor pairs (`series=d:s,d:s,...`), returns aligned bucket slots and
per-series identity/quality/coverage, and fails the whole response typed if any
pair or the source is invalid; scalar telemetry remains a single unclassified
aggregate.

Calendar ranges `calendar_day|calendar_week|calendar_month|calendar_year` use a
valid controller clock and fixed local offset (no DST): local today/Monday/
period start to `min(local now, next boundary)`, converted to UTC sample bounds
by subtracting `fixed_offset_min*60`. They accept no start/end (conflict → 400);
an invalid clock returns `clock_unavailable`. Metadata adds `kind:"calendar"`,
`range`, `anchor:"controller_local_fixed_offset"`, `local_start`, `local_end`,
`utc_offset_min`, `time_basis:"controller_local_fixed_offset_not_utc"` and
`end_exclusive:true`; UTC `start`/`end` remain the query bounds. The catalog
declares them with `requires:"valid_controller_clock"`.
  derives `start = end - seconds` and returns the same range/coverage metadata
  with `anchor:"rolling_end"`. A `range` combined with `start` fails with
  `400 {"error":"range_conflict"}`; unknown or calendar ranges fail with
  `400 {"error":"unsupported_range"}` rather than approximating civil time.
- `GET /api/v1/history/telemetry?device=<serial>&sensor=<name>&start=<s>&end=<s>&bucket=<s>`
  → a per-device/sensor series bucketed from the simulator's rolling per-VC sensor
  ring (`light`|`temp`|`moisture` for a `VC-%04d`, `pressure`|`flow`
  for a `PC-%04d`), including `range`, typed `series` (quantity, canonical unit,
  conversion, calibration) and `coverage`. The rolling sensor source exposes no
  retention counters, so `coverage.retention_metadata` is explicitly
  `unsupported…` and `ring_exhausted` is `"unknown"`, never inferred from a
  populated result. A device/sensor request without a sensor-capable source fails
  `501 {"error":"telemetry_source_unsupported"}` instead of silently returning
  scalar data; supplying only one of `device`/`sensor` is
  `400 {"error":"device_sensor_pair_required"}`. The supported host recorder
  never samples VC model pressure into product history; requesting it yields no
  measured VC pressure series, not proof of zero pressure. Simulator topology and
  test-UI pressure/validity/fault controls remain explicitly model-only truth.

### Updates (SYS-T-012)

- `POST /api/v1/updates/begin` — `{"role":<n>,"version":<n>,"length":<n>,"hash":<n>}`
  → `200 {"status":"staging"}`; `400 {"error":"rejected"}`; `409 {"error":"unavailable"}`
  for a non-updatable role.
- `POST /api/v1/updates/chunk` — raw image bytes as the body →
  `200 {"received":<n>}`.
- `POST /api/v1/updates/activate` — finalize + activate → `200 {"status":"active"}`;
  `400 {"error":"hash_mismatch"}`; `400 {"error":"incomplete"}`.

### SSE (WC-T-011)

- `GET /api/v1/events` — `text/event-stream`; emits `event: snapshot` carrying the
  full current state on (re)connect.

## 2. Simulator API — `sim_wc_server` (default port 8081) (SIM-F-001)

Host-only; ground truth is separate from the WC listener.

### Sim ↔ WC bridge (S27/S29) (SIM-T-008)

The merged server registers `irr_sim_api_world_read/set_pump/set_valve/read_topology`
as the WC world source, so the two listeners share one in-memory model. The WC
host model's physical/observed fields are projected from `SimTopology` as:

| WC field | Source from `SimTopology` |
| --- | --- |
| `capacity_pct` / `capacity_valid` | `wc.tank_water_ml*100 / wc.tank_capacity_ml` clamped 0..100; valid iff capacity > 0 |
| `pump.running` | `pcs[0].pump_on` |
| `pump.available` | `!pcs[0].fault_pump` |
| `valves[i].open` | `pcs[0].lines[i].valve_open` |
| `valves[i].available` | `!pcs[0].lines[i].fault_break` |
| `degraded` | any WC peripheral fault, any PC fault, or any line `fault_break` |

`battery_pct`, `flow_ml_min` and `uptime_s` are not projected and keep their WC
stub values. The bridge adds no new HTTP routes: WC `POST /control/pump` and
`POST /control/valves` (POST-only, identifiers in the JSON body, no path
parameters) forward to the simulator.

The VC inventory is no longer a direct projection (S29): the simulator runs one
real `irr_vc_t` core per topology VC on a simulated RS-485 bus
(`sim/world/rs485_network.{h,cpp}`), and the WC learns them by broadcasting a
discovery `HELLO` and collecting each VC's `HELLO_ACK` serial
(`irr_discovery_assign` then assigns addresses). `read_topology` returns that
discovery-derived snapshot (id, serial, `online`, `open`), which feeds
`GET /config/zones`; the WC derives `GET /config/lanes` one-lane-per-network.
WC→VC OPEN/CLOSE travel over the bus as link frames and drive the real VC valve
state (`open`). VC serials are unique `VC-%04d` assigned by `nextVcSerial` on
`/topology/vc/add` (max+1, never reusing a live serial; removals leave gaps).

- `GET /api/v1/world` → `{"tank_l":<ml>,"outflow_ml":<n>,"pulses":<n>,"residual_ml":<n>}`
- `POST /api/v1/world` — `{"tank_add_l":<ml>}` (model edit) → `{"ok":true}`
- `POST /api/v1/faults` — `{"scope":0..3,"id":0..7,"active":bool}` → `{"active":bool}`
- `POST /api/v1/control` — `{"action":"pause|resume|step|reset|speed","speed":<milli>}`
  → `{"paused":bool,"speed":<milli>}`
- `GET /api/v1/engine` → `{"now_us":<n>,"paused":bool,"generation":<n>,"steps":<n>}`
- Scenario execution is an opt-in isolated job service, described below. The
  ignored-input `builtin-reach` substitute has been removed.

### Isolated Scenario Jobs (Host Opt-In)

Enable with `--scenario-jobs` (`SCENARIO_JOBS=1 ./start.sh`). The server needs the
sibling `irrigation-sim` executable and trusted registered fixture/config assets;
the normal build supplies them. Without opt-in, missing dependencies or valid
registration, service access is unavailable, never a built-in or fake pass.
These routes belong to the Simulator listener and its existing Host/Origin guards.

| Route | Contract |
| --- | --- |
| GET `/api/v1/scenarios/catalog` | Registered exact file-stem IDs, declared YAML IDs, config IDs, digests, virtual durations, assertion counts, catalog generation and execution limits. No query/body. |
| POST `/api/v1/scenarios/run` | Exactly `{"scenario_id":"sc001-drop-delivery-ack","catalog_generation":"<catalog digest>"}`. Explicit selection; 202 means started, not passed. |
| GET `/api/v1/scenarios/job` | Latest retained service job, not necessarily this client's request. Optional exact `?id=<opaque job ID>`; GET never polls/reaps/advances the job. |
| POST `/api/v1/scenarios/cancel` | Exactly `{"job_id":"<displayed ID>"}`. Active cancellation is 202 until termination/reaping; a terminal job is returned unchanged. Stale/foreign IDs cannot cancel a new job. |

Only registered pinned bytes are executed; no request paths, uploads or shell
commands. IDs are case-sensitive file stems, not declared YAML IDs or arbitrary
filenames. The startup catalog is bounded to 128 assets, 64 KiB per scenario/config,
128 assertions and 120,000 virtual ms. Symlinks, unsafe/duplicate identifiers and
invalid/unsupported assets fail registration atomically. Disk edits need a new
registration/restart; a GET is not a filesystem reload. Catalog/input digests are
snapshot identity, not authentication or binary attestation.

Wrong/missing/duplicate body fields are 400, a mismatched catalog generation or
active-job/owner conflict is 409, an unregistered fixture or unretained job is 404,
and unavailable/spawn capacity is 503. Starting while the live owner is owned,
busy or recovering is refused before process creation. No configured owner means
a model-only server, not proof of physical quiescence. If ownership later takes
priority, only the model child is cancelled; watering is never paused/re-enabled.

Jobs execute in a separate headless process and private input/report directory.
The current wall deadline is 30 s, CPU limit 15 s, termination grace 1 s, output
capture 64 KiB, per-regular-file size 1 MiB, descriptor limit 32 and no core dump.
Normal address-space limit is 256 MiB; ASan explicitly omits it for shadow mapping.
The API distinguishes requested, confirmed and unknown applied memory-limit state.
Inherited service/media fds and ambient credentials/loader environment are removed;
only locale and sanitizer options are retained. Linux parent-death signalling
kills the trusted runner; normal cancellation/cleanup reaps it. Abrupt parent
death can leave private scratch files. This is not an untrusted-code sandbox.

Statuses distinguish idle/running/collecting/cancelling/passed/failed/error/cancelled/
timed_out, with exit code, termination signal, exact fixture/catalog digests and
opaque server-instance-scoped job ID. Only the latest job is retained; server
restart does not recover a durable job history. A pass/fail requires complete
matching assertion report, consistent flags/counts and matching normal exit code.
Missing, truncated, contradictory or malformed reports are not passes.
`progress_known:false` is explicit: no percentage is inferred. Captured bytes are
`output_hex`, with truncation/incompleteness flags; a download is only this bounded
record, not a full seed/trace or reproduction bundle.

Every result states `scope:"isolated_headless_model"`,
`shared_owner_coverage:false` and `physical_qualification:false`. It tests the
registered fixture's assertions, not the live tree, user's current policy, complete
coupled-owner behavior or installed hydraulics. No result grants control authority,
clears recovery or qualifies a boot check. Treat fixture/report data as readable
by permitted clients; do not register secrets. UI loss handling performs readback,
never automatic POST replay, and keeps request refusal distinct from observed job
state. Real browser/layout qualification remains separate from Node logic tests.

### Topology (configurable device tree) (SIM-T-002)

A separate in-memory model — one mandatory WC, a list of PCs (seeded with one),
each with exactly four irrigation lines, each line holding 0–30 VCs — with
per-object named faults and a derived hydraulic-pressure pass. All mutations are
`POST` and identifiers ride in the JSON body (the router is exact method+path, so
there are no path parameters). `GET /topology` recomputes pressure before
serializing; per-object mutations recompute it too.

- `GET /api/v1/topology` → full tree (schema below) plus a leading
  `"revision":"<16 lowercase hex>"` content digest of the canonical serialized
  tree. Identical content yields the same digest; it is an unordered,
  non-cryptographic change token, not a monotonic version or authorization.
- `POST /api/v1/topology/settings` — `{"physical_sim":bool}` → `200 {"physical_sim":bool}`.
- `POST /api/v1/topology/wc` — any subset of WC props (schema below) → `200 {"wc":{...}}` / `400`.
- `POST /api/v1/topology/pc` — `{"pc":<n>,...props}` → `200 {"pc":{...}}` / `400` / `404`.
- `POST /api/v1/topology/line` — `{"pc":<n>,"line":<n>,"valve_open":bool,"fault_break":bool}` → `200 {"line":{...}}` / `400` / `404`.
- `POST /api/v1/topology/vc` — `{"pc":<n>,"line":<n>,"vc":<n>,...props}` → `200 {"vc":{...}}` / `400` / `404`.
- `POST /api/v1/topology/vc/add` — `{"pc":<n>,"line":<n>}` → `200 {"vc":{...}}` / `400` when the line already has 30 VCs.
- `POST /api/v1/topology/vc/remove` — `{"pc":<n>,"line":<n>,"vc":<n>}` → `200 {"ok":true}` / `404`; renumbers the remaining VCs to 1..n.
- `POST /api/v1/topology/driver-faults` — `{"target":"VC-0001","overrun":bool,
  "de_turnaround_ticks":n,"adc_latency_ticks":n,"teardrop":bool}` → `200
  {"ok":true}` / `404`. Host-only low-level driver fault injection; PC targets
  accept the same fields (ADC latency applies to VCs).
- `POST /api/v1/topology/save` — `{}` → `200 {"ok":true}` / `500` (writes the fixture file).
- `POST /api/v1/topology/load` — `{}` → `200 {"ok":true}` / `400` (replaces in-memory state from the fixture file).

Validation: `pc`/`line`/`vc` ids are 1-based and in range; the PC `pressure_pa`
(setpoint) and the WC `tank_water_ml`/`tank_capacity_ml` are ≥ 0; `moisture_pct`
is 0..100; `address` ≥ 1. Unknown/duplicate/out-of-range fields → `400`.

The fixture is `configs/simui_topology.json` (CWD-relative default, overridable:
`irr_sim_api_set_fixture_path()` for embedders, or the server's
`--fixture <path>` argument). It is written with direct file I/O, not the HTTP
body, so it is not subject to `IRR_HTTP_MAX_BODY`. `irr_sim_api_init` loads it
when present and falls back to the default topology otherwise; `POST /control`
`{"action":"reset"}` resets the topology to defaults (Load is the explicit
fixture action).

#### Topology GET schema (also the fixture file format)

```json
{
  "physical_sim": true,
  "wc": { "serial":"WC-0001", "irrigation_active":false,
          "datetime":{"y":2026,"mo":10,"d":25,"h":9,"mi":0,"s":0},
          "schedule":{"start_min":0,"duration_min":0},
          "tank_water_ml":50000, "tank_capacity_ml":50000,
          "faults":{"rs485":false,"config_flash":false,"oled":false,"buzzer":false} },
  "pcs": [ { "id":1, "serial":"PC-0001", "address":2, "pump_on":false,
             "pressure_pa":200000,
             "faults":{"leak":false,"config_storage":false,"pump":false,
                       "valve":false,"water_meter":false,"rs485":false},
             "lines":[ { "id":1, "valve_open":false, "fault_break":false,
                         "vcs":[ { "id":1, "serial":"VC-0001", "light_lux":0,
                                    "temp_mc":22000, "moisture_pct":30,
                                    "pressure_pa":0, "pressure_valid":true,
                                    "faults":{"valve":false,"pressure_sensor":false,
                                              "temp":false,"light":false} } ] } ] } ]
}
```

`temp_mc` is milli-°C and `pressure_pa`/`light_lux`/`tank_*_ml` are integer-scaled
(the bounded JSON writer has no float type). A VC's `pressure_pa`/`pressure_valid`
are derived, recomputed on every read and after every mutation; the master toggle
is `physical_sim`.

## 3. Conventions (UI-T-002)

- Same-origin mutations; no wildcard CORS; no password (per requirements).
- Bounded body (`IRR_HTTP_MAX_BODY = 32768`, host/simulator only), header line, path and query limits are
  enforced in `shared/net/http.h`.
- No simulator mutation route ever appears in a target image (verified by the S18
  route-exclusion report).
