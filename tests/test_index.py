"""End-to-end regression tests for both loading modes; requires GCC and Python 3."""
import csv
import random
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class IndexTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.work = Path(cls.tmp.name)
        cls.exe = cls.work / "index"
        subprocess.run(["gcc", "-std=c99", "-Wall", "-Wextra", "-Wpedantic", "-O2",
                        str(ROOT / "src/bplus_tree.c"), "-o", str(cls.exe)], check=True)
        cls.large = cls.work / "large.csv"
        rows = [(f"{d}-{r}", f"University {d}-{r}", f"Department {d:03}", 500-r)
                for d in range(80) for r in range(18)]
        random.Random(42).shuffle(rows)
        with cls.large.open("w", newline="") as file:
            writer = csv.writer(file)
            writer.writerow(["uuid", "university", "department", "score"])
            writer.writerows(rows)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def query(self, dataset, mode, order, department, rank):
        result = subprocess.run([str(self.exe), str(dataset)], cwd=self.work,
                                input=f"{mode}\n{order}\n{department}\n{rank}\n",
                                text=True, capture_output=True, check=True)
        self.assertFalse(list(self.work.glob("run*.csv")))
        self.assertFalse(list(self.work.glob("temp_merge*.csv")))
        self.assertFalse((self.work / "merged.csv").exists())
        return result.stdout

    def test_sample(self):
        for mode in (1, 2):
            for order in (2, 4, 8):
                with self.subTest(mode=mode, order=order):
                    self.assertIn("North University is the university at rank 2 with score 465.50",
                                  self.query(ROOT / "data/sample.csv", mode, order, " COMPUTER ENGINEERING ", 2))

    def test_multiple_runs_and_splits(self):
        for mode in (1, 2):
            for order in (2, 4, 8):
                for department in range(80):
                    rank = department % 18 + 1
                    with self.subTest(mode=mode, order=order, department=department):
                        self.assertIn(f"University {department}-{rank-1} is the university at rank {rank} with score {501-rank:.2f}",
                                      self.query(self.large, mode, order, f"Department {department:03}", rank))

    def test_missing_department_and_rank(self):
        for mode in (1, 2):
            self.assertIn("Department not found", self.query(self.large, mode, 4, "Unknown", 1))
            self.assertIn("No university found at that rank", self.query(self.large, mode, 4, "Department 000", 19))


if __name__ == "__main__":
    unittest.main()
