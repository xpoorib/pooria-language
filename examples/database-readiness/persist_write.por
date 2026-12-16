# Process 1 of the persistence proof: create the database, write
# records (direct + transactional), close cleanly. A SEPARATE process
# (persist_read.por) reopens and validates them - see integration.sh
# db-persist-write / db-persist-read.
use "db".
use Binary.
use Conversion.
use Files.

let base as Text be Files.env_or("POR_DB_TMP", Files.temp_dir()).
let path as Text be Files.join(base, "persist.db").

if Files.exists(path) then
  Files.remove(path).
end
if Files.exists(path + ".wal") then
  Files.remove(path + ".wal").
end
if Files.exists(path + ".idx") then
  Files.remove(path + ".idx").
end

let d be db.open_db(path).
db.put(d, "alpha", Binary.str_bytes("first record")).
db.put(d, "beta", Binary.str_bytes("second record")).
db.begin(d).
db.put(d, "gamma", Binary.str_bytes("tx record")).
db.commit(d).
db.close_db(d).
print("wrote 3 records").
