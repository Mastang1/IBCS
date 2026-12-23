#!/usr/bin/env python3
"""T018/T019 场景两进程驱动：创建负载文件、启动卡端与主控并核对事件。

用法：
  python3 tests/support/run_pair.py --bin-dir BUILD --case loop
  python3 tests/support/run_pair.py --bin-dir BUILD --case S01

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
- S01 单次定位：触发前缓存 81、触发后合格流帧、触发新采、无合格帧、工件
  切换、模型未就绪与推理失败；核对采集时基/可靠标记与业务字段。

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
S01_TASK = "T019"
S01_STEP_COUNT = 13
S01_REQUEST_PAYLOAD_BYTES = 12
S01_REPLY_FIXED_BYTES = 48
S01_OBSERVATION_FIXED_BYTES = 48
S01_TRIGGER_PAYLOAD_BYTES = 28
S01_DECISION_FIXED_BYTES = 80
S01_ARTIFACT_PAYLOAD_BYTES = 16
S01_MAX_TARGETS = 2
S01_MAX_REPLY_PAYLOAD_BYTES = 64
S01_MAX_REPLY_FRAME_BYTES = 110
S01_CACHE_FRAME_SEQ = 81
S01_CACHE_CAPTURE_TICK = 10
S01_CACHE_ARTIFACT = 1
S01_CACHE_TARGET = 8101
S01_STATUS_OK = 0
S01_STATUS_UNAVAILABLE = 1
S01_STATUS_MODEL_NOT_READY = 2
S01_STATUS_INFERENCE_FAILED = 3
S01_STATUS_NAMES = {
    S01_STATUS_OK: "OK",
    S01_STATUS_UNAVAILABLE: "UNAVAILABLE",
    S01_STATUS_MODEL_NOT_READY: "MODEL_NOT_READY",
    S01_STATUS_INFERENCE_FAILED: "INFERENCE_FAILED",
}
S01_POLICY_REQUIRE_NEW = 0
S01_POLICY_ALLOW_HISTORY = 1
S01_INJECT_CACHE_ONLY = 1
S01_INJECT_STREAM_QUALIFIED = 2
S01_INJECT_TRIGGER_NEW = 3
S01_INJECT_NONE = 4
S01_INJECT_MODEL_NOT_READY = 5
S01_INJECT_INFERENCE_FAILED = 6
S01_ORIGIN_CACHE = 1
S01_ORIGIN_STREAM = 2
S01_ORIGIN_TRIGGER = 3
S01_ORIGIN_NAMES = {
    S01_ORIGIN_CACHE: "CACHE",
    S01_ORIGIN_STREAM: "STREAM",
    S01_ORIGIN_TRIGGER: "TRIGGER",
}
S01_FLAG_VALID_HISTORY = 1
S01_FLAG_INFERENCE_OK = 2
S01_REJECT_NAMES = {
    1: "PRE_TRIGGER",
    2: "ARTIFACT_MISMATCH",
    3: "NOT_HISTORY_VALID",
    4: "INFERENCE_FAILED",
    5: "TRIGGER_MARKER_MISMATCH",
}
S01_DECISION_REASON_NAMES = {
    0: "OK",
    1: "BUSINESS_REJECT",
    2: "ARTIFACT_SWITCH",
    3: "REPLY_MISMATCH",
    4: "NOT_NEW_CAPTURE",
    5: "TRIGGER_MARKER_MISMATCH",
    6: "CALL_FAILED",
    7: "DECODE_FAIL",
}
S01_KIND_TRIGGER = 0x21
S01_KIND_CAPTURE = 0x22
S01_KIND_INFERENCE = 0x23
S01_KIND_REJECT = 0x24
S01_KIND_SELECT = 0x25
S01_KIND_MODEL = 0x26
S01_KIND_DECISION = 0x27
S01_KIND_ARTIFACT = 0x28
S01_OP_A = 0x4C4F4341
S01_OP_B = 0x4C4F4342
S01_OP_SEED_STALE = 0x4C4F4343
S01_OP_STALE_ONLY = 0x4C4F4344
S01_OP_SEED_NONE = 0x4C4F4345
S01_OP_NONE = 0x4C4F4346
S01_OP_SEED_MODEL = 0x4C4F4347
S01_OP_MODEL_NOT_READY = 0x4C4F4348
S01_OP_SEED_INFER = 0x4C4F4349
S01_OP_INFERENCE_FAILED = 0x4C4F434A
S01_OP_HISTORY_CANDIDATE = 0x4C4F434B
S01_OP_SEED_SWITCH = 0x4C4F434C
S01_OP_ARTIFACT_SWITCH = 0x4C4F434D


def s01_step(
    name,
    op,
    seq,
    policy,
    injection,
    artifact=1,
    switch_after=None,
    status=S01_STATUS_OK,
    adopt=True,
    reason="OK",
    obs=0,
    origin=None,
    reply_targets=None,
    pose_targets=None,
    marker=None,
    created=None,
    failed=False,
    cache_inference=True,
    cache_reject=None,
    model_ready=True,
    history=False,
    extra_rejects=None,
):
    """Build one expected S01 fixture step description."""
    return {
        "name": name,
        "op": op,
        "seq": seq,
        "policy": policy,
        "injection": injection,
        "artifact": artifact,
        "switch_after": switch_after,
        "status": status,
        "adopt": adopt,
        "reason": reason,
        "obs": obs,
        "origin": origin,
        "reply_targets": [] if reply_targets is None else reply_targets,
        "pose_targets": [] if pose_targets is None else pose_targets,
        "marker": 0 if marker is None else marker,
        "created": created,
        "failed": failed,
        "cache_inference": cache_inference,
        "cache_reject": cache_reject,
        "model_ready": model_ready,
        "history": history,
        "extra_rejects": {} if extra_rejects is None else extra_rejects,
    }


S01_STEPS = [
    s01_step(
        "A",
        S01_OP_A,
        0,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_STREAM_QUALIFIED,
        obs=82,
        origin="STREAM",
        reply_targets=[201, 202],
        pose_targets=[201, 202],
        marker=0,
        created=82,
        cache_reject="PRE_TRIGGER",
    ),
    s01_step(
        "B",
        S01_OP_B,
        1,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_TRIGGER_NEW,
        obs=83,
        origin="TRIGGER",
        reply_targets=[],
        pose_targets=[],
        marker=S01_OP_B,
        created=83,
        cache_reject="PRE_TRIGGER",
    ),
    s01_step(
        "seed_stale",
        S01_OP_SEED_STALE,
        2,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_STREAM_QUALIFIED,
        obs=84,
        origin="STREAM",
        reply_targets=[301, 302],
        pose_targets=[301, 302],
        created=84,
        cache_reject="PRE_TRIGGER",
    ),
    s01_step(
        "stale_only",
        S01_OP_STALE_ONLY,
        3,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_CACHE_ONLY,
        status=S01_STATUS_UNAVAILABLE,
        adopt=False,
        reason="BUSINESS_REJECT",
        cache_reject="PRE_TRIGGER",
    ),
    s01_step(
        "seed_none",
        S01_OP_SEED_NONE,
        4,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_STREAM_QUALIFIED,
        obs=85,
        origin="STREAM",
        reply_targets=[401, 402],
        pose_targets=[401, 402],
        created=85,
        cache_reject="PRE_TRIGGER",
    ),
    s01_step(
        "no_qualified",
        S01_OP_NONE,
        5,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_NONE,
        status=S01_STATUS_UNAVAILABLE,
        adopt=False,
        reason="BUSINESS_REJECT",
        cache_inference=False,
    ),
    s01_step(
        "seed_model",
        S01_OP_SEED_MODEL,
        6,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_STREAM_QUALIFIED,
        obs=86,
        origin="STREAM",
        reply_targets=[501, 502],
        pose_targets=[501, 502],
        created=86,
        cache_reject="PRE_TRIGGER",
    ),
    s01_step(
        "model_not_ready",
        S01_OP_MODEL_NOT_READY,
        7,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_MODEL_NOT_READY,
        status=S01_STATUS_MODEL_NOT_READY,
        adopt=False,
        reason="BUSINESS_REJECT",
        cache_inference=False,
        model_ready=False,
    ),
    s01_step(
        "seed_infer",
        S01_OP_SEED_INFER,
        8,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_STREAM_QUALIFIED,
        obs=87,
        origin="STREAM",
        reply_targets=[601, 602],
        pose_targets=[601, 602],
        created=87,
        cache_reject="PRE_TRIGGER",
    ),
    s01_step(
        "inference_failed",
        S01_OP_INFERENCE_FAILED,
        9,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_INFERENCE_FAILED,
        status=S01_STATUS_INFERENCE_FAILED,
        adopt=False,
        reason="BUSINESS_REJECT",
        created=88,
        failed=True,
        cache_reject="PRE_TRIGGER",
        extra_rejects={88: "INFERENCE_FAILED"},
    ),
    s01_step(
        "history_candidate",
        S01_OP_HISTORY_CANDIDATE,
        10,
        S01_POLICY_ALLOW_HISTORY,
        S01_INJECT_CACHE_ONLY,
        obs=S01_CACHE_FRAME_SEQ,
        origin="CACHE",
        reply_targets=[S01_CACHE_TARGET],
        pose_targets=[S01_CACHE_TARGET],
        cache_reject=None,
        history=True,
    ),
    s01_step(
        "seed_switch",
        S01_OP_SEED_SWITCH,
        11,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_STREAM_QUALIFIED,
        obs=89,
        origin="STREAM",
        reply_targets=[701, 702],
        pose_targets=[701, 702],
        created=89,
        cache_reject="PRE_TRIGGER",
    ),
    s01_step(
        "artifact_switch",
        S01_OP_ARTIFACT_SWITCH,
        12,
        S01_POLICY_REQUIRE_NEW,
        S01_INJECT_STREAM_QUALIFIED,
        artifact=2,
        switch_after=3,
        obs=90,
        origin="STREAM",
        reply_targets=[801, 802],
        pose_targets=[],
        adopt=False,
        reason="ARTIFACT_SWITCH",
        created=90,
        cache_reject="ARTIFACT_MISMATCH",
    ),
]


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


def write_s01_profile(path, vectors):
    """Create the shared S01 profile with request template and vectors."""
    template = bytes([1, 0, 0, 0]) + struct.pack(">Q", 1)
    lines = [
        "case=S01",
        "source={}".format(LOOP_SOURCE),
        "count={}".format(S01_STEP_COUNT),
        "input_bytes={}".format(S01_REQUEST_PAYLOAD_BYTES),
        "output_bytes={}".format(S01_MAX_REPLY_PAYLOAD_BYTES),
        "interval_ms=0",
        "processing_ms=0",
        "pause_at=-1",
        "payload_hex={}".format(template.hex()),
    ]
    for vector in vectors:
        lines.append("vector_hex={}".format(vector.hex()))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def decode_event_frame(data):
    """Decode one scenario frame into fixed fields and payload."""
    if len(data) < HEADER_BYTES:
        return None
    fields = struct.unpack(">BBQQQQQI", data[:HEADER_BYTES])
    kind, status, op, instance, run, source, seq, data_len = fields
    if data_len != len(data) - HEADER_BYTES:
        return None
    return {
        "kind": kind,
        "status": status,
        "op": op,
        "instance": instance,
        "run": run,
        "source": source,
        "seq": seq,
        "data": data[HEADER_BYTES:],
    }


def encode_s01_request(policy, injection, artifact):
    """Serialize one S01 request business payload."""
    return struct.pack(">BBBBQ", 1, policy, injection, 0, artifact)


def decode_s01_request(data):
    """Decode and validate one S01 request business payload."""
    if len(data) != S01_REQUEST_PAYLOAD_BYTES:
        return None
    version, policy, injection, reserved, artifact = struct.unpack(
        ">BBBBQ", data
    )
    if (
        version != 1
        or reserved != 0
        or policy not in (S01_POLICY_REQUIRE_NEW, S01_POLICY_ALLOW_HISTORY)
        or injection
        not in (
            S01_INJECT_CACHE_ONLY,
            S01_INJECT_STREAM_QUALIFIED,
            S01_INJECT_TRIGGER_NEW,
            S01_INJECT_NONE,
            S01_INJECT_MODEL_NOT_READY,
            S01_INJECT_INFERENCE_FAILED,
        )
    ):
        return None
    return {
        "policy": policy,
        "injection": injection,
        "artifact": artifact,
    }


def decode_s01_reply(data):
    """Decode and validate one S01 reply business payload."""
    if len(data) < S01_REPLY_FIXED_BYTES:
        return None
    fields = struct.unpack(">BBBBQQQQQI", data[:S01_REPLY_FIXED_BYTES])
    (
        version,
        ok,
        policy,
        flags,
        artifact,
        observation_seq,
        trigger_tick,
        capture_tick,
        capture_marker,
        count,
    ) = fields
    if (
        version != 1
        or count > S01_MAX_TARGETS
        or len(data) != S01_REPLY_FIXED_BYTES + (8 * count)
        or (flags & ~S01_FLAG_VALID_HISTORY) != 0
    ):
        return None
    targets = list(struct.unpack(">{}Q".format(count), data[48:])) if count else []
    return {
        "ok": ok,
        "policy": policy,
        "flags": flags,
        "artifact": artifact,
        "observation_seq": observation_seq,
        "trigger_tick": trigger_tick,
        "capture_tick": capture_tick,
        "capture_marker": capture_marker,
        "targets": targets,
    }


def decode_s01_observation(data):
    """Decode one card-side observation record payload."""
    if len(data) < S01_OBSERVATION_FIXED_BYTES:
        return None
    fields = struct.unpack(">BBBBQQQQQI", data[:S01_OBSERVATION_FIXED_BYTES])
    (
        version,
        origin,
        flags,
        reserved,
        artifact,
        frame_seq,
        capture_tick,
        trigger_marker,
        inference_tick,
        count,
    ) = fields
    if (
        version != 1
        or reserved != 0
        or count > S01_MAX_TARGETS
        or len(data) != S01_OBSERVATION_FIXED_BYTES + (8 * count)
    ):
        return None
    targets = list(struct.unpack(">{}Q".format(count), data[48:])) if count else []
    return {
        "origin": origin,
        "flags": flags,
        "artifact": artifact,
        "frame_seq": frame_seq,
        "capture_tick": capture_tick,
        "trigger_marker": trigger_marker,
        "inference_tick": inference_tick,
        "targets": targets,
    }


def decode_s01_trigger(data):
    """Decode one card trigger boundary payload."""
    if len(data) != S01_TRIGGER_PAYLOAD_BYTES:
        return None
    fields = struct.unpack(">BBBBQQQ", data)
    version, policy, injection, reserved, artifact, tick, token = fields
    if version != 1 or reserved != 0:
        return None
    return {
        "policy": policy,
        "injection": injection,
        "artifact": artifact,
        "trigger_tick": tick,
        "trigger_token": token,
    }


def decode_s01_decision(data):
    """Decode one host decision record payload."""
    if len(data) < S01_DECISION_FIXED_BYTES:
        return None
    decision_struct = struct.Struct(">BBBB" + "Q" * 9 + "I")
    fields = decision_struct.unpack(data[:S01_DECISION_FIXED_BYTES])
    (
        version,
        adopt,
        reason,
        policy,
        request_op,
        reply_op,
        request_artifact,
        current_artifact,
        reply_artifact,
        obs_seq,
        trigger_tick,
        capture_tick,
        capture_marker,
        count,
    ) = fields
    if (
        version != 1
        or count > S01_MAX_TARGETS
        or len(data) != S01_DECISION_FIXED_BYTES + (8 * count)
    ):
        return None
    targets = list(struct.unpack(">{}Q".format(count), data[80:])) if count else []
    return {
        "adopt": adopt,
        "reason": reason,
        "policy": policy,
        "request_op": request_op,
        "reply_op": reply_op,
        "request_artifact": request_artifact,
        "current_artifact": current_artifact,
        "reply_artifact": reply_artifact,
        "obs_seq": obs_seq,
        "trigger_tick": trigger_tick,
        "capture_tick": capture_tick,
        "capture_marker": capture_marker,
        "targets": targets,
    }


def decode_s01_artifact(data):
    """Decode one host artifact switch record payload."""
    if len(data) != S01_ARTIFACT_PAYLOAD_BYTES:
        return None
    old_artifact, new_artifact = struct.unpack(">QQ", data)
    return old_artifact, new_artifact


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


def s01_expected_rejects(step):
    """Return the expected rejected frame to reason mapping for one step."""
    rejects = {}
    if step["cache_reject"] is not None:
        rejects[S01_CACHE_FRAME_SEQ] = step["cache_reject"]
    rejects.update(step["extra_rejects"])
    return rejects


def verify_s01_events(
    host_events, card_events, vectors, expected_verdicts, host_path, card_path
):
    """Validate all S01 capture, selection, reply and decision records."""
    failures = []
    step_lines = []
    results = {}
    observed = {}

    def check(condition, message):
        if not condition:
            failures.append(message)
        return condition

    for index, record in enumerate(host_events):
        record["_index"] = index
    for index, record in enumerate(card_events):
        record["_index"] = index

    if len(host_events) < len(vectors) or len(card_events) < len(vectors):
        failures.append("event files shorter than decode vector battery")
    else:
        host_prefix = host_events[: len(vectors)]
        card_prefix = card_events[: len(vectors)]
        check(
            all(record["operation"] == "decode" for record in host_prefix),
            "host initial events are not decode vectors",
        )
        check(
            all(record["operation"] == "decode" for record in card_prefix),
            "card initial events are not decode vectors",
        )
        host_decode_ok, host_verdicts = check_decode_vectors(
            "host", host_prefix, vectors, expected_verdicts
        )
        card_decode_ok, card_verdicts = check_decode_vectors(
            "card", card_prefix, vectors, expected_verdicts
        )
        check(host_decode_ok, "host decode vector checks failed")
        check(card_decode_ok, "card decode vector checks failed")
        check(
            host_verdicts == expected_verdicts
            and card_verdicts == expected_verdicts,
            "decode verdicts mismatch host={} card={} expected={}".format(
                host_verdicts, card_verdicts, expected_verdicts
            ),
        )

    def find_ops(records, operation):
        return [record for record in records if record["operation"] == operation]

    for role, records in (("host", host_events), ("card", card_events)):
        opens = find_ops(records, "open")
        closes = find_ops(records, "close")
        check(len(opens) == 1, "{} open count {} != 1".format(role, len(opens)))
        check(len(closes) == 1, "{} close count {} != 1".format(role, len(closes)))
        if opens:
            check(opens[0]["status"] == 0, "{} open status".format(role))
        if closes:
            check(closes[0]["status"] == 0, "{} close status".format(role))
    card_readies = find_ops(card_events, "ready")
    check(len(card_readies) == 1, "card ready count {} != 1".format(len(card_readies)))
    if card_readies:
        check(card_readies[0]["status"] == 0, "card ready status")

    def by_op(records, operation):
        mapping = {}
        for record in records:
            if record["operation"] == operation:
                mapping.setdefault(record["op"], []).append(record)
        return mapping

    def single(mapping, op_value, label):
        items = mapping.get(op_value, [])
        if len(items) != 1:
            failures.append(
                "{} count {} != 1 for op=0x{:x}".format(
                    label, len(items), op_value
                )
            )
            return None
        return items[0]

    host_send_map = by_op(host_events, "send")
    host_recv_map = by_op(host_events, "recv")
    host_decision_map = by_op(host_events, "decision")
    card_recv_map = by_op(card_events, "recv")
    card_trigger_map = by_op(card_events, "trigger")
    card_model_map = by_op(card_events, "model")
    card_select_map = by_op(card_events, "select")
    card_reply_map = by_op(card_events, "reply")
    host_artifacts = find_ops(host_events, "artifact")
    card_triggers_all = find_ops(card_events, "trigger")

    check(
        len(card_triggers_all) == S01_STEP_COUNT,
        "card trigger count {} != {}".format(len(card_triggers_all), S01_STEP_COUNT),
    )
    cache_captures = [
        record
        for record in find_ops(card_events, "capture")
        if record["seq"] == S01_CACHE_FRAME_SEQ and record["op"] == 0
    ]
    cache_capture = None
    check(
        len(cache_captures) == 1,
        "cache capture count {} != 1".format(len(cache_captures)),
    )
    if len(cache_captures) == 1:
        cache_capture = cache_captures[0]
        cache_obs = decode_s01_observation(
            bytes.fromhex(cache_capture["data_hex"])
        )
        check(cache_obs is not None, "cache capture observation decode failed")
        if cache_obs:
            check(
                cache_obs["origin"] == S01_ORIGIN_CACHE
                and cache_obs["flags"] == S01_FLAG_VALID_HISTORY
                and cache_obs["artifact"] == S01_CACHE_ARTIFACT
                and cache_obs["frame_seq"] == S01_CACHE_FRAME_SEQ
                and cache_obs["capture_tick"] == S01_CACHE_CAPTURE_TICK
                and cache_obs["trigger_marker"] == 0
                and cache_obs["inference_tick"] == 0
                and cache_obs["targets"] == [S01_CACHE_TARGET],
                "cache capture metadata mismatch: {}".format(cache_obs),
            )
    if cache_capture is not None and card_triggers_all:
        check(
            cache_capture["_index"] < card_triggers_all[0]["_index"],
            "cache capture not logged before first trigger",
        )
        check(
            cache_capture["time_ns"] <= card_triggers_all[0]["time_ns"],
            "cache capture time not before first trigger",
        )

    previous_trigger_tick = S01_CACHE_CAPTURE_TICK
    if len(host_artifacts) != 2:
        failures.append(
            "host artifact switch event count {} != 2".format(len(host_artifacts))
        )

    for step in S01_STEPS:
        name = step["name"]
        op = step["op"]
        seq = step["seq"]
        host_send = single(host_send_map, op, "{} host send".format(name))
        host_recv = single(host_recv_map, op, "{} host recv".format(name))
        host_decision = single(
            host_decision_map, op, "{} host decision".format(name)
        )
        card_recv = single(card_recv_map, op, "{} card recv".format(name))
        trigger_rec = single(
            card_trigger_map, op, "{} card trigger".format(name)
        )
        model_rec = single(card_model_map, op, "{} card model".format(name))
        select_rec = single(
            card_select_map, op, "{} card select".format(name)
        )
        reply_rec = single(card_reply_map, op, "{} card reply".format(name))
        if (
            host_send is None
            or host_recv is None
            or host_decision is None
            or card_recv is None
            or trigger_rec is None
            or model_rec is None
            or select_rec is None
            or reply_rec is None
        ):
            continue

        expected_request_payload = encode_s01_request(
            step["policy"], step["injection"], step["artifact"]
        )
        send_frame = bytes.fromhex(host_send["frame_hex"])
        send_event = decode_event_frame(send_frame)
        check(
            send_event is not None
            and send_event["kind"] == KIND_REQUEST
            and send_event["status"] == 0
            and send_event["op"] == op
            and send_event["instance"] == LOOP_INSTANCE
            and send_event["run"] == LOOP_RUN
            and send_event["source"] == LOOP_SOURCE
            and send_event["seq"] == seq,
            "{} host send frame header mismatch".format(name),
        )
        if send_event is not None:
            check(
                send_event["data"] == expected_request_payload,
                "{} request payload mismatch got={} expected={}".format(
                    name,
                    send_event["data"].hex(),
                    expected_request_payload.hex(),
                ),
            )
        check(
            host_send["data_hex"] == expected_request_payload.hex(),
            "{} host send data_hex mismatch".format(name),
        )
        check(
            host_send["len"] == HEADER_BYTES + S01_REQUEST_PAYLOAD_BYTES,
            "{} host send len mismatch".format(name),
        )
        check(host_send["status"] == 0, "{} host send status".format(name))
        check(
            card_recv["status"] == 0
            and card_recv["frame_hex"] == host_send["frame_hex"]
            and card_recv["data_hex"] == host_send["data_hex"]
            and card_recv["op"] == op
            and card_recv["event_seq"] == seq,
            "{} card recv mismatch".format(name),
        )

        trigger_payload = decode_s01_trigger(
            bytes.fromhex(trigger_rec["data_hex"])
        )
        check(
            trigger_payload is not None,
            "{} trigger payload decode failed".format(name),
        )
        trigger_tick = None
        if trigger_payload is not None:
            trigger_tick = trigger_payload["trigger_tick"]
            check(
                trigger_payload["policy"] == step["policy"]
                and trigger_payload["injection"] == step["injection"]
                and trigger_payload["artifact"] == step["artifact"]
                and trigger_payload["trigger_token"] == op,
                "{} trigger payload mismatch: {}".format(name, trigger_payload),
            )
            check(
                trigger_tick > previous_trigger_tick,
                "{} trigger tick {} not increasing after {}".format(
                    name, trigger_tick, previous_trigger_tick
                ),
            )
            previous_trigger_tick = trigger_tick
        check(
            trigger_rec["event_status"] == 0
            and trigger_rec["op"] == op
            and trigger_rec["seq"] == seq,
            "{} trigger record fields mismatch".format(name),
        )
        check(
            model_rec["event_status"] == (0 if step["model_ready"] else 1),
            "{} model state mismatch got={}".format(
                name, model_rec["event_status"]
            ),
        )

        cache_inference_tick = None
        if step["cache_inference"]:
            cache_inf_records = [
                record
                for record in find_ops(card_events, "inference")
                if record["op"] == op and record["seq"] == S01_CACHE_FRAME_SEQ
            ]
            check(
                len(cache_inf_records) == 1,
                "{} cache inference count {} != 1".format(
                    name, len(cache_inf_records)
                ),
            )
            if len(cache_inf_records) == 1:
                cache_inf = cache_inf_records[0]
                cache_inf_obs = decode_s01_observation(
                    bytes.fromhex(cache_inf["data_hex"])
                )
                check(
                    cache_inf_obs is not None,
                    "{} cache inference observation decode failed".format(name),
                )
                if cache_inf_obs is not None:
                    cache_inference_tick = cache_inf_obs["inference_tick"]
                    check(
                        cache_inf_obs["origin"] == S01_ORIGIN_CACHE
                        and cache_inf_obs["artifact"] == S01_CACHE_ARTIFACT
                        and cache_inf_obs["capture_tick"]
                        == S01_CACHE_CAPTURE_TICK
                        and cache_inf_obs["trigger_marker"] == 0
                        and cache_inf_obs["targets"] == [S01_CACHE_TARGET]
                        and (
                            cache_inf_obs["flags"]
                            & (
                                S01_FLAG_VALID_HISTORY
                                | S01_FLAG_INFERENCE_OK
                            )
                        )
                        == (S01_FLAG_VALID_HISTORY | S01_FLAG_INFERENCE_OK),
                        "{} cache inference metadata mismatch: {}".format(
                            name, cache_inf_obs
                        ),
                    )
                    check(
                        trigger_tick is not None
                        and cache_inference_tick > trigger_tick,
                        "{} delayed cache inference tick {} <= trigger {}".format(
                            name, cache_inference_tick, trigger_tick
                        ),
                    )
                check(
                    cache_inf["event_status"] == 0,
                    "{} cache inference event status".format(name),
                )
                check(
                    cache_inf["_index"] > trigger_rec["_index"]
                    and cache_inf["_index"] > model_rec["_index"],
                    "{} cache inference not logged after trigger".format(name),
                )
                check(
                    cache_inf["time_ns"] >= trigger_rec["time_ns"],
                    "{} cache inference time precedes trigger".format(name),
                )
        else:
            stray_cache = [
                record
                for record in find_ops(card_events, "inference")
                if record["op"] == op and record["seq"] == S01_CACHE_FRAME_SEQ
            ]
            check(
                not stray_cache,
                "{} unexpected cache inference for mode".format(name),
            )

        created = step["created"]
        created_capture_obs = None
        if created is not None:
            capture_records = [
                record
                for record in find_ops(card_events, "capture")
                if record["op"] == op and record["seq"] == created
            ]
            inference_records = [
                record
                for record in find_ops(card_events, "inference")
                if record["op"] == op and record["seq"] == created
            ]
            check(
                len(capture_records) == 1,
                "{} created capture {} count {} != 1".format(
                    name, created, len(capture_records)
                ),
            )
            check(
                len(inference_records) == 1,
                "{} created inference {} count {} != 1".format(
                    name, created, len(inference_records)
                ),
            )
            expected_origin = (
                S01_ORIGIN_TRIGGER
                if step["origin"] == "TRIGGER"
                else S01_ORIGIN_STREAM
            )
            if len(capture_records) == 1:
                capture_rec = capture_records[0]
                created_capture_obs = decode_s01_observation(
                    bytes.fromhex(capture_rec["data_hex"])
                )
                check(
                    created_capture_obs is not None,
                    "{} created capture observation decode failed".format(name),
                )
                if created_capture_obs is not None:
                    check(
                        created_capture_obs["origin"] == expected_origin
                        and (
                            created_capture_obs["flags"]
                            & S01_FLAG_VALID_HISTORY
                        )
                        == 0
                        and created_capture_obs["artifact"] == step["artifact"]
                        and created_capture_obs["frame_seq"] == created
                        and trigger_tick is not None
                        and created_capture_obs["capture_tick"] > trigger_tick
                        and created_capture_obs["trigger_marker"]
                        == step["marker"]
                        and created_capture_obs["inference_tick"] == 0
                        and created_capture_obs["targets"]
                        == step["reply_targets"],
                        "{} created capture metadata mismatch: {}".format(
                            name, created_capture_obs
                        ),
                    )
                check(
                    capture_rec["event_status"] == 0,
                    "{} created capture event status".format(name),
                )
                check(
                    capture_rec["_index"] > trigger_rec["_index"]
                    and capture_rec["_index"] > model_rec["_index"],
                    "{} created capture order".format(name),
                )
            if len(inference_records) == 1:
                inference_rec = inference_records[0]
                created_inf_obs = decode_s01_observation(
                    bytes.fromhex(inference_rec["data_hex"])
                )
                check(
                    created_inf_obs is not None,
                    "{} created inference observation decode failed".format(
                        name
                    ),
                )
                if created_inf_obs is not None:
                    expected_inf_flag = (
                        0 if step["failed"] else S01_FLAG_INFERENCE_OK
                    )
                    check(
                        created_inf_obs["origin"] == expected_origin
                        and created_inf_obs["artifact"] == step["artifact"]
                        and created_inf_obs["frame_seq"] == created
                        and created_inf_obs["trigger_marker"]
                        == step["marker"]
                        and (
                            created_inf_obs["flags"] & S01_FLAG_INFERENCE_OK
                        )
                        == expected_inf_flag
                        and created_inf_obs["targets"]
                        == step["reply_targets"]
                        and created_inf_obs["inference_tick"]
                        > created_inf_obs["capture_tick"],
                        "{} created inference metadata mismatch: {}".format(
                            name, created_inf_obs
                        ),
                    )
                check(
                    inference_rec["event_status"]
                    == (1 if step["failed"] else 0),
                    "{} created inference event status".format(name),
                )
                if len(capture_records) == 1:
                    check(
                        inference_rec["_index"]
                        > capture_records[0]["_index"],
                        "{} created inference order".format(name),
                    )
        else:
            stray_captures = [
                record
                for record in find_ops(card_events, "capture")
                if record["op"] == op
            ]
            stray_inferences = [
                record
                for record in find_ops(card_events, "inference")
                if record["op"] == op and record["seq"] != S01_CACHE_FRAME_SEQ
            ]
            check(
                not stray_captures,
                "{} unexpected capture event for mode".format(name),
            )
            check(
                not stray_inferences,
                "{} unexpected non-cache inference event".format(name),
            )

        expected_rejects = s01_expected_rejects(step)
        actual_rejects = {}
        reject_records = [
            record
            for record in find_ops(card_events, "reject")
            if record["op"] == op
        ]
        for reject_rec in reject_records:
            reason_name = S01_REJECT_NAMES.get(reject_rec["event_status"])
            reject_obs = decode_s01_observation(
                bytes.fromhex(reject_rec["data_hex"])
            )
            check(
                reason_name is not None,
                "{} unknown reject reason {}".format(
                    name, reject_rec["event_status"]
                ),
            )
            check(
                reject_obs is not None,
                "{} reject observation decode failed".format(name),
            )
            check(
                reject_rec["_index"] > trigger_rec["_index"]
                and reject_rec["_index"] > model_rec["_index"]
                and reject_rec["_index"] < select_rec["_index"],
                "{} reject event order".format(name),
            )
            if reject_obs is not None:
                actual_rejects[reject_obs["frame_seq"]] = reason_name
                check(
                    reject_rec["seq"] == reject_obs["frame_seq"],
                    "{} reject record seq mismatch".format(name),
                )
                if reject_obs["frame_seq"] == S01_CACHE_FRAME_SEQ:
                    check(
                        reject_obs["origin"] == S01_ORIGIN_CACHE
                        and reject_obs["artifact"] == S01_CACHE_ARTIFACT
                        and reject_obs["capture_tick"]
                        == S01_CACHE_CAPTURE_TICK
                        and reject_obs["trigger_marker"] == 0
                        and reject_obs["targets"] == [S01_CACHE_TARGET]
                        and (
                            reject_obs["flags"]
                            & (
                                S01_FLAG_VALID_HISTORY
                                | S01_FLAG_INFERENCE_OK
                            )
                        )
                        == (S01_FLAG_VALID_HISTORY | S01_FLAG_INFERENCE_OK)
                        and trigger_tick is not None
                        and reject_obs["inference_tick"] > trigger_tick,
                        "{} cache reject metadata mismatch: {}".format(
                            name, reject_obs
                        ),
                    )
                else:
                    check(
                        created is not None
                        and reject_obs["frame_seq"] == created
                        and reject_obs["inference_tick"]
                        > reject_obs["capture_tick"]
                        and (
                            reject_obs["flags"] & S01_FLAG_INFERENCE_OK
                        )
                        == (0 if step["failed"] else S01_FLAG_INFERENCE_OK),
                        "{} created reject metadata mismatch: {}".format(
                            name, reject_obs
                        ),
                    )
        check(
            actual_rejects == expected_rejects,
            "{} rejects {} != expected {}".format(
                name, actual_rejects, expected_rejects
            ),
        )

        select_obs = decode_s01_observation(
            bytes.fromhex(select_rec["data_hex"])
        )
        check(select_obs is not None, "{} select observation decode failed".format(name))
        check(
            select_rec["event_status"] == step["status"],
            "{} select status {} != {}".format(
                name, select_rec["event_status"], step["status"]
            ),
        )
        check(
            select_rec["op"] == op and select_rec["seq"] == step["obs"],
            "{} select record seq {} != {}".format(
                name, select_rec["seq"], step["obs"]
            ),
        )
        check(
            select_rec["_index"] > trigger_rec["_index"]
            and select_rec["_index"] > model_rec["_index"]
            and all(
                reject_rec["_index"] < select_rec["_index"]
                for reject_rec in reject_records
            ),
            "{} select event order".format(name),
        )
        selected_capture_tick = 0
        selected_marker = 0
        if select_obs is not None:
            check(
                select_obs["frame_seq"] == step["obs"],
                "{} selected frame {} != {}".format(
                    name, select_obs["frame_seq"], step["obs"]
                ),
            )
            if step["obs"] == 0:
                check(
                    select_obs["origin"] == 0
                    and select_obs["flags"] == 0
                    and select_obs["artifact"] == 0
                    and select_obs["capture_tick"] == 0
                    and select_obs["trigger_marker"] == 0
                    and select_obs["inference_tick"] == 0
                    and select_obs["targets"] == [],
                    "{} zero select observation mismatch: {}".format(
                        name, select_obs
                    ),
                )
            else:
                expected_origin = {
                    "CACHE": S01_ORIGIN_CACHE,
                    "STREAM": S01_ORIGIN_STREAM,
                    "TRIGGER": S01_ORIGIN_TRIGGER,
                }[step["origin"]]
                expected_history_flag = (
                    S01_FLAG_VALID_HISTORY if step["history"] else 0
                )
                selected_capture_tick = select_obs["capture_tick"]
                selected_marker = select_obs["trigger_marker"]
                check(
                    select_obs["origin"] == expected_origin
                    and (
                        select_obs["flags"] & S01_FLAG_VALID_HISTORY
                    )
                    == expected_history_flag
                    and (
                        select_obs["flags"] & S01_FLAG_INFERENCE_OK
                    )
                    == S01_FLAG_INFERENCE_OK
                    and select_obs["artifact"] == step["artifact"]
                    and select_obs["trigger_marker"] == step["marker"]
                    and select_obs["targets"] == step["reply_targets"],
                    "{} select metadata mismatch: {}".format(name, select_obs),
                )
                if step["history"]:
                    check(
                        trigger_tick is not None
                        and select_obs["capture_tick"]
                        == S01_CACHE_CAPTURE_TICK
                        and select_obs["capture_tick"] < trigger_tick
                        and select_obs["inference_tick"] > trigger_tick,
                        "{} history capture ticks mismatch: {}".format(
                            name, select_obs
                        ),
                    )
                else:
                    check(
                        trigger_tick is not None
                        and select_obs["capture_tick"] > trigger_tick
                        and select_obs["inference_tick"]
                        > select_obs["capture_tick"],
                        "{} new capture ticks mismatch: {}".format(
                            name, select_obs
                        ),
                    )

        reply_data = bytes.fromhex(reply_rec["data_hex"])
        reply_payload = decode_s01_reply(reply_data)
        check(reply_payload is not None, "{} reply payload decode failed".format(name))
        reply_frame = bytes.fromhex(reply_rec["frame_hex"])
        reply_event = decode_event_frame(reply_frame)
        check(
            reply_event is not None
            and reply_event["kind"] == KIND_REPLY
            and reply_event["status"] == step["status"]
            and reply_event["op"] == op
            and reply_event["instance"] == LOOP_INSTANCE
            and reply_event["run"] == LOOP_RUN
            and reply_event["source"] == LOOP_SOURCE
            and reply_event["seq"] == seq
            and reply_event["data"] == reply_data,
            "{} card reply frame mismatch".format(name),
        )
        check(
            reply_rec["status"] == 0
            and reply_rec["event_status"] == step["status"]
            and reply_rec["op"] == op
            and reply_rec["event_seq"] == seq,
            "{} card reply record mismatch".format(name),
        )
        recv_frame = bytes.fromhex(host_recv["frame_hex"])
        recv_event = decode_event_frame(recv_frame)
        check(
            host_recv["status"] == 0
            and host_recv["frame_hex"] == reply_rec["frame_hex"]
            and host_recv["data_hex"] == reply_rec["data_hex"]
            and host_recv["op"] == op
            and host_recv["event_seq"] == seq
            and host_recv["event_status"] == step["status"],
            "{} host recv mismatch".format(name),
        )
        check(
            recv_event is not None
            and recv_event["kind"] == KIND_REPLY
            and recv_event["status"] == step["status"]
            and recv_event["op"] == op
            and recv_event["seq"] == seq
            and recv_event["data"] == reply_data,
            "{} host recv frame mismatch".format(name),
        )
        if reply_payload is not None:
            check(
                reply_payload["ok"]
                == (1 if step["status"] == S01_STATUS_OK else 0)
                and reply_payload["policy"] == step["policy"]
                and reply_payload["flags"]
                == (
                    S01_FLAG_VALID_HISTORY if step["history"] else 0
                )
                and reply_payload["artifact"] == step["artifact"]
                and reply_payload["observation_seq"] == step["obs"]
                and trigger_tick is not None
                and reply_payload["trigger_tick"] == trigger_tick
                and reply_payload["capture_tick"] == selected_capture_tick
                and reply_payload["capture_marker"] == selected_marker
                and reply_payload["targets"] == step["reply_targets"],
                "{} reply payload mismatch: {}".format(name, reply_payload),
            )

        decision = decode_s01_decision(
            bytes.fromhex(host_decision["data_hex"])
        )
        check(decision is not None, "{} decision payload decode failed".format(name))
        check(
            host_decision["status"] == 0
            and host_decision["event_status"] == step["status"]
            and host_decision["op"] == op
            and host_decision["event_seq"] == seq,
            "{} host decision record mismatch".format(name),
        )
        expected_current_artifact = (
            step["switch_after"]
            if step["switch_after"] is not None
            else step["artifact"]
        )
        if decision is not None:
            check(
                decision["adopt"] == (1 if step["adopt"] else 0)
                and S01_DECISION_REASON_NAMES.get(decision["reason"])
                == step["reason"]
                and decision["policy"] == step["policy"]
                and decision["request_op"] == op
                and decision["reply_op"] == op
                and decision["request_artifact"] == step["artifact"]
                and decision["current_artifact"] == expected_current_artifact
                and decision["reply_artifact"] == step["artifact"]
                and decision["obs_seq"] == step["obs"]
                and trigger_tick is not None
                and decision["trigger_tick"] == trigger_tick
                and decision["capture_tick"] == selected_capture_tick
                and decision["capture_marker"] == selected_marker
                and decision["targets"] == step["pose_targets"],
                "{} decision mismatch: {}".format(name, decision),
            )
        check(
            host_decision["_index"] > host_recv["_index"],
            "{} decision not logged after recv".format(name),
        )

        artifact_matches = [
            record for record in host_artifacts if record["op"] == op
        ]
        if step["switch_after"] is not None:
            check(
                len(artifact_matches) == 2,
                "{} artifact event count {} != 2".format(
                    name, len(artifact_matches)
                ),
            )
            if len(artifact_matches) == 2:
                first_switch = decode_s01_artifact(
                    bytes.fromhex(artifact_matches[0]["data_hex"])
                )
                second_switch = decode_s01_artifact(
                    bytes.fromhex(artifact_matches[1]["data_hex"])
                )
                check(
                    first_switch == (1, 2) and second_switch == (2, 3),
                    "{} artifact switch values {} / {} != (1, 2) / (2, 3)".format(
                        name, first_switch, second_switch
                    ),
                )
                check(
                    artifact_matches[0]["_index"] < host_send["_index"]
                    and artifact_matches[1]["_index"]
                    > host_recv["_index"]
                    and artifact_matches[1]["_index"]
                    < host_decision["_index"],
                    "{} artifact switch event order".format(name),
                )
        else:
            check(
                not artifact_matches,
                "{} unexpected artifact switch event".format(name),
            )

        results[name] = {
            "op": op,
            "targets": None if decision is None else decision["targets"],
            "ok": bool(decision["adopt"]) if decision is not None else False,
            "status": S01_STATUS_NAMES.get(
                host_decision["event_status"], "UNKNOWN"
            ),
            "reason": (
                S01_DECISION_REASON_NAMES.get(decision["reason"], "UNKNOWN")
                if decision is not None
                else "UNKNOWN"
            ),
            "adopt": (
                bool(decision["adopt"]) if decision is not None else False
            ),
            "obs": None if decision is None else decision["obs_seq"],
            "call_status": host_decision["status"],
            "reply_targets": (
                reply_payload["targets"]
                if reply_payload is not None
                else None
            ),
        }
        observed[name] = {
            "trigger_tick": trigger_tick,
            "cache_inference_tick": cache_inference_tick,
            "selected_capture_tick": selected_capture_tick,
            "selected_marker": selected_marker,
        }
        step_lines.append(
            "CASE T019.Step seq={} name={} op=0x{:x} status={} adopt={} "
            "targets={} obs={} trigger_tick={} cache_inference_tick={} "
            "capture_tick={}".format(
                seq,
                name,
                op,
                results[name]["status"],
                str(results[name]["adopt"]).lower(),
                results[name]["targets"],
                results[name]["obs"],
                trigger_tick,
                cache_inference_tick,
                selected_capture_tick,
            )
        )

    a = results.get("A")
    b = results.get("B")
    stale_only = results.get("stale_only")
    if a is None or b is None or stale_only is None:
        failures.append("missing key A/B/stale_only decision results")
    else:
        check(
            a["op"] != b["op"] and b["targets"] == [] and b["ok"],
            "Locate.Trigger assertion a.op != b.op and b.targets == [] "
            "and b.ok failed: a={} b={}".format(a, b),
        )
        check(
            stale_only["status"] == "UNAVAILABLE",
            "Locate.Trigger assertion stale_only.status == UNAVAILABLE "
            "failed: got {} ({})".format(
                stale_only["status"], stale_only
            ),
        )
        check(
            a["ok"]
            and a["status"] == "OK"
            and a["targets"] == [201, 202]
            and a["obs"] == 82,
            "A result mismatch: {}".format(a),
        )
        check(
            b["ok"]
            and b["status"] == "OK"
            and b["targets"] == []
            and b["obs"] == 83,
            "B result mismatch: {}".format(b),
        )

    if failures:
        for item in failures:
            print("FAIL: T019 {}".format(item))
        return False

    for line in step_lines:
        print(line)

    a = results["A"]
    b = results["B"]
    stale_only = results["stale_only"]
    model_result = results["model_not_ready"]
    infer_result = results["inference_failed"]
    none_result = results["no_qualified"]
    history_result = results["history_candidate"]
    switch_result = results["artifact_switch"]
    a_obs = observed["A"]
    stale_obs = observed["stale_only"]
    history_obs = observed["history_candidate"]
    b_obs = observed["B"]
    print(
        "CASE T019.Locate.Trigger: a_op=0x{:x} b_op=0x{:x} a_targets={} "
        "b_targets={} b_ok={} stale_only_status={} stale_only_ok={} "
        "a_obs={} b_obs={}".format(
            a["op"],
            b["op"],
            a["targets"],
            b["targets"],
            str(b["ok"]).lower(),
            stale_only["status"],
            str(stale_only["ok"]).lower(),
            a["obs"],
            b["obs"],
        )
    )
    print(
        "CASE T019.Injections: cache_only={} stream_qualified={}(not {}) "
        "trigger_new={}(marker=0x{:x}) no_qualified={}".format(
            stale_only["status"],
            a["obs"],
            S01_CACHE_FRAME_SEQ,
            b["obs"],
            b_obs["selected_marker"],
            none_result["status"],
        )
    )
    print(
        "CASE T019.CaptureTime: shared_card_clock=true cache_frame={} "
        "cache_capture_tick={} a_trigger_tick={} "
        "a_cache_inference_tick={} a_selected_capture_tick={} "
        "stale_trigger_tick={} stale_cache_inference_tick={}".format(
            S01_CACHE_FRAME_SEQ,
            S01_CACHE_CAPTURE_TICK,
            a_obs["trigger_tick"],
            a_obs["cache_inference_tick"],
            a_obs["selected_capture_tick"],
            stale_obs["trigger_tick"],
            stale_obs["cache_inference_tick"],
        )
    )
    print(
        "CASE T019.Artifact: request_artifact=2 switch_after=3 "
        "reply_artifact=2 adopted={} pose_targets={} call_status={}".format(
            str(switch_result["adopt"]).lower(),
            switch_result["targets"],
            switch_result["call_status"],
        )
    )
    print(
        "CASE T019.ModelFailure: model_not_ready={} adopted={} pose={}; "
        "inference_failed={} adopted={} pose={}".format(
            model_result["status"],
            str(model_result["adopt"]).lower(),
            model_result["targets"],
            infer_result["status"],
            str(infer_result["adopt"]).lower(),
            infer_result["targets"],
        )
    )
    print(
        "CASE T019.BusinessRejectCallStatus: stale_only={} "
        "no_qualified={} model_not_ready={} inference_failed={}".format(
            stale_only["call_status"],
            none_result["call_status"],
            model_result["call_status"],
            infer_result["call_status"],
        )
    )
    print(
        "CASE T019.V23Candidate: policy=ALLOW_HISTORY cache_obs={} "
        "capture_tick={} trigger_tick={} targets={} adopted={} "
        "valid_for_history=true candidate_only=true status=pending".format(
            history_result["obs"],
            history_obs["selected_capture_tick"],
            history_obs["trigger_tick"],
            history_result["targets"],
            str(history_result["ok"]).lower(),
        )
    )
    print("CASE T019.Events: host={} card={}".format(host_path, card_path))
    return True


def run_s01_pair(work_dir, bin_dir, case_name):
    """Spawn card then host, run S01 locate fixture and verify records."""
    card_bin = bin_dir / "ibcs_scenario_card"
    host_bin = bin_dir / "ibcs_scenario_host"
    for path in (card_bin, host_bin):
        if not (path.is_file() and os.access(str(path), os.X_OK)):
            print("FAIL: scenario executable missing or not executable: {}".format(path))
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
    del valid_request
    write_s01_profile(profile_path, vectors)

    ports, port_attempts = allocate_distinct_ports()
    endpoints = ["tcp://127.0.0.1:{}".format(port) for port in ports]
    if len(set(endpoints)) != PORT_COUNT:
        print("FAIL: scenario endpoints are not distinct")
        return False
    ctrl_endpoint, job_endpoint, result_endpoint = endpoints
    print(
        "CASE T019.Ports: ctrl={} job={} result={} attempts={}".format(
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
            "CASE T019.Processes: card_pid={} card_exit={} host_pid={} "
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
        return verify_s01_events(
            host_events,
            card_events,
            vectors,
            expected_verdicts,
            host_events_path,
            card_events_path,
        )
    finally:
        terminate_process(host_proc)
        terminate_process(card_proc)
        for handle in card_files + host_files:
            try:
                handle.close()
            except OSError:
                pass


def run_pair(work_dir, bin_dir, case_name):
    """Dispatch one scenario case to its two-process driver."""
    if case_name == "S01":
        return run_s01_pair(work_dir, bin_dir, case_name)
    return run_loop_pair(work_dir, bin_dir, case_name)


def run_loop_pair(work_dir, bin_dir, case_name):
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
    task_label = S01_TASK if args.case == "S01" else "T018"
    if ok:
        if args.artifacts_dir is not None:
            print("CASE {}.Artifacts: dir={}".format(task_label, work_dir))
        print(
            "PASS: {} case={} pair completed and verified".format(
                task_label, args.case
            )
        )
        return 0
    print(
        "FAIL: {} case={} pair verification failed".format(
            task_label, args.case
        )
    )
    return 1


if __name__ == "__main__":
    sys.exit(main())
