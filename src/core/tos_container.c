#define _GNU_SOURCE
#include "tos_container.h"

#include <dirent.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#if defined(__has_include) && __has_include(<linux/landlock.h>)
#include <linux/landlock.h>
#endif
#include "tos_linux_uapi.h"
#define TOS_LANDLOCK_COMPILED 1
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(__x86_64__)
#define TOS_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define TOS_AUDIT_ARCH AUDIT_ARCH_AARCH64
#elif defined(__i386__)
#define TOS_AUDIT_ARCH AUDIT_ARCH_I386
#elif defined(__arm__)
#define TOS_AUDIT_ARCH AUDIT_ARCH_ARM
#else
#define TOS_AUDIT_ARCH 0
#endif

static void set_err(char* buf, size_t cap, const char* fmt, ...) {
    if (!buf || cap == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
}

static int write_text_file(const char* path, const char* data) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t len = strlen(data);
    ssize_t wr = write(fd, data, len);
    int saved = errno;
    close(fd);
    errno = saved;
    return (wr == (ssize_t)len) ? 0 : -1;
}

static int mkdir_p(const char* path, mode_t mode) {
    char tmp[PATH_MAX];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) return -1;
    memcpy(tmp, path, len + 1);
    if (len > 1 && tmp[len - 1] == '/') tmp[len - 1] = '\0';

    for (char* p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1;
    return 0;
}

