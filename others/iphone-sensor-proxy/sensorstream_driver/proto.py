"""
Pure-Python Protobuf wire format decoder for the SensorStream schema.

Implements a minimal protobuf parser for the specific .proto schema
without requiring the ``protobuf`` package. Only decoding is needed
(messages come from the iPhone SensorStream app).

Wire types:
    0 = varint (int32, int64, uint32, uint64, bool, enum)
    1 = 64-bit  (fixed64, sfixed64, double)
    2 = length-delimited (bytes, string, embedded messages, packed repeated)
    5 = 32-bit  (fixed32, sfixed32, float)
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field
from typing import List


# ---------------------------------------------------------------------------
#  Wire format helpers
# ---------------------------------------------------------------------------

def _decode_varint(data: bytes, offset: int) -> tuple[int, int]:
    """Decode a Protobuf varint at *offset*.  Returns ``(value, new_offset)``."""
    value = 0
    shift = 0
    while True:
        if offset >= len(data):
            raise ValueError("Truncated varint")
        b = data[offset]
        value |= (b & 0x7F) << shift
        shift += 7
        offset += 1
        if not (b & 0x80):
            break
    return value, offset


def _decode_varint_signed(data: bytes, offset: int) -> tuple[int, int]:
    """Decode a signed varint (zigzag)."""
    raw, offset = _decode_varint(data, offset)
    # Zigzag decoding
    return (raw >> 1) ^ -(raw & 1), offset


def _decode_fixed32(data: bytes, offset: int) -> tuple[float, int]:
    """Decode a fixed32 (float) at *offset*."""
    val = struct.unpack_from("<f", data, offset)[0]
    return val, offset + 4


def _decode_fixed64(data: bytes, offset: int) -> tuple[float, int]:
    """Decode a fixed64 (double) at *offset*."""
    val = struct.unpack_from("<d", data, offset)[0]
    return val, offset + 8


def _decode_length_delimited(data: bytes, offset: int) -> tuple[bytes, int]:
    """Decode a length-delimited field.  Returns ``(raw_bytes, new_offset)``."""
    length, offset = _decode_varint(data, offset)
    chunk = data[offset:offset + length]
    if len(chunk) != length:
        raise ValueError("Truncated length-delimited field")
    return chunk, offset + length


# ---------------------------------------------------------------------------
#  Data classes mirroring the .proto schema
# ---------------------------------------------------------------------------

@dataclass
class Vector3:
    x: float = 0.0
    y: float = 0.0
    z: float = 0.0

    @classmethod
    def from_wire(cls, buf: bytes) -> "Vector3":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 5:
                obj.x, off = _decode_fixed32(buf, off)
            elif field == 2 and wire == 5:
                obj.y, off = _decode_fixed32(buf, off)
            elif field == 3 and wire == 5:
                obj.z, off = _decode_fixed32(buf, off)
            else:
                off = _skip_field(buf, off, wire)
        return obj


@dataclass
class Quaternion:
    x: float = 0.0
    y: float = 0.0
    z: float = 0.0
    w: float = 0.0

    @classmethod
    def from_wire(cls, buf: bytes) -> "Quaternion":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 5:
                obj.x, off = _decode_fixed32(buf, off)
            elif field == 2 and wire == 5:
                obj.y, off = _decode_fixed32(buf, off)
            elif field == 3 and wire == 5:
                obj.z, off = _decode_fixed32(buf, off)
            elif field == 4 and wire == 5:
                obj.w, off = _decode_fixed32(buf, off)
            else:
                off = _skip_field(buf, off, wire)
        return obj


@dataclass
class IMUData:
    timestamp: int = 0
    accel: Vector3 = field(default_factory=Vector3)
    gyro: Vector3 = field(default_factory=Vector3)
    orientation: Quaternion = field(default_factory=Quaternion)
    frame_id: str = ""

    @classmethod
    def from_wire(cls, buf: bytes) -> "IMUData":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 0:
                obj.timestamp, off = _decode_varint(buf, off)
            elif field == 2 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.accel = Vector3.from_wire(sub)
            elif field == 3 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.gyro = Vector3.from_wire(sub)
            elif field == 4 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.orientation = Quaternion.from_wire(sub)
            elif field == 5 and wire == 2:
                raw, off = _decode_length_delimited(buf, off)
                obj.frame_id = raw.decode("utf-8", errors="replace")
            else:
                off = _skip_field(buf, off, wire)
        return obj


@dataclass
class CameraData:
    timestamp: int = 0
    width: int = 0
    height: int = 0
    encoding: str = ""
    image_data: bytes = b""
    frame_id: str = ""

    @classmethod
    def from_wire(cls, buf: bytes) -> "CameraData":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 0:
                obj.timestamp, off = _decode_varint(buf, off)
            elif field == 2 and wire == 0:
                obj.width, off = _decode_varint(buf, off)
            elif field == 3 and wire == 0:
                obj.height, off = _decode_varint(buf, off)
            elif field == 4 and wire == 2:
                raw, off = _decode_length_delimited(buf, off)
                obj.encoding = raw.decode("utf-8", errors="replace")
            elif field == 5 and wire == 2:
                obj.image_data, off = _decode_length_delimited(buf, off)
            elif field == 6 and wire == 2:
                raw, off = _decode_length_delimited(buf, off)
                obj.frame_id = raw.decode("utf-8", errors="replace")
            else:
                off = _skip_field(buf, off, wire)
        return obj


@dataclass
class DepthImage:
    timestamp: int = 0
    width: int = 0
    height: int = 0
    encoding: str = ""
    depth_data: bytes = b""
    frame_id: str = ""

    @classmethod
    def from_wire(cls, buf: bytes) -> "DepthImage":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 0:
                obj.timestamp, off = _decode_varint(buf, off)
            elif field == 2 and wire == 0:
                obj.width, off = _decode_varint(buf, off)
            elif field == 3 and wire == 0:
                obj.height, off = _decode_varint(buf, off)
            elif field == 4 and wire == 2:
                raw, off = _decode_length_delimited(buf, off)
                obj.encoding = raw.decode("utf-8", errors="replace")
            elif field == 5 and wire == 2:
                obj.depth_data, off = _decode_length_delimited(buf, off)
            elif field == 6 and wire == 2:
                raw, off = _decode_length_delimited(buf, off)
                obj.frame_id = raw.decode("utf-8", errors="replace")
            else:
                off = _skip_field(buf, off, wire)
        return obj


@dataclass
class PointField:
    name: str = ""
    offset: int = 0
    datatype: int = 0
    count: int = 0

    @classmethod
    def from_wire(cls, buf: bytes) -> "PointField":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 2:
                raw, off = _decode_length_delimited(buf, off)
                obj.name = raw.decode("utf-8", errors="replace")
            elif field == 2 and wire == 0:
                obj.offset, off = _decode_varint(buf, off)
            elif field == 3 and wire == 0:
                obj.datatype, off = _decode_varint(buf, off)
            elif field == 4 and wire == 0:
                obj.count, off = _decode_varint(buf, off)
            else:
                off = _skip_field(buf, off, wire)
        return obj


@dataclass
class PointCloud2:
    timestamp: int = 0
    frame_id: str = ""
    height: int = 0
    width: int = 0
    fields: List[PointField] = field(default_factory=list)
    is_bigendian: bool = False
    point_step: int = 0
    row_step: int = 0
    data: bytes = b""
    is_dense: bool = False

    @classmethod
    def from_wire(cls, buf: bytes) -> "PointCloud2":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 0:
                obj.timestamp, off = _decode_varint(buf, off)
            elif field == 2 and wire == 2:
                raw, off = _decode_length_delimited(buf, off)
                obj.frame_id = raw.decode("utf-8", errors="replace")
            elif field == 3 and wire == 0:
                obj.height, off = _decode_varint(buf, off)
            elif field == 4 and wire == 0:
                obj.width, off = _decode_varint(buf, off)
            elif field == 5 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.fields.append(PointField.from_wire(sub))
            elif field == 6 and wire == 0:
                raw, off = _decode_varint(buf, off)
                obj.is_bigendian = bool(raw)
            elif field == 7 and wire == 0:
                obj.point_step, off = _decode_varint(buf, off)
            elif field == 8 and wire == 0:
                obj.row_step, off = _decode_varint(buf, off)
            elif field == 9 and wire == 2:
                obj.data, off = _decode_length_delimited(buf, off)
            elif field == 10 and wire == 0:
                raw, off = _decode_varint(buf, off)
                obj.is_dense = bool(raw)
            else:
                off = _skip_field(buf, off, wire)
        return obj


@dataclass
class NavSatStatus:
    status: int = 0
    service: int = 0

    @classmethod
    def from_wire(cls, buf: bytes) -> "NavSatStatus":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 0:
                obj.status, off = _decode_varint_signed(buf, off)
            elif field == 2 and wire == 0:
                obj.service, off = _decode_varint(buf, off)
            else:
                off = _skip_field(buf, off, wire)
        return obj


@dataclass
class NavSatFix:
    timestamp: int = 0
    frame_id: str = ""
    status: NavSatStatus = field(default_factory=NavSatStatus)
    latitude: float = 0.0
    longitude: float = 0.0
    altitude: float = 0.0
    position_covariance: List[float] = field(default_factory=list)
    position_covariance_type: int = 0

    @classmethod
    def from_wire(cls, buf: bytes) -> "NavSatFix":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 0:
                obj.timestamp, off = _decode_varint(buf, off)
            elif field == 2 and wire == 2:
                raw, off = _decode_length_delimited(buf, off)
                obj.frame_id = raw.decode("utf-8", errors="replace")
            elif field == 3 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.status = NavSatStatus.from_wire(sub)
            elif field == 4 and wire == 1:
                obj.latitude, off = _decode_fixed64(buf, off)
            elif field == 5 and wire == 1:
                obj.longitude, off = _decode_fixed64(buf, off)
            elif field == 6 and wire == 1:
                obj.altitude, off = _decode_fixed64(buf, off)
            elif field == 7 and wire == 2:
                raw, off = _decode_length_delimited(buf, off)
                # packed repeated double
                o = 0
                while o < len(raw):
                    v, o = _decode_fixed64(raw, o)
                    obj.position_covariance.append(v)
            elif field == 8 and wire == 0:
                obj.position_covariance_type, off = _decode_varint(buf, off)
            else:
                off = _skip_field(buf, off, wire)
        return obj


@dataclass
class SensorMessage:
    """Top-level message with oneof sensor_data."""
    imu: IMUData | None = None
    camera: CameraData | None = None
    depth: DepthImage | None = None
    gps: NavSatFix | None = None
    pointcloud: PointCloud2 | None = None

    @classmethod
    def from_bytes(cls, buf: bytes) -> "SensorMessage":
        obj = cls()
        off = 0
        while off < len(buf):
            tag, off = _decode_varint(buf, off)
            field = tag >> 3
            wire = tag & 7
            if field == 1 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.imu = IMUData.from_wire(sub)
            elif field == 2 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.camera = CameraData.from_wire(sub)
            elif field == 3 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.depth = DepthImage.from_wire(sub)
            elif field == 4 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.gps = NavSatFix.from_wire(sub)
            elif field == 5 and wire == 2:
                sub, off = _decode_length_delimited(buf, off)
                obj.pointcloud = PointCloud2.from_wire(sub)
            else:
                off = _skip_field(buf, off, wire)
        return obj


# ---------------------------------------------------------------------------
#  Field skipping helper
# ---------------------------------------------------------------------------

def _skip_field(data: bytes, offset: int, wire_type: int) -> int:
    """Advance *offset* past a field of the given wire type."""
    if wire_type == 0:  # varint
        while offset < len(data) and (data[offset] & 0x80):
            offset += 1
        offset += 1
    elif wire_type == 1:  # 64-bit
        offset += 8
    elif wire_type == 2:  # length-delimited
        length, offset = _decode_varint(data, offset)
        offset += length
    elif wire_type == 5:  # 32-bit
        offset += 4
    else:
        raise ValueError(f"Unknown wire type {wire_type} at offset {offset}")
    if offset > len(data):
        raise ValueError("Field extends past end of data")
    return offset
