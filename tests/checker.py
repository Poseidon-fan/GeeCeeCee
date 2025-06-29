import argparse
import json
import logging
import shutil
import subprocess
import sys
import textwrap
from pathlib import Path

def setup_logger() -> logging.Logger:
    logger = logging.getLogger("CompilerChecker")
    if logger.hasHandlers():
        logger.handlers.clear()

    logger.setLevel(logging.INFO)
    handler = logging.StreamHandler()
    formatter = logging.Formatter("%(message)s")
    handler.setFormatter(formatter)
    logger.addHandler(handler)
    return logger

logger = setup_logger()

def process_one_case(test_case_dir: Path, args: argparse.Namespace, error_list: list):
    test_name = test_case_dir.name
    timeout = 1

    source_code_file = test_case_dir / "input.txt"
    lli_stdin_file = test_case_dir / "in"
    expected_result_file = test_case_dir / "result.json"

    temp_sysy_src = args.workdir / "testcase.sysy"
    temp_compiler_out_ir = args.workdir / "testcase.ll"

    final_linked_ir = test_case_dir / "out.ll"

    try:
        shutil.copyfile(source_code_file, temp_sysy_src)
        logger.info(f"  -> PREPARING: Copied '{source_code_file.name}' to '{temp_sysy_src}'")

        logger.info("  [1/3] Compiling...")
        compile_cmd = [str(args.compiler)]

        try:
            result = subprocess.run(
                compile_cmd,
                capture_output=True,
                text=True,
                encoding='utf-8',
                timeout=timeout,
                cwd=args.workdir
            )
        except subprocess.TimeoutExpired:
            logger.error(f"  -> ERROR: Compilation timed out! (>{timeout}s)")
            error_list.append((test_name, "Compilation Timeout", {"threshold_s": timeout}))
            return

        if result.returncode != 0 or not temp_compiler_out_ir.exists():
            if result.returncode != 0:
                logger.error(f"  -> ERROR: Compilation failed! (Compiler returned non-zero exit code: {result.returncode})")
                error_reason = "Compiler returned non-zero exit code"
            else:
                logger.error(f"  -> ERROR: Compilation succeeded but 'testcase.ll' was not generated in the working directory!")
                logger.error(f"     Script expected file at: {temp_compiler_out_ir}")
                error_reason = "Compiler returned 0 but did not create 'testcase.ll' in the working directory"

            details = {
                "issue": error_reason,
                "working_directory": str(args.workdir),
                "exit_code": result.returncode,
                "stdout": result.stdout.strip(),
                "stderr": result.stderr.strip(),
            }
            logger.info("  --- Compiler Debug Info ---")
            logger.info(f"  Command: {args.compiler.name} (executed in {args.workdir})")
            logger.info(f"  Exit Code: {details['exit_code']}")
            stdout_log = textwrap.indent(details['stdout'] or '(empty)', '    ')
            stderr_log = textwrap.indent(details['stderr'] or '(empty)', '    ')
            logger.info(f"  Standard Output (stdout):\n{stdout_log}")
            logger.info(f"  Standard Error (stderr):\n{stderr_log}")
            logger.info("  ------------------------")

            error_list.append((test_name, "Compilation Error", details))
            return

        logger.info(f"  -> SUCCESS: Compilation finished.")

        logger.info("  [2/3] Linking...")
        link_cmd = ["llvm-link", str(temp_compiler_out_ir), str(args.lib), "-S", "-o", str(final_linked_ir)]
        try:
            result = subprocess.run(link_cmd, capture_output=True, text=True, encoding='utf-8', timeout=timeout)
        except subprocess.TimeoutExpired:
            logger.error(f"  -> ERROR: Linking timed out! (>{timeout}s)"); error_list.append((test_name, "Linking Timeout", {"threshold_s": timeout})); return
        if result.returncode != 0:
            logger.error(f"  -> ERROR: Linking failed! (Exit code: {result.returncode})"); error_list.append((test_name, "Linking Error", {"exit_code": result.returncode, "stderr": result.stderr.strip()})); return
        logger.info(f"  -> SUCCESS: Linking finished.")

        logger.info("  [3/3] Executing & Verifying...")
        if not expected_result_file.exists():
            logger.warning(f"  -> WARNING: Skipping verification: Expected result file '{expected_result_file}' not found"); return
        with open(expected_result_file, 'r', encoding='utf-8') as f: expected_data = json.load(f)
        expected_return, expected_out = str(expected_data['return']), expected_data['out']
        lli_cmd = ["lli", str(final_linked_ir)]
        try:
            if lli_stdin_file.exists():
                with open(lli_stdin_file, 'r', encoding='utf-8') as f_in: result = subprocess.run(lli_cmd, stdin=f_in, capture_output=True, text=True, encoding='utf-8', timeout=timeout)
            else: result = subprocess.run(lli_cmd, capture_output=True, text=True, encoding='utf-8', timeout=timeout)
        except subprocess.TimeoutExpired:
            logger.error(f"  -> ERROR: Execution timed out! (>{timeout}s)"); error_list.append((test_name, "Execution Timeout", {"threshold_s": timeout})); return
        actual_return = str(result.returncode); actual_out = result.stdout.strip().replace('\r\n', '\n'); expected_out = expected_out.strip().replace('\r\n', '\n')
        if actual_return != expected_return or actual_out != expected_out:
            logger.error("  -> ERROR: Execution result mismatch!"); details = {};
            if actual_return != expected_return: details["exit_code_mismatch"] = {"expected": expected_return, "actual": actual_return}
            if actual_out != expected_out: details["stdout_mismatch"] = {"expected": repr(expected_out), "actual": repr(actual_out)}
            if result.stderr: details["runtime_stderr"] = result.stderr.strip()
            error_list.append((test_name, "Execution Result Mismatch", details)); return
        logger.info(f"  -> SUCCESS: Execution correct!"); logger.info(f"  -> SUCCESS: {test_name} PASSED!")

    except Exception as e:
        logger.error(f"  -> UNEXPECTED ERROR: {e}"); error_list.append((test_name, "Unexpected Runtime Error", {"exception": str(e)}))
    finally:
        if temp_sysy_src.exists():
            temp_sysy_src.unlink()
        if temp_compiler_out_ir.exists():
            temp_compiler_out_ir.unlink()

