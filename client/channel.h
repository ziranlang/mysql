#ifndef ZIRAN_MYSQL_CHANNEL_H
#define ZIRAN_MYSQL_CHANNEL_H

/* Packets to and from the server, on a socket that never blocks.
 *
 * A function that returns a ZmStatus can wait. In a quick call, which the nonblocking
 * functions make, it returns NET_ASYNC_NOT_READY instead, and the next call goes on at
 * the same place. ZM_BEGIN, ZM_STEP and ZM_END keep that place in a member of the
 * connection, so local variables do not last over a step. */
#include "connection.h"
#include <zlib.h>
#include <zstd.h>

#define ZM_BEGIN(place)                                                                \
  switch (place) {                                                                     \
  case 0:
#define ZM_PLACE(place)                                                                \
  place = __LINE__;                                                                    \
  if (0) {                                                                             \
  case __LINE__:;                                                                      \
  }
#define ZM_STEP(place, call)                                                           \
  do {                                                                                 \
    ZM_PLACE(place)                                                                    \
    ZmStatus zm_status = (call);                                                       \
    if (zm_status != NET_ASYNC_COMPLETE) {                                             \
      if (zm_status != NET_ASYNC_NOT_READY) {                                          \
        place = 0;                                                                     \
      }                                                                                \
      return zm_status;                                                                \
    }                                                                                  \
  } while (0)
#define ZM_END(place)                                                                  \
  }                                                                                    \
  place = 0;                                                                           \
  return NET_ASYNC_COMPLETE
/* Return before the end. */
#define ZM_LEAVE(place, status)                                                        \
  do {                                                                                 \
    place = 0;                                                                         \
    return status;                                                                     \
  } while (0)

enum { ZM_HEADER = 4, ZM_FRAME = 7, ZM_LARGEST = 0xffffff, ZM_CHUNK = 16384 };

static inline int64_t zm_now(void) {
  int64_t at[ZM_SLOTS] = {0};
  return zm_host(ZM_OP_CLOCK, at);
}

/* Close the socket and forget the bytes that were on their way. */
static inline void zm_disconnect(MYSQL *m) {
  ZmLink *l = &m->link;
  if (l->open) {
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket)};
    zm_host(ZM_OP_CLOSE, at);
  }
  zsql_drop(&l->out);
  zsql_drop(&l->in);
  zsql_drop(&l->frames);
  l->open = l->secure = l->local = l->expired = false;
  l->sent = l->from = l->next = l->joined = l->frames_from = 0;
  l->sequence = l->frame = 0;
  l->compression = ZM_PLAIN;
  l->packet = zm_reader("", 0);
  l->state = ZM_IDLE;
  l->at_command = l->at_query = l->at_result = l->at_fields = l->at_file = 0;
  l->at_drop = l->at_stmt = l->at_cursor = 0;
  l->again = false;
}

/* The connection cannot go on. */
static inline ZmStatus zm_lost_as(MYSQL *m, unsigned int code, int number) {
  const char *stage = m->link.stage;
  zm_disconnect(m);
  m->server_status &= ~(unsigned)(SERVER_MORE_RESULTS_EXISTS | SERVER_STATUS_IN_TRANS);
  if (code == 2013 && stage) {
    zm_fail_as(m, 2055, zm_error_text(2055), stage, number);
    m->error_code = 2013;
  } else {
    zm_fail(m, code);
  }
  return NET_ASYNC_ERROR;
}

static inline ZmStatus zm_lost(MYSQL *m, unsigned int code) {
  return zm_lost_as(m, code, 0);
}

/* The server did not answer in time. */
static inline ZmStatus zm_late(MYSQL *m) {
  if (m->link.stage && m->link.connecting == CONNECT_STAGE_READ_GREETING) {
    m->link.stage = "waiting for initial communication packet";
  }
  return zm_lost_as(m, 2013, ETIMEDOUT);
}

