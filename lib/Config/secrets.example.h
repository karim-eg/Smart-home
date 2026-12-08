// Copy this file to lib/Config/secrets.h (git-ignored) and fill it in.
// Nothing here is committed; keep it that way.

const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

// Admin login for the ad blocker, firmware upload and every other write.
// Generate the two lines below with:  python3 tools/hash_password.py
const char* ADMIN_PASSWORD_SALT = "pick-any-random-text";
const char* ADMIN_PASSWORD_HASH = "64-hex-characters-printed-by-the-script";
