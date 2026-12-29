#ifndef MY_DEFAULT_INCLUDED
#define MY_DEFAULT_INCLUDED

/* Functions that libmysqlclient exports without a public header: option files and the
 * hash of a password. */
#include "mysql.h"

/* Memory of a parser: a list of blocks that start with the address of the block before.
 */
typedef struct MEM_ROOT {
  void *current_block;
  char *free_start, *free_end;
  size_t block_size, original_block_size, max_capacity, allocated_size;
  bool error_for_capacity_exceeded;
  void (*error_handler)(void);
  unsigned int psi_key;
} MEM_ROOT;

#ifdef ZIRAN_MYSQL_ENGINE
/* Put the options of an option file in front of the arguments of the program. */
static inline int my_load_defaults(const char *conf_file, const char **groups,
                                   int *argc, char ***argv, MEM_ROOT *alloc,
                                   const char ***default_directories) {
  int64_t at[ZM_SLOTS] = {ZM_AT(conf_file), ZM_AT(groups), ZM_AT(argc),
                          ZM_AT(argv),      ZM_AT(alloc),  ZM_AT(default_directories)};
  return (int)zx_mysql_call(ZM_OP_DEFAULTS, at);
}

/* The hash of a password for the server, with a new salt. TO needs 512 bytes. */
static inline void my_make_scrambled_password(char *to, const char *password,
                                              size_t pass_len) {
  int64_t at[ZM_SLOTS] = {ZM_AT(password), ZM_AT(to), (int64_t)pass_len};
  zx_mysql_call(ZM_OP_PASSWORD, at);
}
#else
int my_load_defaults(const char *conf_file, const char **groups, int *argc,
                     char ***argv, MEM_ROOT *alloc, const char ***default_directories);
void my_make_scrambled_password(char *to, const char *password, size_t pass_len);
#endif
#endif
