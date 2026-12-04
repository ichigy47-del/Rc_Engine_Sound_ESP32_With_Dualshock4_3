"""RC Engine Sound & Light Controller - configurator

Start it with "Start Configurator.bat" in the project folder. It uses the Python which is included in PlatformIO.
Only the edited lines in the project files are changed. The previous version of each file is kept in "backups".
"""

import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

import serial
from serial.tools import list_ports

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(ROOT, "src")
SOUNDS = os.path.join(SRC, "vehicles", "sounds")
PORT = 8090

SETTING_FILES = {
    "3_ESC.h": "Motor & battery",
    "4_Transmission.h": "Transmission",
    "5_Shaker.h": "Shaker motor",
    "6_Lights.h": "Lights",
    "8_Sound.h": "Sound",
    "9_Dashboard.h": "Dashboard",
    "10_Trailer.h": "Trailer",
    "0_generalSettings.h": "Board & Wi-Fi",
}
# Lists in which only one line may be active: file, text above the list, names which are part of it
CHOICES = {
    "profile": ("2_Remote.h", "remote configuration profile you have", None),
    "protocol": ("2_Remote.h", "receiver communication mode", ("SBUS_COMMUNICATION", "IBUS_COMMUNICATION", "SUMD_COMMUNICATION", "PPM_COMMUNICATION")),
    "servos": ("7_Servos.h", "Select the vehicle configuration", None),
}
NOT_WITH_BLUETOOTH = {"TRACKED_MODE", "EXCAVATOR_MODE", "LOADER_MODE", "CRANE_MODE", "AIRPLANE_MODE"}
# Not shown, because they would stop the car or this tool from working
HIDDEN = {"ERASE_EEPROM_ON_BOOT", "CORE_DEBUG", "WEMOS_D1_MINI_ESP32", "eeprom_id", "numberOfVolumeSteps"}
SWITCH_FOR_SOUND = {"rev": "REV_SOUND", "jakeBrake": "JAKE_BRAKE_SOUND"}

DEFINE = re.compile(r"^(\s*)(//\s*)?#define\s+(\w+)(?:\s+(-?\d[\d.]*|PAD_\w+|NONE))?\s*(?://\s*(.*))?$")
VARIABLE = re.compile(r"^\s*(?:(?:const|volatile|static)\s+)*(?:u?int(?:8|16|32)?(?:_t)?|bool|boolean|float)\s+(?:const\s+)?(\w+)\s*=\s*(-?\d[\d.]*|true|false)\s*;\s*(?://\s*(.*))?$")
REVERSED = re.compile(r"^\s*(true|false)\s*,?\s*//\s*CH(\d+)\s*$")
VEHICLE = re.compile(r'^\s*(//\s*)?#include\s+"vehicles/([^"]+)"\s*(?://\s*(.*))?$')
SOUND = re.compile(r'^\s*(//\s*)?#include\s+"sounds/([^"]+)"')
VALUE = re.compile(r"-?\d+(\.\d+)?|true|false|NONE|PAD_[A-Z0-9]+")

edit_lock = threading.RLock()
build_lock = threading.Lock()


# Project files -------------------------------------------------------------------------------------------------------


def read_lines(name):
    """Lines without line endings. The line ending of the file is kept by write_lines()"""
    with open(os.path.join(SRC, name), encoding="utf-8", newline="") as f:
        return f.read().replace("\r\n", "\n").split("\n")


def write_lines(name, lines, base=SRC):
    path = os.path.join(base, name)
    with open(path, encoding="utf-8", newline="") as f:
        old = f.read()
    new = "\n".join(lines)
    if "\r\n" in old:
        new = new.replace("\n", "\r\n")
    if new == old:
        return
    backups = os.path.join(ROOT, "backups")
    os.makedirs(backups, exist_ok=True)
    shutil.copy2(path, os.path.join(backups, time.strftime("%Y%m%d-%H%M%S ") + os.path.basename(name)))
    with open(path + ".tmp", "w", encoding="utf-8", newline="") as f:
        f.write(new)
    os.replace(path + ".tmp", path)


def set_active(line, active):
    """Adds or removes the // in front of a line"""
    commented = re.match(r"^\s*//", line)
    if active and commented:
        return re.sub(r"^(\s*)//\s*", r"\1", line)
    if not active and not commented:
        return re.sub(r"^(\s*)", r"\1// ", line, count=1)
    return line


