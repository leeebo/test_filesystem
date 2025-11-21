#include <stdio.h>
#include <string.h>
#include <sys/unistd.h>
#include <sys/stat.h>
#include <float.h>
#include <errno.h>
#include <time.h>
#include <sys/time.h>
#include "esp_err.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "esp_vfs_fat.h"
#include "esp_timer.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "wear_levelling.h"

static const char *TAG = "filesystem_test";

// Test configuration
#define TEST_FILE_SIZE_MB 1
#define TEST_FILE_SIZE (TEST_FILE_SIZE_MB * 1024 * 1024)
#define BUFFER_SIZE (4 * 1024)  // 4KB buffer
#define NVS_TEST_COUNT 100       // Number of NVS key-value pairs to test
#define TEST_ITERATIONS 10       // Number of test iterations for statistics

// Mount points
#define SPIFFS_MOUNT_POINT "/spiffs"
#define FATFS_MOUNT_POINT "/fatfs"

// Test file paths
#define SPIFFS_TEST_FILE SPIFFS_MOUNT_POINT "/test_file.hex"
#define FATFS_TEST_FILE FATFS_MOUNT_POINT "/test_file.hex"

// NVS namespace
#define NVS_NAMESPACE "perf_test"

// Test result structure
typedef struct {
    double values[TEST_ITERATIONS];
    int count;
    double min;
    double max;
    double avg;
    bool valid;
} test_result_t;

// Global test results storage
typedef struct {
    test_result_t spiffs_write_speed;
    test_result_t spiffs_read_speed;
    test_result_t fatfs_write_speed;
    test_result_t fatfs_read_speed;
    test_result_t nvs_write_time;
    test_result_t nvs_read_time;
} all_test_results_t;

static all_test_results_t g_test_results = {0};

// System information
static char g_mac_address[18] = {0};
static char g_idf_version[64] = {0};
static char g_test_start_time[64] = {0};
static int64_t g_boot_time_ms = 0;

/**
 * Calculate statistics for test results
 */
static void calculate_statistics(test_result_t *result)
{
    if (result->count == 0) {
        result->valid = false;
        return;
    }

    result->valid = true;
    result->min = DBL_MAX;
    result->max = 0;
    result->avg = 0;

    for (int i = 0; i < result->count; i++) {
        if (result->values[i] < result->min) {
            result->min = result->values[i];
        }
        if (result->values[i] > result->max) {
            result->max = result->values[i];
        }
        result->avg += result->values[i];
    }

    result->avg /= result->count;
}

/**
 * Add a test result value
 */
static void add_test_result(test_result_t *result, double value)
{
    if (result->count < TEST_ITERATIONS) {
        result->values[result->count++] = value;
    }
}

/**
 * Initialize SPIFFS file system
 */
static esp_err_t init_spiffs(void)
{
    ESP_LOGI(TAG, "Initializing SPIFFS");

    esp_vfs_spiffs_conf_t conf = {
        .base_path = SPIFFS_MOUNT_POINT,
        .partition_label = "spiffs",
        .max_files = 5,
        .format_if_mount_failed = true
    };

    esp_err_t ret = esp_vfs_spiffs_register(&conf);

    if (ret != ESP_OK) {
        if (ret == ESP_FAIL) {
            ESP_LOGE(TAG, "Failed to mount or format SPIFFS");
        } else if (ret == ESP_ERR_NOT_FOUND) {
            ESP_LOGE(TAG, "Failed to find SPIFFS partition");
        } else {
            ESP_LOGE(TAG, "Failed to initialize SPIFFS (%s)", esp_err_to_name(ret));
        }
        return ret;
    }

    size_t total = 0, used = 0;
    ret = esp_spiffs_info("spiffs", &total, &used);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to get SPIFFS partition information (%s)", esp_err_to_name(ret));
    } else {
        ESP_LOGI(TAG, "SPIFFS - Partition size: total: %d, used: %d", total, used);
    }

    return ESP_OK;
}

/**
 * Initialize FATFS file system
 */
static wl_handle_t s_wl_handle = WL_INVALID_HANDLE;

