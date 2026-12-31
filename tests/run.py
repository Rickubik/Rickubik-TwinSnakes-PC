#!/usr/bin/env python3
"""Builds and runs every test that needs no game: the C++ ones with clang++ and, on Windows, the launcher's.

  run.py [name...]            all of them, or the named ones
    --sanitize                AddressSanitizer and UndefinedBehaviorSanitizer (Linux)
    --mutants                 the tests' own test: each line of mutants.json puts a defect in, and its test must fail
    --only START...           those whose names begin so
    --defect TEXT             with --mutants: those with these words in their "why"
    --jobs N   --keep FOLDER   --json FILE

A test passes only when it says how many checks it made and that is at least the number below: one that stops early, or
is given nothing to do, does not pass. What cannot run here is listed as not run, never as passed.
"""
import argparse
import concurrent.futures as futures
import json
import os
import platform
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WINDOWS = os.name == "nt"
RUNTIME, RECOMPILER = "game/src/runtime", "game/src/recompiler"
VENDOR = "game/extern/aurora/lib"

# name: (least checks, sources, more include folders, libraries)
CPP = {
    "camera-frame": (17, ["tests/camera-frame/camera_frame_test.cpp"], [], []),
    "camera-native": (558, ["tests/camera-native/camera_native_test.cpp"], [], []),
    "characters": (664, ["tests/characters/characters_test.cpp", RUNTIME + "/characters.cpp", RUNTIME + "/stage_pack.cpp"], [], ["z"]),
    "crawl-camera": (1000, ["tests/crawl-camera/crawl_camera_test.cpp"], [], []),
    "crouch-walls": (180000, ["tests/crouch-walls/crouch_walls_test.cpp"], [], []),
    "damaged-discs": (10000, ["tests/damaged/discs_test.cpp", "tests/damaged/new.cpp", "game/src/common/disc_image.cpp"], [], ["z", "zstd"]),
    "damaged-files": (9000, ["tests/damaged/files_test.cpp", "tests/damaged/new.cpp"] + [RUNTIME + "/%s.cpp" % s for s in (
        "card_image", "pack_table", "stage_pack", "content/json", "content/pack_streams", "content/vcdiff", "content/xz_stream")], [], ["z", "zstd"]),
    "damaged-states": (3800, ["tests/damaged/states_test.cpp", "tests/damaged/new.cpp", RUNTIME + "/state_file.cpp"], [], ["zstd"]),
    "screen-area": (33000, ["tests/screen-area/screen_area_test.cpp"], [], []),
    "codec-state": (10000, ["tests/codec-state/codec_state_test.cpp"], [], []),
    "dpad-keys": (39, ["tests/dpad-keys/dpad_keys_test.cpp"], [], []),
    "dub-cuts": (4000, ["tests/dub-cuts/dub_cuts_test.cpp", RUNTIME + "/dub_cuts.cpp"], [], []),
    "effect-sound": (900, ["tests/effect-sound/effect_sound_test.cpp"] + [RUNTIME + "/%s.cpp" % s for s in ("effect_sound", "pack_table")], [], []),
    "extra-content": (60, ["tests/extra-content/extra_content_test.cpp", "game/src/common/disc_image.cpp"] + [
        RUNTIME + "/content/%s.cpp" % s for s in ("content", "json", "pack_streams", "vcdiff", "xz_stream")], ["tests/extra-content"], ["z", "zstd"]),
    "own-view": (8, ["tests/own-view/own_view_test.cpp"], [], []),
    "palette-range": (9005, ["tests/palette-range/palette_range_test.cpp"], [], []),
    "tape-look": (40, ["tests/tape-look/tape_look_test.cpp"], [], []),
    "field-marks": (2947, ["tests/field-marks/field_marks_test.cpp"], [], []),
    "guest-math": (700000, ["tests/guest-math/guest_math_test.cpp"], [], []),
    "handheld": (23, ["tests/handheld/handheld_test.cpp"], [], []),
    "posture-button": (70, ["tests/posture-button/posture_button_test.cpp"], [], []),
    "codec-ring": (2000, ["tests/codec-ring/codec_ring_test.cpp"], [], []),
    "regflow": (50000, ["tests/recompiler/regflow_test.cpp", RECOMPILER + "/regflow.cpp"], [], []),
    "save-sync": (25, ["tests/save-sync/save_sync_test.cpp", RUNTIME + "/save_sync.cpp", RUNTIME + "/card_image.cpp"], [], []),
    "scene-end": (20000, ["tests/scene-end/scene_end_test.cpp"], [RUNTIME + "/gfx"], []),
    "scene-versions": (300, ["tests/scene-versions/scene_versions_test.cpp"], [], []),
    "settings": (14900, ["tests/settings/settings_test.cpp", RUNTIME + "/settings_table.cpp", RUNTIME + "/scene_list.cpp"], [], []),
    "stick-clicks": (51, ["tests/stick-clicks/stick_clicks_test.cpp"], [], []),
    "tap-or-hold": (2500, ["tests/tap-or-hold/tap_or_hold_test.cpp"], [], []),
    "throw-path": (1500, ["tests/throw-path/throw_path_test.cpp"], [], []),
    "vertex-indices": (300000, ["tests/vertex-indices/vertex_indices_test.cpp"], [RUNTIME + "/gfx"], []),
    "vr-awards": (2183, ["tests/vr-awards/vr_awards_test.cpp"], [RUNTIME + "/vr"], []),
    "webview-calls": (13, ["tests/webview-calls/webview_calls_test.cpp"], [RUNTIME + "/gfx"], []),
    "wheel-core": (99, ["tests/wheel-core/wheel_core_test.cpp"], [], []),
}
# drawn by Windows' software adapter through Dawn: least checks, the test, the source with the shader
SHADERS = {"framegen": (9, "tests/framegen/framegen_test.cpp", "framegen.cpp"), "upscaler": (16, "tests/upscaler/fsr1_test.cpp", "gpu.cpp")}
SANITIZE = ["-g", "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined"]
# what the generated code is full of, and is no defect there
GENERATED = ["-Wno-unused-label", "-Wno-unused-variable", "-Wno-unused-but-set-variable", "-Wno-self-assign", "-Wno-bitwise-instead-of-logical"]


