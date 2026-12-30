// SPDX-License-Identifier: GPL-3.0-or-later
// Signals: sent to itself, from a timer, from a bad access, and a child's end.
#define _GNU_SOURCE
#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t got, fired;
static void* volatile where;
static sigjmp_buf back;
static void on_usr1(int s, siginfo_t* i, void* u) { (void)u; got = s == SIGUSR1 && i->si_pid == getpid(); }
static void on_alarm(int s) { (void)s; fired++; }
static void on_fault(int s, siginfo_t* i, void* u) { (void)u; where = i->si_addr; siglongjmp(back, s); }

int main(void) {
  struct sigaction a = {.sa_sigaction = on_usr1, .sa_flags = SA_SIGINFO};
  sigaction(SIGUSR1, &a, 0);
  double keep = 1.25;
  raise(SIGUSR1);
  printf("raised: %d, kept %g\n", got, keep);

  sigset_t set, old;
  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);
  sigprocmask(SIG_BLOCK, &set, &old);
  got = 0;
  raise(SIGUSR1);
  printf("blocked: %d", got);
  sigprocmask(SIG_SETMASK, &old, 0);
  printf(", unblocked: %d\n", got);

  // while guest code loops, and while it sleeps
  signal(SIGALRM, on_alarm);
  struct itimerval once = {.it_value = {.tv_usec = 50000}};
  setitimer(ITIMER_REAL, &once, 0);
  while (!fired) {}
  setitimer(ITIMER_REAL, &once, 0);
  struct timespec ten = {.tv_sec = 10};
  const int slept = nanosleep(&ten, 0);
  printf("alarms: %d, sleep ended early: %d\n", fired, slept == -1 && errno == EINTR);

  struct sigaction f = {.sa_sigaction = on_fault, .sa_flags = SA_SIGINFO};
  sigaction(SIGSEGV, &f, 0);
  char* page = mmap(0, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  int s;
  if ((s = sigsetjmp(back, 1)) == 0) page[123] = 1;
  printf("write fault: signal %d, right address: %d\n", s, where == page + 123);
  munmap(page, 4096);
  if ((s = sigsetjmp(back, 1)) == 0) (void)*(volatile char*)(page + 5);
  printf("read fault: signal %d, right address: %d\n", s, where == page + 5);
  signal(SIGSEGV, SIG_DFL);

  fflush(stdout);
  int status;
  pid_t p = fork();
  if (p == 0) _exit(7);
  waitpid(p, &status, 0);
  printf("child exit: %d\n", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
  fflush(stdout);
  p = fork();
  if (p == 0) { kill(getpid(), SIGTERM); _exit(1); }
  waitpid(p, &status, 0);
  printf("child signal: %d\n", WIFSIGNALED(status) ? WTERMSIG(status) : -1);
  return 0;
}
