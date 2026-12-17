from __future__ import annotations

import argparse
import sys
import time

import bbproto as P

def fmt_frame(t, p) -> str | None:
    if t is None:
        return f"RAW  {p.decode('ascii', 'replace')!r}"
    if t == P.MSG_LOG:
        return "LOG  " + p.decode("utf-8", "replace")
    if t == P.MSG_STATUS:
        s = P.Status.unpack(p)
        stacks = " ".join(f"{n}={w}" for n, w in zip(P.TASK_NAMES, s.stack_free_words))
        return (f"STAT up={s.uptime_ms / 1000:.0f}s temp={s.temp_centi_c / 100:.1f}C "
                f"rec={s.records} late mean/max={s.rec_late_mean_us}/{s.rec_late_max_us}us "
                f"ovr={s.rec_overruns} rx ok/crc/bad/gap={s.rx_ok}/{s.rx_bad_crc}/"
                f"{s.rx_bad_frame}/{s.rx_seq_gaps} txdrop={s.tx_dropped} "
                f"cpu={s.cpu_load_permille / 10:.1f}% irq->task={s.sensor_irq_task_max_us}us | "
                f"free: {stacks}" + (" | last reset: WATCHDOG" if s.boot_by_watchdog else ""))
    return None

def cmd_monitor(link, _a):
    while True:
        t, p, _ = link.frames.get()
        if (line := fmt_frame(t, p)) is not None:
            print(time.strftime("%H:%M:%S"), line, flush=True)

def cmd_stream(link, a):
    seconds = float(a.args[0]) if a.args else 2.0
    end = time.monotonic() + seconds
    sent = 0
    while time.monotonic() < end:
        t_ms = int((time.monotonic() % 100000) * 1000)
        st = P.State(seq=link.next_seq(), t_ms=t_ms, cmd_v=100, left=sent * 20, right=sent * 20)
        link.send_state(st)
        sent += 1
        time.sleep(0.02)
    link.drain()
    payload = link.wait_for(P.MSG_STATUS, 3.0)
    if payload is None:
        sys.exit("no STATUS received")
    s = P.Status.unpack(payload)
    print(f"sent {sent} STATE frames; pico reports rx_ok={s.rx_ok} bad_crc={s.rx_bad_crc} "
          f"bad_frame={s.rx_bad_frame} seq_gaps={s.rx_seq_gaps} records={s.records}")

def cmd_measure(link, a):
    minutes = float(a.args[0]) if a.args else 10.0
    end = time.monotonic() + minutes * 60
    first = last = None
    while time.monotonic() < end:
        p = link.wait_for(P.MSG_STATUS, 3)
        if p is None:
            continue
        last = P.Status.unpack(p)
        first = first or last
        print(f"\r{(end - time.monotonic()) / 60:4.1f} min left, cpu "
              f"{last.cpu_load_permille / 10:.1f}%", end="", flush=True)
    print()
    if not last:
        sys.exit("no status received")
    rec = last.records - first.records
    expect = round((last.uptime_ms - first.uptime_ms) / 20)
    print("| Measurement | Value |\n|---|---|")
    print(f"| Duration | {(last.uptime_ms - first.uptime_ms) / 60000:.1f} min |")
    print(f"| Recorder wake-up lateness, mean / worst (since boot) | "
          f"{last.rec_late_mean_us} / {last.rec_late_max_us} us |")
    print(f"| Recorder overruns | {last.rec_overruns} |")
    print(f"| Records written / expected | {rec} / {expect} |")
    print(f"| Frames received / bad CRC / bad frame / missing by seq | {last.rx_ok - first.rx_ok} / "
          f"{last.rx_bad_crc - first.rx_bad_crc} / {last.rx_bad_frame - first.rx_bad_frame} / "
          f"{last.rx_seq_gaps - first.rx_seq_gaps} |")
    print(f"| DMA IRQ to sensor task, worst | {last.sensor_irq_task_max_us} us |")
    print(f"| CPU load (last second) | {last.cpu_load_permille / 10:.1f} % |")
    for n, w in zip(P.TASK_NAMES, last.stack_free_words):
        print(f"| Free stack, {n} | {w} words |")

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port")
    ap.add_argument("cmd", choices=("monitor", "stream", "measure"))
    ap.add_argument("args", nargs="*")
    a = ap.parse_args()

    from bblink import Link
    with Link(a.port) as link:
        cmds = dict(monitor=cmd_monitor, stream=cmd_stream, measure=cmd_measure)
        try:
            cmds[a.cmd](link, a)
        except KeyboardInterrupt:
            pass

if __name__ == "__main__":
    main()
