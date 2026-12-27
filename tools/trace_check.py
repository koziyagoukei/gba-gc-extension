#!/usr/bin/env python3
"""Checks one battle_trace run against its base run (M4-B1d-0a).

  trace_check.py HEAD_OUT BASE_OUT --exit RC --base-exit RC --version V [--feature NAME] [--seeds N]
                 [--refused-format F]

Prints one table row and exits 1 when the run must not count as a pass:
an exit code other than 0, a planned count not met (no lines, fewer lines, a
missing summary = a run that stopped early), a duplicated or unknown battle
line, a line of another request version, a battle that did not start, a
battle that neither ended nor reached the 60-turn cap, a feature corpus whose
feature never acted (in total or in one of the four formats), or any line
that differs from the base run (the base must itself pass the same checks).

--refused-format F[,F] (M4-B1d-b, the e7 corpus: Rotation refuses the V24 action
limits) turns format F around: every battle of F must be refused at the start
(init != 0); a battle of F that starts fails the run. The other formats are
checked as usual, and format F is left out of the per-format feature check.
The e8 corpus (M4-B1i) refuses Triple and Rotation: --refused-format 3,4.
"""
import argparse, re, sys

FORMATS = 4
LINE = re.compile(r"^(?:v=(\d+) )?f=(\d+) s=(\d+) bytes=(\d+) wire=\w+ init=(-?\d+) events=\w+ state=\w+ "
                  r"turns=(\d+) outcome=(\d+)(?: feat=(\d+))?$")


def check(path, rc, version, feature, seeds, refused=()):
    problems, rows = [], {}
    try:
        text = open(path, encoding="utf-8", errors="replace").read().splitlines()
    except OSError as e:
        return ["cannot read %s: %s" % (path, e)], {}, {}
    if rc != 0:
        problems.append("exit %d" % rc)
    summary = [l for l in text if l.startswith("battles=")]
    body = [l for l in text if not l.startswith("battles=")]
    for l in body:
        m = LINE.match(l)
        if not m:
            problems.append("unexpected line: %s" % l[:80])
            continue
        v, f, s = m.group(1), int(m.group(2)), int(m.group(3))
        if feature and (v is None or int(v) != version):
            problems.append("line of version %s in a V%d run" % (v, version))
        if (f, s) in rows:
            problems.append("duplicate battle f=%d s=%d" % (f, s))
        rows[(f, s)] = {"init": int(m.group(5)), "turns": int(m.group(6)), "outcome": int(m.group(7)),
                        "feat": int(m.group(8) or 0), "line": l}
    planned = FORMATS * seeds
    expected = {(f, s) for f in range(1, FORMATS + 1) for s in range(1, seeds + 1)}
    missing = expected - set(rows)
    if missing:
        problems.append("%d of %d planned battles missing" % (len(missing), planned))
    if set(rows) - expected:
        problems.append("battles outside the plan: %d" % len(set(rows) - expected))
    if len(summary) != 1:
        problems.append("summary line %s (stopped early?)" % ("missing" if not summary else "repeated"))
    run = {k: r for k, r in rows.items() if k[0] not in refused}
    stats = {"planned": planned, "lines": len(rows), "started": sum(r["init"] == 0 for r in run.values()),
             "completed": sum(r["outcome"] != 0 for r in run.values()),
             "capped": sum(r["outcome"] == 0 and r["turns"] >= 60 for r in run.values()),
             "feature": sum(r["feat"] for r in rows.values()),
             "refused": sum(r["init"] != 0 for k, r in rows.items() if k[0] in refused)}
    if stats["started"] != len(run):
        problems.append("%d battles refused at the start" % (len(run) - stats["started"]))
    if stats["completed"] + stats["capped"] != len(run):
        problems.append("%d battles neither ended nor reached the cap" % (len(run) - stats["completed"] - stats["capped"]))
    if refused:
        expected_refused = sum(1 for k in expected if k[0] in refused)
        if stats["refused"] != expected_refused:
            problems.append("format %s: %d of %d battles refused" % (",".join(map(str, refused)), stats["refused"], expected_refused))
    if summary:
        m = re.search(r"battles=(\d+)", summary[0])
        if not m or int(m.group(1)) != len(rows):
            problems.append("summary counts %s battles, %d lines" % (m.group(1) if m else "?", len(rows)))
        m = re.search(r"feature_events=(\d+)", summary[0])
        if feature and (not m or int(m.group(1)) != stats["feature"]):
            problems.append("summary feature_events differs from the lines")
    if feature:
        if stats["feature"] == 0:
            problems.append("the feature never acted")
        for f in range(1, FORMATS + 1):
            if f in refused:
                continue
            if not any(r["feat"] for (ff, _), r in rows.items() if ff == f):
                problems.append("the feature never acted in format %d" % f)
    return problems, rows, stats


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("head")
    ap.add_argument("base")
    ap.add_argument("--exit", type=int, required=True)
    ap.add_argument("--base-exit", type=int, required=True)
    ap.add_argument("--version", type=int, required=True)
    ap.add_argument("--feature", default="")
    ap.add_argument("--seeds", type=int, default=300)
    ap.add_argument("--refused-format", type=lambda t: tuple(int(x) for x in t.split(",")), default=())
    a = ap.parse_args()
    problems, rows, stats = check(a.head, a.exit, a.version, a.feature, a.seeds, a.refused_format)
    base_problems, base_rows, _ = check(a.base, a.base_exit, a.version, a.feature, a.seeds, a.refused_format)
    compared = 0
    differ = 0
    for k, r in rows.items():
        if k in base_rows:
            compared += 1
            differ += r["line"] != base_rows[k]["line"]
    if base_problems:
        problems.append("base: " + "; ".join(base_problems[:3]))
    if compared != stats.get("planned", -1):
        problems.append("compared %d of %d" % (compared, stats.get("planned", 0)))
    if differ:
        problems.append("%d battles differ from the base" % differ)
    name = a.feature or "default"
    print("%-9s V%-3d planned=%-5d started=%-5d completed=%-5d capped=%-3d compared=%-5d feature=%-6s %s" % (
        name, a.version, stats.get("planned", 0), stats.get("started", 0), stats.get("completed", 0),
        stats.get("capped", 0), compared, stats.get("feature", 0) if a.feature else "-",
        "ok" if not problems else "FAIL: " + "; ".join(problems[:4])))
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
