"""Snowflake photo frame, touch-only version. All dimensions in mm.
Two printed parts: frame (snowflake with the board pocket) and cover (twist-lock back).
Model axes: face in XY, thickness along Z, front face at z = T, back face at z = 0.
The outline is clipped by a hexagon so it stands on any pair of neighbouring arms (six positions).
"""
import math
import cadquery as cq

FONT = "/usr/share/fonts/truetype/google-fonts/Poppins-Bold.ttf"

# ---------------- board (Waveshare ESP32-S3-Touch-LCD-1.28 drawing + my own measurement) ----------------
glass_d = 38.51
screen_va = 33.40
pcb_r = 18.75
tab_w, tab_reach, tab_len = 25.28, 20.74, 7.48
usb_reach = 21.11
stack_t = 4.0          # front of glass to back of bare circuit board (measured)
board_t = 10.0         # whole board incl. parts on its back (measured: no more than 1 cm)
batt = (30.0, 40.0, 8.0)

# ---------------- enclosure ----------------
T = 22.0
lip_t = 1.2            # plastic in front of the glass rim
front_wall = 2.4
cav_r = 27.5
hub_r = 30.0
arm_ext = 24.0
tip_r = hub_r + arm_ext
arm_root_w, arm_tip_w = 15.0, 9.0
br_ang = 60.0
TIERS = [(0.16, 11.5, 6.0), (0.68, 7.5, 6.0)]
foot_cut = 1.0
groove_d, groove_w = 0.6, 1.3
usb_ang, usb_w, usb_h = 330.0, 13.0, 9.0
ARMS = [0, 60, 120, 180, 240, 300]
SNAP_AT, snap_half = [60, 180, 300], 15.0     # three springy tabs on the cover
gr_z0, gr_z1, gr_r = 9.0, 10.8, 28.3           # groove in the frame wall that the tabs click into
post_gap = 0.3
TAB_GUSSET, POST_BASE = 2.4, 2.2
DATE_TEXT = "JUNE 28, 2026"

glass_z = T - lip_t                # front of the glass
pcb_back_z = glass_z - stack_t
usb_z = pcb_back_z - 1.6           # centre of the USB-C socket


def polar(r, a):
    return (r * math.cos(math.radians(a)), r * math.sin(math.radians(a)))


def bar(p1, p2, w, z0, z1):
    dx, dy = p2[0] - p1[0], p2[1] - p1[1]
    L, ang = math.hypot(dx, dy), math.degrees(math.atan2(dy, dx))
    s = cq.Workplane("XY").workplane(offset=z0).slot2D(L + w, w).extrude(z1 - z0)
    return s.rotate((0, 0, 0), (0, 0, 1), ang).translate(((p1[0] + p2[0]) / 2, (p1[1] + p2[1]) / 2, 0))


def sector(r_in, r_out, a0, a1, z0, z1):
    tri = cq.Workplane("XY").workplane(offset=z0).polyline([(0, 0), polar(300, a0), polar(300, a1)]).close().extrude(z1 - z0)
    tube = cq.Workplane("XY").workplane(offset=z0).circle(r_out).circle(r_in).extrude(z1 - z0)
    return tube.intersect(tri)


def taper(p1, r1, p2, r2, h):
    sk = cq.Sketch().arc(p1, r1, 0, 360).arc(p2, r2, 0, 360).hull()
    return cq.Workplane("XY").placeSketch(sk).extrude(h)


def branch_pts(a):
    out = []
    for at, ln, w in TIERS:
        root = polar(hub_r + arm_ext * at, a)
        for sg in (1, -1):
            out.append((root, (root[0] + ln * math.cos(math.radians(a + sg * br_ang)),
                               root[1] + ln * math.sin(math.radians(a + sg * br_ang))), w))
    return out


ux, uy = math.cos(math.radians(usb_ang)), math.sin(math.radians(usb_ang))
vx, vy = -uy, ux

