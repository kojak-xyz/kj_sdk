#!/usr/bin/env python3
"""kj_things_model PC 端主机模拟器（纯标准库；串口模式可选 pyserial）。

功能：
- 编解码 kj_things_model v1 帧、CRC16、属性值、参数列表
- 构造并发送属性读写、方法调用、事件确认、复位、通道 bulk 请求
- 接收并解码响应与设备通知（属性上报/事件上报）
- 内置 Loopback MockDevice，便于无硬件时自测与演示

用法示例：
  python kj_tm_sim.py selftest
  python kj_tm_sim.py --loopback get 1 2
  python kj_tm_sim.py --port COM5 --baud 115200 get 1 2
  python kj_tm_sim.py --tcp 127.0.0.1:9000 set 1 2 uint16 0x1234
"""

from __future__ import annotations

import argparse
import socket
import struct
import sys
import time
from collections import deque

FRAME_SYNC = 0xA5
PROTOCOL_VERSION = 0x01
FRAME_HEADER_SIZE = 6  # ver+flags+len(2)+opcode+tid
FRAME_CONTENT_MAX = 112
FRAME_MIN_SIZE = 9  # sync+header+crc16

OP_GET_PROP_REQ = 0x01
OP_GET_PROP_RSP = 0x02
OP_SET_PROP_REQ = 0x03
OP_SET_PROP_RSP = 0x04
OP_INVOKE_ACTION_REQ = 0x05
OP_INVOKE_ACTION_RSP = 0x06
OP_EVENT_NOTIFY = 0x07
OP_EVENT_ACK = 0x08
OP_PROP_NOTIFY = 0x09
OP_RESET_REQ = 0x0A
OP_RESET_RSP = 0x0B
OP_CHANNEL_START_REQ = 0x10
OP_CHANNEL_START_RSP = 0x11
OP_CHANNEL_DATA_REQ = 0x12
OP_CHANNEL_DATA_RSP = 0x13
OP_CHANNEL_READ_REQ = 0x14
OP_CHANNEL_READ_RSP = 0x15
OP_CHANNEL_END_REQ = 0x16
OP_CHANNEL_END_RSP = 0x17
OP_CHANNEL_ABORT_REQ = 0x18
OP_CHANNEL_ABORT_RSP = 0x19

STATUS_NAMES = {
    0x00: "OK",
    0x01: "ERROR",
    0x02: "BUSY",
    0x03: "INVALID_SERVICE",
    0x04: "INVALID_ID",
    0x05: "TYPE_MISMATCH",
    0x06: "LENGTH_ERROR",
    0x07: "PERMISSION_DENIED",
    0x08: "VALUE_ERROR",
    0x09: "UNSUPPORTED_VERSION",
    0x0A: "TIMEOUT",
    0x0B: "ABORTED",
    0x0C: "NOT_SUPPORTED",
    0x0D: "INVALID_ARGUMENT",
    0x0E: "INVALID_OFFSET",
    0x0F: "CHECKSUM_ERROR",
    0x10: "STATE_ERROR",
}

DIR_UPLOAD = 0
DIR_DOWNLOAD = 1
CHECKSUM_NONE = 0
CHECKSUM_CRC32 = 1
MAX_CHUNK = 96

TYPE_BOOL = 0x01
TYPE_INT8 = 0x02
TYPE_UINT8 = 0x03
TYPE_INT16 = 0x04
TYPE_UINT16 = 0x05
TYPE_INT32 = 0x06
TYPE_UINT32 = 0x07
TYPE_INT64 = 0x08
TYPE_UINT64 = 0x09
TYPE_FLOAT32 = 0x0A
TYPE_STRING = 0x0B
TYPE_BYTES = 0x0C

TYPE_NAMES = {
    TYPE_BOOL: "bool",
    TYPE_INT8: "int8",
    TYPE_UINT8: "uint8",
    TYPE_INT16: "int16",
    TYPE_UINT16: "uint16",
    TYPE_INT32: "int32",
    TYPE_UINT32: "uint32",
    TYPE_INT64: "int64",
    TYPE_UINT64: "uint64",
    TYPE_FLOAT32: "float32",
    TYPE_STRING: "string",
    TYPE_BYTES: "bytes",
}
NAME_TYPES = {v: k for k, v in TYPE_NAMES.items()}

