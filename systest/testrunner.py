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

import argparse
import json
import logging
import logging.config
import platform
import subprocess
import sys
import tempfile
import time
import tomllib
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from deepdiff.diff import DeepDiff
from tabulate import tabulate

DEFAULT_DIR = Path(__file__).resolve().parent

LOGGER = logging.getLogger("testrunner")


def executable(name: str):
    """
    Derive a platform-independent executable name from a base name.
    :param name: A base name for the executable
    :return: A name appropriate for this platform
    """
    if platform.system() == "Windows":
        return name + ".exe"
    return name


@dataclass(kw_only=True)
class TestConfig:
    """
    Parameters passed into every test providing paths, flags,
    and sets of excluded files.  The default suits the current
    file system configuration.
    """

    test_dir: Path = DEFAULT_DIR / "tests"
    decoder: Path = DEFAULT_DIR / executable("eltn-decoder")
    safe_decoder: Path = DEFAULT_DIR / executable("eltn-decoder")
    encoder: Path = DEFAULT_DIR / executable("eltn-encoder")
    excluded: set[Path] = field(default_factory=set)
    log_level: str = "INFO"
    log_config: Path | None = None
    show_detail: bool = False
    skip_decoder: bool = False
    skip_encoder: bool = False


@dataclass(slots=True, frozen=True, kw_only=True)
class TestResults:
    """
    A record of passed, failed, and skipped test runs, and
    the total time they all took.
    """

    passed: int = 0
    failed: int = 0
    skipped: int = 0
    nanoseconds: int = 0

    def __post_init__(self):
        """
        Neither a count nor a time should be negative.
        """
        if self.passed < 0:
            raise ValueError
        if self.failed < 0:
            raise ValueError
        if self.skipped < 0:
            raise ValueError
        if self.nanoseconds < 0:
            raise ValueError

    def __add__(self, other: TestResults) -> TestResults:
        """
        Add this result to another result.
        :param other: another TestResults
        :return: a new combined TestTesults
        """
        return TestResults(
            passed=self.passed + other.passed,
            failed=self.failed + other.failed,
            skipped=self.skipped + other.skipped,
            nanoseconds=self.nanoseconds + other.nanoseconds,
        )

    def __str__(self) -> str:
        """
        A short text representation describing the contents.
        A single run states its status and time in milliseconds;
        multiple runs show counts for all three statuses.
        :return: Abbreviated description of contents
        """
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


def is_excluded(config: TestConfig, test: Path) -> bool:
    """
    Whether the test should be excluded from this run.
    :param config: Configuration for this current test run
    :param test: Path to a test file
    :return: True iff this test should not run
    """
    return test in config.excluded or test.parent in config.excluded


def run_decoder_test(config: TestConfig, test: Path) -> TestResults:
    """
    Run the ELTN decoder program and verity its output.
    :param config: The configuration for the current run
    :param test: The path to the ELTN test file
    :return: TestResults for a single test run
    """
    exception_test: bool = False
    process: subprocess.CompletedProcess

    start_time: int = time.perf_counter_ns()

    # find the JSON file describing the expected output
    gold_file = test.with_suffix(".json")
    if not gold_file.exists():
        exception_test = True

    # Run the ELTN text through the decoder
    process = run_executable(config.decoder, test)

    # In an exception test we want the program to fail
    if exception_test:
        if process.returncode != 0:
            return report_success(start_time)
        else:
            return report_and_log_failure(test, process, start_time)

    # If program terminates with a nonzero status, the test failed
    if process.returncode != 0:
        return report_and_log_failure(test, process, start_time)

    # Now compare the output of the decoder to the "gold file"
    return verify_json_files(gold_file, process.stdout, start_time)


def verify_json_files(json_file: Path, json_text: Any, start_time: int) -> TestResults:
    """
    Compare contents at `json_file` with those in `json_text`, and generate TestResults.
    `start_time` is the time in nanoseconds when the test began.
    :param json_file: Path to the JSON file
    :param json_text: Content of the JSON output
    :param start_time: Time in nanoseconds when the test started
    """
    expected: Any
    actual: Any
    with open(json_file) as f:
        expected = json.load(f)
        actual = json.loads(json_text)

    if actual != expected:
        diff: dict = DeepDiff(expected, actual, ignore_order=True)
        if diff:
            LOGGER.error(f"{json_file}: {json.dumps(diff, indent=4)}")
            return report_failure(start_time)

    return report_success(start_time)


def report_and_log_failure(
    test: Path, process: subprocess.CompletedProcess, start_time: int
) -> TestResults:
    """
    Create Test Results for a single failure, and log the process's
    output to stderr.
    :param test: the file containing the test data
    :param process: the recently ended process
    :param start_time: the start time of the test
    :return: TestResults for a single failure
    """
    end_time: int = time.perf_counter_ns()
    if process.stderr:
        LOGGER.error(f"{test}: {process.stderr}")
    return TestResults(failed=1, nanoseconds=end_time - start_time)