def set_value(line, value):
    if not VALUE.fullmatch(value):
        raise ValueError("Invalid value: " + value)
    m = DEFINE.match(line)
    if m and m.group(4) is not None:
        return line[: m.start(4)] + value + line[m.end(4) :]
    m = VARIABLE.match(line)
    if m:
        is_bool = m.group(2) in ("true", "false")
        if is_bool != (value in ("true", "false")):
            raise ValueError("Invalid value: " + value)
        return line[: m.start(2)] + value + line[m.end(2) :]
    m = REVERSED.match(line)
    if m and value in ("true", "false"):
        return line[: m.start(1)] + value + line[m.end(1) :]
    raise ValueError("This line has no value: " + line)


def live_variables():
    """These are adjusted directly on the board, so they are not shown as project settings"""
    return set(re.findall(r'X\("\w+", (\w+),', "\n".join(read_lines("src/serialInterface.h"))))


def parse_settings(name, start=0, end=None):
    lines = read_lines(name)
    hidden = live_variables() | HIDDEN
    items, seen, in_comment, array = [], set(), False, ""
    for i, line in enumerate(lines[:end]):
        if in_comment:
            in_comment = "*/" not in line
            continue
        if re.match(r"^\s*/\*", line):
            in_comment = "*/" not in line
            continue
        if i < start:
            continue
        item = None
        m = DEFINE.match(line)
        if m:
            item = {"name": m.group(3), "active": not m.group(2), "value": m.group(4), "help": m.group(5)}
        elif (m := VARIABLE.match(line)):
            item = {"name": m.group(1), "active": None, "value": m.group(2), "help": m.group(3)}
        elif "[" in line and "{" in line:
            array = line
        elif "channelReversed" in array and (m := REVERSED.match(line)) and m.group(2) != "0":
            item = {"name": "Reverse CH" + m.group(2), "active": None, "value": m.group(1), "help": ""}
        if item and re.search(r"don't use (it|this)\W*$", item["help"] or "", re.I):
            continue  # Experimental or not working
        if item and item["name"] not in seen and item["name"] not in hidden:
            seen.add(item["name"])
            items.append({**item, "file": name, "line": i, "text": line, "help": item["help"] or ""})
    return items


def edit_line(edit):
    """Changes one line. "text" has to match, so a file which was changed in the meantime is never damaged"""
    name = edit["file"]
    allowed = set(SETTING_FILES) | {"2_Remote.h", "11_Gamepad.h", "vehicles/" + current_vehicle()}
    if name not in allowed:
        raise ValueError("This file can't be edited: " + name)
    lines = read_lines(name)
    i = int(edit["line"])
    if i >= len(lines) or lines[i] != edit["text"]:
        raise ValueError("The file was changed in the meantime. Reload the page and try again.")
    if edit.get("value") is not None:
        lines[i] = set_value(lines[i], str(edit["value"]))
    if edit.get("active") is not None:
        lines[i] = set_active(lines[i], bool(edit["active"]))
    write_lines(name, lines)


def choice_lines(group):
    name, marker, names = CHOICES[group]
    lines = read_lines(name)
    first = next(i for i, l in enumerate(lines) if marker in l) + 1
    result = []
    for i in range(first, len(lines)):
        m = re.match(r"^\s*(//\s*)?#define\s+(\w+)\s*(?://\s*(.*))?$", lines[i])
        if m and (names is None or m.group(2) in names):
            help_text = re.sub(r"^<-+\s*", "", m.group(3) or "")
            result.append({"line": i, "name": m.group(2), "active": not m.group(1), "help": help_text})
        if (names is None and not lines[i].strip()) or (names and len(result) == len(names)):
            break
    return lines, result


def set_choice(group, selected):
    lines, options = choice_lines(group)
    if selected and selected not in [o["name"] for o in options]:
        raise ValueError("Unknown option: " + selected)
    for o in options:
        lines[o["line"]] = set_active(lines[o["line"]], o["name"] == selected)
    write_lines(CHOICES[group][0], lines)