/* Wait until the socket is ready, or tell a quick call for what it has to wait. */
static inline ZmStatus zm_wait(MYSQL *m, int64_t need) {
  ZmLink *l = &m->link;
  int events = need == ZM_WAIT_WRITE ? ZM_WRITABLE : ZM_READABLE;
  enum mysql_option option =
      events == ZM_WRITABLE ? MYSQL_OPT_WRITE_TIMEOUT : MYSQL_OPT_READ_TIMEOUT;
  int64_t limit = m->settings[option].number ? m->settings[option].number * 1000LL : -1;
  if (l->deadline) {
    limit = l->deadline - zm_now();
    limit = limit < 0 ? 0 : limit;
  }
  if (l->quick) {
    l->wanted = events;
    l->patience = limit;
    if (!l->expired && limit) {
      l->paused = true;
      return NET_ASYNC_NOT_READY;
    }
    return zm_late(m);
  }
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket), events, limit};
  return zm_host(ZM_OP_WAIT, at) > 0 ? NET_ASYNC_COMPLETE : zm_late(m);
}

/* ---- reading ---- */

/* Get at least one more byte from the socket. */
static inline ZmStatus zm_fill(MYSQL *m, ZsqlBuffer *to) {
  ZmLink *l = &m->link;
  for (;;) {
    unsigned char *room = zsql_room(to, ZM_CHUNK);
    if (!room) {
      return zm_lost(m, 2008);
    }
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket), ZSQL_ADDRESS(room),
                            (int64_t)(to->room - to->size)};
    int64_t count = zm_host(ZM_OP_READ, at);
    if (count > 0) {
      to->size += (size_t)count;
      return NET_ASYNC_COMPLETE;
    }
    if (count != ZM_WAIT_READ && count != ZM_WAIT_WRITE) {
      return zm_lost(m, 2013);
    }
    ZmStatus status = zm_wait(m, count);
    if (status != NET_ASYNC_COMPLETE) {
      return status;
    }
  }
}

/* Unpack one compressed frame of exactly PLAIN bytes. */
static inline bool zm_unpack(int kind, unsigned char *to, size_t plain,
                             const unsigned char *from, size_t size) {
  if (kind == ZM_ZLIB) {
    uLongf length = (uLongf)plain;
    return uncompress(to, &length, from, (uLong)size) == Z_OK && length == plain;
  }
  ZSTD_DCtx *d = ZSTD_createDCtx();
  ZSTD_inBuffer in = {from, size, 0};
  ZSTD_outBuffer out = {to, plain, 0};
  size_t left = d ? 1 : 0;
  while (left && !ZSTD_isError(left)) {
    size_t before = in.pos + out.pos;
    left = ZSTD_decompressStream(d, &out, &in);
    if (left && before == in.pos + out.pos) {
      break;
    }
  }
  ZSTD_freeDCtx(d);
  return d && !left && in.pos == size && out.pos == plain;
}

/* Get more bytes of packets, which can be in compressed frames. */
static inline ZmStatus zm_more(MYSQL *m) {
  ZmLink *l = &m->link;
  if (l->compression == ZM_PLAIN) {
    return zm_fill(m, &l->in);
  }
  for (;;) {
    size_t have = l->frames.size - l->frames_from;
    const unsigned char *head = zsql_at(&l->frames, l->frames_from);
    if (have >= ZM_FRAME && have - ZM_FRAME >= zm_load(head, 3)) {
      size_t size = (size_t)zm_load(head, 3), plain = (size_t)zm_load(head + 4, 3);
      unsigned char *to = zsql_room(&l->in, plain ? plain : size);
      if (!to) {
        return zm_lost(m, 2008);
      }
      if (!plain) {
        memcpy(to, head + ZM_FRAME, size);
        plain = size;
      } else if (!zm_unpack(l->compression, to, plain, head + ZM_FRAME, size)) {
        return zm_lost(m, 2027);
      }
      l->in.size += plain;
      l->frame = (unsigned char)(head[3] + 1);
      l->frames_from += ZM_FRAME + size;
      return NET_ASYNC_COMPLETE;
    }
    if (l->frames_from) {
      memmove(l->frames.data, head, have);
      l->frames.size = have;
      l->frames_from = 0;
    }
    ZmStatus status = zm_fill(m, &l->frames);
    if (status != NET_ASYNC_COMPLETE) {
      return status;
    }
  }
}

