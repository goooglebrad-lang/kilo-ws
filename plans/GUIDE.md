# Documentation Guide

Hub and table of contents for the project's supplementary documentation. The
canonical requirements/steps live in `plans/irrigation-system-plan.md`; the files
below describe the as-built system and are meant to be read together.

## Table of contents

| Document | Answers | Read when |
| --- | --- | --- |
| `plans/irrigation-system-plan.md` | Requirements, scenarios (SC01–SC96), step gates | understanding *what* and *why* |
| `plans/ARCHITECTURE.md` | Layering, language split, module map, time model, invariants, roles | understanding *how it fits together* |
| `plans/MODULES.md` | Per-module types, public APIs, behavior | finding a module's contract |
| `plans/STORAGE.md` | Media/record/commit/history/update formats | touching persistence |
| `plans/BUILD.md` | CMake targets, toolchains, warnings, deps | touching the build |
| `plans/API.md` | WC + simulator HTTP/JSON/SSE contract | touching the Web UIs |
| `plans/wc-webui-gap-plan.md` | TIS/FIS Web UI gap analysis + unimplemented input-document requirements | planning Web UI feature work |
| `plans/wc-webui-implementation-plan.md` | Task-by-task implementation companion to the gap plan (T1–T11) | executing Web UI feature work |
| `plans/TESTING.md` | Suites, labels, adding tests, scenario authoring | adding tests |
| `FILE-INDEX.md` | File/function index | navigating the tree |
| `README.md` | Quick start, build/test/debug, manual execution | running the project |
| `implementing.md` | Step-by-step implementation record (S01–S39) | reviewing history/evidence |
| `plans/1793046562332-webui-update-plan.md` | WebUI rebuild plan (9-section UI, per-zone irrigation, control surface) | tracing the S37 WebUI work |
| `plans/remaining-implementation-plan.md` | Not-yet-implemented items (Task 1–27) selected for execution | picking up remaining work |
| `docs/blocked-features.md` | Unsupported/deferred/blocked register | reconciling limitations |

## Suggested reading order

1. `README.md` (get it running).
2. `plans/ARCHITECTURE.md` (the shape of the system).
3. `FILE-INDEX.md` (where everything lives).
4. `plans/MODULES.md` + `plans/STORAGE.md` (dive into the code).
5. `plans/API.md` + `plans/TESTING.md` (interfaces and verification).
