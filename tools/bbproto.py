from __future__ import annotations

import struct
from dataclasses import dataclass, fields

MSG_STATE, MSG_RESET_DTCS, MSG_LIST_SLOTS, MSG_DUMP_SLOT, MSG_ERASE_SLOTS = 0x01, 0x02, 0x03, 0x04, 0x05
MSG_STOP, MSG_DTC, MSG_STATUS, MSG_DUMP_DATA, MSG_DUMP_END, MSG_LOG, MSG_SLOT_INFO = (
    0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87)

MAX_PAYLOAD = 120

DTC_COMM_LOST, DTC_WHEEL_JAM, DTC_BATT_DIP, DTC_IMPACT = 0x01, 0x02, 0x03, 0x04
DTC_NAMES = {DTC_COMM_LOST: "COMM_LOST", DTC_WHEEL_JAM: "WHEEL_JAM",
             DTC_BATT_DIP: "BATT_DIP", DTC_IMPACT: "IMPACT"}

TASK_NAMES = ("recorder", "usb", "sensor", "monitor", "health", "storage")

def crc16(data: bytes, crc: int = 0xFFFF) -> int:
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc

def cobs_encode(data: bytes) -> bytes:
    out = bytearray([0])
    code_at, code = 0, 1
    for b in data:
        if b == 0:
            out[code_at] = code
            code_at, code = len(out), 1
            out.append(0)
        else:
            out.append(b)
            code += 1
            if code == 0xFF:
                out[code_at] = code
                code_at, code = len(out), 1
                out.append(0)
    out[code_at] = code
    return bytes(out)

def cobs_decode(data: bytes) -> bytes:
    out = bytearray()
    i = 0
    while i < len(data):
        code = data[i]
        i += 1
        if code == 0 or i + code - 1 > len(data):
            raise ValueError("bad COBS")
        out += data[i:i + code - 1]
        i += code - 1
        if code != 0xFF and i < len(data):
            out.append(0)
    return bytes(out)

def encode_frame(msg_type: int, payload: bytes = b"") -> bytes:
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("payload too long")
    raw = bytes([msg_type]) + payload
    return cobs_encode(raw + struct.pack("<H", crc16(raw))) + b"\x00"

class FrameError(Exception):
    pass

def decode_frame(chunk: bytes) -> tuple[int, bytes]:
    try:
        raw = cobs_decode(chunk)
    except ValueError as e:
        raise FrameError(str(e)) from e
    if len(raw) < 3:
        raise FrameError("short frame")
    body, (crc,) = raw[:-2], struct.unpack("<H", raw[-2:])
    if crc16(body) != crc:
        raise FrameError("bad CRC")
    return body[0], body[1:]

class FrameReader:

    def __init__(self) -> None:
        self._buf = bytearray()

    def feed(self, data: bytes):
        self._buf += data
        while True:
            end = self._buf.find(b"\x00")
            if end < 0:
                if len(self._buf) > 4096:
                    junk, self._buf = bytes(self._buf), bytearray()
                    yield None, junk
                return
            chunk, self._buf = bytes(self._buf[:end]), self._buf[end + 1:]
            if not chunk:
                continue
            try:
                yield decode_frame(chunk)
            except FrameError:
                yield None, chunk

@dataclass
class State:
    seq: int
    t_ms: int
    cmd_v: int = 0
    cmd_w: int = 0
    left: int = 0
    right: int = 0
    gyro_z: int = 0
    ax: int = 0
    ay: int = 0
    az: int = 9810
    batt_mv: int = 0
    FMT = "<HIhhiihhhhH"

    def pack(self) -> bytes:
        return struct.pack(self.FMT, self.seq & 0xFFFF, self.t_ms & 0xFFFFFFFF, *_clamp16(
            self.cmd_v, self.cmd_w), self.left, self.right, *_clamp16(self.gyro_z, self.ax, self.ay, self.az),
            max(0, min(0xFFFF, self.batt_mv)))

def _clamp16(*v: int):
    return [max(-32768, min(32767, int(x))) for x in v]

