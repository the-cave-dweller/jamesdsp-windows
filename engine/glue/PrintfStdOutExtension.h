/* Log redirection for libjamesdsp. The engine writes through printf() and
   __android_log_print(); both end up in the handler set here. */
#ifndef PRINTFSTDOUTEXTENSION_H
#define PRINTFSTDOUTEXTENSION_H

#include "EELStdOutExtension.h"

#ifdef __cplusplus
extern "C" {
#endif

extern void setPrintfStdOutHandler(stdOutHandler funcPtr, void* userData);
extern int redirected_printf(const char* format, ...);
extern void __android_log_print(int severity, const char* tag, const char* msg, ...);

#ifdef __cplusplus
}
#endif

#endif
