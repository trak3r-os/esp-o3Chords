#include "../framework.h"
#include "drivers/storage.h"
#include "app/config_codec.h"
#include "nvs.h"
#include "nvs_flash.h"

static void test_missing_is_distinct_and_defaults_can_save() {
  nvs_stub::clear();
  drivers::Storage storage;
  ASSERT_TRUE(storage.begin());
  auto loaded = storage.load_config();
  ASSERT_EQ(loaded.status, app::contract::LoadStatus::Missing);
  ASSERT_EQ(storage.save_config(loaded.config).status, app::contract::SaveStatus::Saved);
}

static void test_future_blob_is_unsupported_and_byte_identical_after_edit() {
  nvs_stub::clear();
  app::contract::Config original{};
  uint8_t blob[128]{}; size_t size = 0;
  ASSERT_TRUE(app::config::encode(original, blob, sizeof(blob), size));
  blob[4] = 9; blob[5] = 0;  // valid envelope, future version
  const std::vector<uint8_t> before(blob, blob + size);
  nvs_stub::blobs["settings_v2"] = before;

  drivers::Storage storage;
  ASSERT_TRUE(storage.begin());
  auto loaded = storage.load_config();
  ASSERT_EQ(loaded.status, app::contract::LoadStatus::Unsupported);
  auto edited = loaded.config;
  edited.velocity = 110;
  ASSERT_EQ(storage.save_config(edited).status, app::contract::SaveStatus::Unsupported);
  ASSERT_TRUE(nvs_stub::blobs["settings_v2"] == before);
}

static void test_read_error_is_not_missing_and_blocks_save() {
  nvs_stub::clear();
  nvs_stub::blobs["settings_v2"] = {1, 2, 3, 4};
  nvs_stub::query_error = ESP_FAIL;
  drivers::Storage storage;
  ASSERT_TRUE(storage.begin());
  ASSERT_EQ(storage.load_config().status, app::contract::LoadStatus::IOError);
  ASSERT_EQ(storage.save_config(app::contract::Config{}).status, app::contract::SaveStatus::Unsupported);
}

static uint32_t crc32_of(const uint8_t* data, size_t size) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < size; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

// What the previous firmware left in flash: v5 kept v4's layout up to byte 118.
static std::vector<uint8_t> v4_blob(const app::contract::Config& config, uint8_t preset) {
  uint8_t v5[128]{}; size_t size = 0;
  if (!app::config::encode(config, v5, sizeof(v5), size)) return {};
  std::vector<uint8_t> blob(v5, v5 + 119);
  blob[4] = 4; blob[5] = 0; blob[6] = 124; blob[7] = 0;
  blob.push_back(preset);
  const uint32_t crc = crc32_of(blob.data(), blob.size());
  for (int shift = 0; shift < 32; shift += 8) blob.push_back(static_cast<uint8_t>(crc >> shift));
  return blob;
}

static void test_a_v4_unit_keeps_its_settings_through_the_update() {
  nvs_stub::clear();
  app::contract::Config old{}; old.velocity = 77; old.roll_ms = 21;
  const auto before = v4_blob(old, 6);  // v4's Bend
  ASSERT_EQ(before.size(), size_t{124});
  nvs_stub::blobs["settings_v2"] = before;
  {
    drivers::Storage storage;
    ASSERT_TRUE(storage.begin());
    auto loaded = storage.load_config();
    ASSERT_EQ(loaded.status, app::contract::LoadStatus::Migrated);
    ASSERT_EQ(loaded.config.velocity, 77);
    ASSERT_EQ(loaded.config.active_preset, app::PresetId::kBend);
    // Reading alone changes nothing: going back to the old firmware still works.
    ASSERT_TRUE(nvs_stub::blobs["settings_v2"] == before);
    ASSERT_EQ(storage.save_config(loaded.config).status, app::contract::SaveStatus::Saved);
  }
  drivers::Storage next_boot;
  ASSERT_TRUE(next_boot.begin());
  auto reloaded = next_boot.load_config();
  ASSERT_EQ(reloaded.status, app::contract::LoadStatus::Valid);
  ASSERT_EQ(reloaded.config.velocity, 77);
  ASSERT_EQ(reloaded.config.roll_ms, 21);
  ASSERT_EQ(reloaded.config.active_preset, app::PresetId::kBend);
}

static void test_a_failed_write_keeps_the_old_settings_and_can_be_retried() {
  nvs_stub::clear();
  drivers::Storage storage;
  ASSERT_TRUE(storage.begin());
  app::contract::Config config = storage.load_config().config;
  config.velocity = 90;
  ASSERT_EQ(storage.save_config(config).status, app::contract::SaveStatus::Saved);
  config.velocity = 50;
  nvs_stub::set_error = ESP_FAIL;
  ASSERT_EQ(storage.save_config(config).status, app::contract::SaveStatus::IOError);
  ASSERT_EQ(storage.load_config().config.velocity, 90);
  nvs_stub::set_error = ESP_OK;
  ASSERT_EQ(storage.save_config(config).status, app::contract::SaveStatus::Saved);
  ASSERT_EQ(storage.load_config().config.velocity, 50);
}

static void test_an_unusable_partition_is_reported_and_reset_brings_it_back() {
  nvs_stub::clear();
  nvs_flash_stub::erased = false;
  nvs_flash_stub::init_error = ESP_ERR_NVS_NO_FREE_PAGES;
  drivers::Storage storage;
  ASSERT_FALSE(storage.begin());
  // Never erased on its own, and the System screen can say NO SAVE.
  ASSERT_FALSE(nvs_flash_stub::erased);
  ASSERT_TRUE(storage.writes_blocked());
  ASSERT_TRUE(storage.allow_overwrite());
  ASSERT_TRUE(nvs_flash_stub::erased);
  ASSERT_FALSE(storage.writes_blocked());
  ASSERT_EQ(storage.save_config(app::contract::Config{}).status, app::contract::SaveStatus::Saved);
}

int main() {
  TEST_SUITE("Storage safety");
  RUN_TEST(test_missing_is_distinct_and_defaults_can_save);
  RUN_TEST(test_future_blob_is_unsupported_and_byte_identical_after_edit);
  RUN_TEST(test_read_error_is_not_missing_and_blocks_save);
  RUN_TEST(test_a_v4_unit_keeps_its_settings_through_the_update);
  RUN_TEST(test_a_failed_write_keeps_the_old_settings_and_can_be_retried);
  RUN_TEST(test_an_unusable_partition_is_reported_and_reset_brings_it_back);
  test_print_result();
  return g_fail ? 1 : 0;
}
