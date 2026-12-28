# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

"""Tests for tools/import_studio_surfaces.py: a studio surface's mesh corners, placed the studio's
way and read back into the editor's world, against the same corners the editor's surface frame
places under the imported transform.

    python -m unittest discover -s tools/tests
"""

import json
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import import_studio_surfaces as importer  # noqa: E402

# The user's authored surface, as its scene file holds it, with the studio's defaults filled in
USER_RECORD = dict(importer.STUDIO_SURFACE_DEFAULTS)
USER_RECORD.update(
    {
        "name": "VTubeStudio",
        "position": [3.2234418, -0.92162406, -0.15937662],
        "yaw_degrees": -152.17365,
        "profile": [
            {"position": [0, 1.6], "radius": 0.0},
            {"position": [0.0089, 0.6547], "radius": 0.0},
            {"position": [0.1861, 0.6144], "radius": 0.0},
            {"position": [0.2188, 0.2774], "radius": 0.0},
        ],
        "hip_v": 0.59,
        "knee_v": 0.738,
    }
)

IDENTITY_QUAT = (1.0, 0.0, 0.0, 0.0)
UNIT_SCALE = (1.0, 1.0, 1.0)


def add(a, b):
    return tuple(a[i] + b[i] for i in range(3))


def scale(v, s):
    return tuple(c * s for c in v)


def quat_inverse(q):
    return (q[0], -q[1], -q[2], -q[3])


def yaw_quat(degrees):
    return importer.quat_from_axis_angle((0.0, 1.0, 0.0), math.radians(degrees))


def strip_ends(profile, height):
    """The first and last strip rows in the side plane: the profile's ends, or the flat strip."""
    points = [tuple(point["position"]) for point in profile]
    if len(points) < 2:
        return (0.0, height), (0.0, 0.0)
    return points[0], points[-1]


def surface_width(height, pixel_width, pixel_height, crop_min, crop_max):
    crop_pixel_width = pixel_width * (crop_max[0] - crop_min[0])
    crop_pixel_height = pixel_height * (crop_max[1] - crop_min[1])
    return height * crop_pixel_width / crop_pixel_height


def studio_corners_in_editor_world(record, world_scale, root, anchor, pixel_size):
    """The four corners as MikanStudio stands them, then read back into the editor's world.

    `build_surface_mesh` (surface_profile.cpp) puts a row at (0, y, -x) and its crop min u edge at
    +X. `anchored_pose` (station.cpp) and `sync_surface` (surface.cpp) place the entity, and the
    mirror stands an editor world point p at R_p + R_r * (R_s * W * p) (mikan_mirror.cpp), whose
    inverse reads a studio world point back.
    """
    root_position, root_rotation, root_scale = root
    anchor_position, anchor_rotation = anchor
    height = record["height"]
    width = surface_width(height, *pixel_size, record["crop_min"], record["crop_max"])
    half_width = 0.5 * width

    local = add(scale(anchor_position, world_scale), importer.quat_rotate(anchor_rotation, record["position"]))
    entity_position = add(root_position, importer.quat_rotate(root_rotation, scale(local, root_scale)))
    entity_rotation = importer.quat_multiply(
        importer.quat_multiply(root_rotation, anchor_rotation), yaw_quat(record["yaw_degrees"])
    )

    corners = {}
    for row_name, (x, y) in zip(("top", "bottom"), strip_ends(record["profile"], height)):
        for edge_name, offset in (("crop_min", half_width), ("crop_max", -half_width)):
            vertex = (offset, y, -x)
            studio_world = add(entity_position, importer.quat_rotate(entity_rotation, vertex))
            back = importer.quat_rotate(quat_inverse(root_rotation), tuple(studio_world[i] - root_position[i] for i in range(3)))
            corners[(row_name, edge_name)] = scale(back, 1.0 / (root_scale * world_scale))
    return corners


def editor_corners_in_world(surface, parent_world, relative, pixel_size):
    """The four corners as the editor's surface frame stands them under the imported transform.

    `buildSurfaceProfileMesh` (SurfaceProfileMesh.cpp) puts a row at `surfaceSidePlaneToLocal`,
    (0, y, x), and its crop min u edge at -X, under the shape's world matrix, the parent's world
    matrix times its relative translation * rotation * scale.
    """
    position, rotation, relative_scale = relative
    world = importer.matrix_multiply(parent_world, importer.trs_matrix(position, rotation, relative_scale))
    width = surface_width(surface.height, *pixel_size, surface.crop_min, surface.crop_max)
    half_width = 0.5 * width

    corners = {}
    for row_name, (x, y) in zip(("top", "bottom"), strip_ends(surface.profile, surface.height)):
        for edge_name, offset in (("crop_min", -half_width), ("crop_max", half_width)):
            corners[(row_name, edge_name)] = importer.matrix_transform_point(world, (offset, y, x))
    return corners


def parent_chain_world(chain):
    world = importer.trs_matrix((0.0, 0.0, 0.0), IDENTITY_QUAT, UNIT_SCALE)
    for position, rotation, link_scale in chain:
        world = importer.matrix_multiply(world, importer.trs_matrix(position, rotation, link_scale))
    return world