# ================= FRAME =================
frame = cq.Workplane("XY").circle(hub_r).extrude(T)
for a in ARMS:
    frame = frame.union(taper(polar(hub_r - 6, a), arm_root_w / 2, polar(tip_r - arm_tip_w / 2, a), arm_tip_w / 2, T))
    for root, tip, w in branch_pts(a):
        frame = frame.union(taper(root, w / 2 + 0.6, tip, w / 2, T))
frame = frame.faces("<Z").wires().toPending().offset2D(1.5).offset2D(-1.5).extrude(T)
# the front goes face-down on the bed, so it gets a 45-degree chamfer; the back (top of the print) is rounded
frame = frame.faces(">Z").edges().chamfer(1.4)
frame = frame.faces("<Z").edges().fillet(2.0)
# six flats: it can stand on any two neighbouring arms
apothem = (tip_r - arm_tip_w / 2) * math.sin(math.radians(60)) + arm_tip_w / 2 - foot_cut
hexagon = cq.Workplane("XY").polygon(6, 2 * apothem / math.cos(math.radians(30))).extrude(T)   # corners on the arm directions
frame = frame.intersect(hexagon)
frame_solid = frame

# inside: main cavity open at the back, shallow pocket for the glass, touch window
frame = frame.cut(cq.Workplane("XY").workplane(offset=-1).circle(cav_r).extrude(T - front_wall + 1))
frame = frame.cut(cq.Workplane("XY").workplane(offset=T - front_wall - 0.1).circle(glass_d / 2 + 0.25).extrude(front_wall - lip_t + 0.1))
win = cq.Workplane("XY").workplane(offset=glass_z - 0.1).circle(screen_va / 2 + 0.3).extrude(lip_t + 1)
frame = frame.cut(win)
frame = frame.faces(">Z").edges(cq.selectors.RadiusNthSelector(0)).chamfer(0.7)     # ease the window edge for swipes
# ring that keeps the glass centred, notched for the USB tab
loc_h = 2.3
loc = cq.Workplane("XY").workplane(offset=T - front_wall - loc_h).circle(glass_d / 2 + 2.25).circle(glass_d / 2 + 0.25).extrude(loc_h)
loc = loc.cut(cq.Workplane("XY").box(13.0, tab_w + 1.0, loc_h + 2).rotate((0, 0, 0), (0, 0, 1), usb_ang)
              .translate((16.5 * ux, 16.5 * uy, T - front_wall - loc_h / 2)))
frame = frame.union(loc)
# charging opening
r0, r1 = glass_d / 2 - 2, hub_r + 6
frame = frame.cut(cq.Workplane("XY").box(r1 - r0, usb_w, usb_h).edges("|X").fillet(2.5)
                  .rotate((0, 0, 0), (0, 0, 1), usb_ang).translate(((r0 + r1) / 2 * ux, (r0 + r1) / 2 * uy, usb_z)))
# groove all the way round the cavity wall: the cover's three tabs snap into it
frame = frame.cut(cq.Workplane("XY").workplane(offset=gr_z0).circle(gr_r).circle(cav_r - 0.1).extrude(gr_z1 - gr_z0))
# halo: a fine ring engraved around the screen; its edges catch the screen's light in clear plastic
halo_r = glass_d / 2 + 3.0
halo = cq.Workplane("XY").workplane(offset=T - groove_d).circle(halo_r + 0.6).circle(halo_r - 0.6).extrude(groove_d + 1)
frame = frame.cut(halo)
# gold lines on the arms
grooves = None
for a in ARMS:
    g = bar(polar(hub_r + 1.0, a), polar(tip_r - 5.0, a), groove_w, T - groove_d, T + 1)
    for root, tip, w in branch_pts(a):
        end = (root[0] + (tip[0] - root[0]) * 0.8, root[1] + (tip[1] - root[1]) * 0.8)
        g = g.union(bar(root, end, groove_w, T - groove_d, T + 1))
    grooves = g if grooves is None else grooves.union(g)
