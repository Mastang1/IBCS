#!/usr/bin/env python3
"""T018 场景两进程驱动：创建负载文件、启动卡端与主控并核对事件。

用法：
  python3 tests/support/run_pair.py --bin-dir BUILD --case loop

断言：
- 可选 --protocol-binary：先运行 Fixture.Decode GTest 并核对退出码、用例名
  与通过计数，再运行场景对进程。
- 随机分配三个互不相同的回环端口；端口竞争重选有上限。
- 主机驱动为本次运行创建 PROFILE，记录案例、源、次数、输入/输出字节、间隔、
  处理时长与暂停点，缺省仅使用功能向量及共享校验向量。
- 卡端绑定并写就绪标记后再启动主控；两端为独立子进程，事件文件分别记录
  操作、实例、批次、序号、长度、状态、本地单调时间与十六进制帧。
- 两个进程对同一组向量（含 00、长度大 1、截短头与溢出维度）给出一致判定。
- loop 收发一条合法 Event：核对固定 46 字节网络序头、载荷字节、字段关联、
  事件文件、进程隔离与退出清理；超时回收全部子进程。

仅使用 Python 标准库。
"""
from pathlib import Path
import argparse
import json
import os
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time

REPO_ROOT = Path(__file__).resolve().parents[2]
HEADER_BYTES = 46
FUNCTIONAL_PAYLOAD = bytes.fromhex("4100ff42")
LOOP_OP = 0x4C4F4F50
LOOP_INSTANCE = 0x494E5354
LOOP_RUN = 1
LOOP_SOURCE = 1
LOOP_SEQ = 0
KIND_REQUEST = 1
KIND_REPLY = 2
PORT_COUNT = 3
PORT_ATTEMPTS = 32
READY_TIMEOUT_S = 10.0
HOST_TIMEOUT_S = 15.0
CARD_TIMEOUT_S = 10.0
PROTOCOL_TIMEOUT_S = 30.0
TERMINATE_TIMEOUT_S = 3.0
REQUIRED_KEYS = (
    "pid",
    "role",
    "case",
    "operation",
    "kind",
    "event_status",
    "op",
    "instance",
    "run",
    "source",
    "seq",
    "event_seq",
    "len",
    "data_len",
    "status",
    "time_ns",
    "data_hex",
    "frame_hex",
)


def encode_event(kind, status, op, instance, run, source, seq, data):
    """Serialize one scenario event with the fixed network-order header."""
    header = struct.pack(
        ">BBQQQQQI",
        kind,
        status,
        op,
        instance,
        run,
        source,
        seq,
        len(data),
    )
    return header + data


def build_functional_vectors(payload):
    """Return shared check vectors and expected decode verdicts."""
    valid = encode_event(
        KIND_REQUEST,
        0,
        LOOP_OP,
        LOOP_INSTANCE,
        LOOP_RUN,
        LOOP_SOURCE,
        LOOP_SEQ,
        payload,
    )
    forged = bytearray(valid)
    forged[42:46] = struct.pack(">I", len(payload) + 1)
    truncated_header = valid[: HEADER_BYTES - 1]
    overflow = valid[:42] + struct.pack(">I", 0xFFFFFFFF)
    wrap_overflow = valid[:42] + struct.pack(">I", 0xFFFFFFD6)
    truncated_body = valid[:-1]
    vectors = [
        valid,
        bytes(forged),
        truncated_header,
        overflow,
        wrap_overflow,
        truncated_body,
    ]
    expected = [True, False, False, False, False, False]
    return valid, vectors, expected


