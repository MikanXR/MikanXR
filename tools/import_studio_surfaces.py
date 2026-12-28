#!/usr/bin/env python3
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

"""Imports a MikanStudio scene file's surfaces into the project open in a running Mikan.exe.

Each surface record of the studio scene file becomes a surface shape in the editor's project,
made through the automation server (launch the editor with -automationServer):

- one Spout texture source per distinct sender, reused when the project already has a source
  reading that sender
- one surface shape named after the record, on the bundled cutout shape graph, reading that
  source, with the record's crop, height, profile, hip, knee and alpha cutoff, parented under the
  record's anchor when the project has an anchor of that id, and under the scene otherwise, at
  the record's place converted into the editor's world (see `studio_surface_to_mikan`), its
  rounded bends as Bezier runs (see `studio_profile_to_anchors`)

    python tools/import_studio_surfaces.py path/to/default.studio-scene.json --dry-run
    python tools/import_studio_surfaces.py path/to/default.studio-scene.json --scene MyScene
    python tools/import_studio_surfaces.py path/to/default.studio-scene.json --replace

`--world-scale` is the studio's `mikan.world_scale` setting, the studio units one editor meter
spans (10 unless the studio's settings say otherwise). `--scene` names the scene a surface with no
anchor goes under, by name or component id, and defaults to the current scene. A surface whose
name a surface of the project already holds is refused unless `--replace` is given, which
destroys the project's surfaces of that name first. `--dry-run` reads the project and prints what
would be made, making nothing.

The editor's autosave writes what the script makes into the project file. It also lands in the
editor's undo history, and the last line printed says how many steps `history undo` takes to revert
the run.
"""

import argparse
import json
import math
import sys
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from automate import DEFAULT_PORT, AutomationClient  # noqa: E402

DEFAULT_WORLD_SCALE = 10.0

# The studio's surface record defaults, for a field its scene file leaves out
STUDIO_SURFACE_DEFAULTS = {
    "name": "",
    "anchor_id": 0,
    "scene": "",
    "position": [0.0, 0.0, 0.0],
    "yaw_degrees": 0.0,
    "sender": "VTubeStudioSpout",
    "crop_min": [0.0, 0.0],
    "crop_max": [1.0, 1.0],
    "height": 1.6,
    "profile": [],
    "hip_v": 0.5,
    "knee_v": 0.75,
    "alpha_cutoff": 0.5,
}

SURFACE_SHAPE_GRAPH = "shapes/surface_cutout.shapegraph"

SURFACE_SYSTEM = "SurfaceShapeSystem"
SURFACE_CLASS = "SurfaceShapeComponent"
SPOUT_SYSTEM = "SpoutTextureSourceSystem"
SPOUT_CLASS = "SpoutTextureSourceComponent"
SCENE_SYSTEM = "SceneObjectSystem"
ANCHOR_SYSTEM = "AnchorObjectSystem"

# The systems whose components a surface's parent chain can pass through
TRANSFORM_SYSTEMS = [
    "StageObjectSystem",
    SCENE_SYSTEM,
    ANCHOR_SYSTEM,
    "QuadShapeSystem",
    "BoxShapeSystem",
    "ModelShapeSystem",
    SURFACE_SYSTEM,
    "QuadStencilSystem",
    "BoxStencilSystem",
    "ModelStencilSystem",
]

INVALID_ID = -1


# -- Math: quaternions are (w, x, y, z), matrices are 4x4 row lists applied to column vectors ----


def quat_from_axis_angle(axis, radians):
    sine = math.sin(0.5 * radians)
    return (math.cos(0.5 * radians), axis[0] * sine, axis[1] * sine, axis[2] * sine)


def quat_multiply(a, b):
    aw, ax, ay, az = a
    bw, bx, by, bz = b
    return (
        aw * bw - ax * bx - ay * by - az * bz,
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
    )


