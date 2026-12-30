"""The visuals with Mesa's software OpenGL ES, without a network: the app waits for the stream, and the visuals show meanwhile.

Usage: python3 tests/visualizer_test.py <lot-radio> <share folder>
"""
import concurrent.futures
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile

BIN, SHARE = sys.argv[1:3]

# Without a network the app gives up on the stream after eleven seconds, and the visuals go. So in the build container the stream's
# address is a server that takes the connection and never answers: the app keeps waiting for it
silent = socket.socket()
if os.path.exists("/.dockerenv") and os.getuid() == 0:
    silent.bind(("127.0.0.1", 443))
    silent.listen(64)
    with open("/etc/hosts", "a") as f:
        f.write("127.0.0.1 live-test.thelotradio.com thelotradio.com www.thelotradio.com\n")


def run(script, share=SHARE, home=None):
    with tempfile.TemporaryDirectory(prefix="lot-radio-visual-") as own:
        env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_RENDER_DRIVER="opengles2", SDL_AUDIODRIVER="dummy", EGL_PLATFORM="surfaceless",
                   LIBGL_ALWAYS_SOFTWARE="1", LOT_RADIO_ASSETS=share, LOT_RADIO_SENDER="/nonexistent")
        r = subprocess.run([BIN, "--dir", home or own, "--size", "1024x768", "--script", script], env=env, timeout=90, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert r.returncode == 0, (script, r.returncode, r.stdout)
    find = lambda start: [dict(re.findall(r'(\S+)=("[^"]*"|\S*)', l)) for l in r.stdout.splitlines() if re.match(start, l)]
    return re.findall(r"visualizer: (.*)", r.stdout), find(r"\d+ state "), find(r"  visuals page")


def untouched():
    log, st, v = run("wait:1000,state")
    assert log == [] and st[0]["shown"] == "0", "the visuals took the GPU without being asked"


def on_and_off():
    log, st, v = run("wait:500,L2,wait:4000,state,wait:1000,state,L2,wait:4000,state,L2,wait:4000,state,R2,wait:3000,state,L2,wait:4000,state")
    assert [s["shown"] for s in st] == ["1", "1", "0", "1", "1", "0"], (log, st)
    moves = [int(s["moves"]) for s in st]
    assert moves[1] - moves[0] > 4 and moves[4] - moves[3] > 4, moves       # they still move the second time
    assert v[3]["now"] != v[4]["now"], v


def hurried():      # pressed quickly, and left while they run
    log, st, v = run("wait:500," + "L2,wait:60," * 9 + "wait:4000,state")
    assert st[0]["shown"] == "1", (log, st)
    log, st, v = run("wait:500,L2,wait:1500,hold:R2:700," + "Down,wait:80," * 12 + "wait:5000,state")
    assert st[0]["shown"] == "1" and int(st[0]["moves"]) > 10, (log, st, v)


def engines():      # without the user's files: those that come with the app
    with tempfile.TemporaryDirectory(prefix="lot-radio-visual-") as home:
        log, st, v = run("wait:500,L2,wait:2500,hold:R2:700," + "Down,wait:3000,state," * 5 + "A,Y,wait:200,state", home=home)
        assert [i["engine"] for i in v] == ["vlm", "psychedelia", "colourspace", "colourspaceST", "tripATron", "tripATron"], [i["engine"] for i in v]
        assert all(i["now"].startswith(i["engine"] + "/") for i in v), v
        assert v[-1]["locked"] == "1" and v[-1]["stars"] == "1" and v[-1]["limit"] == "1", v[-1]
        kept = json.load(open(home + "/visuals.json"))
        assert kept["on"] and kept["engine"] == "tripATron" and len(kept["favorites"]) == 1 and kept["limit"], kept
        log, st, v = run("wait:4000,state", home=home)      # the next start goes on with it
        assert v[0]["engine"] == "tripATron" and v[0]["stars"] == "1" and st[0]["shown"] == "1", (st, v)


def flashing():     # only after the warning, and never by one press
    log, st, v = run("wait:500,L2,wait:2500,hold:R2:700,Select,wait:200,state,A,wait:200,state,Select,wait:200,X,wait:200,state,Select,wait:200,state")
    assert [i["page"] for i in v] == ["4", "1", "1", "1"] and [i["limit"] for i in v] == ["1", "1", "0", "1"], v


def searching():    # from two letters on
    log, st, v = run("wait:500,L2,wait:2500,hold:R2:700,X,wait:200,state,X,wait:200,state,A,wait:900,state,A,wait:900,state,X,wait:300,state,Down,Down,A,wait:3000,state")
    assert [i["page"] for i in v[:4]] == ["2", "3", "3", "3"] and v[2]["hits"] == "0" and int(v[3]["hits"]) > 10, v
    assert v[4]["page"] == "2" and int(v[4]["rows"]) > 10 and v[5]["now"] != v[4]["now"] and v[5]["plays"].startswith('"2 of '), v


def unreadable():
    with tempfile.TemporaryDirectory(prefix="lot-radio-share-") as t:
        share = os.path.join(t, "share")
        shutil.copytree(SHARE, share)
        shutil.rmtree(share + "/visuals")
        log, st, v = run("wait:500,L2,wait:3000,state", share)
        assert len(st) == 1, log        # it goes on without them


with concurrent.futures.ThreadPoolExecutor(3) as pool:
    jobs = {pool.submit(f): f.__name__ for f in (engines, on_and_off, hurried, searching, flashing, untouched, unreadable)}
    bad = 0
    for j in concurrent.futures.as_completed(jobs):
        e = j.exception()
        bad += e is not None
        print(jobs[j], "ok" if e is None else f"FAILED: {type(e).__name__}: {e}", flush=True)
print("visualizer_test:", f"{bad} FAILED" if bad else "all passed")
sys.exit(bad > 0)
