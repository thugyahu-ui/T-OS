#include "os_core.h"

#include <ctype.h>
#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

static void exec_shell_bg(const char* cmd) {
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

    unsigned long long user = 0, nice = 0, sys = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
    int read = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                      &user, &nice, &sys, &idle, &iowait, &irq, &softirq, &steal);
    fclose(f);
    if (read < 4) return 0.0;

    unsigned long long idle_all = idle + iowait;
    unsigned long long total = user + nice + sys + idle_all + irq + softirq + steal;

    if (prev_total == 0) {
        prev_idle = idle_all;
        prev_total = total;
        return 0.0;
    }

    unsigned long long diff_idle = idle_all - prev_idle;
    unsigned long long diff_total = total - prev_total;
    prev_idle = idle_all;
    prev_total = total;

    if (diff_total == 0) return 0.0;
    double usage = (double)(diff_total - diff_idle) * 100.0 / (double)diff_total;
    if (usage < 0.0) usage = 0.0;
    if (usage > 100.0) usage = 100.0;
    return usage;
}

static void read_ram_mb(long* used_mb, long* total_mb) {
    *used_mb = 0;
    *total_mb = 0;

    FILE* f = fopen("/proc/meminfo", "r");
    if (!f) return;

    long mem_total_kb = 0, mem_avail_kb = -1, mem_free_kb = 0, buffers_kb = 0, cached_kb = 0;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "MemTotal: %ld kB", &mem_total_kb) == 1) continue;
        if (sscanf(line, "MemAvailable: %ld kB", &mem_avail_kb) == 1) continue;
        if (sscanf(line, "MemFree: %ld kB", &mem_free_kb) == 1) continue;
        if (sscanf(line, "Buffers: %ld kB", &buffers_kb) == 1) continue;
        if (sscanf(line, "Cached: %ld kB", &cached_kb) == 1) continue;
    }
    fclose(f);

    if (mem_avail_kb < 0) mem_avail_kb = mem_free_kb + buffers_kb + cached_kb;
    if (mem_avail_kb > mem_total_kb) mem_avail_kb = mem_total_kb;

    *total_mb = mem_total_kb / 1024;
    *used_mb = (mem_total_kb - mem_avail_kb) / 1024;
}

static void read_disk_gb(const char* path, double* used_gb, double* total_gb) {
    *used_gb = 0.0;
    *total_gb = 0.0;

    struct statvfs st;
    if (statvfs(path ? path : "/", &st) != 0) return;

    double total = (double)st.f_blocks * (double)st.f_frsize;
    double avail = (double)st.f_bavail * (double)st.f_frsize;
    *total_gb = total / (1024.0 * 1024.0 * 1024.0);
    *used_gb = (total - avail) / (1024.0 * 1024.0 * 1024.0);
}

static int is_battery_supply(const char* name) {
    if (strncmp(name, "BAT", 3) == 0 || strcmp(name, "battery") == 0) return 1;
    char type_path[300];
    snprintf(type_path, sizeof(type_path), "/sys/class/power_supply/%s/type", name);
    FILE* ft = fopen(type_path, "r");
    if (!ft) return 0;
    char buf[32] = {0};
    int ok = (fgets(buf, sizeof(buf), ft) != NULL && strncmp(buf, "Battery", 7) == 0);
    fclose(ft);
    return ok;
}

