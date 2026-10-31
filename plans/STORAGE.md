# Durable Storage

The persistence stack is layered: a media model at the bottom, then explicit
record/commit primitives, then high-level history/query/persist/update services.
All formats are little-endian unless noted. CRC is the atomic commit point — a
torn write fails the CRC and leaves the previous generation valid.

```
history / query / persist / update        (high-level services)
        |
config_store / revision / append_log      (commit & recovery)
        |
record (magic/version/len/CRC)            (explicit encoding)
        |
media (NOR / FRAM / SD / MCU flash)       (byte model + fault injection)
```

## 1. `media` — media kinds and fault injection

`irr_media_t` wraps a backing byte array and models four kinds:

| Kind | Erase | Program | Notes |
| --- | --- | --- | --- |
| `IRR_MEDIA_NOR` | 0xFF | clear bits only | aligned to `erase_size` |
| `IRR_MEDIA_FRAM` | 0xFF | byte-writable, no erase needed | `erase_size=1` |
| `IRR_MEDIA_SD` | 0xFF | block-aligned overwrite | aligned to `erase_size` |
| `IRR_MEDIA_MCU_FLASH` | 0xFF | page erase + clear-bit program | aligned |

`irr_fault_injector_t` can fail any read/write/erase at a chosen offset, or tear a
write after N bytes, to verify recovery at every boundary.

## 2. `record` — explicit record encoding

```
[0..3]   magic 0x49525244 ("IRRD")
[4..5]   version (u16)
[6..7]   payload length (u16)
[8..]    payload
[..]     CRC24 over header+payload, 3 bytes big-endian
```

`IRR_RECORD_MAX_PAYLOAD = 48`. Decode is lenient about trailing padding (fixed
slots) but strict about magic/version/length/CRC.

## 3. `config_store` — two-slot torn-safe commit

Two 64-byte slots (`slot_a`, `slot_b`). Each holds one record whose payload is
`[commit counter u32][user config]`. Commit writes the new record (incremented
counter) to the inactive slot; the CRC is the commit point. Recovery selects the
valid slot with the highest counter. `IRR_CONFIG_MAX_SIZE = 44` (48 − 4).

## 4. `revision` — staged config + unarmed fallback

The config blob is `[revision u32][armed u8][data...]`. A change is staged,
committed to the store, then reconciled by read-back; any mismatch or media
failure leaves the system unarmed (safe), which is itself persisted.

## 5. `append_log` — linear append log

17-byte entries: `[id u32][kind u8][len u8][data 8][CRC24 3]`. Recovery keeps the
leading contiguous valid run and discards a torn tail. Bounded (no wrap).

## 6. `history` — bounded ring store

24-byte entries, ring of `slot_count` slots:

```
[0..3]   seq (u32)
[4]      channel (u8)   (TELEMETRY=0, EVENT=1, CHECKRUN=2)
[5]      flags (u8)     (bit0 TIME_VALID, bit1 SAMPLE_VALID)
[6..13]  ts_epoch (i64)  UTC epoch seconds (meaningful iff TIME_VALID)
[14..17] value (i32)     scaled reading
[18..20] CRC24 over [0..18] big-endian
[21..23] reserved 0xFF
```

- `recover` scans the ring, computes `next_seq`/`head`, and counts `gaps`
  (corrupted/unreadable slots) separately from `evicted` (ring-wrap discard).
- `append` erases+writes the next slot, wraps with eviction, and heals/replaces a
  corrupted slot. A failed append leaves the slot erased (retransmit-safe).
- `oldest_slot`/`read_physical` support gap-aware linear iteration.

## 7. `query` — bounded queries over `history`

- `irr_query_range(channel, start, end, cursor, out, out_len, &next_cursor)`:
  half-open `[start, end)` over samples with a trusted epoch, in append order;
  cursor is an index (oldest=0), `next_cursor` = cursor + emitted.
- `irr_query_aggregate(channel, start, end, bucket_sec, out, out_len, &uncertain)`:
  exact bucket edges `start + i*bucket_sec`; per bucket `count/min/max/sum/gaps`;
  invalid samples increment `gaps` (never averaged); uncertain-time samples are
  counted into `uncertain` and never bucketed. `irr_query_bucket_mean` = sum/count.

## 8. `persist` — identity/water/counter snapshot

41-byte blob committed through `config_store`:

```
[0..7]   serial (8 bytes, NUL-padded)
[8..11]  calibration_revision (u32)
[12..19] water_available_ul (u64)
[20]     flags (bit0 water_valid, bit1 time_valid)
[21..24] pump_cycles (u32)
[25..28] valve_cycles (u32)
[29..32] pump_runtime_s (u32)
[33..40] lifetime_volume_ul (u64)
```

A load with no valid slot returns defaults with `identity_valid=false` (partial
history, not fabricated identity).

## 9. `update` — chunked staged transfer

Durable 21-byte state blob committed through `config_store`:

```
[0..3]   role, [4..7] version, [8..11] length, [12..15] hash,
[16..19] received, [20] state (0 idle, 1 staging, 2 active)
```

The image bytes are staged to a fixed media region; the running CRC32 resumes
from the bitwise complement of the stored finalized hash. States: IDLE → STAGING
(durable progress) → VERIFIED (in-memory) → ACTIVE (durable). Wrong role/version/
length/hash are rejected; an interrupted transfer resumes from `received`.

## 10. Capacity notes

- WC host durable regions (S39): fixed config/update/history/settings layout,
  then a two-slot per-zone region (36 packed 44-byte records + CRC24), then a
  two-slot WiFi credential region (SSID 32 + passphrase 64 + CRC24), then the
  long-term SD history ring (`IRR_WC_API_SD_HISTORY_SLOTS = 144000`, 24 B
  entries). The host SD substitute is a file-backed `IRR_MEDIA_SD` image with
  byte-addressable erase (real SD needs a block-aware history layer).
- FRAM (PC): 128 KiB; NOR (W25Q16): 2 MiB; SD holds ≥100 days at the configured
  cadence (sized by ring capacity = samples/day × days; see `IRR_WC_API_HISTORY_SLOTS`).
- The 100-day budget is a ring-sizing concern, verified by the fast-population
  test (`test_history`), not a live 100-day replay.
