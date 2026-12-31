/* Host benchmark clock only. Keep libc time types out of wolfSSL TUs. */
#include <time.h>

 double web_test_cpu_ms(void) {
    const clock_t value = clock();
    if (value == (clock_t)-1) return -1.0;
    return 1000.0 * (double)value / CLOCKS_PER_SEC;
}
