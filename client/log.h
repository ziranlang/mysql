#ifndef ZIRAN_MYSQL_LOG_H
#define ZIRAN_MYSQL_LOG_H

/* Read the binary log of a server. */
#include "statement.h"

/* Ask for the log from a file and a position on. */
static inline ZmStatus zm_log_open(MYSQL *m, MYSQL_RPL *log) {
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_command);
  ZM_STEP(l->at_command, zm_start(m));
  {
    const char *name = log->file_name ? log->file_name : "";
    size_t size = log->file_name_length ? log->file_name_length : strlen(name);
    size_t set = log->gtid_set_encoded_size;
    if (log->flags & MYSQL_RPL_GTID) {
      ZsqlBuffer *b = zm_command(m, 0x1e);
      zm_put_int(b, log->flags & 0xffff, 2);
      zm_put_int(b, log->server_id, 4);
      zm_put_int(b, size, 4);
      zsql_put(b, name, size);
      zm_put_int(b, log->start_position, 8);
      zm_put_int(b, set, 4);
      if (log->fix_gtid_set) {
        unsigned char *to = zsql_room(b, set);
        if (to) {
          log->fix_gtid_set(log, to);
          b->size += set;
        }
      } else if (log->gtid_set_arg) {
        zsql_put(b, log->gtid_set_arg, set);
      } else {
        zm_put_zeros(b, set);
      }
    } else {
      ZsqlBuffer *b = zm_command(m, 0x12);
      zm_put_int(b, log->start_position, 4);
      zm_put_int(b, log->flags & 0xffff, 2);
      zm_put_int(b, log->server_id, 4);
      zsql_put(b, name, size);
    }
  }
  ZM_STEP(l->at_command, zm_send(m));
  l->state = ZM_LOG;
  ZM_END(l->at_command);
}

/* Read the next event. Its first byte is zero, and at the end its size is. */
static inline ZmStatus zm_log_fetch(MYSQL *m, MYSQL_RPL *log) {
  enum { TYPE_AT = 5, HEARTBEAT = 27 };

  log->size = 0;
  log->buffer = NULL;
  if (m->link.state != ZM_LOG) {
    return m->link.open ? zm_refuse(m, 2014) : zm_refuse(m, 2006);
  }
  for (;;) {
    ZmStatus status = zm_receive(m);
    if (status != NET_ASYNC_COMPLETE) {
      return status;
    }
    const unsigned char *data = m->link.packet.at;
    size_t size = zm_left(&m->link.packet);
    if (zm_first(m) == 255) {
      m->link.state = ZM_IDLE;
      return zm_server_error(m);
    }
    if (zm_first(m) == 254 && size < 9) {
      m->link.state = ZM_IDLE;
      return NET_ASYNC_COMPLETE;
    }
    if (zm_first(m) != 0) {
      return zm_lost(m, 2027);
    }
    if ((log->flags & MYSQL_RPL_SKIP_HEARTBEAT) && size > TYPE_AT &&
        data[TYPE_AT] == HEARTBEAT) {
      continue;
    }
    log->buffer = data;
    log->size = (unsigned long)size;
    return NET_ASYNC_COMPLETE;
  }
}

static inline int mysql_binlog_open(MYSQL *m, MYSQL_RPL *log) {
  zm_block(m);
  return zm_log_open(m, log) != NET_ASYNC_COMPLETE;
}

static inline int mysql_binlog_fetch(MYSQL *m, MYSQL_RPL *log) {
  zm_block(m);
  return zm_log_fetch(m, log) != NET_ASYNC_COMPLETE;
}

static inline void mysql_binlog_close(MYSQL *m, MYSQL_RPL *log) {
  log->size = 0;
  log->buffer = NULL;
  if (m->link.state == ZM_LOG) {
    /* The server would send events for ever. */
    zm_disconnect(m);
  }
}
#endif
