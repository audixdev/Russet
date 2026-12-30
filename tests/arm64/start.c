// SPDX-License-Identifier: GPL-3.0-or-later
// Arguments, environment, stdio and the exit code.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>

static int initialised;
__attribute__((constructor)) static void init(void) { initialised = 1; }

int main(int argc, char** argv) {
  struct utsname u;
  uname(&u);
  printf("constructor %d, machine %s, page %ld\n", initialised, u.machine, sysconf(_SC_PAGESIZE));
  for (int i = 1; i < argc; i++) printf("arg %d: %s\n", i, argv[i]);
  const char* e = getenv("RUSSET_TEST");
  printf("env: %s\n", e ? e : "(none)");
  char line[64];
  if (fgets(line, sizeof line, stdin)) printf("stdin: %s", line);
  fflush(stdout);
  return 42;
}
