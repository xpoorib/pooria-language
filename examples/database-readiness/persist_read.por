# Process 2 of the persistence proof: reopen the file written by
# persist_write.por in a previous process, recover from the WAL,
# validate every record (version + CRC) and the per-page integrity.
use "db".
use Binary.
use Conversion.
use Files.

let base as Text be Files.env_or("POR_DB_TMP", Files.temp_dir()).
let path as Text be Files.join(base, "persist.db").

let d be db.open_db(path).

let a be db.get(d, "alpha").
if Conversion.expect_int(a[0]) == 1 then
  print("alpha=" + Binary.bytes_str(Conversion.expect_list(a[1]))).
else
  print("alpha=MISSING").
end

let b be db.get(d, "beta").
if Conversion.expect_int(b[0]) == 1 then
  print("beta=" + Binary.bytes_str(Conversion.expect_list(b[1]))).
else
  print("beta=MISSING").
end

let g be db.get(d, "gamma").
if Conversion.expect_int(g[0]) == 1 then
  print("gamma=" + Binary.bytes_str(Conversion.expect_list(g[1]))).
else
  print("gamma=MISSING").
end

let res be db.integrity(d).
let ok as Int be Conversion.expect_int(res[0]).
let bad as Int be Conversion.expect_int(res[1]).
print("integrity ok=" + to_text(ok) + " bad=" + to_text(bad)).
db.close_db(d).
print("ALL OK").
