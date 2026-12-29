/* The option parser, option files and passwords of the MySQL tools. */
#include "show.h"
#include <my_getopt.h>
#include <my_default.h>

typedef struct Settings {
  char *user, *copied;
  unsigned int port;
  int level;
  bool quick, slow;
  unsigned long long size;
  double ratio;
  unsigned long mode;
  unsigned long long parts;
} Settings;

static Settings now;
static const char *modes[] = {"fast", "safe", "exact", NULL};
static TYPELIB mode_names = {3, "modes", modes, NULL};

static struct my_option options[] = {
    {.name = "user",
     .id = 'u',
     .comment = "Name.",
     .value = &now.user,
     .var_type = GET_STR,
     .arg_type = REQUIRED_ARG},
    {.name = "copied",
     .id = 300,
     .value = &now.copied,
     .var_type = GET_STR_ALLOC,
     .arg_type = REQUIRED_ARG},
    {.name = "port",
     .id = 'P',
     .value = &now.port,
     .var_type = GET_UINT,
     .arg_type = REQUIRED_ARG,
     .def_value = 3306,
     .max_value = 65535},
    {.name = "level",
     .id = 301,
     .value = &now.level,
     .var_type = GET_INT,
     .arg_type = OPT_ARG,
     .def_value = 2,
     .min_value = -5,
     .max_value = 9},
    {.name = "quick",
     .id = 'q',
     .value = &now.quick,
     .var_type = GET_BOOL,
     .arg_type = NO_ARG},
    {.name = "slow",
     .id = 302,
     .value = &now.slow,
     .var_type = GET_BOOL,
     .arg_type = NO_ARG,
     .def_value = 1},
    {.name = "size",
     .id = 303,
     .value = &now.size,
     .var_type = GET_ULL,
     .arg_type = REQUIRED_ARG,
     .max_value = 1ull << 40,
     .block_size = 1024},
    {.name = "ratio",
     .id = 304,
     .value = &now.ratio,
     .var_type = GET_DOUBLE,
     .arg_type = REQUIRED_ARG},
    {.name = "mode",
     .id = 305,
     .value = &now.mode,
     .typelib = &mode_names,
     .var_type = GET_ENUM,
     .arg_type = REQUIRED_ARG},
    {.name = "parts",
     .id = 306,
     .value = &now.parts,
     .typelib = &mode_names,
     .var_type = GET_SET,
     .arg_type = REQUIRED_ARG},
    {.name = "help", .id = '?', .var_type = GET_NO_ARG, .arg_type = NO_ARG},
    {0}};

static bool option_seen(int id, const struct my_option *option, char *argument) {
  printf("  option %d %s = %s\n", id, option->name, shown(argument));
  return id == '?';
}

static void parse(int count, char **list) {
  now = (Settings){0};
  int status = handle_options(&count, &list, options, option_seen);
  printf("status %d, user %s, copied %s, port %u, level %d, quick %d, slow %d\n",
         status, shown(now.user), shown(now.copied), now.port, now.level, now.quick,
         now.slow);
  printf("size %llu, ratio %.3f, mode %lu, parts %llu, rest", now.size, now.ratio,
         now.mode, now.parts);
  for (int i = 0; i < count; i++) {
    printf(" %s", list[i]);
  }
  printf("\n");
}

static void parser(void) {
  char *all[] = {"tool",
                 "-uanna",
                 "--copied=text",
                 "first",
                 "--port",
                 "4000",
                 "--level=99",
                 "-q",
                 "--skip-slow",
                 "--size=3K",
                 "--ratio=0.125",
                 "--mode=safe",
                 "--parts=fast,exact",
                 "--",
                 "--user=last",
                 NULL};
  char *stopped[] = {"tool", "--help", "--port=5", NULL};
  char *unknown[] = {"tool", "--nothing=1", NULL};
  char *missing[] = {"tool", "--user", NULL};
  parse(15, all);
  parse(3, stopped);
  parse(2, unknown);
  parse(2, missing);
}

static void files(void) {
  char path[512];
  const char *groups[] = {"ziran", NULL}, **folders = NULL;
  char *own[] = {"tool", "--level=4", NULL}, **list = own;
  int count = 2;
  MEM_ROOT memory = {.block_size = 512, .original_block_size = 512};
  snprintf(path, sizeof path, "%s/options.cnf", getenv("MYSQL_TEST_FILES"));
  CHECK(!my_load_defaults(path, groups, &count, &list, &memory, &folders));
  for (int i = 0; i < count; i++) {
    printf("argument %s\n", list[i]);
  }
  CHECK(!list[count]);
  for (int i = 0; folders && folders[i]; i++) {
    printf("folder %s\n", folders[i]);
  }
  CHECK(memory.current_block);
  parse(count, list);
}

static void passwords(void) {
  char first[512], second[512];
  my_make_scrambled_password(first, "secret", 6);
  my_make_scrambled_password(second, "secret", 6);
  printf("hash %.3s of %d, new salt %d\n", first, (int)strlen(first),
         strcmp(first, second) != 0);
  char *typed = get_tty_password("Password: ");
  printf("typed %s\n", shown(typed));
}

int main(void) {
  CHECK(!mysql_server_init(0, NULL, NULL));
  parser();
  files();
  passwords();
  mysql_server_end();
  printf("done\n");
  return 0;
}
