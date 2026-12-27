"""Thins the figure's dense lofts to a phone's triangles: edges collapse one by one, the cheapest first, always on to a
vertex that is there already, so every vertex keeps its place in its loft (row and column) and with it its place on the sheet."""
import heapq
import numpy as np


def grid_mesh(rows, columns, closed, points):
    """A grid's triangles by vertex number (row times columns plus column), each cell cut along its shorter diagonal."""
    index = np.arange(rows * columns).reshape(rows, columns)
    wide = np.concatenate([index, index[:, :1]], 1) if closed else index
    a, b, c, d = wide[:-1, :-1].ravel(), wide[1:, :-1].ravel(), wide[1:, 1:].ravel(), wide[:-1, 1:].ravel()
    p = points
    first = ((p[a] - p[c]) ** 2).sum(1) <= ((p[b] - p[d]) ** 2).sum(1)
    return np.concatenate([np.stack([a, b, c], 1)[first], np.stack([a, c, d], 1)[first], np.stack([a, b, d], 1)[~first], np.stack([b, c, d], 1)[~first]])


def rim_of(tris):
    """The edges that belong to one triangle only, with that triangle's third corner: rows of (from, to, third)."""
    edges = np.concatenate([tris[:, [0, 1, 2]], tris[:, [1, 2, 0]], tris[:, [2, 0, 1]]])
    low, high = edges[:, :2].min(1), edges[:, :2].max(1)
    _, back, count = np.unique(low * (tris.max() + 1) + high, return_inverse=True, return_counts=True)
    return edges[count[back.ravel()] == 1]


def round_the_hole(tris, inside):
    """Cuts the vertices `inside` out of a mesh. Gives the triangles that stay and the hole's rim, one vertex after the other."""
    gone, number = inside.copy(), tris.max() + 1
    known = rim_of(tris)
    known = known[:, 0] * number + known[:, 1]
    while True:
        left = tris[~gone[tris].any(1)]
        rim = rim_of(left)
        # A rim that was there before belongs to another hole.
        rim = rim[~np.isin(rim[:, 0] * number + rim[:, 1], known)]
        after, twice = {}, []
        for u, v, _ in rim.tolist():
            if u in after:
                twice.append(u)
            after[u] = v
        # A vertex the rim passes twice would make two holes of one.
        if not twice:
            break
        gone[twice] = True
    ring = [next(iter(after))]
    while after[ring[-1]] != ring[0]:
        ring.append(after[ring[-1]])
    if len(ring) != len(after):
        raise ValueError('the cut leaves more than one hole')
    return left, ring


def zip_up(ring, loop, points, normals, sign):
    """Triangles between two closed rings of vertices that run side by side; they face as the mesh round them does."""
    p = points
    middle = p[loop].mean(0)
    turning = lambda r: np.cross(p[r] - middle, p[np.roll(r, -1)] - middle).sum(0)
    ring, loop = np.asarray(ring), np.asarray(loop)
    if turning(ring) @ turning(loop) < 0:
        loop = loop[::-1]
    start = int(np.argmin(np.linalg.norm(p[loop] - p[ring[0]], axis=1)))
    loop = np.roll(loop, -start)
    a, b = np.r_[ring, ring[0]], np.r_[loop, loop[0]]
    i, j, out = 0, 0, []
    while i < len(ring) or j < len(loop):
        on_ring = i < len(ring) and (j == len(loop) or np.linalg.norm(p[a[i + 1]] - p[b[j]]) <= np.linalg.norm(p[b[j + 1]] - p[a[i]]))
        if on_ring:
            out.append((a[i], a[i + 1], b[j]))
            i += 1
        else:
            out.append((a[i], b[j + 1], b[j]))
            j += 1
    out = np.array(out)
    n = np.cross(p[out[:, 1]] - p[out[:, 0]], p[out[:, 2]] - p[out[:, 0]])
    # All go round the same way, or the rim they leave would not hang together.
    return out[:, [0, 2, 1]] if (n * normals[out].sum(1)).sum() * sign < 0 else out


def strip(a, b, points, along, whole=None):
    """Triangles between two loops of vertices that begin at the same seam and run the same way, though not always in as many
    steps; all turn the same way round. along: how far round every vertex lies, whole: the full round of a closed loop."""
    p, ca, cb = points, along[a], along[b]
    if whole is not None:
        a, b, ca, cb = np.r_[a, a[0]], np.r_[b, b[0]], np.r_[ca, whole], np.r_[cb, whole]
    size = lambda u, v: np.linalg.norm(p[u] - p[v])
    i, j, out, last, foot = 0, 0, [], len(a) - 1, len(b) - 1
    while i < last or j < foot:
        side = i < last and j < foot
        if side and (last == foot or abs(ca[i + 1] - cb[j + 1]) < 1e-6):
            # Corner stands over corner: a square, cut along its shorter diagonal.
            if size(a[i + 1], b[j]) <= size(a[i], b[j + 1]):
                out += [(a[i], b[j], a[i + 1]), (a[i + 1], b[j], b[j + 1])]
            else:
                out += [(a[i], b[j], b[j + 1]), (a[i], b[j + 1], a[i + 1])]
            i, j = i + 1, j + 1
        elif j == foot or side and ca[i + 1] < cb[j + 1]:
            out.append((a[i], b[j], a[i + 1]))
            i += 1
        else:
            out.append((a[i], b[j], b[j + 1]))
            j += 1
    return np.array(out)


