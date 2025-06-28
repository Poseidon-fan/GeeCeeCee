import argparse
from dataclasses import dataclass
import logging
from pathlib import Path
import subprocess
import json


def setup_logger() -> logging.Logger:
    logger = logging.getLogger("compiler checkeer")
    logger.setLevel(logging.INFO)

    file_handler = logging.FileHandler("check_res.log")
    file_handler.setLevel(logging.WARN)
    formatter = logging.Formatter("%(levelname)s - %(lineno)d - %(message)s")
    file_handler.setFormatter(formatter)
    logger.addHandler(file_handler)

    console_handler = logging.StreamHandler()
    console_handler.setLevel(logging.INFO)
    console_handler.setFormatter(formatter)
    logger.addHandler(console_handler)

    return logger


logger = setup_logger()


@dataclass(frozen=True)
class CompileConfig:
    compiler_path: Path
    source_code_path: Path
    work_path: Path
    output_file_name: str
    assembly: bool
    llvm_ir: bool
    opt_level: int


def compile(config: CompileConfig) -> bool:
    logger.info(f"Compiling {config.source_code_path}")
    cmd = [str(config.compiler_path), str(config.source_code_path)]
    cmd.extend(["-o", config.output_file_name])
    if config.assembly:
        cmd.append("-S")
    if config.llvm_ir:
        cmd.append("-emit-llvm")
    if config.opt_level > 0:
        # TODO
        pass
    try:
        subprocess.run(
            cmd, check=True, capture_output=True, cwd=str(config.work_path), text=True
        )
        return True
    except Exception as e:
        logger.error(
            f"Error when compiling {config.source_code_path}\nchecker_err: {e}"
        )
        return False


def link(lib_path: Path, ori_ir_path: Path, tar_ir_path: Path) -> bool:
    logger.info(f"Linking {lib_path} and {ori_ir_path} to {tar_ir_path}")
    cmd = ["llvm-link", str(lib_path), str(ori_ir_path), "-S", "-o", str(tar_ir_path)]
    try:
        subprocess.run(cmd, check=True, capture_output=True, text=True)
        return True
    except Exception as e:
        logger.error(
            f"Error when linking {lib_path} and {ori_ir_path}\nchecker_err: {e}"
        )
        return False


def test_one_functional_case(llvm_ir_path: Path, case_path: Path, timeout: int) -> bool:
    try:
        # 1. run lli cmd
        logger.info(f"Running lli on {llvm_ir_path}")
        lli_cmd = ["lli", str(llvm_ir_path)]
        lli_input_path = case_path / "in"
        try:
            if lli_input_path.exists():
                with open(lli_input_path, "r", encoding="utf-8") as f_in:
                    result = subprocess.run(
                        lli_cmd,
                        stdin=f_in,
                        capture_output=True,
                        text=True,
                        timeout=timeout,
                    )
            else:
                result = subprocess.run(
                    lli_cmd, capture_output=True, text=True, timeout=timeout
                )
        except Exception as e:
            logger.error(f"Error when running lli on {llvm_ir_path}\nchecker_err: {e}")
            return False

        # 2. load expected result
        with open(case_path / "result.json", "r", encoding="utf-8") as f:
            expected_data = json.load(f)
            expected_return, expected_out = (
                str(expected_data["return"]),
                expected_data["out"],
            )

        # 3. compare result (return_code and output_data)
        if str(result.returncode) != expected_return:
            logger.error(
                f"Return code not match, expected: {expected_return}, actual: {result.returncode}"
            )
            return False
        if result.stdout != expected_out:
            logger.error(
                f"Output not match, expected: {expected_out}, actual: {result.stdout}"
            )
            return False
        return True
    finally:
        if llvm_ir_path.exists():
            llvm_ir_path.unlink()


def run_functional_test(args: argparse.Namespace):
    compiler_path = args.compiler
    lib_path = args.lib
    test_dir = args.testdir
    work_dir = args.workdir
    case_num = 0
    bad_case = 0
    for test_case_path in test_dir.iterdir():
        case_num += 1
        case_name = test_case_path.name
        if not test_case_path.is_dir():
            bad_case += 1
            logger.error(f"{case_name} is not a directory")
            continue
        source_code_path = test_case_path / "input.txt"
        if not source_code_path.exists():
            bad_case += 1
            logger.error(f"{case_name} does not have input.txt")
            continue
        # compile source code
        if not compile(
            CompileConfig(
                compiler_path=compiler_path,
                source_code_path=source_code_path,
                work_path=work_dir,
                output_file_name="compile_res",
                assembly=False,
                llvm_ir=True,
                opt_level=0,
            )
        ):
            bad_case += 1
            continue
        # link sysy lib
        if not link(lib_path, work_dir / "compile_res.ll", work_dir / "link_res.ll"):
            bad_case += 1
            continue
        # run test
        if not test_one_functional_case(work_dir / "link_res.ll", test_case_path, 10):
            bad_case += 1
            continue
    print(f"失败数量： {bad_case}， 总数量： {case_num}")


def main():
    parser = argparse.ArgumentParser(
        description="A command line tool to test compiler", add_help=True
    )
    parser.add_argument(
        "--compiler",
        "-c",
        type=Path,
        required=True,
        help="The path to the compiler",
    )
    parser.add_argument(
        "--lib",
        "-l",
        type=Path,
        required=True,
        help="The path to the sysy library",
    )
    parser.add_argument(
        "--testdir",
        "-t",
        required=True,
        type=Path,
        help="The path to the test directory",
    )
    parser.add_argument(
        "--workdir",
        "-w",
        type=Path,
        default=Path.cwd(),
        help="The path to the work directory(current path by default)",
    )

    subparsers = parser.add_subparsers(title="Sub commands", dest="subcommand")

    # functional test
    functional_test_parser = subparsers.add_parser(
        "function", help="Run functional test"
    )
    functional_test_parser.set_defaults(func=run_functional_test)

    # TODO add performance test

    args = parser.parse_args()

    if args.compiler:
        args.compiler = args.compiler.resolve()
    if args.lib:
        args.lib = args.lib.resolve()
    if args.testdir:
        args.testdir = args.testdir.resolve()
    if args.workdir:
        args.workdir = args.workdir.resolve()

    args.func(args)


if __name__ == "__main__":
    main()
