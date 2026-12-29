#include "midi/usb_device_midi.h"
#include "engine/midi_clock.h"
#include "midi/midi_wire.h"
#include "esp_log.h"

#if __has_include("esp_mac.h")
#include "esp_mac.h"
#define HAVE_ESP_MAC 1
#else
#define HAVE_ESP_MAC 0
#endif

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if __has_include("tinyusb.h") && __has_include("class/midi/midi_device.h")
#define HAVE_TINYUSB 1
#include "tinyusb.h"
#include "class/midi/midi_device.h"
#else
#define HAVE_TINYUSB 0
#endif

static const char* TAG = "UsbDeviceMidi";

// USB device descriptor (ESP VID, custom PID)
static const tusb_desc_device_t device_descriptor = {
    .bLength = sizeof(device_descriptor),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00,
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x303A,      // Espressif VID
    .idProduct = 0x4002,     // Custom PID for MIDI
    .bcdDevice = 0x0100,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01};

// Interface indices
enum {
  ITF_NUM_MIDI = 0,
  ITF_NUM_MIDI_STREAMING,
  ITF_COUNT
};

// Endpoint numbers (EP IN has MSB set)
enum {
  EPNUM_MIDI_OUT = 0x01,
  EPNUM_MIDI_IN = 0x81
};

#define TUSB_DESCRIPTOR_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_MIDI_DESC_LEN)

static const char kLangDescriptor[] = {0x09, 0x04};  // English

// Serial number is filled from the WiFi/BT MAC address at begin() time.
// Format: 12 hex chars (e.g. "AABBCCDDEEFF") + NUL.
static char g_serial_str[13] = "000000000000";

static const char* string_desc[] = {
    kLangDescriptor,
    "Espressif",        // Manufacturer
    "o3Chords",         // Product
    g_serial_str,       // Serial number — populated from MAC in begin()
    "o3Chords MIDI",    // MIDI interface name
};

static const uint8_t midi_cfg_descriptor[] = {
    // Config number, interface count, string index, total length, attribute, power (mA)
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, TUSB_DESCRIPTOR_TOTAL_LEN, 0, 100),
    // Interface number, string index, EP Out & In address, EP size
    TUD_MIDI_DESCRIPTOR(ITF_NUM_MIDI, 4, EPNUM_MIDI_OUT, EPNUM_MIDI_IN, 64),
};

namespace midi {

UsbDeviceMidi::UsbDeviceMidi(Router& router) : router_(router) {
  router_.register_sink(this);
}

bool UsbDeviceMidi::begin() {
  if (!enabled_) {
    ESP_LOGI(TAG, "USB Device MIDI disabled, skipping initialization");
    return true;
  }

#if !HAVE_TINYUSB
  ESP_LOGW(TAG, "TinyUSB component not found in this build; USB Device MIDI disabled");
  initialized_ = false;
  connected_ = false;
  return false;
#endif

  if (initialized_) {
    ESP_LOGW(TAG, "USB Device MIDI already initialized");
    return true;
  }

  ESP_LOGI(TAG, "Initializing USB Device MIDI...");

  // Populate serial number from the chip's default MAC address so each
  // device presents a unique USB serial number instead of "123456".
#if HAVE_ESP_MAC
  {
    uint8_t mac[6] = {};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
      snprintf(g_serial_str, sizeof(g_serial_str),
               "%02X%02X%02X%02X%02X%02X",
               mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
      ESP_LOGI(TAG, "USB serial: %s", g_serial_str);
    }
  }
#endif

  tinyusb_config_t tusb_cfg = {
      .port = TINYUSB_PORT_FULL_SPEED_0,
      .phy = {
          .skip_setup = false,
          .self_powered = false,
          .vbus_monitor_io = -1,
      },
      .task = {
          .size = 4096,
          .priority = 5,
          .xCoreID = 0,  // Pin TinyUSB task to core 0 to satisfy IDF check
      },
      .descriptor = {
          .device = &device_descriptor,
          .qualifier = nullptr,
          .string = string_desc,
          .string_count = static_cast<int>(sizeof(string_desc) / sizeof(string_desc[0])),
          .full_speed_config = midi_cfg_descriptor,
          .high_speed_config = nullptr,
      },
      .event_cb = nullptr,
      .event_arg = nullptr,
  };

  esp_err_t err = tinyusb_driver_install(&tusb_cfg);
  if (err == ESP_ERR_INVALID_STATE) {
    ESP_LOGW(TAG, "TinyUSB already installed, continuing");
  } else if (err != ESP_OK) {
    ESP_LOGE(TAG, "TinyUSB driver install failed: %s", esp_err_to_name(err));
    return false;
  }

  initialized_ = true;
  connected_ = tud_midi_mounted();
  ESP_LOGI(TAG, "USB Device MIDI initialized");

  return true;
}

void UsbDeviceMidi::loop() {
#if !HAVE_TINYUSB
  (void)enabled_;
  return;
#else
  if (!enabled_ || !initialized_) {
    return;
  }

  bool mounted = tud_midi_mounted();
  if (mounted != connected_) {
    connected_ = mounted;
    ESP_LOGI(TAG, "USB Device MIDI %s", mounted ? "connected" : "disconnected");
  }

  service_recovery();

  uint8_t packet[4];
  while (tud_midi_available()) {
    if (!tud_midi_packet_read(packet)) break;
    if (!midi_clock_) continue;
    uint8_t realtime[3];
    const size_t count = usb_realtime(packet, realtime);
    for (size_t i = 0; i < count; ++i) midi_clock_->feed_byte(realtime[i], engine::ClockSource::kUsb);
  }
#endif
}

app::contract::TransportState UsbDeviceMidi::transport_state() const {
  if (!enabled_) return app::contract::TransportState::Disabled;
  return RecoveringSink::transport_state();
}

void UsbDeviceMidi::enable(bool enabled) {
  // Settings are re-applied on every edit; only a change matters.
  if (enabled == enabled_) return;
  if (!enabled) {
    silence_peer();
    // Sixteen channels are more than the endpoint takes at once.
    for (int i = 0; i < 20 && transport_state() == app::contract::TransportState::Recovering; ++i) {
      vTaskDelay(pdMS_TO_TICKS(2));
      service_recovery();
    }
  }
  enabled_ = enabled;
  ESP_LOGI(TAG, "USB Device MIDI %s", enabled ? "enabled" : "disabled");
}

bool UsbDeviceMidi::link_ready() const {
#if HAVE_TINYUSB
  return enabled_ && initialized_ && tud_midi_mounted();
#else
  return false;
#endif
}

bool UsbDeviceMidi::write_message(const uint8_t* message, size_t size) {
#if HAVE_TINYUSB
  // For channel messages the Code Index Number is the status nibble.
  const uint8_t packet[4] = {static_cast<uint8_t>(message[0] >> 4), message[0], message[1],
                             size > 2 ? message[2] : uint8_t{0}};
  return tud_midi_packet_write(packet);
#else
  (void)message;
  (void)size;
  return false;
#endif
}

}  // namespace midi
