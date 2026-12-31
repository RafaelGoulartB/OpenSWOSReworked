/* The native settings pages and SWOS.ini share the same fields and ranges. */
#ifndef SWOS_REALISTIC_OPTIONS_H
#define SWOS_REALISTIC_OPTIONS_H

#include "realistic_v2.h"
#include <stddef.h>

enum RealFieldType { REAL_BOOL, REAL_DEGREES, REAL_ZOOM, REAL_STYLE, REAL_SHAPE, REAL_LEVEL, REAL_ORDER };
typedef struct {
    const char *key, *label;
    enum RealFieldType type;
    size_t offset;
    const char *hint;
} RealField;

enum { REAL_MATCH_FIELDS = 6, REAL_PLAN_FIELDS = 11, REAL_ORDER_FIELDS = 10 };
extern const RealField realMatchFields[REAL_MATCH_FIELDS];
extern const RealField realPlanFields[REAL_PLAN_FIELDS];
extern const RealField realOrderFields[REAL_ORDER_FIELDS];
extern const int realFieldMax[];
extern const RealOptions realDefaults;

/* Match fields belong to RealOptions, plan and order fields to a RealPlan. */
static inline int *Real_Field(void *base, const RealField *field)
{
    return (int *)((unsigned char *)base + field->offset);
}

#endif
