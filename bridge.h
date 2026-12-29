#ifndef ZIRAN_BRIDGE_H
#define ZIRAN_BRIDGE_H

#include "zx/memory.h"
#include "zx/runtime.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* The event that ends a registration. */
enum { BRIDGE_RELEASE = 0 };

/* Calls between a C library and functions of a ZX program. The library keeps host
 * records. Only addresses in the image's C memory reach the program. The includer
 * names the library in BRIDGE_LIBRARY. */
typedef struct EngineText {
  struct EngineText *next;
  char data[];
} EngineText;

typedef struct EngineFrame {
  struct EngineFrame *outer;
  ZxRuntime *runtime;
  EngineText *texts;
  ZxValue error;
  ZxRoots roots;
  int failed;
} EngineFrame;

/* The call from ZX that the engine is running for on this thread, if any. */
static _Thread_local EngineFrame *engine_frame;

static void engine_enter(ZxRuntime *r, EngineFrame *f) {
  *f = (EngineFrame){.outer = engine_frame,
                     .runtime = r,
                     .error = zx_void(),
                     .roots = {r->roots, NULL, 1}};
  f->roots.values = &f->error;
  r->roots = &f->roots;
  engine_frame = f;
}

static void engine_unwind(EngineFrame *f) {
  while (f->texts) {
    EngineText *text = f->texts;
    f->texts = text->next;
    free(text);
  }
  engine_frame = f->outer;
  f->runtime->roots = f->roots.parent;
}

/* Continue the exception or the end of a callback once the library has returned. */
static void engine_leave(EngineFrame *f) {
  engine_unwind(f);
  if (f->runtime->trapped) {
    zx_trap_continue(f->runtime);
  }
  if (f->failed) {
    zx_throw(f->runtime, f->error);
  }
}

static _Noreturn void engine_throw(const char *text) {
  EngineFrame *f = engine_frame;
  ZxValue error = zx_utf8(f->runtime, text);
  engine_unwind(f);
  zx_throw(f->runtime, error);
}

static ZxMemory *engine_linear(void) {
  return &engine_frame->runtime->memory;
}

/* Only an operation can end the program this way, never a callback. */
static _Noreturn void engine_trap(void) {
  ZxMemory *m = engine_linear();
  engine_unwind(engine_frame);
  zx_memory_trap(m);
}

static int engine_inside(int64_t address, uint64_t size) {
  uint64_t end = engine_linear()->size;
  return address > 0 && (uint64_t)address <= end && size <= end - (uint64_t)address;
}

/* SIZE bytes of C memory at ADDRESS, or NULL for a null pointer. The memory of some
 * hosts moves when it grows, so a view ends at the next allocation or callback. */
static void *engine_bytes(int64_t address, uint64_t size) {
  if (!address) {
    return NULL;
  }
  if (!engine_inside(address, size)) {
    engine_trap();
  }
  return engine_linear()->base + address;
}

/* The same for text that a callback returned, or NULL if it is not valid. */
static char *engine_peek(int64_t address) {
  if (!engine_inside(address, 1)) {
    return NULL;
  }
  char *text = (char *)engine_linear()->base + address;
  return memchr(text, 0, engine_linear()->size - (size_t)address) ? text : NULL;
}

static char *engine_view(int64_t address) {
  char *text = engine_peek(address);
  if (address && !text) {
    engine_trap();
  }
  return text;
}

/* A copy that lasts until the operation returns. */
static void *engine_data(int64_t address, uint64_t size) {
  const void *view = engine_bytes(address, size);
  if (!view) {
    return NULL;
  }
  EngineText *copy = malloc(sizeof *copy + (size_t)size + 1);
  if (!copy) {
    engine_throw(BRIDGE_LIBRARY " is out of memory");
  }
  memcpy(copy->data, view, (size_t)size);
  copy->data[size] = 0;
  copy->next = engine_frame->texts;
  engine_frame->texts = copy;
  return copy->data;
}

static char *engine_text(int64_t address) {
  const char *text = engine_view(address);
  return text ? engine_data(address, strlen(text)) : NULL;
}

static uint32_t engine_alloc(size_t size) {
  return size < UINT32_MAX / 2 ? zx_memory_alloc(engine_linear(), (uint32_t)size) : 0;
}

static void engine_release(uint32_t address) {
  if (address) {
    zx_memory_free(engine_linear(), address);
  }
}

/* A copy with a zero byte after it. */
static uint32_t engine_copy(const void *data, size_t size) {
  uint32_t address = data ? engine_alloc(size + 1) : 0;
  if (address) {
    char *to = engine_bytes(address, size + 1);
    memcpy(to, data, size);
    to[size] = 0;
  }
  return address;
}

static uint32_t engine_copy_text(const char *text) {
  return engine_copy(text, text ? strlen(text) : 0);
}

static void engine_store(int64_t address, const void *data, size_t size) {
  void *to = engine_bytes(address, size);
  if (to) {
    memcpy(to, data, size);
  }
}

