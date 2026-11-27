/*
  ═══════════════════════════════════════════════════════════════
  ESP32 PLATFORM HELPERS (memory placement + logging)
  ═══════════════════════════════════════════════════════════════
*/

#if defined(ARDUINO_ARCH_ESP32)

#include <Arduino.h>
#include <Preferences.h>
#include <stdarg.h>
#include <stdio.h>
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_vfs_fat.h"
#include "driver/sdspi_host.h"
#include "sdmmc_cmd.h"
#include "board.h"
#include "platform.h"

bool plat_readCard(const char* name, void* data, size_t cap, size_t* got) {
  if (got) *got = 0;
#if PIN_SD_CS >= 0
  // SD over SPI on the panel's bus (SPI2, set up by display_init)
  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = SPI2_HOST;
  host.max_freq_khz = 20000;
  sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
  dev.host_id = SPI2_HOST;
  dev.gpio_cs = (gpio_num_t)PIN_SD_CS;
  esp_vfs_fat_mount_config_t mc = {};
  mc.format_if_mount_failed = false;
  mc.max_files = 2;
  sdmmc_card_t* card = nullptr;
  const esp_err_t e = esp_vfs_fat_sdspi_mount("/sd", &host, &dev, &mc, &card);
  if (e != ESP_OK) {
    plat_log("sd: no card (%s)\n", esp_err_to_name(e));
    return false;
  }
  char path[64];
  snprintf(path, sizeof(path), "/sd/opencity/%s", name);
  bool ok = false;
  FILE* f = fopen(path, "rb");
  if (f) {
    const size_t n = fread(data, 1, cap, f);
    fclose(f);
    if (got) *got = n;
    ok = n > 0;
    plat_log("sd: read %s (%u B)\n", path, (unsigned)n);
  } else {
    plat_log("sd: %s not found\n", path);
  }
  esp_vfs_fat_sdcard_unmount("/sd", card);   // leaves the bus to the panel
  return ok;
#else
  (void)name; (void)data; (void)cap;
  return false;
#endif
}

void* plat_alloc_internal(size_t bytes) {
  return heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void* plat_alloc_psram(size_t bytes) {
  return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void plat_log(const char* fmt, ...) {
  char buf[200];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  Serial.print(buf);
}

void plat_report_memory(const char* tag) {
  plat_log("[mem] %-10s internal free %6u (largest %6u) | psram free %7u\n", tag,
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

// ---- Save data in NVS (a few ms per write: only call it between races) ----
bool plat_save(const void* data, size_t n) {
  Preferences prefs;
  if (!prefs.begin("opencity", false)) return false;
  size_t w = prefs.putBytes("save", data, n);
  prefs.end();
  return w == n;
}

bool plat_load(void* data, size_t n) {
  Preferences prefs;
  // read-only open fails on the very first boot (namespace not created yet)
  if (!prefs.begin("opencity", true)) return false;
  bool ok = prefs.getBytesLength("save") == n && prefs.getBytes("save", data, n) == n;
  prefs.end();
  return ok;
}

// ---- Failed allocations and the once-per-second status line ----
// The callback can run in any task: it only formats into a small stack
// buffer and prints (the USB CDC TX timeout is 0, so it never blocks).
static void failedAlloc(size_t size, uint32_t caps, const char* fn) {
  char buf[96];
  snprintf(buf, sizeof(buf), "[mem] ALLOC FAILED %u B caps 0x%x in %s\n", (unsigned)size, (unsigned)caps,
           fn ? fn : "?");
  Serial.print(buf);
}

void plat_init() {
  heap_caps_register_failed_alloc_callback(failedAlloc);
}

void plat_log_iram(const char* name, const void* fn) {
  plat_log("iram: %-18s %s\n", name, esp_ptr_in_iram(fn) ? "yes" : "NO (flash)");
}

void plat_status(float fps, float frameMs, float lcdFps) {
#if PLAT_STATUS_LOG
  static TaskHandle_t sLcd = nullptr, sAdc = nullptr;
  if (!sLcd) sLcd = xTaskGetHandle("lcd_scan");
  if (!sAdc) sAdc = xTaskGetHandle("input_adc");
  unsigned loopHW = (unsigned)uxTaskGetStackHighWaterMark(nullptr);
  unsigned lcdHW = sLcd ? (unsigned)uxTaskGetStackHighWaterMark(sLcd) : 0u;
  unsigned adcHW = sAdc ? (unsigned)uxTaskGetStackHighWaterMark(sAdc) : 0u;
  plat_log("[st] %4.1f fps %5.1f ms lcd %4.1f | int %6u lg %6u min %6u | psram %7u | stk loop %u lcd %u adc %u\n",
           fps, frameMs, lcdFps,
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), loopHW, lcdHW, adcHW);
#else
  (void)fps; (void)frameMs; (void)lcdFps;
#endif
}

#endif // ARDUINO_ARCH_ESP32