static esp_err_t init_fatfs(void)
{
    ESP_LOGI(TAG, "Initializing FATFS");

    const esp_vfs_fat_mount_config_t mount_config = {
        .format_if_mount_failed = true,
        .max_files = 5,
        .allocation_unit_size = 4096
    };

    esp_err_t ret = esp_vfs_fat_spiflash_mount_rw_wl(FATFS_MOUNT_POINT, "fatfs",
                                                      &mount_config, &s_wl_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to mount FATFS (%s)", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "FATFS mounted successfully");
    return ESP_OK;
}

/**
 * Initialize NVS
 */
static esp_err_t init_nvs(void)
{
    ESP_LOGI(TAG, "Initializing NVS");

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGI(TAG, "Erasing NVS flash...");
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize NVS (%s)", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "NVS initialized successfully");
    return ESP_OK;
}

/**
 * Generic File System Write Speed Test - Single Run
 */
static double test_filesystem_write_speed_single(const char *file_path)
{
    // Allocate buffer
    uint8_t *buffer = malloc(BUFFER_SIZE);
    if (buffer == NULL) {
        ESP_LOGE(TAG, "Failed to allocate buffer");
        return 0;
    }

    // Fill buffer with test data
    for (int i = 0; i < BUFFER_SIZE; i++) {
        buffer[i] = i & 0xFF;
    }

    // Open file for writing
    FILE *f = fopen(file_path, "wb");
    if (f == NULL) {
        ESP_LOGE(TAG, "Failed to open file for writing: %s", strerror(errno));
        free(buffer);
        return 0;
    }

    // Start timing
    int64_t start_time = esp_timer_get_time();

    // Write file in chunks
    size_t total_written = 0;
    size_t chunks = TEST_FILE_SIZE / BUFFER_SIZE;

    for (size_t i = 0; i < chunks; i++) {
        size_t written = fwrite(buffer, 1, BUFFER_SIZE, f);
        if (written != BUFFER_SIZE) {
            ESP_LOGE(TAG, "Write failed at chunk %zu", i);
            break;
        }
        total_written += written;
    }

    // Close file
    fclose(f);

    // End timing
    int64_t end_time = esp_timer_get_time();
    double elapsed_s = (end_time - start_time) / 1000000.0;

    // Calculate write speed
    double write_speed_kbps = (total_written / 1024.0) / elapsed_s;

    free(buffer);
    return write_speed_kbps;
}

/**
 * Generic File System Write Speed Test - Multiple Iterations
 */
static void test_filesystem_write_speed(const char *fs_name, const char *file_path, test_result_t *result)
{
    ESP_LOGI(TAG, "=== PERF-03: %s Write Speed Test (x%d) ===", fs_name, TEST_ITERATIONS);

    result->count = 0;

    for (int i = 0; i < TEST_ITERATIONS; i++) {
        ESP_LOGI(TAG, "Iteration %d/%d...", i + 1, TEST_ITERATIONS);

        double speed = test_filesystem_write_speed_single(file_path);
        if (speed > 0) {
            add_test_result(result, speed);
        }

        // Clean up file for next iteration
        unlink(file_path);
        vTaskDelay(pdMS_TO_TICKS(200));
    }

    calculate_statistics(result);
    ESP_LOGI(TAG, "%s Write Test Completed", fs_name);
}

/**
 * Generic File System Read Speed Test - Single Run
 */
static double test_filesystem_read_speed_single(const char *file_path)
{
    // Allocate buffer
    uint8_t *buffer = malloc(BUFFER_SIZE);
    if (buffer == NULL) {
        ESP_LOGE(TAG, "Failed to allocate buffer");
        return 0;
    }

    // Check if file exists
    struct stat st;
    if (stat(file_path, &st) != 0) {
        ESP_LOGE(TAG, "File does not exist");
        free(buffer);
        return 0;
    }

    // Open file for reading
    FILE *f = fopen(file_path, "rb");
    if (f == NULL) {
        ESP_LOGE(TAG, "Failed to open file for reading");
        free(buffer);
        return 0;
    }

    // Start timing
    int64_t start_time = esp_timer_get_time();

    // Read file in chunks
    size_t total_read = 0;
    size_t bytes_read;

    while ((bytes_read = fread(buffer, 1, BUFFER_SIZE, f)) > 0) {
        total_read += bytes_read;
    }

    // Close file
    fclose(f);

    // End timing
    int64_t end_time = esp_timer_get_time();
    double elapsed_s = (end_time - start_time) / 1000000.0;

    // Calculate read speed
    double read_speed_kbps = (total_read / 1024.0) / elapsed_s;

    free(buffer);
    return read_speed_kbps;
}

/**
 * Generic File System Read Speed Test - Multiple Iterations
 */
static void test_filesystem_read_speed(const char *fs_name, const char *file_path, test_result_t *result)
{
    ESP_LOGI(TAG, "=== PERF-04: %s Read Speed Test (x%d) ===", fs_name, TEST_ITERATIONS);

    result->count = 0;

    // Create test file first
    double write_speed = test_filesystem_write_speed_single(file_path);
    if (write_speed == 0) {
        ESP_LOGE(TAG, "Failed to create test file for read test");
        return;
    }

    for (int i = 0; i < TEST_ITERATIONS; i++) {
        ESP_LOGI(TAG, "Iteration %d/%d...", i + 1, TEST_ITERATIONS);

        double speed = test_filesystem_read_speed_single(file_path);
        if (speed > 0) {
            add_test_result(result, speed);
        }

        vTaskDelay(pdMS_TO_TICKS(200));
    }

    // Clean up test file
    unlink(file_path);

    calculate_statistics(result);
    ESP_LOGI(TAG, "%s Read Test Completed", fs_name);
}

/**
 * PERF-05: NVS Write Speed Test - Single Run
 */
static double test_nvs_write_speed_single(void)
{
    nvs_handle_t nvs_handle;
    esp_err_t ret = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS handle (%s)", esp_err_to_name(ret));
        return 0;
    }

    // Start timing
    int64_t start_time = esp_timer_get_time();

    // Write key-value pairs
    char key[16];
    uint32_t value;

    for (int i = 0; i < NVS_TEST_COUNT; i++) {
        snprintf(key, sizeof(key), "key_%d", i);
        value = i * 12345;
        nvs_set_u32(nvs_handle, key, value);
    }

    // Commit changes
    nvs_commit(nvs_handle);

    // End timing
    int64_t end_time = esp_timer_get_time();
    double elapsed_ms = (end_time - start_time) / 1000.0;

    nvs_close(nvs_handle);
    return elapsed_ms;
}

