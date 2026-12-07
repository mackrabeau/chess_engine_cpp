#!/usr/bin/env python3
"""Engine-vs-engine matches through fastchess.

  py -3 testing/match.py setup                    # download fastchess, Stockfish, opening book
  py -3 testing/match.py dev HEAD                 # working tree vs last commit, SPRT
  py -3 testing/match.py dev main --tc 10+0.1     # working tree vs main
  py -3 testing/match.py dev sf:1500 --games 200  # vs Stockfish limited to ~1500 Elo
  py -3 testing/match.py dev sf:skill3            # vs Stockfish "Skill Level" 3
  py -3 testing/match.py HEAD~3 path/to/other.exe,Threads=1

(on macOS use python3 instead of py -3)

Engine specs:
  dev                 the working tree (built with make, copied to match_data/engines/dev)
  <git ref>           any commit/branch/tag, built once in a temporary worktree and cached by hash
  sf | sf:<elo> | sf:skill<N>
                      Stockfish, full strength / UCI_LimitStrength+UCI_Elo / Skill Level N
  <path>              any UCI engine binary
Append ,Name=Value to any spec to set UCI options, e.g. "sf:1800,Hash=64".

SPRT is on by default when neither side is Stockfish or an external binary; otherwise a fixed
number of games is played (--games). Everything generated lives in testing/match_data/ (git-ignored).
Arguments after "--" are passed to fastchess unchanged.
"""
import argparse
import datetime
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "testing" / "match_data"
ENGINES = DATA / "engines"
TOOLS = DATA / "tools"
RUNS = DATA / "runs"
IS_WIN = os.name == "nt"
EXE = ".exe" if IS_WIN else ""
BOOK_NAME = "8moves_v3.pgn"
BOOK_URL = "https://raw.githubusercontent.com/official-stockfish/books/master/8moves_v3.pgn.zip"


def die(msg):
    print(f"error: {msg}", file=sys.stderr)
    sys.exit(1)


def run(cmd, **kw):
    print("$ " + " ".join(str(c) for c in cmd), flush=True)
    res = subprocess.run([str(c) for c in cmd], **kw)
    if res.returncode != 0:
        die(f"command failed with exit code {res.returncode}")
    return res


def git(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True)


def make_cmd():
    for m in ("make", "mingw32-make"):
        path = shutil.which(m)
        if path:
            return path
    die("neither make nor mingw32-make is on PATH")


def build_in(src_dir):
    jobs = str(max(1, (os.cpu_count() or 2) - 1))
    run([make_cmd(), "-C", src_dir, f"-j{jobs}", "engine"])
    exe = Path(src_dir) / f"engine{EXE}"
    if not exe.is_file():
        die(f"build finished but {exe} is missing")
    return exe


# ---------------------------------------------------------------- engine specs

def build_dev():
    exe = build_in(ROOT)
    ENGINES.mkdir(parents=True, exist_ok=True)
    out = ENGINES / f"dev{EXE}"
    try:
        shutil.copy2(exe, out)
    except PermissionError:
        die(f"can't overwrite {out}: is another match still using it?")
    sha = git("rev-parse", "--short=7", "HEAD").stdout.strip()
    dirty = git("status", "--porcelain", "--untracked-files=no").stdout.strip() != ""
    return out, f"dev-{sha}{'-dirty' if dirty else ''}"


def build_ref(ref):
    res = git("rev-parse", "--verify", "--quiet", f"{ref}^{{commit}}")
    if res.returncode != 0:
        return None
    sha = res.stdout.strip()
    out = ENGINES / f"{sha[:12]}{EXE}"
    if out.is_file():
        print(f"using cached build of {ref} ({sha[:7]}): {out}")
        return out
    ENGINES.mkdir(parents=True, exist_ok=True)
    tmp = Path(tempfile.mkdtemp(prefix="engine-build-"))
    wt = tmp / "src"
    try:
        run(["git", "-C", ROOT, "worktree", "add", "--detach", wt, sha], capture_output=True)
        shutil.copy2(build_in(wt), out)
    finally:
        git("worktree", "remove", "--force", str(wt))
        shutil.rmtree(tmp, ignore_errors=True)
        git("worktree", "prune")
    return out


