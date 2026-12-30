// SPDX-License-Identifier: GPL-3.0-or-later
// Files: create, stat, seek, map, list, rename, remove; and the open flags whose values differ between processors.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define NEED(x) do { if (!(x)) { printf("line %d: %s: %s\n", __LINE__, #x, strerror(errno)); return 1; } } while (0)

int main(void) {
  char dir[] = "/tmp/russet-arm64-XXXXXX";
  NEED(mkdtemp(dir));
  NEED(chdir(dir) == 0);
  int fd = open("a", O_RDWR | O_CREAT | O_EXCL, 0640);
  NEED(fd >= 0);
  NEED(open("a", O_RDWR | O_CREAT | O_EXCL, 0640) == -1 && errno == EEXIST);
  char block[4096];
  for (int i = 0; i < 4096; i++) block[i] = (char)(i * 7);
  for (int i = 0; i < 5; i++) NEED(write(fd, block, sizeof block) == sizeof block);
  struct stat s;
  NEED(fstat(fd, &s) == 0);
  printf("size %lld mode %o links %lu\n", (long long)s.st_size, s.st_mode & 07777, (unsigned long)s.st_nlink);
  NEED(lseek(fd, -10, SEEK_END) == 20470);
  char tail[10];
  NEED(read(fd, tail, 10) == 10 && memcmp(tail, block + 4086, 10) == 0);

  char* map = mmap(0, 20480, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  NEED(map != MAP_FAILED);
  map[5000] = 'Q';
  NEED(msync(map, 20480, MS_SYNC) == 0 || errno == ENOSYS);
  char q;
  NEED(pread(fd, &q, 1, 5000) == 1 && q == 'Q');
  NEED(munmap(map, 20480) == 0);

  NEED(symlink("a", "link") == 0);
  NEED(open("link", O_RDONLY | O_NOFOLLOW) == -1 && errno == ELOOP);
  NEED(open("a", O_RDONLY | O_DIRECTORY) == -1 && errno == ENOTDIR);
  NEED(stat("link", &s) == 0 && S_ISREG(s.st_mode));
  NEED(lstat("link", &s) == 0 && S_ISLNK(s.st_mode));
  int d = open(".", O_RDONLY | O_DIRECTORY);
  NEED(d >= 0 && (fcntl(d, F_GETFL) & O_DIRECTORY));
  NEED(rename("a", "b") == 0);

  int count = 0;
  DIR* list = fdopendir(d);
  for (struct dirent* e; (e = readdir(list));) count++;
  closedir(list);
  printf("entries %d\n", count);
  NEED(unlink("b") == 0 && unlink("link") == 0 && chdir("/") == 0 && rmdir(dir) == 0);
  puts("ok");
  return 0;
}
