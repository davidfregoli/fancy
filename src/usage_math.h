#ifndef FANCY_USAGE_MATH_H
#define FANCY_USAGE_MATH_H
#include <wchar.h>

/* Interprets Windows GPU counter instances, which are named like
 * pid_1234_luid_0x00000000_0x00025EAD_phys_0_eng_0_engtype_3D. */
enum { USAGE_ENGINE_LIMIT = 64 };
typedef struct { unsigned long high, low; } AdapterId;

/* Rounded to a whole percentage and limited to 0..100. */
unsigned usage_percent(double used, double total);
int usage_on_adapter(const wchar_t *instance, AdapterId adapter);
/* Adds one process's share to its engine and returns that engine's new total.
 * The busiest engine's total is the figure Task Manager shows for the GPU. */
double usage_add_engine(double busy[USAGE_ENGINE_LIMIT], const wchar_t *instance, double percent);
#endif
