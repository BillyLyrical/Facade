/* dandy — facade to HTML/WebSocket bridge
 *
 * Pure C server: connects to facade via face API, serves an HTML page,
 * and bridges widget trees to the browser over WebSocket.
 *
 * Ported from v1 dandy (facehand) to v2 face API.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>

#include <facade/opcodes.h>
#include <facade/reverse_opcodes.h>
#include <facade/face.h>
/* Must precede log.h: log_init() only exists under FACADE_LOG_FILE, and
 * libipc is built with it — without this the face logs into a NULL FILE*. */
#define FACADE_LOG_FILE
#include <facade/log.h>

/* ── constants ─────────────────────────────────────────────────── */

#define MAX_WIDGETS     512
#define MAX_PROPS        32
#define MAX_WS_CLIENTS   32
#define MAX_CLIENT_BUF   65536
#define MAX_HTTP_LINE    4096
#define MAX_PROP_STR     256

static const char *WS_MAGIC = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

/* ── SHA-1 (minimal, for WebSocket handshake) ─────────────────── */

static void sha1(const uint8_t *msg, size_t len, uint8_t out[20]) {
    uint32_t h0 = 0x67452301, h1 = 0xEFCDAB89, h2 = 0x98BADCFE,
             h3 = 0x10325476, h4 = 0xC3D2E1F0;
    size_t ml = len * 8;
    size_t pl = len;
    while (pl % 64 != 56) pl++;
    pl += 8;
    uint8_t *buf = calloc(pl, 1);
    memcpy(buf, msg, len);
    buf[len] = 0x80;
    for (int i = 0; i < 8; i++)
        buf[pl - 1 - i] = (uint8_t)(ml >> (i * 8));

    for (size_t off = 0; off < pl; off += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; i++)
            w[i] = (uint32_t)buf[off+i*4] << 24 | (uint32_t)buf[off+i*4+1] << 16 |
                    (uint32_t)buf[off+i*4+2] << 8 | buf[off+i*4+3];
        for (int i = 16; i < 80; i++) {
            uint32_t t = w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16];
            w[i] = (t << 1) | (t >> 31);
        }
        uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20)      { f = (b & c) | (~b & d);          k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d;                   k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else              { f = b ^ c ^ d;                   k = 0xCA62C1D6; }
            uint32_t temp = ((a << 5) | (a >> 27)) + f + e + k + w[i];
            e = d; d = c; c = (b << 30) | (b >> 2); b = a; a = temp;
        }
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
    }
    free(buf);
    for (int i = 0; i < 4; i++) {
        out[i]      = (uint8_t)(h0 >> (24 - i * 8));
        out[i + 4]  = (uint8_t)(h1 >> (24 - i * 8));
        out[i + 8]  = (uint8_t)(h2 >> (24 - i * 8));
        out[i + 12] = (uint8_t)(h3 >> (24 - i * 8));
        out[i + 16] = (uint8_t)(h4 >> (24 - i * 8));
    }
}

/* ── Base64 encode ────────────────────────────────────────────── */

static size_t b64_encode(const uint8_t *in, size_t len, char *out, size_t cap) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t j = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t n = (uint32_t)in[i] << 16;
        if (i + 1 < len) n |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < len) n |= (uint32_t)in[i + 2];
        if (j + 4 < cap) {
            out[j++] = T[(n >> 18) & 0x3F];
            out[j++] = T[(n >> 12) & 0x3F];
            out[j++] = (i + 1 < len) ? T[(n >> 6) & 0x3F] : '=';
            out[j++] = (i + 2 < len) ? T[n & 0x3F] : '=';
        }
    }
    if (j < cap) out[j] = '\0';
    return j;
}

/* ── JSON helpers ─────────────────────────────────────────────── */

