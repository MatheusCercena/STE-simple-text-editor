# ADR 0004: Trash Retention Policy (`trashRetentionDays <= 0`)

* **Status:** Accepted
* **Date:** 2026-12-29
* **Related requirements:** FR-12

## Context
`FR-12` defines a soft-delete trash with a configurable retention period of `X` days, where expired items are permanently purged when opening the database. The specification did not define what happens when `trashRetentionDays` is `0` or a negative value. Treating `<= 0` as immediate purge would risk irreversible data loss if a user sets `0` expecting to disable automatic deletion or if a corrupted configuration supplies a negative value.

## Decision
* **Persistence layer (`DatabaseWorker::openDatabase`):** When `trashRetentionDays <= 0`, automatic trash purging on database open is **disabled** (no items are permanently deleted automatically). Manual trash emptying and explicit permanent deletion remain available.
* **UI layer (Settings dialog):** The trash retention control must enforce explicit input validation (disallowing negative values) and display a clear hint/warning stating that `0` means **infinite retention** (automatic purge disabled), ensuring invalid values never pass silently.

## Alternatives Considered and Rejected
* **Treating `0` as immediate purge on open:** Unintuitive and dangerous; users frequently interpret `0` as "disabled/never expire", which would cause accidental permanent data loss.
* **Clamping `<= 0` to a hardcoded positive default inside `DatabaseWorker`:** Silently overrides configuration without user visibility and prevents users from opting into infinite trash retention.

## Consequences
* **Positive:** Fail-safe against accidental data loss from `0` or malformed negative config values; supports infinite trash retention cleanly.
* **Negative:** Users who enable `0` (infinite retention) must empty the trash manually to reclaim database space; the Settings UI (M4) must include the explicit validation and warning text.
