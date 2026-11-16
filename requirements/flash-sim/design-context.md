# File-Backed Storage Design Context

Status: planned architecture input, 2026-11-14. Sources:
`input_documents/system.md` §8 items 5,9, `input_documents/wc.md` memory devices,
`shared/data/{media,record,layout_manifest,operation_store}.c`,
`hal/host/{file_media,paged_file_media,sd_file_media}.c`, `docs/STORAGE.md` and
`plans/host-ccu-harness-plan.md`. Hardware population/capacity is immutable;
supporting an adapter does not authorize adding that medium to every controller.

## Decomposition

Portable C media ports own bounded read/program/erase/sync semantics. Device
adapters own physical geometry and timing/error translation. Record/config/journal
services own integrity, commit/recovery and schema compatibility. Host adapters
own file publication and reload. The scenario harness owns isolated namespaces,
crash scheduling, initial images and reopened-byte assertions. Product APIs own
configuration commands; the test UI cannot declare a commit durable by updating a
status flag.

| Medium model | Required semantics to declare | Limit of file approximation |
| --- | --- | --- |
| SPI NOR | Erased 0xFF, erase geometry, program granularity/page constraints, legal bit transitions and operation failure | Does not prove device wear/retention or real SPI power-fail behavior |
| MCU flash | Part-specific erase/program units and reserved regions | Host heap/file size is not MCU capacity evidence |
| FRAM | Byte overwrite, supported atomicity/failure model | No invented NOR-style erase requirement; real bus/power atomicity needs measurement |
| SD | Sector/block geometry, overwrite/removal/full/error and declared sync guarantee | Atomic file rename cannot prove SD controller/cache durability |

## Conflicts And Unapproved Proposals

| Ref | Observed gap | Proposal, not approved |
| --- | --- | --- |
| M-01 | file_media.c treats any fopen failure as missing, loads required prefix without checking extra bytes, and ignores parent-directory sync failure | Distinguish absent/access/I/O/size states and propagate required durability failures; test before any durable-success claim |
| M-02 | Whole-image atomic host snapshots can hide in-medium record tears | Separate target media fault schedule from host publication faults; preserve the actual torn durable image for recovery |
| M-03 | SYSTEM-DESIGN §2.3 describes byte-addressable host SD history while real SD is block-oriented | Require adapter-specific block-aware qualification, not silent promotion of the host simplification to hardware support |
| M-04 | Existing service tests/implemented labels do not prove every product writer uses those services | Require end-to-end command -> media barrier -> process restart -> safe output evidence per persistent feature |

## Acceptance Matrix

For each supported device/media profile, test legal/illegal geometry, empty
provisioning, valid reopen, truncated/oversized image, corrupt CRC, incompatible
schema/layout, exhausted capacity, permission error, removal, operation failure,
every meaningful tear/commit boundary, required sync/readback failure, compaction,
repeated restart and stale CAS. Test rename and directory-sync failure separately
from record tears. After an interrupted run, initialize fresh controller objects
from persisted bytes only; an interrupted operation must not recover active
actuation or replay its remaining dose. A valid commissioned enabled role may
restore eligibility for future occurrences after validation, without requiring an
optional browser/diagnostic host; persisted abort/fault suspension remains latched.

Record media kind/identity/geometry, layout/schema version, backend version,
initial/final image hashes, fault position, operation result, durable bytes,
recovery classification and physical output assertions. Raw image exports may
contain credentials; redact or restrict them and provide a sanitized replay fixture.
Timing and endurance numbers require parameter provenance and hardware evidence;
no numerical guarantee is selected by this context document.
