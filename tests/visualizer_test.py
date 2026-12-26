"""The visuals with Mesa's software OpenGL ES, without a network: the app waits for the stream, and the visuals show meanwhile.

Usage: python3 tests/visualizer_test.py <lot-radio> <share folder>
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

BIN, SHARE = sys.argv[1:3]


def run(script, share=SHARE, driver="opengles2"):
    with tempfile.TemporaryDirectory(prefix="lot-radio-visual-") as home:
        env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_RENDER_DRIVER=driver, SDL_AUDIODRIVER="dummy", EGL_PLATFORM="surfaceless",
                   LIBGL_ALWAYS_SOFTWARE="1", LOT_RADIO_ASSETS=share, LOT_RADIO_SENDER="/nonexistent")
        r = subprocess.run([BIN, "--dir", home, "--size", "1024x768", "--script", script], env=env, timeout=60, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    print(r.stdout, end="")
    assert r.returncode == 0, r.returncode
    st = [dict(re.findall(r'(\S+)=("[^"]*"|\S*)', l)) for l in r.stdout.splitlines() if re.match(r"\d+ state ", l)]
    return re.findall(r"visualizer: (.*)", r.stdout), st


log, st = run("wait:1000,state")
assert log == [] and st[0]["shown"] == "0", "the visuals took the GPU without being asked"

log, st = run("wait:500,L2,wait:2500,state,wait:1000,state,L2,wait:500,state,L2,wait:2500,state,R2,wait:1000,state,L2,wait:300,state")
assert log == ["24 presets", "released"] * 2, log
assert [s["shown"] for s in st] == ["1", "1", "0", "1", "1", "0"], st
moves = [int(s["moves"]) for s in st]
assert moves[1] - moves[0] > 4 and moves[4] - moves[3] > 4, moves       # they still move the second time

# Pressed quickly, and left while they run
log, st = run("wait:500," + "L2,wait:60," * 9 + "wait:1500,state")
assert log.count("24 presets") == log.count("released") == 5 and st[0]["shown"] == "1", (log, st)

with tempfile.TemporaryDirectory(prefix="lot-radio-share-") as t:
    share = os.path.join(t, "share")
    shutil.copytree(SHARE, share)
    for f in os.listdir(share + "/presets"):
        if f.endswith(".milk"):
            os.remove(os.path.join(share, "presets", f))
            os.symlink("/nowhere", os.path.join(share, "presets", f))       # listed, but can't be read
    log, st = run("wait:500,L2,wait:3000,state", share)
    assert log == ["24 presets", "no usable presets", "released"] and st[0]["shown"] == "0", (log, st)
print("visualizer_test: all passed")
