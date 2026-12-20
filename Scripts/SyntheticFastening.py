"""Synthetic paired spring fastening for the 100 mm wide SYNTH_RailA foot."""
from math import cos, sin, tau, hypot


def unit(v):
    return tuple(x / hypot(*v) for x in v)


def cross(a, b):
    return tuple(a[i-2]*b[i-1] - a[i-1]*b[i-2] for i in range(3))


def fastening(positions, normals, uv, indices):
    for array in (positions, normals, uv, indices):
        array.clear()
    groups = []

    def finish(name, rgb, metal, roughness):
        groups.append((len(indices), dict(name=name, pbrMetallicRoughness=dict(
            baseColorFactor=[*rgb, 1], metallicFactor=metal, roughnessFactor=roughness))))

    def face(points, shading=None):
        a, b, c = points[:3]
        if shading is None:
            shading = [unit(cross([x-y for x, y in zip(b, a)],
                                  [x-y for x, y in zip(c, a)]))] * len(points)
        start = len(positions)
        for (x, y, z), (nx, ny, nz) in zip(points, shading):
            positions.append((x/1000, z/1000, -y/1000))
            normals.append((nx, nz, -ny))
            uv.append((x/160, (y+z)/160))
        for i in range(1, len(points)-1):
            indices.extend([(start,), (start+i,), (start+i+1,)])

    def solid(y, outline, levels):
        rings = [[(x*s, y+v*s, z) for x, v in outline] for z, s in levels]
        face(rings[0][::-1])
        for lo, hi in zip(rings, rings[1:]):
            for i in range(len(lo)):
                face([lo[i-1], lo[i], hi[i], hi[i-1]])
        face(rings[-1])

    def circle(r, n=24):
        return [(r*cos(tau*i/n), r*sin(tau*i/n)) for i in range(n)]

    for side in (-1, 1):
        solid(side*90, [(-73,-29), (-64,-39), (64,-39), (73,-29),
                        (73,29), (64,39), (-64,39), (-73,29)],
              [(0,.96), (2,1), (10,1), (13,.94)])
        solid(side*84, circle(17), [(12,1), (16,.9), (24,.72)])
    finish("Guide", [.033,.041,.052], .15, .66)

    # A continuous spring passes beneath the washer, with two toes on the foot.
    arm = [(46,30,17), (46,40,15), (46,50,21), (48,69,41), (49,91,47),
           (47,108,38), (40,115,23), (26,112,20), (17,99,20),
           (15,81,20), (12,67,20)]
    path = arm + [(0,62,20)] + [(-x,y,z) for x,y,z in reversed(arm)]
    contact = set()
    for side in (-1, 1):
        controls = [path[0], *path, path[-1]]
        curve = []
        for i in range(len(path)-1):
            for t in (0, .25, .5, .75):
                # Catmull-Rom interpolation through the bent rod centreline.
                x, y, z = (b + .5*t*(c-a + t*(2*a-5*b+4*c-d + t*(3*b-a-3*c+d)))
                           for a, b, c, d in zip(*controls[i:i+4]))
                curve.append((side*x, side*y, z))
        x,y,z = path[-1]
        curve.append((side*x,side*y,z))
        u = (1,0,0)
        for i, center in enumerate(curve):
            tangent = unit([a-b for a,b in zip(curve[min(i+1,len(curve)-1)],curve[max(i-1,0)])])
            v = unit(cross(tangent,u))
            u = cross(v,tangent)
            ns = [tuple(a*x+b*y for x,y in zip(u,v)) for a,b in circle(1,12)]
            ring = [tuple(x+7*y for x,y in zip(center,n)) for n in ns]
            # Forge a flat bearing face on each toe. SYNTH_RailA rises
            # 8 mm over 44 mm inward from its 50 mm half-width edge.
            for j, (x, y, z) in enumerate(ring):
                surface = 8 + (50 - abs(y)) * 8 / 44
                if abs(y) <= 50 and z < surface:
                    ring[j] = (x, y, surface)
                    ns[j] = unit((0, -side * 8, -44))
            if i == 0:
                face(ring[::-1])
            else:
                for j in range(len(ring)):
                    quad = (prev[j-1], prev[j], ring[j], ring[j-1])
                    face(quad, [pn[j-1], pn[j], ns[j], ns[j-1]])
                    if all(abs(y) <= 50 and abs(z - (8 + (50-abs(y))*8/44)) < 1e-9
                           for x, y, z in quad):
                        contact.add((side, center[0] > 0))
            prev, pn = ring, ns
        face(ring)
    if len(contact) != 4:
        raise ValueError("Each of the four spring toes must bear on the rail foot")
    finish("TemperedSteel", [.23,.085,.037], .54, .52)

    for side in (-1, 1):
        solid(side*84, circle(25), [(27,.94), (28,1), (31,1), (32,.95)])
        solid(side*84, circle(22), [(32,1), (34,1), (38,.72)])
        solid(side*84, circle(17,6), [(37,1), (54,.91), (56,.79)])
    finish("Zinc", [.49,.53,.58], .65, .34)
    return groups