/**
 * NVS Write Speed Test - Multiple Iterations
 */
static void test_nvs_write_speed(test_result_t *result)
{
    ESP_LOGI(TAG, "=== PERF-05: NVS Write Speed Test (x%d) ===", TEST_ITERATIONS);

    result->count = 0;

    for (int i = 0; i < TEST_ITERATIONS; i++) {
        ESP_LOGI(TAG, "Iteration %d/%d...", i + 1, TEST_ITERATIONS);

        // Clear NVS before each test
        nvs_handle_t nvs_handle;
        if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs_handle) == ESP_OK) {
            nvs_erase_all(nvs_handle);
            nvs_commit(nvs_handle);
            nvs_close(nvs_handle);
        }

        double time_ms = test_nvs_write_speed_single();
        if (time_ms > 0) {
            add_test_result(result, time_ms);
        }

        vTaskDelay(pdMS_TO_TICKS(200));
    }

    calculate_statistics(result);
    ESP_LOGI(TAG, "NVS Write Test Completed");
}

/**
 * NVS Read Speed Test - Single Run
 */
static double test_nvs_read_speed_single(void)
{
    nvs_handle_t nvs_handle;
    esp_err_t ret = nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS handle (%s)", esp_err_to_name(ret));
        return 0;
    }

    // Start timing
    int64_t start_time = esp_timer_get_time();

    // Read key-value pairs
    char key[16];
    uint32_t value;

    for (int i = 0; i < NVS_TEST_COUNT; i++) {
        snprintf(key, sizeof(key), "key_%d", i);
        nvs_get_u32(nvs_handle, key, &value);
    }

    // End timing
    int64_t end_time = esp_timer_get_time();
    double elapsed_ms = (end_time - start_time) / 1000.0;

    nvs_close(nvs_handle);
    return elapsed_ms;
}

