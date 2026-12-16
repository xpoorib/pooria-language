# Byte helpers for the database-readiness example: little-endian
# fixed-width fields, buffers and CRC. Built on Binary (spec 12.10).
use Binary.
use Collections.
use Conversion.

function u16(b as List[Any], off as Int) as Int
  return Binary.decode_int(b, off, 2, false, true).
end

function u32(b as List[Any], off as Int) as Int
  return Binary.decode_int(b, off, 4, false, true).
end

function set_u16(b as List[Any], off as Int, v as Int) as Void
  let e be Binary.encode_int(v, 2, false, true).
  set b[off] to e[0].
  set b[off + 1] to e[1].
end

function set_u32(b as List[Any], off as Int, v as Int) as Void
  let e be Binary.encode_int(v, 4, false, true).
  set b[off] to e[0].
  set b[off + 1] to e[1].
  set b[off + 2] to e[2].
  set b[off + 3] to e[3].
end

function zeros(n as Int) as List[Any]
  let out as List[Any] be [].
  let i be 0.
  while i < n do
    Collections.push(out, 0).
    set i to i + 1.
  end
  return out.
end

function slice(b as List[Any], at as Int, count as Int) as List[Any]
  let out as List[Any] be [].
  let i be 0.
  while i < count do
    Collections.push(out, b[at + i]).
    set i to i + 1.
  end
  return out.
end

function append_all(dst as List[Any], src as List[Any]) as Void
  let i be 0.
  while i < len(src) do
    Collections.push(dst, src[i]).
    set i to i + 1.
  end
end

function eq_bytes(a as List[Any], b as List[Any]) as Bool
  if len(a) != len(b) then
    return false.
  end
  let i be 0.
  while i < len(a) do
    if a[i] != b[i] then
      return false.
    end
    set i to i + 1.
  end
  return true.
end

function crc(b as List[Any]) as Int
  return Binary.crc32(b).
end

# FNV-style string hash folded into bucket count (index use).
function bucket_of(key as Text, buckets as Int) as Int
  let bs be Binary.str_bytes(key).
  let h as Int be 2166136261.
  let i be 0.
  while i < len(bs) do
    set h to (h * 31 + Conversion.expect_int(bs[i])) % 2147483647.
    set i to i + 1.
  end
  if h < 0 then
    set h to 0 - h.
  end
  return h % buckets.
end
