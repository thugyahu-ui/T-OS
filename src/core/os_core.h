#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double cpu_percent;
    long ram_used_mb;
    long ram_total_mb;
    double disk_used_gb;
    double disk_total_gb;
    int battery_percent;
    int battery_charging;
} TosSysStats;

typedef struct {
    int pid;
    char name[64];
    long rss_mb;
} TosProcInfo;

void tos_get_sys_stats(TosSysStats* out, const char* disk_path);

int tos_list_processes(TosProcInfo* out, int max_count);
int tos_kill_process(int pid, int force);

int tos_get_brightness(void);
int tos_set_brightness(int percent);

int tos_get_volume(void);
int tos_set_volume(int percent);

#ifdef __cplusplus
}
#endif
