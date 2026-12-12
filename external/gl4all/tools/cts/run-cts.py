#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
"""Run Khronos VK-GL-CTS (glcts) on GL4ALL to completion, surviving crashes and hangs.

  run-cts.py --cts <CTS build dir> [--suite NAME ...] [--tag TAG] [--jobs N]
             [--only REGEX] [--limit N] [--resume] [--min-battery PCT]

Suites: gl45 (KHR-GL45), gl45-gtf (GTF-GL45), gl45-es3, gl45-es31 (dEQP on a
desktop context), gl45-single (KHR-Single-GL45), gl45-noctx (KHR-NoContext), es2, es3, es31 (dEQP on an ES context: mostly tests the driver).
CTS must be built with DEQP_TARGET=x11_egl. Results go to <build>/cts/<TAG>/:
<suite>.results (case<TAB>status), <suite>.log. A crashing or hung case is recorded
and the run continues with the next one. Uses $DISPLAY, else a private Xvfb :9.
"""
import argparse, collections, os, re, signal, subprocess, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
STATUSES = ("Pass", "Fail", "NotSupported", "QualityWarning", "CompatibilityWarning",
            "Waived", "InternalError", "Crash", "ResourceError", "Timeout", "NotBuilt")
K = "external/openglcts/data/gl_cts/data/mustpass"
SUITES = {
    "gl45":      ("external/openglcts/modules/glcts", f"{K}/gl/khronos_mustpass/main/gl45-main.txt"),
    "gl45-gtf":  ("external/openglcts/modules/glcts", f"{K}/gl/khronos_mustpass/main/gl45-gtf-main.txt"),
    "gl45-es3":  ("external/openglcts/modules/glcts", f"{K}/gl/aosp_mustpass/main/gl45-es3-main.txt"),
    "gl45-es31": ("external/openglcts/modules/glcts", f"{K}/gl/aosp_mustpass/main/gl45-es31-main.txt"),
    "gl45-single": ("external/openglcts/modules/glcts",
                    f"{K}/gl/khronos_mustpass_single/main/gl45-khr-single.txt"),
    "gl45-noctx": ("external/openglcts/modules/glcts",
                   f"{K}/gl/khronos_mustpass_noctx/main/gl45-khr-main.txt"),
    "es2":       ("modules/gles2/deqp-gles2", None),
    "es3":       ("modules/gles3/deqp-gles3", None),
    "es31":      ("modules/gles31/deqp-gles31", None),
}

stop = threading.Event()
lock = threading.Lock()


def battery_guard(min_pct, say):
    while not stop.wait(60):
        try:
            s = subprocess.run(["termux-battery-status"], capture_output=True, text=True, timeout=20).stdout
        except (OSError, subprocess.SubprocessError):
            return
        m = re.search(r'"percentage":\s*(\d+)', s)
        if m and "UNPLUGGED" in s and int(m.group(1)) <= min_pct:
            say(f"battery {m.group(1)}% unplugged: stopping (continue later with --resume)")
            stop.set()