def remote_settings(bluetooth):
    lines = read_lines("2_Remote.h")
    profiles = next(i for i, l in enumerate(lines) if "CONFIGURATION PROFILES" in l)
    items = [s for s in parse_settings("2_Remote.h", 0, profiles) if s["name"].startswith("EXPONENTIAL_")]
    profile = "BLUETOOTH_COMMUNICATION" if bluetooth else next((o["name"] for o in choice_lines("profile")[1] if o["active"]), None)
    start = next((i for i in range(profiles, len(lines)) if re.match(r"^\s*#ifdef\s+%s\s*$" % profile, lines[i])), None)
    if start is None:
        return items
    end = next(i for i in range(start, len(lines)) if lines[i].startswith("#endif"))
    found = parse_settings("2_Remote.h", start, end)
    return items + [s for s in found if not bluetooth or s["name"].startswith("AUTO_")]


# Vehicles & their sounds ---------------------------------------------------------------------------------------------


def current_vehicle():
    for line in read_lines("1_Vehicle.h"):
        m = VEHICLE.match(line)
        if m and not m.group(1):
            return m.group(2)
    raise ValueError("No vehicle is selected in 1_Vehicle.h")


def vehicles():
    result, category = [], ""
    for line in read_lines("1_Vehicle.h"):
        m = VEHICLE.match(line)
        if m and m.group(2) != "00_Master.h" and os.path.isfile(os.path.join(SRC, "vehicles", m.group(2))):
            text = "\n".join(read_lines("vehicles/" + m.group(2)))
            special = set(re.findall(r"^\s*#define\s+(\w+)", text, re.M)) & NOT_WITH_BLUETOOTH
            result.append({"file": m.group(2), "category": category, "help": m.group(3) or m.group(2), "active": not m.group(1), "bluetooth": not special})
        elif (h := re.match(r"^\s*//\s*(.+?)\s*-{3,}\s*$", line)):
            category = h.group(1)
    return result


def set_vehicle(selected):
    if selected not in [v["file"] for v in vehicles()]:
        raise ValueError("Unknown vehicle: " + selected)
    lines = read_lines("1_Vehicle.h")
    for i, line in enumerate(lines):
        m = VEHICLE.match(line)
        if m:
            lines[i] = set_active(line, m.group(2) == selected)
    write_lines("1_Vehicle.h", lines)


_sound_cache = {}


def sound_info(file):
    """Type ("idle", "rev", "horn" ...) and length of a sound file. The type is defined by the variable names in it"""
    path = os.path.join(SOUNDS, file)
    key = (file, os.path.getmtime(path))
    if key not in _sound_cache:
        with open(path, encoding="utf-8", errors="replace") as f:
            head = f.read(4000)
        m = re.search(r"char\s+(\w*?)[sS]amples\s*\[", head)
        count = re.search(r"[sS]ampleCount\s*=\s*(\d+)", head)
        rate = re.search(r"[sS]ampleRate\s*=\s*(\d+)", head)
        _sound_cache[key] = {
            "file": file,
            "type": (m.group(1) or "idle") if m else None,
            "seconds": round(int(count.group(1)) / int(rate.group(1)), 2) if count and rate else 0,
        }
    return _sound_cache[key]


def all_sounds():
    return [sound_info(f) for f in sorted(os.listdir(SOUNDS), key=str.lower) if f.endswith(".h")]


def vehicle_sounds():
    """The sounds which are used by the current vehicle"""
    result = []
    for i, line in enumerate(read_lines("vehicles/" + current_vehicle())):
        m = SOUND.match(line)
        if m and not m.group(1) and os.path.isfile(os.path.join(SOUNDS, m.group(2))):
            result.append({"line": i, "file": m.group(2), "type": sound_info(m.group(2))["type"]})
    return result


def use_sound(file):
    """Replaces the sound of the same type in the current vehicle"""
    if file not in os.listdir(SOUNDS):
        raise ValueError("Unknown sound: " + file)
    kind = sound_info(file)["type"]
    slot = next((s for s in vehicle_sounds() if s["type"] == kind), None)
    if slot is None:
        raise ValueError("This vehicle has no %s sound" % kind)
    name = "vehicles/" + current_vehicle()
    lines = read_lines(name)
    i = slot["line"]
    if slot["file"] != file:
        # The list of sounds around the active line: use the existing line, if there is one
        first, last = i, i
        while first > 0 and SOUND.match(lines[first - 1]):
            first -= 1
        while last + 1 < len(lines) and SOUND.match(lines[last + 1]):
            last += 1
        existing = next((k for k in range(first, last + 1) if SOUND.match(lines[k]).group(2) == file), None)
        lines[i] = set_active(lines[i], False)
        if existing is not None:
            lines[existing] = set_active(lines[existing], True)
        else:
            lines.insert(i + 1, '#include "sounds/%s"' % file)
    switch = SWITCH_FOR_SOUND.get(kind)
    for k, line in enumerate(lines):
        m = DEFINE.match(line)
        if m and m.group(3) == switch:
            lines[k] = set_active(line, True)
            break
    write_lines(name, lines)


