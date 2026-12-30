// SPDX-License-Identifier: GPL-3.0-or-later
// Code that writes code, as JavaScriptCore does: the new instructions must run, not their old translation.
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>

int main(void) {
  uint32_t* code = mmap(0, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  long sum = 0;
  for (int i = 0; i < 200; i++) {
    code[0] = 0xd2800000u | (uint32_t)i << 5;  // mov x0, #i
    code[1] = 0xd65f03c0u;                     // ret
    __builtin___clear_cache((char*)code, (char*)(code + 2));
    sum += ((long (*)(void))code)();
  }
  printf("sum %ld\n", sum);
  return sum == 19900 ? 0 : 1;
}