static inline size_t zm_largest(const MYSQL *m) {
  unsigned long size = m->settings[MYSQL_OPT_MAX_ALLOWED_PACKET].bytes;
  return !size ? 64 << 20 : size > 1 << 30 ? 1 << 30 : (size_t)size;
}

/* Read one packet. It lasts until the next one is read. */
static inline ZmStatus zm_receive(MYSQL *m) {
  ZmLink *l = &m->link;
  if (l->again) {
    l->again = false;
    return NET_ASYNC_COMPLETE;
  }
  for (;;) {
    size_t have = l->in.size - l->from;
    unsigned char *start = zsql_at(&l->in, l->from);
    if (have >= l->next + ZM_HEADER) {
      unsigned char *head = start + l->next;
      size_t size = (size_t)zm_load(head, 3);
      if (l->joined + size > zm_largest(m)) {
        return zm_lost(m, 2020);
      }
      if (have - l->next - ZM_HEADER >= size) {
        /* A server counts packets in frames from the number of the frame. Before it
         * ends an idle connection, it tells why without being asked. */
        bool late = size && head[4] == 255 && !head[3];
        if (head[3] != l->sequence && l->compression == ZM_PLAIN && !late) {
          return zm_lost(m, 2027);
        }
        l->sequence = (unsigned char)(head[3] + 1);
        if (l->next) {
          memmove(start + ZM_HEADER + l->joined, head + ZM_HEADER, size);
        }
        l->joined += size;
        l->next += ZM_HEADER + size;
        if (size == ZM_LARGEST) {
          continue;
        }
        l->packet = zm_reader(start + ZM_HEADER, l->joined);
        l->from += l->next;
        l->next = l->joined = 0;
        return NET_ASYNC_COMPLETE;
      }
    }
    if (l->from) {
      memmove(l->in.data, start, have);
      l->in.size = have;
      l->from = 0;
    }
    ZmStatus status = zm_more(m);
    if (status != NET_ASYNC_COMPLETE) {
      return status;
    }
  }
}

/* The first byte of the present packet, or -1 if it is empty. */
static inline int zm_first(const MYSQL *m) {
  const ZmReader *r = &m->link.packet;
  return r->at < r->end ? r->at[0] : -1;
}

/* Take the error of a server from its packet. */
static inline ZmStatus zm_server_error(MYSQL *m) {
  ZmReader r = m->link.packet;
  zm_take(&r, 1);
  unsigned int code = (unsigned int)zm_int(&r, 2);
  if (r.bad || (m->mariadb &&
                ((code >= 2000 && code < 3000) || (code >= 5000 && code < 6000)))) {
    return zm_lost(m, 2027);
  }
  char state[6] = "HY000";
  if (zm_left(&r) >= 6 && r.at[0] == '#') {
    memcpy(state, r.at + 1, 5);
    zm_take(&r, 6);
  }
  size_t size = zm_left(&r);
  zm_fail_as(m, code, "%.*s", size < 511 ? (int)size : 511, (const char *)r.at);
  memcpy(m->sqlstate, state, sizeof state);
  m->server_status &= ~(unsigned)SERVER_MORE_RESULTS_EXISTS;
  return NET_ASYNC_ERROR;
}

/* Read the server's answer. An error in it fails. */
static inline ZmStatus zm_reply(MYSQL *m) {
  for (;;) {
    ZmStatus status = zm_receive(m);
    if (status != NET_ASYNC_COMPLETE || zm_first(m) != 255) {
      return status;
    }
    ZmReader r = m->link.packet;
    zm_take(&r, 1);
    if (zm_int(&r, 2) != 65535 || r.bad) {
      return zm_server_error(m);
    }
    /* How far a long command is. Servers send how many texts follow, always 1, before
     * the rest. */
    zm_int(&r, 1);
    unsigned int stage = (unsigned int)zm_int(&r, 1);
    unsigned int stages = (unsigned int)zm_int(&r, 1);
    double percent = (double)zm_int(&r, 3) / 1000.0;
    size_t size;
    const unsigned char *text = zm_bytes(&r, &size);
    if (r.bad) {
      return zm_lost(m, 2027);
    }
    if (m->progress) {
      m->progress(m, stage, stages, percent, text ? (const char *)text : "",
                  (unsigned int)size);
    }
  }
}

