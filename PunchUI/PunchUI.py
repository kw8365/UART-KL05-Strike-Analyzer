import argparse
import json
import re
import threading
import time
from dataclasses import dataclass, asdict
from pathlib import Path
from queue import Queue, Empty

import serial
import matplotlib.pyplot as plt


@dataclass
class PunchEvent:
    t_unix: float
    score: int
    peakImp: int | None = None
    impulseSum: int | None = None
    durationTicks: int | None = None
    riseTicks: int | None = None
    sharpness: int | None = None


DEFAULT_STORE = Path("punch_history.json")

def load_store(path: Path):
    if not path.exists():
        return {"best_score": 0, "events": []}
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        if "best_score" not in data: data["best_score"] = 0
        if "events" not in data: data["events"] = []
        return data
    except Exception:
        backup = path.with_suffix(".corrupt_backup.json")
        try:
            path.replace(backup)
        except Exception:
            pass
        return {"best_score": 0, "events": []}

def save_store(path: Path, store: dict):
    path.write_text(json.dumps(store, indent=2), encoding="utf-8")


RE_SCORE = re.compile(r"\bscore=(\d{1,3})/100\b")
RE_PEAK  = re.compile(r"\bpeakImp=(\d+)\b")
RE_IMPULSE = re.compile(r"\bimpulseSum=(\d+)\b")
RE_DUR = re.compile(r"\bdurationTicks=(\d+)\b")
RE_RISE = re.compile(r"\briseTicks=(\d+)\b")
RE_SHARP = re.compile(r"\bsharpness=(\d+)\b")

def parse_line_update(pending: dict, line: str):
    """
    Accumulates fields while reading lines.
    When we see score=XX/100 we emit a PunchEvent and reset pending.
    """
    m = RE_PEAK.search(line)
    if m: pending["peakImp"] = int(m.group(1))

    m = RE_IMPULSE.search(line)
    if m: pending["impulseSum"] = int(m.group(1))

    m = RE_DUR.search(line)
    if m: pending["durationTicks"] = int(m.group(1))

    m = RE_RISE.search(line)
    if m: pending["riseTicks"] = int(m.group(1))

    m = RE_SHARP.search(line)
    if m: pending["sharpness"] = int(m.group(1))

    m = RE_SCORE.search(line)
    if m:
        score = int(m.group(1))
        score = max(0, min(100, score))
        evt = PunchEvent(
            t_unix=time.time(),
            score=score,
            peakImp=pending.get("peakImp"),
            impulseSum=pending.get("impulseSum"),
            durationTicks=pending.get("durationTicks"),
            riseTicks=pending.get("riseTicks"),
            sharpness=pending.get("sharpness"),
        )
        pending.clear()
        return evt

    return None

def serial_reader(port: str, baud: int, out_q: Queue, stop_evt: threading.Event, echo_raw: bool = False):
    ser = serial.Serial(port=port, baudrate=baud, timeout=0.5)
    pending = {}

    try:
        ser.reset_input_buffer()
    except Exception:
        pass

    while not stop_evt.is_set():
        try:
            raw = ser.readline()
            if not raw:
                continue
            line = raw.decode(errors="replace").strip()
            if echo_raw and line:
                print(line)

            evt = parse_line_update(pending, line)
            if evt is not None:
                out_q.put(evt)

        except serial.SerialException as e:
            out_q.put(("__ERROR__", f"Serial error: {e}"))
            break
        except Exception as e:
            out_q.put(("__WARN__", f"Parse/IO warning: {e}"))

    try:
        ser.close()
    except Exception:
        pass

def run_ui(port: str, baud: int, store_path: Path, echo_raw: bool = False, max_points: int = 200):
    store = load_store(store_path)
    best_score = int(store.get("best_score", 0))
    events = []
    for e in store.get("events", []):
        try:
            events.append(PunchEvent(**e))
        except Exception:
            pass

    q: Queue = Queue()
    stop_evt = threading.Event()
    t = threading.Thread(target=serial_reader, args=(port, baud, q, stop_evt, echo_raw), daemon=True)
    t.start()

    plt.ion()
    fig, ax = plt.subplots()
    fig.canvas.manager.set_window_title("Punch Analyzer - Live")

    def redraw():
        ax.clear()
        ax.set_title("Punch scores over time")
        ax.set_xlabel("Punch #")
        ax.set_ylabel("Score (0-100)")
        ax.set_ylim(0, 100)

        plot_events = events[-max_points:]
        xs = list(range(max(1, len(events) - len(plot_events) + 1), len(events) + 1))
        ys = [e.score for e in plot_events]

        ax.plot(xs, ys, marker="o", linestyle="-")

        ax.axhline(best_score, linestyle="--")
        ax.text(0.01, 0.95, f"All-time best: {best_score}/100",
                transform=ax.transAxes, va="top")

        if events:
            last = events[-1]
            ax.text(0.01, 0.88, f"Last: {last.score}/100 (peakImp={last.peakImp})",
                    transform=ax.transAxes, va="top")

        fig.canvas.draw()
        fig.canvas.flush_events()

    print(f"[OK] Reading {port} @ {baud}")
    print("[INFO] Close the graph window to stop.")

    redraw()

    try:
        while plt.fignum_exists(fig.number):
            updated = False
            try:
                while True:
                    item = q.get_nowait()
                    if isinstance(item, tuple) and item and item[0] in ("__ERROR__", "__WARN__"):
                        kind, msg = item
                        print(f"[{kind}] {msg}")
                        continue

                    evt: PunchEvent = item
                    events.append(evt)

                    if evt.score > best_score:
                        best_score = evt.score
                        print(f"[NEW BEST] {best_score}/100 🎯")

                    top = sorted(events, key=lambda e: (e.score, e.t_unix), reverse=True)[:10]

                    best_score = top[0].score if top else 0
                    store["best_score"] = best_score
                    store["events"] = [asdict(e) for e in top]
                    save_store(store_path, store)

                    print(f"[HIT] score={evt.score}/100 peakImp={evt.peakImp} dur={evt.durationTicks} rise={evt.riseTicks}")

                    updated = True
            except Empty:
                pass

            if updated:
                redraw()

            plt.pause(0.05)

    finally:
        stop_evt.set()
        time.sleep(0.2)


def main():
    ap = argparse.ArgumentParser(description="Punch Analyzer UI (serial -> live graph + best score)")
    ap.add_argument("--port", required=True, help="COM port, e.g. COM5 (Windows) or /dev/ttyACM0 (Linux)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--store", default=str(DEFAULT_STORE), help="JSON file to store history + best score")
    ap.add_argument("--echo", action="store_true", help="Echo raw serial lines to terminal")
    ap.add_argument("--max_points", type=int, default=200, help="Max points shown on graph")
    args = ap.parse_args()

    run_ui(args.port, args.baud, Path(args.store), echo_raw=args.echo, max_points=args.max_points)


if __name__ == "__main__":
    main()
