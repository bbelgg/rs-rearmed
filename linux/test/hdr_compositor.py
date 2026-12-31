#!/usr/bin/env python3
"""A Wayland compositor for HDR's test (test_hdr.py), with no screen: it takes one window's buffers and what the window
says of them over color-management-v1, checks what the protocol forbids, and keeps the last frame.

    python3 linux/test/hdr_compositor.py SOCKET FOLDER [options]

The window's OpenGL has to be Mesa's in software (LIBGL_ALWAYS_SOFTWARE=1), whose buffers are shared memory. FOLDER gets
last.raw, the frame's bytes, and last.json, its size, format and description, which hdr_look.py turns into nits. A line on
standard output for each thing the window says; PROTOCOL ERROR where it breaks the protocol, which also ends it.

    --white, --peak     the screen in nits, as an HDR one (200 and 800)
    --ordinary          an ordinary screen: 80 nits, white the brightest
    --turn SECONDS      then the other of the two
    --late              an ordinary screen for a window that isn't shown yet, as KWin tells it, then the one there is
    --features LIST     color-management-v1's features by number (parametric 1, primaries 2, luminances 4, mastering 5)
    --no-management     without the protocol
    --eight             buffers of 8 bits a colour alone
    --no-fifo           without wp_fifo_v1, the desktop's queue for frames
    --covered           from the third frame on no frame is said to be shown, as behind another window
"""
import argparse
import json
import mmap
import os
import select
import socket
import struct
import sys
import time

FORMATS = {0: "ARGB8888", 1: "XRGB8888", 0x30334258: "XB30", 0x30335258: "XR30", 0x30334241: "AB30", 0x30335241: "AR30"}
TF_GAMMA22, TF_PQ, SRGB, BT2020 = 2, 11, 1, 6
WIDE = (680000, 320000, 265000, 690000, 150000, 60000, 312700, 329000)  # a wide-colour screen's own primaries (P3's)


def uints(*v):
    return struct.pack("=%dI" % len(v), *v)


def text(s):
    b = s.encode() + b"\0"
    return struct.pack("=I", len(b)) + b + b"\0" * (-len(b) % 4)


class Broken(Exception):
    """The window broke the protocol."""