static int is_elf_file(const char* path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    unsigned char hdr[4] = {0};
    ssize_t n = read(fd, hdr, sizeof(hdr));
    close(fd);
    return (n == 4 && hdr[0] == 0x7f && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F');
}

static int path_exists(const char* path) {
    struct stat st;
    return (path && path[0] != '\0' && lstat(path, &st) == 0);
}

static void join_path(char* out, size_t cap, const char* a, const char* b) {
    size_t la = strlen(a);
    size_t lb = strlen(b);
    if (la + 1 + lb + 1 > cap) {
        if (cap > 0) out[0] = '\0';
        return;
    }
    memcpy(out, a, la);
    out[la] = '/';
    memcpy(out + la + 1, b, lb + 1);
}

static int path_is_dir(const char* path) {
    struct stat st;
    return (path && path[0] != '\0' && stat(path, &st) == 0 && S_ISDIR(st.st_mode));
}

static int read_elf_interp(const char* path, char* out, size_t cap) {
    if (!path || !out || cap == 0) return 0;
    out[0] = '\0';
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;

    Elf64_Ehdr eh;
    if (read(fd, &eh, sizeof(eh)) != (ssize_t)sizeof(eh) ||
        memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0 ||
        eh.e_ident[EI_CLASS] != ELFCLASS64 ||
        eh.e_phnum > 128) {
        close(fd);
        return 0;
    }

    int found = 0;
    for (uint16_t i = 0; i < eh.e_phnum; ++i) {
        Elf64_Phdr ph;
        off_t off = (off_t)(eh.e_phoff + (Elf64_Off)i * eh.e_phentsize);
        if (pread(fd, &ph, sizeof(ph), off) != (ssize_t)sizeof(ph)) break;
        if (ph.p_type == PT_INTERP && ph.p_filesz > 0 && ph.p_filesz < cap) {
            ssize_t n = pread(fd, out, ph.p_filesz, (off_t)ph.p_offset);
            if (n > 0) {
                out[(size_t)n < cap ? (size_t)n : cap - 1] = '\0';
                found = 1;
            }
            break;
        }
    }
    close(fd);
    return found;
}

static void find_host_glibc_loader(char* out, size_t cap, int is_termux) {
    out[0] = '\0';
    if (is_termux) {
        const char* prefix = getenv("PREFIX");
        if (prefix && prefix[0]) {
            char cand[PATH_MAX];
            snprintf(cand, sizeof(cand), "%s/glibc/lib/ld-linux-aarch64.so.1", prefix);
            if (access(cand, X_OK) == 0) {
                snprintf(out, cap, "%s", cand);
                return;
            }
        }
    }

    static const char* kLoaders[] = {
#if defined(__x86_64__)
        "/lib64/ld-linux-x86-64.so.2",
        "/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2",
        "/usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2",
        "/usr/lib64/ld-linux-x86-64.so.2",
#elif defined(__aarch64__)
        "/lib/ld-linux-aarch64.so.1",
        "/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1",
        "/usr/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1",
        "/usr/lib/ld-linux-aarch64.so.1",
#endif
        NULL
    };
    for (int i = 0; kLoaders[i]; ++i) {
        if (access(kLoaders[i], X_OK) == 0) {
            snprintf(out, cap, "%s", kLoaders[i]);
            return;
        }
    }
}

static void tos_probe_host_ex(TosHostInfo* out, int check_userns) {
    if (!out) return;
    memset(out, 0, sizeof(*out));

    struct utsname u;
    if (uname(&u) == 0) {
        snprintf(out->arch, sizeof(out->arch), "%s", u.machine);
    } else {
        snprintf(out->arch, sizeof(out->arch), "unknown");
    }

    out->is_termux = (getenv("TERMUX_VERSION") != NULL) ? 1 : 0;
    out->is_bionic = (access("/system/bin/linker64", X_OK) == 0) ? 1 : 0;
    find_host_glibc_loader(out->glibc_loader, sizeof(out->glibc_loader), out->is_termux);

    const char* prefix = getenv("PREFIX");
    if (prefix && prefix[0]) {
        char proot_bin[PATH_MAX];
        snprintf(proot_bin, sizeof(proot_bin), "%s/bin/proot", prefix);
        if (access(proot_bin, X_OK) == 0) out->has_proot = 1;

        static const char* kDistros[] = { "debian", "ubuntu", "archlinux", NULL };
        for (int i = 0; kDistros[i]; ++i) {
            char rfs[PATH_MAX];
            snprintf(rfs, sizeof(rfs), "%s/var/lib/proot-distro/installed-rootfs/%s", prefix, kDistros[i]);
            if (path_is_dir(rfs)) {
                snprintf(out->proot_rootfs, sizeof(out->proot_rootfs), "%s", rfs);
                break;
            }
        }
    } else if (access("/usr/bin/proot", X_OK) == 0) {
        out->has_proot = 1;
    }

    out->landlock_abi = tos_container_landlock_abi();

    if (out->is_termux || out->is_bionic) {
        out->userns_supported = 0;
        out->sandbox_tier = 3;
    } else if (check_userns) {
        out->userns_supported = tos_container_userns_supported();
        out->sandbox_tier = out->userns_supported ? 1 : 2;
    } else {
        out->userns_supported = 0;
        out->sandbox_tier = 2;
    }
}

void tos_probe_host(TosHostInfo* out) {
    tos_probe_host_ex(out, 1);
}

static unsigned long statvfs_to_mount_flags(unsigned long f) {
    unsigned long m = 0;
    if (f & ST_RDONLY)     m |= MS_RDONLY;
    if (f & ST_NOSUID)     m |= MS_NOSUID;
    if (f & ST_NODEV)      m |= MS_NODEV;
    if (f & ST_NOEXEC)     m |= MS_NOEXEC;
    if (f & ST_SYNCHRONOUS) m |= MS_SYNCHRONOUS;
    if (f & ST_NOATIME)    m |= MS_NOATIME;
    if (f & ST_NODIRATIME) m |= MS_NODIRATIME;
    if (f & ST_RELATIME)   m |= MS_RELATIME;
    return m;
}

static int bind_mount_dir(const char* src, const char* dst, int readonly) {
    if (!path_is_dir(src)) return 0; 
    if (mkdir_p(dst, 0755) != 0) return -1;
    if (mount(src, dst, NULL, MS_BIND | MS_REC, NULL) != 0) return -1;

    if (readonly) {
        struct statvfs sv;
        unsigned long flags = MS_BIND | MS_REMOUNT | MS_RDONLY;
        if (statvfs(dst, &sv) == 0) {
            flags |= statvfs_to_mount_flags(sv.f_flag);
        }
        
        (void)mount(NULL, dst, NULL, flags, NULL);
    }
    return 0;
}

static int overlay_mount_ro(const char* app_sub, const char* host_dir, const char* dst) {
    if (!path_is_dir(app_sub) || !path_is_dir(host_dir)) return -1;
    if (mkdir_p(dst, 0755) != 0) return -1;
    char opts[PATH_MAX * 2 + 32];
    int n = snprintf(opts, sizeof(opts), "lowerdir=%s:%s", app_sub, host_dir);
    if (n <= 0 || (size_t)n >= sizeof(opts)) return -1;
    return mount("overlay", dst, "overlay", MS_RDONLY | MS_NODEV, opts);
}

static int bind_mount_file(const char* src, const char* dst, int readonly) {
    struct stat st;
    if (!src || stat(src, &st) != 0 || !S_ISREG(st.st_mode)) return -1;

    char parent[PATH_MAX];
    snprintf(parent, sizeof(parent), "%s", dst);
    char* slash = strrchr(parent, '/');
    if (slash && slash != parent) {
        *slash = '\0';
        mkdir_p(parent, 0755);
    }

    int fd = open(dst, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
    if (fd >= 0) close(fd);

    if (mount(src, dst, NULL, MS_BIND, NULL) != 0) return -1;
    if (readonly) {
        struct statvfs sv;
        unsigned long flags = MS_BIND | MS_REMOUNT | MS_RDONLY;
        if (statvfs(dst, &sv) == 0) flags |= statvfs_to_mount_flags(sv.f_flag);
        (void)mount(NULL, dst, NULL, flags, NULL);
    }
    return 0;
}

static void mirror_symlink_or_bind_ro(const char* host_path, const char* newroot, const char* rel) {
    struct stat st;
    if (lstat(host_path, &st) != 0) return;

    char dst[PATH_MAX];
    snprintf(dst, sizeof(dst), "%s/%s", newroot, rel);

    if (S_ISLNK(st.st_mode)) {
        char target[PATH_MAX];
        ssize_t n = readlink(host_path, target, sizeof(target) - 1);
        if (n > 0) {
            target[n] = '\0';
            (void)symlink(target, dst);
        }
    } else if (S_ISDIR(st.st_mode)) {
        (void)bind_mount_dir(host_path, dst, 1);
    }
}

static void prepend_env_path(const char* name, const char* prefix) {
    if (!name || !prefix || !prefix[0]) return;
    const char* cur = getenv(name);
    size_t plen = strlen(prefix);
    size_t clen = (cur && cur[0] != '\0') ? strlen(cur) : 0;
    size_t total = plen + (clen ? clen + 2 : 1);
    char* buf = (char*)malloc(total);
    if (!buf) return;
    if (clen > 0) snprintf(buf, total, "%s:%s", prefix, cur);
    else memcpy(buf, prefix, plen + 1);
    setenv(name, buf, 1);
    free(buf);
}

static void append_dir_if_exists(char* out, size_t cap, const char* dir) {
    if (!dir || !dir[0] || !path_is_dir(dir)) return;
    size_t cur_len = strlen(out);
    size_t add_len = strlen(dir);
    if (cur_len + add_len + 2 >= cap) return;
    if (cur_len > 0) {
        out[cur_len++] = ':';
        out[cur_len] = '\0';
    }
    memcpy(out + cur_len, dir, add_len + 1);
}

static void build_app_lib_path(const TosContainerConfig* cfg, const char* app_root, int is_termux, char* out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';

    static const char* kLibSubs[] = {
        "shared/lib",
        "usr/lib",
        "usr/lib/aarch64-linux-gnu",
        "usr/lib/x86_64-linux-gnu",
        "lib",
        "lib/aarch64-linux-gnu",
        "lib/x86_64-linux-gnu",
        NULL
    };

    char cand[PATH_MAX];
    for (int i = 0; kLibSubs[i]; ++i) {
        join_path(cand, sizeof(cand), app_root, kLibSubs[i]);
        append_dir_if_exists(out, cap, cand);
    }

    
    if (is_termux) {
        const char* prefix = getenv("PREFIX");
        if (prefix && prefix[0]) {
            join_path(cand, sizeof(cand), prefix, "glibc/lib");
            append_dir_if_exists(out, cap, cand);
        }
    }

    if (cfg && cfg->tos_space_dir && cfg->tos_space_dir[0]) {
        char linux_apps_dir[PATH_MAX];
        join_path(linux_apps_dir, sizeof(linux_apps_dir), cfg->tos_space_dir, "Apps/linux");
        DIR* d = opendir(linux_apps_dir);
        if (d) {
            struct dirent* ent;
            while ((ent = readdir(d)) != NULL) {
                if (ent->d_name[0] == '.') continue;
                char pkg_dir[PATH_MAX];
                join_path(pkg_dir, sizeof(pkg_dir), linux_apps_dir, ent->d_name);
                for (int r = 0; r < 2; ++r) {
                    char root_cand[PATH_MAX];
                    join_path(root_cand, sizeof(root_cand), pkg_dir, r == 0 ? "squashfs-root" : "rootfs");
                    if (!path_is_dir(root_cand) || strcmp(root_cand, app_root) == 0) continue;
                    for (int i = 0; kLibSubs[i]; ++i) {
                        join_path(cand, sizeof(cand), root_cand, kLibSubs[i]);
                        if (!path_is_dir(cand)) continue;
                        /* Never let another app's bundled libc.so.6 shadow the host glibc */
                        char foreign_libc[PATH_MAX];
                        join_path(foreign_libc, sizeof(foreign_libc), cand, "libc.so.6");
                        if (path_exists(foreign_libc)) continue;
                        append_dir_if_exists(out, cap, cand);
                    }
                }
            }
            closedir(d);
        }
    }
}

static int path_basename_is(const char* path, const char* name) {
    if (!path || !name) return 0;
    const char* slash = strrchr(path, '/');
    const char* base = slash ? (slash + 1) : path;
    return (strcmp(base, name) == 0);
}

static int is_same_file_stat(const char* p1, const char* p2) {
    struct stat s1, s2;
    if (!p1 || !p2 || stat(p1, &s1) != 0 || stat(p2, &s2) != 0) return 0;
    return (s1.st_dev == s2.st_dev && s1.st_ino == s2.st_ino);
}

static int str_icontains(const char* haystack, const char* needle) {
    if (!haystack || !needle || !needle[0]) return 0;
    size_t nlen = strlen(needle);
    for (const char* p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0') {
            char a = p[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a + ('a' - 'A'));
            if (b >= 'A' && b <= 'Z') b = (char)(b + ('a' - 'A'));
            if (a != b) break;
            ++i;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

static int is_helper_bin_name(const char* name) {
    static const char* kHelpers[] = {
        "-driver", "-helper", "-server", "-daemon", "-worker", "-cli",
        "-audio", "-gpu", "-sandbox", "-crash", "-renderer", "-network",
        "WebContent", "RequestServer", "ImageDecoder", "SQLServer", "WebDriver",
        NULL
    };
    for (int i = 0; kHelpers[i]; ++i) {
        if (str_icontains(name, kHelpers[i])) return 1;
    }
    return 0;
}

static void resolve_anylinux_real_exec(const char* app_root, const char* app_id, char* exec_full, size_t cap) {
    if (!app_root || !exec_full || cap == 0) return;

    char sharun_path[PATH_MAX];
    join_path(sharun_path, sizeof(sharun_path), app_root, "sharun");

    char resolved_exec[PATH_MAX];
    const char* check_path = exec_full;
    if (realpath(exec_full, resolved_exec) != NULL) {
        check_path = resolved_exec;
    }

    const char* check_base = strrchr(check_path, '/');
    check_base = check_base ? (check_base + 1) : check_path;

    /* If AppRun is a direct symlink to the real ELF binary (e.g. AppRun -> usr/bin/ladybird), use it */
    if (!path_basename_is(check_path, "AppRun") &&
        !path_basename_is(check_path, "sharun") &&
        !is_same_file_stat(check_path, sharun_path) &&
        !is_helper_bin_name(check_base) &&
        is_elf_file(check_path)) {
        if (check_path != exec_full) {
            snprintf(exec_full, cap, "%s", check_path);
        }
        return;
    }

    const char* exec_base = strrchr(exec_full, '/');
    exec_base = exec_base ? (exec_base + 1) : exec_full;

    int is_wrapper_stub = path_basename_is(exec_full, "AppRun") ||
                          path_basename_is(exec_full, "sharun") ||
                          path_basename_is(check_path, "AppRun") ||
                          path_basename_is(check_path, "sharun") ||
                          is_same_file_stat(check_path, sharun_path) ||
                          is_helper_bin_name(exec_base);
    if (!is_wrapper_stub) return;

    static const char* kBinSubs[] = {
        "shared/bin",
        "usr/bin",
        "bin",
        "usr/local/bin",
        "usr/games",
        NULL
    };

    char best_bin[PATH_MAX];
    best_bin[0] = '\0';
    int best_score = -1;

    for (int i = 0; kBinSubs[i]; ++i) {
        char dir_path[PATH_MAX];
        join_path(dir_path, sizeof(dir_path), app_root, kBinSubs[i]);
        DIR* d = opendir(dir_path);
        if (!d) continue;

        struct dirent* ent;
        while ((ent = readdir(d)) != NULL) {
            if (ent->d_name[0] == '.') continue;
            if (strcmp(ent->d_name, "sharun") == 0 || strcmp(ent->d_name, "AppRun") == 0) continue;

            char cand[PATH_MAX];
            join_path(cand, sizeof(cand), dir_path, ent->d_name);

            char real_cand[PATH_MAX];
            const char* target = cand;
            if (realpath(cand, real_cand) != NULL) {
                target = real_cand;
            }
            if (path_basename_is(target, "sharun") || path_basename_is(target, "AppRun")) continue;
            if (is_same_file_stat(target, sharun_path)) continue;
            if (!is_elf_file(target)) continue;

            int score = is_helper_bin_name(ent->d_name) ? 0 : 1;
            if (app_id && app_id[0]) {
                if (strcasecmp(ent->d_name, app_id) == 0) {
                    score = 4;
                } else if (str_icontains(ent->d_name, app_id)) {
                    score = is_helper_bin_name(ent->d_name) ? 2 : 3;
                }
            }
            if (score > best_score) {
                best_score = score;
                snprintf(best_bin, sizeof(best_bin), "%s", target);
                if (best_score == 4) {
                    closedir(d);
                    snprintf(exec_full, cap, "%s", best_bin);
                    return;
                }
            }
        }
        closedir(d);
    }

    if (best_bin[0] != '\0') {
        snprintf(exec_full, cap, "%s", best_bin);
    }
}

static int write_termux_fonts_conf(const char* out_path, const char* app_root, const char* cache_dir, const char* prefix) {
    FILE* f = fopen(out_path, "w");
    if (!f) return -1;
    fprintf(f,
            "<?xml version=\"1.0\"?>\n"
            "<!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\">\n"
            "<fontconfig>\n"
            "  <dir>/system/fonts</dir>\n"
            "  <dir>/usr/share/fonts</dir>\n");
    if (prefix && prefix[0]) {
        fprintf(f, "  <dir>%s/share/fonts</dir>\n", prefix);
    }
    if (app_root && app_root[0]) {
        fprintf(f, "  <dir>%s/usr/share/fonts</dir>\n", app_root);
        fprintf(f, "  <dir>%s/shared/share/fonts</dir>\n", app_root);
    }
    if (cache_dir && cache_dir[0]) {
        fprintf(f, "  <cachedir>%s</cachedir>\n", cache_dir);
    }
    fprintf(f,
            "  <alias><family>sans-serif</family><prefer><family>Roboto</family><family>Noto Sans</family><family>DejaVu Sans</family></prefer></alias>\n"
            "  <alias><family>serif</family><prefer><family>Noto Serif</family><family>DejaVu Serif</family></prefer></alias>\n"
            "  <alias><family>monospace</family><prefer><family>Droid Sans Mono</family><family>DejaVu Sans Mono</family></prefer></alias>\n"
            "</fontconfig>\n");
    fclose(f);
    return 0;
}

static void configure_bundled_gui_env(const char* app_root, const char* appdata_dir, int is_termux) {
    if (!app_root || !app_root[0]) return;
    char cand[PATH_MAX];

    
    char qt_plugins[8192];
    qt_plugins[0] = '\0';
    static const char* kQtPluginSubs[] = {
        "shared/lib/qt6/plugins",
        "shared/lib/qt5/plugins",
        "usr/lib/qt6/plugins",
        "usr/lib/qt5/plugins",
        "usr/lib/aarch64-linux-gnu/qt6/plugins",
        "usr/lib/aarch64-linux-gnu/qt5/plugins",
        "usr/lib/x86_64-linux-gnu/qt6/plugins",
        "usr/lib/x86_64-linux-gnu/qt5/plugins",
        "usr/plugins",
        "plugins",
        NULL
    };
    for (int i = 0; kQtPluginSubs[i]; ++i) {
        join_path(cand, sizeof(cand), app_root, kQtPluginSubs[i]);
        append_dir_if_exists(qt_plugins, sizeof(qt_plugins), cand);
    }
    if (qt_plugins[0] != '\0') {
        prepend_env_path("QT_PLUGIN_PATH", qt_plugins);
    }

    
    char qml_paths[4096];
    qml_paths[0] = '\0';
    static const char* kQmlSubs[] = {
        "shared/lib/qt6/qml",
        "shared/lib/qt5/qml",
        "usr/lib/qt6/qml",
        "usr/lib/qt5/qml",
        NULL
    };
    for (int i = 0; kQmlSubs[i]; ++i) {
        join_path(cand, sizeof(cand), app_root, kQmlSubs[i]);
        append_dir_if_exists(qml_paths, sizeof(qml_paths), cand);
    }
    if (qml_paths[0] != '\0') {
        prepend_env_path("QML2_IMPORT_PATH", qml_paths);
    }

    
    {
        const char* prefix = is_termux ? getenv("PREFIX") : NULL;
        int set_fc = 0;
        if (is_termux && appdata_dir && appdata_dir[0]) {
            char fc_dir[PATH_MAX];
            char fc_file[PATH_MAX];
            char fc_cache[PATH_MAX];
            join_path(fc_dir, sizeof(fc_dir), appdata_dir, ".tmp/fontconfig");
            join_path(fc_cache, sizeof(fc_cache), appdata_dir, ".cache/fontconfig");
            mkdir_p(fc_dir, 0755);
            mkdir_p(fc_cache, 0755);
            join_path(fc_file, sizeof(fc_file), fc_dir, "fonts.conf");
            if (write_termux_fonts_conf(fc_file, app_root, fc_cache, prefix) == 0) {
                setenv("FONTCONFIG_FILE", fc_file, 1);
                setenv("FONTCONFIG_PATH", fc_dir, 1);
                set_fc = 1;
            }
        }
        if (!set_fc && getenv("FONTCONFIG_FILE") == NULL) {
            static const char* kFontConfs[] = {
                "etc/fonts/fonts.conf",
                "shared/etc/fonts/fonts.conf",
                NULL
            };
            for (int i = 0; kFontConfs[i]; ++i) {
                join_path(cand, sizeof(cand), app_root, kFontConfs[i]);
                if (access(cand, R_OK) == 0) {
                    setenv("FONTCONFIG_FILE", cand, 1);
                    break;
                }
            }
        }
    }

    
    if (getenv("XKB_CONFIG_ROOT") == NULL) {
        static const char* kXkbSubs[] = {
            "usr/share/X11/xkb",
            "shared/share/X11/xkb",
            NULL
        };
        int found_xkb = 0;
        for (int i = 0; kXkbSubs[i]; ++i) {
            join_path(cand, sizeof(cand), app_root, kXkbSubs[i]);
            if (path_is_dir(cand)) {
                setenv("XKB_CONFIG_ROOT", cand, 1);
                found_xkb = 1;
                break;
            }
        }
        if (!found_xkb && is_termux) {
            const char* prefix = getenv("PREFIX");
            if (prefix && prefix[0]) {
                static const char* kTermuxXkb[] = { "share/X11/xkb", "glibc/share/X11/xkb", NULL };
                for (int i = 0; kTermuxXkb[i]; ++i) {
                    snprintf(cand, sizeof(cand), "%s/%s", prefix, kTermuxXkb[i]);
                    if (path_is_dir(cand)) {
                        setenv("XKB_CONFIG_ROOT", cand, 1);
                        break;
                    }
                }
            }
        }
    }

    
    static const char* kSchemaSubs[] = {
        "usr/share/glib-2.0/schemas",
        "shared/share/glib-2.0/schemas",
        NULL
    };
    for (int i = 0; kSchemaSubs[i]; ++i) {
        join_path(cand, sizeof(cand), app_root, kSchemaSubs[i]);
        if (path_is_dir(cand)) {
            setenv("GSETTINGS_SCHEMA_DIR", cand, 1);
            break;
        }
    }

    
    if (getenv("SSL_CERT_FILE") == NULL) {
        static const char* kCaSubs[] = {
            "etc/ssl/certs/ca-certificates.crt",
            "shared/etc/ssl/certs/ca-certificates.crt",
            NULL
        };
        int found_ca = 0;
        for (int i = 0; kCaSubs[i]; ++i) {
            join_path(cand, sizeof(cand), app_root, kCaSubs[i]);
            if (access(cand, R_OK) == 0) {
                setenv("SSL_CERT_FILE", cand, 1);
                found_ca = 1;
                break;
            }
        }
        if (!found_ca && is_termux) {
            const char* prefix = getenv("PREFIX");
            if (prefix && prefix[0]) {
                snprintf(cand, sizeof(cand), "%s/etc/tls/cert.pem", prefix);
                if (access(cand, R_OK) == 0) {
                    setenv("SSL_CERT_FILE", cand, 1);
                }
            }
        }
    }
}

void tos_ensure_virtual_os_files(const char* tos_space_dir) {
    if (!tos_space_dir || !tos_space_dir[0]) return;

    char etc_dir[PATH_MAX];
    char tmp_dir[PATH_MAX];
    char os_rel[PATH_MAX];
    char host_f[PATH_MAX];

    join_path(etc_dir, sizeof(etc_dir), tos_space_dir, ".os_etc");
    join_path(tmp_dir, sizeof(tmp_dir), tos_space_dir, "tmp");
    mkdir_p(etc_dir, 0755);
    mkdir_p(tmp_dir, 0777);

    join_path(os_rel, sizeof(os_rel), etc_dir, "os-release");
    if (!path_exists(os_rel)) {
        FILE* f = fopen(os_rel, "w");
        if (f) {
            fprintf(f,
                    "NAME=\"T OS\"\n"
                    "PRETTY_NAME=\"T OS Desktop\"\n"
                    "ID=tos\n"
                    "VERSION_ID=\"1.0\"\n"
                    "VERSION=\"1.0 (Sandboxed)\"\n"
                    "HOME_URL=\"https://tos.local\"\n");
            fclose(f);
        }
    }

    join_path(host_f, sizeof(host_f), etc_dir, "hostname");
    if (!path_exists(host_f)) {
        FILE* f = fopen(host_f, "w");
        if (f) {
            fprintf(f, "tos\n");
            fclose(f);
        }
    }
}

int tos_container_landlock_abi(void) {
#if TOS_LANDLOCK_COMPILED && defined(__NR_landlock_create_ruleset)
    long abi = syscall(__NR_landlock_create_ruleset, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    return (abi > 0) ? (int)abi : 0;
#else
    return 0;
#endif
}

#if TOS_LANDLOCK_COMPILED && defined(__NR_landlock_create_ruleset) && defined(__NR_landlock_add_rule) && defined(__NR_landlock_restrict_self)
static void landlock_allow_path(int ruleset_fd, const char* path, uint64_t allowed_access) {
    if (!path || !path[0] || !path_exists(path)) return;
    int fd = open(path, O_PATH | O_CLOEXEC);
    if (fd < 0) return;

    struct tos_landlock_path_beneath_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.allowed_access = allowed_access;
    attr.parent_fd = fd;
    (void)syscall(__NR_landlock_add_rule, ruleset_fd, LANDLOCK_RULE_PATH_BENEATH, &attr, 0);
    close(fd);
}
#endif

static int apply_landlock_sandbox(const TosContainerConfig* cfg, const char* app_root, int containerized) {
#if TOS_LANDLOCK_COMPILED && defined(__NR_landlock_create_ruleset) && defined(__NR_landlock_add_rule) && defined(__NR_landlock_restrict_self)
    int abi = tos_container_landlock_abi();
    if (abi <= 0) return 0; 

    uint64_t fs_ro =
        LANDLOCK_ACCESS_FS_EXECUTE |
        LANDLOCK_ACCESS_FS_READ_FILE |
        LANDLOCK_ACCESS_FS_READ_DIR;

    uint64_t fs_rw = fs_ro |
        LANDLOCK_ACCESS_FS_WRITE_FILE |
        LANDLOCK_ACCESS_FS_REMOVE_DIR |
        LANDLOCK_ACCESS_FS_REMOVE_FILE |
        LANDLOCK_ACCESS_FS_MAKE_CHAR |
        LANDLOCK_ACCESS_FS_MAKE_DIR |
        LANDLOCK_ACCESS_FS_MAKE_REG |
        LANDLOCK_ACCESS_FS_MAKE_SOCK |
        LANDLOCK_ACCESS_FS_MAKE_FIFO |
        LANDLOCK_ACCESS_FS_MAKE_BLOCK |
        LANDLOCK_ACCESS_FS_MAKE_SYM;

    uint64_t handled = fs_rw;
    if (abi >= 2) {
        handled |= LANDLOCK_ACCESS_FS_REFER;
        fs_rw   |= LANDLOCK_ACCESS_FS_REFER;
    }
    if (abi >= 3) {
        handled |= LANDLOCK_ACCESS_FS_TRUNCATE;
        fs_rw   |= LANDLOCK_ACCESS_FS_TRUNCATE;
    }
    if (abi >= 5) {
        handled |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
        fs_rw   |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
    }

    struct tos_landlock_ruleset_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.handled_access_fs = handled;
    size_t attr_sz = offsetof(struct tos_landlock_ruleset_attr, handled_access_net);
    if (abi >= 4) {
        attr_sz = sizeof(attr);
        if (cfg && !cfg->enable_network) {
            attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
        }
    }

    int ruleset_fd = (int)syscall(__NR_landlock_create_ruleset, &attr, attr_sz, 0);
    if (ruleset_fd < 0) return -1;

    
    static const char* kRoPaths[] = {
        "/usr", "/bin", "/sbin", "/lib", "/lib64", "/lib32", "/etc", "/sys", "/proc", NULL
    };
    for (int i = 0; kRoPaths[i]; ++i) {
        landlock_allow_path(ruleset_fd, kRoPaths[i], fs_ro);
    }

    
    static const char* kRwPaths[] = {
        "/tmp", "/dev", "/run", "/var/tmp", NULL
    };
    for (int i = 0; kRwPaths[i]; ++i) {
        landlock_allow_path(ruleset_fd, kRwPaths[i], fs_rw);
    }

    if (containerized) {
        landlock_allow_path(ruleset_fd, "/opt/tos_app", fs_ro);
        landlock_allow_path(ruleset_fd, "/home/tos", fs_rw);
    } else {
        
        landlock_allow_path(ruleset_fd, app_root, fs_ro);
        if (cfg && cfg->appdata_dir) {
            landlock_allow_path(ruleset_fd, cfg->appdata_dir, fs_rw);
        }
        if (cfg && cfg->tos_space_dir) {
            landlock_allow_path(ruleset_fd, cfg->tos_space_dir, fs_rw);
        }
    }

    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        close(ruleset_fd);
        return -1;
    }

    int rc = (int)syscall(__NR_landlock_restrict_self, ruleset_fd, 0);
    close(ruleset_fd);
    return (rc == 0) ? 0 : -1;
#else
    (void)cfg; (void)app_root; (void)containerized;
    return 0;
#endif
}

static int apply_seccomp_filter(void) {
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        return -1;
    }

#if TOS_AUDIT_ARCH != 0
#define DENY_SYSCALL(nr) \
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (nr), 0, 1), \
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA))

    struct sock_filter filter[] = {
        
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, (offsetof(struct seccomp_data, arch))),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, TOS_AUDIT_ARCH, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),

        
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, (offsetof(struct seccomp_data, nr))),

        
#ifdef SYS_ptrace
        DENY_SYSCALL(SYS_ptrace),