def report_failure(start_time: int) -> TestResults:
    """
    Report a test failure.
    :param start_time: Time in nanoseconds when the test began
    :return: A TestResults object
    """
    end_time = time.perf_counter_ns()
    return TestResults(failed=1, nanoseconds=end_time - start_time)


def report_success(start_time: int) -> TestResults:
    """
    Report a test success.
    :param start_time: The time in nanoseconds when the test began
    :return: A TestResults object
    """
    end_time = time.perf_counter_ns()
    return TestResults(passed=1, nanoseconds=end_time - start_time)


def run_encoder_test(config: TestConfig, test: Path) -> TestResults:
    """
    Run a test of the JSON to ELTN encoder program and verify the results.
    Verification requires running the output through a "safe" ELTN to JSON
    encoder and comparing the results to the original file.
    :param config: The configuration for the current run
    :param test: The path to the JSON test file
    :return: TestResults for a single test run
    """
    eltn_process: subprocess.CompletedProcess
    json_process: subprocess.CompletedProcess

    start_time: int = time.perf_counter_ns()

    # Run the JSON test through the encoder
    eltn_process = run_executable(config.encoder, test)

    if eltn_process.returncode != 0:
        return report_and_log_failure(test, eltn_process, start_time)

    # Run the encoded ELTN through the "safe" executable
    json_process = run_executable2(config.safe_decoder, eltn_process.stdout)

    if json_process.returncode != 0:
        return report_and_log_failure(test, json_process, start_time)

    # Compare the re-decoded JSON to the original
    return verify_json_files(test, json_process.stdout, start_time)


def run_executable2(program: Path, input_text: str) -> subprocess.CompletedProcess:
    """
    Run a program whose input was gathered from a previous process.
    :param program: The path to the program to run
    :param input_text: The input from the previous process
    :return: A CompletedProcess object
    """
    process: subprocess.CompletedProcess

    LOGGER.info(f"Starting {program} ...")

    with tempfile.TemporaryFile() as fp:
        fp.write(input_text.encode())
        fp.seek(0)

        process = subprocess.run(
            program,
            check=False,
            stdin=fp,
            capture_output=True,
            text=True,
            encoding="UTF-8",
        )

    LOGGER.info(f"{program} returned with status {process.returncode}")

    return process


def run_executable(program: Path, input_file: Path) -> subprocess.CompletedProcess:
    """
    Run a program whose input is read from a file.
    :param program: The path to the program to run
    :param input_file: The file provided to stdin
    :return: A CompletedProcess object
    """
    process: subprocess.CompletedProcess

    LOGGER.info(f"Starting {program} ...")

    with open(input_file, "r") as f:
        process = subprocess.run(
            program,
            check=False,
            stdin=f,
            capture_output=True,
            text=True,
            encoding="UTF-8",
        )

    LOGGER.info(f"{program} returned with status {process.returncode}")

    return process


def run_tests(
    config: TestConfig,
    glob: str,
    runner: Callable[[TestConfig, Path], TestResults],
    detail: dict[Path, TestResults] | None = None,
) -> TestResults:
    """
    Run a collection of tests using a given test runner function.
    :param config: Configuration object for the current run
    :param glob: The pattern denoting the test files to run
    :param runner: The function that runs test files
    :param detail: An optional mapping of tests to results
    :return: Aggregated TestResults for all tests
    """
    total_result: TestResults = TestResults()

    for test in config.test_dir.rglob(glob):
        result: TestResults

        if is_excluded(config, test):
            result = TestResults(skipped=1)
            total_result += result
            if detail is not None:
                detail[test.relative_to(config.test_dir)] = result
            LOGGER.info(f"{test} is excluded; skipping")
            continue

        LOGGER.info(f"Running {test} ...")
        result = runner(config, test)
        total_result += result
        if detail is not None:
            detail[test.relative_to(config.test_dir)] = result
        if result.failed != 0:
            LOGGER.error(f"TEST FAILED: {test}")
        LOGGER.info(f"Test complete in {result.nanoseconds} ns.")
    return total_result


def run_test_suite(
    config: TestConfig,
) -> tuple[TestResults, dict[Path, TestResults] | None]:
    """
    Run a suite of all tests the test runner can find, less
    any explicitly excluded by path.
    :param config: The configuration object for the current run
    :return: The aggregated test results and an optional mapping of tests to results
    """
    total_result: TestResults = TestResults()
    detail: dict[Path, TestResults] | None = None

    if config.show_detail:
        detail = {}

    if not config.skip_decoder:
        total_result += run_tests(config, "*.eltn", run_decoder_test, detail)
    if not config.skip_encoder:
        total_result += run_tests(config, "*.json", run_encoder_test, detail)

    return total_result, detail