gold = grooves.intersect(frame_solid)
frame = frame.cut(grooves)

# ================= COVER =================
cov_t, cov_r = 2.4, hub_r - 1.0
plug_ri, plug_ro = 25.6, cav_r - 0.2
zc = -0.1 - cov_t
cover = cq.Workplane("XY").workplane(offset=zc).circle(cov_r).extrude(cov_t)
cover = cover.faces("<Z").edges().chamfer(0.8)
# low centring ring, cut away where the tabs are
ring = cq.Workplane("XY").workplane(offset=-0.11).circle(plug_ro).circle(plug_ri).extrude(3.5 + 0.11)
for a in SNAP_AT:
    ring = ring.cut(sector(plug_ri - 1, plug_ro + 1, a - snap_half - 2.5, a + snap_half + 2.5, -1, 5))
cover = cover.union(ring)
# snap tabs (v16): thicker at the root with a sloped gusset, thinner at the tip, and a shallower hook,
# so the bend is spread along the tab instead of snapping it off where it meets the plate
tab_top = gr_z1 - 0.3
hook_out = 0.5
for a in SNAP_AT:
    prof = [(plug_ro, -0.11), (plug_ro, gr_z0 + 0.25), (plug_ro + hook_out, gr_z0 + 0.6), (plug_ro + hook_out, gr_z0 + 0.9),
            (plug_ro, tab_top), (plug_ro - 1.0, tab_top), (plug_ro - 1.5, 3.0), (plug_ro - TAB_GUSSET, -0.11)]
    tab = (cq.Workplane("XZ").polyline(prof).close().revolve(2 * snap_half, (0, 0, 0), (0, 1, 0))
           .rotate((0, 0, 0), (0, 0, 1), a - snap_half))
    cover = cover.union(tab)
post_top = pcb_back_z - post_gap
POSTS = [(-17.3 * ux, -17.3 * uy), (17.6 * ux + 8.9 * vx, 17.6 * uy + 8.9 * vy), (17.6 * ux - 8.9 * vx, 17.6 * uy - 8.9 * vy)]
for qx, qy in POSTS:
    post = cq.Workplane("XZ").polyline([(0, -0.11), (POST_BASE, -0.11), (1.9, 3.0), (1.9, post_top), (0, post_top)]).close().revolve(360, (0, 0, 0), (0, 1, 0))
    ang = math.degrees(math.atan2(qy, qx))                    # v16: a buttress fin on the outward side of each post (the battery sits inward)
    fin = (cq.Workplane("XZ").polyline([(1.0, -0.11), (5.0, -0.11), (1.0, 9.0)]).close().extrude(0.8, both=True)
           .rotate((0, 0, 0), (0, 0, 1), ang))
    cover = cover.union(post.translate((qx, qy, 0))).union(fin.translate((qx, qy, 0)))
def lobe(sx):
    sk = cq.Sketch().arc((sx * 3.0, 1.0), 3.3, 0, 360).arc((0, -6.6), 0.4, 0, 360).hull()
    return cq.Workplane("XY").workplane(offset=zc).placeSketch(sk).extrude(groove_d)
cover = cover.cut(lobe(1).union(lobe(-1)))
cover = cover.cut(cq.Workplane("XY").box(8, 4, 1.4).translate((0, -cov_r, zc + cov_t - 0.7)))   # notch at the edge to pry the cover off
txt = (cq.Workplane("XY").workplane(offset=zc).text(DATE_TEXT, 5.0, groove_d, fontPath=FONT, halign="center", valign="center")
       .mirror("YZ").translate((0, 13.5, 0)))
cover = cover.cut(txt)