#endif
#ifdef SYS_mount
        DENY_SYSCALL(SYS_mount),
#endif
#ifdef SYS_umount2
        DENY_SYSCALL(SYS_umount2),
#endif
#ifdef SYS_pivot_root
        DENY_SYSCALL(SYS_pivot_root),
#endif
#ifdef SYS_kexec_load
        DENY_SYSCALL(SYS_kexec_load),
#endif
#ifdef SYS_init_module
        DENY_SYSCALL(SYS_init_module),
#endif
#ifdef SYS_finit_module
        DENY_SYSCALL(SYS_finit_module),
#endif
#ifdef SYS_delete_module
        DENY_SYSCALL(SYS_delete_module),
#endif
#ifdef SYS_bpf
        DENY_SYSCALL(SYS_bpf),
#endif
#ifdef SYS_unshare
        DENY_SYSCALL(SYS_unshare),
#endif
#ifdef SYS_setns
        DENY_SYSCALL(SYS_setns),
#endif
#ifdef SYS_chroot
        DENY_SYSCALL(SYS_chroot),
#endif
#ifdef SYS_reboot
        DENY_SYSCALL(SYS_reboot),
#endif
#ifdef SYS_swapon
        DENY_SYSCALL(SYS_swapon),
#endif
#ifdef SYS_swapoff
        DENY_SYSCALL(SYS_swapoff),