/**
 * NVS Read Speed Test - Multiple Iterations
 */
static void test_nvs_read_speed(test_result_t *result)
{
    ESP_LOGI(TAG, "=== NVS Read Speed Test (x%d) ===", TEST_ITERATIONS);

    result->count = 0;

    // Write data once for reading
    test_nvs_write_speed_single();

    for (int i = 0; i < TEST_ITERATIONS; i++) {
        ESP_LOGI(TAG, "Iteration %d/%d...", i + 1, TEST_ITERATIONS);

        double time_ms = test_nvs_read_speed_single();
        if (time_ms > 0) {
            add_test_result(result, time_ms);
        }

        vTaskDelay(pdMS_TO_TICKS(200));
    }

    calculate_statistics(result);
    ESP_LOGI(TAG, "NVS Read Test Completed");
}

/**
 * Print all test results in a formatted table
 */
static void print_all_results(void)
{
    ESP_LOGI(TAG, "\n");
    ESP_LOGI(TAG, "========================================================================");
    ESP_LOGI(TAG, "                    PERFORMANCE TEST RESULTS SUMMARY                    ");
    ESP_LOGI(TAG, "========================================================================");
    ESP_LOGI(TAG, "Device MAC Address: %s", g_mac_address);
    ESP_LOGI(TAG, "ESP-IDF Version: %s", g_idf_version);
    ESP_LOGI(TAG, "Test Start Time: %s", g_test_start_time);
    ESP_LOGI(TAG, "System Boot Time: %.3f seconds", g_boot_time_ms / 1000.0);
    ESP_LOGI(TAG, "------------------------------------------------------------------------");
    ESP_LOGI(TAG, "Test Iterations: %d per test", TEST_ITERATIONS);
    ESP_LOGI(TAG, "File Size: %d MB, Buffer Size: %d KB", TEST_FILE_SIZE_MB, BUFFER_SIZE / 1024);
    ESP_LOGI(TAG, "NVS Test: %d key-value pairs", NVS_TEST_COUNT);
    ESP_LOGI(TAG, "------------------------------------------------------------------------");

    // SPIFFS Results
    ESP_LOGI(TAG, "\n[SPIFFS Performance]");
    if (g_test_results.spiffs_write_speed.valid) {
        ESP_LOGI(TAG, "  Write Speed:");
        ESP_LOGI(TAG, "    Min:     %.2f KB/s", g_test_results.spiffs_write_speed.min);
        ESP_LOGI(TAG, "    Max:     %.2f KB/s", g_test_results.spiffs_write_speed.max);
        ESP_LOGI(TAG, "    Average: %.2f KB/s", g_test_results.spiffs_write_speed.avg);
    } else {
        ESP_LOGI(TAG, "  Write Speed: NOT TESTED");
    }

    if (g_test_results.spiffs_read_speed.valid) {
        ESP_LOGI(TAG, "  Read Speed:");
        ESP_LOGI(TAG, "    Min:     %.2f KB/s", g_test_results.spiffs_read_speed.min);
        ESP_LOGI(TAG, "    Max:     %.2f KB/s", g_test_results.spiffs_read_speed.max);
        ESP_LOGI(TAG, "    Average: %.2f KB/s", g_test_results.spiffs_read_speed.avg);
    } else {
        ESP_LOGI(TAG, "  Read Speed: NOT TESTED");
    }

    // FATFS Results
    ESP_LOGI(TAG, "\n[FATFS Performance]");
    if (g_test_results.fatfs_write_speed.valid) {
        ESP_LOGI(TAG, "  Write Speed:");
        ESP_LOGI(TAG, "    Min:     %.2f KB/s", g_test_results.fatfs_write_speed.min);
        ESP_LOGI(TAG, "    Max:     %.2f KB/s", g_test_results.fatfs_write_speed.max);
        ESP_LOGI(TAG, "    Average: %.2f KB/s", g_test_results.fatfs_write_speed.avg);
    } else {
        ESP_LOGI(TAG, "  Write Speed: NOT TESTED");
    }

    if (g_test_results.fatfs_read_speed.valid) {
        ESP_LOGI(TAG, "  Read Speed:");
        ESP_LOGI(TAG, "    Min:     %.2f KB/s", g_test_results.fatfs_read_speed.min);
        ESP_LOGI(TAG, "    Max:     %.2f KB/s", g_test_results.fatfs_read_speed.max);
        ESP_LOGI(TAG, "    Average: %.2f KB/s", g_test_results.fatfs_read_speed.avg);
    } else {
        ESP_LOGI(TAG, "  Read Speed: NOT TESTED");
    }

    // NVS Results
    ESP_LOGI(TAG, "\n[NVS Performance]");
    if (g_test_results.nvs_write_time.valid) {
        ESP_LOGI(TAG, "  Write Time (100 keys):");
        ESP_LOGI(TAG, "    Min:     %.2f ms", g_test_results.nvs_write_time.min);
        ESP_LOGI(TAG, "    Max:     %.2f ms", g_test_results.nvs_write_time.max);
        ESP_LOGI(TAG, "    Average: %.2f ms", g_test_results.nvs_write_time.avg);
        ESP_LOGI(TAG, "    Avg per key: %.3f ms", g_test_results.nvs_write_time.avg / NVS_TEST_COUNT);
    } else {
        ESP_LOGI(TAG, "  Write Time: NOT TESTED");
    }

    if (g_test_results.nvs_read_time.valid) {
        ESP_LOGI(TAG, "  Read Time (100 keys):");
        ESP_LOGI(TAG, "    Min:     %.2f ms", g_test_results.nvs_read_time.min);
        ESP_LOGI(TAG, "    Max:     %.2f ms", g_test_results.nvs_read_time.max);
        ESP_LOGI(TAG, "    Average: %.2f ms", g_test_results.nvs_read_time.avg);
        ESP_LOGI(TAG, "    Avg per key: %.3f ms", g_test_results.nvs_read_time.avg / NVS_TEST_COUNT);
    } else {
        ESP_LOGI(TAG, "  Read Time: NOT TESTED");
    }

    ESP_LOGI(TAG, "\n========================================================================");
    ESP_LOGI(TAG, "                         TEST COMPLETED                                 ");
    ESP_LOGI(TAG, "========================================================================\n");
}