FIXED_SIZES = {
    TYPE_BOOL: 1,
    TYPE_INT8: 1,
    TYPE_UINT8: 1,
    TYPE_INT16: 2,
    TYPE_UINT16: 2,
    TYPE_INT32: 4,
    TYPE_UINT32: 4,
    TYPE_INT64: 8,
    TYPE_UINT64: 8,
    TYPE_FLOAT32: 4,
}

INT_FORMATS = {
    TYPE_INT8: "<b",
    TYPE_UINT8: "<B",
    TYPE_INT16: "<h",
    TYPE_UINT16: "<H",
    TYPE_INT32: "<i",
    TYPE_UINT32: "<I",
    TYPE_INT64: "<q",
    TYPE_UINT64: "<Q",
    TYPE_FLOAT32: "<f",
}


class Frame:
    def __init__(self, version: int, flags: int, opcode: int, tid: int, payload: bytes):
        self.version = version
        self.flags = flags
        self.opcode = opcode
        self.tid = tid
        self.payload = payload

    def __repr__(self) -> str:
        return "Frame(op=0x%02X, tid=0x%02X, payload=%s)" % (
            self.opcode, self.tid, self.payload.hex())


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def crc32_ieee(data: bytes) -> int:
    import zlib
    return zlib.crc32(data) & 0xFFFFFFFF


def encode_frame(opcode: int, tid: int, payload: bytes = b"") -> bytes:
    if len(payload) > FRAME_CONTENT_MAX:
        raise ValueError("payload too long: %d" % len(payload))
    len_field = 2 + len(payload)
    head = (bytes([FRAME_SYNC, PROTOCOL_VERSION, 0]) +
            struct.pack("<H", len_field) +
            bytes([opcode, tid]) +
            payload)
    crc = crc16_ccitt(head[1:])
    return head + struct.pack("<H", crc)


class FrameParser:
    def __init__(self) -> None:
        self.buf = bytearray()

    def feed(self, data: bytes) -> list[Frame]:
        self.buf.extend(data)
        frames: list[Frame] = []
        while True:
            idx = self.buf.find(FRAME_SYNC)
            if idx < 0:
                self.buf.clear()
                break
            if idx > 0:
                del self.buf[:idx]
            # [sync 1][ver 1][flags 1][len 2][opcode 1][tid 1]
            if len(self.buf) < 7:
                break
            ver = self.buf[1]
            flags = self.buf[2]
            len_field = self.buf[3] | (self.buf[4] << 8)
            if (ver != PROTOCOL_VERSION) or ((flags & ~0x01) != 0) or \
                    (len_field < 2) or (len_field > 2 + FRAME_CONTENT_MAX):
                del self.buf[0]
                continue
            total = 7 + len_field
            if len(self.buf) < total:
                break
            raw = bytes(self.buf[:total])
            del self.buf[:total]
            got_crc = struct.unpack_from("<H", raw, total - 2)[0]
            calc_crc = crc16_ccitt(raw[1:total - 2])
            if got_crc != calc_crc:
                continue
            opcode = raw[5]
            tid = raw[6]
            payload = raw[7:total - 2]
            frames.append(Frame(ver, flags, opcode, tid, payload))
        return frames


def encode_value(type_name: str, value_text: str) -> bytes:
    """把命令行文本编码成 [type][len][data]。"""
    if type_name not in NAME_TYPES:
        if type_name in TYPE_NAMES:
            type_id = int(type_name)
            type_name = TYPE_NAMES[type_id]
        else:
            raise ValueError("unknown type: %s" % type_name)
    type_id = NAME_TYPES[type_name]

    if type_id == TYPE_STRING:
        raw = value_text.encode("utf-8")
    elif type_id == TYPE_BYTES:
        raw = bytes.fromhex(value_text[4:]) if value_text.startswith("hex:") else value_text.encode("utf-8")
    elif type_id == TYPE_BOOL:
        raw = bytes([1 if value_text.lower() in ("1", "true", "yes", "on") else 0])
    elif type_id == TYPE_FLOAT32:
        raw = struct.pack("<f", float(value_text))
    else:
        num = int(value_text, 0)
        raw = struct.pack(INT_FORMATS[type_id], num)

    if len(raw) > 64:
        raise ValueError("value too long: %d" % len(raw))
    return bytes([type_id, len(raw)]) + raw


