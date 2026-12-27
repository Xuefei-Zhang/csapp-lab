"""Run source-only Cache Lab checks in an isolated, disposable directory."""

import os
from pathlib import Path
import random
import shlex
import subprocess
import tempfile
import unittest


LAB = Path(__file__).resolve().parents[1]


def build(destination, *sources):
    compiler = shlex.split(os.environ.get("CC", "gcc"))
    flags = shlex.split(os.environ.get("CFLAGS", "-std=c99 -Wall -Werror"))
    subprocess.run(
        [*compiler, *flags, "-I", LAB, *sources, "cachelab.c", "-o", destination],
        cwd=LAB, check=True,
    )


class SimulatorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        binaries = tempfile.TemporaryDirectory()
        cls.addClassCleanup(binaries.cleanup)
        cls.csim = Path(binaries.name) / "csim"
        build(cls.csim, "csim.c")

    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.cwd = Path(work.name)
        self.trace = self.cwd / "input.trace"
        self.summary = self.cwd / ".csim_results"

    def run_csim(self, *args):
        return subprocess.run(
            [self.csim, *args], cwd=self.cwd, capture_output=True, text=True, timeout=5
        )

    def check_trace(self, trace, geometry, counts, verbose=""):
        self.trace.write_text(trace)
        s, ways, b = geometry
        args = ["-s", str(s), "-E", str(ways), "-b", str(b), "-t", self.trace]
        if verbose:
            args.insert(0, "-v")
        result = self.run_csim(*args)
        self.assertEqual(result.returncode, 0, result.stderr)
        hits, misses, evictions = counts
        report = f"hits:{hits} misses:{misses} evictions:{evictions}\n"
        self.assertEqual(result.stdout, verbose + report)
        self.assertEqual(self.summary.read_text(), f"{hits} {misses} {evictions}\n")

    def test_cache_operations(self):
        self.check_trace(
            "I  100,4\n L 0,1\n S 3,1\n L 4,4\n M 8,2\n",
            (1, 1, 2), (2, 3, 1),
            "L 0,1 miss\nS 3,1 hit\nL 4,4 miss\nM 8,2 miss eviction hit\n",
        )

    def test_verbose_output_preserves_counts_after_eviction(self):
        trace = " S 2,1\n S 3,1\n M 2,1\n"
        self.check_trace(trace, (0, 1, 0), (1, 3, 2))
        self.check_trace(
            trace, (0, 1, 0), (1, 3, 2),
            "S 2,1 miss\nS 3,1 miss eviction\nM 2,1 miss eviction hit\n",
        )

    def test_modify_on_a_resident_block_hits_twice(self):
        self.check_trace(
            " M 000a,2\n M A,2\n", (0, 1, 2), (3, 1, 0),
            "M a,2 miss hit\nM a,2 hit hit\n",
        )

    def test_hit_refreshes_lru_in_one_set_only(self):
        # Blocks 0, 2 and 4 compete in set 0. Block 1 stays in set 1.
        self.check_trace(
            " L 0,1\n L 2,1\n L 1,1\n L 0,1\n L 4,1\n L 0,1\n S 1,1\n L 2,1\n",
            (1, 2, 0), (3, 5, 2),
        )

    def test_full_address_width_and_zero_bit_fields(self):
        self.check_trace(
            "\n L 0,1 \r\n S 100000000,1\n M FFFFFFFFFFFFFFFF,1\n L 0,1",
            (0, 1, 0), (1, 4, 3),
        )
        self.check_trace(" L 0,1\n L ffffffffffffffff,1\n M 1,1\n",
                         (1, 1, 63), (2, 2, 0))

    def test_no_data_operations(self):
        self.check_trace("", (1, 1, 1), (0, 0, 0))
        self.check_trace("I  10001001,4\n\n", (1, 1, 1), (0, 0, 0))

    def test_generated_traces_against_ordered_lists(self):
        rng = random.Random(314159)
        for s, ways, b in [(0, 4, 3), (2, 3, 2), (5, 1, 5), (6, 8, 0)]:
            with self.subTest(s=s, ways=ways, b=b):
                sets = [[] for _ in range(2**s)]
                trace = []
                hits = misses = evictions = 0
                for _ in range(2000):
                    op = rng.choice("ILSM")
                    address = rng.randrange(2**(s + b) * ways * 2)
                    trace.append(f" {op} {address:x},1\n")
                    block = address // (2**b)
                    order = sets[block % len(sets)]
                    for _ in range({"I": 0, "L": 1, "S": 1, "M": 2}[op]):
                        if block in order:
                            hits += 1
                            order.remove(block)
                        else:
                            misses += 1
                            if len(order) == ways:
                                evictions += 1
                                order.pop(0)
                        order.append(block)
                self.check_trace("".join(trace), (s, ways, b), (hits, misses, evictions))

    def test_help_and_invalid_options_never_write_a_summary(self):
        result = self.run_csim("-h")
        self.assertEqual(result.returncode, 0)
        self.assertIn("Usage:", result.stdout)
        self.assertFalse(self.summary.exists())
        self.trace.write_text(" L 0,1\n")
        for args in [[], ["-x"], ["-s", "1", "-E", "1", "-b", "1"],
                     ["-s", "1", "-E", "1", "-b", "1", "-t", "missing.trace"]]:
            with self.subTest(args=args):
                self.assert_failure(*args)
        for s, ways, b in [("-1", "1", "1"), ("1", "0", "1"), ("0", "1", "64"),
                           ("1", "4z", "1"), ("2", "1", "63"), ("63", "4", "0")]:
            with self.subTest(s=s, ways=ways, b=b):
                self.assert_failure("-s", s, "-E", ways, "-b", b, "-t", self.trace)

    def assert_failure(self, *args):
        result = self.run_csim(*args)
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue(result.stderr)
        self.assertNotIn("hits:", result.stdout)
        self.assertFalse(self.summary.exists())
        return result.stderr

    def test_invalid_records_report_the_offending_line(self):
        for invalid in ["Z 0,1", "L 1", "S -1,1", "L 1,0", "M 0,1 extra",
                        "L 10000000000000000,1", "L xx,1", "L 0,1\0extra"]:
            with self.subTest(record=invalid):
                self.trace.write_text(" L 0,1\n" + invalid + "\n")
                error = self.assert_failure("-s", "1", "-E", "1", "-b", "1",
                                            "-t", self.trace)
                self.assertIn("input.trace:2:", error)


class TransposeTests(unittest.TestCase):
    def test_registered_submission_preserves_input_and_transposes_all_shapes(self):
        with tempfile.TemporaryDirectory() as work:
            binary = Path(work) / "check-transpose"
            build(binary, "tests/check_transpose.c", "trans.c")
            subprocess.run([binary], cwd=work, check=True, timeout=10)


if __name__ == "__main__":
    unittest.main(verbosity=2)