class Window:
    """One client of the compositor's: its objects by number, each (interface, its state)."""

    def __init__(self, sock, a):
        self.sock, self.a = sock, a
        self.data, self.fds = b"", []
        self.objects = {1: ("wl_display", {})}
        self.serial, self.frames, self.last = 1, 0, None
        self.hdr = not a.ordinary
        self.shown = not a.late
        self.feedback = []

    def event(self, obj, opcode, payload=b""):
        self.sock.sendall(struct.pack("=II", obj, (8 + len(payload)) << 16 | opcode) + payload)

    def new(self, number, interface, **state):
        self.objects[number] = (interface, state)
        return state

    def error(self, obj, code, message):
        print("PROTOCOL ERROR", self.objects[obj][0], code, message)
        self.event(1, 0, uints(obj, code) + text(message))
        raise Broken(message)

    def receive(self):
        """The requests that have come; False once the window is gone."""
        data, fds, _, _ = socket.recv_fds(self.sock, 1 << 16, 28)
        if not data:
            return False
        self.data += data
        self.fds += fds
        while len(self.data) >= 8:
            obj, head = struct.unpack_from("=II", self.data)
            size, opcode = head >> 16, head & 0xffff
            if len(self.data) < size:
                break
            payload, self.data = self.data[8:size], self.data[size:]
            if obj in self.objects:
                interface, state = self.objects[obj]
                handler = getattr(self, "on_" + interface, None)
                if handler:
                    handler(obj, state, opcode, payload)
        return True

    # --- the screen ---
    def screen(self):
        """Its description, as the desktop would have an HDR or an ordinary screen's."""
        if self.hdr and self.shown:
            return dict(tf=TF_PQ, primaries=BT2020, luminances=(50, 10000, self.a.white), mastering=(50, self.a.peak))
        return dict(tf=TF_GAMMA22, primaries=SRGB, luminances=(2000, 80, 80), mastering=(2000, 80))

    def turn(self):
        self.hdr = not self.hdr
        print("the screen is", "HDR now" if self.hdr else "an ordinary one now")
        self.changed()

    def changed(self):
        for f in self.feedback:
            self.event(f, 0, uints(99))

    # --- the core protocol, as far as a window of SDL's goes ---
    def on_wl_display(self, _obj, _state, opcode, p):
        number, = struct.unpack_from("=I", p)
        if opcode == 0:  # sync
            self.event(number, 0, uints(self.serial))
            self.event(1, 1, uints(number))
            return
        self.new(number, "wl_registry")
        names = [("wl_compositor", 6), ("wl_shm", 1), ("xdg_wm_base", 5), ("wl_output", 4)]
        if not self.a.no_fifo:
            names.append(("wp_fifo_manager_v1", 1))
        if not self.a.no_management:
            names.append(("wp_color_manager_v1", 1))
        for k, (name, version) in enumerate(names, 1):
            self.event(number, 0, uints(k) + text(name) + uints(version))

    def on_wl_registry(self, _obj, _state, _opcode, p):
        _, length = struct.unpack_from("=II", p)
        interface = p[8:8 + length - 1].decode()
        version, number = struct.unpack_from("=II", p, 8 + length + (-length % 4))
        self.new(number, interface, version=version)
        if interface == "wl_shm":
            for f in FORMATS:
                if f < 2 or not self.a.eight:
                    self.event(number, 0, uints(f))
        elif interface == "wl_output":
            self.event(number, 0, struct.pack("=iiiii", 0, 0, 600, 340, 0) + text("Test") + text("Screen") + struct.pack("=i", 0))
            self.event(number, 1, struct.pack("=Iiii", 3, 1920, 1080, 60000))
            if version >= 4:
                self.event(number, 3, struct.pack("=i", 1))
                self.event(number, 4, text("TEST-1"))
            if version >= 2:
                self.event(number, 2)
        elif interface == "wp_color_manager_v1":
            self.event(number, 0, uints(0))
            for f in self.a.features:
                self.event(number, 1, uints(f))
            for f in (TF_GAMMA22, TF_PQ):
                self.event(number, 2, uints(f))
            for f in (SRGB, BT2020):
                self.event(number, 3, uints(f))
            self.event(number, 4)

    def on_wl_compositor(self, _obj, _state, opcode, p):
        number, = struct.unpack_from("=I", p)
        self.new(number, "wl_surface" if opcode == 0 else "wl_region", pending={}, callbacks=[], colour=None, description=None)

    def on_wl_shm(self, _obj, _state, opcode, p):
        if opcode == 0:
            number, size = struct.unpack_from("=II", p)
            fd = self.fds.pop(0)
            self.new(number, "wl_shm_pool", fd=fd, memory=mmap.mmap(fd, size, prot=mmap.PROT_READ))

    def on_wl_shm_pool(self, _obj, state, opcode, p):
        if opcode == 0:
            number, offset, w, h, stride, fmt = struct.unpack_from("=6I", p)
            self.new(number, "wl_buffer", pool=state, offset=offset, w=w, h=h, stride=stride, format=fmt)
        elif opcode == 2:
            state["memory"] = mmap.mmap(state["fd"], struct.unpack_from("=I", p)[0], prot=mmap.PROT_READ)

    def on_xdg_wm_base(self, _obj, _state, opcode, p):
        if opcode == 2:
            number, surface = struct.unpack_from("=II", p)
            self.new(number, "xdg_surface", surface=surface)

    def on_xdg_surface(self, obj, state, opcode, p):
        if opcode == 1:
            number, = struct.unpack_from("=I", p)
            self.new(number, "xdg_toplevel")
            self.objects[state["surface"]][1]["toplevel"] = (number, obj)

    def on_wp_fifo_manager_v1(self, _obj, _state, opcode, p):
        if opcode == 1:
            self.new(struct.unpack_from("=I", p)[0], "wp_fifo_v1")

    def on_wl_surface(self, _obj, state, opcode, p):
        if opcode == 1:
            state["pending"]["buffer"] = struct.unpack_from("=I", p)[0]
        elif opcode == 3:
            state["callbacks"].append(struct.unpack_from("=I", p)[0])
        elif opcode == 6:
            self.commit(state)

    def commit(self, state):
        pending, state["pending"] = state["pending"], {}
        if "description" in pending:
            state["description"] = pending["description"]
            print("frame %d on: description %s" % (self.frames + 1, json.dumps(state["description"])))
        if state.get("toplevel") and not state.get("configured"):
            state["configured"] = True
            if not self.shown:
                self.shown = True
                self.changed()
            toplevel, xdg = state["toplevel"]
            self.event(toplevel, 0, struct.pack("=iiII", 0, 0, 4, 4))
            self.serial += 1
            self.event(xdg, 0, uints(self.serial))
        if pending.get("buffer") in self.objects:
            b = self.objects[pending["buffer"]][1]
            self.frames += 1
            self.last = (b, bytes(b["pool"]["memory"][b["offset"]:b["offset"] + b["stride"] * b["h"]]), state["description"],
                         self.hdr)
            self.event(pending["buffer"], 0)
        if self.a.covered and self.frames > 2:
            return
        for callback in state["callbacks"]:
            self.event(callback, 0, uints(int(time.time() * 1000) & 0xffffffff))
            self.event(1, 1, uints(callback))
        state["callbacks"] = []

    def save(self, folder):
        if not self.last:
            return
        b, data, description, hdr = self.last
        with open(os.path.join(folder, "last.raw"), "wb") as f:
            f.write(data)
        with open(os.path.join(folder, "last.json"), "w") as f:
            json.dump(dict(w=b["w"], h=b["h"], stride=b["stride"], format=FORMATS.get(b["format"], hex(b["format"])),
                           description=description, frames=self.frames, white=self.a.white, peak=self.a.peak, hdr=hdr), f)

    # --- color-management-v1 ---
    def describe(self, number, d):
        self.new(number, "wp_image_description_v1", **d)
        self.event(number, 1, uints(number & 0xffff))

    def on_wp_color_manager_v1(self, obj, _state, opcode, p):
        if opcode == 2:
            number, surface = struct.unpack_from("=II", p)
            s = self.objects[surface][1]
            if s["colour"]:
                self.error(obj, 1, "surface_exists: a second colour-management object for a surface")
            s["colour"] = number
            self.new(number, "wp_color_management_surface_v1", surface=surface)
            print("colour management asked for the window's surface")
        elif opcode == 3:
            number, _ = struct.unpack_from("=II", p)
            self.new(number, "wp_color_management_surface_feedback_v1")
            self.feedback.append(number)
        elif opcode == 5:
            self.new(struct.unpack_from("=I", p)[0], "wp_image_description_creator_params_v1")
        elif opcode == 1:
            self.new(struct.unpack_from("=I", p)[0], "wp_color_management_output_v1")
        elif opcode in (4, 6):
            self.error(obj, 0, "unsupported_feature")

    def on_wp_color_management_output_v1(self, _obj, _state, opcode, p):
        if opcode == 1:
            self.describe(struct.unpack_from("=I", p)[0], self.screen())

    def on_wp_color_management_surface_feedback_v1(self, obj, _state, opcode, p):
        if opcode == 0:
            self.feedback.remove(obj)
        else:
            self.describe(struct.unpack_from("=I", p)[0], self.screen())

    def on_wp_image_description_v1(self, obj, state, opcode, p):
        if opcode == 0:
            del self.objects[obj]
            return
        number, = struct.unpack_from("=I", p)
        least, most, white = state.get("luminances", (2000, 80, 80))
        mastering = state.get("mastering", (least, most))
        self.event(number, 5, uints(state["tf"]))
        self.event(number, 3, uints(state["primaries"]))
        self.event(number, 6, uints(least, most, white))
        self.event(number, 7, struct.pack("=8i", *WIDE))
        self.event(number, 8, uints(*mastering))
        self.event(number, 9, uints(mastering[1]))
        self.event(number, 0)

    def on_wp_image_description_creator_params_v1(self, obj, state, opcode, p):
        def once(key, value, feature=None):
            if feature and feature not in self.a.features:
                self.error(obj, 3, "unsupported_feature: %s" % key)
            if key in state:
                self.error(obj, 1, "already_set: %s" % key)
            state[key] = value
        if opcode == 0:
            if "tf" not in state or "primaries" not in state:
                self.error(obj, 0, "incomplete_set")
            print("description made:", json.dumps(state))
            self.describe(struct.unpack_from("=I", p)[0], dict(state))
            del self.objects[obj]
        elif opcode == 1:
            once("tf", struct.unpack_from("=I", p)[0])
        elif opcode == 3:
            once("primaries", struct.unpack_from("=I", p)[0])
        elif opcode == 4:
            once("primaries", list(struct.unpack_from("=8i", p)), 2)
        elif opcode == 5:
            least, most, white = struct.unpack_from("=3I", p)
            if most * 10000 <= least or white * 10000 <= least or white > most:  # (the last is Mutter's rule)
                self.error(obj, 4, "invalid_luminance")
            once("luminances", [least, most, white], 4)
        elif opcode == 6:
            once("mastering_primaries", list(struct.unpack_from("=8i", p)), 5)
        elif opcode == 7:
            least, most = struct.unpack_from("=2I", p)
            if most * 10000 <= least:
                self.error(obj, 4, "invalid_luminance")
            once("mastering", [least, most], 5)
        elif opcode == 8:
            once("max_cll", struct.unpack_from("=I", p)[0])
        elif opcode == 9:
            once("max_fall", struct.unpack_from("=I", p)[0])
        else:
            self.error(obj, 3, "unsupported_feature: request %d" % opcode)

    def on_wp_color_management_surface_v1(self, _obj, state, opcode, p):
        surface = self.objects[state["surface"]][1]
        if opcode == 1:
            number, _ = struct.unpack_from("=II", p)
            surface["pending"]["description"] = dict(self.objects[number][1])
        else:
            surface["pending"]["description"] = None
            if opcode == 0:
                surface["colour"] = None


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("socket")
    ap.add_argument("folder")
    ap.add_argument("--white", type=int, default=200)
    ap.add_argument("--peak", type=int, default=800)
    ap.add_argument("--ordinary", action="store_true")
    ap.add_argument("--turn", type=float, default=0)
    ap.add_argument("--late", action="store_true")
    ap.add_argument("--features", type=lambda s: [int(k) for k in s.split(",") if k], default=[1, 2, 4, 5])
    ap.add_argument("--no-management", action="store_true")
    ap.add_argument("--eight", action="store_true")
    ap.add_argument("--no-fifo", action="store_true")
    ap.add_argument("--covered", action="store_true")
    a = ap.parse_args(argv)
    sys.stdout.reconfigure(line_buffering=True)
    os.makedirs(a.folder, exist_ok=True)
    listening = socket.socket(socket.AF_UNIX)
    listening.bind(a.socket)
    listening.listen(1)
    print("ready")
    sock, _ = listening.accept()
    window, since = Window(sock, a), time.time()
    while True:
        if select.select([sock], [], [], 0.05)[0]:
            try:
                if not window.receive():
                    break
            except (Broken, OSError):
                break
        if a.turn and window.frames and time.time() - since > a.turn:
            a.turn = 0
            window.turn()
    window.save(a.folder)
    print("%d frames" % window.frames)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
