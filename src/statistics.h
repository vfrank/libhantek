#ifndef HANTEK_STATISTICS_H
#define HANTEK_STATISTICS_H

#include <stdint.h>

typedef struct {
    uint64_t count;

    double mean;
    double m2;

    double min;
    double max;

} hantek_statistics_t;


void hantek_statistics_init(
    hantek_statistics_t *stats);


int hantek_statistics_add(
    hantek_statistics_t *stats,
    double value);


double hantek_statistics_variance(
    const hantek_statistics_t *stats);


double hantek_statistics_stddev(
    const hantek_statistics_t *stats);

#endif