class Thin:
    """One part being thinned. `level(count)` goes on until so many triangles are left and returns them."""

    def __init__(self, points, tris, seam, worth, normals, edge=6.0, fixed=()):
        """points: vertices x 3, already as coarse as makes sense. seam: the vertices of the loft's first column, which stay on
        it. worth: how much each vertex counts. fixed: vertices shared with a neighbour, which go only when `let_go` says so."""
        p = points
        self.at = p.tolist()
        self.tris = [tuple(t) for t in tris.tolist()]
        self.alive = [True] * len(self.tris)
        self.left = len(self.tris)
        self.of = [set() for _ in range(len(p))]
        for i, t in enumerate(self.tris):
            for v in t:
                self.of[v].add(i)
        # On a rim (an open end) and on the seam a vertex moves along it only.
        ends = rim_of(tris)
        rim = np.zeros(len(p), bool)
        rim[ends[:, :2]] = True
        self.rim, self.seam, self.fixed = rim.tolist(), np.asarray(seam).tolist(), set(fixed)
        n = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])
        area = np.linalg.norm(n, axis=1)
        n = n / np.maximum(area, 1e-12)[:, None]
        plane = np.concatenate([n, -(n * p[tris[:, 0]]).sum(1)[:, None]], 1)
        q = plane[:, :, None] * plane[:, None, :] * (area * worth[tris].mean(1))[:, None, None]
        total = np.zeros((len(p), 4, 4))
        for k in range(3):
            np.add.at(total, tris[:, k], q)
        # A plane standing on every rim edge holds the rim where it is.
        u, v, inner = ends.T
        along = p[v] - p[u]
        size = np.linalg.norm(along, axis=1)
        into = p[inner] - p[u]
        m = into - along * ((into * along).sum(1) / np.maximum(size ** 2, 1e-12))[:, None]
        m = m / np.maximum(np.linalg.norm(m, axis=1), 1e-12)[:, None]
        plane = np.concatenate([m, -(m * p[u]).sum(1)[:, None]], 1)
        q = plane[:, :, None] * plane[:, None, :] * (size ** 2 * edge * worth[u])[:, None, None]
        np.add.at(total, u, q)
        np.add.at(total, v, q)
        r = np.triu_indices(4)
        self.q = total[:, r[0], r[1]].tolist()
        self.worth = worth.tolist()
        # Which way the finished surface looks at every vertex: no thinned triangle may turn from it.
        self.least = 0.35
        self.way = (normals * np.sign((n * normals[tris].sum(1)).sum(1).mean())).tolist()
        self.stamp = [0] * len(p)
        self.heap = []
        seen = set()
        for t in self.tris:
            for u, v in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                k = (u, v) if u < v else (v, u)
                if k not in seen:
                    seen.add(k)
                    self.offer(*k)

    def cost(self, gone, kept):
        a, b = self.q[gone], self.q[kept]
        x, y, z = self.at[kept]
        q = [m + n for m, n in zip(a, b)]
        e = q[0] * x * x + 2 * q[1] * x * y + 2 * q[2] * x * z + 2 * q[3] * x + q[4] * y * y + 2 * q[5] * y * z + 2 * q[6] * y + q[7] * z * z + 2 * q[8] * z + q[9]
        g = self.at[gone]
        # Flat stretches still end in triangles of an even size.
        return max(e, 0.0) + 2e-5 * self.worth[gone] * ((g[0] - x) ** 2 + (g[1] - y) ** 2 + (g[2] - z) ** 2) ** 2

    def may(self, gone, kept):
        if gone in self.fixed:
            return False
        if self.rim[gone] and not self.rim[kept]:
            return False
        if self.seam[gone] and not self.seam[kept]:
            return False
        # The corners where the seam meets a rim stay.
        return not (self.rim[gone] and self.seam[gone])

    def offer(self, u, v):
        for gone, kept in ((u, v), (v, u)):
            if self.may(gone, kept):
                heapq.heappush(self.heap, (self.cost(gone, kept), gone, kept, self.stamp[gone], self.stamp[kept]))

    def ring(self, v):
        out = set()
        for t in self.of[v]:
            out.update(self.tris[t])
        out.discard(v)
        return out

    def turns(self, gone, kept):
        """Would a triangle that stays turn over, or shrink to a sliver?"""
        at = self.at
        for t in self.of[gone]:
            tri = self.tris[t]
            if kept in tri:
                continue
            i = tri.index(gone)
            b, c = at[tri[i - 2]], at[tri[i - 1]]
            old, new = at[gone], at[kept]
            bc = (c[0] - b[0], c[1] - b[1], c[2] - b[2])
            def normal(o):
                u = (b[0] - o[0], b[1] - o[1], b[2] - o[2])
                return (u[1] * bc[2] - u[2] * bc[1], u[2] * bc[0] - u[0] * bc[2], u[0] * bc[1] - u[1] * bc[0]), u
            m, _ = normal(old)
            n, u = normal(new)
            mm, nn = m[0] ** 2 + m[1] ** 2 + m[2] ** 2, n[0] ** 2 + n[1] ** 2 + n[2] ** 2
            dot = m[0] * n[0] + m[1] * n[1] + m[2] * n[2]
            if mm > 1e-14 and (dot <= 0 or dot * dot < 0.12 * mm * nn):
                return True
            if self.way:
                p, q, r = self.way[kept], self.way[tri[i - 2]], self.way[tri[i - 1]]
                s = (p[0] + q[0] + r[0], p[1] + q[1] + r[1], p[2] + q[2] + r[2])
                size = (s[0] ** 2 + s[1] ** 2 + s[2] ** 2) ** 0.5
                look = (n[0] * s[0] + n[1] * s[1] + n[2] * s[2]) / max(nn ** 0.5 * size, 1e-12)
                if look < self.least:
                    p = self.way[gone]
                    s = (p[0] + q[0] + r[0], p[1] + q[1] + r[1], p[2] + q[2] + r[2])
                    size = (s[0] ** 2 + s[1] ** 2 + s[2] ** 2) ** 0.5
                    if look < (m[0] * s[0] + m[1] * s[1] + m[2] * s[2]) / max(mm ** 0.5 * size, 1e-12):
                        return True
            w = (c[0] - new[0], c[1] - new[1], c[2] - new[2])
            long = max(bc[0] ** 2 + bc[1] ** 2 + bc[2] ** 2, u[0] ** 2 + u[1] ** 2 + u[2] ** 2, w[0] ** 2 + w[1] ** 2 + w[2] ** 2)
            if nn < 0.0016 * long * long:
                # A sliver, and a worse one than it was.
                e, d = (old[0] - b[0], old[1] - b[1], old[2] - b[2]), (c[0] - old[0], c[1] - old[1], c[2] - old[2])
                was = max(bc[0] ** 2 + bc[1] ** 2 + bc[2] ** 2, e[0] ** 2 + e[1] ** 2 + e[2] ** 2, d[0] ** 2 + d[1] ** 2 + d[2] ** 2)
                if nn / max(long * long, 1e-20) < mm / max(was * was, 1e-20):
                    return True
        return False

    def merge(self, gone, kept):
        """One vertex runs into its neighbour; the triangles between them close."""
        for t in self.of[gone] & self.of[kept]:
            self.alive[t] = False
            self.left -= 1
            for v in self.tris[t]:
                self.of[v].discard(t)
        for t in list(self.of[gone]):
            self.tris[t] = tuple(kept if v == gone else v for v in self.tris[t])
            self.of[kept].add(t)
        self.of[gone] = set()
        self.q[kept] = [m + n for m, n in zip(self.q[gone], self.q[kept])]
        self.stamp[kept] += 1
        self.stamp[gone] += 1
        for v in self.ring(kept):
            self.offer(min(v, kept), max(v, kept))

    def let_go(self, pairs):
        """Shared vertices that a coarser step does without run into their neighbours on the shared line, on both sides alike."""
        for gone, kept in pairs:
            self.fixed.discard(gone)
            self.merge(gone, kept)

    def level(self, count):
        count = max(count, 2)
        waiting, since = [], 0
        while self.left > count and self.heap:
            c, gone, kept, s, k = heapq.heappop(self.heap)
            if self.stamp[gone] != s or self.stamp[kept] != k or not self.of[gone] or not self.of[kept]:
                continue
            both = self.of[gone] & self.of[kept]
            if not both:
                continue
            shared = self.ring(gone) & self.ring(kept)
            if len(shared) != len(both) or self.turns(gone, kept):
                waiting.append((c, gone, kept, s, k))
                continue
            self.merge(gone, kept)
            # What could not go before may go now that its surroundings have changed.
            since += 1
            if waiting and (since >= 40 or not self.heap):
                since = 0
                for w in waiting:
                    heapq.heappush(self.heap, w)
                waiting = []
        for w in waiting:
            heapq.heappush(self.heap, w)
        return np.array([t for t, live in zip(self.tris, self.alive) if live], np.int64)
