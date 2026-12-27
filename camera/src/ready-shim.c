/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Workaround for qtmultimedia's camerabin plugin: it connects to
 * notify::ready-for-capture but never reads the initial value, so sources that
 * start out ready (wrappercamerabinsrc/v4l2src) never enable image capture.
 * Run the plugin's own handler once, right after it is connected. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <string.h>
typedef unsigned long (*connect_fn)(void *, const char *, void *, void *, void *, int);
unsigned long g_signal_connect_data(void *obj, const char *sig, void *cb, void *data, void *destroy, int flags)
{
    static connect_fn real;
    Dl_info info;
    if (!real)
        real = (connect_fn)dlsym(dlopen("libgobject-2.0.so.0", RTLD_LAZY), "g_signal_connect_data");
    unsigned long id = real(obj, sig, cb, data, destroy, flags);
    if (!strcmp(sig, "notify::ready-for-capture") && dladdr(cb, &info)
            && info.dli_fname && strstr(info.dli_fname, "mediaservice/libgstcamerabin"))
        ((void (*)(void *, void *, void *))cb)(obj, 0, data);
    return id;
}