def quat_rotate(q, v):
    w, x, y, z = q
    p = quat_multiply(quat_multiply(q, (0.0, v[0], v[1], v[2])), (w, -x, -y, -z))
    return (p[1], p[2], p[3])


def quat_normalize(q):
    length = math.sqrt(sum(c * c for c in q))
    return tuple(c / length for c in q) if length > 0.0 else (1.0, 0.0, 0.0, 0.0)


def quat_to_matrix3(q):
    w, x, y, z = quat_normalize(q)
    return [
        [1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
        [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
        [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)],
    ]


def quat_from_matrix3(m):
    trace = m[0][0] + m[1][1] + m[2][2]
    if trace > 0.0:
        s = 2.0 * math.sqrt(trace + 1.0)
        q = (0.25 * s, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s)
    elif m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = 2.0 * math.sqrt(1.0 + m[0][0] - m[1][1] - m[2][2])
        q = ((m[2][1] - m[1][2]) / s, 0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s)
    elif m[1][1] > m[2][2]:
        s = 2.0 * math.sqrt(1.0 + m[1][1] - m[0][0] - m[2][2])
        q = ((m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s)
    else:
        s = 2.0 * math.sqrt(1.0 + m[2][2] - m[0][0] - m[1][1])
        q = ((m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s)
    q = quat_normalize(q)
    # One sign for one rotation, so a printed quaternion reads the same each run
    return q if q[0] >= 0.0 else tuple(-c for c in q)


def trs_matrix(position, rotation, scale):
    """The matrix translation * rotation * scale, as a transform's relative TRS composes."""
    r = quat_to_matrix3(rotation)
    return [
        [r[0][0] * scale[0], r[0][1] * scale[1], r[0][2] * scale[2], position[0]],
        [r[1][0] * scale[0], r[1][1] * scale[1], r[1][2] * scale[2], position[1]],
        [r[2][0] * scale[0], r[2][1] * scale[1], r[2][2] * scale[2], position[2]],
        [0.0, 0.0, 0.0, 1.0],
    ]


def matrix_multiply(a, b):
    return [[sum(a[row][k] * b[k][col] for k in range(4)) for col in range(4)] for row in range(4)]


def matrix_transform_point(m, p):
    return tuple(m[row][0] * p[0] + m[row][1] * p[1] + m[row][2] * p[2] + m[row][3] for row in range(3))


def affine_inverse(m):
    """The inverse of an affine matrix whose upper 3x3 part is invertible."""
    a = [row[:3] for row in m[:3]]
    det = (
        a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1])
        - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
        + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0])
    )
    if abs(det) < 1e-12:
        raise ValueError("a parent transform with no volume has no inverse")
    inv = [
        [
            (a[1][1] * a[2][2] - a[1][2] * a[2][1]) / det,
            (a[0][2] * a[2][1] - a[0][1] * a[2][2]) / det,
            (a[0][1] * a[1][2] - a[0][2] * a[1][1]) / det,
        ],
        [
            (a[1][2] * a[2][0] - a[1][0] * a[2][2]) / det,
            (a[0][0] * a[2][2] - a[0][2] * a[2][0]) / det,
            (a[0][2] * a[1][0] - a[0][0] * a[1][2]) / det,
        ],
        [
            (a[1][0] * a[2][1] - a[1][1] * a[2][0]) / det,
            (a[0][1] * a[2][0] - a[0][0] * a[2][1]) / det,
            (a[0][0] * a[1][1] - a[0][1] * a[1][0]) / det,
        ],
    ]
    t = [m[0][3], m[1][3], m[2][3]]
    return [
        inv[0] + [-sum(inv[0][k] * t[k] for k in range(3))],
        inv[1] + [-sum(inv[1][k] * t[k] for k in range(3))],
        inv[2] + [-sum(inv[2][k] * t[k] for k in range(3))],
        [0.0, 0.0, 0.0, 1.0],
    ]


