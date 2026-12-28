# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

"""Tests for tools/api_docs.py, against a small model and hand-written Doxygen XML.

    python -m unittest discover -s tools/tests
"""

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import api_docs  # noqa: E402

MODEL = {
    "schema_version": 1,
    "modules": [
        {
            "name": "MikanCameraTypes",
            "enums": [
                {
                    "name": "MikanCameraMode",
                    "values": [
                        {"name": "MikanCameraMode_Auto", "wire_name": "Auto", "value": 0},
                        {"name": "MikanCameraMode_Manual", "wire_name": "Manual", "value": 1},
                    ],
                }
            ],
            "structs": [
                {
                    "name": "MikanCameraInfo",
                    "kind": "struct",
                    "runtime_base": False,
                    "bases": [],
                    "fields": [
                        {
                            "name": "mode",
                            "csharp_type": "MikanCameraMode",
                            "typescript_type": "MikanCameraMode",
                            "referenced_types": ["MikanCameraMode"],
                            "default": "Auto",
                        },
                        {
                            "name": "ids",
                            "csharp_type": "List<int>",
                            "typescript_type": "number[]",
                            "referenced_types": [],
                        },
                    ],
                }
            ],
        },
        {
            "name": "MikanCameraRequests",
            "enums": [],
            "structs": [
                {
                    "name": "GetCameraInfo",
                    "kind": "request",
                    "runtime_base": False,
                    "bases": ["MikanRequest"],
                    "response_type": "MikanCameraInfoResponse",
                    "fields": [
                        {
                            "name": "camera_id",
                            "csharp_type": "int",
                            "typescript_type": "number",
                            "referenced_types": [],
                            "default": -1,
                        }
                    ],
                },
                {
                    "name": "MikanCameraInfoResponse",
                    "kind": "response",
                    "runtime_base": False,
                    "bases": ["MikanResponse"],
                    "fields": [
                        {
                            "name": "info",
                            "csharp_type": "MikanCameraInfo",
                            "typescript_type": "MikanCameraInfo",
                            "referenced_types": ["MikanCameraInfo"],
                        }
                    ],
                },
            ],
        },
        {
            "name": "MikanAPITypes",
            "enums": [],
            "structs": [
                {"name": "MikanRequest", "kind": "request", "runtime_base": True, "bases": [], "fields": []},
                {"name": "MikanResponse", "kind": "response", "runtime_base": True, "bases": [], "fields": []},
            ],
        },
    ],
}

INDEX_XML = """<?xml version='1.0' encoding='UTF-8'?>
<doxygenindex>
  <compound refid="structMikanCameraInfo" kind="struct"><name>MikanCameraInfo</name></compound>
  <compound refid="structGetCameraInfo" kind="struct"><name>GetCameraInfo</name></compound>
  <compound refid="structMikanCameraInfoResponse" kind="struct"><name>MikanCameraInfoResponse</name></compound>
  <compound refid="structMikanRequest" kind="struct"><name>MikanRequest</name></compound>
  <compound refid="structMikanResponse" kind="struct"><name>MikanResponse</name></compound>
  <compound refid="classIMikanAPI" kind="class"><name>IMikanAPI</name></compound>
  <compound refid="MikanCameraTypes_8h" kind="file"><name>MikanCameraTypes.h</name></compound>
  <compound refid="MikanCoreCAPI_8h" kind="file"><name>MikanCoreCAPI.h</name></compound>
  <compound refid="dir_x" kind="dir"><name>Public</name></compound>
</doxygenindex>
"""


def struct_xml(refid, name, brief, fields):
    members = "".join(
        f"""<memberdef kind="variable" prot="public" static="no">
              <type>{ftype}</type><name>{fname}</name><initializer>{init}</initializer>
              <briefdescription>{"<para>" + fbrief + "</para>" if fbrief else ""}</briefdescription>
              <detaileddescription></detaileddescription>
            </memberdef>"""
        for ftype, fname, init, fbrief in fields
    )
    return f"""<?xml version='1.0' encoding='UTF-8'?>
<doxygen><compounddef id="{refid}" kind="struct" prot="public">
  <compoundname>{name}</compoundname>
  <briefdescription>{"<para>" + brief + "</para>" if brief else ""}</briefdescription>
  <detaileddescription></detaileddescription>
  <sectiondef kind="public-attrib">{members}</sectiondef>
  <location file="D:/src/{name}.h"/>
</compounddef></doxygen>
"""


