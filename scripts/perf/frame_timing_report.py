#!/usr/bin/env python3
"""Reader and summary reporter for dlssg_sm86 frame_timing.txt sessions."""

from __future__ import annotations

import argparse
import math
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional

SESSION_RE = re.compile(
    r"^# ==== session\s+pid\s+(?P<pid>\d+)\s+exe\s+(?P<exe>\S+)\s+started\s+(?P<started>\S+)\s+gpu\s+(?P<gpu>.*)$"
)
SECOND_RE = re.compile(r"^# second\s+(?P<second>\d+)\s+(?P<body>.*)$")
CONTEXT_RE = re.compile(r"^# context from frame\s+(?P<frame>\d+):\s*(?P<body>.*)$")
END_RE = re.compile(r"^# end\s+(?P<body>.*)$")


@dataclass
class FrameRow:
    frame: int
    t_ms: float
    dt_ms: Optional[float]
    sr_ms: Optional[float]
    fg_ms: Optional[float]
    n: int
    fgw_ms: Optional[float]
    gdt_ms: Optional[float]
    src_ms: Optional[float]
    fgc_ms: Optional[float]
    flags: str


@dataclass
class Session:
    pid: int
    exe: str
    started: str
    gpu: str
    ini: Optional[str] = None
    header_lines: list[str] = field(default_factory=list)
    rows: list[FrameRow] = field(default_factory=list)
    seconds: list[dict] = field(default_factory=list)
    contexts: list[dict] = field(default_factory=list)
    end: Optional[dict] = None
    capped: bool = False
    session_index: int = 0


def _num(token: str) -> Optional[float]:
    if token == "-":
        return None
    try:
        return float(token)
    except ValueError:
        return None


def _kv_pairs(tokens: list[str]) -> dict:
    out: dict = {}
    i = 0
    while i < len(tokens):
        key = tokens[i]
        if i + 1 < len(tokens):
            value = tokens[i + 1]
            out[key] = _num(value) if _num(value) is not None else value
            i += 2
        else:
            out[key] = True
            i += 1
    return out


def parse_sessions(text: str) -> list[Session]:
    sessions: list[Session] = []
    current: Optional[Session] = None

    for raw in text.splitlines():
        line = raw.strip()
        if not line:
            continue
        m = SESSION_RE.match(line)
        if m:
            current = Session(
                pid=int(m.group("pid")),
                exe=m.group("exe"),
                started=m.group("started"),
                gpu=m.group("gpu").strip(),
                session_index=len(sessions),
            )
            sessions.append(current)
            continue
        if current is None:
            continue
        if line.startswith("#"):
            if line.startswith("# ini "):
                current.ini = line[len("# ini "):].strip()
            elif line.startswith("# context from frame"):
                cm = CONTEXT_RE.match(line)
                if cm:
                    current.contexts.append(
                        {"frame": int(cm.group("frame")), "body": cm.group("body").strip()}
                    )
            elif line.startswith("# second"):
                sm = SECOND_RE.match(line)
                if sm:
                    body = sm.group("body").strip()
                    sec = {"second": int(sm.group("second"))}
                    sec.update(_kv_pairs(body.split()))
                    sec["raw"] = line
                    current.seconds.append(sec)
            elif line.startswith("# end"):
                em = END_RE.match(line)
                if em:
                    current.end = _kv_pairs(em.group("body").split())
            elif line.startswith("# cap"):
                current.capped = True
            else:
                current.header_lines.append(line)
            continue

        parts = line.split()
        if len(parts) < 11:
            continue
        try:
            row = FrameRow(
                frame=int(parts[0]),
                t_ms=float(parts[1]),
                dt_ms=_num(parts[2]),
                sr_ms=_num(parts[3]),
                fg_ms=_num(parts[4]),
                n=int(parts[5]),
                fgw_ms=_num(parts[6]),
                gdt_ms=_num(parts[7]),
                src_ms=_num(parts[8]),
                fgc_ms=_num(parts[9]),
                flags=" ".join(parts[10:]),
            )
        except ValueError:
            continue
        current.rows.append(row)

    return sessions


