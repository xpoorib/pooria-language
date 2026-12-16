# Database readiness proof: exercises pages, records, persistent
# key-value storage, a hash index, transactions, WAL recovery and
# integrity checks - all in POORIA, all executable with `por run`.
# Output is deterministic; tests/integration.sh asserts it exactly.
use "dbutil".
use "page".
use "store".
use "index".
use "wal".
use "db".
use Binary.
use Conversion.
use Files.

let path as Text be Files.join(Files.temp_dir(), "poready.db").

# fresh database every run
if Files.exists(path) then
  Files.remove(path).
end
if Files.exists(path + ".wal") then
  Files.remove(path + ".wal").
end
if Files.exists(path + ".idx") then
  Files.remove(path + ".idx").
end

# --- 1. binary database file creation ---------------------------------
let d1 be db.open_db(path).
print("1 create: " + to_text(Files.size(path)) + " bytes").

# --- 2. page creation and reading -------------------------------------
let no as Int be store.store_alloc(d1.h).
let pg be page.page_new(no).
page.page_add(pg, Binary.str_bytes("row-one")).
page.page_seal(pg).
store.store_write_page(d1.h, no, pg).
let back be store.store_read_page(d1.h, no).
print("2 page: " + to_text(page.page_count(back)) + " " + Binary.bytes_str(page.page_get(back, 0))).

# --- 3. record serialization / deserialization ------------------------
let rec be db.make_record("k", Binary.str_bytes("v")).
print("3 record: ok=" + to_text(db.record_ok(rec)) + " value=" + Binary.bytes_str(db.record_value(rec))).

# --- 4. persistent key-value storage (survives reopen) ----------------
db.put(d1, "user:1", Binary.str_bytes("alice")).
db.put(d1, "counter", Binary.encode_int(42, 4, false, true)).
db.close_db(d1).
let d2 be db.open_db(path).
let got be db.get(d2, "user:1").
print("4 reopen: " + Binary.bytes_str(Conversion.expect_list(got[1])) + " counter=" + to_text(Binary.decode_int(Conversion.expect_list(db.get(d2, "counter")[1]), 0, 4, false, true))).

# --- 5. basic index ----------------------------------------------------
let loc be index.idx_get(d2.idx_path, "user:1").
print("5 index: page=" + to_text(Conversion.expect_int(loc[0])) + " slot=" + to_text(Conversion.expect_int(loc[1]))).

# --- 6. transaction commit and rollback -------------------------------
db.begin(d2).
db.put(d2, "txkey", Binary.str_bytes("committed")).
db.commit(d2).
db.begin(d2).
db.put(d2, "ghost", Binary.str_bytes("never lands")).
db.rollback(d2).
let c1 be db.get(d2, "txkey").
let c2 be db.get(d2, "ghost").
print("6 tx: commit=" + to_text(c1[0] == 1) + " rollback_absent=" + to_text(c2[0] == 0)).

# --- 7. crash recovery: WAL committed, pages not yet applied -----------
db.begin(d2).
db.put(d2, "crashkey", Binary.str_bytes("survived")).
let d be d2.dirty[0].
wal.wal_append(d2.wh, 0, wal.WAL_PAGE, Conversion.expect_int(d.no), d.bytes).
wal.wal_append(d2.wh, 0, wal.WAL_COMMIT, 0, []).
Binary.sync(d2.wh).
let slot as Int be page.page_count(d.bytes) - 1.
index.idx_put(d2.idx_path, "crashkey", Conversion.expect_int(d.no), slot).
# simulate the crash: in-memory dirty state is lost, WAL is durable
db.close_db(d2).
let d3 be db.open_db(path).
let ck be db.get(d3, "crashkey").
print("7 recovery: replayed=" + to_text(db.last_recovery) + " crashkey=" + Binary.bytes_str(Conversion.expect_list(ck[1]))).

# --- 7b. torn WAL tail is dropped, not fatal --------------------------
let wh be Binary.open(d3.wal_path, "update").
Binary.write_at(wh, Binary.size(wh), [1, 2, 3]).
Binary.close(wh).
db.close_db(d3).
let d4 be db.open_db(path).
let ck2 be db.get(d4, "crashkey").
print("7b torn tail: replayed=" + to_text(db.last_recovery) + " crashkey=" + Binary.bytes_str(Conversion.expect_list(ck2[1]))).

# --- 8. data integrity checks -----------------------------------------
let res be db.integrity(d4).
let ok0 as Int be Conversion.expect_int(res[0]).
let bad0 as Int be Conversion.expect_int(res[1]).
# corrupt one data byte, then detect it
Binary.write_at(d4.h, 4096 + 100, [255, 254, 253]).
Binary.flush(d4.h).
let res2 be db.integrity(d4).
let bad1 as Int be Conversion.expect_int(res2[1]).
db.close_db(d4).
print("8 integrity: ok=" + to_text(ok0) + " bad_before=" + to_text(bad0) + " bad_after_corrupt=" + to_text(bad1)).

print("ALL OK").