# ================= reference bodies =================
board = cq.Workplane("XY").workplane(offset=glass_z - (stack_t - 1.6)).circle(glass_d / 2).extrude(stack_t - 1.6)
board = board.union(cq.Workplane("XY").workplane(offset=pcb_back_z).circle(pcb_r).extrude(1.6))
_c = tab_reach - tab_len / 2
board = board.union(cq.Workplane("XY").box(tab_len, tab_w, 1.6).edges("|Z").fillet(1.9)
                    .rotate((0, 0, 0), (0, 0, 1), usb_ang).translate((_c * ux, _c * uy, pcb_back_z + 0.8)))
_u = usb_reach - 7.35 / 2
board = board.union(cq.Workplane("XY").box(7.35, 9.0, 3.2).rotate((0, 0, 0), (0, 0, 1), usb_ang).translate((_u * ux, _u * uy, usb_z)))
parts_zone = cq.Workplane("XY").workplane(offset=glass_z - board_t).circle(15.0).extrude(board_t - stack_t)   # where the chips sit
battery = cq.Workplane("XY").box(*batt).rotate((0, 0, 0), (0, 0, 1), usb_ang - 360).translate((0, 0, 0.2 + batt[2] / 2))

parts = dict(frame=frame, cover=cover, board_reference=board, board_parts_zone_reference=parts_zone,
             battery_reference=battery, gold_paint_reference=gold)
colors = dict(frame=(0.93, 0.95, 0.97, 1), cover=(0.45, 0.7, 0.95, 1), board_reference=(0.1, 0.2, 0.5, 1),
              board_parts_zone_reference=(0.2, 0.3, 0.2, 1), battery_reference=(0.6, 0.6, 0.65, 1), gold_paint_reference=(0.83, 0.68, 0.3, 1))

if __name__ == "__main__":
    import sys
    out, name = sys.argv[1], sys.argv[2]
    asm = cq.Assembly(name="snowflake_frame")
    for k, v in parts.items():
        asm.add(v, name=k, color=cq.Color(*colors[k]), loc=cq.Location((0, apothem, -T / 2)))
        cq.exporters.export(v, f"{out}/{k}.stl", tolerance=0.03, angularTolerance=0.15)
    asm.save(f"{out}/{name}.step")
    fb = frame.val().BoundingBox()
    print("frame size", round(fb.xlen, 1), "x", round(fb.ylen, 1), "x", round(fb.zlen, 1), "| depth with cover", round(T - zc, 1))
    print("glass_z", glass_z, "pcb_back_z", pcb_back_z, "usb_z", usb_z, "post_top", post_top, "parts down to", glass_z - board_t, "battery top", 0.2 + batt[2])
    tb = txt.val().BoundingBox(); print("date width", round(tb.xlen, 1), "fits within", round(2 * math.sqrt((cov_r - 1) ** 2 - tb.ymax ** 2), 1))
    for k, v in parts.items():
        print(k, "valid", v.val().isValid(), round(v.val().Volume() / 1000, 1), "cm3")
    def ov(a, b):
        v = a.intersect(b).val()
        return round(v.Volume(), 2) if v is not None else 0.0
    P = parts
    for a, b in [("cover", "frame"), ("board_reference", "frame"), ("board_reference", "cover"), ("battery_reference", "frame"),
                 ("battery_reference", "cover"), ("battery_reference", "board_reference"), ("battery_reference", "board_parts_zone_reference"),
                 ("board_parts_zone_reference", "cover")]:
        print("overlap", a, b, ov(P[a], P[b]), "mm3")
    print("cover seated vs frame (should be 0):", ov(cover, frame), "mm3")
    print("cover 3 mm out vs frame (tab hooks squeezing past the wall):", ov(cover.translate((0, 0, -3)), frame), "mm3")
    print("cover 12 mm out vs frame + board:", ov(cover.translate((0, 0, -12)), frame), ov(cover.translate((0, 0, -12)), board), "mm3")
    print("board dropped in from the back (10 mm out) vs frame:", ov(board.translate((0, 0, -10)), frame), "mm3")
