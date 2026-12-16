# Key-value database on the page store: persistent hash index,
# write-ahead log, transactions (commit/rollback), crash recovery
# and integrity verification. Single-process, single-threaded - an
# honest readiness proof, not a production DBMS.
use "dbutil".
use "page".
use "store".
use "index".
use "wal".
use Binary.
use Collections.
use Conversion.
use Files.

type Dirty { no as Int, bytes as List[Any] }

let last_recovery as Int be 0.

type Db { h as Int, wh as Int, path as Text, idx_path as Text, wal_path as Text, dirty as List[Dirty], idx_ops as List[Any], tx_open as Bool }

function db_wal_path(path as Text) as Text
  return path + ".wal".
end

function db_idx_path(path as Text) as Text
  return path + ".idx".
end

function open_db(path as Text) as Db
  let fresh as Bool be not Files.exists(path).
  if fresh then
    store.store_create(path).
    index.idx_create(db_idx_path(path)).
    let wh0 be Binary.open(db_wal_path(path), "write").
    Binary.close(wh0).
  end
  let h as Int be store.store_open(path).
  let wh as Int be Binary.open(db_wal_path(path), "update").
  let db be Db { h: h, wh: wh, path: path, idx_path: db_idx_path(path), wal_path: db_wal_path(path), dirty: [], idx_ops: [], tx_open: false }.
  set last_recovery to recover(db).
  return db.
end

function close_db(db as Db) as Void
  Binary.sync(db.h).
  Binary.sync(db.wh).
  Binary.close(db.h).
  Binary.close(db.wh).
end

# Overlay-aware page read: dirty (uncommitted) images win.
function get_page(db as Db, no as Int) as List[Any]
  let i be 0.
  while i < len(db.dirty) do
    let d be db.dirty[i].
    if Conversion.expect_int(d.no) == no then
      return d.bytes.
    end
    set i to i + 1.
  end
  return store.store_read_page(db.h, no).
end

function put_page(db as Db, no as Int, p as List[Any]) as Void
  if db.tx_open then
    let i be 0.
    let found be false.
    while i < len(db.dirty) do
      let d be db.dirty[i].
      if Conversion.expect_int(d.no) == no then
        set d.bytes to p.
        set found to true.
        set i to len(db.dirty).
      else
        set i to i + 1.
      end
    end
    if not found then
      Collections.push(db.dirty, Dirty { no: no, bytes: p }).
    end
  else
    store.store_write_page(db.h, no, p).
  end
end

# Index updates follow the transaction: stashed while a tx is open,
# applied after the pages are durable (commit) or discarded (rollback).
function idx_touch(db as Db, kind as Int, key as Text, no as Int, slot as Int) as Void
  if db.tx_open then
    Collections.push(db.idx_ops, [kind, key, no, slot]).
  else if kind == 1 then
    index.idx_put(db.idx_path, key, no, slot).
  else
    index.idx_remove(db.idx_path, key).
  end
end

function idx_apply(db as Db) as Void
  let i be 0.
  while i < len(db.idx_ops) do
    let op be db.idx_ops[i].
    let kind as Int be Conversion.expect_int(op[0]).
    let key as Text be Conversion.expect_text(op[1]).
    if kind == 1 then
      index.idx_put(db.idx_path, key, Conversion.expect_int(op[2]), Conversion.expect_int(op[3])).
    else
      index.idx_remove(db.idx_path, key).
    end
    set i to i + 1.
  end
  set db.idx_ops to [].
end

function begin(db as Db) as Void
  if db.tx_open then
    raise "transaction already open".
  end
  set db.dirty to [].
  set db.idx_ops to [].
  set db.tx_open to true.
  wal.wal_append(db.wh, 0, wal.WAL_BEGIN, 0, []).
end

function commit(db as Db) as Void
  if not db.tx_open then
    raise "no open transaction".
  end
  let i be 0.
  while i < len(db.dirty) do
    let d be db.dirty[i].
    wal.wal_append(db.wh, 0, wal.WAL_PAGE, Conversion.expect_int(d.no), d.bytes).
    set i to i + 1.
  end
  wal.wal_append(db.wh, 0, wal.WAL_COMMIT, 0, []).
  Binary.sync(db.wh).
  idx_apply(db).
  let j be 0.
  while j < len(db.dirty) do
    let d be db.dirty[j].
    store.store_write_page(db.h, Conversion.expect_int(d.no), d.bytes).
    set j to j + 1.
  end
  Binary.sync(db.h).
  set db.dirty to [].
  set db.tx_open to false.
end

function rollback(db as Db) as Void
  if not db.tx_open then
    raise "no open transaction".
  end
  wal.wal_append(db.wh, 0, wal.WAL_ROLLBACK, 0, []).
  Binary.sync(db.wh).
  set db.dirty to [].
  set db.idx_ops to [].
  set db.tx_open to false.
end

# Record format v1 (documented in README):
#   [0]      version u8 (currently 1)
#   [1..2]   key length u16
#   [3..4]   value length u16
#   [5..]    key bytes, value bytes
#   [last 4] CRC-32 of every preceding byte
let RECORD_VERSION as Int be 1.

