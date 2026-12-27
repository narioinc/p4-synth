#pragma once
#ifndef __ASSEMBLER__
#include <sys/stat.h>
#include <stdio.h>
#include "esp_heap_caps.h"

#ifndef MALLOC_CAP_EXEC
#define MALLOC_CAP_EXEC MALLOC_CAP_INTERNAL
#endif

int renameat(int oldfd, const char *oldp, int newfd, const char *newp);
#endif
