"""Rotation math for the mocap package: 3x3 matrices and quaternions in plain Python.

Column convention throughout: a matrix or quaternion rotates a vector as `R v`, and a child's world rotation is its
parent's world rotation times its local one (`world = parent * local`). A quaternion is (x, y, z, w), the order a
JointClip file stores. A matrix is three rows of three numbers. Nothing here imports Maya, so the readers and the
retarget run, and are tested, outside it.
"""

from __future__ import annotations

import math

Quaternion = tuple[float, float, float, float]
Matrix = tuple[tuple[float, float, float], tuple[float, float, float], tuple[float, float, float]]
Vector = tuple[float, float, float]

IDENTITY_QUATERNION: Quaternion = (0.0, 0.0, 0.0, 1.0)
IDENTITY_MATRIX: Matrix = ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))

# Below this a vector or a rotation is treated as zero.
_EPSILON = 1e-12


def matrix_multiply(a: Matrix, b: Matrix) -> Matrix:
    return tuple(tuple(sum(a[row][k] * b[k][column] for k in range(3)) for column in range(3)) for row in range(3))


def matrix_transpose(a: Matrix) -> Matrix:
    return tuple(tuple(a[column][row] for column in range(3)) for row in range(3))


def matrix_rotate(a: Matrix, v: Vector) -> Vector:
    return (
        a[0][0] * v[0] + a[0][1] * v[1] + a[0][2] * v[2],
        a[1][0] * v[0] + a[1][1] * v[1] + a[1][2] * v[2],
        a[2][0] * v[0] + a[2][1] * v[1] + a[2][2] * v[2],
    )


def axis_matrix(axis: str, radians: float) -> Matrix:
    """The rotation of radians about 'x', 'y' or 'z'."""
    c, s = math.cos(radians), math.sin(radians)
    if axis == "x":
        return ((1.0, 0.0, 0.0), (0.0, c, -s), (0.0, s, c))
    if axis == "y":
        return ((c, 0.0, s), (0.0, 1.0, 0.0), (-s, 0.0, c))
    if axis == "z":
        return ((c, -s, 0.0), (s, c, 0.0), (0.0, 0.0, 1.0))
    raise ValueError(f"'{axis}' is not an axis")


def euler_matrix(angles: dict[str, float], order: str) -> Matrix:
    """The rotation that turns about the axes in `order` one after the other (Maya's rotate order: "xyz" turns about x
    first), angles in radians by axis name. An axis missing from angles turns by 0."""
    result = IDENTITY_MATRIX
    for axis in order:
        result = matrix_multiply(axis_matrix(axis, angles.get(axis, 0.0)), result)
    return result


def matrix_to_quaternion(m: Matrix) -> Quaternion:
    trace = m[0][0] + m[1][1] + m[2][2]
    if trace > 0.0:
        s = math.sqrt(trace + 1.0) * 2.0
        q = ((m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, 0.25 * s)
    elif m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2.0
        q = (0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[2][1] - m[1][2]) / s)
    elif m[1][1] > m[2][2]:
        s = math.sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2.0
        q = ((m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s, (m[0][2] - m[2][0]) / s)
    else:
        s = math.sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2.0
        q = ((m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s, (m[1][0] - m[0][1]) / s)
    return quaternion_normalize(q)


def quaternion_to_matrix(q: Quaternion) -> Matrix:
    x, y, z, w = q
    return (
        (1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - z * w), 2.0 * (x * z + y * w)),
        (2.0 * (x * y + z * w), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - x * w)),
        (2.0 * (x * z - y * w), 2.0 * (y * z + x * w), 1.0 - 2.0 * (x * x + y * y)),
    )


def quaternion_multiply(a: Quaternion, b: Quaternion) -> Quaternion:
    """a * b: b turns first, then a."""
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def quaternion_inverse(q: Quaternion) -> Quaternion:
    """The inverse of a unit quaternion."""
    return (-q[0], -q[1], -q[2], q[3])


def quaternion_normalize(q: Quaternion) -> Quaternion:
    length = math.sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3])
    if length < _EPSILON:
        return IDENTITY_QUATERNION
    return (q[0] / length, q[1] / length, q[2] / length, q[3] / length)


def quaternion_rotate(q: Quaternion, v: Vector) -> Vector:
    return matrix_rotate(quaternion_to_matrix(q), v)


def quaternion_dot(a: Quaternion, b: Quaternion) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]


def quaternion_nearest(q: Quaternion, reference: Quaternion) -> Quaternion:
    """q or -q, whichever is on the same side as reference, so a curve through the frames doesn't flip."""
    if quaternion_dot(q, reference) < 0.0:
        return (-q[0], -q[1], -q[2], -q[3])
    return q


def quaternion_slerp(a: Quaternion, b: Quaternion, t: float) -> Quaternion:
    """From a (t = 0) to b (t = 1) along the shorter arc."""
    b = quaternion_nearest(b, a)
    dot = min(1.0, quaternion_dot(a, b))
    if dot > 0.9995:
        return quaternion_normalize(tuple(a[i] + (b[i] - a[i]) * t for i in range(4)))
    angle = math.acos(dot)
    sin_angle = math.sin(angle)
    wa = math.sin((1.0 - t) * angle) / sin_angle
    wb = math.sin(t * angle) / sin_angle
    return quaternion_normalize(tuple(a[i] * wa + b[i] * wb for i in range(4)))


def quaternion_share(q: Quaternion, share: float) -> Quaternion:
    """The fraction `share` of the rotation q, from the identity along the shorter arc."""
    return quaternion_slerp(IDENTITY_QUATERNION, q, share)


def vector_normalize(v: Vector) -> Vector:
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if length < _EPSILON:
        return (0.0, 0.0, 0.0)
    return (v[0] / length, v[1] / length, v[2] / length)


def vector_cross(a: Vector, b: Vector) -> Vector:
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def vector_dot(a: Vector, b: Vector) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def quaternion_between(a: Vector, b: Vector) -> Quaternion:
    """The shortest rotation that turns the direction a onto the direction b. The identity when either is zero. For
    opposite directions, a half turn about any axis perpendicular to a."""
    a, b = vector_normalize(a), vector_normalize(b)
    if a == (0.0, 0.0, 0.0) or b == (0.0, 0.0, 0.0):
        return IDENTITY_QUATERNION
    dot = vector_dot(a, b)
    if dot < -0.999999:
        axis = vector_cross(a, (1.0, 0.0, 0.0))
        if vector_dot(axis, axis) < 1e-6:
            axis = vector_cross(a, (0.0, 1.0, 0.0))
        axis = vector_normalize(axis)
        return (axis[0], axis[1], axis[2], 0.0)
    axis = vector_cross(a, b)
    return quaternion_normalize((axis[0], axis[1], axis[2], 1.0 + dot))
