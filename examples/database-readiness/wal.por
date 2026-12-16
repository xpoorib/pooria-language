# Write-ahead log: append-only file of length-prefixed records with
# CRC-32. Recovery scans committed transactions and truncates any
# torn tail - the classic WAL discipline, in POORIA.
#
# Record layout (little-endian):
#   [0..3]   lsn u32
#   [4]      type u8: 1 begin, 2 page, 3 commit, 4 rollback
#   [5..8]   page_no u32 (0 for begin/commit/rollback)
#   [9..10]  payload length u16
#   [11..]   payload
#   [last 4] CRC-32 of everything before it
use "dbutil".
use Binary.
use Collections.
use Conversion.

let WAL_BEGIN as Int be 1.
let WAL_PAGE as Int be 2.
let WAL_COMMIT as Int be 3.
let WAL_ROLLBACK as Int be 4.

function wal_header_len() as Int
  return 11.
end

function wal_append(h as Int, lsn as Int, typ as Int, page_no as Int, payload as List[Any]) as Int
  let rec as List[Any] be [].
  dbutil.append_all(rec, Binary.encode_int(lsn, 4, false, true)).
  dbutil.append_all(rec, Binary.encode_int(typ, 1, false, true)).
  dbutil.append_all(rec, Binary.encode_int(page_no, 4, false, true)).
  dbutil.append_all(rec, Binary.encode_int(len(payload), 2, false, true)).
  dbutil.append_all(rec, payload).
  dbutil.append_all(rec, Binary.encode_int(dbutil.crc(rec), 4, false, true)).
  let at as Int be Binary.size(h).
  Binary.write_at(h, at, rec).
  return at + len(rec).
end

# Scan the log. Returns a list of records:
#   [lsn, type, page_no, payload]  (payload = [] for non-page types)
# Stops at the first torn/invalid record; the caller truncates there.
function wal_scan(h as Int) as List[Any]
  let out as List[Any] be [].
  let total as Int be Binary.size(h).
  let pos as Int be 0.
  let bad be false.
  while not bad and pos + 15 <= total do
    let head be Binary.read_at(h, pos, 11).
    if len(head) != 11 then
      set bad to true.
    else
      let lsn as Int be dbutil.u32(head, 0).
      let typ as Int be Conversion.expect_int(head[4]).
      let pno as Int be dbutil.u32(head, 5).
      let plen as Int be dbutil.u16(head, 9).
      let rest be Binary.read_at(h, pos + 11, plen + 4).
      if len(rest) != plen + 4 then
        set bad to true.
      else
        let body be dbutil.slice(head, 0, 11).
        dbutil.append_all(body, dbutil.slice(rest, 0, plen)).
        let want as Int be dbutil.u32(rest, plen).
        if want != dbutil.crc(body) then
          set bad to true.
        else if typ < WAL_BEGIN or typ > WAL_ROLLBACK then
          set bad to true.
        else
          Collections.push(out, [lsn, typ, pno, dbutil.slice(rest, 0, plen)]).
          set pos to pos + 11 + plen + 4.
        end
      end
    end
  end
  # return [records, valid_end] so the caller can truncate the tail
  Collections.push(out, [-1, 0, pos, []]).
  return out.
end

# Replay committed transactions. Returns [page_images, valid_end]
# where page_images is a list of [page_no, bytes] from committed txs
# (last writer wins), and valid_end is the offset to truncate at.
function wal_replay(h as Int) as List[Any]
  let scanned be wal_scan(h).
  let last as Int be len(scanned) - 1.
  let valid_end as Int be Conversion.expect_int(scanned[last][2]).
  let imgs as List[Any] be [].
  let open be false.
  let pending as List[Any] be [].
  let i be 0.
  while i < last do
    let rec be scanned[i].
    let typ as Int be Conversion.expect_int(rec[1]).
    if typ == WAL_BEGIN then
      set open to true.
      set pending to [].
    else if typ == WAL_PAGE and open then
      Collections.push(pending, [rec[2], rec[3]]).
    else if typ == WAL_COMMIT and open then
      let j be 0.
      while j < len(pending) do
        Collections.push(imgs, pending[j]).
        set j to j + 1.
      end
      set open to false.
      set pending to [].
    else if typ == WAL_ROLLBACK then
      set open to false.
      set pending to [].
    end
    set i to i + 1.
  end
  return [imgs, valid_end].
end