static void json_appendf(char **dst, size_t *len, size_t *cap,
                         const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

static void json_appendf(char **dst, size_t *len, size_t *cap,
                         const char *fmt, ...) {
    va_list ap;
    for (;;) {
        size_t avail = *cap - *len;
        va_start(ap, fmt);
        int n = vsnprintf(*dst + *len, avail, fmt, ap);
        va_end(ap);
        if (n < 0) return;
        if ((size_t)n < avail) { *len += (size_t)n; return; }
        size_t need = *len + (size_t)n + 1;
        if (need < *cap * 2) need = *cap * 2;
        char *nb = realloc(*dst, need);
        if (!nb) return;
        *dst = nb;
        *cap = need;
    }
}

static void json_escape_append(char **dst, size_t *len, size_t *cap,
                                const char *src) {
    for (const char *p = src; *p; p++) {
        char esc = 0;
        switch (*p) {
            case '"':  esc = '"'; break;
            case '\\': esc = '\\'; break;
            case '\n': esc = 'n'; break;
            case '\r': esc = 'r'; break;
            case '\t': esc = 't'; break;
            default:
                if ((unsigned char)*p < 0x20) {
                    if (*len + 7 >= *cap) { *cap *= 2; *dst = realloc(*dst, *cap); }
                    json_appendf(dst, len, cap, "\\u%04x", (unsigned char)*p);
                    continue;
                }
                if (*len + 1 >= *cap) { *cap *= 2; *dst = realloc(*dst, *cap); }
                (*dst)[(*len)++] = *p;
                continue;
        }
        if (*len + 2 >= *cap) { *cap *= 2; *dst = realloc(*dst, *cap); }
        (*dst)[(*len)++] = '\\';
        (*dst)[(*len)++] = esc;
    }
}

/* ── widget/prop names ────────────────────────────────────────── */
/* Formal names from the spec-generated reverse_opcodes (SDK). */

static const char *prop_name(int32_t key) {
    const char *n = property_name(key);
    /* reverse_opcodes returns "unknown" for unmapped keys — treat as absent */
    if (n && strcmp(n, "unknown") == 0) return NULL;
    return n;
}

/* ── widget tree state ────────────────────────────────────────── */

typedef struct {
    int32_t  key;
    uint8_t  type;
    int64_t  i;
    double   f;
    uint8_t  b;
    char     s[MAX_PROP_STR];
} HtmlProp;

typedef struct {
    uint32_t node_id;
    int32_t  widget_type;
    uint16_t child_count;
    uint32_t child_ids[64];
    HtmlProp props[MAX_PROPS];
    int      prop_count;
} HtmlWidget;

typedef struct {
    HtmlWidget widgets[MAX_WIDGETS];
    int        count;
    uint32_t   root_id;
    uint32_t   session_id; /* Topology A pair with surface_id */
    uint16_t   surface_id;
    int        tree_built;
    /* Last broadcast tree JSON — replayed to WS clients that connect after
     * on_done (browser opens later than the face handoff). */
    char      *last_json;
    size_t     last_json_len;
} HtmlTree;

static void html_tree_init(HtmlTree *t) {
    free(t->last_json);
    memset(t, 0, sizeof(*t));
}

static HtmlWidget *html_tree_find(HtmlTree *t, uint32_t node_id) {
    for (int i = 0; i < t->count; i++)
        if (t->widgets[i].node_id == node_id)
            return &t->widgets[i];
    return NULL;
}

static HtmlWidget *html_tree_add(HtmlTree *t, uint32_t node_id, int32_t wtype) {
    if (t->count >= MAX_WIDGETS) return NULL;
    HtmlWidget *w = &t->widgets[t->count++];
    memset(w, 0, sizeof(*w));
    w->node_id = node_id;
    w->widget_type = wtype;
    return w;
}

/* ── JSON tree builder ────────────────────────────────────────── */

static void build_tree_json(HtmlTree *t, char **out, size_t *out_len) {
    size_t cap = 4096;
    size_t len = 0;
    char *buf = malloc(cap);

    #define EMIT(...) json_appendf(&buf, &len, &cap, __VA_ARGS__)

    EMIT("{\"type\":\"tree\",\"widgets\":[");

    for (int i = 0; i < t->count; i++) {
        HtmlWidget *w = &t->widgets[i];
        if (w->widget_type == WIDGET_VAR) continue;

        if (i > 0) EMIT(",");
        EMIT("{\"id\":%u,\"type\":\"%s\",\"props\":{", w->node_id, widget_name(w->widget_type));

        int first_prop = 1;
        for (int j = 0; j < w->prop_count; j++) {
            HtmlProp *p = &w->props[j];
            const char *pname = prop_name(p->key);
            if (!pname) continue;

            if (!first_prop) EMIT(",");
            first_prop = 0;

            switch (p->type) {
                case TAG_STRING:
                    EMIT("\"%s\":\"", pname);
                    json_escape_append(&buf, &len, &cap, p->s);
                    EMIT("\"");
                    break;
                case TAG_INT:
                    EMIT("\"%s\":%ld", pname, (long)p->i);
                    break;
                case TAG_FLOAT:
                    EMIT("\"%s\":%.6g", pname, p->f);
                    break;
                case TAG_BOOL:
                    EMIT("\"%s\":%s", pname, p->b ? "true" : "false");
                    break;
                default:
                    break;
            }
        }

        EMIT("}");

        if (w->child_count > 0) {
            EMIT(",\"children\":[");
            for (int j = 0; j < w->child_count; j++) {
                if (j > 0) EMIT(",");
                EMIT("%u", w->child_ids[j]);
            }
            EMIT("]");
        }

        EMIT("}");
    }

    EMIT("],\"root\":%u}", t->root_id);
    #undef EMIT

    *out = buf;
    *out_len = len;
}

/* ── websocket client state ───────────────────────────────────── */

typedef struct {
    int     fd;
    int     upgraded;
    char    buf[MAX_CLIENT_BUF];
    size_t  buf_len;
} WsClient;

static WsClient ws_clients[MAX_WS_CLIENTS];
static int      ws_count = 0;

static int ws_add(int fd) {
    if (ws_count >= MAX_WS_CLIENTS) { close(fd); return -1; }
    WsClient *c = &ws_clients[ws_count++];
    c->fd = fd;
    c->upgraded = 1; /* handshake already done by caller */
    c->buf_len = 0;
    int flag = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
    return 0;
}

static void ws_remove(int fd) {
    for (int i = 0; i < ws_count; i++) {
        if (ws_clients[i].fd == fd) {
            close(fd);
            ws_clients[i] = ws_clients[--ws_count];
            return;
        }
    }
}

/* ── websocket frame send ─────────────────────────────────────── */

static int ws_send_frame(int fd, const char *data, size_t len) {
    uint8_t header[10];
    int hdrlen;
    header[0] = 0x81;
    if (len < 126) {
        header[1] = (uint8_t)len;
        hdrlen = 2;
    } else if (len < 65536) {
        header[1] = 126;
        header[2] = (uint8_t)(len >> 8);
        header[3] = (uint8_t)(len);
        hdrlen = 4;
    } else {
        header[1] = 127;
        for (int i = 0; i < 8; i++)
            header[2 + i] = (uint8_t)(len >> (56 - i * 8));
        hdrlen = 10;
    }
    if (send(fd, header, hdrlen, MSG_NOSIGNAL) != hdrlen) return -1;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n <= 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

static void ws_broadcast(const char *data, size_t len) {
    for (int i = ws_count - 1; i >= 0; i--) {
        if (ws_clients[i].upgraded && ws_send_frame(ws_clients[i].fd, data, len) < 0)
            ws_remove(ws_clients[i].fd);
    }
}

/* Replay cached tree to a just-upgraded client (late join). */
static void ws_send_cached_tree(int fd, const HtmlTree *t) {
    if (t && t->last_json && t->last_json_len > 0)
        ws_send_frame(fd, t->last_json, t->last_json_len);
}

/* ── websocket frame receive ──────────────────────────────────── */

static int ws_process_frame(WsClient *c, char *out, size_t *out_len) {
    if (c->buf_len < 2) return 0;
    uint8_t *p = (uint8_t *)c->buf;
    int masked = p[1] & 0x80;
    uint64_t payload_len = p[1] & 0x7F;
    size_t offset = 2;

    if (payload_len == 126) {
        if (c->buf_len < 4) return 0;
        payload_len = ((uint64_t)p[2] << 8) | p[3];
        offset = 4;
    } else if (payload_len == 127) {
        if (c->buf_len < 10) return 0;
        payload_len = 0;
        for (int i = 0; i < 8; i++)
            payload_len = (payload_len << 8) | p[2 + i];
        offset = 10;
    }

    size_t mask_offset = offset;
    if (masked) offset += 4;
    size_t total = offset + payload_len;
    if (c->buf_len < total) return 0;

    uint8_t opcode = p[0] & 0x0F;

    if (opcode == 0x01 && payload_len > 0) {
        memcpy(out, c->buf + offset, payload_len);
        if (masked) {
            uint8_t *mask = (uint8_t *)c->buf + mask_offset;
            for (uint64_t i = 0; i < payload_len; i++)
                out[i] ^= mask[i % 4];
        }
        out[payload_len] = '\0';
        *out_len = payload_len;
    }

    memmove(c->buf, c->buf + total, c->buf_len - total);
    c->buf_len -= total;

    if (opcode == 0x08) { ws_remove(c->fd); return -1; }
    if (opcode == 0x09) {
        uint8_t pong[2] = {0x8A, 0x00};
        send(c->fd, pong, 2, MSG_NOSIGNAL);
        return 0;
    }
    if (opcode == 0x01 && *out_len > 0) return 1;
    return 0;
}

/* ── minimal JSON field extractors ────────────────────────────── */

static int json_get_string(const char *json, const char *key, char *out, size_t cap) {
    char needle[128];
    snprintf(needle, sizeof(needle), "\"%s\":", key);
    const char *p = strstr(json, needle);
    if (!p) return 0;
    p += strlen(needle);
    while (*p == ' ') p++;
    if (*p != '"') return 0;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < cap) {
        if (*p == '\\' && *(p + 1)) { p++; }
        out[i++] = *p++;
    }
    out[i] = '\0';
    return 1;
}

static int json_get_value_number(const char *json, double *out) {
    const char *p = strstr(json, "\"value\":");
    if (!p) return 0;
    p += 8;
    while (*p == ' ') p++;
    char *end;
    *out = strtod(p, &end);
    return (end != p) ? 1 : 0;
}

/* ── handle client message from WebSocket ─────────────────────── */

static facade_face_conn_t *g_face = NULL;
static HtmlTree g_tree;

static void handle_client_msg(const char *msg) {
    char type[32] = {0};
    if (!json_get_string(msg, "type", type, sizeof(type))) return;

    if (strcmp(type, "signal") == 0) {
        char name[128] = {0};
        if (!json_get_string(msg, "name", name, sizeof(name))) return;
        char val_buf[1024] = {0};
        int has_val = json_get_string(msg, "value", val_buf, sizeof(val_buf));
        if (has_val && val_buf[0])
            facade_face_send_signal_string(g_face, g_tree.session_id, g_tree.surface_id, name, val_buf);
        else
            facade_face_send_signal_none(g_face, g_tree.session_id, g_tree.surface_id, name);
    } else if (strcmp(type, "var") == 0) {
        char key[128] = {0};
        if (!json_get_string(msg, "key", key, sizeof(key))) return;

        const char *vp = strstr(msg, "\"value\":");
        if (!vp) return;
        vp += 8;
        while (*vp == ' ') vp++;

        if (*vp == '"') {
            char val[1024] = {0};
            json_get_string(msg, "value", val, sizeof(val));
            facade_face_send_var_string(g_face, g_tree.session_id, g_tree.surface_id, key, val);
        } else if (strncmp(vp, "true", 4) == 0 || strncmp(vp, "false", 5) == 0) {
            int b = (strncmp(vp, "true", 4) == 0);
            facade_face_send_var_bool(g_face, g_tree.session_id, g_tree.surface_id, key, b ? 1 : 0);
        } else {
            double d = 0;
            if (json_get_value_number(msg, &d)) {
                if (d == (int)d)
                    facade_face_send_var_int(g_face, g_tree.session_id, g_tree.surface_id, key, (int64_t)d);
                else
                    facade_face_send_var_float(g_face, g_tree.session_id, g_tree.surface_id, key, d);
            }
        }
    }
}

/* ── HTTP file serving ────────────────────────────────────────── */

static char g_docroot[PATH_MAX];

static const char *content_type(const char *path) {
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";
    if (strcmp(ext, ".html") == 0) return "text/html";
    if (strcmp(ext, ".css") == 0) return "text/css";
    if (strcmp(ext, ".js") == 0) return "application/javascript";
    if (strcmp(ext, ".json") == 0) return "application/json";
    if (strcmp(ext, ".png") == 0) return "image/png";
    if (strcmp(ext, ".svg") == 0) return "image/svg+xml";
    if (strcmp(ext, ".ico") == 0) return "image/x-icon";
    return "application/octet-stream";
}

static void http_serve_file(int fd, const char *path) {
    char full[PATH_MAX + 256];
    snprintf(full, sizeof(full), "%s/%s", g_docroot, path);

    int ffd = open(full, O_RDONLY);
    if (ffd < 0) {
        const char *resp = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send(fd, resp, strlen(resp), MSG_NOSIGNAL);
        return;
    }

    struct stat st;
    if (fstat(ffd, &st) < 0 || !S_ISREG(st.st_mode)) {
        close(ffd);
        const char *resp = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send(fd, resp, strlen(resp), MSG_NOSIGNAL);
        return;
    }

    FILE *f = fdopen(ffd, "rb");
    if (!f) {
        close(ffd);
        const char *resp = "HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send(fd, resp, strlen(resp), MSG_NOSIGNAL);
        return;
    }

    char header[512];
    snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %ld\r\n"
        "Connection: close\r\n"
        "Cache-Control: no-cache\r\n"
        "\r\n",
        content_type(path), (long)st.st_size);
    send(fd, header, strlen(header), MSG_NOSIGNAL);

    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        send(fd, buf, n, MSG_NOSIGNAL);
    fclose(f);
}