def find_tool(kind, override, env_var, patterns):
    for cand in (override, os.environ.get(env_var)):
        if cand:
            if not Path(cand).is_file():
                die(f"{kind} not found at {cand}")
            return Path(cand).resolve()
    tool_dir = TOOLS / kind
    if tool_dir.is_dir():
        for pat in patterns:
            hits = sorted(p for p in tool_dir.rglob(pat) if p.is_file())
            if hits:
                return hits[0]
    on_path = shutil.which(kind)
    if on_path:
        return Path(on_path)
    die(f"{kind} not found: run `match.py setup`, put it on PATH, set {env_var}, or pass --{kind}")


def find_stockfish(args):
    return find_tool("stockfish", args.stockfish, "STOCKFISH",
                     ["stockfish*.exe"] if IS_WIN else ["stockfish-*", "stockfish"])


def resolve(spec, args):
    """Returns dict(name, cmd, options, ours)."""
    base, *opt_parts = spec.split(",")
    options = {}
    for part in opt_parts:
        if "=" not in part:
            die(f"bad option '{part}' in '{spec}' (expected Name=Value)")
        k, v = part.split("=", 1)
        options[k.strip()] = v.strip()

    sf = re.fullmatch(r"(?:sf|stockfish)(?::(full|\d+|skill-?\d+))?", base, re.I)
    if sf:
        level = (sf.group(1) or "full").lower()
        opts = {"Threads": "1", "Hash": str(args.hash)}
        if level.isdigit():
            elo = int(level)
            if not 1320 <= elo <= 3190:
                die("Stockfish UCI_Elo must be 1320..3190; use sf:skill<0-20> for weaker play")
            opts.update({"UCI_LimitStrength": "true", "UCI_Elo": str(elo)})
            name = f"sf-{elo}"
        elif level.startswith("skill"):
            opts["Skill Level"] = level.replace("skill", "").lstrip("-")
            name = f"sf-skill{opts['Skill Level']}"
        else:
            name = "sf"
        opts.update(options)
        return dict(name=name, cmd=find_stockfish(args), options=opts, ours=False)

    if base == "dev":
        exe, name = build_dev()
        ours = True
    elif Path(base).is_file():
        exe, name, ours = Path(base).resolve(), Path(base).stem, False
    else:
        exe = build_ref(base)
        if exe is None:
            die(f"'{base}' is not dev, a Stockfish spec, a file, or a git ref")
        name = f"{base}-{exe.stem[:7]}" if not base.startswith(exe.stem[:7]) else exe.stem[:7]
        name = re.sub(r"[^\w.\-~^]", "_", name)
        ours = True
    opts = {"Hash": str(args.hash)} if ours else {}
    opts.update(options)
    return dict(name=name, cmd=exe, options=opts, ours=ours)


# ---------------------------------------------------------------- setup

def gh_asset(repo, want):
    with urllib.request.urlopen(f"https://api.github.com/repos/{repo}/releases/latest") as r:
        rel = json.load(r)
    names = [a["name"] for a in rel["assets"]]
    for a in rel["assets"]:
        if want(a["name"]):
            return rel["tag_name"], a["browser_download_url"]
    die(f"no matching asset in {repo} {rel['tag_name']}: {names}")


def download_extract(url, dest):
    print(f"downloading {url}")
    with urllib.request.urlopen(url) as r:
        blob = r.read()
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    if url.endswith(".zip"):
        zipfile.ZipFile(io.BytesIO(blob)).extractall(dest)
    else:
        tarfile.open(fileobj=io.BytesIO(blob)).extractall(dest)
    if not IS_WIN:
        for p in dest.rglob("*"):
            if p.is_file() and not p.suffix:
                p.chmod(p.stat().st_mode | 0o111)