def save_sounds(data):
    files = data["files"]
    for f in files:
        if not re.fullmatch(r"[A-Za-z0-9_]{1,60}\.h", f["name"]):
            raise ValueError("Please use only letters, numbers and _ in the name")
        if f["name"].lower() in [s.lower() for s in os.listdir(SOUNDS)]:
            raise ValueError("%s already exists. Please choose another name." % f["name"])
    for f in files:
        with open(os.path.join(SOUNDS, f["name"]), "w", encoding="utf-8", newline="") as out:
            out.write(f["text"])
    if data.get("use"):
        types = [s["type"] for s in vehicle_sounds()]
        for f in files:
            if sound_info(f["name"])["type"] in types:
                use_sound(f["name"])
        if data.get("cylinders"):  # One knock per cylinder
            for s in parse_settings("vehicles/" + current_vehicle()):
                if s["name"] == "dieselKnockInterval":
                    edit_line({**s, "active": None, "value": int(data["cylinders"])})


# Build environment ---------------------------------------------------------------------------------------------------

ENVIRONMENT = re.compile(r"^(\s*default_envs\s*=\s*)(\w+)(.*)$")


def environment():
    for line in read_lines("../platformio.ini"):
        m = ENVIRONMENT.match(line)
        if m:
            return m.group(2)
    return "esp32dev"


def set_environment(name):
    if name not in ("bluetooth", "phone", "esp32dev"):
        raise ValueError("Unknown environment: " + name)
    lines = [ENVIRONMENT.sub(r"\g<1>%s\g<3>" % name, l) for l in read_lines("../platformio.ini")]
    write_lines("platformio.ini", lines, ROOT)


# Board (USB) ---------------------------------------------------------------------------------------------------------


class Board:
    def __init__(self):
        self.lock = threading.RLock()
        self.serial = None

    def connect(self, port):
        with self.lock:
            self.close()
            s = serial.Serial(timeout=0.1, write_timeout=2)
            s.port, s.baudrate = port, 115200
            s.dtr = s.rts = False  # Otherwise the board would restart
            s.open()
            self.serial = s

    def close(self):
        with self.lock:
            if self.serial:
                self.serial.close()
            self.serial = None

    def command(self, text, answer, timeout=3.0):
        """Sends a command and returns the line beginning with "answer" """
        with self.lock:
            if not self.serial:
                raise ValueError("The car is not connected")
            try:
                self.serial.reset_input_buffer()
                self.serial.write((text + "\n").encode())
                received, end = b"", time.time() + timeout
                while time.time() < end:
                    received += self.serial.read(self.serial.in_waiting or 1)
                    *complete, _ = received.split(b"\n")
                    for line in complete:
                        line = line.decode("utf-8", "replace").strip()
                        if answer in line:
                            return line[line.index(answer) + len(answer) :].strip()
                        if "#ERROR" in line or "Invalid command" in line:
                            raise ValueError("The car needs the new firmware first. Click \"Upload to car\".")
            except (serial.SerialException, OSError):
                self.close()
                raise ValueError("The USB connection was lost")
            raise ValueError("The car doesn't answer. Is it switched on? If it was never updated with this tool, click \"Upload to car\" first.")


board = Board()


def ports():
    return [{"port": p.device, "name": p.description} for p in list_ports.comports() if p.vid is not None]


# Web server ----------------------------------------------------------------------------------------------------------


def state():
    env = environment()
    vehicle = current_vehicle()
    groups = [{"title": "This vehicle", "items": parse_settings("vehicles/" + vehicle)}]
    groups += [{"title": title, "items": parse_settings(f)} for f, title in SETTING_FILES.items()]
    return {
        "environment": env,
        "bluetooth": env != "esp32dev",
        "vehicle": vehicle,
        "vehicles": vehicles(),
        "choices": {g: choice_lines(g)[1] for g in CHOICES},
        "gamepad": [s for s in parse_settings("11_Gamepad.h") if s["value"]],
        "remote": remote_settings(env != "esp32dev"),
        "settings": [g for g in groups if g["items"]],
        "vehicleSounds": vehicle_sounds(),
        "sounds": all_sounds(),
        "ports": ports(),
        "connected": board.serial.port if board.serial else None,
    }


