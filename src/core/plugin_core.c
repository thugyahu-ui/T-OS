#include "plugin_core.h"

#include <dirent.h>
#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static int ends_with_so(const char* name) {
    size_t len = strlen(name);
    return len > 3 && strcmp(name + len - 3, ".so") == 0;
}

static int has_duplicate_id(const TosLoadedPlugin* list, int count, const char* id) {
    for (int i = 0; i < count; ++i) {
        if (list[i].meta.id && strcmp(list[i].meta.id, id) == 0) return 1;
    }
    return 0;
}

int tos_load_plugins(const char* apps_dir, TosLoadedPlugin* out, int max_count) {
    if (!apps_dir || !out || max_count <= 0) return 0;

    DIR* d = opendir(apps_dir);
    if (!d) return 0;

    int count = 0;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL && count < max_count) {
        if (!ends_with_so(ent->d_name)) continue;

        char full_path[PATH_MAX];
        int n = snprintf(full_path, sizeof(full_path), "%s/%s", apps_dir, ent->d_name);
        if (n <= 0 || (size_t)n >= sizeof(full_path)) continue;

        void* handle = dlopen(full_path, RTLD_NOW | RTLD_LOCAL);
        if (!handle) continue;

        TosMetaFn meta_fn = (TosMetaFn)dlsym(handle, "tos_plugin_meta");
        TosCreateWidgetFn create_fn = (TosCreateWidgetFn)dlsym(handle, "tos_plugin_create_widget");
        if (!meta_fn || !create_fn) {
            dlclose(handle);
            continue;
        }

        const TosPluginMeta* meta = meta_fn();
        if (!meta || !meta->id || !meta->name || has_duplicate_id(out, count, meta->id)) {
            dlclose(handle);
            continue;
        }

        out[count].handle = handle;
        out[count].meta = *meta;
        out[count].create_widget = create_fn;
        count++;
    }

    closedir(d);
    return count;
}

void tos_unload_plugins(TosLoadedPlugin* plugins, int count) {
    if (!plugins) return;
    for (int i = 0; i < count; ++i) {
        if (plugins[i].handle) {
            dlclose(plugins[i].handle);
            plugins[i].handle = NULL;
        }
        plugins[i].create_widget = NULL;
        memset(&plugins[i].meta, 0, sizeof(plugins[i].meta));
    }
}