def decompose_trs(m):
    """Position, rotation and scale of a matrix built as translation * rotation * scale."""
    position = (m[0][3], m[1][3], m[2][3])
    scale = tuple(math.sqrt(sum(m[row][col] ** 2 for row in range(3))) for col in range(3))
    rotation = quat_from_matrix3([[m[row][col] / scale[col] for col in range(3)] for row in range(3)])
    return position, rotation, scale


# -- The conversion ----


@dataclass
class MikanSurface:
    """A studio surface record as the editor's surface shape holds it, placed in editor world."""

    name: str
    sender: str
    world_position: tuple
    world_rotation: tuple
    height: float
    profile: list
    crop_min: tuple
    crop_max: tuple
    hip_v: float
    knee_v: float
    alpha_cutoff: float
    anchor_id: int = 0
    studio_scene: str = ""


def studio_surface_to_mikan(record, world_scale, anchor_position=(0.0, 0.0, 0.0), anchor_rotation=(1.0, 0.0, 0.0, 0.0)):
    """Converts one studio surface record into a surface shape of the editor, in editor world.

    `record` is the studio's record with its defaults filled in, `world_scale` the studio's
    `mikan.world_scale`, and `anchor_position` and `anchor_rotation` the world pose in the editor of
    the anchor the record names (the editor's world origin when it names none the project has).

    The derivation, from MikanStudio's sources:

    1. The studio reads every editor object's pose component for component, with no axis change
       (`to_vec3` and `to_quat` in `platforms/desktop/mikan_mirror.cpp`), chaining a child's world
       pose down its parents (`derive_world`). It stands an editor world point p in its own world
       at R_p + R_r * (R_s * W * p), where R is the `mikan` root entity's transform and W the world
       scale (`sync_entity` in `mikan_mirror.cpp`, the mirror's root scale being the root entity's
       scale times W in `mikan_client.cpp`).

    2. A surface stands at `anchored_pose` (`station.cpp`), called from `surface_pose` in
       `surface.cpp` with the anchor's editor world pose A:
           local    = A_p * W + A_r * position
           position = R_p + R_r * (R_s * local)
           rotation = R_r * A_r * Ry(yaw_degrees)
       so the record's `position` is in studio units, taken in the anchor's turned frame and not
       scaled by the anchor's scale. A record naming no anchor the mirror holds keeps A at identity.

    3. The surface's entity takes only that position and rotation (`sync_surface` in `surface.cpp`),
       with a unit scale: its mesh is drawn in studio units as `build_surface_mesh` builds it, the
       record's `height` and profile untouched by W. With R_s = 1, as the shipped map stands it,
       a studio local vertex v lands at
           R_p + R_r * (W * A_p + A_r * position + A_r * Ry(yaw) * v)
       which step 1 reads back into the editor's world as
           A_p + A_r * (position / W) + A_r * Ry(yaw) * (v / W)
       The root cancels, and the mesh's lengths divide by W like the position: the height, the
       profile's points and their radii. The crop, hip, knee and cutoff are fractions and stay.

    4. The studio's local frame (`build_surface_mesh` in `surface_profile.cpp`) has a side profile
       point (x, y) at (0, y, -x), the picture facing -Z with its left edge (crop min u) at +X. The
       editor's (`surfaceSidePlaneToLocal` and `buildSurfaceProfileMesh` in
       `src/Editor/ECS/Shape/SurfaceProfileMesh.cpp`) has it at (0, y, x), facing +Z with its left
       edge at -X. Ry(180) maps the first onto the second, (x, y, z) to (-x, y, -z), and is its own
       inverse, so v = Ry(180) * u for the editor's local vertex u built from the same numbers, and
           Ry(yaw) * v = Ry(yaw + 180) * u
       The profile's points copy across unchanged in their own (x forward, y up) terms, and the
       yaw gains 180 degrees.

    The surface's editor world pose is therefore position A_p + A_r * (position / W), rotation
    A_r * Ry(yaw + 180), unit scale, with the height, the profile's points and its radii divided
    by W. The profile then becomes the editor's Bezier anchors through `studio_profile_to_anchors`.
    """
    if not world_scale > 0.0:
        raise ValueError("the world scale is above 0")

    position = [float(c) / world_scale for c in record["position"]]
    offset = quat_rotate(anchor_rotation, position)
    world_position = tuple(anchor_position[i] + offset[i] for i in range(3))
    yaw = math.radians(float(record["yaw_degrees"]) + 180.0)
    world_rotation = quat_normalize(quat_multiply(anchor_rotation, quat_from_axis_angle((0.0, 1.0, 0.0), yaw)))

    profile = studio_profile_to_anchors(
        [
            (
                float(point["position"][0]) / world_scale,
                float(point["position"][1]) / world_scale,
                float(point.get("radius", 0.0)) / world_scale,
            )
            for point in record["profile"]
        ]
    )

    return MikanSurface(
        name=record["name"],
        sender=record["sender"],
        world_position=world_position,
        world_rotation=world_rotation,
        height=float(record["height"]) / world_scale,
        profile=profile,
        crop_min=tuple(float(c) for c in record["crop_min"]),
        crop_max=tuple(float(c) for c in record["crop_max"]),
        hip_v=float(record["hip_v"]),
        knee_v=float(record["knee_v"]),
        alpha_cutoff=float(record["alpha_cutoff"]),
        anchor_id=int(record["anchor_id"]),
        studio_scene=record["scene"],
    )


