#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <LovyanGFX.hpp>
#include <lgfx/v1/platforms/esp32s3/Panel_RGB.hpp>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>
#include <math.h>

// --- USER CONFIGURATION ---
const char* WIFI_SSID     = "YOUR_WIFI_NAME";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

// Default coordinates (e.g., Sioux Falls, SD - update to your location or GPS feed)
double myLat = 43.5446;
double myLon = -96.7311;

// --- DISPLAY PINOUT FOR HOSYOND / SUNTON 5" 800x480 ESP32-S3 ---
class LGFX : public lgfx::LGFX_Device {
  lgfx::Bus_RGB     _bus_instance;
  lgfx::Panel_RGB   _panel_instance;
  lgfx::Light_PWM   _light_instance;
  lgfx::Touch_GT911 _touch_instance;

public:
  LGFX(void) {
    {
      auto cfg = _panel_instance.config();
      cfg.memory_width  = 800;
      cfg.memory_height = 480;
      cfg.panel_width   = 800;
      cfg.panel_height  = 480;
      cfg.offset_x      = 0;
      cfg.offset_y      = 0;
      _panel_instance.config(cfg);
    }
    {
      auto cfg = _bus_instance.config();
      cfg.panel = &_panel_instance;
      cfg.pin_d0  = GPIO_NUM_8;   // B0
      cfg.pin_d1  = GPIO_NUM_3;   // B1
      cfg.pin_d2  = GPIO_NUM_46;  // B2
      cfg.pin_d3  = GPIO_NUM_9;   // B3
      cfg.pin_d4  = GPIO_NUM_1;   // B4
      cfg.pin_d5  = GPIO_NUM_5;   // G0
      cfg.pin_d6  = GPIO_NUM_6;   // G1
      cfg.pin_d7  = GPIO_NUM_7;   // G2
      cfg.pin_d8  = GPIO_NUM_15;  // G3
      cfg.pin_d9  = GPIO_NUM_16;  // G4
      cfg.pin_d10 = GPIO_NUM_4;   // G5
      cfg.pin_d11 = GPIO_NUM_45;  // R0
      cfg.pin_d12 = GPIO_NUM_48;  // R1
      cfg.pin_d13 = GPIO_NUM_47;  // R2
      cfg.pin_d14 = GPIO_NUM_21;  // R3
      cfg.pin_d15 = GPIO_NUM_14;  // R4

      cfg.pin_henable = GPIO_NUM_40;
      cfg.pin_vsync   = GPIO_NUM_41;
      cfg.pin_hsync   = GPIO_NUM_39;
      cfg.pin_pclk    = GPIO_NUM_42;
      cfg.freq_write  = 14000000;

      cfg.hsync_polarity    = 0;
      cfg.hsync_front_porch = 8;
      cfg.hsync_pulse_width = 4;
      cfg.hsync_back_porch  = 8;
      cfg.vsync_polarity    = 0;
      cfg.vsync_front_porch = 8;
      cfg.vsync_pulse_width = 4;
      cfg.vsync_back_porch  = 8;
      cfg.pclk_active_neg   = 1;
      _bus_instance.config(cfg);
    }
    _panel_instance.setBus(&_bus_instance);

    {
      auto cfg = _light_instance.config();
      cfg.pin_bl = GPIO_NUM_2;
      _light_instance.config(cfg);
    }
    _panel_instance.light(&_light_instance);

    {
      auto cfg = _touch_instance.config();
      cfg.x_min      = 0;
      cfg.x_max      = 799;
      cfg.y_min      = 0;
      cfg.y_max      = 479;
      cfg.pin_int    = GPIO_NUM_18;
      cfg.bus_shared = false;
      cfg.offset_rotation = 0;
      cfg.i2c_port   = I2C_NUM_1;
      cfg.pin_sda    = GPIO_NUM_19;
      cfg.pin_scl    = GPIO_NUM_20;
      cfg.pin_rst    = GPIO_NUM_38;
      cfg.freq       = 400000;
      _touch_instance.config(cfg);
    }
    _panel_instance.setTouch(&_touch_instance);
    setPanel(&_panel_instance);
  }
};

LGFX lcd;

// --- HAVERSINE DISTANCE (MILES) ---
double calcDistanceMiles(double lat1, double lon1, double lat2, double lon2) {
  const double R = 3958.8; // Earth radius in miles
  double dLat = radians(lat2 - lat1);
  double dLon = radians(lon2 - lon1);
  double a = sin(dLat / 2) * sin(dLat / 2) +
             cos(radians(lat1)) * cos(radians(lat2)) *
             sin(dLon / 2) * sin(dLon / 2);
  double c = 2 * atan2(sqrt(a), sqrt(1 - a));
  return R * c;
}