def setup(_args):
    machine = os.uname().machine if hasattr(os, "uname") else os.environ.get("PROCESSOR_ARCHITECTURE", "")
    arm = machine.lower() in ("arm64", "aarch64")
    if IS_WIN:
        fc_want = lambda n: n == ("fastchess-windows-arm64.zip" if arm else "fastchess-windows-x86-64.zip")
        sf_want = lambda n: n.startswith("stockfish-windows-" + ("arm64" if arm else "x86-64")) and n.endswith(".zip")
    elif sys.platform == "darwin":
        fc_want = lambda n: n == ("fastchess-mac-arm64.tar" if arm else "fastchess-mac-x86-64.tar")
        sf_want = lambda n: n.startswith("stockfish-macos-") and ("universal" in n or ("m1" in n) == arm)
    else:
        fc_want = lambda n: n == ("fastchess-linux-arm64.tar" if arm else "fastchess-linux-x86-64.tar")
        sf_want = lambda n: n.startswith("stockfish-linux-" + ("arm64" if arm else "x86-64"))

    tag, url = gh_asset("Disservin/fastchess", fc_want)
    download_extract(url, TOOLS / "fastchess")
    print(f"fastchess {tag}: {find_tool('fastchess', None, 'FASTCHESS', fastchess_patterns())}")

    tag, url = gh_asset("official-stockfish/Stockfish", sf_want)
    download_extract(url, TOOLS / "stockfish")
    print(f"Stockfish {tag}: {find_stockfish(argparse.Namespace(stockfish=None))}")

    download_extract(BOOK_URL, TOOLS / "books")
    print(f"book: {TOOLS / 'books' / BOOK_NAME}")


def fastchess_patterns():
    return ["fastchess*.exe"] if IS_WIN else ["fastchess"]


# ---------------------------------------------------------------- match

