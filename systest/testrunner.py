#!/usr/bin/env python3

# /// script
# requires-python = ">=3.13"
# dependencies = [
#   "deepdiff",
#   "tabulate",
# ]
# ///

# :setfiletype python

import deepdiff
import tabulate

from dataclasses import dataclass, field
from pathlib import Path
import argparse
import json
import platform
import sys
import subprocess
import tempfile
import time
import tomllib

DEFAULT_DIR = Path(__file__).resolve().parent


def executable(name: str):
    if platform.system() == "Windows":
        return name + ".exe"
    return name


@dataclass
class TestConfig:
    testdir: Path = DEFAULT_DIR
    decoder: Path = DEFAULT_DIR / executable("eltn-decoder")
    encoder: Path = DEFAULT_DIR / executable("eltn-encoder")
    skiplist: set[Path] = field(default_factory=set)
    verbose: bool = False
    show_detail: bool = False
    skip_encoder: bool = False
    skip_decoder: bool = False


@dataclass(slots=True, frozen=True)
class TestResults:
    npassed: int = 0
    nfailed: int = 0
    nskipped: int = 0
    tnanosecs: int = 0

    def __add__(self, other: "TestResults") -> "TestResults":
        return TestResults(
            npassed=self.npassed + other.npassed,
            nfailed=self.nfailed + other.nfailed,
            nskipped=self.nskipped + other.nskipped,
            tnanosecs=self.tnanosecs + other.tnanosecs,
        )

    def __str__(self) -> str:
        if self.npassed + self.nfailed + self.nskipped <= 1:
            if self.nskipped == 1:
                return "SKIPPED"
            if self.nfailed == 1:
                return f"FAILED ({self.tnanosecs} ns)"
            return f"PASSED ({self.tnanosecs} ns)"
        return f"{self.npassed} PASSED, {self.nfailed} FAILED, {self.nskipped} SKIPPED ({self.tnanosecs} ns)"


def run_test(config: TestConfig, file: Path) -> TestResults:
    start_time: int = 0
    end_time: int = 0
    npassed: int = 0
    nfailed: int = 0
    nskipped: int = 0

    start_time = time.perf_counter_ns()
    if file in config.skiplist or file.parent in config.skiplist:
        nskipped = 1
    else:
        # do stuff
        nskipped = 1
    end_time = time.perf_counter_ns()
    return TestResults(
        npassed=npassed,
        nfailed=nfailed,
        nskipped=nskipped,
        tnanosecs=end_time - start_time,
    )


def run_test_suite(
    config: TestConfig,
) -> tuple[TestResults, dict[Path, TestResult] | None]:
    total_result: TestResults = TestResults()
    detail: dict[Path, TestResult] | None = None

    if config.show_detail:
        detail = dict()

    for test in config.testdir.rglob("*.eltn"):
        if config.verbose:
            print(f"Running {test} ...")
        result = run_test(config, test)
        total_result += result
        if detail is not None:
            detail[test] = result
        if config.verbose:
            if result.nfailed != 0:
                print(f"TEST FAILED: {test}")
            elif result.nskipped != 0:
                print(f"TEST SKIPPED: {test}")
            print(f"Test complete in {result.tnanosecs} ns.")

    return total_result, detail


def parse_args() -> TestConfig:
    result = TestConfig()

    # Process command-line aruments
    parser = argparse.ArgumentParser(
        description="Run test files through an ELTN encoder and ELTN decoder, then gather results",
        epilog="See doc/testrunner.md for more information.",
    )

    parser.add_argument(
        "-f",
        "--config",
        help="An alternate configuration file for the Test Runner",
        type=Path,
        default=DEFAULT_DIR / "systests.toml",
    )
    parser.add_argument(
        "-r", "--root", help="The root directory for all system tests", type=Path
    )
    parser.add_argument(
        "-d", "--decoder", help="The path to the ELTN decoder program", type=Path
    )
    parser.add_argument(
        "-e", "--encoder", help="The path to the JSON encoder program", type=Path
    )
    parser.add_argument(
        "-x",
        "--exclude",
        help="A test file or directory to exclude (skip)",
        type=Path,
        action="append",
    )
    parser.add_argument(
        "-v",
        "--verbose",
        help="Log more information to standard output",
        action="store_true",
    )
    parser.add_argument(
        "-t",
        "--test-table",
        help="Log all tests and their status to standard output",
        action="store_true",
    )
    parser.add_argument(
        "-D", "--no-decoder", help="Do not perform decoder tests", action="store_true"
    )
    parser.add_argument(
        "-E", "--no-encoder", help="Do not perform encoder tests", action="store_true"
    )

    args = parser.parse_args()

    # Process configuration file
    configpath = args.config
    configroot = configpath.parent
    with configpath.open("rb") as f:
        toptab = tomllib.load(f)

    result.testdir = Path(configroot, toptab.get("path.root_dir", result.testdir))
    result.decoder = Path(configroot, toptab.get("path.decoder", result.decoder))
    result.encoder = Path(configroot, toptab.get("path.encoder", result.encoder))
    for p in toptab.get("tests.skipped", []):
        result.skiplist.add(Path(configroot, p))
    result.verbose = bool(toptab.get("flags.verbose", result.verbose))
    result.show_detail = bool(toptab.get("flags.test_table", result.show_detail))
    result.skip_decoder = bool(toptab.get("flags.no_decoder", result.skip_decoder))
    result.skip_encoder = bool(toptab.get("flags.no_encoder", result.skip_encoder))

    # Apply other arguments to result
    if args.root:
        result.testdir = args.root
    if args.decoder:
        result.decoder = args.decoder
    if args.encoder:
        result.encoder = args.encoder
    if args.exclude:
        result.skiplist.update(Path(x) for x in args.exclude)
    if args.verbose:
        result.verbose = args.verbose
    if args.test_table:
        result.show_detail = args.test_table
    if args.no_decoder:
        result.skip_decoder = args.no_decoder
    if args.no_encoder:
        result.skip_encoder = args.no_encoder

    # Check that all paths exist, and testdir is a directory
    if not result.testdir.is_dir():
        print(f"{result.testdir} is not a directory; exiting.", file=sys.stderr)
        sys.exit(1)

    if not (result.skip_decoder or result.decoder.exists()):
        print(
            f"{result.encoder} not found;\n--> disabling ELTN -> JSON tests.",
            file=sys.stderr,
        )
        result.skip_decoder = True

    if not (result.skip_encoder or result.encoder.exists()):
        print(
            f"{result.encoder} not found;\n--> disabling JSON -> ELTN tests.",
            file=sys.stderr,
        )
        result.skip_encoder = True

    return result


def main() -> None:
    config: TestConfig
    results: TestResults
    detail: dict[Path, TestResults]

    # Modify the config based on command-line args
    config = parse_args()

    # Run test suite
    results, detail = run_test_suite(config)

    # Print the summary reports
    print(
        f"Tests Complete in {results.tnanosecs/1000000000} seconds; "
        f"{results.npassed} passed, "
        f"{results.nfailed} failed, "
        f"{results.nskipped} skipped."
    )

    # If detail available, print table of detailed reports
    if detail is not None:
        print(tabulate.tabulate(detail.items(), headers=("Test", "Results")))

    sys.exit(results.nfailed)


if __name__ == "__main__":
    main()