/* ── WebSocket handshake ──────────────────────────────────────── */

static int ws_handshake(int fd, const char *request) {
    const char *key = strstr(request, "Sec-WebSocket-Key:");
    if (!key) return -1;
    key += 19;
    while (*key == ' ') key++;
    char key_buf[128] = {0};
    int ki = 0;
    while (*key && *key != '\r' && *key != '\n' && ki < 127)
        key_buf[ki++] = *key++;

    char concat[256];
    snprintf(concat, sizeof(concat), "%s%s", key_buf, WS_MAGIC);

    uint8_t hash[20];
    sha1((const uint8_t *)concat, strlen(concat), hash);

    char b64[32];
    b64_encode(hash, 20, b64, sizeof(b64));

    char resp[512];
    snprintf(resp, sizeof(resp),
        "HTTP/1.1 101 Switching Protocols\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Accept: %s\r\n"
        "\r\n", b64);
    send(fd, resp, strlen(resp), MSG_NOSIGNAL);
    return 0;
}

/* ── HTTP request handling ────────────────────────────────────── */

static void http_handle_request(int fd) {
    char buf[MAX_HTTP_LINE * 2];
    ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);
    if (n <= 0) { close(fd); return; }
    buf[n] = '\0';

    char method[16] = {0}, path[256] = {0};
    sscanf(buf, "%15s %255s", method, path);

    if (strstr(buf, "Upgrade: websocket") || strstr(buf, "upgrade: websocket")) {
        if (ws_handshake(fd, buf) == 0) {
            if (ws_add(fd) == 0) {
                /* Late join: on_done often fires before the browser connects. */
                ws_send_cached_tree(fd, &g_tree);
                log_info("dandy: websocket client connected (tree_built=%d)", g_tree.tree_built);
            }
            return;
        }
        close(fd);
        return;
    }

    if (strcmp(method, "GET") != 0) {
        const char *resp = "HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send(fd, resp, strlen(resp), MSG_NOSIGNAL);
        close(fd);
        return;
    }

    if (strcmp(path, "/") == 0) http_serve_file(fd, "index.html");
    else if (strcmp(path, "/style.css") == 0) http_serve_file(fd, "style.css");
    else if (strcmp(path, "/client.js") == 0) http_serve_file(fd, "client.js");
    else http_serve_file(fd, path + 1);

    close(fd);
}

