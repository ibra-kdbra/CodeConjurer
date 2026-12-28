"""Computes the numbers that random_test.cpp, linear_filter_test.cpp and pose_filter_test.cpp compare the library with.

An independent implementation with numpy, written from the formulas and not from the C++ code. Matrices are inverted
and covariances updated in the plain textbook way. Run: python3 reference_values.py
"""

import math

import numpy as np

MASK = (1 << 64) - 1
STEP = 0x9E3779B97F4A7C15


def mix(v):
    v = ((v ^ (v >> 30)) * 0xBF58476D1CE4E5B9) & MASK
    v = ((v ^ (v >> 27)) * 0x94D049BB133111EB) & MASK
    return v ^ (v >> 31)


def stream(seed, number):
    """SplitMix64 whose start is mixed from the seed and the number of the stream."""
    state = mix((mix((seed + STEP) & MASK) + STEP * number) & MASK)
    while True:
        state = (state + STEP) & MASK
        yield mix(state)


def normals(bits):
    """Polar method."""
    while True:
        u = 2 * ((next(bits) >> 11) / 2**53) - 1
        v = 2 * ((next(bits) >> 11) / 2**53) - 1
        s = u * u + v * v
        if 0 < s < 1:
            f = math.sqrt(-2 * math.log(s) / s)
            yield u * f
            yield v * f


def predict(x, p, noise, t):
    f = np.eye(4)
    f[0, 2] = f[1, 3] = t
    q = noise**2 * np.kron(np.array([[t**3 / 3, t**2 / 2], [t**2 / 2, t]]), np.eye(2))
    return f @ x, f @ p @ f.T + q


def update(x, p, z, sd):
    h = np.eye(2, 4)
    s = h @ p @ h.T + sd**2 * np.eye(2)
    k = p @ h.T @ np.linalg.inv(s)
    d = z - h @ x
    likelihood = math.exp(-0.5 * d @ np.linalg.inv(s) @ d) / math.sqrt(np.linalg.det(2 * math.pi * s))
    return x + k @ d, (np.eye(4) - k @ h) @ p, likelihood


def merge(weights, xs, ps):
    x = sum(w * a for w, a in zip(weights, xs))
    return x, sum(w * (p + np.outer(a - x, a - x)) for w, a, p in zip(weights, xs, ps))


def linear_filter(fixes, end, sd, noises, stay):
    """Interacting multiple models; one model is the ordinary Kalman filter."""
    (t0, *z0), (t1, *z1) = fixes[:2]
    z0, z1, t = np.array(z0), np.array(z1), t1 - t0
    x = np.concatenate([z1, (z1 - z0) / t])
    p = np.kron(sd**2 * np.array([[1, 1 / t], [1 / t, 2 / t**2]]), np.eye(2))
    p[2:, 2:] += noises[-1] ** 2 * t / 3 * np.eye(2)
    n = len(noises)
    xs, ps, w = [x] * n, [p] * n, np.full(n, 1 / n)
    now = t1
    for when, *z in fixes[2:] + [(end,)]:
        t = when - now
        if n == 2:
            a, b = (1 - math.exp(-t / s) for s in stay)
            change = np.array([[1 - a, a], [b, 1 - b]])
            new = w @ change
            mixed = [merge(w * change[:, j] / new[j], xs, ps) for j in range(2)]
            xs, ps, w = [m[0] for m in mixed], [m[1] for m in mixed], new
        for j in range(n):
            xs[j], ps[j] = predict(xs[j], ps[j], noises[j], t)
        if z:
            results = [update(xs[j], ps[j], np.array(z), sd) for j in range(n)]
            xs, ps = [r[0] for r in results], [r[1] for r in results]
            w = w * np.array([r[2] for r in results])
            w /= w.sum()
        now = when
    return merge(w, xs, ps)


# --- Extended and unscented filter: x, y, heading, speed, gyro offset ---------------------------------------------------

def wrap(a):
    return math.atan2(math.sin(a), math.cos(a))


def derivative(m, p, rate, density):
    """Differential equations of the mean and the covariance. The library uses their solution in closed form."""
    _, _, h, v, b = m
    a = np.zeros((5, 5))
    a[0, 2], a[0, 3] = -v * math.sin(h), math.cos(h)
    a[1, 2], a[1, 3] = v * math.cos(h), math.sin(h)
    a[2, 4] = -1
    return np.array([v * math.cos(h), v * math.sin(h), rate - b, 0, 0]), a @ p + p @ a.T + density


def flow(m, p, rate, density, seconds, parts=40):
    """Runge-Kutta method of fourth order."""
    h = seconds / parts
    for _ in range(parts):
        m1, p1 = derivative(m, p, rate, density)
        m2, p2 = derivative(m + h / 2 * m1, p + h / 2 * p1, rate, density)
        m3, p3 = derivative(m + h / 2 * m2, p + h / 2 * p2, rate, density)
        m4, p4 = derivative(m + h * m3, p + h * p3, rate, density)
        m, p = m + h / 6 * (m1 + 2 * m2 + 2 * m3 + m4), p + h / 6 * (p1 + 2 * p2 + 2 * p3 + p4)
    return m, p


def sigma_points(m, p):
    root = np.linalg.cholesky(5 * p)
    points = [m] + [m + c for c in root.T] + [m - c for c in root.T]
    return points, [0.0] + [0.1] * 10, [2.0] + [0.1] * 10


