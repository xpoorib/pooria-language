# Basic persistent hash index: 64 buckets, each bucket a slotted
# page in the index file (reuses page.por). Entry record:
#   [key_len u16][key bytes][page_no u32][slot u16]
use "dbutil".
use "page".
use Binary.
use Collections.

let IDX_BUCKETS as Int be 64.

function idx_create(path as Text) as Void
  let h be Binary.open(path, "write").
  let head be dbutil.zeros(4096).
  set head[0] to 80.
  set head[1] to 73.
  set head[2] to 68.
  set head[3] to 88.
  dbutil.set_u32(head, 4, IDX_BUCKETS).
  Binary.write(h, head).
  let i as Int be 1.
  while i <= IDX_BUCKETS do
    let pg be page.page_new(i).
    page.page_seal(pg).
    Binary.write(h, pg).
    set i to i + 1.
  end
  Binary.sync(h).
  Binary.close(h).
end

function idx_bucket_page(key as Text) as Int
  return 1 + dbutil.bucket_of(key, IDX_BUCKETS).
end

function idx_entry(key as Text, page_no as Int, slot as Int) as List[Any]
  let kb be Binary.str_bytes(key).
  let e as List[Any] be [].
  dbutil.append_all(e, dbutil.zeros(2)).
  dbutil.append_all(e, kb).
  dbutil.append_all(e, Binary.encode_int(page_no, 4, false, true)).
  dbutil.append_all(e, Binary.encode_int(slot, 2, false, true)).
  dbutil.set_u16(e, 0, len(kb)).
  return e.
end

function idx_put(path as Text, key as Text, page_no as Int, slot as Int) as Void
  let h be Binary.open(path, "update").
  let bno as Int be idx_bucket_page(key).
  let p be store_read_idx(h, bno).
  # replace an existing entry for the same key, else append
  let n as Int be page.page_count(p).
  let entry be idx_entry(key, page_no, slot).
  let replaced be false.
  let i be 0.
  while i < n do
    let rec be page.page_get(p, i).
    if len(rec) >= 2 and dbutil.u16(rec, 0) == len(Binary.str_bytes(key)) then
      let klen as Int be dbutil.u16(rec, 0).
      if dbutil.eq_bytes(dbutil.slice(rec, 2, klen), Binary.str_bytes(key)) then
        page.page_delete(p, i).
        page.page_add(p, entry).
        set replaced to true.
        set i to n.
      else
        set i to i + 1.
      end
    else
      set i to i + 1.
    end
  end
  if not replaced then
    page.page_add(p, entry).
  end
  page.page_seal(p).
  Binary.write_at(h, bno * 4096, p).
  Binary.sync(h).
  Binary.close(h).
end

# Returns [page_no, slot] or [] when the key is absent.
function idx_get(path as Text, key as Text) as List[Any]
  let h be Binary.open(path, "read").
  let bno as Int be idx_bucket_page(key).
  let p be store_read_idx(h, bno).
  Binary.close(h).
  let kb be Binary.str_bytes(key).
  let n as Int be page.page_count(p).
  let i be 0.
  while i < n do
    let rec be page.page_get(p, i).
    if len(rec) >= 2 then
      let klen as Int be dbutil.u16(rec, 0).
      if klen == len(kb) and dbutil.eq_bytes(dbutil.slice(rec, 2, klen), kb) then
        return [dbutil.u32(rec, 2 + klen), dbutil.u16(rec, 6 + klen)].
      end
    end
    set i to i + 1.
  end
  return [].
end

function idx_remove(path as Text, key as Text) as Bool
  let h be Binary.open(path, "update").
  let bno as Int be idx_bucket_page(key).
  let p be store_read_idx(h, bno).
  let kb be Binary.str_bytes(key).
  let n as Int be page.page_count(p).
  let removed be false.
  let i be 0.
  while i < n do
    let rec be page.page_get(p, i).
    if len(rec) >= 2 and dbutil.u16(rec, 0) == len(kb) then
      let klen as Int be dbutil.u16(rec, 0).
      if dbutil.eq_bytes(dbutil.slice(rec, 2, klen), kb) then
        page.page_delete(p, i).
        set removed to true.
        set i to n.
      else
        set i to i + 1.
      end
    else
      set i to i + 1.
    end
  end
  if removed then
    page.page_seal(p).
    Binary.write_at(h, bno * 4096, p).
    Binary.sync(h).
  end
  Binary.close(h).
  return removed.
end

# Index files reuse the page layout; read a bucket page by number.
function store_read_idx(h as Int, no as Int) as List[Any]
  let p be Binary.read_at(h, no * 4096, 4096).
  if len(p) != 4096 then
    raise "short index page read".
  end
  return p.
end
