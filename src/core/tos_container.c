#define _GNU_SOURCE
#include "tos_container.h"

#include <ctype.h>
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

static int path_is_dir(const char* path) {
    struct stat st;
    return (path && path[0] != '\0' && stat(path, &st) == 0 && S_ISDIR(st.st_mode));
}

static void join_path(char* out, size_t cap, const char* a, const char* b) {
    size_t la = strlen(a), lb = strlen(b);
    if (la + lb + 2 > cap) {
        if (cap > 0) out[0] = '\0';
        return;
    }
    memcpy(out, a, la);
    out[la] = '/';
    memcpy(out + la + 1, b, lb + 1);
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
            if (access(cand, X_OK) == 0) { snprintf(out, cap, "%s", cand); return; }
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
        if (access(kLoaders[i], X_OK) == 0) { snprintf(out, cap, "%s", kLoaders[i]); return; }
    }
}

static void tos_probe_host_ex(TosHostInfo* out, int check_userns) {
    if (!out) return;
    memset(out, 0, sizeof(*out));

    struct utsname u;
    snprintf(out->arch, sizeof(out->arch), "%s", uname(&u) == 0 ? u.machine : "unknown");

    out->is_termux = (getenv("TERMUX_VERSION") != NULL) ? 1 : 0;
    out->is_bionic = (access("/system/bin/linker64", X_OK) == 0) ? 1 : 0;
    find_host_glibc_loader(out->glibc_loader, sizeof(out->glibc_loader), out->is_termux);

    const char* prefix = getenv("PREFIX");
    if (prefix && prefix[0]) {
        char pbin[PATH_MAX];
        snprintf(pbin, sizeof(pbin), "%s/bin/proot", prefix);
        if (access(pbin, X_OK) == 0) out->has_proot = 1;

        static const char* kDistros[] = { "debian", "ubuntu", "archlinux", NULL };
        for (int i = 0; kDistros[i]; ++i) {
            char rfs[PATH_MAX];
            snprintf(rfs, sizeof(rfs), "%s/var/lib/proot-distro/installed-rootfs/%s", prefix, kDistros[i]);
            if (path_is_dir(rfs)) { snprintf(out->proot_rootfs, sizeof(out->proot_rootfs), "%s", rfs); break; }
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
        if (statvfs(dst, &sv) == 0) flags |= statvfs_to_mount_flags(sv.f_flag);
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
        if (n > 0) { target[n] = '\0'; (void)symlink(target, dst); }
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
    size_t cl = strlen(out), al = strlen(dir);
    if (cl + al + 2 >= cap) return;
    if (cl > 0) { out[cl++] = ':'; out[cl] = '\0'; }
    memcpy(out + cl, dir, al + 1);
}

static void build_app_lib_path(const TosContainerConfig* cfg, const char* app_root, int is_termux, char* out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';

    static const char* kLibSubs[] = {
        "shared/lib", "usr/lib", "usr/lib/aarch64-linux-gnu", "usr/lib/x86_64-linux-gnu",
        "lib", "lib/aarch64-linux-gnu", "lib/x86_64-linux-gnu", NULL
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
        char apps_dir[PATH_MAX];
        join_path(apps_dir, sizeof(apps_dir), cfg->tos_space_dir, "Apps/linux");
        DIR* d = opendir(apps_dir);
        if (d) {
            struct dirent* ent;
            while ((ent = readdir(d)) != NULL) {
                if (ent->d_name[0] == '.') continue;
                char pkg[PATH_MAX];
                join_path(pkg, sizeof(pkg), apps_dir, ent->d_name);
                for (int r = 0; r < 2; ++r) {
                    char root_c[PATH_MAX];
                    join_path(root_c, sizeof(root_c), pkg, r == 0 ? "squashfs-root" : "rootfs");
                    if (!path_is_dir(root_c) || strcmp(root_c, app_root) == 0) continue;
                    for (int i = 0; kLibSubs[i]; ++i) {
                        join_path(cand, sizeof(cand), root_c, kLibSubs[i]);
                        if (!path_is_dir(cand)) continue;
                        char libc_p[PATH_MAX];
                        join_path(libc_p, sizeof(libc_p), cand, "libc.so.6");
                        if (path_exists(libc_p)) continue;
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
    const char* s = strrchr(path, '/');
    return strcmp(s ? s + 1 : path, name) == 0;
}

static int is_same_file_stat(const char* p1, const char* p2) {
    struct stat s1, s2;
    if (!p1 || !p2 || stat(p1, &s1) != 0 || stat(p2, &s2) != 0) return 0;
    return (s1.st_dev == s2.st_dev && s1.st_ino == s2.st_ino);
}

static int is_helper_bin_name(const char* name) {
    static const char* kHelpers[] = {
        "-driver", "-helper", "-server", "-daemon", "-worker", "-cli",
        "-audio", "-gpu", "-sandbox", "-crash", "-renderer", "-network",
        "WebContent", "RequestServer", "ImageDecoder", "SQLServer", "WebDriver", NULL
    };
    for (int i = 0; kHelpers[i]; ++i) {
        if (strcasestr(name, kHelpers[i]) != NULL) return 1;
    }
    return 0;
}

static void resolve_anylinux_real_exec(const char* app_root, const char* app_id, char* exec_full, size_t cap) {
    if (!app_root || !exec_full || cap == 0) return;

    char sharun[PATH_MAX];
    join_path(sharun, sizeof(sharun), app_root, "sharun");

    char resolved[PATH_MAX];
    const char* chk = (realpath(exec_full, resolved) != NULL) ? resolved : exec_full;
    const char* chk_base = strrchr(chk, '/');
    chk_base = chk_base ? chk_base + 1 : chk;

    if (!path_basename_is(chk, "AppRun") &&
        !path_basename_is(chk, "sharun") &&
        !is_same_file_stat(chk, sharun) &&
        !is_helper_bin_name(chk_base) &&
        is_elf_file(chk)) {
        if (chk != exec_full) snprintf(exec_full, cap, "%s", chk);
        return;
    }

    const char* eb = strrchr(exec_full, '/');
    eb = eb ? eb + 1 : exec_full;
    int is_stub = path_basename_is(exec_full, "AppRun") || path_basename_is(exec_full, "sharun") ||
                  path_basename_is(chk, "AppRun") || path_basename_is(chk, "sharun") ||
                  is_same_file_stat(chk, sharun) || is_helper_bin_name(eb);
    if (!is_stub) return;

    static const char* kBinSubs[] = { "shared/bin", "usr/bin", "bin", "usr/local/bin", "usr/games", NULL };
    char best[PATH_MAX] = {0};
    int best_score = -1;

    for (int i = 0; kBinSubs[i]; ++i) {
        char dp[PATH_MAX];
        join_path(dp, sizeof(dp), app_root, kBinSubs[i]);
        DIR* d = opendir(dp);
        if (!d) continue;

        struct dirent* ent;
        while ((ent = readdir(d)) != NULL) {
            if (ent->d_name[0] == '.') continue;
            if (strcmp(ent->d_name, "sharun") == 0 || strcmp(ent->d_name, "AppRun") == 0) continue;

            char cand[PATH_MAX], rc[PATH_MAX];
            join_path(cand, sizeof(cand), dp, ent->d_name);
            const char* tgt = (realpath(cand, rc) != NULL) ? rc : cand;
            if (path_basename_is(tgt, "sharun") || path_basename_is(tgt, "AppRun")) continue;
            if (is_same_file_stat(tgt, sharun) || !is_elf_file(tgt)) continue;

            int score = is_helper_bin_name(ent->d_name) ? 0 : 1;
            if (app_id && app_id[0]) {
                if (strcasecmp(ent->d_name, app_id) == 0) score = 4;
                else if (strcasestr(ent->d_name, app_id) != NULL) score = is_helper_bin_name(ent->d_name) ? 2 : 3;
            }
            if (score > best_score) {
                best_score = score;
                snprintf(best, sizeof(best), "%s", tgt);
                if (best_score == 4) {
                    closedir(d);
                    snprintf(exec_full, cap, "%s", best);
                    return;
                }
            }
        }
        closedir(d);
    }

    if (best[0] != '\0') snprintf(exec_full, cap, "%s", best);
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
    if (prefix && prefix[0]) fprintf(f, "  <dir>%s/share/fonts</dir>\n", prefix);
    if (app_root && app_root[0]) {
        fprintf(f, "  <dir>%s/usr/share/fonts</dir>\n  <dir>%s/shared/share/fonts</dir>\n", app_root, app_root);
    }
    if (cache_dir && cache_dir[0]) fprintf(f, "  <cachedir>%s</cachedir>\n", cache_dir);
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

    char qt_plugins[8192] = {0};
    static const char* kQtSubs[] = {
        "shared/lib/qt6/plugins", "shared/lib/qt5/plugins", "usr/lib/qt6/plugins", "usr/lib/qt5/plugins",
        "usr/lib/aarch64-linux-gnu/qt6/plugins", "usr/lib/aarch64-linux-gnu/qt5/plugins",
        "usr/lib/x86_64-linux-gnu/qt6/plugins", "usr/lib/x86_64-linux-gnu/qt5/plugins",
        "usr/plugins", "plugins", NULL
    };
    for (int i = 0; kQtSubs[i]; ++i) {
        join_path(cand, sizeof(cand), app_root, kQtSubs[i]);
        append_dir_if_exists(qt_plugins, sizeof(qt_plugins), cand);
    }
    if (qt_plugins[0]) prepend_env_path("QT_PLUGIN_PATH", qt_plugins);

    char qml[4096] = {0};
    static const char* kQmlSubs[] = { "shared/lib/qt6/qml", "shared/lib/qt5/qml", "usr/lib/qt6/qml", "usr/lib/qt5/qml", NULL };
    for (int i = 0; kQmlSubs[i]; ++i) {
        join_path(cand, sizeof(cand), app_root, kQmlSubs[i]);
        append_dir_if_exists(qml, sizeof(qml), cand);
    }
    if (qml[0]) prepend_env_path("QML2_IMPORT_PATH", qml);

    const char* prefix = is_termux ? getenv("PREFIX") : NULL;
    int set_fc = 0;
    if (is_termux && appdata_dir && appdata_dir[0]) {
        char fc_dir[PATH_MAX], fc_file[PATH_MAX], fc_cache[PATH_MAX];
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
        static const char* kFc[] = { "etc/fonts/fonts.conf", "shared/etc/fonts/fonts.conf", NULL };
        for (int i = 0; kFc[i]; ++i) {
            join_path(cand, sizeof(cand), app_root, kFc[i]);
            if (access(cand, R_OK) == 0) { setenv("FONTCONFIG_FILE", cand, 1); break; }
        }
    }

    if (getenv("XKB_CONFIG_ROOT") == NULL) {
        static const char* kXkb[] = { "usr/share/X11/xkb", "shared/share/X11/xkb", NULL };
        int found = 0;
        for (int i = 0; kXkb[i]; ++i) {
            join_path(cand, sizeof(cand), app_root, kXkb[i]);
            if (path_is_dir(cand)) { setenv("XKB_CONFIG_ROOT", cand, 1); found = 1; break; }
        }
        if (!found && is_termux && prefix && prefix[0]) {
            static const char* kTxkb[] = { "share/X11/xkb", "glibc/share/X11/xkb", NULL };
            for (int i = 0; kTxkb[i]; ++i) {
                snprintf(cand, sizeof(cand), "%s/%s", prefix, kTxkb[i]);
                if (path_is_dir(cand)) { setenv("XKB_CONFIG_ROOT", cand, 1); break; }
            }
        }
    }

    static const char* kSch[] = { "usr/share/glib-2.0/schemas", "shared/share/glib-2.0/schemas", NULL };
    for (int i = 0; kSch[i]; ++i) {
        join_path(cand, sizeof(cand), app_root, kSch[i]);
        if (path_is_dir(cand)) { setenv("GSETTINGS_SCHEMA_DIR", cand, 1); break; }
    }

    if (getenv("SSL_CERT_FILE") == NULL) {
        static const char* kCa[] = { "etc/ssl/certs/ca-certificates.crt", "shared/etc/ssl/certs/ca-certificates.crt", NULL };
        int found = 0;
        for (int i = 0; kCa[i]; ++i) {
            join_path(cand, sizeof(cand), app_root, kCa[i]);
            if (access(cand, R_OK) == 0) { setenv("SSL_CERT_FILE", cand, 1); found = 1; break; }
        }
        if (!found && is_termux && prefix && prefix[0]) {
            snprintf(cand, sizeof(cand), "%s/etc/tls/cert.pem", prefix);
            if (access(cand, R_OK) == 0) setenv("SSL_CERT_FILE", cand, 1);
        }
    }
}

void tos_ensure_virtual_os_files(const char* tos_space_dir) {
    if (!tos_space_dir || !tos_space_dir[0]) return;

    char etc_dir[PATH_MAX], tmp_dir[PATH_MAX], os_rel[PATH_MAX], host_f[PATH_MAX];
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
                    "VERSION=\"1.0\"\n"
                    "HOME_URL=\"https://tos.local\"\n");
            fclose(f);
        }
    }

    join_path(host_f, sizeof(host_f), etc_dir, "hostname");
    if (!path_exists(host_f)) {
        FILE* f = fopen(host_f, "w");
        if (f) { fprintf(f, "tos\n"); fclose(f); }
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
static void landlock_allow_path(int ruleset_fd, const char* path, uint64_t access_mask) {
    if (!path || !path[0] || !path_exists(path)) return;
    int fd = open(path, O_PATH | O_CLOEXEC);
    if (fd < 0) return;

    struct tos_landlock_path_beneath_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.allowed_access = access_mask;
    attr.parent_fd = fd;
    (void)syscall(__NR_landlock_add_rule, ruleset_fd, LANDLOCK_RULE_PATH_BENEATH, &attr, 0);
    close(fd);
}
#endif

static int apply_landlock_sandbox(const TosContainerConfig* cfg, const char* app_root, int containerized) {
#if TOS_LANDLOCK_COMPILED && defined(__NR_landlock_create_ruleset) && defined(__NR_landlock_add_rule) && defined(__NR_landlock_restrict_self)
    int abi = tos_container_landlock_abi();
    if (abi <= 0) return 0;

    uint64_t fs_ro = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    uint64_t fs_rw = fs_ro |
        LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
        LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
        LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
        LANDLOCK_ACCESS_FS_MAKE_SYM;

    uint64_t handled = fs_rw;
    if (abi >= 2) { handled |= LANDLOCK_ACCESS_FS_REFER; fs_rw |= LANDLOCK_ACCESS_FS_REFER; }
    if (abi >= 3) { handled |= LANDLOCK_ACCESS_FS_TRUNCATE; fs_rw |= LANDLOCK_ACCESS_FS_TRUNCATE; }
    if (abi >= 5) { handled |= LANDLOCK_ACCESS_FS_IOCTL_DEV; fs_rw |= LANDLOCK_ACCESS_FS_IOCTL_DEV; }

    struct tos_landlock_ruleset_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.handled_access_fs = handled;
    size_t sz = offsetof(struct tos_landlock_ruleset_attr, handled_access_net);
    if (abi >= 4) {
        sz = sizeof(attr);
        if (cfg && !cfg->enable_network) {
            attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
        }
    }

    int rfd = (int)syscall(__NR_landlock_create_ruleset, &attr, sz, 0);
    if (rfd < 0) return -1;

    static const char* kRo[] = { "/usr", "/bin", "/sbin", "/lib", "/lib64", "/lib32", "/etc", "/sys", "/proc", NULL };
    for (int i = 0; kRo[i]; ++i) landlock_allow_path(rfd, kRo[i], fs_ro);

    static const char* kRw[] = { "/tmp", "/dev", "/run", "/var/tmp", NULL };
    for (int i = 0; kRw[i]; ++i) landlock_allow_path(rfd, kRw[i], fs_rw);

    if (containerized) {
        landlock_allow_path(rfd, "/opt/tos_app", fs_ro);
        landlock_allow_path(rfd, "/home/tos", fs_rw);
    } else {
        landlock_allow_path(rfd, app_root, fs_ro);
        if (cfg && cfg->appdata_dir) landlock_allow_path(rfd, cfg->appdata_dir, fs_rw);
        if (cfg && cfg->tos_space_dir) landlock_allow_path(rfd, cfg->tos_space_dir, fs_rw);
    }

    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) { close(rfd); return -1; }
    int rc = (int)syscall(__NR_landlock_restrict_self, rfd, 0);
    close(rfd);
    return (rc == 0) ? 0 : -1;
#else
    (void)cfg; (void)app_root; (void)containerized;
    return 0;
#endif
}

static int apply_seccomp_filter(void) {
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return -1;

#if TOS_AUDIT_ARCH != 0
#define DENY_SYS(nr) \
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (nr), 0, 1), \
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA))

    struct sock_filter filter[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, (offsetof(struct seccomp_data, arch))),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, TOS_AUDIT_ARCH, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, (offsetof(struct seccomp_data, nr))),
#ifdef SYS_ptrace
        DENY_SYS(SYS_ptrace),
#endif
#ifdef SYS_mount
        DENY_SYS(SYS_mount),
#endif
#ifdef SYS_umount2
        DENY_SYS(SYS_umount2),
#endif
#ifdef SYS_pivot_root
        DENY_SYS(SYS_pivot_root),
#endif
#ifdef SYS_kexec_load
        DENY_SYS(SYS_kexec_load),
#endif
#ifdef SYS_init_module
        DENY_SYS(SYS_init_module),
#endif
#ifdef SYS_finit_module
        DENY_SYS(SYS_finit_module),
#endif
#ifdef SYS_delete_module
        DENY_SYS(SYS_delete_module),
#endif
#ifdef SYS_bpf
        DENY_SYS(SYS_bpf),
#endif
#ifdef SYS_unshare
        DENY_SYS(SYS_unshare),
#endif
#ifdef SYS_setns
        DENY_SYS(SYS_setns),
#endif
#ifdef SYS_chroot
        DENY_SYS(SYS_chroot),
#endif
#ifdef SYS_reboot
        DENY_SYS(SYS_reboot),
#endif
#ifdef SYS_swapon
        DENY_SYS(SYS_swapon),
#endif
#ifdef SYS_swapoff
        DENY_SYS(SYS_swapoff),
#endif
#ifdef SYS_keyctl
        DENY_SYS(SYS_keyctl),
#endif
#ifdef SYS_perf_event_open
        DENY_SYS(SYS_perf_event_open),
#endif
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
#undef DENY_SYS

    struct sock_fprog prog = {
        .len = (unsigned short)(sizeof(filter) / sizeof(filter[0])),
        .filter = filter,
    };
    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) != 0) {
        if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) != 0) return -1;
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
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) return -1;

    char rt_dir[PATH_MAX], newroot[PATH_MAX], rname[64];
    snprintf(rt_dir, sizeof(rt_dir), "%s/.runtime", cfg->tos_space_dir);
    if (mkdir_p(rt_dir, 0700) != 0) return -1;

    snprintf(rname, sizeof(rname), "root_%ld", (long)getpid());
    join_path(newroot, sizeof(newroot), rt_dir, rname);
    if (mkdir_p(newroot, 0755) != 0) return -1;

    if (mount("tmpfs", newroot, "tmpfs", MS_NOSUID | MS_NODEV, "size=64m") != 0) {
        rmdir(newroot);
        return -1;
    }

    int usr_ov = 0;
    if (cfg->is_deb_overlay) {
        char au[PATH_MAX], du[PATH_MAX];
        join_path(au, sizeof(au), cfg->app_dir, "usr");
        join_path(du, sizeof(du), newroot, "usr");
        if (overlay_mount_ro(au, "/usr", du) == 0) usr_ov = 1;
    }
    if (!usr_ov) mirror_symlink_or_bind_ro("/usr", newroot, "usr");
    mirror_symlink_or_bind_ro("/bin",   newroot, "bin");
    mirror_symlink_or_bind_ro("/sbin",  newroot, "sbin");
    mirror_symlink_or_bind_ro("/lib",   newroot, "lib");
    mirror_symlink_or_bind_ro("/lib64", newroot, "lib64");
    mirror_symlink_or_bind_ro("/lib32", newroot, "lib32");

    int etc_ov = 0;
    if (cfg->is_deb_overlay) {
        char ae[PATH_MAX], de[PATH_MAX];
        join_path(ae, sizeof(ae), cfg->app_dir, "etc");
        join_path(de, sizeof(de), newroot, "etc");
        if (overlay_mount_ro(ae, "/etc", de) == 0) etc_ov = 1;
    }
    if (!etc_ov) mirror_symlink_or_bind_ro("/etc", newroot, "etc");

    char os_src[PATH_MAX], os_dst[PATH_MAX];
    join_path(os_src, sizeof(os_src), cfg->tos_space_dir, ".os_etc/os-release");
    join_path(os_dst, sizeof(os_dst), newroot, "etc/os-release");
    if (path_exists(os_src) && path_exists(os_dst)) (void)bind_mount_file(os_src, os_dst, 1);

    join_path(os_src, sizeof(os_src), cfg->tos_space_dir, ".os_etc/hostname");
    join_path(os_dst, sizeof(os_dst), newroot, "etc/hostname");
    if (path_exists(os_src) && path_exists(os_dst)) (void)bind_mount_file(os_src, os_dst, 1);

    char dst[PATH_MAX];
    join_path(dst, sizeof(dst), newroot, "dev");  (void)bind_mount_dir("/dev", dst, 0);
    join_path(dst, sizeof(dst), newroot, "proc"); (void)bind_mount_dir("/proc", dst, 0);
    join_path(dst, sizeof(dst), newroot, "sys");  (void)bind_mount_dir("/sys", dst, 1);

    join_path(dst, sizeof(dst), newroot, "tmp");
    mkdir_p(dst, 01777);
    (void)mount("tmpfs", dst, "tmpfs", MS_NOSUID | MS_NODEV, "size=256m,mode=1777");
    chmod(dst, 01777);

    join_path(dst, sizeof(dst), newroot, "tmp/.X11-unix");
    (void)bind_mount_dir("/tmp/.X11-unix", dst, 0);

    char ru_src[128];
    snprintf(ru_src, sizeof(ru_src), "/run/user/%u", (unsigned)host_uid);
    if (path_is_dir(ru_src)) {
        char rel[64];
        snprintf(rel, sizeof(rel), "run/user/%u", (unsigned)host_uid);
        join_path(dst, sizeof(dst), newroot, rel);
        (void)bind_mount_dir(ru_src, dst, 0);
    }
    if (path_is_dir("/run/dbus")) {
        join_path(dst, sizeof(dst), newroot, "run/dbus");
        (void)bind_mount_dir("/run/dbus", dst, 0);
    }

    const char* xauth = getenv("XAUTHORITY");
    char xauth_fb[PATH_MAX];
    if (!xauth || xauth[0] == '\0') {
        const char* hh = getenv("HOME");
        if (hh && hh[0]) {
            snprintf(xauth_fb, sizeof(xauth_fb), "%s/.Xauthority", hh);
            if (path_exists(xauth_fb)) xauth = xauth_fb;
        }
    }
    if (xauth && path_exists(xauth)) {
        join_path(dst, sizeof(dst), newroot, "tmp/.tos_xauth");
        if (bind_mount_file(xauth, dst, 1) == 0) *has_xauth_out = 1;
    }

    join_path(dst, sizeof(dst), newroot, "home/tos");
    if (bind_mount_dir(cfg->appdata_dir, dst, 0) != 0) return -1;

    static const char* kShared[] = { "Desktop", "Documents", "Downloads" };
    for (size_t i = 0; i < sizeof(kShared) / sizeof(kShared[0]); ++i) {
        char su[PATH_MAX], du[PATH_MAX], hrel[128];
        snprintf(su, sizeof(su), "%s/%s", cfg->tos_space_dir, kShared[i]);
        mkdir_p(su, 0755);
        snprintf(hrel, sizeof(hrel), "home/tos/%s", kShared[i]);
        join_path(du, sizeof(du), newroot, hrel);
        (void)bind_mount_dir(su, du, 0);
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

static void report_launch_fail(int fd, const char* fmt, ...) {
    LaunchReport rep;
    memset(&rep, 0, sizeof(rep));
    rep.ok = 0;
    rep.pid = -1;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(rep.err, sizeof(rep.err), fmt, ap);
    va_end(ap);
    fprintf(stderr, "[tos_container] %s\n", rep.err);
    fflush(stderr);
    if (fd >= 0) { (void)write(fd, &rep, sizeof(rep)); close(fd); }
    _exit(127);
}

static void cleanup_stale_runtime_dirs(const char* tos_space_dir) {
    char rt[PATH_MAX];
    join_path(rt, sizeof(rt), tos_space_dir, ".runtime");
    DIR* d = opendir(rt);
    if (!d) return;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "root_", 5) != 0) continue;
        char p[PATH_MAX];
        join_path(p, sizeof(p), rt, ent->d_name);
        (void)rmdir(p);
    }
    closedir(d);
}