#endif
#ifdef SYS_keyctl
        DENY_SYSCALL(SYS_keyctl),
#endif
#ifdef SYS_perf_event_open
        DENY_SYSCALL(SYS_perf_event_open),
#endif
        
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
#undef DENY_SYSCALL

    struct sock_fprog prog = {
        .len = (unsigned short)(sizeof(filter) / sizeof(filter[0])),
        .filter = filter,
    };

    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) != 0) {
        
        if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) != 0) {
            return -1;
        }
    }
#endif
    return 0;
}

static int setup_user_namespace(uid_t host_uid, gid_t host_gid, int enable_network) {
    int flags = CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWIPC | CLONE_NEWUTS;
    if (!enable_network) flags |= CLONE_NEWNET;

    if (unshare(flags) != 0) return -1;

    
    (void)write_text_file("/proc/self/setgroups", "deny\n");

    char map[128];
    
    snprintf(map, sizeof(map), "%u %u 1\n", (unsigned)host_uid, (unsigned)host_uid);
    if (write_text_file("/proc/self/uid_map", map) != 0) return -1;

    snprintf(map, sizeof(map), "%u %u 1\n", (unsigned)host_gid, (unsigned)host_gid);
    if (write_text_file("/proc/self/gid_map", map) != 0) return -1;

    (void)sethostname("tos", 3);
    return 0;
}

