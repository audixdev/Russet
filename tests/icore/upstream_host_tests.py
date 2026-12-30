#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds and runs iDroid's host tests (tests/host, from the source the flake pins) against icore/, on this machine.

upstream_host_tests.py IDROID ICORE BUILD [--all] [NAME]...

The tests and how each is built are read from iDroid's own scripts/test-host.sh. That builds them for arm64, where the
kernel runs guest code natively; the ones in not_here.txt need that, or Android, and are left out unless --all is
given. Exits 1 when one that should pass does not."""
import concurrent.futures as cf, os, pathlib, re, shlex, shutil, subprocess, sys, tempfile

args = [a for a in sys.argv[1:] if a != "--all"]
everything = "--all" in sys.argv
idroid, icore, build = (pathlib.Path(a).resolve() for a in args[:3])
only = set(args[3:])
here = pathlib.Path(__file__).resolve().parent
skip = {l.split()[0] for l in (here / "not_here.txt").read_text().splitlines() if l.strip() and not l.startswith("#")}

# socktest wants the loopback's IPv6 address.
v6 = pathlib.Path("/proc/sys/net/ipv6/conf/lo/disable_ipv6")
if not v6.exists() or v6.read_text().strip() == "1":
    print("socktest left out: IPv6 is off on this computer")
    skip.add("socktest")

# The tests include the kernel's files by relative paths, so the tree is laid out as iDroid's.
tree = build / "tree"
shutil.rmtree(tree, ignore_errors=True)
tree.mkdir(parents=True)
for d in ("tests/host", "tests/guest", "guest", "gpu", "app/jni", "app/src"):
    if (idroid / d).is_dir():
        shutil.copytree(idroid / d, tree / d, copy_function=shutil.copyfile)
subprocess.run(["chmod", "-R", "u+w", str(tree)], check=True)
shutil.copytree(icore, tree / "kernel", copy_function=shutil.copyfile)

# The two arm64 names that have a plain counterpart
for f in (tree / "tests/host").glob("*.cpp"):
    text = f.read_text()
    new = text.replace('"yield"', '"pause"').replace("uc_mcontext.pc", "uc_mcontext.gregs[REG_RIP]")
    if new != text: f.write_text(new)

script = (idroid / "scripts/test-host.sh").read_text().replace("\\\n", " ")
tests = {}
for line in script.splitlines():
    line = line.strip()
    m = re.match(r"link_test (\w+)\s+(.*)", line)
    if m and m[1] != "$@":
        tests[m[1]] = shlex.split(m[2].replace("$OBJ/", "@OBJ@/").replace('"', ""))
    m = re.match(r"link_syscall_test (\w+)\s*(.*)", line)
    if m:
        tests[m[1]] = shlex.split(m[2]) + [f"tests/host/{m[1]}.cpp", "@ALL@"]

obj = build / "obj"
obj.mkdir(exist_ok=True)
libc = os.environ.get("RUSSET_STATIC_LIBC")
flags = ("-std=gnu++20 -O2 -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -pthread -mcx16 "
         "-fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -w").split()
jobs = max(2, (os.cpu_count() or 4) * 3 // 4)

def run(cmd, **k):
    return subprocess.run(cmd, cwd=tree, capture_output=True, text=True, errors="replace", **k)

def compile_object(name):
    out, src = obj / f"{name}.o", icore / f"{name}.cpp"
    newest = max(p.stat().st_mtime for p in [src, *icore.glob("*.h")])
    if not out.exists() or out.stat().st_mtime < newest:
        r = run(["clang++", *flags, "-c", f"kernel/{name}.cpp", "-o", str(out)])
        if r.returncode: return name, r.stderr
    return name, None

chosen = {n: a for n, a in tests.items() if (n in only if only else everything or n not in skip)}
needed = sorted({m for a in chosen.values() for m in re.findall(r"@OBJ@/(\w+)\.o", " ".join(a))})

subprocess.run(["clang++", *flags, "-c", str(here / "stand_ins.cpp"), "-o", str(obj / "stand_ins.o")], check=True)

def one(item):
    name, words = item
    if "@ALL@" in words: return name, "build", "needs the whole kernel, entry.S included"
    words = [w.replace("@OBJ@", str(obj)) for w in words if w != "kernel/entry.S"]
    exe = build / "bin" / name
    exe.parent.mkdir(exist_ok=True)
    r = run(["clang++", *flags, "-static", *([f"-L{libc}/lib"] if libc else []), "-Wl,--gc-sections", *words, str(obj / "stand_ins.o"), "-o", str(exe)])
    if r.returncode: return name, "build", r.stderr
    # Short: the tests make Unix sockets in it, whose paths hold 107 characters
    temporary = tempfile.TemporaryDirectory(prefix="ru-", ignore_cleanup_errors=True)
    work = pathlib.Path(temporary.name)
    try:
        r = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, errors="replace", timeout=60,
                           stdin=subprocess.DEVNULL, env={**os.environ, "TMPDIR": str(work)})
    except subprocess.TimeoutExpired:
        return name, "timeout", ""
    finally:
        temporary.cleanup()
    return name, "ok" if r.returncode == 0 else f"exit {r.returncode}", (r.stdout + r.stderr)[-1500:]

with cf.ThreadPoolExecutor(jobs) as pool:
    broken = {n: e for n, e in pool.map(compile_object, needed) if e}
    for n, e in broken.items(): print(f"object {n}:\n{e[-1500:]}")
    results = list(pool.map(one, chosen.items()))
bad = [r for r in results if r[1] != "ok"]
for name, state, text in bad:
    errors = [l for l in text.splitlines() if re.search(r"error|undefined|FAIL|fail|assert", l)] or text.splitlines()[-3:]
    print(f"{name}: {state}\n    " + "\n    ".join(l[:220] for l in errors[:4]))
print(f"{len(results) - len(bad)} of {len(results)} passed; {len(tests) - len(chosen)} left out")
sys.exit(bool(bad))