static void sanitize_short_tag(const char* src, char* dst, size_t cap) {
    size_t n = 0;
    if (src) {
        for (; *src && n + 1 < cap; ++src) {
            unsigned char c = (unsigned char)*src;
            if (isalnum(c) || c == '_' || c == '-') dst[n++] = (char)c;
        }
    }
    if (n == 0 && cap >= 4) { memcpy(dst, "app", 4); return; }
    dst[n] = '\0';
}

pid_t tos_container_launch(const TosContainerConfig* cfg, char* err_buf, size_t err_cap) {
    if (!cfg || !cfg->app_dir || !cfg->exec_rel || !cfg->tos_space_dir || !cfg->appdata_dir) {
        set_err(err_buf, err_cap, "Invalid container config.");
        return -1;
    }
    if (strstr(cfg->exec_rel, "..") != NULL) {
        set_err(err_buf, err_cap, "Invalid exec path.");
        return -1;
    }
    cleanup_stale_runtime_dirs(cfg->tos_space_dir);

    tos_ensure_virtual_os_files(cfg->tos_space_dir);
    mkdir_p(cfg->appdata_dir, 0755);
    char sub[PATH_MAX];
    snprintf(sub, sizeof(sub), "%s/.config", cfg->appdata_dir); mkdir_p(sub, 0755);
    snprintf(sub, sizeof(sub), "%s/.local/share", cfg->appdata_dir); mkdir_p(sub, 0755);
    snprintf(sub, sizeof(sub), "%s/.cache", cfg->appdata_dir); mkdir_p(sub, 0755);

    int rpipe[2];
    if (pipe2(rpipe, O_CLOEXEC) != 0) {
        set_err(err_buf, err_cap, "pipe2 failed: %s", strerror(errno));
        return -1;
    }

    uid_t host_uid = getuid();
    gid_t host_gid = getgid();

    pid_t helper = fork();
    if (helper < 0) {
        close(rpipe[0]);
        close(rpipe[1]);
        set_err(err_buf, err_cap, "fork failed: %s", strerror(errno));
        return -1;
    }

    if (helper == 0) {
        close(rpipe[0]);
        setsid();

        pid_t child = fork();
        if (child < 0) {
            LaunchReport rep = {0, -1, ""};
            snprintf(rep.err, sizeof(rep.err), "second fork failed: %s", strerror(errno));
            (void)write(rpipe[1], &rep, sizeof(rep));
            _exit(127);
        }
        if (child > 0) {
            LaunchReport rep = {1, child, ""};
            (void)write(rpipe[1], &rep, sizeof(rep));
            close(rpipe[1]);
            _exit(0);
        }

        close(rpipe[1]);
        rpipe[1] = -1;

        char log_p[PATH_MAX];
        join_path(log_p, sizeof(log_p), cfg->appdata_dir, "last_launch.log");
        int lfd = open(log_p, O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0644);
        if (lfd >= 0) {
            dup2(lfd, STDOUT_FILENO);
            dup2(lfd, STDERR_FILENO);
            close(lfd);
        }

        if (cfg->ipc_memfd >= 0) {
            int fl = fcntl(cfg->ipc_memfd, F_GETFD);
            if (fl >= 0) fcntl(cfg->ipc_memfd, F_SETFD, fl & ~FD_CLOEXEC);
            char fds[32];
            snprintf(fds, sizeof(fds), "%d", cfg->ipc_memfd);
            setenv("TOS_IPC_FD", fds, 1);
        }

        int containerized = 0, has_xauth = 0, ns_err = 0, piv_err = 0;
        if (setup_user_namespace(host_uid, host_gid, cfg->enable_network) == 0) {
            if (setup_pivot_rootfs(cfg, host_uid, &has_xauth) == 0) containerized = 1;
            else piv_err = errno;
        } else {
            ns_err = errno;
        }

        char app_root[PATH_MAX], exec_full[PATH_MAX];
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

            char ru[128], bs[160], be[192];
            snprintf(ru, sizeof(ru), "/run/user/%u", (unsigned)host_uid);
            if (path_is_dir(ru)) {
                setenv("XDG_RUNTIME_DIR", ru, 1);
                snprintf(bs, sizeof(bs), "%s/bus", ru);
                if (getenv("DBUS_SESSION_BUS_ADDRESS") == NULL && path_exists(bs)) {
                    snprintf(be, sizeof(be), "unix:path=%s", bs);
                    setenv("DBUS_SESSION_BUS_ADDRESS", be, 1);
                }
            }
            (void)chdir("/home/tos");
            join_path(exec_full, sizeof(exec_full), app_root, rel);
        } else {
            size_t dl = strlen(cfg->app_dir);
            if (dl >= sizeof(app_root)) report_launch_fail(rpipe[1], "app_dir too long");
            memcpy(app_root, cfg->app_dir, dl + 1);
            setenv("HOME", cfg->appdata_dir, 1);

            char xdg[PATH_MAX];
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".config");      mkdir_p(xdg, 0755); setenv("XDG_CONFIG_HOME", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".local/share"); mkdir_p(xdg, 0755); setenv("XDG_DATA_HOME", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".local/state"); mkdir_p(xdg, 0755); setenv("XDG_STATE_HOME", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".cache");       mkdir_p(xdg, 0755); setenv("XDG_CACHE_HOME", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".runtime");     mkdir_p(xdg, 0700); setenv("XDG_RUNTIME_DIR", xdg, 1);
            join_path(xdg, sizeof(xdg), cfg->appdata_dir, ".tmp");         mkdir_p(xdg, 0755);
            setenv("TMPDIR", xdg, 1);
            setenv("TEMP", xdg, 1);
            setenv("TMP", xdg, 1);
            setenv("PROOT_TMP_DIR", xdg, 1);
            setenv("TOS_SANDBOX_MODE", "env+seccomp", 1);
            (void)chdir(cfg->appdata_dir);
            join_path(exec_full, sizeof(exec_full), app_root, rel);
            if (!exec_full[0]) report_launch_fail(rpipe[1], "exec path overflow (%d/%d)", ns_err, piv_err);
        }

        char file_arg[PATH_MAX] = {0};
        const char* raw_file = getenv("TOS_LAUNCH_FILE");
        if (raw_file && raw_file[0]) {
            if (containerized && cfg->tos_space_dir && cfg->tos_space_dir[0]) {
                size_t sl = strlen(cfg->tos_space_dir);
                if (strncmp(raw_file, cfg->tos_space_dir, sl) == 0 && (raw_file[sl] == '/' || raw_file[sl] == '\0')) {
                    snprintf(file_arg, sizeof(file_arg), "/home/tos%s", raw_file + sl);
                } else {
                    snprintf(file_arg, sizeof(file_arg), "%s", raw_file);
                }
            } else {
                snprintf(file_arg, sizeof(file_arg), "%s", raw_file);
            }
            unsetenv("TOS_LAUNCH_FILE");
        }

        setenv("APPDIR", app_root, 1);
        setenv("APPIMAGE_EXTRACT_AND_RUN", "1", 1);
        setenv("TOS_APP_ID", cfg->app_id ? cfg->app_id : "linux_app", 1);

        TosHostInfo host;
        tos_probe_host_ex(&host, 0);

        if (!containerized || host.is_termux) {
            resolve_anylinux_real_exec(app_root, cfg->app_id, exec_full, sizeof(exec_full));
        }

        char app_lib[16384];
        build_app_lib_path(cfg, app_root, host.is_termux, app_lib, sizeof(app_lib));
        configure_bundled_gui_env(app_root, cfg->appdata_dir, host.is_termux);

        {
            char pb[PATH_MAX * 6];
            snprintf(pb, sizeof(pb), "%s/shared/bin:%s/usr/bin:%s/bin:%s/usr/games", app_root, app_root, app_root, app_root);
            prepend_env_path("PATH", pb);
            snprintf(pb, sizeof(pb), "%s/usr/share:%s/share", app_root, app_root);
            prepend_env_path("XDG_DATA_DIRS", pb);
        }

        if (!host.is_termux && !host.is_bionic && app_lib[0]) prepend_env_path("LD_LIBRARY_PATH", app_lib);
        else if (app_lib[0]) setenv("TOS_LIB_PATH", app_lib, 1);

        struct rlimit rl = {0, 0};
        (void)setrlimit(RLIMIT_CORE, &rl);

        int ll_active = 0;
        if (cfg->enable_landlock && !host.is_termux && !host.is_bionic) {
            if (apply_landlock_sandbox(cfg, app_root, containerized) == 0 && host.landlock_abi > 0) ll_active = 1;
        }
        if (cfg->enable_seccomp && !host.is_termux && !host.is_bionic) {
            setenv("ELECTRON_DISABLE_SANDBOX", "1", 0);
            setenv("QTWEBENGINE_DISABLE_SANDBOX", "1", 0);
            (void)apply_seccomp_filter();
        }

        fprintf(stderr, "[tos_container] exec=%s container=%d landlock=%d/abi%d proot=%d\n",
                exec_full, containerized, ll_active, host.landlock_abi, host.has_proot);
        fflush(stderr);

        if (host.is_termux && is_elf_file(exec_full)) {
            char interp[256];
            int bionic = (read_elf_interp(exec_full, interp, sizeof(interp)) && strstr(interp, "linker") != NULL);
            if (!bionic) {
                unsetenv("LD_PRELOAD");
                const char* prefix = getenv("PREFIX");
                char proot_bin[PATH_MAX];
                snprintf(proot_bin, sizeof(proot_bin), "%s/bin/proot", prefix ? prefix : "/usr");

                char app_tmp[PATH_MAX], app_run[PATH_MAX], app_shm[PATH_MAX];
                join_path(app_tmp, sizeof(app_tmp), cfg->appdata_dir, ".tmp");
                mkdir_p(app_tmp, 0755);

                char tag[8];
                sanitize_short_tag(cfg->app_id, tag, sizeof(tag));
                if (prefix && prefix[0]) {
                    snprintf(app_run, sizeof(app_run), "%s/tmp/r_%.4s", prefix, tag);
                    if (mkdir_p(app_run, 0700) != 0) {
                        join_path(app_run, sizeof(app_run), cfg->appdata_dir, ".runtime");
                        mkdir_p(app_run, 0700);
                    }
                } else {
                    join_path(app_run, sizeof(app_run), cfg->appdata_dir, ".runtime");
                    mkdir_p(app_run, 0700);
                }
                join_path(app_shm, sizeof(app_shm), app_run, "shm");
                mkdir_p(app_shm, 0777);

                char bind_tmp[PATH_MAX + 16], bind_run[PATH_MAX + 16], bind_vtmp[PATH_MAX + 24], bind_shm[PATH_MAX + 24];
                snprintf(bind_tmp, sizeof(bind_tmp), "%s:/tmp", app_tmp);
                snprintf(bind_run, sizeof(bind_run), "%s:/run", app_run);
                snprintf(bind_vtmp, sizeof(bind_vtmp), "%s:/var/tmp", app_tmp);
                snprintf(bind_shm, sizeof(bind_shm), "%s:/dev/shm", app_shm);

                if (host.has_proot && host.proot_rootfs[0]) {
                    char bind_app[PATH_MAX + 32], gexec[PATH_MAX];
                    snprintf(bind_app, sizeof(bind_app), "%s:/opt/tos_app", app_root);
                    snprintf(gexec, sizeof(gexec), "/opt/tos_app/%s", rel);
                    char* pa[20];
                    int pc = 0;
                    pa[pc++] = proot_bin; pa[pc++] = (char*)"-0";
                    pa[pc++] = (char*)"-r"; pa[pc++] = host.proot_rootfs;
                    pa[pc++] = (char*)"-b"; pa[pc++] = (char*)"/dev";
                    pa[pc++] = (char*)"-b"; pa[pc++] = (char*)"/proc";
                    pa[pc++] = (char*)"-b"; pa[pc++] = bind_tmp;
                    pa[pc++] = (char*)"-b"; pa[pc++] = (char*)cfg->tos_space_dir;
                    pa[pc++] = (char*)"-b"; pa[pc++] = bind_app;
                    pa[pc++] = gexec;
                    if (file_arg[0]) pa[pc++] = file_arg;
                    pa[pc] = NULL;
                    execv(proot_bin, pa);
                }

                if (getenv("LC_ALL") == NULL) setenv("LC_ALL", "C.UTF-8", 1);
                if (getenv("LANG") == NULL) setenv("LANG", "C.UTF-8", 1);
                if (getenv("DISPLAY") == NULL) setenv("DISPLAY", ":0", 1);
                if (getenv("DBUS_SESSION_BUS_ADDRESS") == NULL) setenv("GTK_USE_PORTAL", "0", 1);
                if (getenv("VK_ICD_FILENAMES") == NULL) setenv("VK_ICD_FILENAMES", "/dev/null", 1);

                char b_x11[PATH_MAX + 32], b_bin[PATH_MAX + 16], b_ubin[PATH_MAX + 24];
                char b_tls[PATH_MAX + 32], b_fnt[PATH_MAX + 32], b_efc[PATH_MAX + 32];
                char b_xkb[PATH_MAX + 32], b_loc[PATH_MAX + 48], b_osr[PATH_MAX + 32], b_ld[PATH_MAX + 64];
                int h_x11 = 0, h_bin = 0, h_ubin = 0, h_tls = 0, h_fnt = 0, h_efc = 0, h_xkb = 0, h_loc = 0, h_osr = 0, h_ld = 0;
                char src[PATH_MAX];

                if (prefix && prefix[0]) {
                    snprintf(src, sizeof(src), "%s/tmp/.X11-unix", prefix);
                    if (path_is_dir(src)) { snprintf(b_x11, sizeof(b_x11), "%s:/tmp/.X11-unix", src); h_x11 = 1; }
                    snprintf(src, sizeof(src), "%s/bin", prefix);
                    if (path_is_dir(src)) {
                        if (!path_is_dir("/bin")) { snprintf(b_bin, sizeof(b_bin), "%s:/bin", src); h_bin = 1; }
                        if (!path_is_dir("/usr/bin")) { snprintf(b_ubin, sizeof(b_ubin), "%s:/usr/bin", src); h_ubin = 1; }
                    }
                    snprintf(src, sizeof(src), "%s/etc/tls", prefix);
                    if (path_is_dir(src)) { snprintf(b_tls, sizeof(b_tls), "%s:/etc/ssl/certs", src); h_tls = 1; }
                    snprintf(src, sizeof(src), "%s/glibc/lib/locale", prefix);
                    if (path_is_dir(src)) { snprintf(b_loc, sizeof(b_loc), "%s:/usr/lib/locale", src); setenv("LOCPATH", src, 1); h_loc = 1; }
                    static const char* kTxkb[] = { "share/X11/xkb", "glibc/share/X11/xkb", NULL };
                    for (int i = 0; kTxkb[i]; ++i) {
                        snprintf(src, sizeof(src), "%s/%s", prefix, kTxkb[i]);
                        if (path_is_dir(src)) { snprintf(b_xkb, sizeof(b_xkb), "%s:/usr/share/X11/xkb", src); h_xkb = 1; break; }
                    }
                }
                if (path_is_dir("/system/fonts")) { snprintf(b_fnt, sizeof(b_fnt), "/system/fonts:/usr/share/fonts"); h_fnt = 1; }
                else if (prefix && prefix[0]) {
                    snprintf(src, sizeof(src), "%s/share/fonts", prefix);
                    if (path_is_dir(src)) { snprintf(b_fnt, sizeof(b_fnt), "%s:/usr/share/fonts", src); h_fnt = 1; }
                }
                join_path(src, sizeof(src), cfg->appdata_dir, ".tmp/fontconfig");
                if (path_is_dir(src)) { snprintf(b_efc, sizeof(b_efc), "%s:/etc/fonts", src); h_efc = 1; }
                else if (prefix && prefix[0]) {
                    snprintf(src, sizeof(src), "%s/etc/fonts", prefix);
                    if (path_is_dir(src)) { snprintf(b_efc, sizeof(b_efc), "%s:/etc/fonts", src); h_efc = 1; }
                }
                join_path(src, sizeof(src), cfg->tos_space_dir, ".os_etc/os-release");
                if (path_exists(src)) { snprintf(b_osr, sizeof(b_osr), "%s:/etc/os-release", src); h_osr = 1; }

                const char* tip = (interp[0] == '/') ? interp : "/lib/ld-linux-aarch64.so.1";
                if (host.glibc_loader[0] && !path_exists(tip)) { snprintf(b_ld, sizeof(b_ld), "%s:%s", host.glibc_loader, tip); h_ld = 1; }

                char env_bin[PATH_MAX] = {0};
                if (prefix && prefix[0]) {
                    snprintf(env_bin, sizeof(env_bin), "%s/bin/env", prefix);
                    if (access(env_bin, X_OK) != 0) env_bin[0] = '\0';
                }
                char ld_arg[16416] = {0};
                if (app_lib[0]) snprintf(ld_arg, sizeof(ld_arg), "LD_LIBRARY_PATH=%s", app_lib);

                if (host.has_proot && host.glibc_loader[0]) {
                    char* av[56];
                    int ac = 0;
                    av[ac++] = proot_bin;
                    av[ac++] = (char*)"-b"; av[ac++] = bind_tmp;
                    av[ac++] = (char*)"-b"; av[ac++] = bind_run;
                    av[ac++] = (char*)"-b"; av[ac++] = bind_vtmp;
                    av[ac++] = (char*)"-b"; av[ac++] = bind_shm;
                    if (h_x11)  { av[ac++] = (char*)"-b"; av[ac++] = b_x11; }
                    if (h_bin)  { av[ac++] = (char*)"-b"; av[ac++] = b_bin; }
                    if (h_ubin) { av[ac++] = (char*)"-b"; av[ac++] = b_ubin; }
                    if (h_tls)  { av[ac++] = (char*)"-b"; av[ac++] = b_tls; }
                    if (h_fnt)  { av[ac++] = (char*)"-b"; av[ac++] = b_fnt; }
                    if (h_efc)  { av[ac++] = (char*)"-b"; av[ac++] = b_efc; }
                    if (h_xkb)  { av[ac++] = (char*)"-b"; av[ac++] = b_xkb; }
                    if (h_loc)  { av[ac++] = (char*)"-b"; av[ac++] = b_loc; }
                    if (h_osr)  { av[ac++] = (char*)"-b"; av[ac++] = b_osr; }
                    if (h_ld)   { av[ac++] = (char*)"-b"; av[ac++] = b_ld; }

                    char run_e[PATH_MAX + 32], tmp_e[PATH_MAX + 32];
                    snprintf(run_e, sizeof(run_e), "XDG_RUNTIME_DIR=%s", app_run);
                    snprintf(tmp_e, sizeof(tmp_e), "TMPDIR=%s", app_tmp);

                    if (h_ld && env_bin[0]) {
                        av[ac++] = env_bin;
                        av[ac++] = run_e;
                        av[ac++] = tmp_e;
                        if (ld_arg[0]) av[ac++] = ld_arg;
                        av[ac++] = exec_full;
                    } else {
                        setenv("XDG_RUNTIME_DIR", app_run, 1);
                        setenv("TMPDIR", app_tmp, 1);
                        av[ac++] = host.glibc_loader;
                        if (app_lib[0]) { av[ac++] = (char*)"--library-path"; av[ac++] = app_lib; }
                        av[ac++] = exec_full;
                    }
                    if (file_arg[0]) av[ac++] = file_arg;
                    av[ac] = NULL;
                    execv(proot_bin, av);
                }

                if (host.glibc_loader[0]) {
                    char* ga[6];
                    int gc = 0;
                    ga[gc++] = host.glibc_loader;
                    if (app_lib[0]) { ga[gc++] = (char*)"--library-path"; ga[gc++] = app_lib; }
                    ga[gc++] = exec_full;
                    if (file_arg[0]) ga[gc++] = file_arg;
                    ga[gc] = NULL;
                    execv(host.glibc_loader, ga);
                }
            }
        }

        if (is_elf_file(exec_full)) {
            char interp[256];
            if (read_elf_interp(exec_full, interp, sizeof(interp)) &&
                access(interp, X_OK) != 0 && host.glibc_loader[0]) {
                char* la[6];
                int lc = 0;
                la[lc++] = host.glibc_loader;
                if (app_lib[0]) { la[lc++] = (char*)"--library-path"; la[lc++] = app_lib; }
                la[lc++] = exec_full;
                if (file_arg[0]) la[lc++] = file_arg;
                la[lc] = NULL;
                execv(host.glibc_loader, la);
            }
        }

        char* ea[3];
        int ec = 0;
        ea[ec++] = exec_full;
        if (file_arg[0]) ea[ec++] = file_arg;
        ea[ec] = NULL;
        execv(exec_full, ea);
        int eerr = errno;

        if ((eerr == ENOEXEC || eerr == ENOENT) && !is_elf_file(exec_full)) {
            const char* prefix = getenv("PREFIX");
            char sh[PATH_MAX];
            if (prefix && prefix[0]) {
                snprintf(sh, sizeof(sh), "%s/bin/sh", prefix);
                if (access(sh, X_OK) == 0) {
                    char* sa[4] = { sh, exec_full, file_arg[0] ? file_arg : NULL, NULL };
                    execv(sh, sa);
                }
            }
            if (access("/system/bin/sh", X_OK) == 0) {
                char* sa[4] = { (char*)"/system/bin/sh", exec_full, file_arg[0] ? file_arg : NULL, NULL };
                execv("/system/bin/sh", sa);
            }
            char* sa[4] = { (char*)"/bin/sh", exec_full, file_arg[0] ? file_arg : NULL, NULL };
            execv("/bin/sh", sa);
            eerr = errno;
        }

        fprintf(stderr, "[tos_container] execv failed: %s (errno=%d: %s)\n", exec_full, eerr, strerror(eerr));
        fflush(stderr);
        _exit(127);
    }

    close(rpipe[1]);
    LaunchReport rep;
    memset(&rep, 0, sizeof(rep));
    ssize_t rd = read(rpipe[0], &rep, sizeof(rep));
    close(rpipe[0]);

    int st = 0;
    (void)waitpid(helper, &st, 0);

    if (rd != (ssize_t)sizeof(rep) || !rep.ok || rep.pid <= 0) {
        set_err(err_buf, err_cap, "%s", rep.err[0] ? rep.err : "Container failed to start.");
        return -1;
    }
    return rep.pid;
}

int tos_container_userns_supported(void) {
    pid_t pid = fork();
    if (pid < 0) return 0;
    if (pid == 0) _exit(unshare(CLONE_NEWUSER | CLONE_NEWNS) == 0 ? 0 : 1);
    int st = 0;
    if (waitpid(pid, &st, 0) < 0) return 0;
    return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 1 : 0;
}