COMPOUNDS = {
    "structMikanCameraInfo": struct_xml(
        "structMikanCameraInfo",
        "MikanCameraInfo",
        "What a camera reports. Sizes are &lt;width, height&gt;.",
        [
            ("MikanCameraMode", "mode", "= MikanCameraMode_Auto", "how the camera syncs | paces"),
            ("Serialization::List&lt; int &gt;", "ids", "", ""),
        ],
    ),
    "structGetCameraInfo": struct_xml(
        "structGetCameraInfo", "GetCameraInfo", "", [("MikanCameraID", "camera_id", "= INVALID_MIKAN_ID", "")]
    ),
    "structMikanCameraInfoResponse": struct_xml(
        "structMikanCameraInfoResponse", "MikanCameraInfoResponse", "", [("MikanCameraInfo", "info", "", "")]
    ),
    "structMikanRequest": struct_xml("structMikanRequest", "MikanRequest", "The base of every request.", []),
    "structMikanResponse": struct_xml("structMikanResponse", "MikanResponse", "", []),
    "classIMikanAPI": """<?xml version='1.0' encoding='UTF-8'?>
<doxygen><compounddef id="classIMikanAPI" kind="class" prot="public">
  <compoundname>IMikanAPI</compoundname>
  <briefdescription><para>The client's entry point.</para></briefdescription>
  <detaileddescription></detaileddescription>
  <sectiondef kind="public-func">
    <memberdef kind="function" prot="public" static="no">
      <type>MikanAPIResult</type><name>connect</name><argsstring>(const char *host, const char *port)</argsstring>
      <briefdescription><para>Connects to the editor.</para></briefdescription>
      <detaileddescription><para>
        <parameterlist kind="param"><parameteritem>
          <parameternamelist><parametername>host</parametername></parameternamelist>
          <parameterdescription><para>Null for the default.</para></parameterdescription>
        </parameteritem></parameterlist>
        <simplesect kind="return"><para>The result of the attempt.</para></simplesect>
      </para></detaileddescription>
    </memberdef>
    <memberdef kind="function" prot="public" static="no">
      <type>MikanAPIResult</type><name>connect</name><argsstring>()</argsstring>
      <briefdescription></briefdescription><detaileddescription></detaileddescription>
    </memberdef>
  </sectiondef>
  <sectiondef kind="public-func">
    <memberdef kind="function" prot="public" static="no" virt="virtual">
      <type></type><name>~IMikanAPI</name><argsstring>()=default</argsstring>
      <briefdescription></briefdescription><detaileddescription></detaileddescription>
    </memberdef>
    <memberdef kind="function" prot="public" static="no" virt="pure-virtual">
      <type>void</type><name>update</name><argsstring>()=0</argsstring>
      <briefdescription><para>Pumps events.</para></briefdescription><detaileddescription></detaileddescription>
    </memberdef>
  </sectiondef>
  <sectiondef kind="private-func">
    <memberdef kind="function" prot="private" static="no">
      <type>void</type><name>hidden</name><argsstring>()</argsstring>
      <briefdescription></briefdescription><detaileddescription></detaileddescription>
    </memberdef>
  </sectiondef>
  <location file="D:/src/MikanAPI.h"/>
</compounddef></doxygen>
""",
    "MikanCameraTypes_8h": """<?xml version='1.0' encoding='UTF-8'?>
<doxygen><compounddef id="MikanCameraTypes_8h" kind="file">
  <compoundname>MikanCameraTypes.h</compoundname>
  <sectiondef kind="enum">
    <memberdef kind="enum" prot="public">
      <name>MikanCameraMode</name>
      <enumvalue><name>MikanCameraMode_Auto</name><briefdescription><para>Mikan picks.</para></briefdescription>
        <detaileddescription></detaileddescription></enumvalue>
      <enumvalue><name>MikanCameraMode_Manual</name><briefdescription></briefdescription>
        <detaileddescription></detaileddescription></enumvalue>
      <briefdescription><para>How a camera is paced.</para></briefdescription>
      <detaileddescription></detaileddescription>
      <location file="D:/src/MikanCameraTypes.h"/>
    </memberdef>
  </sectiondef>
</compounddef></doxygen>
""",
    "MikanCoreCAPI_8h": """<?xml version='1.0' encoding='UTF-8'?>
<doxygen><compounddef id="MikanCoreCAPI_8h" kind="file">
  <compoundname>MikanCoreCAPI.h</compoundname>
  <sectiondef kind="func">
    <memberdef kind="function" prot="public" static="no">
      <type>MikanCoreResult</type><name>Mikan_Shutdown</name><argsstring>(MikanContext context)</argsstring>
      <briefdescription></briefdescription><detaileddescription></detaileddescription>
    </memberdef>
  </sectiondef>
</compounddef></doxygen>
""",
}


def write_xml(folder, compounds=None):
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "index.xml").write_text(INDEX_XML, encoding="utf-8")
    for refid, text in (compounds or COMPOUNDS).items():
        (folder / (refid + ".xml")).write_text(text, encoding="utf-8")