/* A pointer in C memory takes eight bytes. */
enum { ENGINE_POINTER = 8 };

static void engine_store_pointer(int64_t address, uint32_t pointer) {
  uint64_t value = pointer;
  engine_store(address, &value, sizeof value);
}

static uint32_t engine_pointer_at(int64_t address) {
  uint64_t value = 0;
  memcpy(&value, engine_bytes(address, sizeof value), sizeof value);
  return (uint32_t)value;
}

static ZxValue engine_value_at(int64_t address) {
  return engine_bytes(address, 4)
             ? zx_memory_load_value(engine_linear(), (uint32_t)address)
             : zx_void();
}

static void engine_handle(int64_t address, ZxValue handle) {
  engine_bytes(address, 4);
  zx_memory_store_value(engine_linear(), (uint32_t)address, handle);
}

/* Run the ZX function of a registration. AT holds its arguments and results.
 * Returns 0 if it threw or no ZX call is active, as when a runtime ends. */
static int engine_run(uint32_t call, int event, int64_t *at, size_t count) {
  EngineFrame *f = engine_frame;
  if (!f || !call || f->runtime->trapped || (f->failed && event != BRIDGE_RELEASE)) {
    return 0;
  }
  ZxRuntime *r = f->runtime;
  size_t size = count * sizeof *at;
  int64_t head[] = {call, event};
  uint32_t address = engine_alloc(sizeof head + size);
  if (!address) {
    return 0;
  }
  char *slots = engine_bytes(address, sizeof head + size);
  memcpy(slots, head, sizeof head);
  if (size) {
    memcpy(slots + sizeof head, at, size);
  }
  ZxValue argument = zx_number(address), result = zx_void();
  int ok = zx_protected_call(r, engine_value_at(call), &argument, 1, &result);
  engine_frame = f;
  if (ok && size) {
    memcpy(at, (char *)engine_bytes(address, sizeof head + size) + sizeof head, size);
  } else if (!ok && !f->failed) {
    f->failed = 1;
    f->error = result;
  }
  engine_release(address);
  return ok;
}

/* A registration of the program that the library holds as its own pointer. */
typedef struct EngineCall {
  uint32_t guest;
  ZxRuntime *runtime;
} EngineCall;

/* Only the runtime that made a registration can run it, inside one of its calls. */
static int call_run(const EngineCall *call, int event, int64_t *at, size_t count) {
  return call && engine_frame && call->runtime == engine_frame->runtime &&
         engine_run(call->guest, event, at, count);
}

static EngineCall *call_new(int64_t guest) {
  engine_bytes(guest, 4);
  EngineCall *call = malloc(sizeof *call);
  if (call) {
    *call = (EngineCall){(uint32_t)guest, engine_frame->runtime};
  } else {
    engine_run((uint32_t)guest, BRIDGE_RELEASE, NULL, 0);
    engine_throw(BRIDGE_LIBRARY " is out of memory");
  }
  return call;
}

static void call_free(void *call) {
  call_run(call, BRIDGE_RELEASE, NULL, 0);
  free(call);
}

/* The collector must not run the program, so a finalizer hides the current frame. */
static EngineFrame *engine_finalize(void) {
  EngineFrame *f = engine_frame;
  engine_frame = NULL;
  return f;
}

static void engine_resume(EngineFrame *f) {
  engine_frame = f;
}

/* A host object behind a handle of the program. KIND is zero after it has ended. */
typedef struct EngineObject {
  int kind;
  void *pointer;
  void *extra;
} EngineObject;

/* Provided by the includer: end the host object, clear its record and return a status.
 */
static int64_t object_end(EngineObject *o);

static void object_finalize(void *data) {
  EngineFrame *f = engine_finalize();
  object_end(data);
  free(data);
  engine_resume(f);
}

static const ZxClass engine_class = {BRIDGE_LIBRARY, object_finalize, NULL};

/* Put a new object into the handle at ADDRESS. The caller sets its pointer. */
static EngineObject *object_new(int64_t address, int kind) {
  engine_bytes(address, 4);
  EngineObject *o = calloc(1, sizeof *o);
  if (!o) {
    engine_throw(BRIDGE_LIBRARY " is out of memory");
  }
  o->kind = kind;
  engine_handle(address,
                zx_userdata(engine_frame->runtime, &engine_class, o, zx_void()));
  return o;
}

static EngineObject *object_at(int64_t address, int kind) {
  EngineObject *o =
      address ? zx_userdata_data(engine_value_at(address), &engine_class) : NULL;
  return o && o->kind == kind ? o : NULL;
}

static void *object_pointer(int64_t address, int kind) {
  EngineObject *o = object_at(address, kind);
  return o ? o->pointer : NULL;
}

/* Put P into a handle unless it is NULL. at[1] tells whether the handle has it. */
static EngineObject *object_put(int64_t *at, int64_t address, int kind, void *p) {
  at[1] = p != NULL;
  if (!p) {
    return NULL;
  }
  EngineObject *o = object_new(address, kind);
  o->pointer = p;
  return o;
}

#endif
