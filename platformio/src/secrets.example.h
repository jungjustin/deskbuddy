// Copy this file to secrets.h and fill in your values.
// secrets.h is ignored by git.
#pragma once

#define DESKBUDDY_WIFI_SSID "YOUR_WIFI_SSID"
#define DESKBUDDY_WIFI_PASS "YOUR_WIFI_PASSWORD"

// login for the web firmware update (/update) - pick your own password
#define OTA_USER "admin"
#define OTA_PASS "change-me"

// IP or hostname of the Deskbuddy, used by `pio run -e ota -t upload`
#define DESKBUDDY_HOST "deskbuddy.local"
