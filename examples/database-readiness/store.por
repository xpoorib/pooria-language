# Database file: header page (page 0) + data pages. The header is
# rewritten on allocation and flushed durably with Binary.sync.
# Layout of page 0:
#   [0..4]   "PODB1"
#   [5..8]   page size u32 (4096)
#   [9..12]  page count u32 (includes header)
#   [13..16] CRC-32 of [0..12]
use "dbutil".
use Binary.

let STORE_MAGIC as Int be 1195725396.

function store_create(path as Text) as Int
  let h be Binary.open(path, "write").
  let head be dbutil.zeros(4096).
  set head[0] to 80.
  set head[1] to 79.
  set head[2] to 68.
  set head[3] to 66.
  set head[4] to 49.
  dbutil.set_u32(head, 5, 4096).
  dbutil.set_u32(head, 9, 1).
  dbutil.set_u32(head, 13, dbutil.crc(dbutil.slice(head, 0, 13))).
  Binary.write(h, head).
  Binary.sync(h).
  Binary.close(h).
  return 1.
end

function store_open(path as Text) as Int
  let h be Binary.open(path, "update").
  let head be Binary.read_at(h, 0, 4096).
  if len(head) != 4096 or head[0] != 80 or head[1] != 79 or head[2] != 68 or head[3] != 66 or head[4] != 49 then
    Binary.close(h).
    raise "bad database header".
  end
  let want as Int be dbutil.u32(head, 13).
  if want != dbutil.crc(dbutil.slice(head, 0, 13)) then
    Binary.close(h).
    raise "database header checksum mismatch".
  end
  if dbutil.u32(head, 5) != 4096 then
    Binary.close(h).
    raise "unsupported page size".
  end
  return h.
end

function store_page_count(h as Int) as Int
  let head be Binary.read_at(h, 0, 4096).
  return dbutil.u32(head, 9).
end

function store_write_header(h as Int, count as Int) as Void
  let head be Binary.read_at(h, 0, 4096).
  dbutil.set_u32(head, 9, count).
  dbutil.set_u32(head, 13, dbutil.crc(dbutil.slice(head, 0, 13))).
  Binary.write_at(h, 0, head).
  Binary.flush(h).
end

function store_read_page(h as Int, no as Int) as List[Any]
  let off as Int be no * 4096.
  let p be Binary.read_at(h, off, 4096).
  if len(p) != 4096 then
    raise "short page read".
  end
  return p.
end

function store_write_page(h as Int, no as Int, p as List[Any]) as Void
  Binary.write_at(h, no * 4096, p).
  Binary.flush(h).
end

# Append a fresh zeroed page and return its number.
function store_alloc(h as Int) as Int
  let count as Int be store_page_count(h).
  let p be dbutil.zeros(4096).
  set p[0] to 80.
  set p[1] to 79.
  set p[2] to 68.
  set p[3] to 69.
  dbutil.set_u32(p, 4, count).
  Binary.write_at(h, count * 4096, p).
  store_write_header(h, count + 1).
  Binary.sync(h).
  return count.
end