/* ── facade face callbacks (v2 API) ───────────────────────────── */

static void on_widget(uint16_t session_id, uint16_t sid, int32_t widget_type, uint32_t node_id,
                      uint8_t child_count, const uint32_t *child_ids, void *ud) {
    HtmlTree *t = ud;
    /* Capture pair early — client signals can only arrive after on_done,
     * but keep it here so rebuilds (on_close → on_widget) stay correct. */
    t->session_id = session_id;
    t->surface_id = sid;
    HtmlWidget *e = html_tree_find(t, node_id);
    if (e) {
        e->child_count = child_count;
        if (child_ids && child_count > 0) {
            int n = child_count < 64 ? child_count : 64;
            memcpy(e->child_ids, child_ids, n * sizeof(uint32_t));
        }
        return;
    }
    e = html_tree_add(t, node_id, widget_type);
    if (!e) return;
    if (t->count == 1) t->root_id = node_id;
    e->child_count = child_count;
    if (child_ids && child_count > 0) {
        int n = child_count < 64 ? child_count : 64;
        memcpy(e->child_ids, child_ids, n * sizeof(uint32_t));
    }
}

static void on_prop(uint16_t session_id, uint16_t sid, uint32_t node_id, int32_t prop_key,
                    uint8_t type, const void *val, uint16_t val_len, void *ud) {
    (void)sid; (void)val_len;
    HtmlTree *t = ud;
    HtmlWidget *w = html_tree_find(t, node_id);
    if (!w || w->prop_count >= MAX_PROPS) return;

    HtmlProp *hp = &w->props[w->prop_count++];
    hp->key = prop_key;
    hp->type = type;
    switch (type) {
        case TAG_STRING:
            if (val) {
                strncpy(hp->s, (const char *)val, MAX_PROP_STR - 1);
                hp->s[MAX_PROP_STR - 1] = '\0';
            }
            break;
        case TAG_INT:   hp->i = *(const int64_t *)val; break;
        case TAG_FLOAT: hp->f = *(const double *)val; break;
        case TAG_BOOL:  hp->b = *(const uint8_t *)val; break;
        default: break;
    }
}

