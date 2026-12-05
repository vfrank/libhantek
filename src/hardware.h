
#ifndef HANTEK_HARDWARE_H
#define HANTEK_HARDWARE_H

#include "protocol.h"
#include "config.h"
#include "calibration.h"

int hantek_hardware_init(
    hantek_protocol_t *proto
);

int hantek_hardware_configure(
    hantek_protocol_t *proto,
    const hantek_config_t *cfg,
    const hantek_calibration_t *cal,
    const hantek_amp_calibration_t *amp,
    uint32_t pcb_revision,
    uint16_t fpga_version
);
#endif
