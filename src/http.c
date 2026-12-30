#define _POSIX_C_SOURCE 200809L /* fork/exec/mkstemp/dprintf under -std=c11 */
#include "http.h"
#include "common.h"
#include "fs.h"
#include "net.h"

#include <ctype.h>
#include <string.h>

#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#ifndef _WIN32
#include <sys/wait.h>
#endif
#include <sys/stat.h>

#include "portable.h"

#ifdef _WIN32
#include <process.h>
#include <windows.h> /* GetTempPathA for mk_req_tmp */
#define por_getpid() _getpid()
#else
#define por_getpid() getpid()
#endif

static long http_max(const HttpOpts *o) {
  return (o && o->max_bytes > 0) ? o->max_bytes : HTTP_DEFAULT_MAX_BYTES;
}

static int http_timeout(const HttpOpts *o) {
  return (o && o->timeout_s > 0) ? o->timeout_s : HTTP_DEFAULT_TIMEOUT;
}

int http_is_local(const char *url) {
  if (!url || !*url) return 0;
  if (strncmp(url, "http://", 7) == 0 || strncmp(url, "https://", 8) == 0)
    return 0;
  return 1; /* file:// or a plain path */
}

int http_curl_available(void) {
  static int cached = -1;
  if (cached >= 0) return cached;
#ifdef _WIN32
  cached = 1; /* curl.exe ships with Windows 10+; failures surface per fetch */
#else
  int pipefd[2];
  if (pipe(pipefd) != 0) { cached = 0; return 0; }
  pid_t pid = fork();
  if (pid < 0) { close(pipefd[0]); close(pipefd[1]); cached = 0; return 0; }
  if (pid == 0) {
    close(pipefd[0]);
    dup2(pipefd[1], 1);
    dup2(pipefd[1], 2);
    close(pipefd[1]);
    execlp("curl", "curl", "--version", (char *)NULL);
    _exit(127);
  }
  close(pipefd[1]);
  char buf[64];
  ssize_t n = read(pipefd[0], buf, sizeof buf - 1);
  close(pipefd[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  cached = (n > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0);
#endif
  return cached;
}

/* Copy a local file (path after file:// or a plain path) with limits. */
static int fetch_local(const char *path, const char *dest,
                       long max_bytes, char *err, size_t errsz) {
  long sz = fs_file_size(path);
  if (sz < 0) {
    if (err && errsz) snprintf(err, errsz, "cannot read '%s': %s",
                               path, strerror(errno));
    return -1;
  }
  if (sz > max_bytes) {
    if (err && errsz)
      snprintf(err, errsz, "'%s' is %ld bytes (limit %ld)", path, sz, max_bytes);
    return -1;
  }
  size_t len = 0;
  char *data = fs_read_file(path, &len);
  if (!data) {
    if (err && errsz) snprintf(err, errsz, "cannot read '%s'", path);
    return -1;
  }
  int rc = fs_write_file(dest, data, len);
  free(data);
  if (rc != 0 && err && errsz)
    snprintf(err, errsz, "cannot write '%s': %s", dest, strerror(errno));
  return rc;
}

const char *http_local_path(const char *url) {
  if (strncmp(url, "file://", 7) == 0) {
    const char *p = url + 7;
    if (strncmp(p, "localhost/", 10) == 0) p += 9; /* keep the slash */
    return p;
  }
  return url;
}

/* Run curl with an argv vector (never a shell). Captures stderr into err.
 * fail_http: pass --fail (registry downloads: 4xx/5xx is an error).
 * Requestors pass 0 so 4xx/5xx responses reach the caller with status. */
static int run_curl(char *const argv[], const HttpOpts *opts, int fail_http,
                    char *err, size_t errsz) {
  int timeout = http_timeout(opts);
  char tbuf[16];
  snprintf(tbuf, sizeof tbuf, "%d", timeout);
  char maxbuf[24];
  snprintf(maxbuf, sizeof maxbuf, "%ld", http_max(opts));

  /* assemble the curl argv once; both platforms spawn it directly
   * (never through a shell) */
  char *cargv[64];
  int c = 0;
  cargv[c++] = (char *)"curl";
  if (fail_http) cargv[c++] = (char *)"--fail";
  cargv[c++] = (char *)"--silent";
  cargv[c++] = (char *)"--show-error";
  cargv[c++] = (char *)"--location";
  cargv[c++] = (char *)"--globoff"; /* never glob {}[] in URLs */
  cargv[c++] = (char *)"--max-time";
  cargv[c++] = tbuf;
  cargv[c++] = (char *)"--connect-timeout";
  cargv[c++] = tbuf;
  cargv[c++] = (char *)"--max-filesize";
  cargv[c++] = maxbuf;
  for (int k = 0; argv[k]; k++) {
    if (c >= 62) {
      if (err && errsz) snprintf(err, errsz, "too many curl arguments");
      return -1;
    }
    cargv[c++] = argv[k];
  }
  cargv[c] = NULL;

#ifdef _WIN32
  /* Windows: no fork. _spawnvp runs the vector directly (no cmd.exe,
   * no metacharacter interpretation). stderr passes through to the
   * console; the exit code carries the outcome. */
  intptr_t r = _spawnvp(_P_WAIT, "curl", (const char *const *)cargv);
  if (r < 0) {
    if (err && errsz)
      snprintf(err, errsz, "curl is required for http(s) URLs but was not found in PATH");
    return -1;
  }
  if (r == 0) return 0;
  if (err && errsz) snprintf(err, errsz, "download failed (curl exit %d)", (int)r);
  return -1;
#else
  int errpipe[2];
  if (pipe(errpipe) != 0) {
    if (err && errsz) snprintf(err, errsz, "pipe: %s", strerror(errno));
    return -1;
  }
  pid_t pid = fork();
  if (pid < 0) {
    close(errpipe[0]);
    close(errpipe[1]);
    if (err && errsz) snprintf(err, errsz, "fork: %s", strerror(errno));
    return -1;
  }
  if (pid == 0) {
    close(errpipe[0]);
    dup2(errpipe[1], 2);
    close(errpipe[1]);
    execvp("curl", cargv);
    dprintf(errpipe[1], "curl not found in PATH\n");
    _exit(127);
  }
  close(errpipe[1]);
  char ebuf[512];
  size_t elen = 0;
  ssize_t n;
  while (elen < sizeof ebuf - 1 &&
         (n = read(errpipe[0], ebuf + elen, sizeof ebuf - 1 - elen)) > 0)
    elen += (size_t)n;
  close(errpipe[0]);
  ebuf[elen] = 0;
  int st = 0;
  waitpid(pid, &st, 0);
  int code = WIFEXITED(st) ? WEXITSTATUS(st) : 128;
  if (code == 0) return 0;
  /* trim trailing newline */
  while (elen && (ebuf[elen - 1] == '\n' || ebuf[elen - 1] == '\r'))
    ebuf[--elen] = 0;
  if (err && errsz) {
    if (code == 127) snprintf(err, errsz, "curl is required for http(s) URLs but was not found in PATH");
    else if (elen) snprintf(err, errsz, "download failed (curl exit %d): %s", code, ebuf);
    else snprintf(err, errsz, "download failed (curl exit %d)", code);
  }
  return -1;
#endif
}

static char *tmp_sibling(const char *dest) {
  size_t n = strlen(dest);
  char *t = por_alloc(n + 32);
  snprintf(t, n + 32, "%s.part.%d", dest, (int)por_getpid());
  return t;
}

int http_fetch(const char *url, const char *dest_path,
               const HttpOpts *opts, char *err, size_t errsz) {
  if (err && errsz) err[0] = 0;
  if (!url || !*url) {
    if (err && errsz) snprintf(err, errsz, "empty URL");
    return -1;
  }
  if (!dest_path || !*dest_path) {
    if (err && errsz) snprintf(err, errsz, "no destination path");
    return -1;
  }
  long maxb = http_max(opts);

  /* Only http(s)/file (or a plain path) are fetchable; anything else
   * with a scheme prefix must fail loudly, never be read as a path. */
  if (strstr(url, "://") != NULL && strncmp(url, "http://", 7) != 0 &&
      strncmp(url, "https://", 8) != 0 && strncmp(url, "file://", 7) != 0) {
    if (err && errsz)
      snprintf(err, errsz, "unsupported URL scheme in '%.60s' "
                           "(allowed: http://, https://, file://)", url);
    return -1;
  }

  char *parent = fs_dirname(dest_path);
  if (fs_mkdir_p(parent) != 0) {
    if (err && errsz) snprintf(err, errsz, "cannot create '%s'", parent);
    free(parent);
    return -1;
  }
  free(parent);

  char *tmp = tmp_sibling(dest_path);
  fs_remove_file(tmp); /* stale leftover from a crash */

  int rc;
  if (http_is_local(url)) {
    rc = fetch_local(http_local_path(url), tmp, maxb, err, errsz);
  } else {
    if (!http_curl_available()) {
      if (err && errsz)
        snprintf(err, errsz,
                 "http(s) registry requires curl in PATH "
                 "(or use a file:// / local-path registry)");
      free(tmp);
      return -1;
    }
    char *cargv[8];
    cargv[0] = (char *)"-o";
    cargv[1] = tmp;
    cargv[2] = (char *)"--";
    cargv[3] = (char *)url;
    cargv[4] = NULL;
    rc = run_curl(cargv, opts, 1, err, errsz);
    if (rc == 0) {
      long sz = fs_file_size(tmp);
      if (sz < 0 || sz > maxb) {
        if (err && errsz)
          snprintf(err, errsz, "download exceeds size limit (%ld bytes, max %ld)",
                   sz, maxb);
        rc = -1;
      }
    }
  }

  if (rc != 0) {
    fs_remove_file(tmp);
    free(tmp);
    return -1;
  }
  if (fs_rename(tmp, dest_path) != 0) {
    if (err && errsz) snprintf(err, errsz, "cannot move download into place");
    fs_remove_file(tmp);
    free(tmp);
    return -1;
  }
  free(tmp);
  return 0;
}

int http_fetch_mem(const char *url, uint8_t **out, size_t *out_len,
                   const HttpOpts *opts, char *err, size_t errsz) {
  /* candidate roots, in order; the first that can actually create a file
   * wins (MSYS2 may export a POSIX TMPDIR the native CRT cannot use) */
  const char *roots[5];
  int nroots = 0;
  const char *e;
  if ((e = getenv("TMPDIR")) && *e) roots[nroots++] = e;
  if ((e = getenv("TEMP")) && *e) roots[nroots++] = e;
  if ((e = getenv("TMP")) && *e) roots[nroots++] = e;
  roots[nroots++] = ".";
  roots[nroots++] = "/tmp";
  /* portable replacement for mkstemp: C11 exclusive create ("x"), retried
   * on collision. The file is handed to http_fetch, which overwrites it. */
  static unsigned dl_seq;
  char tmpl[512];
  FILE *tf = NULL;
  for (int r = 0; r < nroots && !tf; r++) {
    for (int t = 0; t < 100 && !tf; t++) {
      snprintf(tmpl, sizeof tmpl, "%s/pooria-dl-%d-%u", roots[r],
               (int)por_getpid(), dl_seq++);
      tf = fopen(tmpl, "wbx");
      if (!tf && errno != EEXIST) break; /* root unusable -> next root */
    }
  }
  if (!tf) {
    if (err && errsz) snprintf(err, errsz, "cannot create temp file");
    return -1;
  }
  fclose(tf);
  int rc = http_fetch(url, tmpl, opts, err, errsz);
  if (rc != 0) {
    fs_remove_file(tmpl);
    return -1;
  }
  size_t len = 0;
  char *data = fs_read_file(tmpl, &len);
  fs_remove_file(tmpl);
  if (!data) {
    if (err && errsz) snprintf(err, errsz, "cannot read downloaded data");
    return -1;
  }
  if ((long)len > http_max(opts)) {
    free(data);
    if (err && errsz) snprintf(err, errsz, "download exceeds size limit");
    return -1;
  }
  *out = (uint8_t *)data;
  if (out_len) *out_len = len;
  return 0;
}

/* ---- general HTTP request (Net/HTTP modules, spec 12.9) --------------- */

static char *mk_req_tmp(const char *tag) {
  const char *dir = NULL;
#ifdef _WIN32
  char dirbuf[4096];
  /* Native temp path only. MSYS2 exports POSIX TMPDIR/TEMP values
   * ("/tmp") that a native por.exe and an MSYS2 curl.exe resolve
   * to different files, silently divorcing the temp files handed
   * to the child process from the ones this process created -
   * the root cause of the Windows HTTP client test failures. */
  if (GetTempPathA(sizeof dirbuf, dirbuf) > 0) dir = dirbuf;
  if (!dir || !*dir) dir = getenv("TEMP");
  if (!dir || !*dir) dir = getenv("TMP");
#else
  dir = getenv("TMPDIR");
#endif
  if (!dir || !*dir) dir = ".";
  size_t n = strlen(dir) + 64;
  char *p = por_alloc(n);
  snprintf(p, n, "%s/pooria-%s-%d-XXXXXX", dir, tag, (int)por_getpid());
  int fd = mkstemp(p);
  if (fd < 0) {
    free(p);
    return NULL;
  }
  close(fd);
  return p;
}

/* Split the final response's header block: status code + raw headers. */
static int split_final_headers(const char *hdrs, int *status, char **rest) {
  const char *last = NULL;
  const char *p = hdrs;
  while ((p = strstr(p, "HTTP/")) != NULL) {
    if (p == hdrs || p[-1] == '\n') last = p;
    p += 5;
  }
  if (!last) return -1;
  const char *sp = strchr(last, ' ');
  if (!sp) return -1;
  *status = atoi(sp + 1);
  const char *nl = strchr(last, '\n');
  *rest = por_strdup(nl ? nl + 1 : "");
  return 0;
}


/* ---- native http:// client -------------------------------------------- */
/* http:// requests are served by the in-process TCP client (net.c):
 * no external curl binary, no temp files, and identical behavior on
 * every platform. (Delegating to curl.exe under MSYS2 was the root
 * cause of the Windows HTTP failures: TEMP=/tmp is a POSIX path that
 * native por.exe and MSYS2 curl.exe resolve to different files, so
 * the request body and response body files diverged.)
 * https:// still uses curl below (TLS stays out of scope here).
 * Redirects follow curl --location semantics: 301/302 rewrite POST
 * to GET, 303 always rewrites to GET (except HEAD), 307/308 keep
 * method and body; at most 5 hops. An https:// Location is NOT
 * followed natively - the 3xx response is returned unfollowed.
 * Chunked and Content-Length bodies are decoded, interim 1xx
 * responses are skipped, and a body without either is read to EOF
 * (we always send Connection: close). The per-recv timeout equals
 * the configured timeout, so a slow-drip peer can exceed the total
 * budget curl --max-time would enforce. */

typedef struct {
  char host[256];
  int port;
  int explicit_port;
  int ipv6;             /* host was written [v6] in the URL */
  char *userinfo;       /* NULL when absent */
  char *target;         /* path[?query], never empty */
} HttpUrl;

static void url_clear(HttpUrl *u) {
  free(u->userinfo);
  free(u->target);
  memset(u, 0, sizeof *u);
}

static int url_err(char *err, size_t errsz, const char *msg) {
  if (err && errsz) snprintf(err, errsz, "%s", msg);
  return -1;
}

/* Parse an http:// URL. Fragment is stripped. */
static int url_parse_http(const char *url, HttpUrl *u, char *err, size_t errsz) {
  memset(u, 0, sizeof *u);
  u->port = 80;
  const char *p = url + 7; /* skip "http://" */
  const char *auth_end = p;
  while (*auth_end && *auth_end != '/' && *auth_end != '?' && *auth_end != '#')
    auth_end++;
  const char *at = NULL;
  for (const char *q = p; q < auth_end; q++)
    if (*q == '@') at = q;
  const char *hp = p;
  if (at) {
    u->userinfo = por_strndup(p, (size_t)(at - p));
    hp = at + 1;
  }
  if (hp >= auth_end) { url_clear(u); return url_err(err, errsz, "empty host in URL"); }
  const char *portstr = NULL;
  if (*hp == '[') {
    const char *rb = NULL;
    for (const char *q = hp; q < auth_end; q++)
      if (*q == ']') { rb = q; break; }
    if (!rb) { url_clear(u); return url_err(err, errsz, "malformed IPv6 host in URL"); }
    size_t hl = (size_t)(rb - hp - 1);
    if (hl == 0 || hl >= sizeof u->host) { url_clear(u); return url_err(err, errsz, "bad host in URL"); }
    memcpy(u->host, hp + 1, hl);
    u->host[hl] = 0;
    u->ipv6 = 1;
    if (rb + 1 < auth_end) {
      if (rb[1] != ':') { url_clear(u); return url_err(err, errsz, "malformed host in URL"); }
      portstr = rb + 2;
    }
  } else {
    const char *colon = NULL;
    for (const char *q = hp; q < auth_end; q++)
      if (*q == ':') { colon = q; break; }
    const char *hend = colon ? colon : auth_end;
    size_t hl = (size_t)(hend - hp);
    if (hl == 0 || hl >= sizeof u->host) { url_clear(u); return url_err(err, errsz, "bad host in URL"); }
    memcpy(u->host, hp, hl);
    u->host[hl] = 0;
    if (colon) portstr = colon + 1;
  }
  if (portstr) {
    if (portstr >= auth_end) { url_clear(u); return url_err(err, errsz, "empty port in URL"); }
    long v = 0;
    for (const char *q = portstr; q < auth_end; q++) {
      if (!isdigit((unsigned char)*q)) { url_clear(u); return url_err(err, errsz, "bad port in URL"); }
      v = v * 10 + (*q - '0');
      if (v > 65535) { url_clear(u); return url_err(err, errsz, "port out of range in URL"); }
    }
    if (v <= 0) { url_clear(u); return url_err(err, errsz, "bad port in URL"); }
    u->port = (int)v;
    u->explicit_port = 1;
  }
  const char *t = auth_end;
  if (*t == '\0' || *t == '#') {
    u->target = por_strdup("/");
  } else if (*t == '?') {
    const char *e = t;
    while (*e && *e != '#') e++;
    Buf b;
    buf_init(&b);
    buf_putc(&b, '/');
    buf_write(&b, t, (size_t)(e - t));
    u->target = buf_take(&b);
  } else {
    const char *e = t;
    while (*e && *e != '#') e++;
    u->target = por_strndup(t, (size_t)(e - t));
  }
  return 0;
}

static char *b64_encode(const char *in, size_t len) {
  static const char tbl[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  Buf b;
  buf_init(&b);
  for (size_t i = 0; i < len; i += 3) {
    unsigned v = (unsigned char)in[i] << 16;
    int n = 1;
    if (i + 1 < len) { v |= (unsigned char)in[i + 1] << 8; n++; }
    if (i + 2 < len) { v |= (unsigned char)in[i + 2]; n++; }
    buf_putc(&b, tbl[(v >> 18) & 63]);
    buf_putc(&b, tbl[(v >> 12) & 63]);
    buf_putc(&b, n > 1 ? tbl[(v >> 6) & 63] : '=');
    buf_putc(&b, n > 2 ? tbl[v & 63] : '=');
  }
  return buf_take(&b);
}

static int contains_ci(const char *hay, size_t hlen, const char *needle) {
  size_t nlen = strlen(needle);
  if (hlen < nlen) return 0;
  for (size_t i = 0; i + nlen <= hlen; i++) {
    size_t k = 0;
    while (k < nlen &&
           tolower((unsigned char)hay[i + k]) == tolower((unsigned char)needle[k]))
      k++;
    if (k == nlen) return 1;
  }
  return 0;
}

/* First value of header `name` in a raw header block (lines after the
 * status line), malloc'd and trimmed; NULL when absent. */
static char *hdr_lookup(const char *block, size_t blen, const char *name) {
  size_t nlen = strlen(name);
  const char *p = block;
  const char *end = block + blen;
  while (p < end) {
    const char *eol = p;
    while (eol < end && *eol != '\n') eol++;
    size_t llen = (size_t)(eol - p);
    if (llen && p[llen - 1] == '\r') llen--;
    const char *colon = NULL;
    for (size_t i = 0; i < llen; i++)
      if (p[i] == ':') { colon = p + i; break; }
    if (colon) {
      size_t nl = (size_t)(colon - p);
      while (nl && (p[nl - 1] == ' ' || p[nl - 1] == '\t')) nl--;
      if (nl == nlen) {
        int eq = 1;
        for (size_t i = 0; i < nl; i++)
          if (tolower((unsigned char)p[i]) != tolower((unsigned char)name[i])) { eq = 0; break; }
        if (eq) {
          const char *v = colon + 1;
          const char *vend = p + llen;
          while (v < vend && (*v == ' ' || *v == '\t')) v++;
          while (vend > v && (vend[-1] == ' ' || vend[-1] == '\t')) vend--;
          return por_strndup(v, (size_t)(vend - v));
        }
      }
    }
    p = (eol < end) ? eol + 1 : end;
  }
  return NULL;
}

static long find_seq(const char *h, size_t n, const char *needle, size_t nlen) {
  if (n < nlen) return -1;
  for (size_t i = 0; i + nlen <= n; i++)
    if (!memcmp(h + i, needle, nlen)) return (long)i;
  return -1;
}

static int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static int decode_chunked(const char *p, size_t n, Buf *out,
                          char *err, size_t errsz) {
  size_t i = 0;
  for (;;) {
    if (i >= n) return url_err(err, errsz, "truncated chunked body");
    long long sz = 0;
    int digits = 0;
    while (i < n && hex_val(p[i]) >= 0) {
      sz = sz * 16 + hex_val(p[i]);
      digits++;
      i++;
      /* long long + LL literal: on LLP64 Windows, (1L << 31) is
       * negative and this guard fired on the first chunk. */
      if (sz > 2147483647LL) return url_err(err, errsz, "chunk size absurd in response");
    }
    if (!digits) return url_err(err, errsz, "bad chunk size in response");
    while (i < n && p[i] != '\n') i++; /* chunk extensions */
    if (i >= n) return url_err(err, errsz, "truncated chunked body");
    i++; /* past LF */
    if (sz == 0) return 0; /* trailers ignored */
    if (i + (size_t)sz > n) return url_err(err, errsz, "truncated chunk in response");
    buf_write(out, p + i, (size_t)sz);
    i += (size_t)sz;
    if (i < n && p[i] == '\r') i++;
    if (i < n && p[i] == '\n') i++;
  }
}

/* One native http:// request (no redirect following). */
static int http_native_once(const char *method, const HttpUrl *u,
                            const char *const *headers, int nheaders,
                            const char *body, size_t body_len,
                            const HttpOpts *opts,
                            int *out_status, char **out_hdrs,
                            uint8_t **out, size_t *out_len,
                            char *err, size_t errsz) {
  long maxb = http_max(opts);
  int timeout_ms = http_timeout(opts) * 1000;
  char nerr[256];
  nerr[0] = 0;
  int sock = por_tcp_connect(u->host, u->port, timeout_ms, nerr, sizeof nerr);
  if (sock < 0) {
    if (err && errsz)
      snprintf(err, errsz, "connect to %s:%d failed: %s", u->host, u->port,
               nerr[0] ? nerr : "unknown error");
    return -1;
  }
  Buf req;
  buf_init(&req);
  buf_printf(&req, "%s %s HTTP/1.1\r\n", method, u->target);
  if (u->ipv6)
    buf_printf(&req, "Host: [%s]", u->host);
  else
    buf_printf(&req, "Host: %s", u->host);
  if (u->explicit_port && u->port != 80) buf_printf(&req, ":%d", u->port);
  buf_puts(&req, "\r\nConnection: close\r\n");
  if (u->userinfo) {
    char *b64 = b64_encode(u->userinfo, strlen(u->userinfo));
    buf_printf(&req, "Authorization: Basic %s\r\n", b64);
    free(b64);
  }
  if (body) buf_printf(&req, "Content-Length: %zu\r\n", body_len);
  for (int i = 0; i < nheaders; i++) {
    if (!headers[2 * i] || !headers[2 * i + 1]) continue;
    buf_printf(&req, "%s: %s\r\n", headers[2 * i], headers[2 * i + 1]);
  }
  buf_puts(&req, "\r\n");
  char *head = buf_take(&req);
  size_t head_len = strlen(head);
  long sent = por_tcp_send(sock, head, head_len, nerr, sizeof nerr);
  free(head);
  if (sent < 0 || (size_t)sent != head_len) {
    if (err && errsz) snprintf(err, errsz, "send failed: %s", nerr[0] ? nerr : "connection closed");
    por_tcp_close(sock, NULL, 0);
    return -1;
  }
  if (body && body_len > 0) {
    long bs = por_tcp_send(sock, body, body_len, nerr, sizeof nerr);
    if (bs < 0 || (size_t)bs != body_len) {
      if (err && errsz) snprintf(err, errsz, "send failed: %s", nerr[0] ? nerr : "connection closed");
      por_tcp_close(sock, NULL, 0);
      return -1;
    }
  }
  Buf raw;
  buf_init(&raw);
  size_t total_cap = (size_t)maxb + 1048576 + 65536;
  int read_ok = 1;
  for (;;) {
    size_t n = 0;
    char *chunk = por_tcp_recv(sock, 16384, timeout_ms, &n, nerr, sizeof nerr);
    if (!chunk) {
      if (err && errsz) snprintf(err, errsz, "recv failed: %s", nerr[0] ? nerr : "unknown error");
      read_ok = 0;
      break;
    }
    if (n == 0) { free(chunk); break; } /* peer closed */
    buf_write(&raw, chunk, n);
    free(chunk);
    if (raw.len > total_cap) {
      if (err && errsz) snprintf(err, errsz, "response exceeds size limit");
      read_ok = 0;
      break;
    }
  }
  por_tcp_close(sock, NULL, 0);
  if (!read_ok) { buf_free(&raw); return -1; }
  if (raw.len == 0) {
    buf_free(&raw);
    return url_err(err, errsz, "empty response (connection closed)");
  }
  const char *data = raw.data;
  size_t dlen = raw.len;
  size_t off = 0;
  int status = 0;
  const char *hdr_start = NULL;
  size_t hdr_len = 0;
  const char *body_p = NULL;
  size_t body_avail = 0;
  int interim = 0;
  for (;;) {
    const char *base = data + off;
    size_t avail = dlen - off;
    long rel = find_seq(base, avail, "\r\n\r\n", 4);
    size_t term = 4;
    if (rel < 0) { rel = find_seq(base, avail, "\n\n", 2); term = 2; }
    if (rel < 0) { buf_free(&raw); return url_err(err, errsz, "malformed response (no header terminator)"); }
    const char *hendp = base + rel;
    if (rel < 5 || memcmp(base, "HTTP/", 5) != 0) {
      buf_free(&raw);
      return url_err(err, errsz, "malformed response status line");
    }
    const char *sp = NULL;
    for (const char *q = base; q < hendp; q++)
      if (*q == ' ') { sp = q; break; }
    if (!sp) { buf_free(&raw); return url_err(err, errsz, "malformed response status line"); }
    char *endp = NULL;
    long st = strtol(sp + 1, &endp, 10);
    if (endp == sp + 1 || st < 100 || st > 999) {
      buf_free(&raw);
      return url_err(err, errsz, "malformed response status line");
    }
    status = (int)st;
    const char *eol = NULL;
    for (const char *q = base; q < hendp; q++)
      if (*q == '\n') { eol = q; break; }
    hdr_start = eol ? eol + 1 : hendp;
    hdr_len = (size_t)(hendp - hdr_start);
    body_p = hendp + term;
    body_avail = dlen - (size_t)(body_p - data);
    if (status >= 100 && status < 200 && status != 101) {
      if (++interim > 10) { buf_free(&raw); return url_err(err, errsz, "too many interim responses"); }
      off = (size_t)(body_p - data);
      continue;
    }
    break;
  }
  *out_hdrs = por_strndup(hdr_start, hdr_len);
  if (out_status) *out_status = status;
  Buf bodyb;
  buf_init(&bodyb);
  int no_body = (strcmp(method, "HEAD") == 0) || status == 204 || status == 304 ||
                (status >= 100 && status < 200);
  int failed = 0;
  if (!no_body) {
    char *te = hdr_lookup(hdr_start, hdr_len, "transfer-encoding");
    char *cl = hdr_lookup(hdr_start, hdr_len, "content-length");
    if (te && contains_ci(te, strlen(te), "chunked")) {
      failed = decode_chunked(body_p, body_avail, &bodyb, err, errsz) != 0;
    } else if (cl) {
      char *endp = NULL;
      long want = strtol(cl, &endp, 10);
      while (endp && (*endp == ' ' || *endp == '\t')) endp++;
      if (!endp || *endp != '\0' || want < 0) {
        if (err && errsz) snprintf(err, errsz, "bad content-length in response");
        failed = 1;
      } else if (body_avail < (size_t)want) {
        if (err && errsz)
          snprintf(err, errsz, "response truncated (Content-Length %ld, got %zu)",
                   want, body_avail);
        failed = 1;
      } else {
        buf_write(&bodyb, body_p, (size_t)want);
      }
    } else {
      buf_write(&bodyb, body_p, body_avail);
    }
    free(te);
    free(cl);
  }
  if (!failed && (long)bodyb.len > maxb) {
    if (err && errsz)
      snprintf(err, errsz, "response exceeds size limit (%zu bytes, max %ld)",
               bodyb.len, maxb);
    failed = 1;
  }
  if (failed) {
    buf_free(&bodyb);
    buf_free(&raw);
    free(*out_hdrs);
    *out_hdrs = NULL;
    if (out_status) *out_status = 0;
    return -1;
  }
  size_t blen = bodyb.len;
  char *bdata = buf_take(&bodyb);
  if (!bdata) bdata = por_alloc(1);
  *out = (uint8_t *)bdata;
  if (out_len) *out_len = blen;
  buf_free(&raw);
  return 0;
}

/* Resolve a Location header against the current URL. Returns a new
 * absolute http:// URL, or NULL when the target cannot be followed
 * natively (https://). */
static char *resolve_location(const char *url, const char *loc) {
  if (strncmp(loc, "https://", 8) == 0) return NULL;
  if (strncmp(loc, "http://", 7) == 0) return por_strdup(loc);
  const char *p = url + 7;
  const char *ae = p;
  while (*ae && *ae != '/' && *ae != '?' && *ae != '#') ae++;
  Buf b;
  buf_init(&b);
  buf_puts(&b, "http://");
  buf_write(&b, p, (size_t)(ae - p));
  if (loc[0] == '/' && loc[1] == '/') {
    buf_puts(&b, loc);
    return buf_take(&b);
  }
  if (loc[0] == '/') {
    buf_puts(&b, loc);
    return buf_take(&b);
  }
  const char *path_end = ae;
  while (*path_end && *path_end != '?' && *path_end != '#') path_end++;
  if (loc[0] == '?') {
    if (path_end == ae) buf_putc(&b, '/');
    else buf_write(&b, ae, (size_t)(path_end - ae));
    buf_puts(&b, loc);
    return buf_take(&b);
  }
  const char *slash = NULL;
  for (const char *q = ae; q < path_end; q++)
    if (*q == '/') slash = q;
  if (slash) buf_write(&b, ae, (size_t)(slash + 1 - ae));
  else buf_putc(&b, '/');
  buf_puts(&b, loc);
  return buf_take(&b);
}

/* Native http:// request with redirect following (see the section
 * comment for the exact semantics). */
static int http_native_request(const char *method0, const char *url0,
                               const char *const *headers, int nheaders,
                               const char *body, size_t body_len,
                               const HttpOpts *opts,
                               int *out_status, char **out_hdrs,
                               uint8_t **out, size_t *out_len,
                               char *err, size_t errsz) {
  char *method = por_strdup(method0 && *method0 ? method0 : "GET");
  char *url = por_strdup(url0);
  int redirects = 0;
  for (;;) {
    HttpUrl u;
    if (url_parse_http(url, &u, err, errsz) != 0) {
      free(method);
      free(url);
      return -1;
    }
    int rc = http_native_once(method, &u, headers, nheaders, body, body_len,
                              opts, out_status, out_hdrs, out, out_len,
                              err, errsz);
    url_clear(&u);
    if (rc != 0) {
      free(method);
      free(url);
      return -1;
    }
    int st = *out_status;
    int redir = (st == 301 || st == 302 || st == 303 || st == 307 || st == 308);
    if (!redir || redirects >= 5) break;
    char *loc = *out_hdrs ? hdr_lookup(*out_hdrs, strlen(*out_hdrs), "location") : NULL;
    if (!loc) break;
    char *nurl = resolve_location(url, loc);
    free(loc);
    if (!nurl) break; /* e.g. https:// target: return 3xx unfollowed */
    free(*out_hdrs);
    *out_hdrs = NULL;
    free(*out);
    *out = NULL;
    if (out_len) *out_len = 0;
    if (out_status) *out_status = 0;
    if (st == 303 || ((st == 301 || st == 302) && strcmp(method, "POST") == 0)) {
      if (strcmp(method, "HEAD") != 0) {
        free(method);
        method = por_strdup("GET");
      }
      body = NULL;
      body_len = 0;
    }
    free(url);
    url = nurl;
    redirects++;
  }
  free(method);
  free(url);
  return 0;
}

int http_request_mem(const char *method, const char *url,
                     const char *const *headers, int nheaders,
                     const char *body, size_t body_len,
                     const HttpOpts *opts,
                     int *out_status, char **out_hdrs,
                     uint8_t **out, size_t *out_len,
                     char *err, size_t errsz) {
  if (err && errsz) err[0] = 0;
  if (out_status) *out_status = 0;
  if (out_hdrs) *out_hdrs = NULL;
  if (out) *out = NULL;
  if (out_len) *out_len = 0;
  if (!url || !*url) {
    if (err && errsz) snprintf(err, errsz, "empty URL");
    return -1;
  }
  if (strstr(url, "://") != NULL && strncmp(url, "http://", 7) != 0 &&
      strncmp(url, "https://", 8) != 0 && strncmp(url, "file://", 7) != 0) {
    if (err && errsz)
      snprintf(err, errsz,
               "unsupported URL scheme in '%.60s' "
               "(allowed: http://, https://, file://)",
               url);
    return -1;
  }
  long maxb = http_max(opts);

  /* local target: read directly, report a synthetic 200 */
  if (http_is_local(url)) {
    char *rerr = NULL;
    size_t blen = 0;
    char *data = fs_read_file_max(http_local_path(url), (size_t)maxb,
                                  &blen, &rerr);
    if (!data) {
      if (err && errsz)
        snprintf(err, errsz, "cannot read '%.60s'%s%s",
                 http_local_path(url), rerr ? ": " : "", rerr ? rerr : "");
      free(rerr);
      return -1;
    }
    free(rerr);
    if (out_status) *out_status = 200;
    if (out_hdrs) *out_hdrs = por_strdup("");
    *out = (uint8_t *)data;
    if (out_len) *out_len = blen;
    return 0;
  }

  /* http:// is served by the native socket client (no curl, no
   * temp files); https:// keeps the curl transport below. */
  if (strncmp(url, "http://", 7) == 0) {
    return http_native_request(method, url, headers, nheaders, body, body_len,
                               opts, out_status, out_hdrs, out, out_len,
                               err, errsz);
  }

  if (!http_curl_available()) {
    if (err && errsz)
      snprintf(err, errsz,
               "http(s) requires curl in PATH (or use a file:// URL)");
    return -1;
  }

  char *hdr_tmp = mk_req_tmp("http-h");
  char *body_tmp = NULL;
  char *data_tmp = NULL;
  char *atpath = NULL;
  char **hdrargs = NULL;
  if (!hdr_tmp) {
    if (err && errsz) snprintf(err, errsz, "cannot create temp file");
    return -1;
  }
  if (body && body_len > 0) {
    char *werr = NULL;
    body_tmp = mk_req_tmp("http-b");
    if (!body_tmp || fs_write_file_atomic(body_tmp, body, body_len, &werr) != 0) {
      if (err && errsz)
        snprintf(err, errsz, "cannot write request body%s%s",
                 werr ? ": " : "", werr ? werr : "");
      free(werr);
      free(hdr_tmp);
      free(body_tmp);
      return -1;
    }
    free(werr);
  }
  data_tmp = mk_req_tmp("http-r");
  if (!data_tmp) {
    if (err && errsz) snprintf(err, errsz, "cannot create temp file");
    free(hdr_tmp);
    free(body_tmp);
    return -1;
  }

  char *av[64];
  int c = 0;
  if (method && *method && strcmp(method, "GET") != 0) {
    av[c++] = (char *)"-X";
    av[c++] = (char *)method;
  }
  if (nheaders > 0) {
    hdrargs = por_alloc((size_t)nheaders * sizeof(char *));
    for (int i = 0; i < nheaders; i++) hdrargs[i] = NULL;
    for (int i = 0; i < nheaders && c < 50; i++) {
      if (!headers[2 * i] || !headers[2 * i + 1]) continue;
      size_t pn = strlen(headers[2 * i]) + strlen(headers[2 * i + 1]) + 4;
      char *pair = por_alloc(pn);
      snprintf(pair, pn, "%s: %s", headers[2 * i], headers[2 * i + 1]);
      hdrargs[i] = pair;
      av[c++] = (char *)"-H";
      av[c++] = pair;
    }
  }
  if (body_tmp) {
    atpath = por_alloc(strlen(body_tmp) + 2);
    atpath[0] = '@';
    strcpy(atpath + 1, body_tmp);
    av[c++] = (char *)"--data-binary";
    av[c++] = atpath;
  }
  av[c++] = (char *)"-D";
  av[c++] = hdr_tmp;
  av[c++] = (char *)"-o";
  av[c++] = data_tmp;
  av[c++] = (char *)"--";
  av[c++] = (char *)url;
  av[c] = NULL;

  int rc = run_curl(av, opts, 0, err, errsz);

  if (hdrargs) {
    for (int i = 0; i < nheaders; i++) free(hdrargs[i]);
    free(hdrargs);
  }

  if (rc == 0) {
    long sz = fs_file_size(data_tmp);
    if (sz < 0 || sz > maxb) {
      if (err && errsz)
        snprintf(err, errsz, "response exceeds size limit (%ld bytes, max %ld)",
                 sz, maxb);
      rc = -1;
    }
  }

  if (rc == 0) {
    size_t hlen = 0;
    char *hd = fs_read_file(hdr_tmp, &hlen);
    int status = 0;
    char *rest = NULL;
    if (!hd || split_final_headers(hd, &status, &rest) != 0) {
      if (err && errsz) snprintf(err, errsz, "malformed response headers");
      free(hd);
      rc = -1;
    } else {
      size_t blen = 0;
      char *bod = fs_read_file(data_tmp, &blen);
      if (!bod) {
        if (err && errsz) snprintf(err, errsz, "cannot read response body");
        free(rest);
        rc = -1;
      } else {
        if (out_status) *out_status = status;
        if (out_hdrs) *out_hdrs = rest;
        else free(rest);
        *out = (uint8_t *)bod;
        if (out_len) *out_len = blen;
      }
      free(hd);
    }
  }

  fs_remove_file(hdr_tmp);
  fs_remove_file(data_tmp);
  if (body_tmp) fs_remove_file(body_tmp);
  free(hdr_tmp);
  free(data_tmp);
  free(body_tmp);
  free(atpath);
  return rc;
}
