// SPDX-License-Identifier: GPL-3.0-or-later
// Threads, mutexes, condition variables, thread-local storage and atomics. Built twice: with the exclusive
// load/store pairs, and with the LSE atomic instructions macOS uses everywhere.
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>

enum { kThreads = 8, kRounds = 100000 };
static atomic_long added;
static _Atomic uint8_t small;
static atomic_long maximum;
static unsigned __int128 wide;
static long locked;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t turned = PTHREAD_COND_INITIALIZER;
static int turn;
static __thread long mine = 7;

// Two halves that must always change together
static void wide_add(void) {
  unsigned __int128 old = __atomic_load_n(&wide, __ATOMIC_RELAXED), next;
  do {
    next = ((unsigned __int128)((uint64_t)(old >> 64) + 1) << 64) | (uint64_t)((uint64_t)old + 3);
  } while (!__atomic_compare_exchange_n(&wide, &old, next, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED));
}

static void* work(void* arg) {
  const long id = (long)arg;
  for (int i = 0; i < kRounds; i++) {
    atomic_fetch_add_explicit(&added, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&small, 1, memory_order_relaxed);
    long seen = atomic_load(&maximum);
    while (seen < id * i && !atomic_compare_exchange_weak(&maximum, &seen, id * i)) {}
    if (i % 10 == 0) {
      wide_add();
      pthread_mutex_lock(&lock);
      locked++;
      pthread_mutex_unlock(&lock);
    }
    mine += id;
  }
  pthread_mutex_lock(&lock);
  while (turn != id) pthread_cond_wait(&turned, &lock);
  printf("thread %ld: %ld\n", id, mine);
  turn++;
  pthread_cond_broadcast(&turned);
  pthread_mutex_unlock(&lock);
  return (void*)(id * id);
}

int main(void) {
  pthread_t t[kThreads];
  for (long i = 0; i < kThreads; i++)
    if (pthread_create(&t[i], 0, work, (void*)i)) return 1;
  long sum = 0;
  for (int i = 0; i < kThreads; i++) {
    void* r;
    pthread_join(t[i], &r);
    sum += (long)r;
  }
  printf("added %ld small %d maximum %ld locked %ld joined %ld main %ld\n", added, small, maximum, locked, sum, mine);
  printf("wide %llu %llu\n", (unsigned long long)(wide >> 64), (unsigned long long)wide);
  return 0;
}
