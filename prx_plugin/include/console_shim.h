#ifndef JAILPANION_CONSOLE_SHIM_H
#define JAILPANION_CONSOLE_SHIM_H

/*
 * Build target switch:
 *   -DJP_CONSOLE_TARGET=1  build against the console PRX SDK / GoldHEN headers
 *   default                 portable host build for unit tests and validation
 */
#if defined(JP_CONSOLE_TARGET) && JP_CONSOLE_TARGET

#include <ps4/kernel.h>
#include <ps4/module.h>
#include <ps4/process.h>
#include <ps4/thread.h>
#include <ps4/videoout.h>
#include <ps4/libkernel.h>

#define JP_PLUGIN_EXPORT __attribute__((visibility("default")))
#define JP_MODULE_NAME   "jailpanion_status.prx"
#define JP_MODULE_VERSION "0.1.0"

#else

#include <stdint.h>
#define JP_PLUGIN_EXPORT
#define JP_MODULE_NAME   "jailpanion_status.prx"
#define JP_MODULE_VERSION "0.1.0"

#endif

#endif /* JAILPANION_CONSOLE_SHIM_H */