static void read_battery(int* percent, int* charging) {
    *percent = -1;
    *charging = 0;

    DIR* d = opendir("/sys/class/power_supply");
    if (!d) return;

    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (!is_battery_supply(ent->d_name)) continue;

        char cap_path[300], status_path[300];
        snprintf(cap_path, sizeof(cap_path), "/sys/class/power_supply/%s/capacity", ent->d_name);
        snprintf(status_path, sizeof(status_path), "/sys/class/power_supply/%s/status", ent->d_name);

        FILE* fc = fopen(cap_path, "r");
        if (!fc) continue;
        if (fscanf(fc, "%d", percent) != 1) *percent = -1;
        fclose(fc);
        if (*percent < 0) continue;

        FILE* fs = fopen(status_path, "r");
        if (fs) {
            char st[32] = {0};
            if (fgets(st, sizeof(st), fs)) {
                if (strncmp(st, "Charging", 8) == 0) *charging = 1;
            }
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

static int is_numeric_str(const char* s) {
    if (!s || !*s) return 0;
    while (*s) {
        if (!isdigit((unsigned char)*s)) return 0;
        s++;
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
        if (!is_numeric_str(ent->d_name)) continue;

        int pid = atoi(ent->d_name);
        char comm_path[128], statm_path[128];
        snprintf(comm_path, sizeof(comm_path), "/proc/%d/comm", pid);
        snprintf(statm_path, sizeof(statm_path), "/proc/%d/statm", pid);

        FILE* fc = fopen(comm_path, "r");
        if (!fc) continue;

        char name[64] = {0};
        if (!fgets(name, sizeof(name), fc)) {
            fclose(fc);
            continue;
        }
        fclose(fc);
        name[strcspn(name, "\r\n")] = '\0';

        long size_pages = 0, rss_pages = 0;
        FILE* fm = fopen(statm_path, "r");
        if (fm) {
            if (fscanf(fm, "%ld %ld", &size_pages, &rss_pages) != 2) rss_pages = 0;
            fclose(fm);
        }

        out[count].pid = pid;
        strncpy(out[count].name, name, sizeof(out[count].name) - 1);
        out[count].name[sizeof(out[count].name) - 1] = '\0';
        out[count].rss_mb = (rss_pages * page_kb) / 1024;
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

    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        snprintf(out_path, out_sz, "/sys/class/backlight/%s", ent->d_name);
        closedir(d);
        return 1;
    }
    closedir(d);
    return 0;
}

#define TOS_MIN_BRIGHTNESS 20

int tos_get_brightness(void) {
    char base[256];
    if (find_backlight_dir(base, sizeof(base))) {
        char cur_path[300], max_path[300];
        snprintf(cur_path, sizeof(cur_path), "%s/brightness", base);
        snprintf(max_path, sizeof(max_path), "%s/max_brightness", base);

        long cur = 0, max_v = 0;
        FILE* f1 = fopen(cur_path, "r");
        FILE* f2 = fopen(max_path, "r");
        if (f1 && f2) {
            int ok1 = (fscanf(f1, "%ld", &cur) == 1);
            int ok2 = (fscanf(f2, "%ld", &max_v) == 1);
            fclose(f1);
            fclose(f2);
            if (ok1 && ok2 && max_v > 0) {
                int pct = (int)((cur * 100L + max_v / 2L) / max_v);
                if (pct < 0) pct = 0;
                if (pct > 100) pct = 100;
                return pct;
            }
        } else {
            if (f1) fclose(f1);
            if (f2) fclose(f2);
        }
    }

    FILE* p = popen("xrandr --verbose 2>/dev/null | grep -m1 -i 'Brightness:' | awk '{print $2}'", "r");
    if (p) {
        double val = -1.0;
        if (fscanf(p, "%lf", &val) == 1 && val >= 0.0) {
            pclose(p);
            int pct = (int)(val * 100.0 + 0.5);
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            return pct;
        }
        pclose(p);
    }

    return -1;
}

int tos_set_brightness(int percent) {
    if (percent < TOS_MIN_BRIGHTNESS) percent = TOS_MIN_BRIGHTNESS;
    if (percent > 100) percent = 100;

    char base[256];
    if (find_backlight_dir(base, sizeof(base))) {
        char cur_path[300], max_path[300];
        snprintf(cur_path, sizeof(cur_path), "%s/brightness", base);
        snprintf(max_path, sizeof(max_path), "%s/max_brightness", base);

        long max_v = 0;
        FILE* fm = fopen(max_path, "r");
        if (fm) {
            if (fscanf(fm, "%ld", &max_v) == 1 && max_v > 0) {
                fclose(fm);
                long min_hw = (max_v * TOS_MIN_BRIGHTNESS + 99L) / 100L;
                if (min_hw < 1) min_hw = 1;
                long target = (max_v * percent + 50L) / 100L;
                if (target < min_hw) target = min_hw;
                if (target > max_v) target = max_v;

                FILE* fc = fopen(cur_path, "w");
                if (fc) {
                    fprintf(fc, "%ld\n", target);
                    fclose(fc);
                    return 0;
                }
            } else {
                fclose(fm);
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
        if (fscanf(p, "%d", &vol) == 1 && vol >= 0) {
            pclose(p);
            return vol > 100 ? 100 : vol;
        }
        pclose(p);
    }

    p = popen("pactl get-sink-volume @DEFAULT_SINK@ 2>/dev/null | grep -o '[0-9]\\+%' | head -n1", "r");
    if (p) {
        int vol = -1;
        if (fscanf(p, "%d%%", &vol) == 1) {
            pclose(p);
            return vol;
        }
        pclose(p);
    }

    p = popen("amixer get Master 2>/dev/null | grep -o '[0-9]\\+%' | head -n1", "r");
    if (p) {
        int vol = -1;
        if (fscanf(p, "%d%%", &vol) == 1) {
            pclose(p);
            return vol;
        }
        pclose(p);
    }
    return -1;
}

int tos_set_volume(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    char cmd[256];
    snprintf(cmd, sizeof(cmd),
        "wpctl set-volume @DEFAULT_AUDIO_SINK@ %d%% 2>/dev/null || "
        "pactl set-sink-volume @DEFAULT_SINK@ %d%% 2>/dev/null || "
        "amixer set Master %d%% >/dev/null 2>&1",
        percent, percent, percent);
    return run_bg_cmd(cmd);
}
