#include <stdio.h>
#include <stdlib.h>

#include "hantek.h"


int main(void)
{
    hantek_device_t *device = NULL;

    int rc = hantek_create(&device);

    if (rc != HANTEK_OK) {

        fprintf(stderr, "Create failed: %d\n", rc);

        return EXIT_FAILURE;
    }

    printf("Device context created\n");

    for (unsigned i = 0; i < 5; i++) {

        printf("\nCycle %u\n", i + 1);

        rc = hantek_open(device);

        if (rc != HANTEK_OK) {

            fprintf(stderr, "Open failed: %d\n", rc);

            hantek_destroy(device);

            return EXIT_FAILURE;
        }

        printf("Device opened\n");

        hantek_device_info_t info;

        rc = hantek_get_info(device, &info);

        if (rc != HANTEK_OK) {

           fprintf(stderr, "Get info failed: %d\n", rc);

           hantek_destroy(device);

           return EXIT_FAILURE;
        }
        printf("Device name: %s\n", info.name);
        printf("PCB version: %s\n", info.pcb_version);
        printf("PCB revision: %u\n", (unsigned)info.pcb_revision);
        printf("Serial: %s\n", info.serial);

        /* Verify repeated open is rejected. */

        rc = hantek_open(device);

        if (rc != HANTEK_ERR_INVALID_STATE) {

            fprintf(stderr,
                    "Unexpected second open result: %d\n",
                    rc);

            hantek_destroy(device);

            return EXIT_FAILURE;
        }

        printf("Repeated open correctly rejected\n");


        hantek_close(device);

        printf("Device closed\n");
    }

    hantek_destroy(device);

    printf("\nDevice context destroyed\n");
    printf("All connection cycles passed\n");

    return EXIT_SUCCESS;
}
