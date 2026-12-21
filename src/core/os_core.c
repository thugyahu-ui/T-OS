#define _POSIX_C_SOURCE 200809L
#include "os_core.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

#define TOS_MIN_BRIGHTNESS 20

static int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void exec_shell_bg(const char* cmd) {
    int dn = open("/dev/null", O_RDWR);
    if (dn >= 0) {
        dup2(dn, STDIN_FILENO);
        dup2(dn, STDOUT_FILENO);
        dup2(dn, STDERR_FILENO);
        if (dn > STDERR_FILENO) close(dn);
    }

    const char* prefix = getenv("PREFIX");
    if (prefix && prefix[0]) {
        char sh[PATH_MAX];
        snprintf(sh, sizeof(sh), "%s/bin/sh", prefix);
        if (access(sh, X_OK) == 0) execl(sh, "sh", "-c", cmd, (char*)NULL);
    }
    if (access("/bin/sh", X_OK) == 0) execl("/bin/sh", "sh", "-c", cmd, (char*)NULL);
    if (access("/system/bin/sh", X_OK) == 0) execl("/system/bin/sh", "sh", "-c", cmd, (char*)NULL);
    execlp("sh", "sh", "-c", cmd, (char*)NULL);
    _exit(127);
}

static int run_bg_cmd(const char* cmd) {
    if (!cmd || !cmd[0]) return -1;
    pid_t p = fork();
    if (p < 0) return -1;
    if (p == 0) {
        pid_t p2 = fork();
        if (p2 == 0) exec_shell_bg(cmd);
        _exit(0);
    }
    int st = 0;
    (void)waitpid(p, &st, 0);
    return 0;
}

static double read_cpu_percent(void) {
    static unsigned long long prev_idle = 0, prev_total = 0;

    FILE* f = fopen("/proc/stat", "r");
    if (!f) return 0.0;

    unsigned long long u = 0, n = 0, s = 0, id = 0, io = 0, irq = 0, sirq = 0, st = 0;
    int got = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &u, &n, &s, &id, &io, &irq, &sirq, &st);
    fclose(f);
    if (got < 4) return 0.0;

    unsigned long long idle_all = id + io;
    unsigned long long total = u + n + s + idle_all + irq + sirq + st;

    if (prev_total == 0 || total <= prev_total || idle_all < prev_idle) {
        prev_idle = idle_all;
        prev_total = total;
        return 0.0;
    }

    unsigned long long di = idle_all - prev_idle;
    unsigned long long dt = total - prev_total;
    prev_idle = idle_all;
    prev_total = total;

    double pct = (double)(dt - di) * 100.0 / (double)dt;
    if (pct < 0.0) pct = 0.0;
    if (pct > 100.0) pct = 100.0;
    return pct;
}

static void read_ram_mb(long* used_mb, long* total_mb) {
    *used_mb = 0;
    *total_mb = 0;

    FILE* f = fopen("/proc/meminfo", "r");
    if (!f) return;

    long tot = 0, avail = -1, fre = 0, buf = 0, cac = 0;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "MemTotal: %ld kB", &tot) == 1) continue;
        if (sscanf(line, "MemAvailable: %ld kB", &avail) == 1) continue;
        if (sscanf(line, "MemFree: %ld kB", &fre) == 1) continue;
        if (sscanf(line, "Buffers: %ld kB", &buf) == 1) continue;
        if (sscanf(line, "Cached: %ld kB", &cac) == 1) continue;
    }
    fclose(f);

    if (avail < 0) avail = fre + buf + cac;
    if (avail > tot) avail = tot;

    *total_mb = tot / 1024;
    *used_mb = (tot - avail) / 1024;
}

static void read_disk_gb(const char* path, double* used_gb, double* total_gb) {
    *used_gb = 0.0;
    *total_gb = 0.0;

    struct statvfs st;
    if (statvfs(path ? path : "/", &st) != 0) return;

    double tot = (double)st.f_blocks * (double)st.f_frsize;
    double av = (double)st.f_bavail * (double)st.f_frsize;
    *total_gb = tot / (1024.0 * 1024.0 * 1024.0);
    *used_gb = (tot - av) / (1024.0 * 1024.0 * 1024.0);
}