function make_record(key as Text, val as List[Any]) as List[Any]
  let kb be Binary.str_bytes(key).
  let r as List[Any] be [].
  dbutil.append_all(r, dbutil.zeros(5)).
  dbutil.append_all(r, kb).
  dbutil.append_all(r, val).
  set r[0] to RECORD_VERSION.
  dbutil.set_u16(r, 1, len(kb)).
  dbutil.set_u16(r, 3, len(val)).
  dbutil.append_all(r, Binary.encode_int(dbutil.crc(r), 4, false, true)).
  return r.
end

# Structural + version + CRC validation. Unknown versions and any
# malformation return false - never a partial/trusted read.
function record_ok(r as List[Any]) as Bool
  if len(r) < 9 then
    return false.
  end
  if r[0] != RECORD_VERSION then
    return false.
  end
  let klen as Int be dbutil.u16(r, 1).
  let vlen as Int be dbutil.u16(r, 3).
  if len(r) != 5 + klen + vlen + 4 then
    return false.
  end
  let want as Int be dbutil.u32(r, len(r) - 4).
  return want == dbutil.crc(dbutil.slice(r, 0, len(r) - 4)).
end

function record_value(r as List[Any]) as List[Any]
  let klen as Int be dbutil.u16(r, 1).
  let vlen as Int be dbutil.u16(r, 3).
  return dbutil.slice(r, 5 + klen, vlen).
end

# Store a record: replace in place, else first-fit page, else alloc.
function put(db as Db, key as Text, val as List[Any]) as Bool
  let rec be make_record(key, val).
  let loc be index.idx_get(db.idx_path, key).
  if len(loc) > 0 then
    let no as Int be Conversion.expect_int(loc[0]).
    let slot as Int be Conversion.expect_int(loc[1]).
    let p be get_page(db, no).
    page.page_delete(p, slot).
    if not page.page_add(p, rec) then
      return false.
    end
    let new_slot as Int be page.page_count(p) - 1.
    page.page_seal(p).
    put_page(db, no, p).
    idx_touch(db, 1, key, no, new_slot).
    return true.
  end
  let count as Int be store.store_page_count(db.h).
  let no2 as Int be 1.
  let placed be false.
  while not placed and no2 < count do
    let p2 be get_page(db, no2).
    if page.page_add(p2, rec) then
      let slot2 as Int be page.page_count(p2) - 1.
      page.page_seal(p2).
      put_page(db, no2, p2).
      idx_touch(db, 1, key, no2, slot2).
      set placed to true.
    else
      set no2 to no2 + 1.
    end
  end
  if not placed then
    let no3 as Int be store.store_alloc(db.h).
    let p3 be page.page_new(no3).
    if not page.page_add(p3, rec) then
      return false.
    end
    let slot3 as Int be page.page_count(p3) - 1.
    page.page_seal(p3).
    put_page(db, no3, p3).
    idx_touch(db, 1, key, no3, slot3).
    set placed to true.
  end
  return placed.
end

# [1, value] when present, [0, []] when absent, [-1, []] on corrupt.
function get(db as Db, key as Text) as List[Any]
  let loc be index.idx_get(db.idx_path, key).
  if len(loc) == 0 then
    return [0, []].
  end
  let no as Int be Conversion.expect_int(loc[0]).
  let slot as Int be Conversion.expect_int(loc[1]).
  let p be get_page(db, no).
  let r be page.page_get(p, slot).
  if not record_ok(r) then
    return [-1, []].
  end
  return [1, record_value(r)].
end

function delete(db as Db, key as Text) as Bool
  let loc be index.idx_get(db.idx_path, key).
  if len(loc) == 0 then
    return false.
  end
  let no as Int be Conversion.expect_int(loc[0]).
  let slot as Int be Conversion.expect_int(loc[1]).
  let p be get_page(db, no).
  page.page_delete(p, slot).
  page.page_seal(p).
  put_page(db, no, p).
  idx_touch(db, 2, key, 0, 0).
  return true.
end

# Apply any committed-but-unapplied WAL images, then truncate the log.
# Returns the number of page images replayed.
function recover(db as Db) as Int
  let res be wal.wal_replay(db.wh).
  let imgs be res[0].
  let valid_end as Int be Conversion.expect_int(res[1]).
  let n as Int be len(imgs).
  let i be 0.
  while i < n do
    let img be imgs[i].
    store.store_write_page(db.h, Conversion.expect_int(img[0]), Conversion.expect_list(img[1])).
    set i to i + 1.
  end
  # checkpoint: every committed image is durable in the store, so the
  # log restarts empty (redo is idempotent, so replay-then-reset is safe)
  Binary.truncate(db.wh, 0).
  Binary.sync(db.wh).
  Binary.sync(db.h).
  return n.
end

# Verify header + every page CRC. Returns [ok_pages, bad_pages].
function integrity(db as Db) as List[Any]
  let count as Int be store.store_page_count(db.h).
  let ok as Int be 0.
  let bad as Int be 0.
  let no as Int be 0.
  while no < count do
    let p be store.store_read_page(db.h, no).
    if no == 0 then
      if len(p) == 4096 and p[0] == 80 and p[1] == 79 and p[2] == 68 and p[3] == 66 then
        if dbutil.u32(p, 13) == dbutil.crc(dbutil.slice(p, 0, 13)) then
          set ok to ok + 1.
        else
          set bad to bad + 1.
        end
      else
        set bad to bad + 1.
      end
    else if page.page_verify(p, no) then
      set ok to ok + 1.
    else
      set bad to bad + 1.
    end
    set no to no + 1.
  end
  return [ok, bad].
end