def percentile(sorted_values: list[float], p: float) -> Optional[float]:
    if not sorted_values:
        return None
    if len(sorted_values) == 1:
        return sorted_values[0]
    rank = (len(sorted_values) - 1) * p
    lo = math.floor(rank)
    hi = math.ceil(rank)
    if lo == hi:
        return sorted_values[lo]
    return sorted_values[lo] * (hi - rank) + sorted_values[hi] * (rank - lo)


def stats(values: list[float]) -> dict:
    vals = sorted(v for v in values if v is not None)
    if not vals:
        return {"count": 0, "avg": None, "p50": None, "p95": None}
    return {
        "count": len(vals),
        "avg": sum(vals) / len(vals),
        "p50": percentile(vals, 0.50),
        "p95": percentile(vals, 0.95),
    }


def summarize(session: Session, skip_seconds: float = 0.0) -> dict:
    rows = [r for r in session.rows if r.t_ms >= skip_seconds * 1000.0]
    dts = [r.dt_ms for r in rows if r.dt_ms is not None]
    dt_stats = stats(dts)
    result = {
        "pid": session.pid,
        "exe": session.exe,
        "started": session.started,
        "gpu": session.gpu,
        "frames": len(rows),
        "clean_exit": session.end is not None,
        "end": session.end,
        "dt": dt_stats,
        "sr": stats([r.sr_ms for r in rows]),
        "fg": stats([r.fg_ms for r in rows]),
        "fgw": stats([r.fgw_ms for r in rows]),
        "gdt": stats([r.gdt_ms for r in rows]),
        "real_fps": (1000.0 / dt_stats["avg"]) if dt_stats["avg"] else None,
        "seconds": session.seconds,
        "contexts": session.contexts,
        "capped": session.capped,
    }
    return result


def select_sessions(sessions: list[Session], all_sessions: bool = False,
                    pid: Optional[int] = None) -> list[Session]:
    if pid is not None:
        return [s for s in sessions if s.pid == pid]
    if all_sessions:
        return list(sessions)
    by_pid: dict[int, Session] = {}
    for s in sessions:
        by_pid[s.pid] = s
    return list(by_pid.values())


def _fmt(value: Optional[float], width: int = 8, precision: int = 3) -> str:
    if value is None:
        return "-".rjust(width)
    return f"{value:{width}.{precision}f}"


def format_summary(summary: dict) -> str:
    lines = [
        f"pid {summary['pid']}  exe {summary['exe']}  gpu {summary['gpu']}",
        f"  frames {summary['frames']}  clean_exit {str(summary['clean_exit']).lower()}  "
        f"real_fps {_fmt(summary['real_fps'], 0, 2).strip()}",
        f"  dt  avg {_fmt(summary['dt']['avg'])}  p50 {_fmt(summary['dt']['p50'])}  p95 {_fmt(summary['dt']['p95'])}",
        f"  sr  avg {_fmt(summary['sr']['avg'])}  p50 {_fmt(summary['sr']['p50'])}  p95 {_fmt(summary['sr']['p95'])}",
        f"  fg  avg {_fmt(summary['fg']['avg'])}  p50 {_fmt(summary['fg']['p50'])}  p95 {_fmt(summary['fg']['p95'])}",
    ]
    for ctx in summary["contexts"]:
        lines.append(f"  context frame {ctx['frame']}: {ctx['body']}")
    return "\n".join(lines)


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--all", action="store_true", help="show every session")
    parser.add_argument("--pid", type=int, default=None, help="show only this process id")
    parser.add_argument("--skip-seconds", type=float, default=0.0,
                        help="ignore rows with t_ms below this many seconds")
    args = parser.parse_args(argv)

    sessions: list[Session] = []
    for path in args.files:
        sessions.extend(parse_sessions(path.read_text(encoding="utf-8", errors="replace")))

    selected = select_sessions(sessions, all_sessions=args.all, pid=args.pid)
    if not selected:
        print("no sessions found", file=sys.stderr)
        return 1
    for index, session in enumerate(selected):
        if index:
            print()
        print(format_summary(summarize(session, args.skip_seconds)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
