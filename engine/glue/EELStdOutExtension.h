#ifndef EELSTDOUTEXTENSION_H
#define EELSTDOUTEXTENSION_H

typedef void (*stdOutHandler)(const char*, void*);

#ifdef __cplusplus
extern "C" {
#endif
extern void setStdOutHandler(stdOutHandler funcPtr, void* userData);
extern int isStdOutHandlerSet();
#ifdef __cplusplus
}
#endif

#endif // EELSTDOUTEXTENSION_H