static int is_battery_supply(const char* name) {
    if (strncmp(name, "BAT", 3) == 0 || strcmp(name, "battery") == 0) return 1;
    char path[300];
    snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", name);
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    char buf[32] = {0};
    int ok = (fgets(buf, sizeof(buf), f) != NULL && strncmp(buf, "Battery", 7) == 0);
    fclose(f);
    return ok;
}

static void read_battery(int* percent, int* charging) {
    *percent = -1;
    *charging = 0;

    DIR* d = opendir("/sys/class/power_supply");
    if (!d) return;

    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.' || !is_battery_supply(ent->d_name)) continue;

        char cp[300], sp[300];
        snprintf(cp, sizeof(cp), "/sys/class/power_supply/%s/capacity", ent->d_name);
        snprintf(sp, sizeof(sp), "/sys/class/power_supply/%s/status", ent->d_name);

        FILE* fc = fopen(cp, "r");
        if (!fc) continue;
        if (fscanf(fc, "%d", percent) != 1) *percent = -1;
        fclose(fc);
        if (*percent < 0) continue;

        FILE* fs = fopen(sp, "r");
        if (fs) {
            char st[32] = {0};
            if (fgets(st, sizeof(st), fs) && strncmp(st, "Charging", 8) == 0) *charging = 1;
            fclose(fs);
        }
        break;
    }
    closedir(d);
}

void tos_get_sys_stats(TosSysStats* out, const char* disk_path) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->cpu_percent = read_cpu_percent();
    read_ram_mb(&out->ram_used_mb, &out->ram_total_mb);
    read_disk_gb(disk_path, &out->disk_used_gb, &out->disk_total_gb);
    read_battery(&out->battery_percent, &out->battery_charging);
}

static int is_digits(const char* s) {
    if (!s || !*s) return 0;
    for (; *s; ++s) {
        if (!isdigit((unsigned char)*s)) return 0;
    }
    return 1;
}

int tos_list_processes(TosProcInfo* out, int max_count) {
    if (!out || max_count <= 0) return 0;

    DIR* d = opendir("/proc");
    if (!d) return 0;

    long page_kb = sysconf(_SC_PAGESIZE) / 1024;
    if (page_kb <= 0) page_kb = 4;

    int count = 0;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL && count < max_count) {
        if (!is_digits(ent->d_name)) continue;

        int pid = atoi(ent->d_name);
        if (pid <= 0) continue;

        char cp[64], mp[64];
        snprintf(cp, sizeof(cp), "/proc/%d/comm", pid);
        snprintf(mp, sizeof(mp), "/proc/%d/statm", pid);

        FILE* fc = fopen(cp, "r");
        if (!fc) continue;
        char name[64] = {0};
        if (!fgets(name, sizeof(name), fc)) { fclose(fc); continue; }
        fclose(fc);
        name[strcspn(name, "\r\n")] = '\0';

        long sz = 0, rss = 0;
        FILE* fm = fopen(mp, "r");
        if (fm) {
            if (fscanf(fm, "%ld %ld", &sz, &rss) != 2 || rss < 0) rss = 0;
            fclose(fm);
        }

        out[count].pid = pid;
        snprintf(out[count].name, sizeof(out[count].name), "%s", name);
        out[count].rss_mb = (rss * page_kb) / 1024;
        count++;
    }
    closedir(d);
    return count;
}

int tos_kill_process(int pid, int force) {
    if (pid <= 1 || pid == (int)getpid()) return -1;
    return kill((pid_t)pid, force ? SIGKILL : SIGTERM);
}

static int find_backlight_dir(char* out_path, size_t out_sz) {
    DIR* d = opendir("/sys/class/backlight");
    if (!d) return 0;

    long best_max = -1;
    char best[256] = {0};

    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char mp[300];
        snprintf(mp, sizeof(mp), "/sys/class/backlight/%s/max_brightness", ent->d_name);
        FILE* f = fopen(mp, "r");
        if (!f) continue;
        long mv = 0;
        if (fscanf(f, "%ld", &mv) == 1 && mv > best_max) {
            best_max = mv;
            snprintf(best, sizeof(best), "/sys/class/backlight/%s", ent->d_name);
        }
        fclose(f);
    }
    closedir(d);

    if (best[0] == '\0') return 0;
    snprintf(out_path, out_sz, "%s", best);
    return 1;
}