/**
 * Cleanup: Remove test file
 */
static void cleanup_test_file(const char *file_path)
{
    if (unlink(file_path) == 0) {
        ESP_LOGI(TAG, "Test file %s deleted", file_path);
    }
}

/**
 * Cleanup NVS test data
 */
static void cleanup_nvs(void)
{
    ESP_LOGI(TAG, "Cleaning up NVS test data...");
    nvs_handle_t nvs_handle;
    esp_err_t ret = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (ret == ESP_OK) {
        nvs_erase_all(nvs_handle);
        nvs_commit(nvs_handle);
        nvs_close(nvs_handle);
        ESP_LOGI(TAG, "NVS test data cleaned");
    }
}

void app_main(void)
{
    // Capture system boot time
    g_boot_time_ms = esp_timer_get_time() / 1000;

    // Get MAC address
    uint8_t mac[6];
    esp_efuse_mac_get_default(mac);
    snprintf(g_mac_address, sizeof(g_mac_address), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    // Get IDF version
    snprintf(g_idf_version, sizeof(g_idf_version), "%s", esp_get_idf_version());

    // Get current time
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    strftime(g_test_start_time, sizeof(g_test_start_time), "%Y-%m-%d %H:%M:%S", &timeinfo);

    ESP_LOGI(TAG, "========================================================================");
    ESP_LOGI(TAG, "           File System Performance Test Suite");
    ESP_LOGI(TAG, "           ESP-IDF Version: %s", g_idf_version);
    ESP_LOGI(TAG, "           Device MAC: %s", g_mac_address);
    ESP_LOGI(TAG, "========================================================================");
    ESP_LOGI(TAG, "Test Configuration:");
    ESP_LOGI(TAG, "  - Each test runs %d iterations", TEST_ITERATIONS);
    ESP_LOGI(TAG, "  - File size: %d MB", TEST_FILE_SIZE_MB);
    ESP_LOGI(TAG, "  - Buffer size: %d KB", BUFFER_SIZE / 1024);
    ESP_LOGI(TAG, "  - NVS test: %d key-value pairs", NVS_TEST_COUNT);
    ESP_LOGI(TAG, "========================================================================\n");

    vTaskDelay(pdMS_TO_TICKS(1000));

    // ========== SPIFFS Tests ==========
    ESP_LOGI(TAG, "\n******** SPIFFS Performance Tests ********");
    if (init_spiffs() == ESP_OK) {
        cleanup_test_file(SPIFFS_TEST_FILE);
        vTaskDelay(pdMS_TO_TICKS(500));

        // PERF-03: SPIFFS Write Speed
        test_filesystem_write_speed("SPIFFS", SPIFFS_TEST_FILE, &g_test_results.spiffs_write_speed);
        vTaskDelay(pdMS_TO_TICKS(1000));

        // PERF-04: SPIFFS Read Speed
        test_filesystem_read_speed("SPIFFS", SPIFFS_TEST_FILE, &g_test_results.spiffs_read_speed);
        vTaskDelay(pdMS_TO_TICKS(1000));

        cleanup_test_file(SPIFFS_TEST_FILE);
        esp_vfs_spiffs_unregister("spiffs");
        ESP_LOGI(TAG, "SPIFFS tests completed\n");
    } else {
        ESP_LOGE(TAG, "SPIFFS tests skipped due to initialization failure\n");
    }

    vTaskDelay(pdMS_TO_TICKS(2000));

    // ========== FATFS Tests ==========
    ESP_LOGI(TAG, "\n******** FATFS Performance Tests ********");
    if (init_fatfs() == ESP_OK) {
        cleanup_test_file(FATFS_TEST_FILE);
        vTaskDelay(pdMS_TO_TICKS(500));

        // PERF-03: FATFS Write Speed
        test_filesystem_write_speed("FATFS", FATFS_TEST_FILE, &g_test_results.fatfs_write_speed);
        vTaskDelay(pdMS_TO_TICKS(1000));

        // PERF-04: FATFS Read Speed
        test_filesystem_read_speed("FATFS", FATFS_TEST_FILE, &g_test_results.fatfs_read_speed);
        vTaskDelay(pdMS_TO_TICKS(1000));

        cleanup_test_file(FATFS_TEST_FILE);
        esp_vfs_fat_spiflash_unmount_rw_wl(FATFS_MOUNT_POINT, s_wl_handle);
        ESP_LOGI(TAG, "FATFS tests completed\n");
    } else {
        ESP_LOGE(TAG, "FATFS tests skipped due to initialization failure\n");
    }

    vTaskDelay(pdMS_TO_TICKS(2000));

    // ========== NVS Tests ==========
    ESP_LOGI(TAG, "\n******** NVS Performance Tests ********");
    if (init_nvs() == ESP_OK) {
        cleanup_nvs();
        vTaskDelay(pdMS_TO_TICKS(500));

        // PERF-05: NVS Write Speed
        test_nvs_write_speed(&g_test_results.nvs_write_time);
        vTaskDelay(pdMS_TO_TICKS(1000));

        // NVS Read Speed
        test_nvs_read_speed(&g_test_results.nvs_read_time);
        vTaskDelay(pdMS_TO_TICKS(1000));

        cleanup_nvs();
        ESP_LOGI(TAG, "NVS tests completed\n");
    } else {
        ESP_LOGE(TAG, "NVS tests skipped due to initialization failure\n");
    }

    vTaskDelay(pdMS_TO_TICKS(1000));

    // ========== Print All Results ==========
    print_all_results();
}
