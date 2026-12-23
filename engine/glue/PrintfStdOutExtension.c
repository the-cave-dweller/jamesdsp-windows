#include "PrintfStdOutExtension.h"
#include <stdarg.h>
#include <stdio.h>

static stdOutHandler handler = 0;
static void* handlerUser = 0;

static void forward(const char* prefix, const char* format, va_list args)
{
    char line[1024];
    int used = 0;
    if (!handler)
        return;
    if (prefix)
        used = snprintf(line, sizeof line, "%s: ", prefix);
    if (used < 0 || used >= (int)sizeof line)
        used = 0;
    vsnprintf(line + used, sizeof line - (size_t)used, format, args);
    handler(line, handlerUser);
}

int redirected_printf(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    forward(0, format, args);
    va_end(args);
    return 0;
}

void __android_log_print(int severity, const char* tag, const char* msg, ...)
{
    va_list args;
    (void)severity;
    va_start(args, msg);
    forward(tag, msg, args);
    va_end(args);
}

void setPrintfStdOutHandler(stdOutHandler funcPtr, void* userData)
{
    handler = 0;
    handlerUser = userData;
    handler = funcPtr;
}
