#ifndef MY_GETOPT_INCLUDED
#define MY_GETOPT_INCLUDED

/* The option parser that libmysqlclient exports without a public header. */
#include <mysql.h>

#define GET_NO_ARG 1
#define GET_BOOL 2
#define GET_INT 3
#define GET_UINT 4
#define GET_LONG 5
#define GET_ULONG 6
#define GET_LL 7
#define GET_ULL 8
#define GET_STR 9
#define GET_STR_ALLOC 10
#define GET_DISABLED 11
#define GET_ENUM 12
#define GET_SET 13
#define GET_DOUBLE 14
#define GET_FLAGSET 15
#define GET_PASSWORD 16

enum get_opt_arg_type { NO_ARG, OPT_ARG, REQUIRED_ARG };

typedef struct TYPELIB {
  size_t count;
  const char *name;
  const char **type_names;
  unsigned int *type_lengths;
} TYPELIB;

struct my_option {
  const char *name;
  int id;
  const char *comment;
  void *value, *u_max_value;
  TYPELIB *typelib;
  unsigned long var_type;
  enum get_opt_arg_type arg_type;
  long long def_value, min_value;
  unsigned long long max_value;
  void *arg_source;
  long block_size;
  void *app_type;
};

typedef bool (*my_get_one_option)(int, const struct my_option *, char *);

#ifdef ZIRAN_MYSQL_ENGINE
typedef char
    zx_mysql_layout_option[sizeof(struct my_option) == sizeof(ZmOption) ? 1 : -1];
typedef char zx_mysql_layout_names[sizeof(TYPELIB) == sizeof(ZmNames) ? 1 : -1];

typedef struct zx_mysql_parser {
  zx_value run;
  int run_space;
  my_get_one_option function;
} zx_mysql_parser;

static void zx_mysql_parser_event(double address) {
  int64_t *at = ZM_POINTER(int64_t *, address);
  if (at[1] == ZM_EVENT_ARGUMENT) {
    at[2] = ZM_POINTER(zx_mysql_parser *, at[0])
                ->function((int)at[2], ZM_POINTER(const struct my_option *, at[3]),
                           ZM_POINTER(char *, at[4]));
  }
}

/* Read the options at the start of an argument list into the program's variables. */
static inline int handle_options(int *argc, char ***argv,
                                 const struct my_option *longopts,
                                 my_get_one_option get_one_option) {
  zx_mysql_parser *parser = calloc(1, sizeof(zx_mysql_parser));
  if (!parser) {
    return 1;
  }
  parser->run = zxv_callback(zx_mysql_parser_event);
  parser->function = get_one_option;
  int64_t at[ZM_SLOTS] = {ZM_AT(argc), ZM_AT(argv), ZM_AT(longopts),
                          get_one_option ? ZM_AT(parser) : 0};
  int status = (int)zx_mysql_call(ZM_OP_ARGUMENTS, at);
  free(parser);
  return status;
}
#else
int handle_options(int *argc, char ***argv, const struct my_option *longopts,
                   my_get_one_option get_one_option);
#endif
#endif
