#!/usr/bin/env python3
#
# Copyright 2025 Frank Mitchell
#
# Permission is hereby granted, free of charge, to any person obtaining a
# copy of this software and associated documentation files (the "Software"),
# to deal in the Software without restriction, including without limitation
# the rights to use, copy, modify, merge, publish, distribute, sublicense,
# and/or sell copies of the Software, and to permit persons to whom the
# Software is furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
# THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
# FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
# DEALINGS IN THE SOFTWARE.
#
# /// script
# requires-python = ">=3.13"
# dependencies = [
#   "deepdiff",
#   "tabulate",
# ]
# ///
#
# :setfiletype python

from __future__ import annotations

from deepdiff.diff import DeepDiff
import tabulate

from dataclasses import dataclass, field
from pathlib import Path
from collections.abc import Callable
import argparse
import json
import platform
import sys
import subprocess
import time
import tomllib

DEFAULT_DIR = Path(__file__).resolve().parent


def executable(name: str):
    if platform.system() == "Windows":
        return name + ".exe"
    return name


@dataclass(kw_only=True)
class TestConfig:
    test_dir: Path = DEFAULT_DIR
    decoder: Path = DEFAULT_DIR / executable("eltn-decoder")
    safe_decoder: Path = DEFAULT_DIR / executable("eltn-decoder")
    encoder: Path = DEFAULT_DIR / executable("eltn-encoder")
    excluded: set[Path] = field(default_factory=set)
    verbose: bool = False
    show_detail: bool = False
    skip_decoder: bool = False
    skip_encoder: bool = False
    debug: bool = False


@dataclass(slots=True, frozen=True, kw_only=True)
class TestResults:
    passed: int = 0
    failed: int = 0
    skipped: int = 0
    nanoseconds: int = 0

    def __post_init__(self):
        if self.passed < 0:
            raise ValueError
        if self.failed < 0:
            raise ValueError
        if self.skipped < 0:
            raise ValueError
        if self.nanoseconds < 0:
            raise ValueError

    def __add__(self, other: TestResults) -> TestResults:
        return TestResults(
            passed=self.passed + other.passed,
            failed=self.failed + other.failed,
            skipped=self.skipped + other.skipped,
            nanoseconds=self.nanoseconds + other.nanoseconds,
        )

    def __str__(self) -> str:
        if self.passed == 0 and self.failed == 0 and self.skipped == 0:
            return "NO TEST"
        if self.passed + self.failed + self.skipped == 1:
            if self.skipped == 1:
                return "SKIPPED"
            if self.failed == 1:
                return f"FAILED ({self.nanoseconds / 1000000:.3f} ms)"
            return f"PASSED ({self.nanoseconds / 1000000:.3f} ms)"
        return (
            f"{self.passed} PASSED, "
            f"{self.failed} FAILED, "
            f"{self.skipped} SKIPPED "
            f"({self.nanoseconds/1000000:.3f} ms)"
        )


def is_excluded(config: TestConfig, file: Path) -> bool:
    return file in config.excluded or file.parent in config.excluded


def run_decoder_test(config: TestConfig, test: Path) -> TestResults:
    start_time: int
    end_time: int
    passed: int = 0
    failed: int = 0
    exception_test: bool = False
    process: subprocess.CompletedProcess

    start_time = time.perf_counter_ns()

    gold_file = test.with_suffix(".json")
    if not gold_file.exists():
        exception_test = True

    # Run the ELTN text through the decoder
    if config.verbose:
        print(f"Starting {config.decoder} ...")
    with open(test, "r") as f:
        process = subprocess.run(
            config.decoder, stdin=f, capture_output=True, text=True, encoding="UTF-8"
        )
    if config.verbose:
        print(f"{config.decoder} returned with status {process.returncode}")

    # Now compare the output of the decoder to the "gold file"
    if process.returncode != 0:
        if exception_test:
            passed += 1
        else:
            failed += 1
    elif exception_test:
        failed += 1
    else:
        with open(gold_file) as f:
            expected = json.load(f)
            actual = json.loads(process.stdout)

        if actual == expected or not DeepDiff(actual, expected, ignore_order=True):
            passed += 1
        else:
            failed += 1

    if process.stderr:
        print(f"{test}: {process.stderr}", file=sys.stderr)

    end_time = time.perf_counter_ns()
    return TestResults(
        passed=passed,
        failed=failed,
        nanoseconds=end_time - start_time,
    )


def run_encoder_test(config: TestConfig, test: Path) -> TestResults:
    start_time: int
    end_time: int
    eltn_process: subprocess.CompletedProcess
    json_process: subprocess.CompletedProcess

    start_time = time.perf_counter_ns()

    # Run the JSON test through the encoder
    if config.verbose:
        print(f"Starting {config.encoder} ...")
    with open(test, "r") as f:
        eltn_process = subprocess.run(
            config.encoder, stdin=f, capture_output=True, text=True, encoding="UTF-8"
        )
    if config.verbose:
        print(f"{config.encoder} returned with status {eltn_process.returncode}")

    if eltn_process.returncode != 0:
        return report_failure(eltn_process, start_time, test)

    # Run the encoded ELTN through the "safe" decoder
    if config.verbose:
        print(f"Starting {config.safe_decoder} ...")

    json_process = subprocess.run(
        config.safe_decoder,
        stdin=eltn_process.stdout,
        capture_output=True,
        text=True,
        encoding="UTF-8",
    )
    if config.verbose:
        print(f"{config.safe_decoder} returned with status {json_process.returncode}")

    if json_process.returncode != 0:
        return report_failure(json_process, start_time, test)

    # Compare the re-decoded JSON to the original
    with open(test) as f:
        expected = json.load(f)
        actual = json.loads(json_process.stdout)

    if actual != expected or DeepDiff(actual, expected, ignore_order=True):
        end_time = time.perf_counter_ns()
        return TestResults(failed=1, nanoseconds=end_time - start_time)

    end_time = time.perf_counter_ns()
    return TestResults(passed=1, nanoseconds=end_time - start_time)