/* ---- writing ---- */

/* Begin a packet and return the buffer for its content. */
static inline ZsqlBuffer *zm_compose(MYSQL *m) {
  ZmLink *l = &m->link;
  if (l->out.room > 1 << 20) {
    zsql_drop(&l->out);
  }
  l->out.size = l->sent = 0;
  l->out.failed = l->packed = false;
  zm_put_zeros(&l->out, ZM_HEADER);
  return &l->out;
}

/* Begin the packet of a command. */
static inline ZsqlBuffer *zm_command(MYSQL *m, int command) {
  ZmLink *l = &m->link;
  l->sequence = l->frame = 0;
  m->executed = NULL;
  ZsqlBuffer *b = zm_compose(m);
  zm_put_int(b, (uint64_t)command, 1);
  return b;
}

/* Put compressed frames around the packets. */
static inline bool zm_pack_frames(ZmLink *l) {
  ZsqlBuffer framed = {0};
  ZSTD_CCtx *c = l->compression == ZM_ZSTD ? ZSTD_createCCtx() : NULL;
  if (c) {
    ZSTD_CCtx_setParameter(c, ZSTD_c_compressionLevel, l->level);
  }
  for (size_t at = 0; at < l->out.size;) {
    enum { SMALL = 50 };

    size_t plain = l->out.size - at, size = 0;
    plain = plain > ZM_LARGEST ? ZM_LARGEST : plain;
    const unsigned char *from = l->out.data + at;
    unsigned char *to = zsql_room(&framed, ZM_FRAME + plain);
    if (!to) {
      break;
    }
    /* Only a frame that gets smaller is compressed. */
    if (plain >= SMALL && l->compression == ZM_ZLIB) {
      uLongf length = (uLongf)compressBound((uLong)plain);
      unsigned char *packed = malloc(length);
      if (packed && compress2(packed, &length, from, (uLong)plain, l->level) == Z_OK &&
          length < plain) {
        size = length;
        memcpy(to + ZM_FRAME, packed, size);
      }
      free(packed);
    } else if (plain >= SMALL && c) {
      ZSTD_inBuffer in = {from, plain, 0};
      ZSTD_outBuffer out = {to + ZM_FRAME, plain - 1, 0};
      ZSTD_CCtx_setPledgedSrcSize(c, plain);
      size_t left = ZSTD_compressStream2(c, &out, &in, ZSTD_e_end);
      if (!left) {
        size = out.pos;
      } else {
        /* It did not get smaller. Begin the next frame with a fresh state. */
        ZSTD_freeCCtx(c);
        c = ZSTD_createCCtx();
      }
    }
    if (!size) {
      memcpy(to + ZM_FRAME, from, plain);
    }
    zm_store(to, size ? size : plain, 3);
    to[3] = l->frame++;
    zm_store(to + 4, size ? plain : 0, 3);
    framed.size += ZM_FRAME + (size ? size : plain);
    at += plain;
  }
  ZSTD_freeCCtx(c);
  if (framed.failed) {
    zsql_drop(&framed);
    return false;
  }
  zsql_drop(&l->out);
  l->out = framed;
  return true;
}

/* Finish the packet and make it ready to send. Content of 16 MiB and more goes in
 * several packets, and the last one of them is always shorter. */
static inline bool zm_pack(ZmLink *l) {
  size_t size = l->out.size - ZM_HEADER;
  size_t extra = l->out.failed ? 0 : size / ZM_LARGEST;
  if (extra) {
    zsql_room(&l->out, extra * ZM_HEADER);
  }
  if (l->out.failed) {
    return false;
  }
  for (size_t i = extra + 1; i-- > 0;) {
    size_t at = i * (size_t)ZM_LARGEST;
    size_t part = size - at < ZM_LARGEST ? size - at : ZM_LARGEST;
    unsigned char *head = l->out.data + at + i * ZM_HEADER;
    memmove(head + ZM_HEADER, l->out.data + ZM_HEADER + at, part);
    zm_store(head, part, 3);
    head[3] = (unsigned char)(l->sequence + i);
  }
  l->out.size += extra * ZM_HEADER;
  l->sequence = (unsigned char)(l->sequence + extra + 1);
  return l->compression == ZM_PLAIN || zm_pack_frames(l);
}

