#!/usr/bin/env python3
"""Learn & Play's audio layer on Linux, measured on the desktop's sound system: the delay from its input to its output.

    python3 linux/lp_audio_test.py [--program PATH] [--backend NAME] [--cable] [--keep]

latency_test.py measures the Mac game's delay through its sound engine; Learn & Play's game can't be run by a test,
so this measures what its audio layer adds on Linux (linux/lp/lp_audio.c on the Darwin layer's sound, as the game's
program has it). It makes latency_test.py's two made-up PipeWire devices, an input and an output, and runs the audio
layer's test program in its loop mode (`test_audio --system loop`), which opens the input as the game opens the
guitar's and the output as the game's sink, and writes what it reads from one straight into the other. Clicks are
played into the input; one recording takes the input and the output side by side, and the delay between the two is
the layer's: the backend's hand-over of a buffer in, the capture stream's ring, the render stream's, and the backend's
buffer out. The game's own engine and tones come on top of it.

--backend picks the Linux edition's backend (RS_AUDIO_BACKEND: pipewire, pulse, jack, alsa); without it, the one the
edition chooses. --cable names the made-up input as the Real Tone Cable. With RS_AUDIO_EDGE_TRACE=1 the layer's log
(kept with --keep) has the Darwin layer's own figures for each click.

It needs PipeWire's tools (pw-loopback, pw-record, pw-play, pw-link, pactl) and the test program
(make -C linux check-lp-audio builds it). Nothing is played aloud: the output is a made-up sink.
"""
import argparse
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import latency_test as lt  # noqa: E402  (the made-up devices, the clicks and their measure)

PREFIX = "rs-lp-audio"
FEED, INPUT, OUTPUT, RECORDER = PREFIX + "-feed", PREFIX + "-in", PREFIX + "-out", PREFIX + "-rec"


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--program", default=os.path.join(HERE, "..", "build", "linux", "lp", "test_audio"),
                   help="the audio layer's test program (default: build/linux/lp/test_audio)")
    p.add_argument("--backend", help="the Linux edition's backend to use (RS_AUDIO_BACKEND)")
    p.add_argument("--cable", action="store_true", help="the made-up input named as the Real Tone Cable")
    p.add_argument("--keep", action="store_true", help="keep the recording and the layer's log")
    a = p.parse_args(argv)
    program = os.path.abspath(a.program)
    if not os.path.isfile(program):
        raise SystemExit("lp_audio_test: no test program at %s (make -C linux check-lp-audio builds it)" % program)
    for t in ("pw-loopback", "pw-record", "pw-play", "pw-link", "pactl"):
        if not shutil.which(t):
            raise SystemExit("lp_audio_test: PipeWire's %s is not here" % t)
    work = tempfile.mkdtemp(prefix=PREFIX + "-")
    started, module = [], None
    try:
        name = lt.CABLE_NAME if a.cable else "RS-lp-audio-input"
        started.append(subprocess.Popen(
            ["pw-loopback", "--capture-props", "media.class=Audio/Sink node.name=%s node.description=%s audio.position=[MONO]" % (FEED, FEED),
             "--playback-props", "media.class=Audio/Source node.name=%s node.description=\"%s\" audio.position=[MONO]" % (INPUT, name)],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        r = lt.tool("pactl", "load-module", "module-null-sink", "sink_name=%s" % OUTPUT, "channel_map=stereo", "rate=%d" % lt.RATE)
        module = r.stdout.strip() if r.returncode == 0 else None
        lt.wait_for("the made-up devices", lambda: lt.ports(INPUT) and lt.ports(OUTPUT) and lt.ports(FEED), 10)
        env = dict(os.environ, RS_AUDIO_OUTPUT_NODE=OUTPUT, RS_AUDIO_ONLY_INPUT=INPUT,
                   RS_AUDIO_LOG="1", RS_AUDIO_EDGE_TRACE="1")
        if a.backend:
            env["RS_AUDIO_BACKEND"] = a.backend
        env.pop("PIPEWIRE_NODE", None)
        seconds = int((lt.CLICKS + 1) * lt.GAP + 5)
        log_path = os.path.join(work, "layer.log")
        log = open(log_path, "w")
        layer = subprocess.Popen([program, "--system", "loop", str(seconds)], stdout=log, stderr=subprocess.STDOUT, env=env)
        started.append(layer)
        clicks, recording = os.path.join(work, "clicks.wav"), os.path.join(work, "recording.wav")
        lt.write_clicks(clicks)
        rec = subprocess.Popen(["pw-record", "--target", "0", "--rate", str(lt.RATE), "--channels", "2", "--format", "s16",
                                "-P", "node.name=%s node.latency=128/%d" % (RECORDER, lt.RATE), recording],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        started.append(rec)
        mine = lt.wait_for("the recorder", lambda: len(lt.ports(RECORDER)) >= 2 and lt.ports(RECORDER), 10)
        first, second = sorted(mine.values())[0], sorted(mine.values())[1]
        heard = next(v for k, v in lt.ports(INPUT).items() if k.startswith("capture"))
        played = next(v for k, v in sorted(lt.ports(OUTPUT).items()) if k.startswith("monitor"))
        for src, dst in ((heard, first), (played, second)):
            r = lt.tool("pw-link", src, dst)
            if r.returncode:
                raise SystemExit("lp_audio_test: could not link %s to %s: %s" % (src, dst, r.stderr.strip()))
        time.sleep(1.5)
        if layer.poll() is not None:
            raise SystemExit("lp_audio_test: the layer's test ended early (%s)" % log_path)
        lt.tool("pw-play", "--target", FEED, clicks)
        time.sleep(1.0)
        rec.send_signal(signal.SIGINT)
        rec.wait(timeout=10)
        layer.wait(timeout=seconds + 10)
        log.close()
        delays, said = lt.measure(recording)
        print(said)
        with open(log_path, errors="replace") as f:
            for l in f:
                if l.startswith("loop:") or "backend" in l or "WASAPI capture: \"" in l or "WASAPI render: \"" in l:
                    print("  " + l.strip())
        if layer.returncode:
            print("the layer's test failed (%d): %s" % (layer.returncode, log_path))
            a.keep = True
            return 1
        if len(delays) < lt.CLICKS // 2:
            print("NOT MEASURED: too few clicks came through. The recording: %s" % recording)
            a.keep = True
            return 1
        ms = sorted(d * 1000.0 / lt.RATE for d in delays)
        print("\nthrough Learn & Play's audio layer, input to output: %.1f ms (the middle of %d clicks; %.1f to %.1f)"
              % (ms[len(ms) // 2], len(ms), ms[0], ms[-1]))
        return 0
    finally:
        for proc in reversed(started):
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
        if module:
            lt.tool("pactl", "unload-module", module)
        if not a.keep:
            shutil.rmtree(work, ignore_errors=True)
        else:
            print("kept: %s" % work)


if __name__ == "__main__":
    sys.exit(main())
