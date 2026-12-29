# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

"""Tests for the transcript scan in tools/token_stats.py, against hand-written transcripts.

    python -m unittest discover -s tools/tests
"""

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import token_stats  # noqa: E402

MODEL = "claude-opus-5-5"


def record(sid, request_id, output, timestamp):
    return {
        "sessionId": sid,
        "requestId": request_id,
        "timestamp": timestamp,
        "message": {"model": MODEL, "usage": {"output_tokens": output}},
    }


class ScanSessionTests(unittest.TestCase):
    def scan(self, sid, records):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / f"{sid}.jsonl"
            path.write_text("\n".join(json.dumps(r) for r in records), encoding="utf-8")
            return token_stats.scan_session(sid, [str(path)])

    def test_streamed_request_counts_once_at_its_largest_output(self):
        found = self.scan("parent", [
            record("parent", "r1", 10, "2026-01-01T00:00:00Z"),
            record("parent", "r1", 40, "2026-01-01T00:00:01Z"),
        ])
        self.assertEqual(found["models"][MODEL]["calls"], 1)
        self.assertEqual(found["models"][MODEL]["output"], 40)

    def test_fork_counts_only_its_own_requests(self):
        found = self.scan("fork", [
            record("parent", "r1", 40, "2026-01-01T00:00:00Z"),
            record("fork", "r2", 5, "2026-01-02T00:00:00Z"),
        ])
        self.assertEqual(found["models"][MODEL]["calls"], 1)
        self.assertEqual(found["models"][MODEL]["output"], 5)
        self.assertEqual(found["first"], "2026-01-02T00:00:00Z")

    def test_fork_with_no_requests_of_its_own_has_no_usage(self):
        found = self.scan("fork", [record("parent", "r1", 40, "2026-01-01T00:00:00Z")])
        self.assertEqual(found["models"], {})


if __name__ == "__main__":
    unittest.main()