def board_settings():
    return json.loads(board.command("?", "#CFG"))


def board_connect(data):
    board.connect(data["port"])
    try:
        return board_settings()
    except ValueError:
        board.close()
        raise


def board_set(data):
    if not re.fullmatch(r"[A-Za-z0-9]{1,15}", data["name"]):
        raise ValueError("Unknown setting")
    return board.command("=%s %d" % (data["name"], int(data["value"])), "#SET " + data["name"])


ACTIONS = {
    "/api/vehicle": lambda d: set_vehicle(d["file"]),
    "/api/edit": edit_line,
    "/api/choice": lambda d: set_choice(d["group"], d["name"]),
    "/api/environment": lambda d: set_environment(d["name"]),
    "/api/sound/use": lambda d: use_sound(d["file"]),
    "/api/sound/save": save_sounds,
    "/api/board/connect": board_connect,
    "/api/board/disconnect": lambda d: board.close(),
    "/api/board/set": board_set,
    "/api/board/save": lambda d: board.command("w", "#SAVED"),
    "/api/board/reset": lambda d: board.command("d", "#RESET"),
}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, body, mime="application/json", code=200):
        if not isinstance(body, (bytes, str)):
            body = json.dumps(body)
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def allowed(self):
        """Other websites must not be able to use this server"""
        if self.headers.get("Host") in ("localhost:%d" % PORT, "127.0.0.1:%d" % PORT):
            return True
        self.send({"error": "Not allowed"}, code=403)
        return False

    def do_GET(self):
        if not self.allowed():
            return
        url = urlparse(self.path)
        try:
            if url.path == "/":
                with open(os.path.join(HERE, "index.html"), encoding="utf-8") as f:
                    self.send(f.read(), "text/html")
            elif url.path == "/api/state":
                with edit_lock:
                    self.send(state())
            elif url.path == "/api/sound":
                file = os.path.basename(parse_qs(url.query)["file"][0])
                with open(os.path.join(SOUNDS, file), encoding="utf-8", errors="replace") as f:
                    self.send(f.read(), "text/plain")
            else:
                self.send({"error": "Not found"}, code=404)
        except Exception as e:
            self.send({"error": str(e)}, code=500)

    def do_POST(self):
        if not self.allowed():
            return
        if self.headers.get("Content-Type") != "application/json":
            return self.send({"error": "Not allowed"}, code=403)
        data = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or "{}")
        if self.path == "/api/build":
            return self.build(data)
        try:
            if self.path.startswith("/api/board/"):
                result = ACTIONS[self.path](data)
            else:
                with edit_lock:
                    result = ACTIONS[self.path](data)
            self.send({"ok": True, "result": result})
        except Exception as e:
            self.send({"error": str(e)}, code=400)

    def build(self, data):
        """Builds (and uploads) the firmware. The output is sent line by line"""
        if not build_lock.acquire(blocking=False):
            return self.send({"error": "A build is already running"}, code=409)
        try:
            command = [sys.executable, "-m", "platformio", "run", "-e", environment()]
            if data.get("upload"):
                board.close()
                command += ["-t", "upload"]
                if data.get("port"):
                    command += ["--upload-port", data["port"]]
            self.send_response(200)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.end_headers()
            process = subprocess.Popen(command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env={**os.environ, "PYTHONIOENCODING": "utf-8"})
            connected = True
            for line in process.stdout:  # Never stop an upload half way, even if the page was closed
                if connected:
                    try:
                        self.wfile.write(line)
                        self.wfile.flush()
                    except OSError:
                        connected = False
            result = "#OK" if process.wait() == 0 else "#FAILED"
            if connected:
                self.wfile.write(("\n" + result).encode())
        finally:
            build_lock.release()


class Server(ThreadingHTTPServer):
    allow_reuse_address = False  # Otherwise Windows would allow to start it twice


def main():
    url = "http://localhost:%d" % PORT
    try:
        server = Server(("127.0.0.1", PORT), Handler)
    except OSError:
        print("The configurator is already running.")
        webbrowser.open(url)
        return
    print("The configurator is running: %s\nClose this window to stop it." % url)
    webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