class FeatureGroupingTests(unittest.TestCase):
    def test_modules_of_one_feature_share_a_name(self):
        for module in ("MikanCameraTypes", "MikanCameraRequests", "MikanCameraRequest", "MikanCameraEvents"):
            self.assertEqual(api_docs.feature_of_module(module), "Camera")

    def test_a_module_outside_the_convention_is_its_own_feature(self):
        self.assertEqual(api_docs.feature_of_module("SerializationTypes"), "Serialization")
        self.assertEqual(api_docs.feature_of_module("Loose"), "Loose")
        # Neither the prefix nor a suffix is stripped down to nothing
        self.assertEqual(api_docs.feature_of_module("Mikan"), "Mikan")
        self.assertEqual(api_docs.feature_of_module("MikanTypes"), "Types")

    def test_titles_and_slugs_split_on_words(self):
        self.assertEqual(api_docs.feature_title("VideoSource"), "Video Source")
        self.assertEqual(api_docs.feature_slug("VideoSource"), "video-source")
        self.assertEqual(api_docs.feature_slug("VRDevice"), "vr-device")
        self.assertEqual(api_docs.feature_slug("IMikanAPI"), "i-mikan-api")


class EscapingTests(unittest.TestCase):
    def test_prose_cannot_open_a_tag_or_an_expression(self):
        self.assertEqual(api_docs.escape_mdx("a <b> {c} & d"), "a &lt;b&gt; &#123;c&#125; &amp; d")

    def test_a_code_span_survives_a_backtick(self):
        self.assertEqual(api_docs.code_span("List< int >"), "`List< int >`")
        self.assertEqual(api_docs.code_span("a`b"), "`` a`b ``")

    def test_a_table_cell_stays_on_one_row(self):
        self.assertEqual(api_docs.table_cell("one\ntwo\n\nthree | four"), "one two<br/>three \\| four")

    def test_defaults_read_as_literals(self):
        self.assertEqual(api_docs.format_default(True), "`true`")
        self.assertEqual(api_docs.format_default(-1), "`-1`")
        self.assertEqual(api_docs.format_default(0.10000000149011612), "`0.1`")
        self.assertEqual(api_docs.format_default(1.0), "`1`")
        self.assertEqual(api_docs.format_default("Auto"), '`"Auto"`')


class BuildTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.addCleanup(self.temp.cleanup)

    def run_build(self, model=MODEL, compounds=None, extra=()):
        (self.root / "model.json").write_text(json.dumps(model), encoding="utf-8")
        write_xml(self.root / "xml", compounds)
        return api_docs.main(
            [
                "--model", str(self.root / "model.json"),
                "--cpp-xml", str(self.root / "xml"),
                "--out", str(self.root / "out"),
                "--coverage", str(self.root / "coverage.json"),
                "--version", "1.2.3",
                *extra,
            ]
        )  # fmt: skip

    def page(self, relative):
        return (self.root / "out" / relative).read_text(encoding="utf-8")

    def test_a_feature_page_joins_the_model_with_the_headers(self):
        self.assertEqual(self.run_build(), 0)
        camera = self.page("protocol/camera.mdx")

        # The modules of one feature land on one page, in a fixed section order
        self.assertLess(camera.index("## Enums"), camera.index("## Types"))
        self.assertLess(camera.index("## Types"), camera.index("## Requests"))
        self.assertLess(camera.index("## Requests"), camera.index("## Responses"))

        self.assertIn("Declared in `GetCameraInfo.h`, `MikanCameraInfo.h`, `MikanCameraInfoResponse.h`, `MikanCameraTypes.h`.", camera)

        # Descriptions come from the headers, escaped for MDX
        self.assertIn("What a camera reports. Sizes are &lt;width, height&gt;.", camera)
        self.assertIn("| `mode` | how the camera syncs \\| paces<br/>Holds [`MikanCameraMode`](#mikancameramode). | `\"Auto\"` |", camera)

        # Each language shows its own spelling
        self.assertIn("\tSerialization::List< int > ids;", camera)
        self.assertIn("\tMikanCameraMode mode = MikanCameraMode_Auto;", camera)
        self.assertIn("\tpublic List<int> ids;", camera)
        self.assertIn("  ids: number[];", camera)
        self.assertIn("public class MikanCameraInfo : MikanSerializableObject", camera)

        # A request names its response, the response names its requests, and a type on
        # another page is linked by file
        self.assertIn("Answered with [`MikanCameraInfoResponse`](#mikancamerainforesponse).", camera)
        self.assertIn("Answers [`GetCameraInfo`](#getcamerainfo).", camera)
        self.assertIn("Extends [`MikanRequest`](./api.mdx#mikanrequest).", camera)

        # Enum values show both names
        self.assertIn("| `MikanCameraMode_Auto` | `Auto` | 0 | Mikan picks. |", camera)

    def test_unreflected_classes_and_functions_get_client_pages(self):
        self.assertEqual(self.run_build(), 0)
        api = self.page("cpp/i-mikan-api.mdx")
        self.assertIn("MikanAPIResult connect(const char *host, const char *port)", api)
        self.assertIn("| `host` | Null for the default. |", api)
        self.assertIn("Returns the result of the attempt.", api)
        self.assertIn("### connect (2)", api)
        self.assertNotIn("hidden", api)
        # A virtual says so, and a defaulted destructor is not a method anyone calls
        self.assertIn("virtual void update()=0", api)
        self.assertNotIn("~IMikanAPI", api)

        self.assertIn("Mikan_Shutdown(MikanContext context)", self.page("cpp/mikan-core-capi-functions.mdx"))
        # A reflected type is described on its protocol page only
        self.assertFalse((self.root / "out" / "cpp" / "mikan-camera-info.mdx").exists())

        index = self.page("index.mdx")
        self.assertIn("generated from MikanXR 1.2.3", index)
        self.assertIn("(./protocol/camera.mdx)", index)
        self.assertIn("(./cpp/i-mikan-api.mdx)", index)

    def test_coverage_counts_what_has_a_description(self):
        self.assertEqual(self.run_build(), 0)
        coverage = json.loads((self.root / "coverage.json").read_text(encoding="utf-8"))

        self.assertEqual(coverage["groups"]["MikanCameraTypes"]["types"], {"documented": 2, "total": 2})
        self.assertEqual(coverage["groups"]["MikanCameraTypes"]["fields"], {"documented": 1, "total": 2})
        self.assertEqual(coverage["groups"]["MikanCameraTypes"]["enum values"], {"documented": 1, "total": 2})
        self.assertEqual(coverage["groups"]["MikanCameraRequests"]["types"], {"documented": 0, "total": 2})
        self.assertEqual(coverage["groups"]["C++ client"]["methods"], {"documented": 2, "total": 4})
        self.assertEqual(coverage["totals"]["types"], {"documented": 4, "total": 7})
        self.assertIn("MikanCameraTypes: fields MikanCameraInfo::ids", coverage["missing"])

    def test_a_gap_fails_only_when_full_coverage_is_required(self):
        self.assertEqual(self.run_build(), 0)
        self.assertEqual(self.run_build(extra=["--require-full-coverage"]), 1)

    def test_a_model_entry_the_headers_do_not_declare_fails(self):
        model = json.loads(json.dumps(MODEL))
        model["modules"][0]["structs"][0]["fields"].append(
            {"name": "renamed", "csharp_type": "int", "typescript_type": "number", "referenced_types": []}
        )
        model["modules"][0]["structs"].append(
            {"name": "Missing", "kind": "struct", "runtime_base": False, "bases": [], "fields": []}
        )
        self.assertEqual(self.run_build(model=model), 1)

        protocol = api_docs.ProtocolRenderer(model, api_docs.DoxygenIndex(self.root / "xml"), api_docs.Coverage())
        with self.assertRaises(api_docs.ApiDocsError) as raised:
            protocol.render_all()
        # One run names every disagreement
        self.assertIn("field MikanCameraInfo::renamed", str(raised.exception))
        self.assertIn("struct Missing", str(raised.exception))

    def test_a_model_from_another_schema_version_is_refused(self):
        model = dict(MODEL, schema_version=2)
        self.assertEqual(self.run_build(model=model), 1)

    def test_typedoc_pages_are_copied_through(self):
        typedoc = self.root / "typedoc"
        typedoc.mkdir()
        (typedoc / "index.md").write_text("# client\n", encoding="utf-8")
        self.assertEqual(self.run_build(extra=["--typescript-md", str(typedoc)]), 0)
        # They gain the front matter that keeps the site from offering to edit them
        self.assertEqual(self.page("typescript/index.md"), "---\ncustom_edit_url: null\n---\n\n# client\n")
        self.assertIn("(./typescript/index.md)", self.page("index.mdx"))

    def test_no_file_carries_a_platform_line_ending(self):
        typedoc = self.root / "typedoc"
        typedoc.mkdir()
        (typedoc / "index.md").write_bytes(b"# client\r\n")
        self.assertEqual(self.run_build(extra=["--typescript-md", str(typedoc)]), 0)
        files = [path for path in (self.root / "out").rglob("*") if path.is_file()]
        self.assertGreater(len(files), 5)
        for path in files:
            self.assertNotIn(b"\r", path.read_bytes(), path.name)


if __name__ == "__main__":
    unittest.main()