def write_profile(path, case_name, payload, vectors):
    """Create the shared per-run profile payload and timing file."""
    lines = [
        "case={}".format(case_name),
        "source={}".format(LOOP_SOURCE),
        "count=1",
        "input_bytes={}".format(len(payload)),
        "output_bytes={}".format(len(payload)),
        "interval_ms=0",
        "processing_ms=0",
        "pause_at=-1",
        "payload_hex={}".format(payload.hex()),
    ]
    for vector in vectors:
        lines.append("vector_hex={}".format(vector.hex()))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def allocate_distinct_ports():
    """Bind three simultaneous loopback sockets and return distinct ports."""
    for attempt in range(1, PORT_ATTEMPTS + 1):
        sockets = []
        try:
            for _ in range(PORT_COUNT):
                sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                sock.bind(("127.0.0.1", 0))
                sockets.append(sock)
            ports = [sock.getsockname()[1] for sock in sockets]
        except OSError as exc:
            ports = []
            print(
                "WARN: port reselect attempt {}/{} failed: {}".format(
                    attempt, PORT_ATTEMPTS, exc
                )
            )
        finally:
            for sock in sockets:
                try:
                    sock.close()
                except OSError:
                    pass
        if (
            len(ports) == PORT_COUNT
            and len(set(ports)) == PORT_COUNT
            and all(port > 0 for port in ports)
        ):
            return ports, attempt
    raise RuntimeError("unable to allocate three distinct loopback ports")


def terminate_process(proc):
    """Terminate and reap one child process group within a finite budget."""
    if proc is None:
        return
    if proc.poll() is not None:
        return
    try:
        os.killpg(proc.pid, signal.SIGTERM)
    except (ProcessLookupError, PermissionError):
        try:
            proc.terminate()
        except OSError:
            pass
    try:
        proc.wait(timeout=TERMINATE_TIMEOUT_S)
        return
    except subprocess.TimeoutExpired:
        pass
    try:
        os.killpg(proc.pid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError):
        try:
            proc.kill()
        except OSError:
            pass
    try:
        proc.wait(timeout=TERMINATE_TIMEOUT_S)
    except subprocess.TimeoutExpired:
        pass


def wait_for_ready(proc, marker_path, stdout_path, stderr_path):
    """Wait until the card process writes its ready marker or exits."""
    deadline = time.monotonic() + READY_TIMEOUT_S
    while time.monotonic() < deadline:
        if marker_path.is_file() and marker_path.stat().st_size > 0:
            return True
        code = proc.poll()
        if code is not None:
            print(
                "FAIL: card exited before ready (exit={}); stdout={} stderr={}".format(
                    code,
                    read_text(stdout_path),
                    read_text(stderr_path),
                )
            )
            return False
        time.sleep(0.01)
    print(
        "FAIL: card ready timeout; stdout={} stderr={}".format(
            read_text(stdout_path), read_text(stderr_path)
        )
    )
    return False


def read_text(path):
    """Read a diagnostic file safely for failure output."""
    try:
        return Path(path).read_text(encoding="utf-8", errors="replace").strip()
    except OSError:
        return ""