/* Write what zm_compose began. */
static inline ZmStatus zm_send(MYSQL *m) {
  ZmLink *l = &m->link;
  if (!l->packed) {
    if (l->out.size - ZM_HEADER > zm_largest(m) && !l->out.failed) {
      return zm_refuse(m, 2020);
    }
    if (!zm_pack(l)) {
      return zm_lost(m, 2008);
    }
    l->packed = true;
  }
  while (l->sent < l->out.size) {
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket),
                            ZSQL_ADDRESS(l->out.data + l->sent),
                            (int64_t)(l->out.size - l->sent)};
    int64_t count = zm_host(ZM_OP_WRITE, at);
    if (count > 0) {
      l->sent += (size_t)count;
      continue;
    }
    if (count != ZM_WAIT_READ && count != ZM_WAIT_WRITE) {
      return zm_lost(m, l->stage ? 2013 : 2006);
    }
    ZmStatus status = zm_wait(m, count);
    if (status != NET_ASYNC_COMPLETE) {
      return status;
    }
  }
  return NET_ASYNC_COMPLETE;
}

/* ---- the end of a command ---- */

static inline void zm_forget_changes(MYSQL *m) {
  while (m->changes) {
    ZmChange *c = m->changes;
    m->changes = c->next;
    free(c);
  }
  m->change = NULL;
}

static inline bool zm_add_change(MYSQL *m, int type, const void *data, size_t size) {
  ZmChange *c = malloc(sizeof(ZmChange) + size + 1), **end = &m->changes;
  if (!c) {
    return false;
  }
  while (*end) {
    end = &(*end)->next;
  }
  c->next = NULL;
  c->type = type;
  c->size = size;
  if (size) {
    memcpy(c->data, data, size);
  }
  c->data[size] = 0;
  *end = c;
  return true;
}

static inline const MY_CHARSET_INFO *zm_charset_named(const char *name);

/* Read what changed in the session. */
static inline void zm_read_changes(MYSQL *m, ZmReader *all) {
  while (!all->bad && zm_left(all)) {
    int type = (int)zm_int(all, 1);
    size_t size, length, more;
    const unsigned char *data = zm_bytes(all, &size), *value;
    if (!data) {
      all->bad = true;
      return;
    }
    ZmReader r = zm_reader(data, size);
    switch (type) {
    case SESSION_TRACK_SYSTEM_VARIABLES:
      while (!r.bad && zm_left(&r)) {
        data = zm_bytes(&r, &length);
        value = zm_bytes(&r, &more);
        if (!data || !value) {
          all->bad = true;
          return;
        }
        if (!zm_add_change(m, type, data, length) ||
            !zm_add_change(m, type, value, more)) {
          return;
        }
        ZmChange *last = m->changes;
        while (last->next->next) {
          last = last->next;
        }
        if (!strcmp(last->data, "character_set_client")) {
          /* Escape texts for the character set that the server now expects. */
          const MY_CHARSET_INFO *cs = zm_charset_named(last->next->data);
          if (cs && (!m->charset || strcmp(cs->csname, m->charset->csname))) {
            m->charset = cs;
          }
        }
      }
      break;
    case SESSION_TRACK_GTIDS:
      /* A byte tells how the identifiers are written. There is only one way. */
      zm_int(&r, 1);
      data = zm_bytes(&r, &length);
      if (data) {
        zm_add_change(m, type, data, length);
      }
      break;
    case SESSION_TRACK_STATE_CHANGE:
      /* The value is "1". MariaDB sends it with one length, MySQL with two. */
      data = size == 1 ? zm_take(&r, length = 1) : zm_bytes(&r, &length);
      if (data) {
        zm_add_change(m, type, data, length);
      }
      break;
    default:
      data = zm_bytes(&r, &length);
      if (data) {
        zm_add_change(m, type, data, length);
        if (type == SESSION_TRACK_SCHEMA) {
          free(m->db);
          m->db = length ? zm_copy(data, length) : NULL;
        }
      }
    }
    all->bad = all->bad || r.bad;
  }
}