static void on_done(uint16_t session_id, uint16_t sid, void *ud) {
    HtmlTree *t = ud;

    /* Topology A pair for outbound signal/var — unset here means 0/0 on the
     * wire and the app never sees the message (Quit "does nothing"). */
    t->session_id = session_id;
    t->surface_id = sid;

    log_info("dandy: on_done: %d widgets, root_id=%u s%u/%u",
             t->count, t->root_id, session_id, sid);

    char *json;
    size_t json_len;
    build_tree_json(t, &json, &json_len);

    /* Keep for late WS joiners; free previous snapshot. */
    free(t->last_json);
    t->last_json = json;
    t->last_json_len = json_len;

    ws_broadcast(json, json_len);

    t->tree_built = 1;

    /* Complete handoff — without this the app never gets surface_id,
     * so vars (label text) are never pushed and FACE_SIGNAL has no app. */
    if (g_face)
        facade_face_ready(g_face, session_id, sid);
}

static void on_var(uint16_t session_id, uint16_t sid, uint32_t node_id, int32_t pkey,
                   uint8_t type, const void *val, uint16_t val_len, void *ud) {
    (void)val_len;
    HtmlTree *t = ud;
    t->session_id = session_id;
    t->surface_id = sid;

    const char *pname = prop_name(pkey);
    if (!pname) return;

    log_info("dandy: var node=%u key=%s type=%u", node_id, pname, type);

    size_t cap = 512;
    size_t len = 0;
    char *json = malloc(cap);

    #define VAR_EMIT(...) json_appendf(&json, &len, &cap, __VA_ARGS__)

    switch (type) {
        case TAG_STRING:
            VAR_EMIT("{\"type\":\"var\",\"id\":%u,\"key\":\"%s\",\"value\":\"",
                     node_id, pname);
            json_escape_append(&json, &len, &cap, val ? (const char *)val : "");
            VAR_EMIT("\"}");
            break;
        case TAG_INT:
            VAR_EMIT("{\"type\":\"var\",\"id\":%u,\"key\":\"%s\",\"value\":%ld}",
                     node_id, pname, (long)*(const int64_t *)val);
            break;
        case TAG_FLOAT:
            VAR_EMIT("{\"type\":\"var\",\"id\":%u,\"key\":\"%s\",\"value\":%.6g}",
                     node_id, pname, *(const double *)val);
            break;
        case TAG_BOOL:
            VAR_EMIT("{\"type\":\"var\",\"id\":%u,\"key\":\"%s\",\"value\":%s}",
                     node_id, pname, *(const uint8_t *)val ? "true" : "false");
            break;
        default:
            free(json);
            return;
    }

    #undef VAR_EMIT
    ws_broadcast(json, len);
    free(json);
}