def run_protocol_test(binary):
    """Run Fixture.Decode and require exactly one passing test."""
    path = Path(binary)
    if not path.is_file():
        print("FAIL: protocol test binary missing: {}".format(binary))
        return False
    try:
        result = subprocess.run(
            [str(path), "--gtest_filter=Fixture.Decode"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=PROTOCOL_TIMEOUT_S,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        print("FAIL: protocol test did not run: {}".format(exc))
        return False
    print(result.stdout.rstrip())
    output = result.stdout or ""
    checks = (
        result.returncode == 0,
        "[ RUN      ] Fixture.Decode" in output,
        "[       OK ] Fixture.Decode" in output,
        "[  PASSED  ] 1 test." in output,
        "Running 0 tests" not in output,
        "SKIPPED" not in output,
        "DISABLED" not in output,
        "[  FAILED  ]" not in output,
    )
    if not all(checks):
        print(
            "FAIL: protocol test check failed exit={}".format(result.returncode)
        )
        return False
    print(
        "CASE T018.Protocol: Fixture.Decode 1/1 passed exit={}".format(
            result.returncode
        )
    )
    return True


def parse_events(path, role, pid, case_name):
    """Parse one JSON Lines event file and validate common fields."""
    if not path.is_file():
        print("FAIL: missing {} event file: {}".format(role, path))
        return None
    records = []
    previous_time = -1
    for number, line in enumerate(
        path.read_text(encoding="utf-8", errors="replace").splitlines(), 1
    ):
        if not line.strip():
            continue
        try:
            record = json.loads(line)
        except ValueError as exc:
            print("FAIL: {} event line {} invalid JSON: {}".format(role, number, exc))
            return None
        missing = [key for key in REQUIRED_KEYS if key not in record]
        if missing:
            print(
                "FAIL: {} event line {} missing keys {}".format(
                    role, number, ",".join(missing)
                )
            )
            return None
        if record["role"] != role or record["case"] != case_name:
            print("FAIL: {} event line {} role/case mismatch".format(role, number))
            return None
        if record["pid"] != pid:
            print(
                "FAIL: {} event line {} pid {} != process {}".format(
                    role, number, record["pid"], pid
                )
            )
            return None
        if record["time_ns"] < previous_time:
            print("FAIL: {} event line {} time_ns not monotonic".format(role, number))
            return None
        previous_time = record["time_ns"]
        records.append(record)
    return records


def check_operations(role, records, expected):
    """Verify operation sequence exactly matches expected labels."""
    actual = [record["operation"] for record in records]
    if actual != expected:
        print(
            "FAIL: {} operations {} != expected {}".format(role, actual, expected)
        )
        return False
    return True


def check_decode_vectors(role, records, vectors, expected):
    """Verify one process reported the shared vector verdicts in order."""
    if len(records) != len(vectors):
        print(
            "FAIL: {} decode count {} != {}".format(
                role, len(records), len(vectors)
            )
        )
        return False, []
    verdicts = []
    for index, (record, vector, accept) in enumerate(
        zip(records, vectors, expected)
    ):
        want_status = 0 if accept else -1
        if record["seq"] != index or record["len"] != len(vector):
            print(
                "FAIL: {} decode {} seq/len mismatch".format(role, index)
            )
            return False, []
        if record["frame_hex"] != vector.hex():
            print("FAIL: {} decode {} vector bytes mismatch".format(role, index))
            return False, []
        if record["status"] != want_status:
            print(
                "FAIL: {} decode {} status {} != {}".format(
                    role, index, record["status"], want_status
                )
            )
            return False, []
        if accept:
            if (
                record["data_hex"] != FUNCTIONAL_PAYLOAD.hex()
                or record["data_len"] != len(FUNCTIONAL_PAYLOAD)
                or record["kind"] != KIND_REQUEST
                or record["event_status"] != 0
                or record["op"] != LOOP_OP
                or record["instance"] != LOOP_INSTANCE
                or record["run"] != LOOP_RUN
                or record["source"] != LOOP_SOURCE
                or record["event_seq"] != LOOP_SEQ
            ):
                print(
                    "FAIL: {} decode {} field mismatch".format(role, index)
                )
                return False, []
        elif record["data_hex"] != "" or record["data_len"] != 0:
            print(
                "FAIL: {} decode {} rejected payload not empty".format(
                    role, index
                )
            )
            return False, []
        verdicts.append(bool(record["status"] == 0))
    return True, verdicts


def check_exchange(host_events, card_events, valid_request, expected_reply):
    """Verify one legal loop request/reply exchange in both event files."""
    host_send = host_events[7]
    host_recv = host_events[8]
    card_recv = card_events[8]
    card_reply = card_events[9]
    expected_request_hex = valid_request.hex()
    expected_reply_hex = expected_reply.hex()
    payload_hex = FUNCTIONAL_PAYLOAD.hex()
    checks = [
        (host_send["operation"] == "send", "host send operation"),
        (host_recv["operation"] == "recv", "host recv operation"),
        (card_recv["operation"] == "recv", "card recv operation"),
        (card_reply["operation"] == "reply", "card reply operation"),
        (host_send["frame_hex"] == expected_request_hex, "host send frame"),
        (card_recv["frame_hex"] == expected_request_hex, "card recv frame"),
        (card_reply["frame_hex"] == expected_reply_hex, "card reply frame"),
        (host_recv["frame_hex"] == expected_reply_hex, "host recv frame"),
        (host_send["len"] == len(valid_request), "host send len"),
        (card_recv["len"] == len(valid_request), "card recv len"),
        (card_reply["len"] == len(expected_reply), "card reply len"),
        (host_recv["len"] == len(expected_reply), "host recv len"),
        (host_send["data_len"] == len(FUNCTIONAL_PAYLOAD), "host send data_len"),
        (card_recv["data_len"] == len(FUNCTIONAL_PAYLOAD), "card recv data_len"),
        (card_reply["data_len"] == len(FUNCTIONAL_PAYLOAD), "card reply data_len"),
        (host_recv["data_len"] == len(FUNCTIONAL_PAYLOAD), "host recv data_len"),
        (host_send["data_hex"] == payload_hex, "host send data"),
        (card_recv["data_hex"] == payload_hex, "card recv data"),
        (card_reply["data_hex"] == payload_hex, "card reply data"),
        (host_recv["data_hex"] == payload_hex, "host recv data"),
        (host_send["status"] == 0, "host send status"),
        (card_recv["status"] == 0, "card recv status"),
        (card_reply["status"] == 0, "card reply status"),
        (host_recv["status"] == 0, "host recv status"),
        (host_send["kind"] == KIND_REQUEST, "host send kind"),
        (card_recv["kind"] == KIND_REQUEST, "card recv kind"),
        (card_reply["kind"] == KIND_REPLY, "card reply kind"),
        (host_recv["kind"] == KIND_REPLY, "host recv kind"),
    ]
    for record in (host_send, card_recv):
        checks.extend(
            [
                (record["op"] == LOOP_OP, "request op"),
                (record["instance"] == LOOP_INSTANCE, "request instance"),
                (record["run"] == LOOP_RUN, "request run"),
                (record["source"] == LOOP_SOURCE, "request source"),
                (record["seq"] == LOOP_SEQ, "request seq"),
                (record["event_seq"] == LOOP_SEQ, "request event_seq"),
                (record["event_status"] == 0, "request event_status"),
            ]
        )
    for record in (card_reply, host_recv):
        checks.extend(
            [
                (record["op"] == LOOP_OP, "reply op"),
                (record["instance"] == LOOP_INSTANCE, "reply instance"),
                (record["run"] == LOOP_RUN, "reply run"),
                (record["source"] == LOOP_SOURCE, "reply source"),
                (record["seq"] == LOOP_SEQ, "reply seq"),
                (record["event_seq"] == LOOP_SEQ, "reply event_seq"),
                (record["event_status"] == 0, "reply event_status"),
            ]
        )
    failed = [name for ok, name in checks if not ok]
    if failed:
        print("FAIL: exchange checks failed: {}".format(", ".join(failed)))
        return False
    return True


def run_pair(work_dir, bin_dir, case_name):
    """Spawn card then host, run loop case and validate all records."""
    card_bin = bin_dir / "ibcs_scenario_card"
    host_bin = bin_dir / "ibcs_scenario_host"
    for path in (card_bin, host_bin):
        if not (path.is_file() and os.access(str(path), os.X_OK)):
            print("FAIL: scenario executable missing or not executable: {}".format(path))
            return False
    if case_name != "loop":
        print("FAIL: unsupported case for T018 driver: {}".format(case_name))
        return False

    profile_path = (work_dir / "profile.txt").resolve()
    host_events_path = Path(str(profile_path) + ".host.events")
    card_events_path = Path(str(profile_path) + ".card.events")
    ready_path = Path(str(profile_path) + ".card.ready")
    card_stdout = work_dir / "card.stdout.log"
    card_stderr = work_dir / "card.stderr.log"
    host_stdout = work_dir / "host.stdout.log"
    host_stderr = work_dir / "host.stderr.log"

    for stale_path in (
        profile_path,
        host_events_path,
        card_events_path,
        ready_path,
        card_stdout,
        card_stderr,
        host_stdout,
        host_stderr,
    ):
        try:
            stale_path.unlink()
        except FileNotFoundError:
            pass
    valid_request, vectors, expected_verdicts = build_functional_vectors(
        FUNCTIONAL_PAYLOAD
    )
    expected_reply = encode_event(
        KIND_REPLY,
        0,
        LOOP_OP,
        LOOP_INSTANCE,
        LOOP_RUN,
        LOOP_SOURCE,
        LOOP_SEQ,
        FUNCTIONAL_PAYLOAD,
    )
    write_profile(profile_path, case_name, FUNCTIONAL_PAYLOAD, vectors)

    ports, port_attempts = allocate_distinct_ports()
    endpoints = ["tcp://127.0.0.1:{}".format(port) for port in ports]
    if len(set(endpoints)) != PORT_COUNT:
        print("FAIL: scenario endpoints are not distinct")
        return False
    ctrl_endpoint, job_endpoint, result_endpoint = endpoints
    print(
        "CASE T018.Ports: ctrl={} job={} result={} attempts={}".format(
            ctrl_endpoint, job_endpoint, result_endpoint, port_attempts
        )
    )

    card_files = []
    host_files = []
    card_proc = None
    host_proc = None
    try:
        card_out = open(str(card_stdout), "wb")
        card_err = open(str(card_stderr), "wb")
        card_files.extend([card_out, card_err])
        card_proc = subprocess.Popen(
            [
                str(card_bin),
                case_name,
                ctrl_endpoint,
                job_endpoint,
                result_endpoint,
                str(profile_path),
            ],
            stdout=card_out,
            stderr=card_err,
            start_new_session=True,
        )
        if not wait_for_ready(
            card_proc, ready_path, card_stdout, card_stderr
        ):
            return False
        ready_seen = time.monotonic()

        host_out = open(str(host_stdout), "wb")
        host_err = open(str(host_stderr), "wb")
        host_files.extend([host_out, host_err])
        host_start = time.monotonic()
        host_proc = subprocess.Popen(
            [
                str(host_bin),
                case_name,
                ctrl_endpoint,
                job_endpoint,
                result_endpoint,
                str(profile_path),
            ],
            stdout=host_out,
            stderr=host_err,
            start_new_session=True,
        )
        if host_proc.pid == card_proc.pid or host_proc.pid == os.getpid():
            print("FAIL: scenario processes are not isolated")
            return False
        if host_start < ready_seen:
            print("FAIL: host started before card readiness")
            return False

        try:
            host_code = host_proc.wait(timeout=HOST_TIMEOUT_S)
        except subprocess.TimeoutExpired:
            print("FAIL: host timed out after {} s".format(HOST_TIMEOUT_S))
            return False
        try:
            card_code = card_proc.wait(timeout=CARD_TIMEOUT_S)
        except subprocess.TimeoutExpired:
            print("FAIL: card timed out after {} s".format(CARD_TIMEOUT_S))
            return False

        card_out.close()
        card_err.close()
        host_out.close()
        host_err.close()
        print(
            "CASE T018.Processes: card_pid={} card_exit={} host_pid={} "
            "host_exit={} ready_before_host=true".format(
                card_proc.pid, card_code, host_proc.pid, host_code
            )
        )
        if card_code != 0 or host_code != 0:
            print(
                "FAIL: scenario exit codes card={} host={} card_stdout={} "
                "card_stderr={} host_stdout={} host_stderr={}".format(
                    card_code,
                    host_code,
                    read_text(card_stdout),
                    read_text(card_stderr),
                    read_text(host_stdout),
                    read_text(host_stderr),
                )
            )
            return False
        if card_proc.poll() != card_code or host_proc.poll() != host_code:
            print("FAIL: child processes not reaped cleanly")
            return False

        host_events = parse_events(
            host_events_path, "host", host_proc.pid, case_name
        )
        card_events = parse_events(
            card_events_path, "card", card_proc.pid, case_name
        )
        if host_events is None or card_events is None:
            return False
        expected_host_ops = ["decode"] * len(vectors) + [
            "open",
            "send",
            "recv",
            "close",
        ]
        expected_card_ops = ["decode"] * len(vectors) + [
            "open",
            "ready",
            "recv",
            "reply",
            "close",
        ]
        if not check_operations("host", host_events, expected_host_ops):
            return False
        if not check_operations("card", card_events, expected_card_ops):
            return False

        host_decode_events = host_events[: len(vectors)]
        card_decode_events = card_events[: len(vectors)]
        host_raw = [record["status"] == 0 for record in host_decode_events]
        card_raw = [record["status"] == 0 for record in card_decode_events]
        if host_raw != card_raw:
            print(
                "FAIL: host/card decode verdicts differ: {} vs {}".format(
                    host_raw, card_raw
                )
            )
            return False
        host_decode_ok, host_verdicts = check_decode_vectors(
            "host", host_decode_events, vectors, expected_verdicts
        )
        card_decode_ok, card_verdicts = check_decode_vectors(
            "card", card_decode_events, vectors, expected_verdicts
        )
        if not host_decode_ok or not card_decode_ok:
            return False
        if host_verdicts != card_verdicts:
            print(
                "FAIL: host/card decode verdicts differ: {} vs {}".format(
                    host_verdicts, card_verdicts
                )
            )
            return False
        if host_verdicts != expected_verdicts:
            print(
                "FAIL: decode verdicts {} != expected {}".format(
                    host_verdicts, expected_verdicts
                )
            )
            return False
        print(
            "CASE T018.DecodeConsistency: host_verdicts={} card_verdicts={} "
            "vector_lens={} payload_hex={} header_bytes={}".format(
                host_verdicts,
                card_verdicts,
                [len(vector) for vector in vectors],
                FUNCTIONAL_PAYLOAD.hex(),
                HEADER_BYTES,
            )
        )

        host_open = host_events[len(vectors)]
        card_open = card_events[len(vectors)]
        card_ready = card_events[len(vectors) + 1]
        host_close = host_events[-1]
        card_close = card_events[-1]
        for label, record, want_status in (
            ("host open", host_open, 0),
            ("card open", card_open, 0),
            ("card ready", card_ready, 0),
            ("host close", host_close, 0),
            ("card close", card_close, 0),
        ):
            if record["status"] != want_status:
                print(
                    "FAIL: {} status {} != {}".format(
                        label, record["status"], want_status
                    )
                )
                return False
        if not check_exchange(
            host_events, card_events, valid_request, expected_reply
        ):
            return False
        print(
            "CASE T018.Loop: request_len={} reply_len={} data_hex={} "
            "frame_hex={}".format(
                len(valid_request),
                len(expected_reply),
                FUNCTIONAL_PAYLOAD.hex(),
                valid_request.hex(),
            )
        )
        print(
            "CASE T018.Events: host={} card={}".format(
                host_events_path, card_events_path
            )
        )
        return True
    finally:
        terminate_process(host_proc)
        terminate_process(card_proc)
        for handle in card_files + host_files:
            try:
                handle.close()
            except OSError:
                pass


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin-dir", default="build/host")
    parser.add_argument("--case", default="loop")
    parser.add_argument("--protocol-binary", default=None)
    parser.add_argument("--artifacts-dir", default=None)
    args = parser.parse_args(argv)

    if args.protocol_binary is not None:
        if not run_protocol_test(args.protocol_binary):
            return 1

    bin_dir = Path(args.bin_dir)
    if not bin_dir.is_absolute():
        bin_dir = (Path.cwd() / bin_dir).resolve()
    temp_dir = None
    if args.artifacts_dir is not None:
        work_dir = Path(args.artifacts_dir)
        if not work_dir.is_absolute():
            work_dir = (Path.cwd() / work_dir).resolve()
        work_dir.mkdir(parents=True, exist_ok=True)
    else:
        temp_dir = tempfile.mkdtemp(prefix="ibcs-pair-{}-".format(args.case))
        work_dir = Path(temp_dir)
    try:
        ok = run_pair(work_dir, bin_dir, args.case)
    finally:
        if temp_dir is not None:
            shutil.rmtree(temp_dir, ignore_errors=True)
    if ok:
        if args.artifacts_dir is not None:
            print("CASE T018.Artifacts: dir={}".format(work_dir))
        print("PASS: T018 case={} pair completed and verified".format(args.case))
        return 0
    print("FAIL: T018 case={} pair verification failed".format(args.case))
    return 1


if __name__ == "__main__":
    sys.exit(main())
