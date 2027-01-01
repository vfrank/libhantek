#include <hantek.h>

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    hantek_device_t *device = NULL;

    /* Verify that the public API links and works without USB hardware. */
    int rc = hantek_create(&device);
    if (rc != HANTEK_OK || !device) {
        fprintf(stderr, "hantek_create failed: %d\n", rc);
        hantek_destroy(device);
        return EXIT_FAILURE;
    }

    hantek_destroy(device);
    puts("libhantek package consumer: PASS");
    return EXIT_SUCCESS;
}
