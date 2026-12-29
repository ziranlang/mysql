/* Find the server through DNS. service.py runs this program. */
#include "show.h"

int main(void) {
  MYSQL *m = mysql_init(NULL);
  if (!mysql_real_connect_dns_srv(m, "_mysql._tcp.ziran.test", "tester", "", "test",
                                  0)) {
    show_error("not connected", m);
    return 1;
  }
  printf("connected to %s\n", mysql_get_host_info(m));
  show_query(m, "SELECT USER(), DATABASE()");
  mysql_close(m);
  m = mysql_init(NULL);
  CHECK(
      !mysql_real_connect_dns_srv(m, "_other._tcp.ziran.test", "tester", "", NULL, 0));
  show_error("unknown", m);
  mysql_close(m);
  mysql_server_end();
  printf("done\n");
  return 0;
}
