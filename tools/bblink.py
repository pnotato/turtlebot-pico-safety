from __future__ import annotations

import queue
import struct
import threading
import time

import serial

import bbproto as P

class Link:
    def __init__(self, port: str, on_frame=None):

        self.ser = serial.Serial(port, 115200, timeout=0.05)
        self.frames: "queue.Queue[tuple[int | None, bytes, float]]" = queue.Queue()
        self.on_frame = on_frame
        self._reader = P.FrameReader()
        self._stop = threading.Event()
        self._tx_lock = threading.Lock()
        self._seq = 0
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def close(self) -> None:
        self._stop.set()
        self._thread.join(timeout=1)
        self.ser.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _run(self) -> None:
        while not self._stop.is_set():
            data = self.ser.read(4096)
            if not data:
                continue
            now = time.monotonic()
            for msg_type, payload in self._reader.feed(data):
                if self.on_frame:
                    self.on_frame(msg_type, payload, now)
                self.frames.put((msg_type, payload, now))

    def send(self, msg_type: int, payload: bytes = b"") -> None:
        with self._tx_lock:
            self.ser.write(P.encode_frame(msg_type, payload))

    def send_state(self, st: P.State) -> None:
        self.send(P.MSG_STATE, st.pack())

    def next_seq(self) -> int:
        self._seq = (self._seq + 1) & 0xFFFF
        return self._seq

    def wait_for(self, msg_type: int, timeout: float = 2.0):
        end = time.monotonic() + timeout
        while (left := end - time.monotonic()) > 0:
            try:
                t, payload, _ = self.frames.get(timeout=left)
            except queue.Empty:
                break
            if t == msg_type:
                return payload
        return None

    def drain(self) -> list:
        out = []
        while True:
            try:
                out.append(self.frames.get_nowait())
            except queue.Empty:
                return out

    def reset_dtcs(self) -> None:
        self.send(P.MSG_RESET_DTCS)

    def list_slots(self, timeout: float = 2.0) -> list:
        self.drain()
        self.send(P.MSG_LIST_SLOTS)
        slots = []
        while (p := self.wait_for(P.MSG_SLOT_INFO, timeout)) is not None:
            info = P.unpack(P.SlotInfo, p)
            if not info.valid:
                break
            slots.append(info)
        return slots

    def dump_slot(self, slot: int, timeout: float = 5.0) -> P.Recording | None:
        info = next((s for s in self.list_slots() if s.slot == slot), None)
        if info is None:
            return None
        self.send(P.MSG_DUMP_SLOT, bytes([slot]))
        records: dict[int, bytes] = {}
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            try:
                t, p, _ = self.frames.get(timeout=0.5)
            except queue.Empty:
                continue
            if t == P.MSG_DUMP_DATA and p[0] == slot:
                first = struct.unpack_from("<H", p, 1)[0]
                for k in range((len(p) - 3) // 32):
                    records[first + k] = p[3 + 32 * k: 35 + 32 * k]
            elif t == P.MSG_DUMP_END and p[0] == slot:
                n, crc = struct.unpack_from("<HH", p, 1)
                data = b"".join(records.get(i, b"") for i in range(n))
                if len(data) != n * 32 or P.crc16(data) != crc:
                    raise IOError(f"dump of slot {slot} incomplete or corrupted")
                recs = [P.Record.unpack(data[i:i + 32]) for i in range(0, len(data), 32)]
                return P.Recording(info.event_no, info.fault_t_us, info.dtc, info.pre_records, recs)
        raise TimeoutError(f"dump of slot {slot} timed out")