def studio_profile_to_anchors(points):
    """The editor's profile anchors for the studio's profile points, each an (x, y, radius) tuple.

    The studio rounds an interior point's bend by an arc of its radius tangent to both runs, its
    tangent length r * tan(turn / 2) held to half the shorter run, and the arc's radius following
    that length (`build_surface_mesh` in `surface_profile.cpp`). A point with no radius, an end
    point, and a point on a straight run is a corner anchor. A rounded bend becomes two anchors at
    the arc's tangent points, each with the handle that faces the arc along its run, of length
    4/3 * tan(turn / 4) times the arc's radius: the standard cubic for an arc. Two tangent points
    that meet, as when two bends each take half of the run between them, are one anchor carrying
    both handles.
    """
    anchors = []

    def add_anchor(position, handle_in=None, handle_out=None):
        if anchors and math.dist(anchors[-1]["position"], position) <= 1.0e-12:
            if handle_out is not None:
                anchors[-1]["handle_out"] = handle_out
                anchors[-1]["handle_mode"] = "aligned"
            return
        anchor = {"position": list(position)}
        if handle_in is not None:
            anchor["handle_in"] = handle_in
        if handle_out is not None:
            anchor["handle_out"] = handle_out
        if handle_in is not None or handle_out is not None:
            anchor["handle_mode"] = "aligned"
        anchors.append(anchor)

    for index, (x, y, radius) in enumerate(points):
        corner = (x, y)
        if index == 0 or index == len(points) - 1 or not radius > 0.0:
            add_anchor(corner)
            continue

        previous = points[index - 1][:2]
        following = points[index + 1][:2]
        incoming_length = math.dist(previous, corner)
        outgoing_length = math.dist(corner, following)
        if not (incoming_length > 0.0 and outgoing_length > 0.0):
            add_anchor(corner)
            continue

        incoming = ((x - previous[0]) / incoming_length, (y - previous[1]) / incoming_length)
        outgoing = ((following[0] - x) / outgoing_length, (following[1] - y) / outgoing_length)
        cross = incoming[0] * outgoing[1] - incoming[1] * outgoing[0]
        turn = math.atan2(abs(cross), incoming[0] * outgoing[0] + incoming[1] * outgoing[1])
        if turn < 1.0e-4:
            add_anchor(corner)
            continue

        half_tangent = math.tan(turn * 0.5)
        tangent_length = min(radius * half_tangent, 0.5 * min(incoming_length, outgoing_length))
        arc_radius = tangent_length / half_tangent
        handle_length = 4.0 / 3.0 * math.tan(turn * 0.25) * arc_radius

        start = (x - incoming[0] * tangent_length, y - incoming[1] * tangent_length)
        end = (x + outgoing[0] * tangent_length, y + outgoing[1] * tangent_length)
        add_anchor(start, handle_out=[incoming[0] * handle_length, incoming[1] * handle_length])
        add_anchor(end, handle_in=[-outgoing[0] * handle_length, -outgoing[1] * handle_length])

    return anchors


