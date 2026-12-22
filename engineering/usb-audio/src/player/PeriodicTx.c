// Port ABI from the exact SDK version in platformio.ini. The real HCD uses
// this choice for both physical FIFO sizing on reset and endpoint MPS checks.
#include <esp_idf_version.h>
#include "vendor/idf/hcd.h"
#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(4,4,7)
#error Recheck hcd_port_config_t before changing ESP-IDF versions
#endif
esp_err_t __real_hcd_port_init(int, const hcd_port_config_t *, hcd_port_handle_t *);
esp_err_t __wrap_hcd_port_init(int number, const hcd_port_config_t *options, hcd_port_handle_t *port) {
    if (!options) return ESP_ERR_INVALID_ARG;
    hcd_port_config_t config = *options;
    config.fifo_bias = HCD_PORT_FIFO_BIAS_PTX;
    return __real_hcd_port_init(number, &config, port);
}