def run_shard(idx, exe, cwd, cases, base, env, a, results, say):
    todo = list(cases)
    run = 0
    cfg = ["--deqp-surface-type=fbo", "--deqp-gl-config-name=rgba8888d24s8ms0",
           "--deqp-surface-width=256", "--deqp-surface-height=256",
           "--deqp-log-images=disable", "--deqp-log-shader-sources=disable",
           "--deqp-watchdog=disable"]
    while todo and not stop.is_set():
        part, log = f"{base}.{idx}.part", f"{base}.{idx}.out"
        with open(part, "w") as f:
            f.write("\n".join(todo) + "\n")
        qpa = f"{base}.{idx}.{run}.qpa" if a.keep_qpa else "/dev/null"
        with open(log, "w") as lg:
            p = subprocess.Popen([exe, f"--deqp-caselist-file={part}", f"--deqp-log-filename={qpa}"] + cfg,
                                 cwd=cwd, env=env, stdout=lg, stderr=subprocess.STDOUT,
                                 start_new_session=True)
            hung = False
            while p.poll() is None:
                time.sleep(1)
                if stop.is_set() or time.time() - os.path.getmtime(log) > a.case_timeout:
                    hung = not stop.is_set()
                    os.killpg(p.pid, signal.SIGKILL)
                    p.wait()
        current, got = None, {}
        for line in open(log, errors="ignore"):
            m = re.match(r"Test case '([^']+)'", line)
            if m:
                current = m.group(1)
            elif current and line.strip().split(" ")[0] in STATUSES:
                got[current] = line.strip()
                current = None
        if current and not stop.is_set():
            got[current] = "Timeout (no output)" if hung else f"Crash (exit {p.returncode})"
        elif not got and not stop.is_set() and todo:
            # a clean exit without running anything: the case is not in this build
            got[todo[0]] = ("NotBuilt" if p.returncode == 0 else f"Crash (no progress, exit {p.returncode})")
        with lock:
            results.update(got)
            with open(f"{base}.results", "a") as f:
                f.writelines(f"{k}\t{v}\n" for k, v in got.items())
        todo = [c for c in todo if c not in got]
        run += 1
        if got and any(v.startswith(("Crash", "Timeout")) for v in got.values()):
            say(f"  shard {idx}: {[k for k, v in got.items() if v.startswith(('Crash', 'Timeout'))][-1]} "
                f"{list(got.values())[-1]}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cts", required=True)
    ap.add_argument("--suite", action="append", choices=SUITES)
    ap.add_argument("--caselist", help="use this list instead of the suite's own list")
    ap.add_argument("--tag", default=time.strftime("%Y%m%d-%H%M"))
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--only", help="only cases matching this regex")
    ap.add_argument("--limit", type=int, help="only every Nth case, for a quick sample")
    ap.add_argument("--resume", action="store_true", help="skip cases already in the results")
    ap.add_argument("--keep-qpa", action="store_true")
    ap.add_argument("--case-timeout", type=float, default=180, help="seconds without output before killing")
    ap.add_argument("--min-battery", type=int, default=20)
    ap.add_argument("--build", default=os.path.join(HERE, "..", "..", "build"))
    a = ap.parse_args()

    build = os.path.abspath(a.build)
    out = os.path.join(build, "cts", a.tag)
    os.makedirs(out, exist_ok=True)
    shim = os.path.join(build, "cts", "redirect_dlopen.so")
    subprocess.run(["cc", "-O1", "-shared", "-fPIC", os.path.join(HERE, "redirect_dlopen.c"), "-o", shim, "-ldl"],
                   check=True)

    logf = open(os.path.join(out, "run.log"), "a")

    def say(msg):
        line = time.strftime("%m-%d %H:%M:%S ") + msg
        print(line, flush=True)
        logf.write(line + "\n")
        logf.flush()

    env = dict(os.environ, LD_PRELOAD=shim, __GLX_VENDOR_LIBRARY_NAME="gl4all", GL4ALL_SHADER_CACHE="0",
               __EGL_VENDOR_LIBRARY_FILENAMES=os.path.join(build, "glvnd", "egl_vendor.json"),
               LD_LIBRARY_PATH=f"{build}:{os.path.join(build, 'glvnd')}")
    xvfb = None
    if "DISPLAY" not in env:
        xvfb = subprocess.Popen(["Xvfb", ":9", "-screen", "0", "1600x900x24", "-noreset"],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        env["DISPLAY"] = ":9"
        time.sleep(2)

    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    threading.Thread(target=battery_guard, args=(a.min_battery, say), daemon=True).start()
    try:
        for suite in a.suite or ["gl45"]:
            rel, lst = SUITES[suite]
            exe = os.path.join(a.cts, rel)
            cwd = os.path.dirname(exe)
            caselist = a.caselist or (os.path.join(os.path.dirname(a.cts.rstrip("/")), lst.replace(K, "external/openglcts/data/gl_cts/data/mustpass")) if lst else None)
            if not caselist:
                sys.exit(f"{suite}: pass --caselist")
            cases = [l.strip() for l in open(caselist) if l.strip()]
            if a.only:
                cases = [c for c in cases if re.search(a.only, c)]
            if a.limit:
                cases = cases[::a.limit]
            base = os.path.join(out, suite)
            results = {}
            if a.resume and os.path.exists(f"{base}.results"):
                for l in open(f"{base}.results"):
                    k, _, v = l.rstrip("\n").partition("\t")
                    results[k] = v
                cases = [c for c in cases if c not in results]
            elif os.path.exists(f"{base}.results"):
                os.remove(f"{base}.results")
            say(f"{suite}: {len(cases)} cases, {a.jobs} jobs")
            t0 = time.time()
            threads = [threading.Thread(target=run_shard, args=(i, exe, cwd, cases[i::a.jobs], base, env, a, results, say))
                       for i in range(a.jobs)]
            for t in threads:
                t.start()
            for t in threads:
                t.join()
            c = collections.Counter(v.split(" ")[0] for v in results.values())
            say(f"{suite}: {sum(c.values())} done in {(time.time() - t0) / 60:.1f} min: "
                + ", ".join(f"{k}={v}" for k, v in c.most_common()))
            if stop.is_set():
                break
    finally:
        stop.set()
        if xvfb:
            xvfb.terminate()
            xvfb.wait()


if __name__ == "__main__":
    main()
