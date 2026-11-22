# PlatformIO extra script: upload firmware.bin to the Deskbuddy web updater.
# Reads host and login from src/secrets.h so they are not part of platformio.ini.
import os
import re

Import("env")  # provided by PlatformIO


def read_secrets():
    path = os.path.join(env.subst("$PROJECT_SRC_DIR"), "secrets.h")
    values = {}
    if os.path.exists(path):
        with open(path, encoding="utf-8") as f:
            for name, value in re.findall(r'#define\s+(\w+)\s+"([^"]*)"', f.read()):
                values[name] = value
    return values


s = read_secrets()
host = os.environ.get("DESKBUDDY_HOST") or s.get("DESKBUDDY_HOST", "deskbuddy.local")
user = s.get("OTA_USER", "admin")
password = s.get("OTA_PASS", "")

env.Replace(UPLOADCMD='curl --fail -sS -u "%s:%s" -F "update=@$SOURCE" http://%s/update' % (user, password, host))
