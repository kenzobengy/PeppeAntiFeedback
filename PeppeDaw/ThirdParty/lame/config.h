/* Configurazione unica di LAME per PalcoDaw (Windows, Mac, Linux), senza istruzioni speciali del processore */
#ifndef PALCO_LAME_CONFIG_H
#define PALCO_LAME_CONFIG_H
#include <stdint.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#define STDC_HEADERS 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDINT_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1
#define PACKAGE "lame"
#define PROTOTYPES 1
#define USE_FAST_LOG 1
#define LAME_LIBRARY_BUILD 1
#define SIZEOF_DOUBLE 8
#define SIZEOF_FLOAT 4
#define SIZEOF_INT 4
#define SIZEOF_SHORT 2
#define SIZEOF_UNSIGNED_INT 4
#define SIZEOF_UNSIGNED_SHORT 2
typedef float  float32_t_lame;
typedef long double ieee854_float80_t;
typedef double      ieee754_float64_t;
typedef float       ieee754_float32_t;
#if defined(_MSC_VER)
 #pragma warning (disable : 4244 4267 4305 4996 4090)
#endif
#endif