def decode_value(data: bytes, offset: int = 0) -> tuple[str, object, int]:
    """解码 [type][len][data]，返回 (type_name, value, next_offset)。"""
    if offset + 2 > len(data):
        raise ValueError("truncated value")
    type_id = data[offset]
    length = data[offset + 1]
    start = offset + 2
    end = start + length
    if end > len(data):
        raise ValueError("truncated value data")
    raw = data[start:end]
    type_name = TYPE_NAMES.get(type_id, "type_0x%02X" % type_id)
    if type_id == TYPE_STRING:
        value = raw.decode("utf-8", errors="replace")
    elif type_id == TYPE_BYTES:
        value = "hex:" + raw.hex()
    elif type_id == TYPE_BOOL:
        value = bool(raw[0]) if raw else False
    elif type_id in INT_FORMATS:
        value = struct.unpack(INT_FORMATS[type_id], raw)[0] if len(raw) == FIXED_SIZES[type_id] else raw.hex()
    else:
        value = raw.hex()
    return type_name, value, end


def encode_args(args: list[tuple[int, str, str]]) -> bytes:
    if len(args) > 2:
        raise ValueError("too many args (max 2)")
    entries = bytearray()
    for arg_id, type_name, value_text in args:
        entries.append(arg_id)
        entries.extend(encode_value(type_name, value_text))
    if len(entries) > 96:
        raise ValueError("args encoding too long: %d" % len(entries))
    return bytes([len(args)]) + bytes(entries)


def decode_args(data: bytes) -> list[tuple[int, str, object]]:
    if not data:
        raise ValueError("missing arg count")
    count = data[0]
    pos = 1
    out = []
    for _ in range(count):
        if pos >= len(data):
            raise ValueError("truncated arg id")
        arg_id = data[pos]
        pos += 1
        type_name, value, pos = decode_value(data, pos)
        out.append((arg_id, type_name, value))
    return out


class TransportError(Exception):
    pass


class LoopbackTransport:
    """内置 MockDevice 回环传输，用于无硬件自测。"""

    def __init__(self) -> None:
        self.parser = FrameParser()
        self.c2s = deque()
        self.s2c = bytearray()
        self.props: dict[tuple[int, int], tuple[int, bytes]] = {
            (1, 1): (TYPE_BOOL, b"\x01"),
            (1, 2): (TYPE_UINT16, b"\x34\x12"),
        }
        self.events = deque()

    def send(self, data: bytes) -> None:
        self.c2s.extend(self.parser.feed(data))
        self._process()

    def recv(self, timeout: float = 0.05) -> bytes:
        if not self.s2c:
            time.sleep(min(timeout, 0.01))
            return b""
        data = bytes(self.s2c)
        self.s2c.clear()
        return data

    def _send(self, opcode: int, tid: int, payload: bytes = b"") -> None:
        self.s2c.extend(encode_frame(opcode, tid, payload))

    def _process(self) -> None:
        while self.c2s:
            frame = self.c2s.popleft()
            op = frame.opcode
            p = frame.payload
            tid = frame.tid
            if op == OP_GET_PROP_REQ and len(p) >= 2:
                siid, piid = p[0], p[1]
                if (siid, piid) in self.props:
                    type_id, raw = self.props[(siid, piid)]
                    self._send(OP_GET_PROP_RSP, tid,
                               bytes([0, siid, piid, type_id, len(raw)]) + raw)
                else:
                    self._send(OP_GET_PROP_RSP, tid, bytes([0x04, siid, piid]))
            elif op == OP_SET_PROP_REQ and len(p) >= 4:
                siid, piid, type_id, length = p[0], p[1], p[2], p[3]
                raw = p[4:4 + length]
                if (siid, piid) in self.props:
                    self.props[(siid, piid)] = (type_id, raw)
                    self._send(OP_SET_PROP_RSP, tid, bytes([0, siid, piid]))
                else:
                    self._send(OP_SET_PROP_RSP, tid, bytes([0x04, siid, piid]))
            elif op == OP_INVOKE_ACTION_REQ and len(p) >= 2:
                siid, aiid = p[0], p[1]
                if siid == 1 and aiid == 1:
                    args = p[2:]
                    if args:
                        count = args[0]
                        entries = args[1:]
                        self._send(OP_INVOKE_ACTION_RSP, tid,
                                   bytes([0, siid, aiid, count]) + entries)
                    else:
                        self._send(OP_INVOKE_ACTION_RSP, tid,
                                   bytes([0, siid, aiid, 0]))
                else:
                    self._send(OP_INVOKE_ACTION_RSP, tid, bytes([0x04, siid, aiid, 0]))
            elif op == OP_RESET_REQ:
                self._send(OP_RESET_RSP, tid, bytes([0]))
            elif op == OP_EVENT_ACK:
                pass
            else:
                # 不支持的操作回通用错误或忽略
                if op == OP_GET_PROP_REQ:
                    self._send(OP_GET_PROP_RSP, tid, bytes([0x01, 0, 0]))


