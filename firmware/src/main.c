#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

int main(void){
    stdio_init_all();

    if (cyw43_arch_init() != 0){
        printf("cyw43 init failed\n");
        return 1;
    }


    for (int i = 0; i < 30; ++i) {
        sleep_ms(100);
    }

    for (unsigned n = 0;; n ++) {
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1); // we use this over normal gpio since its a W chip
        printf("led on\n");
        fflush(stdout);
        sleep_ms(500);

        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
        printf("led off\n");
        fflush(stdout);
        sleep_ms(500);
    }

}