int tos_get_brightness(void) {
    char base[256];
    if (find_backlight_dir(base, sizeof(base))) {
        char cp[300], mp[300];
        snprintf(cp, sizeof(cp), "%s/brightness", base);
        snprintf(mp, sizeof(mp), "%s/max_brightness", base);

        long cur = 0, mv = 0;
        FILE* f1 = fopen(cp, "r");
        FILE* f2 = fopen(mp, "r");
        if (f1 && f2) {
            int ok = (fscanf(f1, "%ld", &cur) == 1 && fscanf(f2, "%ld", &mv) == 1 && mv > 0);
            fclose(f1);
            fclose(f2);
            if (ok) return clamp_int((int)((cur * 100L + mv / 2L) / mv), 0, 100);
        } else {
            if (f1) fclose(f1);
            if (f2) fclose(f2);
        }
    }

    FILE* p = popen("xrandr --verbose 2>/dev/null | grep -m1 -i 'Brightness:' | awk '{print $2}'", "r");
    if (p) {
        double val = -1.0;
        int ok = (fscanf(p, "%lf", &val) == 1 && val >= 0.0);
        pclose(p);
        if (ok) return clamp_int((int)(val * 100.0 + 0.5), 0, 100);
    }
    return -1;
}

int tos_set_brightness(int percent) {
    percent = clamp_int(percent, TOS_MIN_BRIGHTNESS, 100);

    char base[256];
    if (find_backlight_dir(base, sizeof(base))) {
        char cp[300], mp[300];
        snprintf(cp, sizeof(cp), "%s/brightness", base);
        snprintf(mp, sizeof(mp), "%s/max_brightness", base);

        long mv = 0;
        FILE* fm = fopen(mp, "r");
        if (fm) {
            int ok = (fscanf(fm, "%ld", &mv) == 1 && mv > 0);
            fclose(fm);
            if (ok) {
                long min_hw = (mv * TOS_MIN_BRIGHTNESS + 99L) / 100L;
                if (min_hw < 1) min_hw = 1;
                long tgt = (mv * percent + 50L) / 100L;
                if (tgt < min_hw) tgt = min_hw;
                if (tgt > mv) tgt = mv;

                FILE* fc = fopen(cp, "w");
                if (fc) {
                    fprintf(fc, "%ld\n", tgt);
                    fclose(fc);
                    return 0;
                }
            }
        }
    }

    double f = (double)percent / 100.0;
    if (f < 0.20) f = 0.20;
    char cmd[384];
    snprintf(cmd, sizeof(cmd),
        "brightnessctl set %d%% >/dev/null 2>&1 || "
        "for out in $(xrandr --query 2>/dev/null | awk '/ connected/{print $1}'); do "
        "xrandr --output \"$out\" --brightness %.2f 2>/dev/null; done",
        percent, f);
    return run_bg_cmd(cmd);
}

int tos_get_volume(void) {
    FILE* p = popen("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null | awk '{print int($2*100+0.5)}'", "r");
    if (p) {
        int vol = -1;
        int ok = (fscanf(p, "%d", &vol) == 1 && vol >= 0);
        pclose(p);
        if (ok) return clamp_int(vol, 0, 100);
    }

    p = popen("pactl get-sink-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null | grep -o '[0-9]\\+%' | head -n1", "r");
    if (p) {
        int vol = -1;
        int ok = (fscanf(p, "%d%%", &vol) == 1 && vol >= 0);
        pclose(p);
        if (ok) return clamp_int(vol, 0, 100);
    }

    p = popen("amixer get Master 2>/dev/null | grep -o '[0-9]\\+%' | head -n1", "r");
    if (p) {
        int vol = -1;
        int ok = (fscanf(p, "%d%%", &vol) == 1 && vol >= 0);
        pclose(p);
        if (ok) return clamp_int(vol, 0, 100);
    }
    return -1;
}

int tos_set_volume(int percent) {
    percent = clamp_int(percent, 0, 100);
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
        "wpctl set-volume @DEFAULT_AUDIO_SINK@ %d%% 2>/dev/null || "
        "pactl set-sink-volume @DEFAULT_AUDIO_SINK@ %d%% 2>/dev/null || "
        "amixer set Master %d%% >/dev/null 2>&1",
        percent, percent, percent);
    return run_bg_cmd(cmd);
}
