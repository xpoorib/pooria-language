# HTTP module: HTTP client (spec 12.9).
#
# http:// URLs use a built-in socket client (no external binary, no
# temp files); https:// URLs are fetched with the system curl binary
# (no shell - argv vector; TLS handled by curl); file:// URLs and
# plain paths are read directly. Only http://, https:// and file://
# are accepted - any other scheme faults instead of being read as a
# path. Redirects are followed (an https:// target is not followed
# by the native http:// client). timeout_ms bounds connect and each
# read for http://; for https:// it is rounded up to whole seconds
# (curl granularity). 0 means the library default (30s).
native http_request(method as Text, url as Text, headers as Map[Any, Any], body as Text, timeout_ms as Int) as Map[Any, Any].

function get(url as Text) as Map[Any, Any]
  return http_request("GET", url, {}, "", 30000).
end

function post(url as Text, body as Text) as Map[Any, Any]
  return http_request("POST", url, {}, body, 30000).
end

function put(url as Text, body as Text) as Map[Any, Any]
  return http_request("PUT", url, {}, body, 30000).
end

function delete(url as Text) as Map[Any, Any]
  return http_request("DELETE", url, {}, "", 30000).
end