class StudioSurfaceConversionTests(unittest.TestCase):
    def assert_corners_match(self, record, world_scale, root, anchor_chain, parent_chain, pixel_size):
        anchor_world = parent_chain_world(anchor_chain) if anchor_chain else None
        if anchor_world is not None:
            anchor_position, anchor_rotation, _ = importer.decompose_trs(anchor_world)
        else:
            anchor_position, anchor_rotation = (0.0, 0.0, 0.0), IDENTITY_QUAT

        surface = importer.studio_surface_to_mikan(record, world_scale, anchor_position, anchor_rotation)
        parent_world = parent_chain_world(parent_chain)
        relative = importer.relative_to_parent(parent_world, surface.world_position, surface.world_rotation)

        studio = studio_corners_in_editor_world(record, world_scale, root, (anchor_position, anchor_rotation), pixel_size)
        editor = editor_corners_in_world(surface, parent_world, relative, pixel_size)

        for key, studio_corner in studio.items():
            for axis in range(3):
                self.assertAlmostEqual(studio_corner[axis], editor[key][axis], places=5, msg=f"{key} axis {axis}")
        return surface, studio

    def test_user_record_under_the_scene(self):
        root = ((0.0, 0.0, 0.0), IDENTITY_QUAT, 1.0)
        scene_chain = [((0.0, 0.0, 0.0), IDENTITY_QUAT, UNIT_SCALE)]
        surface, studio = self.assert_corners_match(USER_RECORD, 10.0, root, None, scene_chain, (1280, 720))

        self.assertAlmostEqual(surface.height, 0.16)
        self.assertAlmostEqual(surface.profile[3]["position"][0], 0.02188)
        self.assertAlmostEqual(surface.profile[3]["position"][1], 0.02774)
        for axis, expected in enumerate((0.32234418, -0.092162406, -0.015937662)):
            self.assertAlmostEqual(surface.world_position[axis], expected)
        # The rotation is a turn about +Y of the record's yaw plus 180 degrees
        expected_rotation = yaw_quat(-152.17365 + 180.0)
        for component in range(4):
            self.assertAlmostEqual(abs(surface.world_rotation[component]), abs(expected_rotation[component]))

        # The top row stands the profile's top point above the feet, and the crop min u edge lies
        # on the left of a viewer at the picture's front looking at it
        front = importer.quat_rotate(surface.world_rotation, (0.0, 0.0, 1.0))
        # The viewer looks along -front, and right of a view direction d is d x up = (-d.z, 0, d.x)
        viewer_right = (front[2], 0.0, -front[0])
        left_to_right = tuple(studio[("top", "crop_max")][i] - studio[("top", "crop_min")][i] for i in range(3))
        self.assertGreater(sum(left_to_right[i] * viewer_right[i] for i in range(3)), 0.0)
        self.assertAlmostEqual(studio[("top", "crop_min")][1] - surface.world_position[1], 0.16)

    def test_user_record_under_a_placed_root_and_a_turned_scene(self):
        root = ((2.0, -1.0, 4.0), yaw_quat(37.0), 1.0)
        scene_chain = [
            ((0.5, 0.0, -1.0), yaw_quat(90.0), UNIT_SCALE),
            ((0.0, 0.2, 0.3), importer.quat_from_axis_angle((1.0, 0.0, 0.0), math.radians(10.0)), (2.0, 2.0, 2.0)),
        ]
        self.assert_corners_match(USER_RECORD, 10.0, root, None, scene_chain, (1920, 1080))

    def test_anchored_record_under_a_scaled_anchor(self):
        record = dict(USER_RECORD)
        record.update({"anchor_id": 1042, "crop_min": [0.1, 0.05], "crop_max": [0.9, 0.95]})
        record["profile"] = [
            {"position": [0.0, 1.5], "radius": 0.0},
            {"position": [0.05, 0.7], "radius": 0.1},
            {"position": [0.4, 0.6], "radius": 0.05},
            {"position": [0.45, 0.0], "radius": 0.0},
        ]
        root = ((0.3, 0.0, -0.7), yaw_quat(-20.0), 1.0)
        anchor_chain = [
            ((0.1, 0.0, 0.0), yaw_quat(45.0), UNIT_SCALE),
            ((0.25, 0.1, -0.4), yaw_quat(-70.0), (0.5, 0.5, 0.5)),
        ]
        self.assert_corners_match(record, 8.0, root, anchor_chain, anchor_chain, (1024, 2048))

    def test_flat_record_with_no_profile(self):
        record = dict(importer.STUDIO_SURFACE_DEFAULTS)
        record.update({"name": "Flat", "position": [1.0, 0.0, 2.0], "yaw_degrees": 30.0, "profile": []})
        root = ((0.0, 0.0, 0.0), IDENTITY_QUAT, 1.0)
        scene_chain = [((0.0, 0.0, 0.0), IDENTITY_QUAT, UNIT_SCALE)]
        surface, _ = self.assert_corners_match(record, 10.0, root, None, scene_chain, (640, 480))
        self.assertEqual(surface.profile, [])
        self.assertAlmostEqual(surface.height, 0.16)


