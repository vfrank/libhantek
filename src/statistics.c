#include <stddef.h>
#include <math.h>

#include "statistics.h"
#include "hantek_error.h"


void hantek_statistics_init(
    hantek_statistics_t *stats)
{
    if (stats == NULL)
        return;

    *stats = (hantek_statistics_t){0};
}


int hantek_statistics_add(
    hantek_statistics_t *stats,
    double value)
{
    if (stats == NULL || !isfinite(value))
        return HANTEK_ERR_INVALID_PARAMETER;

    if (stats->count == UINT64_MAX)
        return HANTEK_ERR_OVERRUN;

    if (stats->count == 0) {

        stats->count = 1;

        stats->mean = value;
        stats->m2 = 0.0;

        stats->min = value;
        stats->max = value;

        return HANTEK_OK;
    }

    stats->count++;

    double delta = value - stats->mean;

    stats->mean += delta / (double)stats->count;

    double delta2 = value - stats->mean;

    stats->m2 += delta * delta2;

    if (value < stats->min)
        stats->min = value;

    if (value > stats->max)
        stats->max = value;

    return HANTEK_OK;
}


double hantek_statistics_variance(
    const hantek_statistics_t *stats)
{
    if (stats == NULL || stats->count == 0)
        return NAN;

    double variance =
        stats->m2 / (double)stats->count;

    return fmax(variance, 0.0);
}


double hantek_statistics_stddev(
    const hantek_statistics_t *stats)
{
    return sqrt(
        hantek_statistics_variance(stats));
}