class SocketTransport:
    def __init__(self, host: str, port: int, timeout: float) -> None:
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(0.05)

    def send(self, data: bytes) -> None:
        self.sock.sendall(data)

    def recv(self, timeout: float = 0.05) -> bytes:
        old = self.sock.gettimeout()
        self.sock.settimeout(timeout)
        try:
            data = self.sock.recv(4096)
            return data
        except socket.timeout:
            return b""
        finally:
            self.sock.settimeout(old)

    def close(self) -> None:
        self.sock.close()


class SerialTransport:
    def __init__(self, port: str, baud: int, timeout: float) -> None:
        try:
            import serial  # type: ignore
        except ImportError as exc:
            raise TransportError(
                "串口模式需要 pyserial：pip install pyserial") from exc
        self.ser = serial.Serial(port, baud, timeout=timeout)

    def send(self, data: bytes) -> None:
        self.ser.write(data)
        self.ser.flush()

    def recv(self, timeout: float = 0.05) -> bytes:
        self.ser.timeout = timeout
        return self.ser.read(4096)

    def close(self) -> None:
        self.ser.close()


class HostSimulator:
    def __init__(self, transport) -> None:
        self.transport = transport
        self.parser = FrameParser()
        self.pending: list[Frame] = []
        self.next_tid = 1
        self.auto_event_ack = False

    def alloc_tid(self) -> int:
        tid = self.next_tid
        self.next_tid = 1 if tid >= 0xFF else tid + 1
        return tid

    def send_frame(self, opcode: int, tid: int, payload: bytes = b"") -> None:
        self.transport.send(encode_frame(opcode, tid, payload))

    def poll(self, timeout: float = 0.05) -> None:
        data = self.transport.recv(timeout)
        if data:
            for frame in self.parser.feed(data):
                self._handle_incoming(frame)

    def _handle_incoming(self, frame: Frame) -> None:
        if frame.opcode == OP_PROP_NOTIFY:
            self._print_prop_notify(frame.payload)
            return
        if frame.opcode == OP_EVENT_NOTIFY:
            self._print_event_notify(frame.payload)
            return
        self.pending.append(frame)

    @staticmethod
    def _print_prop_notify(payload: bytes) -> None:
        if len(payload) >= 4:
            siid, piid = payload[0], payload[1]
            try:
                type_name, value, _ = decode_value(payload, 2)
                print("[NOTIFY] prop (%d,%d) %s=%r" % (siid, piid, type_name, value))
            except ValueError:
                print("[NOTIFY] prop raw=%s" % payload.hex())
        else:
            print("[NOTIFY] prop raw=%s" % payload.hex())

    @staticmethod
    def _print_event_notify(payload: bytes) -> None:
        if len(payload) >= 8:
            utc = struct.unpack_from("<I", payload, 0)[0]
            seq = payload[4]
            siid, eiid = payload[5], payload[6]
            try:
                args = decode_args(payload[7:])
                print("[EVENT] (%d,%d) seq=%d utc=%d args=%s" %
                      (siid, eiid, seq, utc, args))
            except ValueError:
                print("[EVENT] raw=%s" % payload.hex())
        else:
            print("[EVENT] raw=%s" % payload.hex())

    def wait_for(self, opcodes: set[int], tid: int, timeout: float) -> Frame:
        deadline = time.time() + timeout
        while time.time() < deadline:
            for idx, frame in enumerate(self.pending):
                if frame.tid == tid and frame.opcode in opcodes:
                    return self.pending.pop(idx)
            self.poll(0.05)
        for idx, frame in enumerate(self.pending):
            if frame.tid == tid and frame.opcode in opcodes:
                return self.pending.pop(idx)
        raise TimeoutError("timeout waiting for response, tid=0x%02X" % tid)

    def request(self, opcode: int, response_opcode: int, payload: bytes,
                timeout: float = 2.0) -> Frame:
        tid = self.alloc_tid()
        self.send_frame(opcode, tid, payload)
        return self.wait_for({response_opcode}, tid, timeout)

    def get_prop(self, siid: int, piid: int, timeout: float) -> Frame:
        return self.request(OP_GET_PROP_REQ, OP_GET_PROP_RSP,
                            bytes([siid, piid]), timeout)

    def set_prop(self, siid: int, piid: int, type_name: str, value_text: str,
                 timeout: float) -> Frame:
        payload = bytes([siid, piid]) + encode_value(type_name, value_text)
        return self.request(OP_SET_PROP_REQ, OP_SET_PROP_RSP, payload, timeout)

    def action(self, siid: int, aiid: int, args: list[tuple[int, str, str]],
               timeout: float) -> Frame:
        payload = bytes([siid, aiid]) + encode_args(args)
        return self.request(OP_INVOKE_ACTION_REQ, OP_INVOKE_ACTION_RSP, payload, timeout)

    def event_ack(self, siid: int, eiid: int, seq: int, status: int = 0) -> None:
        self.send_frame(OP_EVENT_ACK, 0, bytes([siid, eiid, seq, status]))

    def reset(self, timeout: float) -> Frame:
        return self.request(OP_RESET_REQ, OP_RESET_RSP, b"", timeout)

    def channel_upload(self, siid: int, ciid: int, data: bytes,
                       checksum_type: int, timeout: float) -> tuple[int, str]:
        checksum = crc32_ieee(data) if checksum_type == CHECKSUM_CRC32 else 0
        start = struct.pack("<BBBBII", siid, ciid, DIR_UPLOAD,
                            checksum_type, len(data), checksum)
        tid = self.alloc_tid()
        self.send_frame(OP_CHANNEL_START_REQ, tid, start)
        rsp = self.wait_for({OP_CHANNEL_START_RSP}, tid, timeout)
        status = self._status_of(rsp.payload)
        if status != 0:
            return status, "START"
        offset = 0
        while offset < len(data):
            chunk = data[offset:offset + MAX_CHUNK]
            payload = bytes([siid, ciid]) + struct.pack("<I", offset) + chunk
            self.send_frame(OP_CHANNEL_DATA_REQ, tid, payload)
            rsp = self.wait_for({OP_CHANNEL_DATA_RSP}, tid, timeout)
            status = self._status_of(rsp.payload)
            if status != 0:
                self._channel_abort(siid, ciid, tid)
                return status, "DATA@%d" % offset
            if len(rsp.payload) >= 7:
                next_offset = struct.unpack_from("<I", rsp.payload, 3)[0]
            else:
                next_offset = offset + len(chunk)
            if next_offset <= offset:
                self._channel_abort(siid, ciid, tid)
                return 0x01, "DATA no progress"
            offset = next_offset
        end_rsp = self._channel_end(siid, ciid, tid, timeout)
        return self._status_of(end_rsp.payload), "END"

    def channel_download(self, siid: int, ciid: int, total_size: int,
                         checksum_type: int, timeout: float) -> tuple[int, str, bytes]:
        expected_crc = 0
        start = struct.pack("<BBBBII", siid, ciid, DIR_DOWNLOAD,
                            checksum_type, total_size, expected_crc)
        tid = self.alloc_tid()
        self.send_frame(OP_CHANNEL_START_REQ, tid, start)
        rsp = self.wait_for({OP_CHANNEL_START_RSP}, tid, timeout)
        status = self._status_of(rsp.payload)
        if status != 0:
            return status, "START", b""
        out = bytearray()
        offset = 0
        while offset < total_size:
            payload = bytes([siid, ciid]) + struct.pack("<I", offset)
            self.send_frame(OP_CHANNEL_READ_REQ, tid, payload)
            rsp = self.wait_for({OP_CHANNEL_READ_RSP}, tid, timeout)
            status = self._status_of(rsp.payload)
            if status != 0:
                self._channel_abort(siid, ciid, tid)
                return status, "READ@%d" % offset, bytes(out)
            if len(rsp.payload) < 7:
                self._channel_abort(siid, ciid, tid)
                return 0x06, "READ short", bytes(out)
            rsp_offset = struct.unpack_from("<I", rsp.payload, 3)[0]
            chunk = rsp.payload[7:]
            if rsp_offset != offset or not chunk:
                self._channel_abort(siid, ciid, tid)
                return 0x01, "READ bad data", bytes(out)
            out.extend(chunk)
            offset += len(chunk)
        done_rsp = self._channel_end(siid, ciid, tid, timeout)
        status = self._status_of(done_rsp.payload)
        if status != 0:
            return status, "END", bytes(out)
        return 0, "OK", bytes(out)

    def _channel_end(self, siid: int, ciid: int, tid: int, timeout: float) -> Frame:
        payload = bytes([siid, ciid])
        self.send_frame(OP_CHANNEL_END_REQ, tid, payload)
        return self.wait_for({OP_CHANNEL_END_RSP}, tid, timeout)

    def _channel_abort(self, siid: int, ciid: int, tid: int) -> None:
        self.send_frame(OP_CHANNEL_ABORT_REQ, tid, bytes([siid, ciid]))

    @staticmethod
    def _status_of(payload: bytes) -> int:
        return payload[0] if payload else 0x01