void drawUI(float tempF, float windMph, String alertTitle, String alertArea, double stormDistMiles) {
  lcd.fillScreen(TFT_BLACK);

  // Header Bar
  lcd.fillRect(0, 0, 800, 55, TFT_NAVY);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextSize(3);
  lcd.setCursor(20, 15);
  lcd.print("STORM CHASER HUD // ESP32-S3");

  // Left Card: Temp & Wind
  lcd.drawRoundRect(20, 75, 360, 180, 12, TFT_CYAN);
  lcd.setTextColor(TFT_CYAN);
  lcd.setTextSize(2);
  lcd.setCursor(40, 90);
  lcd.print("AMBIENT TEMP & WIND");

  lcd.setTextColor(TFT_WHITE);
  lcd.setTextSize(6);
  lcd.setCursor(40, 130);
  lcd.printf("%.1f F", tempF);

  lcd.setTextColor(TFT_LIGHTGREY);
  lcd.setTextSize(3);
  lcd.setCursor(40, 205);
  lcd.printf("Wind: %.1f mph", windMph);

  // Right Card: Nearest Storm / Warning Distance
  uint16_t distColor = (stormDistMiles >= 0 && stormDistMiles < 25.0) ? TFT_RED : TFT_ORANGE;
  lcd.drawRoundRect(410, 75, 370, 180, 12, distColor);
  lcd.setTextColor(distColor);
  lcd.setTextSize(2);
  lcd.setCursor(430, 90);
  lcd.print("NEAREST WARNING CELL");

  lcd.setTextColor(TFT_WHITE);
  lcd.setTextSize(5);
  lcd.setCursor(430, 140);
  if (stormDistMiles >= 0) {
    lcd.printf("%.1f mi", stormDistMiles);
  } else {
    lcd.print("CLEAR");
  }

  // Bottom Panel: Active NWS Warning Banner
  uint16_t bannerColor = (alertTitle != "NO ACTIVE WARNINGS") ? TFT_RED : TFT_DARKGREEN;
  lcd.fillRoundRect(20, 275, 760, 185, 12, bannerColor);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextSize(3);
  lcd.setCursor(40, 295);
  lcd.println(alertTitle);

  lcd.setTextSize(2);
  lcd.setCursor(40, 345);
  lcd.println(alertArea);
}

void fetchWeatherAndAlerts() {
  if (WiFi.status() != WL_CONNECTED) return;

  HTTPClient http;
  float tempF = 0.0;
  float windMph = 0.0;
  String alertTitle = "NO ACTIVE WARNINGS";
  String alertArea  = "Monitoring NWS feeds. Tap screen to refresh.";
  double nearestDist = -1.0;

  // 1. Fetch Temperature & Wind from Open-Meteo
  String meteoUrl = "https://open-meteo.com" + String(myLat, 4) +
                    "&longitude=" + String(myLon, 4) +
                    "&current=temperature_2m,wind_speed_10m&temperature_unit=fahrenheit&wind_speed_unit=mph";
  http.begin(meteoUrl);
  if (http.GET() == 200) {
    JsonDocument doc;
    deserializeJson(doc, http.getString());
    tempF = doc["current"]["temperature_2m"] | 0.0;
    windMph = doc["current"]["wind_speed_10m"] | 0.0;
  }
  http.end();

  // 2. Fetch Active NWS Warnings for Coordinates
  String nwsUrl = "https://weather.gov" + String(myLat, 4) + "," + String(myLon, 4);
  http.begin(nwsUrl);
  http.addHeader("User-Agent", "ESP32StormChaserHUD/1.0");
  if (http.GET() == 200) {
    JsonDocument doc;
    deserializeJson(doc, http.getString());
    JsonArray features = doc["features"].as<JsonArray>();
    if (features.size() > 0) {
      alertTitle = features[0]["properties"]["event"].as<String>();
      alertTitle.toUpperCase();
      alertArea = features[0]["properties"]["areaDesc"].as<String>();
      if (alertArea.length() > 60) alertArea = alertArea.substring(0, 57) + "...";

      // Estimate distance to first polygon vertex if geometry exists
      JsonArray coords = features[0]["geometry"]["coordinates"][0][0];
      if (!coords.isNull() && coords.size() >= 2) {
        double warnLon = coords[0];
        double warnLat = coords[1];
        nearestDist = calcDistanceMiles(myLat, myLon, warnLat, warnLon);
      } else {
        nearestDist = 0.0; // Warning covers current zone directly
      }
    }
  }
  http.end();

  drawUI(tempF, windMph, alertTitle, alertArea, nearestDist);
}

void setup() {
  Serial.begin(115200);
  lcd.init();
  lcd.setBrightness(220);
  lcd.fillScreen(TFT_BLACK);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextSize(3);
  lcd.setCursor(40, 200);
  lcd.print("Connecting to WiFi...");

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }

  fetchWeatherAndAlerts();
}

unsigned long lastUpdate = 0;

void loop() {
  uint16_t x, y;
  // Touch anywhere to force immediate refresh
  if (lcd.getTouch(&x, &y)) {
    lcd.fillRect(0, 0, 800, 55, TFT_DARKCYAN);
    fetchWeatherAndAlerts();
    delay(500);
  }

  // Auto-refresh every 60 seconds
  if (millis() - lastUpdate > 60000) {
    lastUpdate = millis();
    fetchWeatherAndAlerts();
  }
}