static void on_bind(uint16_t session_id, uint16_t sid, uint32_t node_id, int32_t prop_key,
                    uint8_t bind_type, const char *var_name, void *ud) {
    (void)sid; (void)node_id; (void)prop_key; (void)bind_type; (void)var_name; (void)ud;
}

static void on_signal(uint16_t session_id, uint16_t sid, const char *name, uint8_t type,
                       const void *val, uint16_t val_len, void *ud) {
    (void)sid; (void)type; (void)val; (void)val_len; (void)ud;
    log_info("dandy: signal: %s", name);
}

static void on_close(uint16_t session_id, uint16_t sid, void *ud) {
    (void)ud;
    log_info("dandy: surface %u closed", sid);
    html_tree_init(&g_tree);
    const char *empty = "{\"type\":\"tree\",\"widgets\":[],\"root\":0}";
    ws_broadcast(empty, strlen(empty));
}

/* Phase 5/6: hide for replace — tell the browser to hide, keep the tree. */
static void on_hide(uint16_t session_id, uint16_t sid, uint8_t reason, void *ud) {
    (void)sid; (void)ud;
    log_info("dandy: HIDE_SURFACE reason=%u", reason);
    const char *msg = "{\"type\":\"hide\"}";
    ws_broadcast(msg, strlen(msg));
}

static void on_config(uint16_t session_id, uint16_t sid, uint8_t dialect, const char *content,
                       uint32_t len, void *ud) {
    (void)sid; (void)ud;
    log_info("dandy: stylesheet received (dialect=%u, %u bytes)", dialect, len);
    /* Forward CSS to browser via WebSocket */
    size_t cap = len + 128;
    char *json = malloc(cap);
    size_t jlen = 0;
    json_appendf(&json, &jlen, &cap, "{\"type\":\"css\",\"value\":\"");
    json_escape_append(&json, &jlen, &cap, content);
    json_appendf(&json, &jlen, &cap, "\"}");
    ws_broadcast(json, jlen);
    free(json);
}

