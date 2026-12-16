#define _GNU_SOURCE
#include "sandbox_core.h"

#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <unistd.h>

static int write_proc_file(const char* path, const char* content) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t len = strlen(content);
    ssize_t n = write(fd, content, len);
    close(fd);
    return (n == (ssize_t)len) ? 0 : -1;
}

int tos_enter_sandbox(const char* sandbox_root, const char* real_home) {
    if (!sandbox_root || !real_home) return -1;

    uid_t uid = getuid();
    gid_t gid = getgid();

    if (unshare(CLONE_NEWUSER | CLONE_NEWNS) != 0) {
        return -1;
    }

    (void)write_proc_file("/proc/self/setgroups", "deny\n");

    char map_buf[64];
    snprintf(map_buf, sizeof(map_buf), "%u %u 1\n", uid, uid);
    if (write_proc_file("/proc/self/uid_map", map_buf) != 0) return -1;

    snprintf(map_buf, sizeof(map_buf), "%u %u 1\n", gid, gid);
    if (write_proc_file("/proc/self/gid_map", map_buf) != 0) return -1;

    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) {
        return -1;
    }

    if (mount(sandbox_root, real_home, NULL, MS_BIND | MS_REC, NULL) != 0) {
        return -1;
    }

    // inside namespace real_home now points at TOS_Space
    setenv("HOME", real_home, 1);

    if (chdir(real_home) != 0) {
        return -1;
    }

    return 0;
}
