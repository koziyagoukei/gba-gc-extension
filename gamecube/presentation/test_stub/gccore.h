// Host stand-in for libogc's <gccore.h>, for gamecube/presentation/scene_test.c
// only: the scene draws through render.h, which the test replaces.
#ifndef SCENE_TEST_GCCORE_H
#define SCENE_TEST_GCCORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct { uint32_t val[8]; } GXTexObj;
#endif
