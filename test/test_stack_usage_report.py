import tempfile
import unittest
from pathlib import Path

from tools.stack_usage_report import collect


class StackUsageReportTests(unittest.TestCase):
    def test_sorts_numeric_frames_and_keeps_function_names_with_spaces(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "a.su").write_text(
                "examples/simple_repeater/MyMesh.cpp:1:1:void small(int x)\\t96\\tstatic\\n"
                "src/helpers/ClientACL.cpp:2:2:bool large(ClientInfo*, bool (*)(ClientInfo*))\\t592\\tstatic\\n"
                "src/Mesh.cpp:3:3:void medium()\\t520\\tstatic\\n"
                "lib/vendor.cpp:4:4:void vendor()\\t9999\\tstatic\\n",
                encoding="utf-8",
            )
            rows = collect([root])
            self.assertEqual([592, 520, 96], [row[0] for row in rows])
            self.assertIn("bool large(ClientInfo*, bool (*)(ClientInfo*))", rows[0][1])

    def test_ignores_malformed_lines_and_missing_sizes(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "bad.su").write_text(
                "src/file.cpp:1:1:void bad()\\tnot-a-number\\tstatic\\n"
                "not a stack usage line\\n",
                encoding="utf-8",
            )
            self.assertEqual([], collect([root]))


if __name__ == "__main__":
    unittest.main()
