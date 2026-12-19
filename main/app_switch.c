#include "app_switch.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_log.h"

static const esp_partition_t *other_slot(void)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_partition_subtype_t want = (run && run->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0)
                                   ? ESP_PARTITION_SUBTYPE_APP_OTA_1 : ESP_PARTITION_SUBTYPE_APP_OTA_0;
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP, want, NULL);
}

bool app_switch_available(void)
{
    const esp_partition_t *p = other_slot();
    esp_app_desc_t desc;
    return p && esp_ota_get_partition_description(p, &desc) == ESP_OK;
}

void app_switch_other(void)
{
    const esp_partition_t *p = other_slot();
    if (!p || esp_ota_set_boot_partition(p) != ESP_OK) {
        ESP_LOGE("app_switch", "Other game not found in flash");
        return;
    }
    esp_restart();
}