def relative_to_parent(parent_world, world_position, world_rotation):
    """The relative position, rotation and scale that stand a unit scaled world pose under a parent."""
    world = trs_matrix(world_position, world_rotation, (1.0, 1.0, 1.0))
    return decompose_trs(matrix_multiply(affine_inverse(parent_world), world))


# -- The studio scene file ----


def read_studio_surfaces(path):
    with open(path, "r", encoding="utf-8") as file:
        document = json.load(file)
    definition = document.get("StudioSceneDefinition", document)
    records = []
    for entry in definition.get("surfaces") or []:
        record = dict(STUDIO_SURFACE_DEFAULTS)
        record.update(entry)
        record["profile"] = [
            {"position": list(point.get("position", [0.0, 0.0])), "radius": point.get("radius", 0.0)}
            for point in record["profile"] or []
        ]
        if not record["name"]:
            raise SystemExit(f"error: a surface in {path} has no name")
        records.append(record)
    return records


# -- The editor ----


class Editor:
    """The automation server's replies as values."""

    def __init__(self, client):
        self.client = client

    def command(self, text):
        lines = self.client.send_command(text)
        # An error is one line, "<namespace> <verb>: <message>"
        namespace_verb = " ".join(text.split(" ", 2)[:2])
        if len(lines) == 1 and lines[0].startswith(namespace_verb + ":"):
            raise SystemExit(f"error: '{text}' answered: {lines[0]}")
        return lines

    def component_ids(self, system):
        ids = []
        for line in self.command(f"component list {system}"):
            tokens = line.split()
            if tokens and tokens[0].lstrip("-").isdigit():
                ids.append(int(tokens[0]))
        return ids

    def get(self, system, component_id, name):
        lines = self.command(f"property get {system} {component_id} {name}")
        return lines[0] if lines else ""

    def get_floats(self, system, component_id, name):
        return tuple(float(token) for token in self.get(system, component_id, name).split())

    def set(self, system, component_id, name, value):
        self.command(f"property set {system} {component_id} {name} {value}")

    def history_depth(self):
        for line in self.command("history info"):
            tokens = line.split()
            if len(tokens) >= 2 and tokens[0] == "cursor":
                return int(tokens[1])
        return None

    def world_matrix(self, component_id, systems_by_id, depth=0):
        """A component's world matrix, composed down its parent chain."""
        if component_id == INVALID_ID or component_id not in systems_by_id or depth > 32:
            return trs_matrix((0.0, 0.0, 0.0), (1.0, 0.0, 0.0, 0.0), (1.0, 1.0, 1.0))
        system = systems_by_id[component_id]
        relative = trs_matrix(
            self.get_floats(system, component_id, "relative_position"),
            self.get_floats(system, component_id, "relative_quaternion"),
            self.get_floats(system, component_id, "relative_scale"),
        )
        parent_id = int(self.get(system, component_id, "parent_transform_id"))
        return matrix_multiply(self.world_matrix(parent_id, systems_by_id, depth + 1), relative)