static int setup_pivot_rootfs(const TosContainerConfig* cfg, uid_t host_uid, int* has_xauth_out) {
    *has_xauth_out = 0;

    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) {
        return -1;
    }

    char runtime_dir[PATH_MAX];
    snprintf(runtime_dir, sizeof(runtime_dir), "%s/.runtime", cfg->tos_space_dir);
    if (mkdir_p(runtime_dir, 0700) != 0) return -1;

    char newroot[PATH_MAX];
    char rname[64]; snprintf(rname, sizeof(rname), "root_%ld", (long)getpid()); join_path(newroot, sizeof(newroot), runtime_dir, rname);
    if (mkdir_p(newroot, 0755) != 0) return -1;

    
    if (mount("tmpfs", newroot, "tmpfs", MS_NOSUID | MS_NODEV, "size=64m") != 0) {
        rmdir(newroot);
        return -1;
    }

    
    int usr_overlaid = 0;
    if (cfg->is_deb_overlay) {
        char app_usr[PATH_MAX], dst_usr[PATH_MAX];
        join_path(app_usr, sizeof(app_usr), cfg->app_dir, "usr");
        join_path(dst_usr, sizeof(dst_usr), newroot, "usr");
        if (overlay_mount_ro(app_usr, "/usr", dst_usr) == 0) {
            usr_overlaid = 1;
        }
    }
    if (!usr_overlaid) {
        mirror_symlink_or_bind_ro("/usr", newroot, "usr");
    }
    mirror_symlink_or_bind_ro("/bin",   newroot, "bin");
    mirror_symlink_or_bind_ro("/sbin",  newroot, "sbin");
    mirror_symlink_or_bind_ro("/lib",   newroot, "lib");
    mirror_symlink_or_bind_ro("/lib64", newroot, "lib64");
    mirror_symlink_or_bind_ro("/lib32", newroot, "lib32");

    int etc_overlaid = 0;
    if (cfg->is_deb_overlay) {
        char app_etc[PATH_MAX], dst_etc[PATH_MAX];
        join_path(app_etc, sizeof(app_etc), cfg->app_dir, "etc");
        join_path(dst_etc, sizeof(dst_etc), newroot, "etc");
        if (overlay_mount_ro(app_etc, "/etc", dst_etc) == 0) {
            etc_overlaid = 1;
        }
    }
    if (!etc_overlaid) {
        mirror_symlink_or_bind_ro("/etc", newroot, "etc");
    }

    
    {
        char os_src[PATH_MAX], os_dst[PATH_MAX];
        join_path(os_src, sizeof(os_src), cfg->tos_space_dir, ".os_etc/os-release");
        join_path(os_dst, sizeof(os_dst), newroot, "etc/os-release");
        if (path_exists(os_src) && path_exists(os_dst)) {
            (void)bind_mount_file(os_src, os_dst, 1);
        }
        join_path(os_src, sizeof(os_src), cfg->tos_space_dir, ".os_etc/hostname");
        join_path(os_dst, sizeof(os_dst), newroot, "etc/hostname");
        if (path_exists(os_src) && path_exists(os_dst)) {
            (void)bind_mount_file(os_src, os_dst, 1);
        }
    }

    
    char dst[PATH_MAX];
    join_path(dst, sizeof(dst), newroot, "dev");
    (void)bind_mount_dir("/dev", dst, 0);

    join_path(dst, sizeof(dst), newroot, "proc");
    (void)bind_mount_dir("/proc", dst, 0);

    join_path(dst, sizeof(dst), newroot, "sys");
    (void)bind_mount_dir("/sys", dst, 1);

    
    join_path(dst, sizeof(dst), newroot, "tmp");
    mkdir_p(dst, 01777);
    (void)mount("tmpfs", dst, "tmpfs", MS_NOSUID | MS_NODEV, "size=256m,mode=1777");
    chmod(dst, 01777);

    join_path(dst, sizeof(dst), newroot, "tmp/.X11-unix");
    (void)bind_mount_dir("/tmp/.X11-unix", dst, 0);

    char run_user_src[128];
    snprintf(run_user_src, sizeof(run_user_src), "/run/user/%u", (unsigned)host_uid);
    if (path_is_dir(run_user_src)) {
        char ru_rel[64]; snprintf(ru_rel, sizeof(ru_rel), "run/user/%u", (unsigned)host_uid); join_path(dst, sizeof(dst), newroot, ru_rel);
        (void)bind_mount_dir(run_user_src, dst, 0);
    }
    if (path_is_dir("/run/dbus")) {
        join_path(dst, sizeof(dst), newroot, "run/dbus");
        (void)bind_mount_dir("/run/dbus", dst, 0);
    }

    
    const char* xauth = getenv("XAUTHORITY");
    char xauth_fallback[PATH_MAX];
    if (!xauth || xauth[0] == '\0') {
        const char* host_home = getenv("HOME");
        if (host_home && host_home[0] != '\0') {
            snprintf(xauth_fallback, sizeof(xauth_fallback), "%s/.Xauthority", host_home);
            if (path_exists(xauth_fallback)) xauth = xauth_fallback;
        }
    }
    if (xauth && path_exists(xauth)) {
        join_path(dst, sizeof(dst), newroot, "tmp/.tos_xauth");
        if (bind_mount_file(xauth, dst, 1) == 0) {
            *has_xauth_out = 1;
        }
    }

    
    join_path(dst, sizeof(dst), newroot, "home/tos");
    if (bind_mount_dir(cfg->appdata_dir, dst, 0) != 0) return -1;

    
    static const char* kSharedDirs[] = { "Desktop", "Documents", "Downloads" };
    for (size_t i = 0; i < sizeof(kSharedDirs) / sizeof(kSharedDirs[0]); ++i) {
        char src_u[PATH_MAX], dst_u[PATH_MAX];
        snprintf(src_u, sizeof(src_u), "%s/%s", cfg->tos_space_dir, kSharedDirs[i]);
        mkdir_p(src_u, 0755);
        char hrel[128]; snprintf(hrel, sizeof(hrel), "home/tos/%s", kSharedDirs[i]); join_path(dst_u, sizeof(dst_u), newroot, hrel);
        (void)bind_mount_dir(src_u, dst_u, 0);
    }

    
    join_path(dst, sizeof(dst), newroot, "opt/tos_app");
    if (bind_mount_dir(cfg->app_dir, dst, 1) != 0) return -1;

    
    char oldroot[PATH_MAX];
    join_path(oldroot, sizeof(oldroot), newroot, ".oldroot");
    if (mkdir(oldroot, 0700) != 0 && errno != EEXIST) return -1;

    if (syscall(SYS_pivot_root, newroot, oldroot) != 0) return -1;
    if (chdir("/") != 0) return -1;
    if (umount2("/.oldroot", MNT_DETACH) != 0) return -1;
    (void)rmdir("/.oldroot");

    return 0;
}

typedef struct {
    int ok;
    pid_t pid;
    char err[256];
} LaunchReport;

static void report_launch_fail(int pipe_write_fd, const char* fmt, ...) {
    LaunchReport rep;
    memset(&rep, 0, sizeof(rep));
    rep.ok = 0;
    rep.pid = -1;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(rep.err, sizeof(rep.err), fmt, ap);
    va_end(ap);
    fprintf(stderr, "[tos_container] setup failed: %s\n", rep.err);
    fflush(stderr);
    if (pipe_write_fd >= 0) {
        (void)write(pipe_write_fd, &rep, sizeof(rep));
        close(pipe_write_fd);
    }
    _exit(127);
}

static void cleanup_stale_runtime_dirs(const char* tos_space_dir) {
    char rt_dir[PATH_MAX];
    join_path(rt_dir, sizeof(rt_dir), tos_space_dir, ".runtime");
    DIR* d = opendir(rt_dir);
    if (!d) return;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "root_", 5) != 0) continue;
        char p[PATH_MAX];
        join_path(p, sizeof(p), rt_dir, ent->d_name);
        (void)rmdir(p);
    }
    closedir(d);
}

