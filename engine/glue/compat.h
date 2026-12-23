/* Force-included into every C file of libjamesdsp. stdio.h has to come first:
   the UCRT defines printf() inline there, so a -Dprintf=... would rename it. */
#ifndef JDSP_COMPAT_H
#define JDSP_COMPAT_H

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <stdio.h>
#include <string.h>
#include "PrintfStdOutExtension.h"
#define printf redirected_printf
#define ANDROID_LOG_INFO 4

#endif