@dataclass
class Dtc:
    code: int
    active: int
    t_ms: int
    onset_ms: int
    detect_us: int
    mask: int
    FMT = "<BBIIIB"

    @property
    def name(self) -> str:
        return DTC_NAMES.get(self.code, f"0x{self.code:02x}")

@dataclass
class Status:
    uptime_ms: int
    temp_centi_c: int
    dtc_mask: int
    boot_by_watchdog: int
    records: int
    rx_ok: int
    rx_bad_crc: int
    rx_bad_frame: int
    rx_seq_gaps: int
    tx_dropped: int
    rec_late_mean_us: int
    rec_late_max_us: int
    rec_overruns: int
    cpu_load_permille: int
    sensor_irq_task_max_us: int
    sensor_overruns: int
    dtc_detect_max_us: int
    stack_free_words: tuple
    FMT = "<IhBBIIIIIIHHIHHII6H"

    @classmethod
    def unpack(cls, b: bytes) -> "Status":
        v = struct.unpack(cls.FMT, b)
        return cls(*v[:17], tuple(v[17:]))

@dataclass
class SlotInfo:
    slot: int
    valid: int
    event_no: int
    dtc: int
    n_records: int
    pre_records: int
    fault_t_us: int
    FMT = "<BBIBHHI"

def unpack(cls, b: bytes):
    return cls(*struct.unpack(cls.FMT, b))

REC_FLAG_FRESH, REC_FLAG_NO_DATA, REC_DTC_SHIFT = 0x1, 0x2, 8

@dataclass
class Record:
    t_us: int
    seq: int
    flags: int
    cmd_v: int
    cmd_w: int
    left_ticks: int
    right_ticks: int
    gyro_z: int
    ax: int
    ay: int
    az: int
    batt_mv: int
    crc: int
    FMT = "<IHHhhiihhhhHH"
    SIZE = 32

    @classmethod
    def unpack(cls, b: bytes) -> "Record":
        return cls(*struct.unpack(cls.FMT, b))

    def pack(self) -> bytes:
        return struct.pack(self.FMT, *(getattr(self, f.name) for f in fields(self)))

    def ok(self) -> bool:
        return crc16(self.pack()[:30]) == self.crc

    @property
    def fresh(self) -> bool:
        return bool(self.flags & REC_FLAG_FRESH)

    @property
    def dtc_mask(self) -> int:
        return (self.flags >> REC_DTC_SHIFT) & 0xF

HDR_FMT = "<IIIBBHHH10sH"
HDR_MAGIC = 0x31584242

@dataclass
class Recording:
    event_no: int
    fault_t_us: int
    dtc: int
    pre_records: int
    records: list

    def to_bytes(self) -> bytes:
        data = b"".join(r.pack() for r in self.records)
        hdr = struct.pack(HDR_FMT[:-1], HDR_MAGIC, self.event_no, self.fault_t_us, self.dtc, 1,
                          len(self.records), self.pre_records, crc16(data), b"\0" * 10)
        return hdr + struct.pack("<H", crc16(hdr)) + data

    @classmethod
    def from_bytes(cls, b: bytes) -> "Recording":
        magic, ev, t_us, dtc, _ver, n, pre, dcrc, _rsv, hcrc = struct.unpack(HDR_FMT, b[:32])
        if magic != HDR_MAGIC or crc16(b[:30]) != hcrc:
            raise ValueError("not a black box recording")
        data = b[32:32 + n * Record.SIZE]
        if len(data) != n * Record.SIZE or crc16(data) != dcrc:
            raise ValueError("recording data corrupted")
        recs = [Record.unpack(data[i:i + 32]) for i in range(0, len(data), 32)]
        return cls(ev, t_us, dtc, pre, recs)

def record_to_state(r: Record, seq: int, t_ms: int) -> State:
    return State(seq=seq, t_ms=t_ms, cmd_v=r.cmd_v, cmd_w=r.cmd_w, left=r.left_ticks,
                 right=r.right_ticks, gyro_z=r.gyro_z, ax=r.ax, ay=r.ay, az=r.az, batt_mv=r.batt_mv)
