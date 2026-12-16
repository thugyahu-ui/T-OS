#include "plugin_core.h"
#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

static const TosPluginMeta kMeta = {
    "hello_plugin", "Hello Plugin", "P", 420, 260
};

extern "C" const TosPluginMeta* tos_plugin_meta(void) {
    return &kMeta;
}

extern "C" void* tos_plugin_create_widget(void* parent_qwidget) {
    auto* w = new QWidget(static_cast<QWidget*>(parent_qwidget));
    auto* lay = new QVBoxLayout(w);
    auto* lbl = new QLabel("Loaded dynamically from ~/TOS_Space/Apps/*.so", w);
    lbl->setAlignment(Qt::AlignCenter);
    lay->addWidget(lbl);
    return w;
}