def run_selftest() -> int:
    # 1. CRC 已知向量
    assert crc16_ccitt(b"123456789") == 0x29B1
    assert crc32_ieee(b"123456789") == 0xCBF43926

    # 2. 帧编码与 C 端布局一致
    frame = encode_frame(0x03, 0x07, bytes([0x11, 0x22, 0x33]))
    assert frame[0] == 0xA5 and frame[1] == 0x01 and frame[2] == 0x00
    assert frame[3] == 0x05 and frame[4] == 0x00
    assert frame[5] == 0x03 and frame[6] == 0x07
    assert frame[7:10] == bytes([0x11, 0x22, 0x33])
    parser = FrameParser()
    got = parser.feed(frame[:5]) + parser.feed(frame[5:])
    assert len(got) == 1 and got[0].opcode == 0x03 and got[0].tid == 0x07
    assert got[0].payload == bytes([0x11, 0x22, 0x33])

    # 3. 损坏 CRC 丢弃
    bad = bytearray(frame)
    bad[-1] ^= 0xFF
    assert FrameParser().feed(bytes(bad)) == []

    # 4. 值编解码
    enc = encode_value("uint16", "0x1234")
    assert enc == bytes([TYPE_UINT16, 2, 0x34, 0x12])
    tname, value, end = decode_value(enc)
    assert tname == "uint16" and value == 0x1234 and end == len(enc)

    # 5. 回环设备读写方法
    sim = HostSimulator(LoopbackTransport())
    rsp = sim.get_prop(1, 2, 1.0)
    assert sim._status_of(rsp.payload) == 0
    tname, val, _ = decode_value(rsp.payload, 3)
    assert tname == "uint16" and val == 0x1234

    rsp = sim.set_prop(1, 2, "uint16", "0x5678", 1.0)
    assert sim._status_of(rsp.payload) == 0
    rsp = sim.get_prop(1, 2, 1.0)
    _, val, _ = decode_value(rsp.payload, 3)
    assert val == 0x5678

    rsp = sim.action(1, 1, [(1, "uint16", "0x1122")], 1.0)
    assert sim._status_of(rsp.payload) == 0
    assert rsp.payload[3] == 1
    print("selftest OK")
    return 0