def configure_default_logging(config: TestConfig) -> None:
    name_map: dict[str, int] = logging.getLevelNamesMapping()
    level: int = name_map[config.log_level.upper()]
    logging.basicConfig(level=level, force=True)


def configure_from_toml(config: TestConfig, toml: Path) -> None:
    """
    Overlay the configuration parameters in a TOML file onto `config`.
    :param config: the Test Runner's configuration
    :param toml: the TOML configuration file
    """
    toml_table: dict
    toml_root: Path = toml.parent.absolute()

    with toml.open("rb") as f:
        toml_table = tomllib.load(f)

    # Files are relative to the directory the config file is in
    path = toml_table.get("path", {})
    config.test_dir = toml_root / path.get("test_dir", config.test_dir)
    config.decoder = toml_root / path.get("decoder", config.decoder)
    config.encoder = toml_root / path.get("encoder", config.encoder)

    files = toml_table.get("tests", {})
    for p in files.get("skipped", []):
        config.excluded.add(config.test_dir / p)

    logs = toml_table.get("logs", {})
    config.log_level = logs.get("log_level", config.log_level)
    if config.log_config is not None:
        config.log_config = toml_root / logs.get("log_config", config.log_config)
    elif logs.get("log_config", None) is not None:
        config.log_config = toml_root / logs.get("log_config", "logs.json")

    flags = toml_table.get("flags", {})
    config.show_detail = bool(flags.get("test_table", config.show_detail))
    config.skip_decoder = bool(flags.get("no_decoder", config.skip_decoder))
    config.skip_encoder = bool(flags.get("no_encoder", config.skip_encoder))


def parse_args() -> TestConfig:
    """
    Parse command-line arguments to derive a TestConfig object.
    :return: the TestConfig object
    """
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
        "-r", "--root", help="The root directory for all configuration", type=Path
    )
    parser.add_argument(
        "-t", "--tests", help="The location of all system tests", type=Path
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
        "-T",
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
        "-l",
        "--log-level",
        help="set the log level for this run",
        choices=["debug", "info", "warning", "error", "critical"],
        default="warning",
    )
    parser.add_argument(
        "-L", "--log-config", help="load a configuration file for this run", type=Path
    )

    args = parser.parse_args()

    # Process configuration file
    configure_from_toml(result, args.config)

    # Apply other arguments to result
    # Files are relative to the user's current working directory
    if args.tests:
        result.test_dir = args.tests.absolute()
    if args.decoder:
        result.decoder = args.decoder.absolute()
    if args.encoder:
        result.encoder = args.encoder.absolute()
    if args.exclude:
        result.excluded.update((result.test_dir / x) for x in args.exclude)
    if args.log_level:
        result.log_level = args.log_level
    if args.log_config:
        result.log_config = args.log_config
    if args.test_table:
        result.show_detail = args.test_table
    if args.no_decoder:
        result.skip_decoder = args.no_decoder
    if args.no_encoder:
        result.skip_encoder = args.no_encoder

    # Configure the Logging system here
    if result.log_config is None:
        configure_default_logging(result)
    else:
        try:
            with result.log_config.open() as fp:
                logging.config.dictConfig(json.load(fp))
        except json.decoder.JSONDecodeError as e:
            configure_default_logging(result)
            LOGGER.error(f"{e.msg}; using defaults")
        except FileNotFoundError:
            configure_default_logging(result)
            LOGGER.error(f"{result.log_config} not found; using defaults")

    # Check that all paths exist, and testdir is a directory
    if not result.test_dir.is_dir():
        LOGGER.critical(f"{result.test_dir} is not a directory; exiting.")
        print("CRITICAL ERROR, exiting.", file=sys.stderr)
        sys.exit(1)

    if not (result.skip_decoder or result.decoder.exists()):
        LOGGER.warning(
            f"{result.encoder} not found; disabling ELTN => JSON tests.",
        )
        result.skip_decoder = True

    if not (result.skip_encoder or result.encoder.exists()):
        LOGGER.warning(
            f"{result.encoder} not found; disabling JSON => ELTN tests.",
        )
        result.skip_encoder = True

    LOGGER.debug(result)

    return result


def main() -> None:
    """
    The main program: parses command-line args, runs a test suite
    based on the resulting configuration, and prints results to
    the console.
    :return: nothing
    """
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
        f"Tests Complete in {(end_time - start_time) / 1000000000:.4f}s "
        f"({results.nanoseconds / 1000000000:.4f}s in tests); "
        f"{results.passed} passed, "
        f"{results.failed} failed, "
        f"{results.skipped} skipped."
    )

    # If detail available, print table of detailed reports
    if detail is not None:
        failed = [str(x) for x, y in detail.items() if y.failed > 0]
        if failed:
            print(f"FAILED: {json.dumps(failed, indent=4)}")
        print(
            tabulate(
                sorted(detail.items()), headers=("Test", "Results"), tablefmt="outline"
            )
        )

    sys.exit(results.failed)


if __name__ == "__main__":
    main()