def cubic_point(start, end, t):
    """The point at `t` on the run from anchor `start` to anchor `end`."""
    p0 = start["position"]
    p3 = end["position"]
    handle_out = start.get("handle_out", [0.0, 0.0])
    handle_in = end.get("handle_in", [0.0, 0.0])
    p1 = (p0[0] + handle_out[0], p0[1] + handle_out[1])
    p2 = (p3[0] + handle_in[0], p3[1] + handle_in[1])
    s = 1.0 - t
    return tuple(
        s * s * s * p0[i] + 3.0 * s * s * t * p1[i] + 3.0 * s * t * t * p2[i] + t * t * t * p3[i] for i in range(2)
    )


class StudioProfileConversionTests(unittest.TestCase):
    def assert_vector(self, actual, expected):
        self.assertEqual(len(actual), len(expected))
        for axis in range(len(expected)):
            self.assertAlmostEqual(actual[axis], expected[axis], places=6)

    def test_corner_points_become_corner_anchors(self):
        anchors = importer.studio_profile_to_anchors([(0.0, 1.6, 0.0), (0.0089, 0.6547, 0.0), (0.2188, 0.2774, 0.0)])
        self.assertEqual(anchors, [{"position": [0.0, 1.6]}, {"position": [0.0089, 0.6547]}, {"position": [0.2188, 0.2774]}])

    def test_rounded_bend_becomes_the_cubic_of_its_arc(self):
        # A quarter turn of radius 0.2: tangent points 0.2 from the corner, handles 4/3 tan(22.5) * 0.2
        anchors = importer.studio_profile_to_anchors([(0.0, 1.0, 0.0), (0.0, 0.0, 0.2), (1.0, 0.0, 0.0)])
        handle = 4.0 / 3.0 * math.tan(math.radians(22.5)) * 0.2
        self.assertEqual(len(anchors), 4)
        self.assertEqual(anchors[0], {"position": [0.0, 1.0]})
        self.assert_vector(anchors[1]["position"], (0.0, 0.2))
        self.assert_vector(anchors[1]["handle_out"], (0.0, -handle))
        self.assertNotIn("handle_in", anchors[1])
        self.assert_vector(anchors[2]["position"], (0.2, 0.0))
        self.assert_vector(anchors[2]["handle_in"], (-handle, 0.0))
        self.assertNotIn("handle_out", anchors[2])
        self.assertEqual(anchors[3], {"position": [1.0, 0.0]})
        # The run between them stays on the arc about (0.2, 0.2) within the standard cubic's error
        for step in range(11):
            point = cubic_point(anchors[1], anchors[2], step / 10.0)
            self.assertAlmostEqual(math.dist(point, (0.2, 0.2)), 0.2, delta=0.2 * 3.0e-4)

    def test_rounded_bend_held_to_half_the_shorter_run(self):
        # Radius 10 over a 45 degree turn would need a tangent of 4.14: held to 0.5, the arc's radius
        # 0.5 / tan(22.5)
        anchors = importer.studio_profile_to_anchors([(0.0, 1.0, 0.0), (0.0, 0.0, 10.0), (1.0, -1.0, 0.0)])
        arc_radius = 0.5 / math.tan(math.radians(22.5))
        handle = 4.0 / 3.0 * math.tan(math.radians(11.25)) * arc_radius
        self.assertEqual(len(anchors), 4)
        self.assert_vector(anchors[1]["position"], (0.0, 0.5))
        self.assert_vector(anchors[1]["handle_out"], (0.0, -handle))
        self.assert_vector(anchors[2]["position"], (0.5 * math.sqrt(0.5), -0.5 * math.sqrt(0.5)))
        self.assert_vector(anchors[2]["handle_in"], (-handle * math.sqrt(0.5), handle * math.sqrt(0.5)))

    def test_meeting_tangent_points_are_one_anchor(self):
        # Two quarter turns each take half the run between them, so their tangent points meet
        anchors = importer.studio_profile_to_anchors(
            [(0.0, 1.0, 0.0), (0.0, 0.0, 10.0), (1.0, 0.0, 10.0), (1.0, -1.0, 0.0)]
        )
        self.assertEqual(len(anchors), 5)
        self.assert_vector(anchors[2]["position"], (0.5, 0.0))
        self.assertIn("handle_in", anchors[2])
        self.assertIn("handle_out", anchors[2])

    def test_profile_json_is_one_line_of_anchors(self):
        anchors = importer.studio_profile_to_anchors([(0.0, 1.0, 0.0), (0.0, 0.0, 0.2), (1.0, 0.0, 0.0)])
        text = importer.profile_json(anchors)
        self.assertNotIn("\n", text)
        self.assertNotIn("radius", text)
        parsed = json.loads(text)
        self.assertEqual(parsed[0], {"position": [0.0, 1.0]})
        self.assertEqual(parsed[1]["handle_mode"], "aligned")


if __name__ == "__main__":
    unittest.main()
