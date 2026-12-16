#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char* id;
    const char* name;
    const char* icon;
    int width;
    int height;
} TosPluginMeta;

typedef const TosPluginMeta* (*TosMetaFn)(void);
typedef void* (*TosCreateWidgetFn)(void* parent_qwidget);

typedef struct {
    void* handle;
    TosPluginMeta meta;
    TosCreateWidgetFn create_widget;
} TosLoadedPlugin;

int tos_load_plugins(const char* apps_dir, TosLoadedPlugin* out, int max_count);

void tos_unload_plugins(TosLoadedPlugin* plugins, int count);

#ifdef __cplusplus
}
#endif