static void on_log(int level, const char *msg, void *ud) {
    (void)ud;
    const char *lvl[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    if (level >= 0 && level <= 3)
        fprintf(stderr, "[dandy %s] %s\n", lvl[level], msg);
}

/* ── browser auto-open ────────────────────────────────────────── */

static void open_browser(int port) {
    char url[64];
    snprintf(url, sizeof(url), "http://localhost:%d", port);

    /* --no-browser / DANDY_NO_BROWSER: tests and relaunches shouldn't stack
     * tabs (each tab is another JS client holding a WebSocket). */
    const char *no_b = getenv("DANDY_NO_BROWSER");
    if (no_b && no_b[0] && no_b[0] != '0') return;

    const char *browser = getenv("BROWSER");
    if (!browser) browser = "xdg-open";

    pid_t pid = fork();
    if (pid == 0) {
        execlp(browser, browser, url, (char *)NULL);
        _exit(1);
    }
}

/* ── main ─────────────────────────────────────────────────────── */

int main(int argc, char **argv) {
    setbuf(stderr, NULL);
    setbuf(stdout, NULL);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGPIPE, &sa, NULL);

    const char *facaded_uri = NULL;
    uint32_t session_id = 0;
    int port = 0; /* 0 = derive from session after parse */
    int no_browser = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
            facaded_uri = argv[++i];
        else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
            session_id = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)
            port = atoi(argv[++i]);
        else if (strcmp(argv[i], "--no-browser") == 0)
            no_browser = 1;
    }

    if (!facaded_uri || !session_id) {
        fprintf(stderr, "usage: dandy --facaded-socket <uri> --session-id <id> [--port <port>] [--no-browser]\n");
        return 1;
    }

    /* One origin per session/app: shared 8080 made every face clobber the
     * others' port, and one localStorage lock blocked every other tab.
     * session 1 → 8080, session 2 → 8081, … */
    if (port <= 0)
        port = 8079 + (int)session_id;

    /* libipc is built with FACADE_LOG_FILE, so log lines go to facade_log_fp —
     * which stays NULL without log_init and silently drops every message.
     * veneer/rapture do the same; dandy was missing it and logged nowhere. */
    char log_path[128];
    snprintf(log_path, sizeof(log_path), "/home/clam/dev/tmp/dandy-%u.log", session_id);
    log_init(log_path);
    log_set_session(session_id);
    log_info("dandy: starting: uri=%s session=%u", facaded_uri, session_id);

    /* determine docroot from executable path */
    char exe_path[PATH_MAX];
    ssize_t elen = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (elen > 0) {
        exe_path[elen] = '\0';
        char *slash = strrchr(exe_path, '/');
        if (slash) *slash = '\0';
        snprintf(g_docroot, sizeof(g_docroot), "%s", exe_path);
    } else {
        getcwd(g_docroot, sizeof(g_docroot));
    }

    log_info("dandy: docroot: %s", g_docroot);

    /* ── facade connection (v2 API) ── */
    g_face = facade_face_connect(facaded_uri, session_id);
    if (!g_face) {
        log_error("dandy: failed to connect to facaded at %s", facaded_uri);
        return 1;
    }
    log_info("dandy: connected to facaded");

    html_tree_init(&g_tree);

    facade_face_on_widget(g_face, on_widget, &g_tree);
    facade_face_on_prop(g_face, on_prop, &g_tree);
    facade_face_on_bind(g_face, on_bind, &g_tree);
    facade_face_on_done(g_face, on_done, &g_tree);
    facade_face_on_close(g_face, on_close, NULL);
    facade_face_on_hide(g_face, on_hide, NULL);
    facade_face_on_var(g_face, on_var, &g_tree);
    facade_face_on_signal(g_face, on_signal, NULL);
    facade_face_on_config(g_face, on_config, NULL);
    facade_face_set_log(g_face, on_log, NULL);

    /* Declare capabilities */
    static const uint32_t widgets[] = {
        WIDGET_APP, WIDGET_WINDOW, WIDGET_BOX, WIDGET_LABEL, WIDGET_BUTTON,
        WIDGET_ENTRY, WIDGET_TEXTAREA, WIDGET_SEPARATOR, WIDGET_CHECKBOX,
        WIDGET_RADIO, WIDGET_COMBOBOX, WIDGET_SLIDER, WIDGET_STEPPER,
        WIDGET_IMAGE, WIDGET_LINK, WIDGET_PROGRESSBAR, WIDGET_STATUSBAR,
        WIDGET_NOTEBOOK, WIDGET_SCROLLEDVIEWPORT, WIDGET_GRID, WIDGET_MENUBAR,
        WIDGET_MENU, WIDGET_MENUITEM, WIDGET_TOOLBAR, WIDGET_TOOLITEM,
        WIDGET_HSPACER, WIDGET_VSPACER, WIDGET_FILEPICKER, WIDGET_DIALOG,
        WIDGET_EMOJI, WIDGET_TITLE, WIDGET_EXPANDER, WIDGET_MARKDOWN
    };
    static const uint32_t props[] = {
        PROP_TEXT, PROP_TITLE, PROP_ORIENTATION, PROP_ONCLICK, PROP_ONCHANGE,
        PROP_VALUE, PROP_CHECKED, PROP_PLACEHOLDER, PROP_WIDTH, PROP_HEIGHT,
        PROP_MIN, PROP_MAX, PROP_STEP, PROP_MARGIN, PROP_TOOLTIP, PROP_PASSWORD,
        PROP_NAME, PROP_ALIGN, PROP_URI, PROP_OPTIONS, PROP_MODE, PROP_TYPE,
        PROP_FONT, PROP_STYLE, PROP_SIZE, PROP_COLOUR, PROP_BG_COLOUR, PROP_CHAR,
        PROP_EXPANDED, PROP_EFFECT, PROP_SPEED, PROP_TARGET_URL, PROP_ALT_TEXT,
        PROP_ICON, PROP_ROWS, PROP_EDITABLE, PROP_EXPANDABLE, PROP_BOLD,
        PROP_ITALIC, PROP_STRIKETHROUGH, PROP_MUTED, PROP_HEFT, PROP_UNDERLINE,
        PROP_HIGHLIGHT, PROP_SIGNAL, PROP_DATASOURCE, PROP_ROW, PROP_COL,
        PROP_ROW_SPACING, PROP_COL_SPACING, PROP_TAB_POSITION, PROP_SELECTED,
        PROP_SEND_MODE, PROP_SCALING, PROP_WRAP, PROP_H_SCROLL, PROP_V_SCROLL,
        PROP_NUMERIC, PROP_FILTER, PROP_ICON
    };
    facade_face_set_capabilities(g_face, widgets, sizeof(widgets)/sizeof(widgets[0]),
                                 props, sizeof(props)/sizeof(props[0]));

    /* Request CSS dialect */
    static const uint8_t dialects[] = { 2 }; /* CSS */
    facade_face_set_style_dialects(g_face, dialects, 1);

    /* Send hello */
    char listen_uri[128];
    snprintf(listen_uri, sizeof(listen_uri), "unix:///tmp/dandy-%u.sock", session_id);
    facade_face_hello(g_face, listen_uri);
    log_info("dandy: FACE_HELLO sent, listen=%s", listen_uri);

    /* ── HTTP server socket ── */
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) { log_error("dandy: socket: %s", strerror(errno)); return 1; }
    int reuse = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        log_error("dandy: bind: %s", strerror(errno)); return 1;
    }
    if (listen(listen_fd, 16) < 0) {
        log_error("dandy: listen: %s", strerror(errno)); return 1;
    }

    log_info("dandy: HTTP server on port %d", port);

    /* Auto-open only if no viewer already attached. Restarting the same
     * session must reuse the open tab (it reconnects); a new tab is for a
     * new instance (different session → different port/origin). */
    if (!no_browser) {
        int waited_ms = 0;
        while (waited_ms < 1200 && ws_count == 0) {
            struct pollfd pfd = { .fd = listen_fd, .events = POLLIN };
            if (poll(&pfd, 1, 50) > 0) {
                int cfd = accept(listen_fd, NULL, NULL);
                if (cfd >= 0) http_handle_request(cfd);
            }
            facade_face_drain(g_face);
            waited_ms += 50;
        }
        if (ws_count == 0)
            open_browser(port);
        else
            log_info("dandy: viewer already attached — skip auto-open");
    }

    /* ── main event loop ── */
    int running = 1;
    while (running) {
        struct pollfd fds[3 + MAX_WS_CLIENTS];
        int nfds = 0;

        int face_fd = facade_face_fd(g_face);
        fds[nfds].fd = face_fd;
        fds[nfds].events = POLLIN;
        nfds++;

        /* App channel: hello connects here and sends signals/vars.
         * Without this fd, drain never runs and app_count stays 0. */
        int app_fd = facade_face_app_fd(g_face);
        if (app_fd >= 0) {
            fds[nfds].fd = app_fd;
            fds[nfds].events = POLLIN;
            nfds++;
        }

        fds[nfds].fd = listen_fd;
        fds[nfds].events = POLLIN;
        nfds++;

        for (int i = 0; i < ws_count; i++) {
            fds[nfds].fd = ws_clients[i].fd;
            fds[nfds].events = POLLIN;
            nfds++;
        }

        int ret = poll(fds, (nfds_t)nfds, 100);
        if (ret < 0) break;

        /* Always drain: app accepts/vars can arrive with no broker traffic,
         * and drain_data's poll(0) is cheap when nothing is pending. */
        facade_face_drain(g_face);

        for (int i = 0; i < nfds; i++) {
            if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            int fd = fds[i].fd;

            if (fd == face_fd || fd == app_fd) {
                /* drained above */
            } else if (fd == listen_fd) {
                int cfd = accept(listen_fd, NULL, NULL);
                if (cfd >= 0) http_handle_request(cfd);
            } else {
                WsClient *c = NULL;
                for (int j = 0; j < ws_count; j++) {
                    if (ws_clients[j].fd == fd) { c = &ws_clients[j]; break; }
                }
                if (!c) continue;

                ssize_t n = recv(fd, c->buf + c->buf_len,
                                 sizeof(c->buf) - c->buf_len, 0);
                if (n <= 0) {
                    log_info("dandy: ws client disconnected");
                    ws_remove(fd);
                    continue;
                }
                c->buf_len += (size_t)n;

                while (c->buf_len > 0) {
                    char payload[MAX_CLIENT_BUF];
                    size_t payload_len = 0;
                    int rc = ws_process_frame(c, payload, &payload_len);
                    if (rc < 0) break;
                    if (rc == 1 && payload_len > 0)
                        handle_client_msg(payload);
                    if (rc == 0) break;
                }
            }
        }
    }

    if (g_face) facade_face_disconnect(g_face);
    close(listen_fd);
    log_info("dandy: exited");
    return 0;
}