static inline void zm_set_status(MYSQL *m, ZmReader *r) {
  m->server_status = (unsigned int)zm_int(r, 2);
  m->warning_count = (unsigned int)zm_int(r, 2);
}

/* Tell the program about the state of the server if it wants that. */
static inline void zm_report(MYSQL *m) {
  if (!m->tell) {
    return;
  }
  m->tell(m->tell_data, STATUS_TYPE, m->server_status);
  for (const ZmChange *c = m->changes; c; c = c->next) {
    MARIADB_CONST_STRING text = {c->data, c->size}, value = {NULL, 0};
    int type = c->type;
    if (type == SESSION_TRACK_SYSTEM_VARIABLES && c->next) {
      c = c->next;
      value.str = c->data;
      value.length = c->size;
      m->tell(m->tell_data, SESSION_TRACK_TYPE, type, &text, &value);
    } else {
      m->tell(m->tell_data, SESSION_TRACK_TYPE, type, &text);
    }
  }
  zm_forget_changes(m);
}

/* Take the result of a command from its last packet. The rows of a result end with the
 * same content, or with a short one from servers that do not know the longer form. */
static inline ZmStatus zm_finish(MYSQL *m, bool rows) {
  ZmReader r = m->link.packet;
  zm_take(&r, 1);
  if (rows && !(m->client_flag & CLIENT_DEPRECATE_EOF)) {
    m->warning_count = (unsigned int)zm_int(&r, 2);
    m->server_status = (unsigned int)zm_int(&r, 2);
    if (!r.bad) {
      zm_report(m);
    }
    return r.bad ? zm_lost(m, 2027) : NET_ASYNC_COMPLETE;
  }
  uint64_t changed = zm_length(&r, NULL), id = zm_length(&r, NULL);
  if (!rows) {
    m->affected_rows = changed;
    m->insert_id = id;
  }
  zm_set_status(m, &r);
  zm_forget_changes(m);
  if (!r.bad && zm_left(&r)) {
    size_t size = zm_left(&r);
    const unsigned char *text = r.at;
    if (m->client_flag & CLIENT_SESSION_TRACK) {
      text = zm_bytes(&r, &size);
    } else {
      zm_take(&r, size);
    }
    if (!r.bad && size && !rows) {
      free(m->info);
      m->info = zm_copy(text, size);
    }
    if ((m->client_flag & CLIENT_SESSION_TRACK) &&
        (m->server_status & SERVER_SESSION_STATE_CHANGED)) {
      ZmReader changes = zm_reader("", 0);
      const unsigned char *data = zm_bytes(&r, &size);
      if (data) {
        changes = zm_reader(data, size);
      }
      zm_read_changes(m, &changes);
      r.bad = r.bad || changes.bad;
    }
  }
  if (!r.bad) {
    zm_report(m);
  }
  return r.bad ? zm_lost(m, 2027) : NET_ASYNC_COMPLETE;
}

/* Whether the present packet ends the rows of a result. A row can begin with the same
 * byte only when it is longer than any such packet. */
static inline bool zm_is_end(const MYSQL *m) {
  size_t size = zm_left(&m->link.packet);
  return zm_first(m) == 254 &&
         size < (m->client_flag & CLIENT_DEPRECATE_EOF ? (size_t)ZM_LARGEST : 9);
}

static inline int mysql_session_track_get_next(MYSQL *mysql,
                                               enum enum_session_state_type type,
                                               const char **data, size_t *length) {
  ZmChange *c = mysql->change;
  while (c && c->type != (int)type) {
    c = c->next;
  }
  mysql->change = c ? c->next : NULL;
  if (data) {
    *data = c ? c->data : NULL;
  }
  if (length) {
    *length = c ? c->size : 0;
  }
  return c == NULL;
}

static inline int mysql_session_track_get_first(MYSQL *mysql,
                                                enum enum_session_state_type type,
                                                const char **data, size_t *length) {
  mysql->change = mysql->changes;
  return mysql_session_track_get_next(mysql, type, data, length);
}
#endif