def print_status(status: int, what: str) -> None:
    print("%s status=0x%02X (%s)" % (what, status, STATUS_NAMES.get(status, "?")))


def detect_checksum(name: str) -> int:
    return CHECKSUM_CRC32 if name == "crc32" else CHECKSUM_NONE


def build_transport(args):
    if args.loopback:
        return LoopbackTransport()
    if args.port:
        return SerialTransport(args.port, args.baud, args.timeout)
    if args.tcp:
        host, port = args.tcp.rsplit(":", 1)
        return SocketTransport(host, int(port), args.timeout)
    raise SystemExit("需要指定 --loopback / --port / --tcp")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="kj_things_model host simulator")
    ap.add_argument("--port", help="串口设备，如 COM5（需要 pyserial）")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--tcp", help="TCP 地址 host:port")
    ap.add_argument("--loopback", action="store_true", help="使用内置 MockDevice")
    ap.add_argument("--timeout", type=float, default=2.0)

    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("selftest")

    p_get = sub.add_parser("get")
    p_get.add_argument("siid", type=int)
    p_get.add_argument("piid", type=int)

    p_set = sub.add_parser("set")
    p_set.add_argument("siid", type=int)
    p_set.add_argument("piid", type=int)
    p_set.add_argument("type")
    p_set.add_argument("value")

    p_act = sub.add_parser("action")
    p_act.add_argument("siid", type=int)
    p_act.add_argument("aiid", type=int)
    p_act.add_argument("args", nargs="*", help="id:type:value")

    p_ack = sub.add_parser("event-ack")
    p_ack.add_argument("siid", type=int)
    p_ack.add_argument("eiid", type=int)
    p_ack.add_argument("seq", type=int)
    p_ack.add_argument("status", type=int, default=0)

    sub.add_parser("reset")

    p_up = sub.add_parser("upload")
    p_up.add_argument("siid", type=int)
    p_up.add_argument("ciid", type=int)
    p_up.add_argument("file")
    p_up.add_argument("--checksum", choices=["none", "crc32"], default="crc32")

    p_down = sub.add_parser("download")
    p_down.add_argument("siid", type=int)
    p_down.add_argument("ciid", type=int)
    p_down.add_argument("size", type=int)
    p_down.add_argument("file")
    p_down.add_argument("--checksum", choices=["none", "crc32"], default="none")

    args = ap.parse_args(argv)
    if args.cmd == "selftest":
        return run_selftest()

    transport = build_transport(args)
    sim = HostSimulator(transport)
    try:
        if args.cmd == "get":
            rsp = sim.get_prop(args.siid, args.piid, args.timeout)
            status = sim._status_of(rsp.payload)
            print_status(status, "GET_PROP")
            if status == 0 and len(rsp.payload) >= 5:
                tname, val, _ = decode_value(rsp.payload, 3)
                print("  (%d,%d) %s=%r" % (args.siid, args.piid, tname, val))
            return 0 if status == 0 else 1

        if args.cmd == "set":
            rsp = sim.set_prop(args.siid, args.piid, args.type, args.value, args.timeout)
            status = sim._status_of(rsp.payload)
            print_status(status, "SET_PROP")
            return 0 if status == 0 else 1

        if args.cmd == "action":
            parsed_args = []
            for item in args.args:
                parts = item.split(":", 2)
                if len(parts) != 3:
                    raise SystemExit("参数格式应为 id:type:value")
                parsed_args.append((int(parts[0], 0), parts[1], parts[2]))
            rsp = sim.action(args.siid, args.aiid, parsed_args, args.timeout)
            status = sim._status_of(rsp.payload)
            print_status(status, "INVOKE_ACTION")
            if status == 0 and len(rsp.payload) >= 4:
                try:
                    out = decode_args(rsp.payload[3:])
                    print("  out=%s" % (out,))
                except ValueError as exc:
                    print("  out decode failed: %s" % exc)
            return 0 if status == 0 else 1

        if args.cmd == "event-ack":
            sim.event_ack(args.siid, args.eiid, args.seq, args.status)
            print("EVENT_ACK sent")
            return 0

        if args.cmd == "reset":
            rsp = sim.reset(args.timeout)
            status = sim._status_of(rsp.payload)
            print_status(status, "RESET")
            return 0 if status == 0 else 1

        if args.cmd == "upload":
            with open(args.file, "rb") as fh:
                data = fh.read()
            status, stage = sim.channel_upload(args.siid, args.ciid, data,
                                               detect_checksum(args.checksum),
                                               args.timeout)
            print_status(status, "UPLOAD %s (%d bytes)" % (stage, len(data)))
            return 0 if status == 0 else 1

        if args.cmd == "download":
            status, stage, data = sim.channel_download(args.siid, args.ciid,
                                                       args.size,
                                                       detect_checksum(args.checksum),
                                                       args.timeout)
            print_status(status, "DOWNLOAD %s (%d bytes)" % (stage, len(data)))
            if status == 0:
                with open(args.file, "wb") as fh:
                    fh.write(data)
            return 0 if status == 0 else 1
    except (TimeoutError, TransportError, ValueError) as exc:
        print("error: %s" % exc, file=sys.stderr)
        return 2
    finally:
        close = getattr(transport, "close", None)
        if close is not None:
            close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
