# Slotted page: 4096 bytes, records packed from the end, slot
# directory after the header, CRC-32 over the first 4092 bytes.
# Layout:
#   [0..3]   magic 0x50414745 ("PAGE")
#   [4..7]   page number
#   [8..9]   slot count
#   [10..11] record area end (start offset of the packed records)
#   [12..]   slots: (offset u16, length u16) each
#   [rec_end..4092) packed records, grown downwards
#   [4092..4095] CRC-32 of bytes [0..4091]
use "dbutil".
use Collections.

let PAGE_SIZE as Int be 4096.
let PAGE_USABLE as Int be 4092.
let PAGE_MAGIC as Int be 1346454341.

function page_new(no as Int) as List[Any]
  let p be dbutil.zeros(PAGE_SIZE).
  dbutil.set_u32(p, 0, PAGE_MAGIC).
  dbutil.set_u32(p, 4, no).
  dbutil.set_u16(p, 8, 0).
  dbutil.set_u16(p, 10, PAGE_USABLE).
  return p.
end

function page_count(p as List[Any]) as Int
  return dbutil.u16(p, 8).
end

function page_free(p as List[Any]) as Int
  let dir_end as Int be 12 + 4 * page_count(p).
  return dbutil.u16(p, 10) - dir_end.
end

function page_get(p as List[Any], i as Int) as List[Any]
  let base as Int be 12 + 4 * i.
  let off as Int be dbutil.u16(p, base).
  let ln as Int be dbutil.u16(p, base + 2).
  if ln == 0 then
    return [].
  end
  return dbutil.slice(p, off, ln).
end

function page_add(p as List[Any], rec as List[Any]) as Bool
  let need as Int be 4 + len(rec).
  if page_free(p) < need then
    return false.
  end
  let n as Int be page_count(p).
  let rec_end as Int be dbutil.u16(p, 10) - len(rec).
  dbutil.set_u16(p, 10, rec_end).
  let i be 0.
  while i < len(rec) do
    set p[rec_end + i] to rec[i].
    set i to i + 1.
  end
  let base as Int be 12 + 4 * n.
  dbutil.set_u16(p, base, rec_end).
  dbutil.set_u16(p, base + 2, len(rec)).
  dbutil.set_u16(p, 8, n + 1).
  return true.
end

# Remove slot i by rebuilding the page with the remaining records.
function page_delete(p as List[Any], i as Int) as Bool
  let n as Int be page_count(p).
  if i < 0 or i >= n then
    return false.
  end
  let keep as List[List[Any]] be [].
  let j be 0.
  while j < n do
    if j != i then
      Collections.push(keep, page_get(p, j)).
    end
    set j to j + 1.
  end
  let no as Int be dbutil.u32(p, 4).
  let np be page_new(no).
  let k be 0.
  while k < len(keep) do
    page_add(np, keep[k]).
    set k to k + 1.
  end
  let t be 0.
  while t < PAGE_SIZE do
    set p[t] to np[t].
    set t to t + 1.
  end
  return true.
end

# Stamp the CRC so the page is ready for disk.
function page_seal(p as List[Any]) as Void
  let c as Int be dbutil.crc(dbutil.slice(p, 0, PAGE_USABLE)).
  dbutil.set_u32(p, PAGE_USABLE, c).
end

# Integrity: magic, page number sanity, CRC.
function page_verify(p as List[Any], want_no as Int) as Bool
  if len(p) != PAGE_SIZE then
    return false.
  end
  if dbutil.u32(p, 0) != PAGE_MAGIC then
    return false.
  end
  if want_no >= 0 and dbutil.u32(p, 4) != want_no then
    return false.
  end
  let c as Int be dbutil.u32(p, PAGE_USABLE).
  return c == dbutil.crc(dbutil.slice(p, 0, PAGE_USABLE)).
end
