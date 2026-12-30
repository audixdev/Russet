// SPDX-License-Identifier: GPL-3.0-or-later
// Starts the Russet in an AppImage. The image holds Nix packages, whose programs look for each other in /nix/store; this
// gives this one process, and what it starts, a /nix/store with them in it. The computer's own files are not changed:
// it is a mount in a namespace of the user's, gone with the last process.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

static void die(const char *what) {
  fprintf(stderr, "Russet's AppImage could not start: %s: %s\n", what, strerror(errno));
  if (errno == EPERM || errno == EACCES || errno == ENOSPC)
    fprintf(stderr, "It needs user namespaces, which this Linux may have switched off.\n");
  exit(1);
}

static void put(const char *file, const char *text) {
  int fd = open(file, O_WRONLY | O_CLOEXEC);
  if (fd < 0 || write(fd, text, strlen(text)) < 0) die(file);
  close(fd);
}

// Where the kernel does not lay the image over /nix/store, as in the sandbox NixOS's appimage-run makes, which has mounts
// inside it: a folder with the image's packages bound in and links to the computer's
static void gathered_store(const char *store) {
  char at[] = "/tmp/.russet-store-XXXXXX", from[2 * PATH_MAX], to[PATH_MAX + 64];
  if (!mkdtemp(at)) die("/tmp");
  if (mount("russet", at, "tmpfs", MS_NOSUID | MS_NODEV, "mode=755")) die("a store");
  snprintf(to, sizeof to, "%s/.computer", at);
  if (mkdir(to, 0755) || mount("/nix/store", to, NULL, MS_BIND | MS_REC, NULL)) die(to);
  DIR *d = opendir(store);
  if (!d) die(store);
  for (struct dirent *e; (e = readdir(d));) {
    struct stat s;
    if (e->d_name[0] == '.') continue;
    snprintf(from, sizeof from, "%s/%s", store, e->d_name);
    snprintf(to, sizeof to, "%s/%s", at, e->d_name);
    if (lstat(from, &s)) die(from);
    if (S_ISLNK(s.st_mode)) {
      char target[PATH_MAX];
      ssize_t n = readlink(from, target, sizeof target - 1);
      if (n < 0) die(from);
      target[n] = 0;
      if (symlink(target, to)) die(to);
      continue;
    }
    if (S_ISDIR(s.st_mode)) {
      if (mkdir(to, 0755)) die(to);
    } else {
      int fd = open(to, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
      if (fd < 0) die(to);
      close(fd);
    }
    if (mount(from, to, NULL, MS_BIND | MS_REC, NULL)) die(from);
  }
  closedir(d);
  if (!(d = opendir("/nix/store"))) die("/nix/store");
  for (struct dirent *e; (e = readdir(d));) {
    if (e->d_name[0] == '.') continue;
    snprintf(from, sizeof from, "/nix/store/.computer/%s", e->d_name);
    snprintf(to, sizeof to, "%s/%s", at, e->d_name);
    if (symlink(from, to) && errno != EEXIST) die(to);
  }
  closedir(d);
  if (mount(at, "/nix/store", NULL, MS_BIND | MS_REC, NULL) || umount2(at, MNT_DETACH)) die("/nix/store");
  rmdir(at);
}

// This computer has no /nix: a new root with everything of the old one's, and it
static void new_root(const char *store) {
  char root[] = "/tmp/.russet-root-XXXXXX", at[PATH_MAX + 64], from[PATH_MAX];
  if (!mkdtemp(root)) die("/tmp");
  if (mount("russet", root, "tmpfs", MS_NOSUID | MS_NODEV, "mode=755,size=1m")) die("a new root");
  DIR *d = opendir("/");
  if (!d) die("/");
  for (struct dirent *e; (e = readdir(d));) {
    struct stat s;
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !strcmp(e->d_name, "nix")) continue;
    snprintf(from, sizeof from, "/%s", e->d_name);
    snprintf(at, sizeof at, "%s/%s", root, e->d_name);
    if (lstat(from, &s)) continue;
    if (S_ISLNK(s.st_mode)) {
      char to[PATH_MAX];
      ssize_t n = readlink(from, to, sizeof to - 1);
      if (n < 0) continue;
      to[n] = 0;
      if (symlink(to, at)) die(at);
    } else if (S_ISDIR(s.st_mode)) {
      if (mkdir(at, 0755) || mount(from, at, NULL, MS_BIND | MS_REC, NULL)) die(from);
    }
  }
  closedir(d);
  snprintf(at, sizeof at, "%s/nix", root);
  if (mkdir(at, 0755)) die(at);
  snprintf(at, sizeof at, "%s/nix/store", root);
  if (mkdir(at, 0755) || mount(store, at, NULL, MS_BIND | MS_REC, NULL)) die(at);
  if (chdir(root) || syscall(SYS_pivot_root, ".", ".") || umount2(".", MNT_DETACH) || chdir("/")) die("the new root");
  rmdir(root);  // its place on the old root, seen through the /tmp bound in
}

int main(int argc, char **argv) {
  (void)argc;
  char here[PATH_MAX], store[PATH_MAX + 16], program[PATH_MAX], from[PATH_MAX], back[PATH_MAX], text[64];
  ssize_t n = readlink("/proc/self/exe", here, sizeof here - 1);
  if (n < 0) die("/proc/self/exe");
  here[n] = 0;
  *strrchr(here, '/') = 0;
  snprintf(store, sizeof store, "%s/nix/store", here);
  snprintf(from, sizeof from, "%.4000s/entry", here);
  if ((n = readlink(from, program, sizeof program - 1)) < 0) die(from);
  program[n] = 0;
  if (!getcwd(back, sizeof back)) strcpy(back, "/");

  const unsigned uid = getuid(), gid = getgid();
  if (unshare(CLONE_NEWUSER | CLONE_NEWNS)) die("user namespaces");
  put("/proc/self/setgroups", "deny");
  snprintf(text, sizeof text, "%u %u 1", uid, uid);
  put("/proc/self/uid_map", text);
  snprintf(text, sizeof text, "%u %u 1", gid, gid);
  put("/proc/self/gid_map", text);
  if (mount(NULL, "/", NULL, MS_REC | MS_SLAVE, NULL)) die("/");

  if (access("/nix/store", F_OK) == 0) {
    char layers[2 * PATH_MAX];
    if (strpbrk(store, ":,\\")) {
      fprintf(stderr, "Russet's AppImage is mounted at a path with a comma, colon or backslash: %s\n", here);
      return 1;
    }
    snprintf(layers, sizeof layers, "lowerdir=%s:/nix/store", store);
    if (mount("russet", "/nix/store", "overlay", MS_RDONLY | MS_NOSUID | MS_NODEV, layers)) gathered_store(store);
  } else {
    new_root(store);
  }
  // Graphics drivers: NixOS has its own here; elsewhere the image's, for AMD and Intel
  if (access("/run/opengl-driver", F_OK)) {
    setenv("VK_ADD_DRIVER_FILES", MESA_VULKAN, 0);
    setenv("__EGL_VENDOR_LIBRARY_DIRS", "/usr/share/glvnd/egl_vendor.d:" MESA "/share/glvnd/egl_vendor.d", 0);
    setenv("LIBGL_DRIVERS_PATH", MESA "/lib/dri", 0);
    setenv("GBM_BACKENDS_PATH", MESA "/lib/gbm", 0);
  }
  if (chdir(back)) (void)!chdir("/");
  execv(program, argv);
  die(program);
}