def report_failure(
    process: subprocess.CompletedProcess, start_time: int, test: Path
) -> TestResults:
    end_time: int = time.perf_counter_ns()
    if process.stderr:
        print(f"{test}: {process.stderr}", file=sys.stderr)
    return TestResults(failed=1, nanoseconds=end_time - start_time)


def run_tests(
    config: TestConfig,
    glob: str,
    runner: Callable[[TestConfig, Path], TestResults],
    detail: dict[Path, TestResults] | None,
) -> TestResults:
    total_result: TestResults = TestResults()

    for test in config.test_dir.rglob(glob):
        result: TestResults

        if is_excluded(config, test):
            result = TestResults(skipped=1)
            total_result += result
            if detail is not None:
                detail[test] = result
            if config.verbose:
                print(f"{test} is excluded; skipping")
            continue

        if config.verbose:
            print(f"Running {test} ...")
        result = runner(config, test)
        total_result += result
        if detail is not None:
            detail[test] = result
        if config.verbose:
            if result.failed != 0:
                print(f"TEST FAILED: {test}")
            elif result.skipped != 0:
                print(f"TEST SKIPPED: {test}")
            print(f"Test complete in {result.nanoseconds} ns.")
    return total_result


def run_test_suite(
    config: TestConfig,
) -> tuple[TestResults, dict[Path, TestResults] | None]:
    total_result: TestResults = TestResults()
    detail: dict[Path, TestResults] | None = None

    if config.show_detail:
        detail = dict()

    if not config.skip_decoder:
        total_result += run_tests(config, "*.eltn", run_decoder_test, detail)
    if not config.skip_encoder:
        total_result += run_tests(config, "*.json", run_encoder_test, detail)

    return total_result, detail


def configure_from_toml(toml: Path, config: TestConfig) -> None:
    """
    Overlay the configuration parameters in a TOML file onto `config`.
    :param toml: the TOML configuration file
    :param config: the Test Runner's configuration
    """
    toml_table: dict
    toml_root: Path = toml.parent.absolute()

    with toml.open("rb") as f:
        toml_table = tomllib.load(f)

    # Files are relative to the directory the config file is in
    path = toml_table.get("path", {})
    config.test_dir = toml_root / path.get("root_dir", config.test_dir)
    config.decoder = toml_root / path.get("decoder", config.decoder)
    config.encoder = toml_root / path.get("encoder", config.encoder)

    files = toml_table.get("tests", {})
    for p in files.get("skipped", []):
        config.excluded.add(toml_root / p)

    flags = toml_table.get("flags", {})
    config.verbose = bool(flags.get("verbose", config.verbose))
    config.show_detail = bool(flags.get("test_table", config.show_detail))
    config.skip_decoder = bool(flags.get("no_decoder", config.skip_decoder))
    config.skip_encoder = bool(flags.get("no_encoder", config.skip_encoder))


def parse_args() -> TestConfig:
    result: TestConfig = TestConfig()

    # Process command-line arguments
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
    parser.add_argument(
        "-g",
        "--debug",
        help="Log random details that helps find bugs",
        action="store_true",
    )

    args = parser.parse_args()

    # Process configuration file
    configure_from_toml(args.config, result)

    # Apply other arguments to result
    # Files are relative to the user's current working directory
    if args.root:
        result.test_dir = args.root.absolute()
    if args.decoder:
        result.decoder = args.decoder.absolute()
    if args.encoder:
        result.encoder = args.encoder.absolute()
    if args.exclude:
        result.excluded.update(Path(x).absolute() for x in args.exclude)
    if args.verbose:
        result.verbose = args.verbose
    if args.test_table:
        result.show_detail = args.test_table
    if args.no_decoder:
        result.skip_decoder = args.no_decoder
    if args.no_encoder:
        result.skip_encoder = args.no_encoder
    if args.debug:
        result.debug = args.debug

    # Check that all paths exist, and testdir is a directory
    if not result.test_dir.is_dir():
        print(f"{result.test_dir} is not a directory; exiting.", file=sys.stderr)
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

    if result.debug:
        print(result)

    return result


def main() -> None:
    config: TestConfig
    results: TestResults
    detail: dict[Path, TestResults] | None
    start_time: int
    end_time: int

    # Modify the config based on command-line args
    config = parse_args()

    # Run test suite
    start_time = time.perf_counter_ns()

    results, detail = run_test_suite(config)

    end_time = time.perf_counter_ns()

    # Print the summary reports
    print(
        f"Tests Complete in {(end_time - start_time) / 1000000000:.3f}s "
        f"({results.nanoseconds / 1000000000:.3f}s in tests); "
        f"{results.passed} passed, "
        f"{results.failed} failed, "
        f"{results.skipped} skipped."
    )

    # If detail available, print table of detailed reports
    if detail is not None:
        print(tabulate.tabulate(detail.items(), headers=("Test", "Results")))

    sys.exit(results.failed)


if __name__ == "__main__":
    main()