pid_t tos_container_launch(const TosContainerConfig* cfg, char* err_buf, size_t err_cap) {
    if (!cfg || !cfg->app_dir || !cfg->exec_rel || !cfg->tos_space_dir || !cfg->appdata_dir) {
        set_err(err_buf, err_cap, "Invalid container configuration.");
        return -1;
    }
    if (strstr(cfg->exec_rel, "..") != NULL) {
        set_err(err_buf, err_cap, "Invalid relative executable path.");
        return -1;
    }
    cleanup_stale_runtime_dirs(cfg->tos_space_dir);

    
    tos_ensure_virtual_os_files(cfg->tos_space_dir);
    mkdir_p(cfg->appdata_dir, 0755);
    char sub[PATH_MAX];
    snprintf(sub, sizeof(sub), "%s/.config", cfg->appdata_dir); mkdir_p(sub, 0755);
    snprintf(sub, sizeof(sub), "%s/.local/share", cfg->appdata_dir); mkdir_p(sub, 0755);
    snprintf(sub, sizeof(sub), "%s/.cache", cfg->appdata_dir); mkdir_p(sub, 0755);

    int report_pipe[2];
    if (pipe2(report_pipe, O_CLOEXEC) != 0) {
        set_err(err_buf, err_cap, "pipe2 failed: %s", strerror(errno));
        return -1;
    }

    uid_t host_uid = getuid();
    gid_t host_gid = getgid();

    pid_t helper = fork();
    if (helper < 0) {
        close(report_pipe[0]);
        close(report_pipe[1]);
        set_err(err_buf, err_cap, "fork failed: %s", strerror(errno));
        return -1;
    }

    if (helper == 0) {
        
        close(report_pipe[0]);
        setsid();

        pid_t child = fork();
        if (child < 0) {
            LaunchReport rep = {0, -1, ""};
            snprintf(rep.err, sizeof(rep.err), "second fork failed: %s", strerror(errno));
            (void)write(report_pipe[1], &rep, sizeof(rep));
            _exit(127);
        }

        if (child > 0) {
            
            LaunchReport rep = {1, child, ""};
            (void)write(report_pipe[1], &rep, sizeof(rep));
            close(report_pipe[1]);
            _exit(0);
        }

        close(report_pipe[1]);
        report_pipe[1] = -1;
        char log_path[PATH_MAX];
        join_path(log_path, sizeof(log_path), cfg->appdata_dir, "last_launch.log");
        int log_fd = open(log_path, O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0644);
        if (log_fd >= 0) {
            dup2(log_fd, STDOUT_FILENO);
            dup2(log_fd, STDERR_FILENO);
            close(log_fd);
        }

        
        if (cfg->ipc_memfd >= 0) {
            int fflags = fcntl(cfg->ipc_memfd, F_GETFD);
            if (fflags >= 0) fcntl(cfg->ipc_memfd, F_SETFD, fflags & ~FD_CLOEXEC);
            char fd_str[32];
            snprintf(fd_str, sizeof(fd_str), "%d", cfg->ipc_memfd);
            setenv("TOS_IPC_FD", fd_str, 1);
        }

        int containerized = 0;
        int has_xauth = 0;
        int ns_err = 0;
        int piv_err = 0;
        if (setup_user_namespace(host_uid, host_gid, cfg->enable_network) == 0) {
            if (setup_pivot_rootfs(cfg, host_uid, &has_xauth) == 0) {
                containerized = 1;
            } else {
                piv_err = errno;
            }
        } else {
            ns_err = errno;
        }

        char app_root[PATH_MAX];
        char exec_full[PATH_MAX];
        const char* rel = cfg->exec_rel;
        while (*rel == '/') ++rel;

        if (containerized) {
            snprintf(app_root, sizeof(app_root), "/opt/tos_app");
            setenv("HOME", "/home/tos", 1);
            setenv("XDG_CONFIG_HOME", "/home/tos/.config", 1);
            setenv("XDG_DATA_HOME", "/home/tos/.local/share", 1);
            setenv("XDG_CACHE_HOME", "/home/tos/.cache", 1);
            setenv("TMPDIR", "/tmp", 1);
            setenv("TOS_SANDBOX_MODE", "namespace+pivot_root", 1);
            if (has_xauth) setenv("XAUTHORITY", "/tmp/.tos_xauth", 1);
            {
                char ru_dir[128], bus_sock[160], bus_env[192];
                snprintf(ru_dir, sizeof(ru_dir), "/run/user/%u", (unsigned)host_uid);
                if (path_is_dir(ru_dir)) {
                    setenv("XDG_RUNTIME_DIR", ru_dir, 1);
                    snprintf(bus_sock, sizeof(bus_sock), "%s/bus", ru_dir);
                    if (getenv("DBUS_SESSION_BUS_ADDRESS") == NULL && path_exists(bus_sock)) {
                        snprintf(bus_env, sizeof(bus_env), "unix:path=%s", bus_sock);
                        setenv("DBUS_SESSION_BUS_ADDRESS", bus_env, 1);
                    }
                }
            }
            (void)chdir("/home/tos");
            join_path(exec_full, sizeof(exec_full), app_root, rel);
        } else {
            
            size_t dlen = strlen(cfg->app_dir);
            if (dlen >= sizeof(app_root)) {
                report_launch_fail(report_pipe[1], "app_dir path too long");
            }
            memcpy(app_root, cfg->app_dir, dlen + 1);
            setenv("HOME", cfg->appdata_dir, 1);
            char xdg[PATH_MAX];
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".config"); mkdir_p(xdg, 0755); setenv("XDG_CONFIG_HOME", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".local/share"); mkdir_p(xdg, 0755); setenv("XDG_DATA_HOME", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".local/state"); mkdir_p(xdg, 0755); setenv("XDG_STATE_HOME", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".cache"); mkdir_p(xdg, 0755); setenv("XDG_CACHE_HOME", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".runtime"); mkdir_p(xdg, 0700); setenv("XDG_RUNTIME_DIR", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".tmp");
            mkdir_p(xdg, 0755);
            setenv("TMPDIR", xdg, 1);
            setenv("TEMP", xdg, 1);
            setenv("TMP", xdg, 1);
            setenv("PROOT_TMP_DIR", xdg, 1);
            setenv("TOS_SANDBOX_MODE", "env+seccomp", 1);
            (void)chdir(cfg->appdata_dir);
            join_path(exec_full, sizeof(exec_full), app_root, rel);
            if (exec_full[0] == '\0') {
                report_launch_fail(report_pipe[1], "exec_full path overflow (ns_errno=%d, piv_errno=%d)", ns_err, piv_err);
            }
            fprintf(stderr,
                    "[tos_container] namespace/pivot unavailable (ns_errno=%d: %s, piv_errno=%d: %s); using env+seccomp fallback\n",
                    ns_err, strerror(ns_err), piv_err, strerror(piv_err));
        }

        
        char file_arg[PATH_MAX];
        file_arg[0] = '\0';
        {
            const char* raw_file = getenv("TOS_LAUNCH_FILE");
            if (raw_file && raw_file[0] != '\0') {
                if (containerized && cfg->tos_space_dir && cfg->tos_space_dir[0]) {
                    size_t slen = strlen(cfg->tos_space_dir);
                    if (strncmp(raw_file, cfg->tos_space_dir, slen) == 0 &&
                        (raw_file[slen] == '/' || raw_file[slen] == '\0')) {
                        snprintf(file_arg, sizeof(file_arg), "/home/tos%s", raw_file + slen);
                    } else {
                        snprintf(file_arg, sizeof(file_arg), "%s", raw_file);
                    }
                } else {
                    snprintf(file_arg, sizeof(file_arg), "%s", raw_file);
                }
                unsetenv("TOS_LAUNCH_FILE");
            }
        }

        setenv("APPDIR", app_root, 1);
        setenv("APPIMAGE_EXTRACT_AND_RUN", "1", 1);
        setenv("TOS_APP_ID", cfg->app_id ? cfg->app_id : "linux_app", 1);

        TosHostInfo host;
        tos_probe_host_ex(&host, 0);

        
        if (!containerized || host.is_termux) {
            resolve_anylinux_real_exec(app_root, cfg->app_id, exec_full, sizeof(exec_full));
        }

        char app_lib_path[16384];
        build_app_lib_path(cfg, app_root, host.is_termux, app_lib_path, sizeof(app_lib_path));
        configure_bundled_gui_env(app_root, cfg->appdata_dir, host.is_termux);

        {
            char pbuf[PATH_MAX * 6];
            snprintf(pbuf, sizeof(pbuf), "%s/shared/bin:%s/usr/bin:%s/bin:%s/usr/games",
                     app_root, app_root, app_root, app_root);
            prepend_env_path("PATH", pbuf);
            snprintf(pbuf, sizeof(pbuf), "%s/usr/share:%s/share", app_root, app_root);
            prepend_env_path("XDG_DATA_DIRS", pbuf);
        }

        
        if (!host.is_termux && !host.is_bionic && app_lib_path[0] != '\0') {
            prepend_env_path("LD_LIBRARY_PATH", app_lib_path);
        } else if (app_lib_path[0] != '\0') {
            setenv("TOS_LIB_PATH", app_lib_path, 1);
        }

        
        {
            struct rlimit rl = {0, 0};
            (void)setrlimit(RLIMIT_CORE, &rl);
        }

        
        int landlock_active = 0;
        if (cfg->enable_landlock && !host.is_termux && !host.is_bionic) {
            if (apply_landlock_sandbox(cfg, app_root, containerized) == 0 && host.landlock_abi > 0) {
                landlock_active = 1;
            }
        }

        if (cfg->enable_seccomp && !host.is_termux && !host.is_bionic) {
            setenv("ELECTRON_DISABLE_SANDBOX", "1", 0);
            setenv("QTWEBENGINE_DISABLE_SANDBOX", "1", 0);
            (void)apply_seccomp_filter();
        }

        fprintf(stderr, "[tos_container] resolved exec=%s (container=%d, landlock=%d/abi%d, proot=%d, glibc_ld=%s)\n",
                exec_full, containerized, landlock_active, host.landlock_abi,
                host.has_proot, host.glibc_loader[0] ? host.glibc_loader : "none");
        fflush(stderr);

        
        if (host.is_termux && is_elf_file(exec_full)) {
            char interp[256];
            int is_bionic_bin = (read_elf_interp(exec_full, interp, sizeof(interp)) &&
                                 strstr(interp, "linker") != NULL);
            if (!is_bionic_bin) {
                unsetenv("LD_PRELOAD");
                const char* prefix = getenv("PREFIX");
                char proot_bin[PATH_MAX];
                snprintf(proot_bin, sizeof(proot_bin), "%s/bin/proot", prefix ? prefix : "/usr");

                char app_tmp[PATH_MAX];
                join_path(app_tmp, sizeof(app_tmp), cfg->appdata_dir, ".tmp");
                mkdir_p(app_tmp, 0755);

                char bind_tmp[PATH_MAX + 16];
                snprintf(bind_tmp, sizeof(bind_tmp), "%s:/tmp", app_tmp);

                char app_run[PATH_MAX];
                if (prefix && prefix[0]) {
                    /* Use a short real writable Termux path (~41 bytes) so both mkdir() succeeds
                       (never hitting Android's read-only /) and Unix sockets stay < 108 bytes. */
                    if (cfg->app_id && cfg->app_id[0]) {
                        snprintf(app_run, sizeof(app_run), "%s/tmp/r_%.4s", prefix, cfg->app_id);
                    } else {
                        snprintf(app_run, sizeof(app_run), "%s/tmp/r_app", prefix);
                    }
                    if (mkdir_p(app_run, 0700) != 0) {
                        join_path(app_run, sizeof(app_run), cfg->appdata_dir, ".runtime");
                        mkdir_p(app_run, 0700);
                    }
                } else {
                    join_path(app_run, sizeof(app_run), cfg->appdata_dir, ".runtime");
                    mkdir_p(app_run, 0700);
                }
                char bind_run[PATH_MAX + 16];
                snprintf(bind_run, sizeof(bind_run), "%s:/run", app_run);
                char bind_vartmp[PATH_MAX + 24];
                snprintf(bind_vartmp, sizeof(bind_vartmp), "%s:/var/tmp", app_tmp);

                char app_shm[PATH_MAX];
                join_path(app_shm, sizeof(app_shm), app_run, "shm");
                mkdir_p(app_shm, 0777);
                char bind_shm[PATH_MAX + 24];
                snprintf(bind_shm, sizeof(bind_shm), "%s:/dev/shm", app_shm);

                char tls_dir[PATH_MAX];
                char bind_certs[PATH_MAX + 32];
                int has_tls_dir = 0;
                if (prefix && prefix[0]) {
                    snprintf(tls_dir, sizeof(tls_dir), "%s/etc/tls", prefix);
                    if (path_is_dir(tls_dir)) {
                        snprintf(bind_certs, sizeof(bind_certs), "%s:/etc/ssl/certs", tls_dir);
                        has_tls_dir = 1;
                    }
                }

                
                if (host.has_proot && host.proot_rootfs[0] != '\0') {
                    char bind_app[PATH_MAX + 32];
                    snprintf(bind_app, sizeof(bind_app), "%s:/opt/tos_app", app_root);
                    char guest_exec[PATH_MAX];
                    snprintf(guest_exec, sizeof(guest_exec), "/opt/tos_app/%s", rel);

                    char* p_argv[20];
                    int pc = 0;
                    p_argv[pc++] = proot_bin;
                    p_argv[pc++] = (char*)"-0";
                    p_argv[pc++] = (char*)"-r"; p_argv[pc++] = host.proot_rootfs;
                    p_argv[pc++] = (char*)"-b"; p_argv[pc++] = (char*)"/dev";
                    p_argv[pc++] = (char*)"-b"; p_argv[pc++] = (char*)"/proc";
                    p_argv[pc++] = (char*)"-b"; p_argv[pc++] = bind_tmp;
                    p_argv[pc++] = (char*)"-b"; p_argv[pc++] = (char*)cfg->tos_space_dir;
                    p_argv[pc++] = (char*)"-b"; p_argv[pc++] = bind_app;
                    p_argv[pc++] = guest_exec;
                    if (file_arg[0] != '\0') p_argv[pc++] = file_arg;
                    p_argv[pc] = NULL;
                    execv(proot_bin, p_argv);
                }

                
                char termux_x11[PATH_MAX];
                char bind_x11[PATH_MAX + 32];
                int has_bind_x11 = 0;
                if (prefix && prefix[0]) {
                    snprintf(termux_x11, sizeof(termux_x11), "%s/tmp/.X11-unix", prefix);
                    if (path_is_dir(termux_x11)) {
                        snprintf(bind_x11, sizeof(bind_x11), "%s:/tmp/.X11-unix", termux_x11);
                        has_bind_x11 = 1;
                    }
                }

                char termux_bin[PATH_MAX];
                char bind_bin[PATH_MAX + 16];
                char bind_usr_bin[PATH_MAX + 24];
                int has_bind_bin = 0;
                int has_bind_usr_bin = 0;
                if (prefix && prefix[0]) {
                    snprintf(termux_bin, sizeof(termux_bin), "%s/bin", prefix);
                    if (path_is_dir(termux_bin)) {
                        if (!path_is_dir("/bin")) {
                            snprintf(bind_bin, sizeof(bind_bin), "%s:/bin", termux_bin);
                            has_bind_bin = 1;
                        }
                        if (!path_is_dir("/usr/bin")) {
                            snprintf(bind_usr_bin, sizeof(bind_usr_bin), "%s:/usr/bin", termux_bin);
                            has_bind_usr_bin = 1;
                        }
                    }
                }

                
                if (getenv("LC_ALL") == NULL) setenv("LC_ALL", "C.UTF-8", 1);
                if (getenv("LANG") == NULL) setenv("LANG", "C.UTF-8", 1);
                if (getenv("DISPLAY") == NULL) setenv("DISPLAY", ":0", 1);
                if (getenv("DBUS_SESSION_BUS_ADDRESS") == NULL) {
                    setenv("GTK_USE_PORTAL", "0", 1);
                }
                if (getenv("VK_ICD_FILENAMES") == NULL) {
                    setenv("VK_ICD_FILENAMES", "/dev/null", 1);
                }

                
                char bind_fonts[PATH_MAX + 32];
                char bind_etc_fonts[PATH_MAX + 32];
                char bind_xkb[PATH_MAX + 32];
                char bind_locale[PATH_MAX + 48];
                int has_bind_fonts = 0;
                int has_bind_etc_fonts = 0;
                int has_bind_xkb = 0;
                int has_bind_locale = 0;

                {
                    char src_dir[PATH_MAX];
                    if (path_is_dir("/system/fonts")) {
                        snprintf(bind_fonts, sizeof(bind_fonts), "/system/fonts:/usr/share/fonts");
                        has_bind_fonts = 1;
                    } else if (prefix && prefix[0]) {
                        snprintf(src_dir, sizeof(src_dir), "%s/share/fonts", prefix);
                        if (path_is_dir(src_dir)) {
                            snprintf(bind_fonts, sizeof(bind_fonts), "%s:/usr/share/fonts", src_dir);
                            has_bind_fonts = 1;
                        }
                    }

                    join_path(src_dir, sizeof(src_dir), cfg->appdata_dir, ".tmp/fontconfig");
                    if (path_is_dir(src_dir)) {
                        snprintf(bind_etc_fonts, sizeof(bind_etc_fonts), "%s:/etc/fonts", src_dir);
                        has_bind_etc_fonts = 1;
                    } else if (prefix && prefix[0]) {
                        snprintf(src_dir, sizeof(src_dir), "%s/etc/fonts", prefix);
                        if (path_is_dir(src_dir)) {
                            snprintf(bind_etc_fonts, sizeof(bind_etc_fonts), "%s:/etc/fonts", src_dir);
                            has_bind_etc_fonts = 1;
                        }
                    }

                    if (prefix && prefix[0]) {
                        static const char* kXkbSrcs[] = { "share/X11/xkb", "glibc/share/X11/xkb", NULL };
                        for (int i = 0; kXkbSrcs[i]; ++i) {
                            snprintf(src_dir, sizeof(src_dir), "%s/%s", prefix, kXkbSrcs[i]);
                            if (path_is_dir(src_dir)) {
                                snprintf(bind_xkb, sizeof(bind_xkb), "%s:/usr/share/X11/xkb", src_dir);
                                has_bind_xkb = 1;
                                break;
                            }
                        }

                        snprintf(src_dir, sizeof(src_dir), "%s/glibc/lib/locale", prefix);
                        if (path_is_dir(src_dir)) {
                            snprintf(bind_locale, sizeof(bind_locale), "%s:/usr/lib/locale", src_dir);
                            setenv("LOCPATH", src_dir, 1);
                            has_bind_locale = 1;
                        }
                    }
                }

                char bind_osrel[PATH_MAX + 32];
                int has_bind_osrel = 0;
                {
                    char os_src[PATH_MAX];
                    join_path(os_src, sizeof(os_src), cfg->tos_space_dir, ".os_etc/os-release");
                    if (path_exists(os_src)) {
                        snprintf(bind_osrel, sizeof(bind_osrel), "%s:/etc/os-release", os_src);
                        has_bind_osrel = 1;
                    }
                }

                char bind_ld[PATH_MAX + 64];
                int has_bind_ld = 0;
                const char* target_interp = (interp[0] == '/') ? interp : "/lib/ld-linux-aarch64.so.1";
                if (host.glibc_loader[0] != '\0' && !path_exists(target_interp)) {
                    snprintf(bind_ld, sizeof(bind_ld), "%s:%s", host.glibc_loader, target_interp);
                    has_bind_ld = 1;
                }

                char env_bin[PATH_MAX];
                env_bin[0] = '\0';
                if (prefix && prefix[0]) {
                    snprintf(env_bin, sizeof(env_bin), "%s/bin/env", prefix);
                    if (access(env_bin, X_OK) != 0) env_bin[0] = '\0';
                }
                char ld_env_arg[16416];
                ld_env_arg[0] = '\0';
                if (app_lib_path[0] != '\0') {
                    snprintf(ld_env_arg, sizeof(ld_env_arg), "LD_LIBRARY_PATH=%s", app_lib_path);
                }

                if (host.has_proot && host.glibc_loader[0] != '\0') {
                    char* argv_p[56];
                    int ac = 0;
                    argv_p[ac++] = proot_bin;
                    argv_p[ac++] = (char*)"-b";
                    argv_p[ac++] = bind_tmp;
                    argv_p[ac++] = (char*)"-b";
                    argv_p[ac++] = bind_run;
                    argv_p[ac++] = (char*)"-b";
                    argv_p[ac++] = bind_vartmp;
                    argv_p[ac++] = (char*)"-b";
                    argv_p[ac++] = bind_shm;
                    if (has_bind_x11) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_x11;
                    }
                    if (has_bind_bin) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_bin;
                    }
                    if (has_bind_usr_bin) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_usr_bin;
                    }
                    if (has_tls_dir) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_certs;
                    }
                    if (has_bind_fonts) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_fonts;
                    }
                    if (has_bind_etc_fonts) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_etc_fonts;
                    }
                    if (has_bind_xkb) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_xkb;
                    }
                    if (has_bind_locale) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_locale;
                    }
                    if (has_bind_osrel) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_osrel;
                    }
                    if (has_bind_ld) {
                        argv_p[ac++] = (char*)"-b";
                        argv_p[ac++] = bind_ld;
                    }
                    char run_env_arg[PATH_MAX + 32];
                    snprintf(run_env_arg, sizeof(run_env_arg), "XDG_RUNTIME_DIR=%s", app_run);
                    char tmp_env_arg[PATH_MAX + 32];
                    snprintf(tmp_env_arg, sizeof(tmp_env_arg), "TMPDIR=%s", app_tmp);

                    /* Exec the binary directly via env+proot so /proc/self/exe points to the real app,
                       XDG_RUNTIME_DIR uses the short real writable Termux dir (no EROFS on / and < 108 bytes),
                       and child subprocesses (e.g. ladybird-hub, ladybird-render) inherit LD_LIBRARY_PATH. */
                    if (has_bind_ld && env_bin[0] != '\0') {
                        argv_p[ac++] = env_bin;
                        argv_p[ac++] = run_env_arg;
                        argv_p[ac++] = tmp_env_arg;
                        if (ld_env_arg[0] != '\0') argv_p[ac++] = ld_env_arg;
                        argv_p[ac++] = exec_full;
                    } else {
                        setenv("XDG_RUNTIME_DIR", app_run, 1);
                        setenv("TMPDIR", app_tmp, 1);
                        argv_p[ac++] = host.glibc_loader;
                        if (app_lib_path[0] != '\0') {
                            argv_p[ac++] = (char*)"--library-path";
                            argv_p[ac++] = app_lib_path;
                        }
                        argv_p[ac++] = exec_full;
                    }
                    if (file_arg[0] != '\0') argv_p[ac++] = file_arg;
                    argv_p[ac] = NULL;
                    execv(proot_bin, argv_p);
                }

                
                if (host.glibc_loader[0] != '\0') {
                    char* g_argv[6];
                    int gc = 0;
                    g_argv[gc++] = host.glibc_loader;
                    if (app_lib_path[0] != '\0') {
                        g_argv[gc++] = (char*)"--library-path";
                        g_argv[gc++] = app_lib_path;
                    }
                    g_argv[gc++] = exec_full;
                    if (file_arg[0] != '\0') g_argv[gc++] = file_arg;
                    g_argv[gc] = NULL;
                    execv(host.glibc_loader, g_argv);
                }
            }
        }

        
        if (is_elf_file(exec_full)) {
            char interp[256];
            if (read_elf_interp(exec_full, interp, sizeof(interp)) &&
                access(interp, X_OK) != 0 &&
                host.glibc_loader[0] != '\0') {
                char* ld_argv[6];
                int lc = 0;
                ld_argv[lc++] = host.glibc_loader;
                if (app_lib_path[0] != '\0') {
                    ld_argv[lc++] = (char*)"--library-path";
                    ld_argv[lc++] = app_lib_path;
                }
                ld_argv[lc++] = exec_full;
                if (file_arg[0] != '\0') ld_argv[lc++] = file_arg;
                ld_argv[lc] = NULL;
                execv(host.glibc_loader, ld_argv);
            }
        }

        
        char* argv_exec[3];
        int ec = 0;
        argv_exec[ec++] = exec_full;
        if (file_arg[0] != '\0') argv_exec[ec++] = file_arg;
        argv_exec[ec] = NULL;
        execv(exec_full, argv_exec);
        int exec_err = errno;

        
        if ((exec_err == ENOEXEC || exec_err == ENOENT) && !is_elf_file(exec_full)) {
            const char* prefix = getenv("PREFIX");
            char termux_sh[PATH_MAX];
            if (prefix && prefix[0]) {
                snprintf(termux_sh, sizeof(termux_sh), "%s/bin/sh", prefix);
                if (access(termux_sh, X_OK) == 0) {
                    char* tsh_argv[4];
                    int sc = 0;
                    tsh_argv[sc++] = termux_sh;
                    tsh_argv[sc++] = exec_full;
                    if (file_arg[0] != '\0') tsh_argv[sc++] = file_arg;
                    tsh_argv[sc] = NULL;
                    execv(termux_sh, tsh_argv);
                }
            }
            if (access("/system/bin/sh", X_OK) == 0) {
                char* ash_argv[4];
                int sc = 0;
                ash_argv[sc++] = (char*)"/system/bin/sh";
                ash_argv[sc++] = exec_full;
                if (file_arg[0] != '\0') ash_argv[sc++] = file_arg;
                ash_argv[sc] = NULL;
                execv("/system/bin/sh", ash_argv);
            }
            char* sh_argv[4];
            int sc = 0;
            sh_argv[sc++] = (char*)"/bin/sh";
            sh_argv[sc++] = exec_full;
            if (file_arg[0] != '\0') sh_argv[sc++] = file_arg;
            sh_argv[sc] = NULL;
            execv("/bin/sh", sh_argv);
            exec_err = errno;
        }

        fprintf(stderr,
                "[tos_container] execv failed!\n"
                "  mode:      %s\n"
                "  exec_full: %s\n"
                "  is_elf:    %d\n"
                "  errno:     %d (%s)\n",
                containerized ? "namespace+pivot_root" : "env+seccomp",
                exec_full,
                is_elf_file(exec_full),
                exec_err,
                strerror(exec_err));
        fflush(stderr);
        _exit(127);
    }

    
    close(report_pipe[1]);
    LaunchReport rep;
    memset(&rep, 0, sizeof(rep));
    ssize_t rd = read(report_pipe[0], &rep, sizeof(rep));
    close(report_pipe[0]);

    int status = 0;
    (void)waitpid(helper, &status, 0);

    if (rd != (ssize_t)sizeof(rep) || !rep.ok || rep.pid <= 0) {
        set_err(err_buf, err_cap, "%s", rep.err[0] ? rep.err : "Container failed to start.");
        return -1;
    }
    return rep.pid;
}

int tos_container_userns_supported(void) {
    pid_t pid = fork();
    if (pid < 0) return 0;
    if (pid == 0) {
        int ok = (unshare(CLONE_NEWUSER | CLONE_NEWNS) == 0);
        _exit(ok ? 0 : 1);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return 0;
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 1 : 0;
}
