# POORIA Database Readiness

Proof that POORIA can implement a persistent database engine in the
language itself. **This is a readiness demonstration, not a
production DBMS** — single-process, single-threaded, no locking, no
concurrency control.

Run it:

```sh
por run examples/database-readiness/demo.por
```

The cross-process persistence proof runs via `tests/integration.sh`
(`db-persist-write` then `db-persist-read`), and the whole directory
is gated by `tests/examples.sh` (every file must type-check; the demo
must print `ALL OK`).

## What it proves (all executable, asserted by `tests/integration.sh`)

| # | Capability | Where |
|---|---|---|
| 1 | Binary database file creation (header page + CRC) | `store.por` |
| 2 | Page creation and reading (4096-byte slotted pages) | `page.por` |
| 3 | Record serialization/deserialization (length-prefixed + CRC) | `db.por` `make_record`/`record_ok` |
| 4 | Persistent key-value storage surviving process restart | `db.por` `put`/`get`, demo step 4 |
| 4b | **Separate-process** reopen + recovery (write in one `por run`, read in another) | `persist_write.por` → `persist_read.por`, integration `db-persist-*` |
| 5 | Basic index (64-bucket hash → page/slot) | `index.por` |
| 6 | Transaction commit and rollback (buffered pages + stashed index ops) | `db.por` `begin`/`commit`/`rollback` |
| 7 | Recovery-oriented WAL records (redo committed, drop torn tail) | `wal.por`, `db.por` `recover` |
| 8 | Data integrity checks (per-page CRC-32, corruption detected) | `page.por` `page_verify`, `db.por` `integrity` |

## Design

- **Pages**: 4096 bytes; header (magic, page no, slot count, record
  area end), slot directory growing up, records packed from the end,
  CRC-32 over the first 4092 bytes.
- **Records (format v1)**: `[version u8=1][klen u16][vlen u16]
  [key][value][crc32]`. `record_ok` rejects unknown versions,
  length mismatches and CRC failures — malformed data returns a
  controlled miss, never a partial read.
- **Index**: separate file, 64 buckets, each bucket a slotted page;
  entries map key → (page, slot).
- **WAL**: append-only, `[lsn][type][page_no][plen][payload][crc32]`
  with types begin/page/commit/rollback. Recovery replays committed
  transactions (redo, idempotent), then checkpoints the log to empty.
  A torn tail (short or corrupt record) is truncated, never fatal.
- **Commit order**: WAL durable → index applied → pages written →
  durable. Every crash window is consistent with redo recovery.
- **Durability**: `Binary.sync` (fflush + fsync) at commit boundaries.

## Honest limitations

- Single process, single thread: no file locking, no latch/mutex
  layer, no isolation levels beyond read-your-writes in a tx.
- No query language, no secondary indexes, no compaction/VACUUM.
- Non-transactional `put` writes pages directly (no WAL redo path).
- Index updates inside a transaction are stashed in memory and lost
  on crash before commit — correct, but only because the index is
  rebuilt from committed entries at commit time.
- Buffer pool / B+tree / LRU are out of scope here (they belong to
  the future `pooria-db` repository; this example proves the language
  and stdlib can express the primitives).