def moments(points, values, mean_weights, weights, angle):
    """Mean and covariance of the values, and their covariance with the points."""
    mean = sum(w * v for w, v in zip(mean_weights, values))
    mean[angle] = math.atan2(sum(w * math.sin(v[angle]) for w, v in zip(mean_weights, values)),
                             sum(w * math.cos(v[angle]) for w, v in zip(mean_weights, values)))
    errors = [v - mean for v in values]
    for e in errors:
        e[angle] = wrap(e[angle])
    return (mean, sum(w * np.outer(e, e) for w, e in zip(weights, errors)),
            sum(w * np.outer(x - points[0], e) for w, x, e in zip(weights, points, errors)))


def pose_filter(unscented, events, m, p, noise):
    density = np.diag([0, 0, noise["turn"] ** 2 + noise["gyro"] ** 2 / noise["rate"], noise["speed"] ** 2,
                       noise["walk"] ** 2])
    now = 0.0
    for when, kind, *z in events:
        if kind == "gyro":  # the mean rate since the last sample
            _, q = flow(m, np.zeros((5, 5)), z[0], density, when - now)
            if unscented:
                points, mean_weights, weights = sigma_points(m, p)
                ends = [flow(x, p, z[0], density, when - now)[0] for x in points]
                m, p, _ = moments(points, ends, mean_weights, weights, 2)
                p = p + q
            else:
                m, p = flow(m, p, z[0], density, when - now)
            now = when
        else:
            if kind == "gps":
                r = np.eye(2) * noise["gps"] ** 2
                error, h = np.array(z) - m[:2], np.eye(2, 5)
                s, cross = h @ p @ h.T + r, p @ h.T
            else:
                r = np.diag([noise["range"] ** 2, noise["bearing"] ** 2])
                bx, by = z[2:]

                def view(x):
                    return np.array([math.hypot(bx - x[0], by - x[1]), wrap(math.atan2(by - x[1], bx - x[0]) - x[2])])

                if unscented:
                    points, mean_weights, weights = sigma_points(m, p)
                    mean, s, cross = moments(points, [view(x) for x in points], mean_weights, weights, 1)
                    s = s + r
                else:
                    mean, d = view(m), math.hypot(bx - m[0], by - m[1])
                    h = np.array([[(m[0] - bx) / d, (m[1] - by) / d, 0, 0, 0],
                                  [(by - m[1]) / d**2, (m[0] - bx) / d**2, -1, 0, 0]])
                    s, cross = h @ p @ h.T + r, p @ h.T
                error = np.array(z[:2]) - mean
                error[1] = wrap(error[1])
            gain = cross @ np.linalg.inv(s)
            m, p = m + gain @ error, p - gain @ s @ gain.T
        m[2] = wrap(m[2])
    return m, p


def show(name, values):
    print(name, ", ".join(repr(float(v)) for v in values))


if __name__ == "__main__":
    bits = stream(42, 3)
    print("bits, seed 42, stream 3:", ", ".join(f"{next(bits)}u" for _ in range(4)))
    bits = stream(2**64 - 1, 1)
    print("bits, seed 2^64-1, stream 1:", ", ".join(f"{next(bits)}u" for _ in range(2)))
    numbers = normals(stream(7, 2))
    show("normal, seed 7, stream 2:", [next(numbers) for _ in range(6)])

    fixes = [(0, 10, -5), (1, 14, -4), (2, 19, -1), (2.5, 21, -1), (4, 26, 4), (5, 27, 9), (7.25, 24, 21), (8, 20, 26)]
    for noises in ([1.5], [0.2, 2.0]):
        x, p = linear_filter(fixes, 9.5, 2.0, noises, (20, 8))
        show(f"noise {noises}: x, y, speed", [x[0], x[1], np.hypot(x[2], x[3])])
        show("  heading", [math.atan2(x[3], x[2])])
        show("  P xx, xy, yy", [p[0, 0], p[0, 1], p[1, 1]])
        truth = np.array([15, 40, 3 * math.cos(2), 3 * math.sin(2)])
        show("  NEES for x 15, y 40, heading 2, speed 3", [(truth - x) @ np.linalg.inv(p) @ (truth - x)])

    # A circle with a radius of 8 m at 4 m/s, which leads through 180 degrees. The errors are made up.
    events = []
    for k in range(1, 29):
        t = 0.25 * k
        x, y = 8 * math.sin(0.5 * t), 8 - 8 * math.cos(0.5 * t)
        events.append((t, "gyro", 0.52 + 0.01 * (k % 3 - 1)))
        if k % 4 == 0:
            events.append((t, "gps", x + 2 * math.sin(k), y + 2 * math.cos(3 * k)))
        if k % 6 == 0:
            events.append((t, "beacon", math.hypot(-10 - x, 15 - y) + math.sin(2 * k),
                           wrap(math.atan2(15 - y, -10 - x) - 0.5 * t + 0.02 * math.cos(k)), -10, 15))
    noise = {"gps": 3, "range": 1, "bearing": 0.02, "gyro": 0.01, "rate": 4, "walk": 0.002, "turn": 0.03, "speed": 0.5}
    for unscented in (False, True):
        m, p = pose_filter(unscented, events, np.array([1, -1, 0.2, 4.5, 0]), np.diag([4, 4, 0.09, 1, 0.0025]), noise)
        show("unscented" if unscented else "extended", m)
        show("  standard deviations", np.sqrt(np.diag(p)))
        show("  P xy", [p[0, 1]])
