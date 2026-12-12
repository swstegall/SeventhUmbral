/*
 * Force included into mbedTLS's platform.c only. With _TRUNCATE defined its
 * Windows snprintf wrapper calls vsnprintf_s, which XP's msvcrt.dll does not
 * export. Without it the wrapper uses vsnprintf.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef _TRUNCATE