def match(args):
    fastchess = find_tool("fastchess", args.fastchess, "FASTCHESS", fastchess_patterns())
    a = resolve(args.a, args)
    b = resolve(args.b, args)
    if a["name"] == b["name"]:
        a["name"] += "-A"
        b["name"] += "-B"
    if a["cmd"].resolve() == b["cmd"].resolve() and a["options"] == b["options"]:
        print("warning: both sides are the same binary with the same options", file=sys.stderr)

    sprt = args.sprt if args.sprt is not None else (a["ours"] and b["ours"])

    book = Path(args.book).resolve() if args.book else TOOLS / "books" / BOOK_NAME
    if not args.no_book and not book.is_file():
        die(f"opening book {book} missing: run `match.py setup`, pass --book, or --no-book "
            "(without a book, games between deterministic engines repeat)")

    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    run_dir = RUNS / f"{stamp}_{a['name']}_vs_{b['name']}"
    run_dir.mkdir(parents=True)

    cmd = [str(fastchess)]
    for e in (a, b):
        cmd += ["-engine", f"cmd={e['cmd']}", f"name={e['name']}"]
        cmd += [f"option.{k}={v}" for k, v in e["options"].items()]
    cmd += ["-each", "proto=uci", f"tc={args.tc}"]
    if args.timemargin:
        cmd.append(f"timemargin={args.timemargin}")
    rounds = args.max_games // 2 if sprt else args.games // 2
    cmd += ["-rounds", str(max(1, rounds)), "-games", "2", "-repeat",
            "-concurrency", str(args.concurrency),
            "-pgnout", f"file={run_dir / 'games.pgn'}",
            "-ratinginterval", str(args.report_every)]
    if not args.no_book:
        fmt = "pgn" if book.suffix.lower() == ".pgn" else "epd"
        cmd += ["-openings", f"file={book}", f"format={fmt}", "order=random"]
    if not args.no_adjudication:
        cmd += ["-draw", "movenumber=40", "movecount=8", "score=10",
                "-resign", "movecount=3", "score=600"]
    if sprt:
        cmd += ["-sprt", f"elo0={args.elo0}", f"elo1={args.elo1}", "alpha=0.05", "beta=0.05",
                "model=normalized"]
    cmd += args.extra

    (run_dir / "command.txt").write_text(subprocess.list2cmdline(cmd) + "\n", encoding="utf-8")
    print(f"\n{a['name']} vs {b['name']}  tc={args.tc}  concurrency={args.concurrency}  "
          + (f"SPRT [{args.elo0}, {args.elo1}] nElo, max {args.max_games} games" if sprt
             else f"{2 * max(1, rounds)} games"))
    print(f"output: {run_dir}\n", flush=True)
    if args.dry_run:
        print(subprocess.list2cmdline(cmd))
        return

    # binaries built from old commits may link MinGW's runtime dynamically
    env = os.environ.copy()
    gxx = shutil.which("g++")
    if gxx:
        env["PATH"] = os.path.dirname(gxx) + os.pathsep + env.get("PATH", "")

    # fastchess warns (4 lines each) when bestmove isn't the first move of the last PV. Our engine
    # does that by design when it plays a move from an interrupted iteration, so keep those
    # warnings in log.txt but off the console.
    pv_warnings = 0
    hiding = False

    def pump(proc, log):
        nonlocal pv_warnings, hiding
        for line in proc.stdout:
            log.write(line)
            if line.startswith("Warning; Bestmove does not match"):
                pv_warnings += 1
                hiding = True
                continue
            if hiding and line.startswith(("Info; ", "Position; ", "Moves; ")):
                continue
            hiding = False
            sys.stdout.write(line)

    with open(run_dir / "log.txt", "w", encoding="utf-8") as log:
        # cwd=run_dir: fastchess autosaves its state to ./config.json (resume with -config file=...)
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, cwd=run_dir,
                                text=True, encoding="utf-8", errors="replace", bufsize=1)
        try:
            pump(proc, log)
            proc.wait()
        except KeyboardInterrupt:
            print("\ninterrupted, waiting for fastchess to print the final result...")
            try:
                pump(proc, log)
                proc.wait(timeout=30)
            except (KeyboardInterrupt, subprocess.TimeoutExpired):
                proc.kill()
    if pv_warnings:
        print(f"\n({pv_warnings} 'bestmove does not match PV' warnings hidden, see log.txt)")
    print(f"\nPGN and log: {run_dir}")
    if b["name"].startswith("sf-") and b["name"][3:].isdigit():
        print(f"Elo diff above is relative to {b['name']}. Stockfish's UCI_Elo is calibrated at "
              "longer time controls, so treat the absolute number as a rough guide.")
    sys.exit(proc.returncode)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    argv = sys.argv[1:]
    extra = []
    if "--" in argv:
        i = argv.index("--")
        argv, extra = argv[:i], argv[i + 1:]

    if argv[:1] == ["setup"]:
        return setup(None)

    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("a", nargs="?", default="dev", help="first engine (default: dev)")
    p.add_argument("b", nargs="?", default="HEAD", help="second engine (default: HEAD)")
    p.add_argument("--tc", default="8+0.08", help="time control, seconds+increment (default 8+0.08)")
    p.add_argument("--concurrency", type=int, default=max(1, (os.cpu_count() or 2) // 2),
                   help="games in parallel (default: half the logical CPUs)")
    p.add_argument("--games", type=int, default=200, help="games for a non-SPRT match (default 200)")
    p.add_argument("--sprt", dest="sprt", action="store_true", default=None, help="force SPRT")
    p.add_argument("--no-sprt", dest="sprt", action="store_false", help="fixed number of games instead")
    p.add_argument("--elo0", type=float, default=0, help="SPRT H0, normalized Elo (default 0)")
    p.add_argument("--elo1", type=float, default=10, help="SPRT H1, normalized Elo (default 10)")
    p.add_argument("--max-games", type=int, default=20000, help="SPRT game cap (default 20000)")
    p.add_argument("--hash", type=int, default=16, help="Hash MB for each engine (default 16)")
    p.add_argument("--timemargin", type=int, default=0,
                   help="ms an engine may overrun its clock before losing on time")
    p.add_argument("--book", help=f"opening book (.pgn or .epd); default match_data/tools/books/{BOOK_NAME}")
    p.add_argument("--no-book", action="store_true", help="start every game from the start position")
    p.add_argument("--no-adjudication", action="store_true", help="play every game to the end")
    p.add_argument("--report-every", type=int, default=10, help="print standings every N games")
    p.add_argument("--fastchess", help="path to fastchess (else $FASTCHESS, match_data/tools, PATH)")
    p.add_argument("--stockfish", help="path to Stockfish (else $STOCKFISH, match_data/tools, PATH)")
    p.add_argument("--dry-run", action="store_true", help="build engines and print the command only")
    args = p.parse_args(argv)
    args.extra = extra
    match(args)


if __name__ == "__main__":
    main()