def write_error_summary(error_cases: list, work_dir: Path):
    if not error_cases:
        logger.info("\n" + "="*25 + " TEST RESULTS " + "="*25)
        logger.info("Congratulations! All test cases passed!")
        return

    summary_file = work_dir / "test_failures.log"
    logger.info("\n" + "="*25 + " TEST RESULTS " + "="*25)
    logger.error(f"Found {len(error_cases)} failed test case(s) -> See '{summary_file}' for details")

    try:
        with open(summary_file, 'w', encoding='utf-8') as f:
            f.write(f"Test Failure Summary (Total: {len(error_cases)})\n")
            f.write("=" * 80 + "\n\n")
            for case_name, error_type, details in error_cases:
                f.write(f"Test Case: {case_name}\n")
                f.write(f"Failed Stage: {error_type}\n")
                f.write("Details:\n")
                details_str = json.dumps(details, ensure_ascii=False, indent=4)
                f.write(textwrap.indent(details_str, '    '))
                f.write("\n\n" + "-" * 80 + "\n\n")
    except Exception as e:
        logger.error(f"Error writing to summary file '{summary_file}': {e}")

def run_functional_test(args: argparse.Namespace):
    logger.info("--- Starting Batch Test Execution ---")
    logger.info(f"Compiler: {args.compiler}")
    logger.info(f"Library File: {args.lib}")
    logger.info(f"Test Directory: {args.testdir}")
    logger.info(f"Working Directory (Compiler's CWD): {args.workdir}")

    if not args.compiler.exists():
        logger.critical(f"FATAL ERROR: Compiler '{args.compiler}' not found."); sys.exit(1)
    if not args.lib.exists():
        logger.critical(f"FATAL ERROR: Library file '{args.lib}' not found."); sys.exit(1)
    if not args.testdir.is_dir():
        logger.critical(f"FATAL ERROR: Test directory '{args.testdir}' not found."); sys.exit(1)
    if not shutil.which("llvm-link"):
        logger.critical(f"FATAL ERROR: 'llvm-link' command not found. Please check if LLVM is installed and in your PATH."); sys.exit(1)
    if not shutil.which("lli"):
        logger.critical(f"FATAL ERROR: 'lli' command not found. Please check if LLVM is installed and in your PATH."); sys.exit(1)

    args.workdir.mkdir(exist_ok=True)

    error_cases = []
    test_dirs = sorted([d for d in args.testdir.iterdir() if d.is_dir()])
    total_tests = len(test_dirs)

    for i, test_case_dir in enumerate(test_dirs):
        logger.info(f"\n--- [ {i+1}/{total_tests} ] Running: {test_case_dir.name} ---")
        process_one_case(test_case_dir, args, error_cases)

    write_error_summary(error_cases, args.workdir)

    if error_cases:
        logger.error("\nTests did not fully pass.")
        sys.exit(1)
    else:
        logger.info("\nAll tests passed.")
        sys.exit(0)

def main():
    parser = argparse.ArgumentParser(
        description="A CI script to compile, link, and run test cases.",
        formatter_class=argparse.RawTextHelpFormatter
    )
    parser.add_argument(
        "--compiler", "-c", type=Path, required=True,
        help="Path to the compiler executable."
    )
    parser.add_argument(
        "--lib", "-l", type=Path, required=True,
        help="Path to the .ll library file for linking (e.g., sysy.ll)."
    )
    parser.add_argument(
        "--testdir", "-t", type=Path, required=True,
        help="Root directory containing all test cases.\nEach subdirectory should contain input.txt, result.json, etc."
    )
    parser.add_argument(
        "--workdir", "-w", type=Path, default=Path.cwd() / "build",
        help="Working directory for temporary files (testcase.sysy, testcase.ll).\nThis is also the CWD for compiler execution. Defaults to './build'.\nUse --workdir . to operate in the project root."
    )

    subparsers = parser.add_subparsers(title="Sub-commands", dest="command", required=True)
    functional_test_parser = subparsers.add_parser(
        "function", help="Run functional tests."
    )
    functional_test_parser.set_defaults(func=run_functional_test)

    args = parser.parse_args()

    args.compiler = args.compiler.resolve()
    args.lib = args.lib.resolve()
    args.testdir = args.testdir.resolve()
    args.workdir = args.workdir.resolve()

    if hasattr(args, 'func'):
        args.func(args)
    else:
        parser.print_help()

if __name__ == "__main__":
    main()
