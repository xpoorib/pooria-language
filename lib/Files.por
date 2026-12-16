# Filesystem module: reading, writing and inspecting files.
# All paths are Text; directories are plain paths (no path objects yet).
use Strings.

native read_file(path as Text) as Text.

native write_file(path as Text, data as Text) as Void.

native append_file(path as Text, data as Text) as Void.

native fs_exists(path as Text) as Bool.

native fs_remove(path as Text) as Void.

native fs_mkdir(path as Text) as Void.

native fs_is_file(path as Text) as Bool.

native fs_is_dir(path as Text) as Bool.

native fs_list(path as Text) as List[Any].

native fs_size(path as Text) as Int.

native fs_mtime(path as Text) as Int.

native fs_copy(src as Text, dest as Text) as Void.

native fs_move(src as Text, dest as Text) as Void.

native fs_rmdir(path as Text) as Void.

native fs_remove_all(path as Text) as Void.

native fs_join(a as Text, b as Text) as Text.

native fs_normalize(path as Text) as Text.

native fs_temp_file() as Text.

native fs_temp_dir() as Text.

native fs_cwd() as Text.

native fs_is_symlink(path as Text) as Bool.

native fs_env_get(name as Text) as Text.

native fs_env_set(name as Text, value as Text) as Void.

function read(path as Text) as Text
  return read_file(path).
end

function write(path as Text, data as Text) as Void
  write_file(path, data).
end

function append(path as Text, data as Text) as Void
  append_file(path, data).
end

function exists(path as Text) as Bool
  return fs_exists(path).
end

function remove(path as Text) as Void
  fs_remove(path).
end

function mkdir(path as Text) as Void
  fs_mkdir(path).
end

function is_file(path as Text) as Bool
  return fs_is_file(path).
end

function is_dir(path as Text) as Bool
  return fs_is_dir(path).
end

function list(path as Text) as List[Any]
  return fs_list(path).
end

function read_lines(path as Text) as List[Any]
  return Strings.split(read_file(path), "\n").
end

function size(path as Text) as Int
  return fs_size(path).
end

function mtime(path as Text) as Int
  return fs_mtime(path).
end

function copy(src as Text, dest as Text) as Void
  fs_copy(src, dest).
end

function move(src as Text, dest as Text) as Void
  fs_move(src, dest).
end

function rmdir(path as Text) as Void
  fs_rmdir(path).
end

function remove_all(path as Text) as Void
  fs_remove_all(path).
end

function join(a as Text, b as Text) as Text
  return fs_join(a, b).
end

function normalize(path as Text) as Text
  return fs_normalize(path).
end

function temp_file() as Text
  return fs_temp_file().
end

function temp_dir() as Text
  return fs_temp_dir().
end

function cwd() as Text
  return fs_cwd().
end

function is_symlink(path as Text) as Bool
  return fs_is_symlink(path).
end

function env(name as Text) as Text
  return fs_env_get(name).
end

function set_env(name as Text, value as Text) as Void
  fs_env_set(name, value).
end

function env_or(name as Text, fallback as Text) as Text
  let v as Text be fs_env_get(name).
  if v == "" then
    return fallback.
  end
  return v.
end