class NotRun(Exception):
    pass


class Failed(Exception):
    pass


class Runner:
    def __init__(self, folder, sanitize=False, overlay=None):
        self.folder, self.sanitize, self.overlay = Path(folder), sanitize, overlay
        self.cxx = os.environ.get("CXX") or shutil.which("clang++") or (r"C:\Program Files\LLVM\bin\clang++.exe" if WINDOWS else "clang++")

    def call(self, command, cwd=ROOT, timeout=300, more={}):
        """what the command left with and said"""
        p = subprocess.Popen([str(c) for c in command], cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace",
                             env=dict(os.environ, UBSAN_OPTIONS="print_stacktrace=1", PYTHONUTF8="1", **more), start_new_session=not WINDOWS)
        try:
            text = p.communicate(timeout=timeout)[0]
            return p.returncode, text
        except subprocess.TimeoutExpired:  # (with what it started: a test left running keeps its output open, and this program waiting)
            if WINDOWS:
                subprocess.run(["taskkill", "/F", "/T", "/PID", str(p.pid)], capture_output=True)
            else:
                os.killpg(p.pid, signal.SIGKILL)
            p.communicate()
            raise Failed("still running after %d s" % timeout)

    def flags(self, warn=True):
        f = ["-std=c++20", "-ffp-contract=off", "-fno-strict-aliasing", "-D_CRT_SECURE_NO_WARNINGS", "-DNOMINMAX"]
        f += SANITIZE if self.sanitize else ["-O2"]
        f += ["-Wall", "-Wextra", "-Werror"] if warn else ["-w"]
        return f + (["-ivfsoverlay", self.overlay] if self.overlay else [])

    def source(self, name):
        """a runtime file for a test that reads it: the one with the defect, if this is a test of the test"""
        return self.source_of(ROOT / RUNTIME / name)

    def source_of(self, path):
        changed = self.folder / path.name
        return changed if self.overlay and changed.is_file() else path

    def build(self, name, sources, includes=(), libraries=(), more=()):
        out = self.folder / (name + (".exe" if WINDOWS else ""))
        command = [self.cxx, *self.flags(), *more, "-I" + str(ROOT / RUNTIME), "-I" + str(ROOT / RECOMPILER)]
        command += ["-I" + str(ROOT / i) for i in includes] + [str(ROOT / s) for s in sources] + ["-l" + l for l in libraries] + self.manifest_of_the_game() + ["-o", str(out)]
        code, text = self.call(command)
        if code:
            raise Failed("does not build: " + "\n".join([l for l in text.splitlines() if "error" in l][:4]) or text[-400:])
        return out

    @staticmethod
    def manifest_of_the_game():
        """Windows: names of files in UTF-8, as the game has them"""
        return ["-Wl,/manifest:embed", "-Wl,/manifestinput:" + str(ROOT / "game/res/mgstt.manifest")] if WINDOWS else []

    def run(self, program, least, args=(), cwd=None):
        code, text = self.call([program, *args], cwd or self.folder)
        m = re.findall(r"(\d+) checks|(\d+) of (\d+)$", text, re.M)
        done = max((int(a or b) for a, b, _ in m), default=0)
        if code:
            raise Failed("left with %d: %s" % (code, " | ".join([l for l in text.splitlines() if re.search("FAIL|rror", l)][:4]) or text[-300:]))
        if done < least:
            raise Failed("made %d checks of at least %d" % (done, least))
        return done

    # ---- the tests
    def cpp(self, name):
        least, sources, includes, libraries = CPP[name]
        if WINDOWS and libraries:
            raise NotRun("needs " + ", ".join(libraries))
        if name == "webview-calls":  # (COM is Windows' own)
            if not WINDOWS:
                raise NotRun("the browser it speaks to is Windows' own")
            libraries = ["ole32"]
        more = []
        if name == "damaged-states":  # (a header alone; MGSTT_XXHASH: where it is, when not among the system's)
            folder = Path(os.environ.get("MGSTT_XXHASH", "/usr/include"))
            if not (folder / "xxhash.h").is_file():
                raise NotRun("needs xxhash")
            more = ["-DXXH_INLINE_ALL"] + (["-isystem", folder] if "MGSTT_XXHASH" in os.environ else [])
        if name == "extra-content":  # (the list it goes by is made as it runs)
            more = ["-include", ROOT / "tests/extra-content/given.h", '-DMGSTT_GAME_ID="GGSPA4"', "-pthread"]
        rounds = "1000" if self.sanitize or self.overlay else "4000"
        if name == "damaged-files":  # (.xz files, as Python's own lzma writes them)
            code, text = self.call([sys.executable, ROOT / "tests/damaged/samples.py", self.folder / "damaged-samples"])
            if code:
                raise Failed(text[-300:])
        given = {"damaged-discs": ["damaged-discs-work", rounds], "damaged-files": ["damaged-files-work", "damaged-samples", rounds],
                 "damaged-states": ["damaged-states-work", rounds],
                 "extra-content": ["extra-content-work"],
                 "save-sync": [self.folder / "save-sync-work"], "settings": [self.source("settings.h"), self.source("settings_table.cpp")]}
        return self.run(self.build(name, sources, includes, libraries, more), least, given.get(name, []))

    def shader(self, name):
        """the presentation's shaders; MGSTT_DAWN: the folder of the Dawn package the program is built with"""
        dawn, (least, test, source) = os.environ.get("MGSTT_DAWN"), SHADERS[name]
        if not WINDOWS:
            raise NotRun("needs Windows' software adapter")
        if not dawn:
            raise NotRun("needs Dawn: see tests/README.md")
        dawn, aurora = Path(dawn), ROOT / "game/extern/aurora"
        more = ["-isystem", dawn / "include", "-isystem", aurora / "include", "-I" + str(aurora / "lib/webgpu"), dawn / "lib/webgpu_dawn.lib"]
        program = self.build(name, [test], more=more)
        for dll in (dawn / "bin").glob("*.dll"):
            if not (self.folder / dll.name).exists():
                shutil.copyfile(dll, self.folder / dll.name)
        return self.run(program, least, [self.source_of(aurora / "lib/webgpu" / source)])

    def instructions(self):
        """every instruction form the game uses, translated and interpreted: tests/instructions"""
        here, work = ROOT / "tests/instructions", self.folder / "instructions"
        work.mkdir(exist_ok=True)
        code, text = self.call([sys.executable, here / "program.py", work])
        if code:
            raise Failed(text[-300:])
        tool = self.build("mgsrecomp", [RECOMPILER + "/%s.cpp" % s for s in ("main", "analysis", "emit", "regflow", "ppc")] + ["tests/instructions/no_disc.cpp"])
        code, text = self.call([tool, work / "main.dol", work / "config", work / "gen", "--files", "8"])
        if code or "0 functions not followed" not in text:
            raise Failed("mgsrecomp: " + text[-300:])
        parts = sorted((work / "gen").glob("*.cpp")) + [ROOT / RUNTIME / "interp.cpp", ROOT / RUNTIME / "cpu_math.cpp", here / "instructions_test.cpp"]
        march = ["-march=x86-64-v3"] if platform.machine().lower() in ("x86_64", "amd64") else []

        def one(p):
            o = work / (p.stem + ".o")
            code, text = self.call([self.cxx, *self.flags(), *march, *(GENERATED if p.parent.name == "gen" else []), "-I" + str(ROOT / RUNTIME), "-I" + str(work / "gen"), "-I" + str(work), "-c", p, "-o", o])
            return o, code, text
        with futures.ThreadPoolExecutor(8) as pool:
            built = list(pool.map(one, parts))
        for o, code, text in built:
            if code:
                raise Failed(("the translation" if o.stem.startswith("code_") else "it") + " does not build: " + "\n".join([l for l in text.splitlines() if "error" in l][:4]))
        test = work / ("instructions_test" + (".exe" if WINDOWS else ""))
        code, text = self.call([self.cxx, *(SANITIZE if self.sanitize else []), *[o for o, _, _ in built], *self.manifest_of_the_game(), "-o", test])
        if code:
            raise Failed("does not link: " + text[-300:])
        return self.run(test, 9000, ["8" if self.sanitize or self.overlay else "40"], work)

    def environment(self):
        """every MGSTT_ key the source names, against a player's: tests/environment"""
        keys = set()
        for p in sorted((ROOT / "game/src").rglob("*")):
            if p.suffix in (".cpp", ".h", ".inc"):
                keys |= set(re.findall(r'"(MGSTT_[A-Z0-9_]+)"', p.read_text(encoding="utf-8", errors="replace")))
        told = (ROOT / "DEVELOPMENT.md").read_text(encoding="utf-8").split("## Environment keys")[1].split("Every other")[0]
        program = self.build("environment", ["tests/environment/environment_test.cpp", RUNTIME + "/env.cpp"])
        done = 0
        for dev in ("", "0", "1"):
            code, text = self.call([program, dev or "0", *sorted(keys - {"MGSTT_DEV"})], self.folder, more={"MGSTT_DEV": dev})
            if code:
                raise Failed("MGSTT_DEV=%s: %s" % (dev, " | ".join([l for l in text.splitlines() if "FAIL" in l][:4]) or text[-300:]))
            done += int(re.search(r"(\d+) checks", text)[1])
        source = (ROOT / "game/src/common/environment.h").read_text(encoding="utf-8")
        rows = re.findall(r"`(MGSTT_\w+)(\*?)`", told)
        untold = [k for k in re.findall(r'"(MGSTT_\w+)",', source) if not any(k == r or (more and k.startswith(r)) for r, more in rows)]
        if untold:
            raise Failed("DEVELOPMENT.md does not tell of a player's " + ", ".join(untold))
        if done < 1500:
            raise Failed("made %d checks of at least 1500" % done)
        return done

    def launcher(self, group):
        instead = [x for f in self.folder.glob("*.cs") for x in ("-Instead", f)] if self.overlay else []
        code, text = self.call(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", ROOT / "tests/run-launcher.ps1", "-Only", group, *instead], timeout=90 if self.overlay else 300)
        if "Compilation failed" in text:
            raise Failed("does not build: " + " | ".join([l for l in text.splitlines() if "error CS" in l][:3]))
        if code or "PASS " + group not in text:
            raise Failed(" | ".join([l for l in text.splitlines() if re.search("FAIL|rror|xception", l)][:3]) or text[-300:])
        return max((int(n) for n in re.findall(r"(\d+) (?:checks|rejection)|TOTAL (\d+)", text) for n in n if n), default=1)

    def release(self):
        """a release made, refused and published from made-up files: tests/release"""
        return self.run(sys.executable, 80, [ROOT / "tests/release/release_test.py", self.folder / "release-work", *(["--instead", self.folder] if self.overlay else [])])

    def gen_diff(self):
        """the report of what changed in the recompiler's output: tests/gen-diff"""
        return self.run(sys.executable, 6, [ROOT / "tests/gen-diff/gen_diff_test.py", self.folder / "gen-diff-work", *(["--instead", self.folder] if self.overlay else [])])

    def manifest(self):
        code, text = self.call([sys.executable, ROOT / "tests/recomplauncher/check.py", *(["--instead", self.folder] if self.overlay else [])])
        m = re.search(r"(\d+) settings, no errors", text)
        if code or not m:
            raise Failed(text[-300:])
        return int(m[1])


def tests(runner):
    all_ = {n: (lambda n=n: runner.cpp(n)) for n in CPP}
    all_["environment"] = runner.environment
    all_["gen-diff"] = runner.gen_diff
    all_["instructions"] = runner.instructions
    all_["recomplauncher"] = runner.manifest
    all_["release"] = runner.release
    for d in sorted(d for d in (ROOT / "tests").glob("launcher-*") if d.is_dir()):
        all_[d.name] = (lambda n=d.name: runner.launcher(n)) if WINDOWS else not_here("the launcher is Windows' own")
    for n in SHADERS:
        all_[n] = lambda n=n: runner.shader(n)
    return all_


def not_here(why):
    def f():
        raise NotRun(why)
    return f


def one(name, f):
    t = time.time()
    try:
        return name, "pass", f(), "", time.time() - t
    except NotRun as e:
        return name, "not run", 0, str(e), 0
    except (Failed, OSError) as e:
        return name, "FAIL", 0, str(e), time.time() - t


def mutants(names, jobs, folder, words=""):
    """a test that passes with a defect in the code it covers tests nothing; nor does one that fails without any"""
    rows = [m for m in json.loads((ROOT / "tests/mutants.json").read_text(encoding="utf-8")) if (not names or m["test"] in names) and words in m["why"]]
    if set(names) - {m["test"] for m in rows}:
        sys.exit("mutants.json has no defect for " + ", ".join(sorted(set(names) - {m["test"] for m in rows})))

    def without(name):
        work = Path(folder) / ("without-" + name)
        work.mkdir()
        (work / "overlay.json").write_text(json.dumps({"version": 0, "roots": []}), encoding="utf-8")
        state, why = one(name, tests(Runner(work, overlay=str(work / "overlay.json")))[name])[1:4:2]
        shutil.rmtree(work, ignore_errors=True)
        return state, why

    def try_(i):
        m = rows[i]
        state, why = clean[m["test"]].result()
        if state == "FAIL":
            return m, "FAIL", "fails without it too: " + why
        work = Path(folder) / ("m%03d" % i)
        work.mkdir()
        source = ROOT / m["file"]
        text = source.read_text(encoding="utf-8-sig")
        places = list(re.finditer(r"\s+".join(map(re.escape, m["from"].split())), text))  # (however the lines are broken)
        if len(places) != 1:
            return m, "FAIL", "%d places to put it in" % len(places)
        (work / source.name).write_text(text[:places[0].start()] + m["to"] + text[places[0].end():], encoding="utf-8")
        overlay = {"version": 0, "case-sensitive": "false", "roots": [{"type": "file", "name": str(source), "external-contents": str(work / source.name)}]}
        (work / "overlay.json").write_text(json.dumps(overlay), encoding="utf-8")
        _, state, _, why, _ = one(m["test"], tests(Runner(work, overlay=str(work / "overlay.json")))[m["test"]])
        shutil.rmtree(work, ignore_errors=True)
        if state == "FAIL" and (not re.match("(it )?does not build", why)):
            return m, "caught", why
        return m, "not run" if state == "not run" else "FAIL", "the test passed with it" if state == "pass" else why
    with futures.ThreadPoolExecutor(jobs) as pool:
        clean = {n: pool.submit(without, n) for n in sorted({m["test"] for m in rows})}  # (first in the queue: none waits for a later one)
        return list(pool.map(try_, range(len(rows))))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("names", nargs="*")
    ap.add_argument("--sanitize", action="store_true")
    ap.add_argument("--mutants", action="store_true")
    ap.add_argument("--only", nargs="+", default=[], metavar="START")
    ap.add_argument("--defect", default="")
    ap.add_argument("--jobs", type=int, default=max(2, (os.cpu_count() or 4) // 3))
    ap.add_argument("--keep", type=Path)
    ap.add_argument("--json", type=Path)
    o = ap.parse_args()
    if o.only:
        o.names += [n for n in tests(Runner(".")) if n.startswith(tuple(o.only))]
        if not o.names:
            sys.exit("no test begins so: " + ", ".join(o.only))
    folder = o.keep or Path(tempfile.mkdtemp(prefix="mgstt tests \u00e9\u65e5 "))
    folder.mkdir(parents=True, exist_ok=True)
    t = time.time()
    try:
        if o.mutants:
            rows = mutants(o.names, o.jobs, folder, o.defect)
            for m, state, why in rows:
                print("%-8s %-14s %s | %s" % (state, m["test"], m["why"], why.replace("\n", " ")[:150]))
            bad = sum(s == "FAIL" for _, s, _ in rows)
            print("%d defects put in, %d caught, %d missed, %.0f s" % (len(rows), sum(s == "caught" for _, s, _ in rows), bad, time.time() - t))
            result = [{"test": m["test"], "why": m["why"], "state": s, "seen": w} for m, s, w in rows]
        else:
            all_ = tests(Runner(folder, o.sanitize))
            unknown = set(o.names) - set(all_)
            if unknown:
                sys.exit("no such test: " + ", ".join(sorted(unknown)))
            with futures.ThreadPoolExecutor(o.jobs) as pool:
                rows = list(pool.map(lambda n: one(n, all_[n]), o.names or all_))
            for name, state, checks, why, s in rows:
                print("%-8s %-24s %6s checks %5.1f s  %s" % (state, name, checks or "-", s, why.replace("\n", " ")[:300]))
            bad = sum(r[1] == "FAIL" for r in rows)
            print("%d pass, %d fail, %d not run here, %.0f s" % (sum(r[1] == "pass" for r in rows), bad, sum(r[1] == "not run" for r in rows), time.time() - t))
            result = [dict(zip(("test", "state", "checks", "why", "seconds"), r)) for r in rows]
        if o.json:
            o.json.write_text(json.dumps(result, indent=1, ensure_ascii=False), encoding="utf-8")
        return 1 if bad else 0
    finally:
        if not o.keep:
            shutil.rmtree(folder, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
