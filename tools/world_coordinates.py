import math
import struct


def f32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


def gta_position_to_unreal(position, origin=(0, 0, 0)):
    return [(position[0] - origin[0]) * 100,
            -(position[1] - origin[1]) * 100,
            (position[2] - origin[2]) * 100]


def ipl_game_rotation(rotation, flags=0):
    x, y, z, w = map(f32, rotation)
    if not all(math.isfinite(value) for value in (x, y, z, w)):
        raise ValueError("Non-finite IPL quaternion")
    if abs(x) > f32(0.05) or abs(y) > f32(0.05) or (flags & 512 and x != 0 and y != 0):
        return [-x, -y, -z, w]
    if abs(w) > 1:
        raise ValueError("IPL heading shortcut requires quaternion w in [-1, 1]")
    heading = f32(f32(math.acos(w)) * (2 if z < 0 else -2))
    return [0, 0, math.sin(heading / 2), math.cos(heading / 2)]


def gta_rotation_to_unreal(rotation):
    x, y, z, w = rotation
    length = math.sqrt(x*x + y*y + z*z + w*w)
    if length < 1e-8:
        raise ValueError("Zero-length quaternion")
    return [-x / length, y / length, -z / length, w / length]


def rotate(rotation, point):
    x, y, z, w = rotation
    px, py, pz = point
    return [(1-2*(y*y+z*z))*px + 2*(x*y-z*w)*py + 2*(x*z+y*w)*pz,
            2*(x*y+z*w)*px + (1-2*(x*x+z*z))*py + 2*(y*z-x*w)*pz,
            2*(x*z-y*w)*px + 2*(y*z+x*w)*py + (1-2*(x*x+y*y))*pz]