def quoted(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def format_floats(values):
    return " ".join(f"{value:.9g}" for value in values)


def profile_json(profile):
    """The profile as the surface's profile property takes it, each number at float precision."""
    rounded = []
    for anchor in profile:
        entry = {}
        for key, value in anchor.items():
            entry[key] = [float(f"{c:.9g}") for c in value] if isinstance(value, list) else value
        rounded.append(entry)
    return json.dumps(rounded, separators=(",", ":"))


def resolve_scene(editor, scene_argument):
    scene_ids = editor.component_ids(SCENE_SYSTEM)
    if scene_argument is None:
        current = int(editor.get(SCENE_SYSTEM, -1, "current_scene_id"))
        if current not in scene_ids:
            raise SystemExit("error: the project has no current scene, so name one with --scene")
        return current
    if scene_argument.lstrip("-").isdigit() and int(scene_argument) in scene_ids:
        return int(scene_argument)
    for scene_id in scene_ids:
        if editor.get(SCENE_SYSTEM, scene_id, "component_name") == scene_argument:
            return scene_id
    raise SystemExit(f"error: the project has no scene '{scene_argument}'")


def main():
    parser = argparse.ArgumentParser(description="Import a MikanStudio scene file's surfaces into the open project.")
    parser.add_argument("scene_file", help="the studio scene file (a .studio-scene.json)")
    parser.add_argument("--world-scale", type=float, default=DEFAULT_WORLD_SCALE, help="the studio's mikan.world_scale")
    parser.add_argument("--scene", help="the scene a surface with no anchor goes under, by name or id (default the current one)")
    parser.add_argument("--dry-run", action="store_true", help="print what would be made, making nothing")
    parser.add_argument("--replace", action="store_true", help="destroy the project's surfaces of a record's name first")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT)
    parser.add_argument("--wait", type=float, default=20.0, help="seconds to retry the initial connect")
    parser.add_argument("--timeout", type=float, default=60.0, help="seconds to wait for each reply")
    args = parser.parse_args()

    records = read_studio_surfaces(args.scene_file)
    if not records:
        print(f"{args.scene_file} holds no surfaces")
        return

    editor = Editor(AutomationClient(args.port, args.wait, args.timeout))
    info = editor.command("app info")
    if any(line.strip() == "project none" for line in info):
        raise SystemExit("error: the editor has no project loaded")

    scene_id = resolve_scene(editor, args.scene)

    systems_by_id = {}
    for system in TRANSFORM_SYSTEMS:
        for component_id in editor.component_ids(system):
            systems_by_id[component_id] = system
    anchor_ids = set(editor.component_ids(ANCHOR_SYSTEM))

    sources_by_sender = {}
    for source_id in editor.component_ids(SPOUT_SYSTEM):
        sources_by_sender.setdefault(editor.get(SPOUT_SYSTEM, source_id, "spout_source"), source_id)

    surfaces_by_name = {}
    for surface_id in editor.component_ids(SURFACE_SYSTEM):
        surfaces_by_name.setdefault(editor.get(SURFACE_SYSTEM, surface_id, "component_name"), []).append(surface_id)

    names = [record["name"] for record in records]
    clashing = sorted({name for name in names if name in surfaces_by_name})
    if clashing and not args.replace:
        raise SystemExit(
            "error: the project already holds a surface named " + ", ".join(clashing) + " (--replace destroys it first)"
        )

    plans = []
    for record in records:
        anchor_id = int(record["anchor_id"])
        anchored = anchor_id != 0 and anchor_id in anchor_ids
        parent_id = anchor_id if anchored else scene_id
        if anchored:
            anchor_world = editor.world_matrix(anchor_id, systems_by_id)
            anchor_position, anchor_rotation, _ = decompose_trs(anchor_world)
        else:
            anchor_position, anchor_rotation = (0.0, 0.0, 0.0), (1.0, 0.0, 0.0, 0.0)
        surface = studio_surface_to_mikan(record, args.world_scale, anchor_position, anchor_rotation)
        relative = relative_to_parent(editor.world_matrix(parent_id, systems_by_id), surface.world_position, surface.world_rotation)
        plans.append((record, surface, parent_id, anchored, relative))

    start_depth = editor.history_depth()
    made = []

    for record, surface, parent_id, anchored, relative in plans:
        position, rotation, scale = relative
        parent_text = f"anchor {parent_id}" if anchored else f"scene {parent_id}"
        if record["anchor_id"] and not anchored:
            parent_text += f" (the project has no anchor {record['anchor_id']})"
        print(f"surface '{surface.name}' under {parent_text}")
        print(f"  world position {format_floats(surface.world_position)}, rotation (w x y z) {format_floats(surface.world_rotation)}")
        print(f"  relative position {format_floats(position)}, rotation {format_floats(rotation)}, scale {format_floats(scale)}")
        print(f"  height {surface.height:.9g}, crop {format_floats(surface.crop_min)} to {format_floats(surface.crop_max)}, "
              f"hip_v {surface.hip_v:.9g}, knee_v {surface.knee_v:.9g}, alpha_cutoff {surface.alpha_cutoff:.9g}")
        print(f"  profile {profile_json(surface.profile)}")

        source_id = sources_by_sender.get(surface.sender)
        if source_id is not None:
            print(f"  Spout source {source_id} reading '{surface.sender}', reused")
        elif args.dry_run:
            print(f"  a new Spout source reading '{surface.sender}'")
        else:
            source_id = int(editor.command(f"component create {SPOUT_SYSTEM} {SPOUT_CLASS}")[0])
            editor.set(SPOUT_SYSTEM, source_id, "spout_source", quoted(surface.sender))
            sources_by_sender[surface.sender] = source_id
            made.append(("Spout source", source_id))
            print(f"  created Spout source {source_id} reading '{surface.sender}'")

        if surface.name in surfaces_by_name:
            for old_id in surfaces_by_name.pop(surface.name):
                if args.dry_run:
                    print(f"  would destroy the project's surface {old_id} of that name")
                else:
                    editor.command(f"component destroy {SURFACE_SYSTEM} {old_id}")
                    print(f"  destroyed the project's surface {old_id} of that name")

        if args.dry_run:
            continue

        surface_id = int(editor.command(f"component create {SURFACE_SYSTEM} {SURFACE_CLASS}")[0])
        editor.set(SURFACE_SYSTEM, surface_id, "component_name", quoted(surface.name))
        editor.set(SURFACE_SYSTEM, surface_id, "parent_transform_id", parent_id)
        editor.set(SURFACE_SYSTEM, surface_id, "shape_graph_path", quoted(SURFACE_SHAPE_GRAPH))
        editor.set(SURFACE_SYSTEM, surface_id, "texture_source_id", source_id)
        editor.set(SURFACE_SYSTEM, surface_id, "crop_min", format_floats(surface.crop_min))
        editor.set(SURFACE_SYSTEM, surface_id, "crop_max", format_floats(surface.crop_max))
        editor.set(SURFACE_SYSTEM, surface_id, "height", f"{surface.height:.9g}")
        editor.set(SURFACE_SYSTEM, surface_id, "profile", quoted(profile_json(surface.profile)))
        editor.set(SURFACE_SYSTEM, surface_id, "hip_v", f"{surface.hip_v:.9g}")
        editor.set(SURFACE_SYSTEM, surface_id, "knee_v", f"{surface.knee_v:.9g}")
        editor.set(SURFACE_SYSTEM, surface_id, "alpha_cutoff", f"{surface.alpha_cutoff:.9g}")
        editor.set(SURFACE_SYSTEM, surface_id, "relative_position", format_floats(position))
        editor.set(SURFACE_SYSTEM, surface_id, "relative_quaternion", format_floats(rotation))
        editor.set(SURFACE_SYSTEM, surface_id, "relative_scale", format_floats(scale))
        made.append(("surface", surface_id))
        print(f"  created surface {surface_id}")

    if args.dry_run:
        print("dry run: nothing made")
        return

    for kind, component_id in made:
        print(f"created {kind} {component_id}")
    end_depth = editor.history_depth()
    if start_depth is not None and end_depth is not None:
        print(f"history undo {end_depth - start_depth} reverts this run, which the editor has autosaved")
    else:
        print("the editor has autosaved this run into the project")


if __name__ == "__main__":
    main()
