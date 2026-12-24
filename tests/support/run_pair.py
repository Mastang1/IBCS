#!/usr/bin/env python3
"""T018/T019/T020/T021/T022/T023/T024/T025 场景两进程驱动：创建负载文件、启动卡端与主控并核对事件。

用法：
  python3 tests/support/run_pair.py --bin-dir BUILD --case loop
  python3 tests/support/run_pair.py --bin-dir BUILD --case S01
  python3 tests/support/run_pair.py --bin-dir BUILD --case S02
  python3 tests/support/run_pair.py --bin-dir BUILD --case S03
  python3 tests/support/run_pair.py --bin-dir BUILD --case S04
  python3 tests/support/run_pair.py --bin-dir BUILD --case S05
  python3 tests/support/run_pair.py --bin-dir BUILD --case S06
  python3 tests/support/run_pair.py --bin-dir BUILD --case S03 --case S06
  python3 tests/support/run_pair.py --bin-dir BUILD --case S02 --case S05
  python3 tests/support/run_pair.py --bin-dir BUILD --case S07
  python3 tests/support/run_pair.py --bin-dir BUILD --case S08
  python3 tests/support/run_pair.py --bin-dir BUILD --consumer-bin CONSUMER \
      --consumer-lang c11 --case local --case S01 --case S02 --case S03 \
      --case S04 [--card-ld-library-path PATH]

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
- S03 启停、查询和未决操作：立即成功、先受理再生效、未就绪拒绝、停止中、
  先受理待生效时空闲采样与执行后回包超时；服务观测与未决操作分开保存，
  冲突命令本地受阻，旧批次观测不进入下一批次。
- S04 主控供数往返：完整反转 41 00 FF 42 -> 42 FF 00 41，核对长度与 op 关联；
  覆盖空段按约定拒绝、等长容量、少 1 哨兵不变、本地 M+1 超限不计算、非法头/
  长度/维度相乘溢出与上限、服务端接收区不足通用拒绝、合法请求后不同长度
  向量不复用旧响应，以及逆序循环到目标长度的非等长主控独立重算。
- S07 双配置慢消费与背压：同批次 1 至 5 后升级负载直到出现发送超时背压证据，
  默认策略按有限批次择新并记录缺口/覆盖，顺序策略不跳过、暂停上游并经 CTRL
  回复显式反馈过载；并行 CTRL 查询核对 rpc_missing == 0，记录等待、延迟与内存。
- S06 时序子例：复用 T016 双连接延迟逻辑（延迟请求到达、旧连接断开后延迟
  回复），记录提交/到达/执行/回复/重建次序，旧回复不串入 B，空闲采样不消除
  未决状态且不自动重发；夹具仅用于故障实验，不作直连证据。
- S08 重启隔离：驱动分别运行 X 执行后回复前退出与无控制操作静默退出两种情形，
  用新实例代号 Y 重启卡端并强制复用 run 7 与 seq 7；核对重启、发现、恢复三
  时刻及发现前窗口单列，恢复前拒绝采信、Y 未就绪先拒绝、核验新实例/归属/批次
  后采信，注入旧 X/7 不得与 Y/7 混用；断言 accepted_after_recovery 全为 Y 且
  replay_count == 0。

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
CTRL_PAYLOAD_BYTES = 12
CTRL_REPLY_BYTES = 48
CTRL_DECISION_BYTES = 104
CTRL_SERVICE_BYTES = 56
CTRL_INSTANCE = LOOP_INSTANCE
CTRL_SOURCE = LOOP_SOURCE
CTRL_OP_START = 0x53544152
CTRL_OP_QUERY = 0x51554552
CTRL_OP_STOP = 0x53544F50
CTRL_ACTION_START = 1
CTRL_ACTION_QUERY = 2
CTRL_ACTION_STOP = 3
CTRL_ACTION_OPS = {
    CTRL_ACTION_START: CTRL_OP_START,
    CTRL_ACTION_QUERY: CTRL_OP_QUERY,
    CTRL_ACTION_STOP: CTRL_OP_STOP,
}
CTRL_ACTION_NAMES = {
    CTRL_ACTION_START: "START",
    CTRL_ACTION_QUERY: "QUERY",
    CTRL_ACTION_STOP: "STOP",
}
CTRL_MODE_START_IMMEDIATE = 0
CTRL_MODE_START_ASYNC = 1
CTRL_MODE_START_REJECT = 2
CTRL_MODE_START_EXEC_TIMEOUT = 3
CTRL_MODE_START_DEFER_ACCEPTED = 4
CTRL_MODE_QUERY_NORMAL = 0
CTRL_MODE_QUERY_ACTIVATE = 1
CTRL_MODE_QUERY_STOPPING = 2
CTRL_MODE_QUERY_STOP_DONE = 3
CTRL_MODE_QUERY_IDLE_SAMPLE = 4
CTRL_MODE_QUERY_STALE_OBS = 5
CTRL_MODE_STOP_IMMEDIATE = 0
CTRL_MODE_STOP_NONPREEMPTIVE = 1
CTRL_RESULT_OK = 0
CTRL_RESULT_ACCEPTED = 1
CTRL_RESULT_REJECTED = 2
CTRL_RESULT_NONE = 0xFF
CTRL_STATE_UNKNOWN = 0
CTRL_STATE_IDLE = 1
CTRL_STATE_STARTING = 2
CTRL_STATE_RUNNING = 3
CTRL_STATE_STOPPING = 4
CTRL_STATE_NAMES = {
    CTRL_STATE_UNKNOWN: "UNKNOWN",
    CTRL_STATE_IDLE: "IDLE",
    CTRL_STATE_STARTING: "STARTING",
    CTRL_STATE_RUNNING: "RUNNING",
    CTRL_STATE_STOPPING: "STOPPING",
}
CTRL_RESULT_NAMES = {
    CTRL_RESULT_OK: "OK",
    CTRL_RESULT_ACCEPTED: "ACCEPTED",
    CTRL_RESULT_REJECTED: "REJECTED",
    CTRL_RESULT_NONE: "NONE",
}
CTRL_OBS_NONE = 0
CTRL_OBS_ACCEPTED = 1
CTRL_OBS_REJECTED = 2
CTRL_OBS_REASON_NONE = 0
CTRL_OBS_REASON_OLD_BATCH = 1
CTRL_OBS_REASON_RUN_MISMATCH = 2
CTRL_OBS_REASON_NO_ACTIVE_RUN = 3
CTRL_OBS_REASON_REPLY_MISMATCH = 4
CTRL_OBS_REASON_DECODE_FAIL = 5
CTRL_DECISION_REASON_OK = 0
CTRL_DECISION_REASON_ACCEPTED = 1
CTRL_DECISION_REASON_REJECTED = 2
CTRL_DECISION_REASON_TIMEOUT_UNKNOWN = 3
CTRL_DECISION_REASON_BLOCKED_CONFLICT = 4
CTRL_DECISION_REASON_REPLY_MISMATCH = 5
CTRL_DECISION_REASON_CALL_FAILED = 6
CTRL_DECISION_REASON_DECODE_FAIL = 7
CTRL_DECISION_REASON_OBSERVATION_REJECTED = 8
CTRL_DECISION_REASON_RESOLVED = 9
CTRL_FLAG_PENDING_START = 1
CTRL_FLAG_PENDING_STOP = 2
CTRL_S03_STEP_COUNT = 29
CTRL_S03_WIRE_COUNT = 26
CTRL_S06_STEP_COUNT = 10
CTRL_S06_WIRE_COUNT = 9
CTRL_S06_RUN_REQUEST = 7
CTRL_S06_RUN_REPLY = 8
CTRL_IO_TIMEOUT_MS = 5000
CTRL_SHORT_TIMEOUT_MS = 120
CTRL_S06_TIMEOUT_MS = 500
CTRL_S06_OBS_REQUEST_BASE = 700
CTRL_S06_OBS_REPLY_BASE = 800
RESULT_KIND_OBSERVATION = 0x41
RESULT_KIND_DECISION = 0x42
RESULT_KIND_SUMMARY = 0x43
RESULT_INSTANCE = LOOP_INSTANCE
RESULT_SOURCE = 1
RESULT_WRONG_SOURCE = 2
RESULT_OP_RESULT = 0x5245534C
RESULT_OP_START = 0x53544152
RESULT_OP_QUERY = 0x51554552
RESULT_OP_STOP = 0x53544F50
RESULT_ACTION_START = 1
RESULT_ACTION_QUERY = 2
RESULT_ACTION_STOP = 3
RESULT_ACTION_OPS = {
    RESULT_ACTION_START: RESULT_OP_START,
    RESULT_ACTION_QUERY: RESULT_OP_QUERY,
    RESULT_ACTION_STOP: RESULT_OP_STOP,
}
RESULT_REPLY_OK = 0
RESULT_REPLY_REJECTED = 1
RESULT_STATE_IDLE = 1
RESULT_STATE_RUNNING = 2
RESULT_STATUS_OK = 0
RESULT_STATUS_FAILED = 1
RESULT_OBS_HEADER_BYTES = 8
RESULT_MAX_TARGETS = 4
RESULT_CONTROL_REQUEST_BYTES = 12
RESULT_CONTROL_REPLY_BYTES = 40
RESULT_QUERY_RECORD_BYTES = 64
RESULT_SUMMARY_BYTES = 168
RESULT_SUMMARY_NAMES = (
    "adoptedTotal",
    "batch1Adopted",
    "batch1EmptyAdopted",
    "failureRejected",
    "staleRejected",
    "preStartRejected",
    "sourceRejected",
    "seqRejected",
    "staleDeliveries",
    "observerADeliveries",
    "observerBDeliveries",
    "timeoutEvents",
    "batch2Adopted",
    "batch2StaleRejected",
    "revokes",
    "controlRequests",
    "queriesTotal",
    "queriesDuringClose",
    "resultOpens",
    "resultCloses",
)
RESULT_RUN_EARLY = 4
RESULT_RUN_ONE = 5
RESULT_RUN_TWO = 6
RESULT_EARLY_SEQ = 99
RESULT_BATCH1_SEQ0 = 100
RESULT_FAILURE_SEQ = 104
RESULT_SOURCE_SEQ = 105
RESULT_STALE_ONE_SEQ = 106
RESULT_STALE_TWO_SEQ = 107
RESULT_BATCH2_SEQ0 = 200
RESULT_EARLY_TARGET = 71
RESULT_WRONG_SOURCE_TARGET = 9
RESULT_STALE_ONE_TARGET = 8
RESULT_STALE_TWO_TARGET = 7
RESULT_S05_BATCH1_FRAMES = 10
RESULT_S05_BATCH1_SEQ0 = 100
RESULT_S05_STALE_SEQ = 900
RESULT_S05_STALE_TARGET = 99
RESULT_S05_BATCH2_SEQ0 = 200
RESULT_S05_COUNTS = [2, 0, 1, 0, 3, 0, 2, 0, 1, 0]
RESULT_S05_TARGET_BASE = 1000
RESULT_S05_TARGET_STEP = 10
RESULT_S02_CONTROL_REQUESTS = 4
RESULT_S05_CLOSE_QUERIES = 3
S07_TASK = "T023"
S07_POLICY_LATEST = 1
S07_POLICY_SEQUENTIAL = 0
S07_RUN = 1
S07_INITIAL_OBSERVATIONS = 5
S07_TOTAL_OBSERVATIONS = 25
S07_DRAIN_BATCH = 4
S07_TARGET_BASE = 1000
S07_META_BYTES = 16
S07_CONTROL_REPLY_BYTES = 112
S07_QUERY_RECORD_BYTES = S07_CONTROL_REPLY_BYTES + 24
S07_REPLY_FIELDS = (
    "command_id",
    "instance",
    "run",
    "query_counter",
    "backpressure_hits",
    "overload_count",
    "upstream_paused_count",
    "overwrite_count",
    "retry_count",
    "generated_count",
    "sent_count",
    "last_sent_seq",
    "peak_rss_kib",
)
BINARY_TASK = "T022"
S08_TASK = "T024"
S08_INSTANCE_X = 0x58303031
S08_INSTANCE_Y = 0x59303032
S08_INSTANCE_LABELS = {S08_INSTANCE_X: "X", S08_INSTANCE_Y: "Y"}
S08_RUN = 7
S08_REUSED_SEQ = 7
S08_COMMAND_ID = 70
S08_OWNER = 70
S08_FIRST_QUERY_ID = 71
S08_CLOSE_PROTOCOL = -7  # Executed START with no callback reply.
S08_MODE_EXEC_EXIT = 10
S08_MODE_SILENT = 11
S08_STATE_UNKNOWN = 0
S08_STATE_IDLE = 1
S08_STATE_STARTING = 2
S08_STATE_RUNNING = 3
S08_STATE_STOPPING = 4
S08_STATE_NOT_READY = 5
S08_STATE_NAMES = {
    S08_STATE_UNKNOWN: "UNKNOWN",
    S08_STATE_IDLE: "IDLE",
    S08_STATE_STARTING: "STARTING",
    S08_STATE_RUNNING: "RUNNING",
    S08_STATE_STOPPING: "STOPPING",
    S08_STATE_NOT_READY: "NOT_READY",
}
S08_ACTION_START = 1
S08_ACTION_QUERY = 2
S08_ACTION_OPS = {
    S08_ACTION_START: 0x53544152,
    S08_ACTION_QUERY: 0x51554552,
}
S08_RESULT_OK = 0
S08_RESULT_ACCEPTED = 1
S08_RESULT_REJECTED = 2
S08_REQUEST_BYTES = 12
S08_REPLY_BYTES = 48
S08_RECORD_BYTES = 72
S08_SUMMARY_FIELDS = 18
S08_SUMMARY_BYTES = 8 + (8 * S08_SUMMARY_FIELDS)
S08_MAX_REPLY_FRAME_BYTES = HEADER_BYTES + S08_REPLY_BYTES
S08_MAX_OBS_FRAME_BYTES = HEADER_BYTES + 16
S08_EXEC_COUNT = 6
S08_SILENT_COUNT = 3
S08_EXEC_QUERIES = 5
S08_SILENT_QUERIES = 2
S08_X_TARGET_BASE = 7000
S08_Y_TARGET_BASE = 8000
S08_PRIOR_SEQ_A = 5
S08_PRIOR_SEQ_B = 6
S08_NEXT_SEQ = 8
S08_WINDOW_NONE = 0
S08_WINDOW_PRE_DISCOVERY = 1
S08_WINDOW_POST_DISCOVERY = 2
S08_WINDOW_POST_RECOVERY = 3
S08_WINDOW_NAMES = {
    S08_WINDOW_NONE: "NONE",
    S08_WINDOW_PRE_DISCOVERY: "PRE_DISCOVERY",
    S08_WINDOW_POST_DISCOVERY: "POST_DISCOVERY_PRE_RECOVERY",
    S08_WINDOW_POST_RECOVERY: "POST_RECOVERY",
}
S08_OBS_ACCEPTED = 0
S08_OBS_REJECT_DECODE = 1
S08_OBS_REJECT_OLD_INSTANCE = 2
S08_OBS_REJECT_UNVERIFIED_INSTANCE = 3
S08_OBS_REJECT_NOT_READY = 4
S08_OBS_REJECT_NOT_RECOVERED = 5
S08_OBS_REJECT_RUN_MISMATCH = 6
S08_OBS_REJECT_SOURCE_MISMATCH = 7
S08_OBS_REJECT_SEQ = 8
S08_OBS_REJECT_NO_ACTIVE = 9
S08_OBS_REJECT_FAILURE = 10
S08_OBS_REJECT_INSTANCE = 11
S08_OUTCOME_NAMES = {
    S08_OBS_ACCEPTED: "ACCEPTED",
    S08_OBS_REJECT_DECODE: "REJECT_DECODE",
    S08_OBS_REJECT_OLD_INSTANCE: "REJECT_OLD_INSTANCE",
    S08_OBS_REJECT_UNVERIFIED_INSTANCE: "REJECT_UNVERIFIED_INSTANCE",
    S08_OBS_REJECT_NOT_READY: "REJECT_NOT_READY",
    S08_OBS_REJECT_NOT_RECOVERED: "REJECT_NOT_RECOVERED",
    S08_OBS_REJECT_RUN_MISMATCH: "REJECT_RUN_MISMATCH",
    S08_OBS_REJECT_SOURCE_MISMATCH: "REJECT_SOURCE_MISMATCH",
    S08_OBS_REJECT_SEQ: "REJECT_SEQ",
    S08_OBS_REJECT_NO_ACTIVE: "REJECT_NO_ACTIVE",
    S08_OBS_REJECT_FAILURE: "REJECT_FAILURE",
    S08_OBS_REJECT_INSTANCE: "REJECT_INSTANCE",
}
S08_DISCOVER_NONE = 0
S08_DISCOVER_START_TIMEOUT = 1
S08_DISCOVER_NEW_INSTANCE = 2
S08_DISCOVER_NAMES = {
    S08_DISCOVER_NONE: "NONE",
    S08_DISCOVER_START_TIMEOUT: "START_TIMEOUT",
    S08_DISCOVER_NEW_INSTANCE: "NEW_INSTANCE",
}
S08_QUERY_VERIFIED = 0
S08_QUERY_NOT_READY = 1
S08_QUERY_IDLE_UNKNOWN = 2
S08_QUERY_INSTANCE_MISMATCH = 3
S08_QUERY_BATCH_MISMATCH = 4
S08_QUERY_OWNER_MISMATCH = 5
S08_QUERY_RESULT_ERROR = 6
S08_QUERY_TIMEOUT = 7
S08_QUERY_REPLY_MISMATCH = 8
S08_QUERY_OUTCOME_NAMES = {
    S08_QUERY_VERIFIED: "VERIFIED",
    S08_QUERY_NOT_READY: "NOT_READY",
    S08_QUERY_IDLE_UNKNOWN: "IDLE_UNKNOWN",
    S08_QUERY_INSTANCE_MISMATCH: "INSTANCE_MISMATCH",
    S08_QUERY_BATCH_MISMATCH: "BATCH_MISMATCH",
    S08_QUERY_OWNER_MISMATCH: "OWNER_MISMATCH",
    S08_QUERY_RESULT_ERROR: "RESULT_ERROR",
    S08_QUERY_TIMEOUT: "QUERY_TIMEOUT",
    S08_QUERY_REPLY_MISMATCH: "REPLY_MISMATCH",
}
S08_GUARD_AUTO_START_BLOCKED = 1
S08_FLAG_ACCEPTED = 1
S08_FLAG_OLD_UNKNOWN = 2
S08_FLAG_NEW_INSTANCE = 4
S08_FLAG_REUSED_SEQ = 8
S08_SUMMARY_NAMES = (
    "accepted_pre_discovery",
    "accepted_post_discovery_pre_recovery",
    "accepted_post_recovery",
    "rejected_total",
    "rejected_old_instance",
    "rejected_pre_recovery",
    "query_attempts",
    "query_timeouts",
    "replay_count",
    "auto_start_count",
    "conflict_attempts",
    "old_operation_unknown",
    "recovered",
    "discovery_count",
    "recovered_instance",
    "recovered_run",
    "recovered_owner",
    "rejected_post_recovery",
)


class S08AcceptedEntry:
    """Accepted observation view mapping integer instance codes to labels."""

    def __init__(self, record, decoded, label, window):
        self.instance = label
        self.run = decoded["run"]
        self.seq = decoded["seq"]
        self.target = decoded["target"]
        self.source = decoded["source"]
        self.window = window
        self.time_ns = record["time_ns"]
        self.record = record
        self.decoded = decoded
BINARY_META_BYTES = 16
BINARY_META_VERSION = 1
BINARY_OP_REVERSE = 0x42524556
BINARY_OP_CYCLIC = 0x42435943
BINARY_OP_UNKNOWN = 0x42444144
BINARY_STATUS_OK = 0
BINARY_STATUS_REJECTED = 1
BINARY_STATUS_GENERIC_REJECT = 2
BINARY_RUN = 1
BINARY_KIND_REQUEST = 1
BINARY_KIND_REPLY = 2
BINARY_KIND_REJECT = 0x51
BINARY_KIND_EXECUTE = 0x52
BINARY_KIND_DECISION = 0x53
BINARY_REJECT_HEADER_TOO_SHORT = 1
BINARY_REJECT_LENGTH_INVALID = 2
BINARY_REJECT_HEADER_FIELDS = 3
BINARY_REJECT_EMPTY_INPUT = 4
BINARY_REJECT_META_INVALID = 5
BINARY_REJECT_ZERO_DIM = 6
BINARY_REJECT_DIM_OVERFLOW = 7
BINARY_REJECT_DIM_TOO_LARGE = 8
BINARY_REJECT_UNKNOWN_OP = 9
BINARY_REJECT_RECV_TOO_SMALL = 10
BINARY_DECISION_OK = 0
BINARY_DECISION_REJECTED = 1
BINARY_DECISION_GENERIC_REJECT = 2
BINARY_DECISION_REPLY_TOO_SMALL = 3
BINARY_DECISION_LOCAL_LIMIT = 4
BINARY_DECISION_MISMATCH = 5
BINARY_CANONICAL_INPUT = bytes.fromhex("4100ff42")
BINARY_MAX_SCRIPT_OUTPUT_BYTES = 10
BINARY_WIRE_COUNT = 19
BINARY_DEFAULT_MAX_MESSAGE_BYTES = 4 * 1024 * 1024


def ctrl_step(
    seq,
    action,
    mode,
    wire=True,
    new_run=0,
    result=CTRL_RESULT_OK,
    state=CTRL_STATE_IDLE,
    run=0,
    obs_run=0,
    obs_seq=0,
    timeout=CTRL_IO_TIMEOUT_MS,
):
    """Build one S03 expected control fixture step description."""
    return {
        "seq": seq,
        "action": action,
        "mode": mode,
        "wire": wire,
        "new_run": new_run,
        "result": result,
        "state": state,
        "run": run,
        "obs_run": obs_run,
        "obs_seq": obs_seq,
        "timeout": timeout,
    }


CTRL_S03_STEPS = [
    ctrl_step(0, CTRL_ACTION_QUERY, CTRL_MODE_QUERY_NORMAL),
    ctrl_step(
        1,
        CTRL_ACTION_START,
        CTRL_MODE_START_IMMEDIATE,
        new_run=1,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_RUNNING,
        run=1,
        obs_run=1,
        obs_seq=101,
    ),
    ctrl_step(
        2,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_NORMAL,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_RUNNING,
        run=1,
        obs_run=1,
        obs_seq=102,
    ),
    ctrl_step(
        3,
        CTRL_ACTION_STOP,
        CTRL_MODE_STOP_IMMEDIATE,
    ),
    ctrl_step(4, CTRL_ACTION_QUERY, CTRL_MODE_QUERY_NORMAL),
    ctrl_step(
        5,
        CTRL_ACTION_START,
        CTRL_MODE_START_ASYNC,
        new_run=7,
        result=CTRL_RESULT_ACCEPTED,
        state=CTRL_STATE_STARTING,
        run=7,
    ),
    ctrl_step(
        6,
        CTRL_ACTION_START,
        CTRL_MODE_START_IMMEDIATE,
        wire=False,
        result=CTRL_RESULT_REJECTED,
    ),
    ctrl_step(
        7,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_ACTIVATE,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_RUNNING,
        run=7,
        obs_run=7,
        obs_seq=701,
    ),
    ctrl_step(
        8,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_NORMAL,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_RUNNING,
        run=7,
        obs_run=7,
        obs_seq=702,
    ),
    ctrl_step(
        9,
        CTRL_ACTION_STOP,
        CTRL_MODE_STOP_NONPREEMPTIVE,
        result=CTRL_RESULT_ACCEPTED,
        state=CTRL_STATE_STOPPING,
        run=7,
    ),
    ctrl_step(
        10,
        CTRL_ACTION_START,
        CTRL_MODE_START_IMMEDIATE,
        wire=False,
        result=CTRL_RESULT_REJECTED,
    ),
    ctrl_step(
        11,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_STOPPING,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_STOPPING,
        run=7,
        obs_run=7,
        obs_seq=703,
    ),
    ctrl_step(
        12,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_STOP_DONE,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_IDLE,
    ),
    ctrl_step(
        13,
        CTRL_ACTION_START,
        CTRL_MODE_START_IMMEDIATE,
        new_run=8,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_RUNNING,
        run=8,
        obs_run=8,
        obs_seq=801,
    ),
    ctrl_step(
        14,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_STALE_OBS,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_RUNNING,
        run=8,
        obs_run=7,
        obs_seq=704,
    ),
    ctrl_step(15, CTRL_ACTION_STOP, CTRL_MODE_STOP_IMMEDIATE),
    ctrl_step(16, CTRL_ACTION_QUERY, CTRL_MODE_QUERY_NORMAL),
    ctrl_step(
        17,
        CTRL_ACTION_START,
        CTRL_MODE_START_REJECT,
        result=CTRL_RESULT_REJECTED,
        state=CTRL_STATE_IDLE,
    ),
    ctrl_step(18, CTRL_ACTION_QUERY, CTRL_MODE_QUERY_NORMAL),
    ctrl_step(
        19,
        CTRL_ACTION_START,
        CTRL_MODE_START_DEFER_ACCEPTED,
        new_run=10,
        result=CTRL_RESULT_ACCEPTED,
        state=CTRL_STATE_STARTING,
        run=10,
    ),
    ctrl_step(
        20,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_IDLE_SAMPLE,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_IDLE,
    ),
    ctrl_step(
        21,
        CTRL_ACTION_START,
        CTRL_MODE_START_IMMEDIATE,
        wire=False,
        result=CTRL_RESULT_REJECTED,
    ),
    ctrl_step(
        22,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_NORMAL,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_RUNNING,
        run=10,
        obs_run=10,
        obs_seq=1001,
    ),
    ctrl_step(23, CTRL_ACTION_STOP, CTRL_MODE_STOP_IMMEDIATE),
    ctrl_step(24, CTRL_ACTION_QUERY, CTRL_MODE_QUERY_NORMAL),
    ctrl_step(
        25,
        CTRL_ACTION_START,
        CTRL_MODE_START_EXEC_TIMEOUT,
        new_run=9,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_RUNNING,
        run=9,
        obs_run=9,
        obs_seq=900,
        timeout=CTRL_SHORT_TIMEOUT_MS,
    ),
    ctrl_step(
        26,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_NORMAL,
        result=CTRL_RESULT_OK,
        state=CTRL_STATE_RUNNING,
        run=9,
        obs_run=9,
        obs_seq=901,
    ),
    ctrl_step(27, CTRL_ACTION_STOP, CTRL_MODE_STOP_IMMEDIATE),
    ctrl_step(28, CTRL_ACTION_QUERY, CTRL_MODE_QUERY_NORMAL),
]
CTRL_S06_STEPS = [
    ctrl_step(
        0,
        CTRL_ACTION_START,
        CTRL_MODE_START_IMMEDIATE,
        new_run=CTRL_S06_RUN_REQUEST,
        state=CTRL_STATE_RUNNING,
        run=CTRL_S06_RUN_REQUEST,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
    ctrl_step(
        1,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_NORMAL,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
    ctrl_step(
        2,
        CTRL_ACTION_START,
        CTRL_MODE_START_IMMEDIATE,
        wire=False,
        result=CTRL_RESULT_REJECTED,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
    ctrl_step(
        3,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_NORMAL,
        state=CTRL_STATE_RUNNING,
        run=CTRL_S06_RUN_REQUEST,
        obs_run=CTRL_S06_RUN_REQUEST,
        obs_seq=CTRL_S06_OBS_REQUEST_BASE + 2,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
    ctrl_step(
        4,
        CTRL_ACTION_STOP,
        CTRL_MODE_STOP_IMMEDIATE,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
    ctrl_step(
        5,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_NORMAL,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
    ctrl_step(
        6,
        CTRL_ACTION_START,
        CTRL_MODE_START_IMMEDIATE,
        new_run=CTRL_S06_RUN_REPLY,
        state=CTRL_STATE_RUNNING,
        run=CTRL_S06_RUN_REPLY,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
    ctrl_step(
        7,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_NORMAL,
        state=CTRL_STATE_RUNNING,
        run=CTRL_S06_RUN_REPLY,
        obs_run=CTRL_S06_RUN_REPLY,
        obs_seq=CTRL_S06_OBS_REPLY_BASE + 2,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
    ctrl_step(
        8,
        CTRL_ACTION_STOP,
        CTRL_MODE_STOP_IMMEDIATE,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
    ctrl_step(
        9,
        CTRL_ACTION_QUERY,
        CTRL_MODE_QUERY_NORMAL,
        timeout=CTRL_S06_TIMEOUT_MS,
    ),
]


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


def encode_ctrl_request(action, mode, command_id):
    """Serialize one S03/S06 control request business payload."""
    return struct.pack(">BBBBQ", 1, action, mode, 0, command_id)


def decode_ctrl_request(data):
    """Decode and validate one control request business payload."""
    if len(data) != CTRL_PAYLOAD_BYTES:
        return None
    version, action, mode, reserved, command_id = struct.unpack(
        ">BBBBQ", data
    )
    if version != 1 or reserved != 0 or action not in CTRL_ACTION_OPS:
        return None
    return {
        "action": action,
        "mode": mode,
        "command_id": command_id,
    }


def decode_ctrl_reply(data):
    """Decode and validate one control reply business payload."""
    if len(data) != CTRL_REPLY_BYTES:
        return None
    fields = struct.unpack(">BBBB5QI", data)
    (
        version,
        result,
        action,
        state,
        command_id,
        instance,
        run,
        observed_run,
        observed_seq,
        reserved,
    ) = fields
    if (
        version != 1
        or reserved != 0
        or result not in (
            CTRL_RESULT_OK,
            CTRL_RESULT_ACCEPTED,
            CTRL_RESULT_REJECTED,
        )
        or action not in CTRL_ACTION_OPS
        or state
        not in (
            CTRL_STATE_UNKNOWN,
            CTRL_STATE_IDLE,
            CTRL_STATE_STARTING,
            CTRL_STATE_RUNNING,
            CTRL_STATE_STOPPING,
        )
    ):
        return None
    return {
        "result": result,
        "action": action,
        "state": state,
        "command_id": command_id,
        "instance": instance,
        "run": run,
        "observed_run": observed_run,
        "observed_seq": observed_seq,
    }


def decode_ctrl_decision(data):
    """Decode one host control decision payload."""
    if len(data) != CTRL_DECISION_BYTES:
        return None
    header = struct.unpack(">12BI", data[:16])
    (
        version,
        accepted,
        running,
        pending_a,
        pending_stop,
        result_unknown,
        start_failure,
        service_state,
        obs_status,
        obs_reason,
        decision_result,
        decision_reason,
        reserved,
    ) = header
    if version != 1 or reserved != 0:
        return None
    values = struct.unpack(">11Q", data[16:])
    (
        command_id,
        service_instance,
        service_run,
        observed_run,
        observed_seq,
        adopted_run,
        adopted_seq,
        conflicting_starts,
        conflicting_start_attempts,
        blocked_commands,
        auto_retries,
    ) = values
    return {
        "accepted": bool(accepted),
        "running": bool(running),
        "pending_a": bool(pending_a),
        "pending_stop": bool(pending_stop),
        "result_unknown": bool(result_unknown),
        "start_failure": bool(start_failure),
        "service_state": service_state,
        "obs_status": obs_status,
        "obs_reason": obs_reason,
        "decision_result": decision_result,
        "decision_reason": decision_reason,
        "command_id": command_id,
        "service_instance": service_instance,
        "service_run": service_run,
        "observed_run": observed_run,
        "observed_seq": observed_seq,
        "adopted_run": adopted_run,
        "adopted_seq": adopted_seq,
        "conflicting_starts": conflicting_starts,
        "conflicting_start_attempts": conflicting_start_attempts,
        "blocked_commands": blocked_commands,
        "auto_retries": auto_retries,
    }


def decode_ctrl_service(data):
    """Decode one card true service state snapshot payload."""
    if len(data) != CTRL_SERVICE_BYTES:
        return None
    version, state, flags, reserved, command_id, instance, run, pending_run, request_count, start_count, tail = struct.unpack(
        ">BBBB6QI", data
    )
    if version != 1 or reserved != 0 or tail != 0:
        return None
    if state not in CTRL_STATE_NAMES:
        return None
    return {
        "state": state,
        "flags": flags,
        "command_id": command_id,
        "instance": instance,
        "run": run,
        "pending_run": pending_run,
        "request_count": request_count,
        "start_count": start_count,
    }


def write_control_profile(path, case_name, vectors):
    """Create the shared S03/S06 profile with template and vectors."""
    template = encode_ctrl_request(CTRL_ACTION_START, 0, 0)
    count = (
        CTRL_S03_WIRE_COUNT if case_name == "S03" else CTRL_S06_WIRE_COUNT
    )
    lines = [
        "case={}".format(case_name),
        "source={}".format(CTRL_SOURCE),
        "count={}".format(count),
        "input_bytes={}".format(CTRL_PAYLOAD_BYTES),
        "output_bytes={}".format(CTRL_REPLY_BYTES),
        "interval_ms=0",
        "processing_ms=0",
        "pause_at=-1",
        "payload_hex={}".format(template.hex()),
    ]
    for vector in vectors:
        lines.append("vector_hex={}".format(vector.hex()))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def ctrl_event_from_record(record):
    """Decode one event log frame and payload into a control record."""
    try:
        frame = bytes.fromhex(record["frame_hex"])
    except ValueError:
        return None, None
    event = decode_event_frame(frame)
    if event is None:
        return None, None
    payload = decode_ctrl_reply(event["data"]) if event["kind"] == KIND_REPLY else None
    return event, payload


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


def control_decode_record(record):
    """Decode one recorded scenario frame into its Event and payload."""
    try:
        frame = bytes.fromhex(record["frame_hex"])
    except ValueError:
        return None, None
    event = decode_event_frame(frame)
    if event is None:
        return None, None
    return frame, event


def expect_decision(decisions, seq, failures, **expected):
    """Verify selected fields of one decoded host decision."""
    record = decisions.get(seq)
    if record is None:
        failures.append("missing host decision seq={}".format(seq))
        return None
    for key, value in expected.items():
        if record.get(key) != value:
            failures.append(
                "decision seq={} {}={} != expected {}".format(
                    seq, key, record.get(key), value
                )
            )
    return record


def check_control_decode(role, records, vectors, expected, failures):
    """Verify the shared decode vector prefix on one endpoint."""
    if len(records) < len(vectors):
        failures.append(
            "{} event file shorter than decode vector battery".format(role)
        )
        return
    prefix = records[: len(vectors)]
    if not all(record["operation"] == "decode" for record in prefix):
        failures.append("{} initial events are not decode vectors".format(role))
        return
    ok, verdicts = check_decode_vectors(role, prefix, vectors, expected)
    if not ok:
        failures.append("{} decode vector checks failed".format(role))
    elif verdicts != expected:
        failures.append(
            "{} decode verdicts {} != expected {}".format(
                role, verdicts, expected
            )
        )


def verify_s03_events(
    host_events, card_events, vectors, expected_verdicts, host_path, card_path
):
    """Validate S03 control events, assertions and Control.Pending state."""
    failures = []
    for index, record in enumerate(host_events):
        record["_index"] = index
    for index, record in enumerate(card_events):
        record["_index"] = index

    def check(condition, message):
        if not condition:
            failures.append(message)
        return condition

    check_control_decode(
        "host", host_events, vectors, expected_verdicts, failures
    )
    check_control_decode(
        "card", card_events, vectors, expected_verdicts, failures
    )
    for role, records in (("host", host_events), ("card", card_events)):
        opens = [r for r in records if r["operation"] == "open"]
        closes = [r for r in records if r["operation"] == "close"]
        check(len(opens) == 1, "{} open count {} != 1".format(role, len(opens)))
        check(len(closes) == 1, "{} close count {} != 1".format(role, len(closes)))
        if opens:
            check(opens[0]["status"] == 0, "{} open status".format(role))
        if closes:
            check(closes[0]["status"] == 0, "{} close status".format(role))
    ready = [r for r in card_events if r["operation"] == "ready"]
    check(len(ready) == 1 and ready[0]["status"] == 0, "card ready status")

    host_sends = [r for r in host_events if r["operation"] == "send"]
    host_blocked = [r for r in host_events if r["operation"] == "blocked"]
    host_decisions = [r for r in host_events if r["operation"] == "decision"]
    host_recv_ok = [
        r
        for r in host_events
        if r["operation"] == "recv" and r["status"] == 0 and r["frame_hex"]
    ]
    host_recv_timeouts = [
        r for r in host_events if r["operation"] == "recv" and r["status"] == -3
    ]
    host_gates = [r for r in host_events if r["operation"] == "gate"]
    card_recvs = [r for r in card_events if r["operation"] == "recv"]
    card_replies = [r for r in card_events if r["operation"] == "reply"]
    card_states = [r for r in card_events if r["operation"] == "state"]
    card_executes = [r for r in card_events if r["operation"] == "execute"]
    card_gates = [r for r in card_events if r["operation"] == "gate"]
    card_unexpected = [r for r in card_events if r["operation"] == "unexpected"]

    steps_by_seq = {step["seq"]: step for step in CTRL_S03_STEPS}
    wire_steps = [step for step in CTRL_S03_STEPS if step["wire"]]
    blocked_steps = [step for step in CTRL_S03_STEPS if not step["wire"]]
    wire_seqs = [step["seq"] for step in wire_steps]
    blocked_seqs = [step["seq"] for step in blocked_steps]
    check(
        [r["seq"] for r in host_sends] == wire_seqs,
        "host send seq order {} != {}".format(
            [r["seq"] for r in host_sends], wire_seqs
        ),
    )
    check(
        [r["seq"] for r in host_blocked] == blocked_seqs,
        "host blocked seq order {} != {}".format(
            [r["seq"] for r in host_blocked], blocked_seqs
        ),
    )
    check(
        [r["seq"] for r in card_recvs] == wire_seqs,
        "card recv seq order {} != {}".format(
            [r["seq"] for r in card_recvs], wire_seqs
        ),
    )
    check(
        [r["seq"] for r in card_replies] == wire_seqs,
        "card reply seq order {} != {}".format(
            [r["seq"] for r in card_replies], wire_seqs
        ),
    )
    check(not card_unexpected, "card received unexpected requests")
    check(
        [r["seq"] for r in host_decisions] == list(range(CTRL_S03_STEP_COUNT)),
        "host decision seq order mismatch: {}".format(
            [r["seq"] for r in host_decisions]
        ),
    )
    check(
        len(host_recv_timeouts) == 1
        and host_recv_timeouts[0]["status"] == -3
        and host_recv_timeouts[0]["len"] == 0
        and host_recv_timeouts[0]["frame_hex"] == "",
        "host timeout recv record mismatch",
    )

    send_map = {}
    blocked_map = {}
    decision_map = {}
    for record in host_sends:
        send_map.setdefault(record["seq"], []).append(record)
    for record in host_blocked:
        blocked_map.setdefault(record["seq"], []).append(record)
    for record in host_decisions:
        payload = decode_ctrl_decision(bytes.fromhex(record["data_hex"]))
        if payload is None:
            failures.append(
                "host decision seq={} decode failed".format(record["seq"])
            )
        else:
            decision_map[record["seq"]] = payload
    recv_ok_map = {}
    for record in host_recv_ok:
        recv_ok_map.setdefault(record["seq"], []).append(record)
    card_recv_map = {}
    card_reply_map = {}
    card_state_map = {}
    card_execute_map = {}
    for record in card_recvs:
        card_recv_map.setdefault(record["seq"], []).append(record)
    for record in card_replies:
        card_reply_map.setdefault(record["seq"], []).append(record)
    for record in card_states:
        card_state_map.setdefault(record["seq"], []).append(record)
    for record in card_executes:
        card_execute_map.setdefault(record["seq"], []).append(record)

    for seq, items in send_map.items():
        check(len(items) == 1, "host send seq={} count {}".format(seq, len(items)))
    for seq, items in card_recv_map.items():
        check(len(items) == 1, "card recv seq={} count {}".format(seq, len(items)))
    for seq, items in card_reply_map.items():
        check(len(items) == 1, "card reply seq={} count {}".format(seq, len(items)))

    for step in wire_steps:
        seq = step["seq"]
        send = send_map.get(seq, [None])[0]
        card_recv = card_recv_map.get(seq, [None])[0]
        reply = card_reply_map.get(seq, [None])[0]
        if send is None or card_recv is None or reply is None:
            continue
        expected_call = -3 if seq == 25 else 0
        check(
            send["status"] == expected_call,
            "host send seq={} status {} != {}".format(
                seq, send["status"], expected_call
            ),
        )
        request_frame, request_event = control_decode_record(send)
        request_payload = None
        if request_event is not None:
            request_payload = decode_ctrl_request(request_event["data"])
        expected_request_payload = encode_ctrl_request(
            step["action"], step["mode"], seq
        )
        check(
            request_event is not None
            and request_event["kind"] == KIND_REQUEST
            and request_event["status"] == 0
            and request_event["op"] == CTRL_ACTION_OPS[step["action"]]
            and request_event["seq"] == seq
            and request_event["instance"] == CTRL_INSTANCE
            and request_event["source"] == CTRL_SOURCE
            and request_payload == {
                "action": step["action"],
                "mode": step["mode"],
                "command_id": seq,
            }
            and request_event["data"] == expected_request_payload,
            "host send seq={} request frame mismatch".format(seq),
        )
        check(
            card_recv["status"] == 0
            and card_recv["frame_hex"] == send["frame_hex"]
            and card_recv["data_hex"] == send["data_hex"],
            "card recv seq={} mismatch".format(seq),
        )
        reply_frame, reply_event = control_decode_record(reply)
        reply_payload = None
        if reply_event is not None:
            reply_payload = decode_ctrl_reply(reply_event["data"])
        check(
            reply["status"] == 0,
            "card reply seq={} status {} != 0".format(seq, reply["status"]),
        )
        check(
            reply_event is not None
            and reply_event["kind"] == KIND_REPLY
            and reply_event["status"] == step["result"]
            and reply_event["op"] == CTRL_ACTION_OPS[step["action"]]
            and reply_event["seq"] == seq
            and reply_event["instance"] == CTRL_INSTANCE
            and reply_event["source"] == CTRL_SOURCE
            and reply_payload is not None
            and reply_payload["result"] == step["result"]
            and reply_payload["action"] == step["action"]
            and reply_payload["state"] == step["state"]
            and reply_payload["command_id"] == seq
            and reply_payload["instance"] == CTRL_INSTANCE
            and reply_payload["run"] == step["run"]
            and reply_payload["observed_run"] == step["obs_run"]
            and reply_payload["observed_seq"] == step["obs_seq"],
            "card reply seq={} payload mismatch".format(seq),
        )
        if seq == 25:
            check(
                not recv_ok_map.get(25),
                "host accepted reply for timed-out executed start",
            )
        else:
            host_recv = recv_ok_map.get(seq, [])
            if len(host_recv) != 1:
                failures.append(
                    "host recv seq={} count {} != 1".format(
                        seq, len(host_recv)
                    )
                )
            else:
                recv_rec = host_recv[0]
                recv_frame, recv_event = control_decode_record(recv_rec)
                check(
                    recv_rec["status"] == 0
                    and recv_rec["frame_hex"] == reply["frame_hex"]
                    and recv_frame is not None
                    and recv_event is not None
                    and recv_event["kind"] == KIND_REPLY
                    and recv_event["status"] == step["result"]
                    and recv_event["op"] == CTRL_ACTION_OPS[step["action"]]
                    and recv_event["seq"] == seq
                    and recv_event["instance"] == CTRL_INSTANCE,
                    "host recv seq={} mismatch".format(seq),
                )
        states = card_state_map.get(seq, [])
        if not states:
            failures.append("card state seq={} missing".format(seq))
        else:
            if seq == 20:
                expected_state = {
                    "state": CTRL_STATE_STARTING,
                    "flags": CTRL_FLAG_PENDING_START,
                    "run": 10,
                    "pending_run": 10,
                }
            else:
                expected_state = {
                    "state": step["state"],
                    "flags": (
                        CTRL_FLAG_PENDING_START
                        if step["action"] == CTRL_ACTION_START
                        and step["result"] == CTRL_RESULT_ACCEPTED
                        else (
                            CTRL_FLAG_PENDING_STOP
                            if step["action"] == CTRL_ACTION_STOP
                            and step["result"] == CTRL_RESULT_ACCEPTED
                            else (
                                CTRL_FLAG_PENDING_STOP
                                if step["action"] == CTRL_ACTION_QUERY
                                and step["mode"] == CTRL_MODE_QUERY_STOPPING
                                else 0
                            )
                        )
                    ),
                    "run": step["run"],
                    "pending_run": (
                        step["run"]
                        if step["action"] == CTRL_ACTION_START
                        and step["result"] == CTRL_RESULT_ACCEPTED
                        else 0
                    ),
                }
            first_state = decode_ctrl_service(
                bytes.fromhex(states[0]["data_hex"])
            )
            check(
                first_state is not None
                and first_state["state"] == expected_state["state"]
                and first_state["flags"] == expected_state["flags"]
                and first_state["run"] == expected_state["run"]
                and first_state["pending_run"] == expected_state["pending_run"],
                "card state seq={} {} != expected {}".format(
                    seq, first_state, expected_state
                ),
            )
            check(
                states[0]["_index"] < reply["_index"],
                "card state seq={} not logged before reply".format(seq),
            )
            if seq == 20:
                check(
                    len(states) >= 2,
                    "card idle-sample seq20 missing post-execute state",
                )
                if len(states) >= 2:
                    post_state = decode_ctrl_service(
                        bytes.fromhex(states[1]["data_hex"])
                    )
                    check(
                        post_state is not None
                        and post_state["state"] == CTRL_STATE_RUNNING
                        and post_state["flags"] == 0
                        and post_state["run"] == 10
                        and post_state["pending_run"] == 0,
                        "card seq20 post state mismatch: {}".format(post_state),
                    )
                    check(
                        states[1]["_index"] > reply["_index"],
                        "card seq20 post state not after reply",
                    )
                executes = card_execute_map.get(20, [])
                check(
                    any(
                        record["_index"] > reply["_index"]
                        for record in executes
                    ),
                    "card seq20 execute not after idle reply",
                )
        if seq == 25:
            executes = card_execute_map.get(25, [])
            check(bool(executes), "card timeout start missing execute event")
            if executes:
                check(
                    executes[0]["_index"] < reply["_index"],
                    "card timeout execute not before late reply",
                )
            check(
                len(card_gates) >= 1
                and card_gates[0]["seq"] == 25
                and card_gates[0]["status"] == 0,
                "card timeout gate record mismatch",
            )

    check(
        len(host_gates) == 1
        and host_gates[0]["seq"] == 25
        and host_gates[0]["status"] == 0,
        "host timeout gate record mismatch",
    )

    expected_decisions = {
        0: dict(
            accepted=False,
            running=False,
            pending_a=False,
            pending_stop=False,
            result_unknown=False,
            start_failure=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        1: dict(
            accepted=True,
            running=True,
            pending_a=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=1,
            obs_status=CTRL_OBS_ACCEPTED,
            observed_run=1,
            observed_seq=101,
            adopted_run=1,
            adopted_seq=101,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        2: dict(
            accepted=True,
            running=True,
            pending_a=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=1,
            obs_status=CTRL_OBS_ACCEPTED,
            observed_run=1,
            observed_seq=102,
            adopted_run=1,
            adopted_seq=102,
        ),
        3: dict(
            accepted=False,
            running=False,
            pending_stop=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        4: dict(
            accepted=False,
            running=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        5: dict(
            accepted=True,
            running=False,
            pending_a=True,
            pending_stop=False,
            result_unknown=False,
            start_failure=False,
            service_state=CTRL_STATE_STARTING,
            service_run=7,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_ACCEPTED,
            decision_reason=CTRL_DECISION_REASON_ACCEPTED,
        ),
        6: dict(
            accepted=True,
            running=False,
            pending_a=True,
            pending_stop=False,
            obs_status=CTRL_OBS_NONE,
            blocked_commands=1,
            conflicting_start_attempts=1,
            conflicting_starts=0,
            decision_result=CTRL_RESULT_NONE,
            decision_reason=CTRL_DECISION_REASON_BLOCKED_CONFLICT,
        ),
        7: dict(
            accepted=True,
            running=True,
            pending_a=False,
            result_unknown=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=7,
            obs_status=CTRL_OBS_ACCEPTED,
            observed_run=7,
            observed_seq=701,
            adopted_run=7,
            adopted_seq=701,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_RESOLVED,
        ),
        8: dict(
            accepted=True,
            running=True,
            pending_a=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=7,
            obs_status=CTRL_OBS_ACCEPTED,
            observed_run=7,
            observed_seq=702,
            adopted_run=7,
            adopted_seq=702,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        9: dict(
            accepted=False,
            running=False,
            pending_stop=True,
            pending_a=False,
            service_state=CTRL_STATE_STOPPING,
            service_run=7,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_ACCEPTED,
            decision_reason=CTRL_DECISION_REASON_ACCEPTED,
        ),
        10: dict(
            accepted=False,
            running=False,
            pending_stop=True,
            pending_a=False,
            blocked_commands=2,
            conflicting_start_attempts=2,
            conflicting_starts=0,
            decision_result=CTRL_RESULT_NONE,
            decision_reason=CTRL_DECISION_REASON_BLOCKED_CONFLICT,
        ),
        11: dict(
            running=False,
            pending_stop=True,
            service_state=CTRL_STATE_STOPPING,
            service_run=7,
            obs_status=CTRL_OBS_REJECTED,
            obs_reason=CTRL_OBS_REASON_OLD_BATCH,
            observed_run=7,
            observed_seq=703,
            adopted_run=7,
            adopted_seq=702,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OBSERVATION_REJECTED,
        ),
        12: dict(
            accepted=False,
            running=False,
            pending_stop=False,
            pending_a=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        13: dict(
            accepted=True,
            running=True,
            pending_a=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=8,
            obs_status=CTRL_OBS_ACCEPTED,
            observed_run=8,
            observed_seq=801,
            adopted_run=8,
            adopted_seq=801,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        14: dict(
            accepted=True,
            running=True,
            pending_a=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=8,
            obs_status=CTRL_OBS_REJECTED,
            obs_reason=CTRL_OBS_REASON_OLD_BATCH,
            observed_run=7,
            observed_seq=704,
            adopted_run=8,
            adopted_seq=801,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OBSERVATION_REJECTED,
        ),
        15: dict(
            accepted=False,
            running=False,
            pending_stop=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        16: dict(
            accepted=False,
            running=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
        ),
        17: dict(
            accepted=False,
            running=False,
            pending_a=False,
            result_unknown=False,
            start_failure=True,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_REJECTED,
            decision_reason=CTRL_DECISION_REASON_REJECTED,
        ),
        18: dict(
            accepted=False,
            running=False,
            pending_a=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        19: dict(
            accepted=True,
            running=False,
            pending_a=True,
            result_unknown=False,
            start_failure=False,
            service_state=CTRL_STATE_STARTING,
            service_run=10,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_ACCEPTED,
            decision_reason=CTRL_DECISION_REASON_ACCEPTED,
        ),
        20: dict(
            accepted=True,
            running=False,
            pending_a=True,
            pending_stop=False,
            result_unknown=False,
            start_failure=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        21: dict(
            accepted=True,
            running=False,
            pending_a=True,
            blocked_commands=3,
            conflicting_start_attempts=3,
            conflicting_starts=0,
            decision_result=CTRL_RESULT_NONE,
            decision_reason=CTRL_DECISION_REASON_BLOCKED_CONFLICT,
        ),
        22: dict(
            accepted=True,
            running=True,
            pending_a=False,
            result_unknown=False,
            start_failure=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=10,
            obs_status=CTRL_OBS_ACCEPTED,
            observed_run=10,
            observed_seq=1001,
            adopted_run=10,
            adopted_seq=1001,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_RESOLVED,
        ),
        23: dict(
            accepted=False,
            running=False,
            pending_stop=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        24: dict(
            accepted=False,
            running=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
        ),
        25: dict(
            accepted=True,
            running=False,
            pending_a=True,
            pending_stop=False,
            result_unknown=True,
            start_failure=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_NONE,
            decision_reason=CTRL_DECISION_REASON_TIMEOUT_UNKNOWN,
        ),
        26: dict(
            accepted=True,
            running=True,
            pending_a=False,
            result_unknown=False,
            start_failure=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=9,
            obs_status=CTRL_OBS_ACCEPTED,
            observed_run=9,
            observed_seq=901,
            adopted_run=9,
            adopted_seq=901,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_RESOLVED,
        ),
        27: dict(
            accepted=False,
            running=False,
            pending_stop=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        28: dict(
            accepted=False,
            running=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
        ),
    }
    for seq, expected in expected_decisions.items():
        record = expect_decision(decision_map, seq, failures, **expected)
        if record is not None:
            check(
                record["command_id"] == seq,
                "decision seq={} command_id mismatch".format(seq),
            )
            check(
                record["service_instance"] == CTRL_INSTANCE,
                "decision seq={} instance mismatch".format(seq),
            )
            check(
                record["auto_retries"] == 0,
                "decision seq={} auto_retries {}".format(
                    seq, record["auto_retries"]
                ),
            )
            check(
                record["conflicting_starts"] == 0,
                "decision seq={} conflicting_starts {}".format(
                    seq, record["conflicting_starts"]
                ),
            )
    for seq, item in decision_map.items():
        check(
            item["conflicting_starts"] == 0,
            "decision seq={} host conflicting_starts {}".format(
                seq, item["conflicting_starts"]
            ),
        )

    dec20 = decision_map.get(20, {})
    dec21 = decision_map.get(21, {})
    accepted = dec20.get("accepted")
    running = dec20.get("running")
    pending_a = bool(dec20.get("pending_a")) and bool(dec21.get("pending_a"))
    conflicting_starts = sum(
        1 for record in host_sends if record["seq"] in blocked_seqs
    )
    check(
        accepted != running,
        "Control.Pending assertion accepted != running failed: "
        "accepted={} running={}".format(accepted, running),
    )
    check(
        pending_a and conflicting_starts == 0,
        "Control.Pending assertion pending_a and conflicting_starts == 0 "
        "failed: pending_a={} conflicting_starts={}".format(
            pending_a, conflicting_starts
        ),
    )
    check(
        len([r for r in host_sends if r["seq"] == 19]) == 1
        and len(card_recv_map.get(19, [])) == 1,
        "S03 auto retry of pending START A detected",
    )
    check(
        all(
            record["auto_retries"] == 0
            for record in decision_map.values()
        ),
        "S03 automatic retry counter nonzero",
    )

    if failures:
        for item in failures:
            print("FAIL: T020 S03 {}".format(item))
        return False

    dec5 = decision_map[5]
    dec20 = decision_map[20]
    dec21 = decision_map[21]
    dec25 = decision_map[25]
    dec26 = decision_map[26]
    dec17 = decision_map[17]
    print(
        "CASE T020.Control.Pending: accepted={} running={} pending_a={} "
        "conflicting_starts={} idle_query_seq=20 conflict_seq=21".format(
            int(dec20["accepted"]),
            int(dec20["running"]),
            str(pending_a).lower(),
            conflicting_starts,
        )
    )
    print(
        "CASE T020.S03.Immediate: start_run=1 query_run=1 stop_idle=true "
        "adopted={}/{}".format(
            decision_map[1]["adopted_run"], decision_map[1]["adopted_seq"]
        )
    )
    print(
        "CASE T020.S03.Async: accepted={} running_after_accept={} "
        "resolved_run={} pending_a={}".format(
            dec5["decision_result"],
            int(dec5["running"]),
            decision_map[7]["service_run"],
            str(decision_map[7]["pending_a"]).lower(),
        )
    )
    print(
        "CASE T020.S03.Reject: call_status={} result={} running={} "
        "adopted_run={} start_failure={}".format(
            send_map[17][0]["status"],
            dec17["decision_result"],
            int(dec17["running"]),
            dec17["adopted_run"],
            str(dec17["start_failure"]).lower(),
        )
    )
    print(
        "CASE T020.S03.Stopping: stop_result={} query_state={} old_obs={}/{} "
        "old_rejected={} adopted={}/{}".format(
            decision_map[9]["decision_result"],
            dec11_state(decision_map),
            decision_map[11]["observed_run"],
            decision_map[11]["observed_seq"],
            str(decision_map[11]["obs_reason"] == CTRL_OBS_REASON_OLD_BATCH).lower(),
            decision_map[14]["adopted_run"],
            decision_map[14]["adopted_seq"],
        )
    )
    print(
        "CASE T020.S03.Timeout: call_status={} result_unknown={} "
        "start_failure={} card_run=9 query_run={} resolved={}".format(
            send_map[25][0]["status"],
            str(dec25["result_unknown"]).lower(),
            str(dec25["start_failure"]).lower(),
            dec26["service_run"],
            str(dec26["decision_reason"] == CTRL_DECISION_REASON_RESOLVED).lower(),
        )
    )
    print("CASE T020.S03.Events: host={} card={}".format(host_path, card_path))
    return True


def dec11_state(decision_map):
    """Return the stopping query state name for evidence output."""
    state = decision_map[11].get("service_state")
    return CTRL_STATE_NAMES.get(state, "UNKNOWN")


def peer_event_entries(records, failures, label):
    """Decode S06 card peer records with connection suffixes."""
    entries = []
    for record in records:
        operation = record["operation"]
        if not operation.startswith("peer_"):
            continue
        base, separator, suffix = operation.rpartition("_c")
        if not separator or not suffix.isdigit():
            failures.append(
                "{} malformed peer operation {}".format(label, operation)
            )
            continue
        frame = None
        event = None
        payload = None
        if record["frame_hex"]:
            try:
                frame = bytes.fromhex(record["frame_hex"])
            except ValueError:
                frame = None
            if frame is not None:
                event = decode_event_frame(frame)
            if event is not None:
                if event["kind"] == KIND_REQUEST:
                    payload = decode_ctrl_request(event["data"])
                elif event["kind"] == KIND_REPLY:
                    payload = decode_ctrl_reply(event["data"])
        entries.append(
            {
                "record": record,
                "base": base,
                "conn": int(suffix),
                "event": event,
                "payload": payload,
                "frame_hex": record["frame_hex"],
                "index": record["_index"],
            }
        )
    return entries


def find_peer(entries, base=None, conn=None, event_seq=None, event_kind=None):
    """Find the first peer entry matching all provided selectors."""
    for entry in entries:
        if base is not None and entry["base"] != base:
            continue
        if conn is not None and entry["conn"] != conn:
            continue
        event = entry["event"]
        if event_seq is not None:
            if event is None or event["seq"] != event_seq:
                continue
        if event_kind is not None:
            if event is None or event["kind"] != event_kind:
                continue
        return entry
    return None


def count_peer(entries, base=None, conn=None, event_seq=None, event_kind=None):
    """Count peer entries matching all provided selectors."""
    total = 0
    for entry in entries:
        if base is not None and entry["base"] != base:
            continue
        if conn is not None and entry["conn"] != conn:
            continue
        event = entry["event"]
        if event_seq is not None:
            if event is None or event["seq"] != event_seq:
                continue
        if event_kind is not None:
            if event is None or event["kind"] != event_kind:
                continue
        total += 1
    return total


def verify_s06_events(
    host_events, card_events, vectors, expected_verdicts, host_path, card_path
):
    """Validate S06 late-request, late-reply and pending control subcases."""
    failures = []
    for index, record in enumerate(host_events):
        record["_index"] = index
    for index, record in enumerate(card_events):
        record["_index"] = index

    def check(condition, message):
        if not condition:
            failures.append(message)
        return condition

    check_control_decode(
        "host", host_events, vectors, expected_verdicts, failures
    )
    check_control_decode(
        "card", card_events, vectors, expected_verdicts, failures
    )
    host_opens = [r for r in host_events if r["operation"] == "open"]
    host_closes = [r for r in host_events if r["operation"] == "close"]
    check(
        len(host_opens) == 2
        and [r["seq"] for r in host_opens] == [1, 2]
        and all(r["status"] == 0 for r in host_opens),
        "host S06 open records mismatch",
    )
    check(
        len(host_closes) == 2
        and [r["seq"] for r in host_closes] == [1, 2]
        and all(r["status"] == 0 for r in host_closes),
        "host S06 close records mismatch",
    )
    ready = [r for r in card_events if r["operation"] == "ready"]
    check(len(ready) == 1 and ready[0]["status"] == 0, "card S06 ready status")

    host_sends = [r for r in host_events if r["operation"] == "send"]
    host_blocked = [r for r in host_events if r["operation"] == "blocked"]
    host_decisions = [r for r in host_events if r["operation"] == "decision"]
    host_waits = [r for r in host_events if r["operation"] == "wait"]
    host_recv_ok = [
        r
        for r in host_events
        if r["operation"] == "recv" and r["status"] == 0 and r["frame_hex"]
    ]
    host_recv_timeouts = [
        r for r in host_events if r["operation"] == "recv" and r["status"] == -3
    ]
    decision_map = {}
    for record in host_decisions:
        payload = decode_ctrl_decision(bytes.fromhex(record["data_hex"]))
        if payload is None:
            failures.append(
                "host S06 decision seq={} decode failed".format(record["seq"])
            )
        else:
            decision_map[record["seq"]] = payload

    wire_seqs = [step["seq"] for step in CTRL_S06_STEPS if step["wire"]]
    blocked_seqs = [step["seq"] for step in CTRL_S06_STEPS if not step["wire"]]
    check(
        [r["seq"] for r in host_sends] == wire_seqs,
        "host S06 send seq order {} != {}".format(
            [r["seq"] for r in host_sends], wire_seqs
        ),
    )
    check(
        [r["seq"] for r in host_blocked] == blocked_seqs,
        "host S06 blocked seq order mismatch",
    )
    check(
        [r["seq"] for r in host_decisions]
        == list(range(CTRL_S06_STEP_COUNT)),
        "host S06 decision seq order mismatch",
    )
    check(
        len(host_recv_timeouts) == 2
        and all(
            r["status"] == -3 and r["len"] == 0 and r["frame_hex"] == ""
            for r in host_recv_timeouts
        ),
        "host S06 timeout recv records mismatch",
    )
    check(
        len(host_waits) == 2
        and [r["seq"] for r in host_waits] == [3, 7]
        and all(r["status"] == 0 for r in host_waits),
        "host S06 marker waits mismatch",
    )

    send_map = {}
    for record in host_sends:
        send_map.setdefault(record["seq"], []).append(record)
    recv_ok_map = {}
    for record in host_recv_ok:
        recv_ok_map.setdefault(record["seq"], []).append(record)
    for seq, items in send_map.items():
        check(len(items) == 1, "host S06 send seq={} count != 1".format(seq))
        expected_call = -3 if seq in (0, 6) else 0
        check(
            items[0]["status"] == expected_call,
            "host S06 send seq={} status {} != {}".format(
                seq, items[0]["status"], expected_call
            ),
        )

    host_send_index = {
        record["seq"]: record["_index"] for record in host_sends
    }
    wait_by_seq = {record["seq"]: record for record in host_waits}
    check(
        wait_by_seq[3]["_index"] < host_send_index.get(3, 10**9),
        "host phase1 wait not before query C",
    )
    check(
        wait_by_seq[7]["_index"] < host_send_index.get(7, 10**9),
        "host phase2 wait not before query B",
    )

    expected_decisions = {
        0: dict(
            accepted=True,
            running=False,
            pending_a=True,
            pending_stop=False,
            result_unknown=True,
            start_failure=False,
            service_state=CTRL_STATE_UNKNOWN,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_NONE,
            decision_reason=CTRL_DECISION_REASON_TIMEOUT_UNKNOWN,
        ),
        1: dict(
            accepted=True,
            running=False,
            pending_a=True,
            pending_stop=False,
            result_unknown=True,
            start_failure=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        2: dict(
            accepted=True,
            running=False,
            pending_a=True,
            blocked_commands=1,
            conflicting_start_attempts=1,
            conflicting_starts=0,
            decision_result=CTRL_RESULT_NONE,
            decision_reason=CTRL_DECISION_REASON_BLOCKED_CONFLICT,
        ),
        3: dict(
            accepted=True,
            running=True,
            pending_a=False,
            result_unknown=False,
            start_failure=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=CTRL_S06_RUN_REQUEST,
            obs_status=CTRL_OBS_ACCEPTED,
            observed_run=CTRL_S06_RUN_REQUEST,
            observed_seq=CTRL_S06_OBS_REQUEST_BASE + 2,
            adopted_run=CTRL_S06_RUN_REQUEST,
            adopted_seq=CTRL_S06_OBS_REQUEST_BASE + 2,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_RESOLVED,
        ),
        4: dict(
            accepted=False,
            running=False,
            pending_a=False,
            pending_stop=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        5: dict(
            accepted=False,
            running=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        6: dict(
            accepted=True,
            running=False,
            pending_a=True,
            pending_stop=False,
            result_unknown=True,
            start_failure=False,
            service_state=CTRL_STATE_UNKNOWN,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_NONE,
            decision_reason=CTRL_DECISION_REASON_TIMEOUT_UNKNOWN,
        ),
        7: dict(
            accepted=True,
            running=True,
            pending_a=False,
            result_unknown=False,
            start_failure=False,
            service_state=CTRL_STATE_RUNNING,
            service_run=CTRL_S06_RUN_REPLY,
            obs_status=CTRL_OBS_ACCEPTED,
            observed_run=CTRL_S06_RUN_REPLY,
            observed_seq=CTRL_S06_OBS_REPLY_BASE + 2,
            adopted_run=CTRL_S06_RUN_REPLY,
            adopted_seq=CTRL_S06_OBS_REPLY_BASE + 2,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_RESOLVED,
        ),
        8: dict(
            accepted=False,
            running=False,
            pending_a=False,
            pending_stop=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
        9: dict(
            accepted=False,
            running=False,
            service_state=CTRL_STATE_IDLE,
            service_run=0,
            obs_status=CTRL_OBS_NONE,
            decision_result=CTRL_RESULT_OK,
            decision_reason=CTRL_DECISION_REASON_OK,
        ),
    }
    for seq, expected in expected_decisions.items():
        record = expect_decision(decision_map, seq, failures, **expected)
        if record is None:
            continue
        check(
            record["command_id"] == seq,
            "S06 decision seq={} command_id mismatch".format(seq),
        )
        check(
            record["service_instance"] == CTRL_INSTANCE,
            "S06 decision seq={} instance mismatch".format(seq),
        )
        check(
            record["auto_retries"] == 0,
            "S06 decision seq={} auto_retries {}".format(
                seq, record["auto_retries"]
            ),
        )
        check(
            record["conflicting_starts"] == 0,
            "S06 decision seq={} conflicting_starts {}".format(
                seq, record["conflicting_starts"]
            ),
        )

    dec1 = decision_map.get(1, {})
    dec2 = decision_map.get(2, {})
    accepted = dec1.get("accepted")
    running = dec1.get("running")
    pending_a = bool(dec1.get("pending_a")) and bool(dec2.get("pending_a"))
    conflicting_starts = sum(
        1 for record in host_sends if record["seq"] in blocked_seqs
    )
    check(
        accepted != running,
        "Control.Pending assertion accepted != running failed: "
        "accepted={} running={}".format(accepted, running),
    )
    check(
        pending_a and conflicting_starts == 0,
        "Control.Pending assertion pending_a and conflicting_starts == 0 "
        "failed: pending_a={} conflicting_starts={}".format(
            pending_a, conflicting_starts
        ),
    )

    card_phases = {}
    current_phase = None
    for record in card_events:
        if record["operation"] == "phase":
            current_phase = record["seq"]
            card_phases.setdefault(current_phase, [])
        elif record["operation"].startswith("peer_") and current_phase in (1, 2):
            card_phases[current_phase].append(record)
    check(1 in card_phases and 2 in card_phases, "card S06 phase records missing")
    phase_markers = [r for r in card_events if r["operation"] == "marker"]
    check(
        len(phase_markers) == 2
        and [r["seq"] for r in phase_markers] == [1, 2]
        and all(r["status"] == 0 for r in phase_markers),
        "card S06 marker records mismatch",
    )
    phase_states = {
        r["seq"]: r for r in card_events if r["operation"] == "state"
    }
    check(
        len(phase_states) == 2 and 1 in phase_states and 2 in phase_states,
        "card S06 service state records missing",
    )

    entries_one = peer_event_entries(card_phases.get(1, []), failures, "S06P1")
    entries_two = peer_event_entries(card_phases.get(2, []), failures, "S06P2")
    if entries_one:
        buffered_a = find_peer(
            entries_one, base="peer_buffered", conn=1, event_seq=0
        )
        request_b = find_peer(
            entries_one,
            base="peer_request",
            conn=2,
            event_seq=1,
            event_kind=KIND_REQUEST,
        )
        reply_b = find_peer(
            entries_one,
            base="peer_reply",
            conn=2,
            event_seq=1,
            event_kind=KIND_REPLY,
        )
        request_a = find_peer(
            entries_one,
            base="peer_request",
            conn=1,
            event_seq=0,
            event_kind=KIND_REQUEST,
        )
        execute_a = find_peer(
            entries_one,
            base="peer_execute",
            conn=1,
            event_seq=0,
            event_kind=KIND_REQUEST,
        )
        reply_a = find_peer(
            entries_one,
            base="peer_reply",
            conn=1,
            event_seq=0,
            event_kind=KIND_REPLY,
        )
        request_c = find_peer(
            entries_one,
            base="peer_request",
            conn=2,
            event_seq=3,
            event_kind=KIND_REQUEST,
        )
        reply_c = find_peer(
            entries_one,
            base="peer_reply",
            conn=2,
            event_seq=3,
            event_kind=KIND_REPLY,
        )
        request_stop = find_peer(
            entries_one,
            base="peer_request",
            conn=2,
            event_seq=4,
            event_kind=KIND_REQUEST,
        )
        reply_stop = find_peer(
            entries_one,
            base="peer_reply",
            conn=2,
            event_seq=4,
            event_kind=KIND_REPLY,
        )
        request_d = find_peer(
            entries_one,
            base="peer_request",
            conn=2,
            event_seq=5,
            event_kind=KIND_REQUEST,
        )
        reply_d = find_peer(
            entries_one,
            base="peer_reply",
            conn=2,
            event_seq=5,
            event_kind=KIND_REPLY,
        )
        for name, entry in (
            ("buffered_A", buffered_a),
            ("request_B", request_b),
            ("reply_B", reply_b),
            ("request_A", request_a),
            ("execute_A", execute_a),
            ("reply_A", reply_a),
            ("request_C", request_c),
            ("reply_C", reply_c),
            ("request_STOP", request_stop),
            ("reply_STOP", reply_stop),
            ("request_D", request_d),
            ("reply_D", reply_d),
        ):
            check(entry is not None, "S06 phase1 missing {}".format(name))
        if all(
            item is not None
            for item in (
                buffered_a,
                request_b,
                reply_b,
                request_a,
                execute_a,
                reply_a,
                request_c,
                reply_stop,
                request_d,
            )
        ):
            check(
                buffered_a["index"]
                < request_b["index"]
                < reply_b["index"]
                < request_a["index"]
                < execute_a["index"]
                < reply_a["index"]
                < request_c["index"]
                < request_stop["index"]
                < reply_stop["index"]
                < request_d["index"],
                "S06 phase1 event order is not buffered/B/A/C/STOP/D",
            )
            check(
                buffered_a["index"] < request_b["index"],
                "S06 phase1 request A not delayed after B query",
            )
        check(
            count_peer(
                entries_one,
                base="peer_request",
                conn=1,
                event_seq=0,
            )
            == 1
            and count_peer(
                entries_one,
                base="peer_buffered",
                conn=1,
                event_seq=0,
            )
            == 1
            and count_peer(
                entries_one,
                base="peer_execute",
                conn=1,
                event_seq=0,
            )
            == 1,
            "S06 phase1 A replay or duplicate execution",
        )
        check(
            count_peer(entries_one, conn=2, event_seq=0) == 0,
            "S06 phase1 A appeared on rebuilt connection",
        )
        check(
            count_peer(
                entries_one,
                base="peer_request",
                conn=2,
                event_seq=1,
            )
            == 1
            and count_peer(
                entries_one,
                base="peer_request",
                conn=1,
                event_seq=1,
            )
            == 0,
            "S06 phase1 B connection association mismatch",
        )
        if reply_b is not None and reply_b["payload"] is not None:
            check(
                reply_b["payload"]["result"] == CTRL_RESULT_OK
                and reply_b["payload"]["state"] == CTRL_STATE_IDLE
                and reply_b["payload"]["run"] == 0,
                "S06 phase1 B idle reply mismatch: {}".format(
                    reply_b["payload"]
                ),
            )
        if reply_a is not None and reply_a["payload"] is not None:
            check(
                reply_a["payload"]["state"] == CTRL_STATE_RUNNING
                and reply_a["payload"]["run"] == CTRL_S06_RUN_REQUEST
                and reply_a["payload"]["observed_run"]
                == CTRL_S06_RUN_REQUEST
                and reply_a["payload"]["observed_seq"]
                == CTRL_S06_OBS_REQUEST_BASE + 1,
                "S06 phase1 A late reply mismatch: {}".format(
                    reply_a["payload"]
                ),
            )
        if reply_c is not None and reply_c["payload"] is not None:
            check(
                reply_c["payload"]["state"] == CTRL_STATE_RUNNING
                and reply_c["payload"]["run"] == CTRL_S06_RUN_REQUEST
                and reply_c["payload"]["observed_seq"]
                == CTRL_S06_OBS_REQUEST_BASE + 2,
                "S06 phase1 C running reply mismatch: {}".format(
                    reply_c["payload"]
                ),
            )
        if reply_stop is not None and reply_stop["payload"] is not None:
            check(
                reply_stop["payload"]["state"] == CTRL_STATE_IDLE
                and reply_stop["payload"]["run"] == 0,
                "S06 phase1 STOP reply mismatch",
            )
        if reply_d is not None and reply_d["payload"] is not None:
            check(
                reply_d["payload"]["state"] == CTRL_STATE_IDLE,
                "S06 phase1 D reply mismatch",
            )
        host_recv_b = recv_ok_map.get(1, [])
        check(
            len(host_recv_b) == 1 and reply_b is not None,
            "S06 phase1 host B recv count mismatch",
        )
        if len(host_recv_b) == 1 and reply_b is not None:
            check(
                host_recv_b[0]["frame_hex"] == reply_b["frame_hex"],
                "S06 phase1 host B reply is not B's own reply",
            )
            _, host_b_event = control_decode_record(host_recv_b[0])
            check(
                host_b_event is not None
                and host_b_event["op"] == CTRL_OP_QUERY
                and host_b_event["seq"] == 1
                and host_b_event["status"] == CTRL_RESULT_OK,
                "S06 phase1 host B reply association mismatch",
            )
        reply_a_frame = reply_a["frame_hex"] if reply_a is not None else ""
        check(
            all(
                rec["frame_hex"] != reply_a_frame
                for rec in host_recv_ok
            ),
            "S06 phase1 late A reply leaked into host",
        )

    if entries_two:
        request_a = find_peer(
            entries_two,
            base="peer_request",
            conn=1,
            event_seq=6,
            event_kind=KIND_REQUEST,
        )
        execute_a = find_peer(
            entries_two,
            base="peer_execute",
            conn=1,
            event_seq=6,
            event_kind=KIND_REQUEST,
        )
        old_closed = find_peer(
            entries_two, base="peer_old_closed", conn=1
        )
        reply_a = find_peer(
            entries_two,
            base="peer_reply",
            conn=1,
            event_seq=6,
            event_kind=KIND_REPLY,
        )
        await_receive = find_peer(
            entries_two, base="peer_await_receive", conn=1
        )
        request_b = find_peer(
            entries_two,
            base="peer_request",
            conn=2,
            event_seq=7,
            event_kind=KIND_REQUEST,
        )
        reply_b = find_peer(
            entries_two,
            base="peer_reply",
            conn=2,
            event_seq=7,
            event_kind=KIND_REPLY,
        )
        request_stop = find_peer(
            entries_two,
            base="peer_request",
            conn=2,
            event_seq=8,
            event_kind=KIND_REQUEST,
        )
        reply_stop = find_peer(
            entries_two,
            base="peer_reply",
            conn=2,
            event_seq=8,
            event_kind=KIND_REPLY,
        )
        request_d = find_peer(
            entries_two,
            base="peer_request",
            conn=2,
            event_seq=9,
            event_kind=KIND_REQUEST,
        )
        reply_d = find_peer(
            entries_two,
            base="peer_reply",
            conn=2,
            event_seq=9,
            event_kind=KIND_REPLY,
        )
        for name, entry in (
            ("request_A", request_a),
            ("execute_A", execute_a),
            ("old_closed", old_closed),
            ("reply_A", reply_a),
            ("await_receive", await_receive),
            ("request_B", request_b),
            ("reply_B", reply_b),
            ("request_STOP", request_stop),
            ("reply_STOP", reply_stop),
            ("request_D", request_d),
            ("reply_D", reply_d),
        ):
            check(entry is not None, "S06 phase2 missing {}".format(name))
        if all(
            item is not None
            for item in (
                request_a,
                execute_a,
                old_closed,
                reply_a,
                await_receive,
                request_b,
                reply_b,
            )
        ):
            check(
                request_a["index"]
                < execute_a["index"]
                < old_closed["index"]
                < reply_a["index"]
                < await_receive["index"]
                < request_b["index"]
                < reply_b["index"],
                "S06 phase2 event order is not A/oldClosed/reply/await/B",
            )
        check(
            count_peer(
                entries_two,
                base="peer_request",
                conn=1,
                event_seq=6,
            )
            == 1
            and count_peer(
                entries_two,
                base="peer_execute",
                conn=1,
                event_seq=6,
            )
            == 1
            and count_peer(
                entries_two,
                base="peer_request",
                conn=2,
                event_seq=6,
            )
            == 0,
            "S06 phase2 A replay or connection mismatch",
        )
        check(
            count_peer(entries_two, conn=1, event_seq=7) == 0
            and count_peer(
                entries_two,
                base="peer_request",
                conn=2,
                event_seq=7,
            )
            == 1,
            "S06 phase2 B connection association mismatch",
        )
        if reply_a is not None and reply_a["payload"] is not None:
            check(
                reply_a["payload"]["state"] == CTRL_STATE_RUNNING
                and reply_a["payload"]["run"] == CTRL_S06_RUN_REPLY
                and reply_a["payload"]["observed_run"]
                == CTRL_S06_RUN_REPLY
                and reply_a["payload"]["observed_seq"]
                == CTRL_S06_OBS_REPLY_BASE + 1,
                "S06 phase2 A reply mismatch: {}".format(reply_a["payload"]),
            )
        if reply_b is not None and reply_b["payload"] is not None:
            check(
                reply_b["payload"]["state"] == CTRL_STATE_RUNNING
                and reply_b["payload"]["run"] == CTRL_S06_RUN_REPLY
                and reply_b["payload"]["observed_run"]
                == CTRL_S06_RUN_REPLY
                and reply_b["payload"]["observed_seq"]
                == CTRL_S06_OBS_REPLY_BASE + 2,
                "S06 phase2 B reply mismatch: {}".format(reply_b["payload"]),
            )
        host_recv_b = recv_ok_map.get(7, [])
        check(
            len(host_recv_b) == 1 and reply_b is not None,
            "S06 phase2 host B recv count mismatch",
        )
        if len(host_recv_b) == 1 and reply_b is not None:
            check(
                host_recv_b[0]["frame_hex"] == reply_b["frame_hex"],
                "S06 phase2 host B reply is not B's own reply",
            )
            _, host_b_event = control_decode_record(host_recv_b[0])
            check(
                host_b_event is not None
                and host_b_event["op"] == CTRL_OP_QUERY
                and host_b_event["seq"] == 7
                and host_b_event["status"] == CTRL_RESULT_OK,
                "S06 phase2 host B reply association mismatch",
            )
        reply_a_frame = reply_a["frame_hex"] if reply_a is not None else ""
        check(
            all(
                rec["frame_hex"] != reply_a_frame
                for rec in host_recv_ok
            ),
            "S06 phase2 late A reply leaked into host",
        )
        check(
            all(
                not (
                    record["operation"] == "recv"
                    and record["status"] == 0
                    and record["seq"] == 6
                )
                for record in host_events
            ),
            "S06 phase2 host accepted A reply",
        )

    if 1 in phase_states:
        state_one = decode_ctrl_service(
            bytes.fromhex(phase_states[1]["data_hex"])
        )
        check(
            state_one is not None
            and state_one["state"] == CTRL_STATE_IDLE
            and state_one["run"] == 0
            and state_one["request_count"] == 5
            and state_one["start_count"] == 1,
            "S06 phase1 card final state mismatch: {}".format(state_one),
        )
    if 2 in phase_states:
        state_two = decode_ctrl_service(
            bytes.fromhex(phase_states[2]["data_hex"])
        )
        check(
            state_two is not None
            and state_two["state"] == CTRL_STATE_IDLE
            and state_two["run"] == 0
            and state_two["request_count"] == 4
            and state_two["start_count"] == 1,
            "S06 phase2 card final state mismatch: {}".format(state_two),
        )

    check(
        len([r for r in host_sends if r["seq"] == 0]) == 1
        and len([r for r in host_sends if r["seq"] == 6]) == 1
        and all(
            record["auto_retries"] == 0
            for record in decision_map.values()
        ),
        "S06 automatic retry of START A detected",
    )

    if failures:
        for item in failures:
            print("FAIL: T020 S06 {}".format(item))
        return False

    dec1 = decision_map[1]
    dec7 = decision_map[7]
    print(
        "CASE T020.Control.Pending: accepted={} running={} pending_a={} "
        "conflicting_starts={} idle_query_seq=1 conflict_seq=2".format(
            int(dec1["accepted"]),
            int(dec1["running"]),
            str(pending_a).lower(),
            conflicting_starts,
        )
    )
    print(
        "CASE T020.S06.LateRequest: buffered_A<request_B<reply_B<request_A<"
        "execute_A<reply_A reply_B_idle=true host_reply_B_own=true "
        "executions_A=1 rebuilt_connection=2 a_pending_after_idle=true "
        "conflicting_starts=0"
    )
    print(
        "CASE T020.S06.LateReply: request_A<execute_A<old_closed<reply_A<"
        "await_receive<request_B<reply_B host_reply_B_own=true "
        "executions_A=1 old_reply_into_B=0 submitted_A_timeout={}".format(
            send_map[6][0]["status"]
        )
    )
    print(
        "CASE T020.S06.Pending: accepted={} running_after_idle={} "
        "pending_a={} auto_retries=0".format(
            int(dec1["accepted"]),
            int(dec1["running"]),
            str(pending_a).lower(),
        )
    )
    print(
        "CASE T020.S06.Fixture: fault_experiment_only=true "
        "direct_evidence=false"
    )
    print(
        "CASE T020.S06.Running: run={} decision_reason={} state={}".format(
            dec7["service_run"],
            dec7["decision_reason"],
            CTRL_STATE_NAMES.get(dec7["service_state"], "UNKNOWN"),
        )
    )
    print("CASE T020.S06.Events: host={} card={}".format(host_path, card_path))
    return True


def run_control_pair(work_dir, bin_dir, case_name):
    """Spawn card then host, run S03 or S06 fixture and verify records."""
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
    marker_paths = [
        Path(str(profile_path) + ".gate.timeout"),
        Path(str(profile_path) + ".s06.phase1.released"),
        Path(str(profile_path) + ".s06.phase2.reply_done"),
        Path(str(profile_path) + ".s06.host.done"),
    ]
    card_stdout = work_dir / "card.stdout.log"
    card_stderr = work_dir / "card.stderr.log"
    host_stdout = work_dir / "host.stdout.log"
    host_stderr = work_dir / "host.stderr.log"
    for stale_path in (
        [profile_path, host_events_path, card_events_path, ready_path]
        + marker_paths
        + [card_stdout, card_stderr, host_stdout, host_stderr]
    ):
        try:
            stale_path.unlink()
        except FileNotFoundError:
            pass

    valid_request, vectors, expected_verdicts = build_functional_vectors(
        FUNCTIONAL_PAYLOAD
    )
    del valid_request
    write_control_profile(profile_path, case_name, vectors)

    ports, port_attempts = allocate_distinct_ports()
    endpoints = ["tcp://127.0.0.1:{}".format(port) for port in ports]
    if len(set(endpoints)) != PORT_COUNT:
        print("FAIL: scenario endpoints are not distinct")
        return False
    ctrl_endpoint, job_endpoint, result_endpoint = endpoints
    print(
        "CASE {}.Ports: ctrl={} job={} result={} attempts={}".format(
            "T020" if case_name in ("S03", "S06") else "T018",
            ctrl_endpoint,
            job_endpoint,
            result_endpoint,
            port_attempts,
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
            "CASE T020.Processes: case={} card_pid={} card_exit={} "
            "host_pid={} host_exit={} ready_before_host=true".format(
                case_name,
                card_proc.pid,
                card_code,
                host_proc.pid,
                host_code,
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
        if case_name == "S03":
            return verify_s03_events(
                host_events,
                card_events,
                vectors,
                expected_verdicts,
                host_events_path,
                card_events_path,
            )
        return verify_s06_events(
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


def decode_result_observation(data):
    """Decode and validate one observation business payload."""
    if len(data) < RESULT_OBS_HEADER_BYTES:
        return None
    version, flags, reserved, count = struct.unpack(">BBHI", data[:8])
    if (
        version != 1
        or flags != 0
        or reserved != 0
        or count > RESULT_MAX_TARGETS
    ):
        return None
    if len(data) != RESULT_OBS_HEADER_BYTES + (8 * count):
        return None
    if count:
        targets = list(struct.unpack(">{}Q".format(count), data[8:]))
    else:
        targets = []
    return {"targets": targets, "count": count}


def decode_result_control_request(data):
    """Decode and validate one control request payload."""
    if len(data) != RESULT_CONTROL_REQUEST_BYTES:
        return None
    version, action, mode, reserved, command_id = struct.unpack(
        ">BBBBQ", data
    )
    if (
        version != 1
        or mode != 0
        or reserved != 0
        or action not in RESULT_ACTION_OPS
    ):
        return None
    return {
        "action": action,
        "command_id": command_id,
    }


def decode_result_control_reply(data):
    """Decode and validate one control reply payload."""
    if len(data) != RESULT_CONTROL_REPLY_BYTES:
        return None
    fields = struct.unpack(">BBBB4QI", data)
    (
        version,
        result,
        action,
        state,
        command_id,
        instance,
        run,
        query_counter,
        reserved,
    ) = fields
    if (
        version != 1
        or reserved != 0
        or result not in (RESULT_REPLY_OK, RESULT_REPLY_REJECTED)
        or action not in RESULT_ACTION_OPS
        or state not in (RESULT_STATE_IDLE, RESULT_STATE_RUNNING)
    ):
        return None
    return {
        "result": result,
        "action": action,
        "state": state,
        "command_id": command_id,
        "instance": instance,
        "run": run,
        "query_counter": query_counter,
    }


def decode_result_query_record(data):
    """Decode one S05 host query decision record."""
    if len(data) != RESULT_QUERY_RECORD_BYTES:
        return None
    reply = decode_result_control_reply(data[:RESULT_CONTROL_REPLY_BYTES])
    if reply is None:
        return None
    query_index, owner, flags = struct.unpack(
        ">QQQ", data[RESULT_CONTROL_REPLY_BYTES:]
    )
    return {
        "reply": reply,
        "query_index": query_index,
        "owner": owner,
        "closed_window": bool(flags & 1),
        "flags": flags,
    }


def decode_result_summary(data):
    """Decode the fixed host summary payload."""
    if len(data) != RESULT_SUMMARY_BYTES:
        return None
    fields = struct.unpack(">BBHI20Q", data)
    if fields[0] != 1 or fields[1] != 0 or fields[2] != 0 or fields[3] != 0:
        return None
    values = fields[4:]
    return dict(zip(RESULT_SUMMARY_NAMES, values))


def result_record_event(record):
    """Return event fields and payload carried by one event record."""
    data = bytes.fromhex(record["data_hex"]) if record["data_hex"] else b""
    return {
        "kind": record["kind"],
        "status": record["event_status"],
        "op": record["op"],
        "instance": record["instance"],
        "run": record["run"],
        "source": record["source"],
        "seq": record["event_seq"],
        "data": data,
    }


def result_record_owner(record):
    """Decode the eight-byte owner thread identifier from record data."""
    data = bytes.fromhex(record["data_hex"]) if record["data_hex"] else b""
    if len(data) != 8:
        return None
    return struct.unpack(">Q", data)[0]


def result_check_frame(record, label, failures):
    """Check that a record frame matches its recorded event fields."""
    if not record["frame_hex"]:
        return
    try:
        frame = bytes.fromhex(record["frame_hex"])
    except ValueError:
        failures.append("{} invalid frame hex".format(label))
        return
    decoded = decode_event_frame(frame)
    event = result_record_event(record)
    if decoded is None or any(
        decoded[key] != event[key]
        for key in (
            "kind",
            "status",
            "op",
            "instance",
            "run",
            "source",
            "seq",
            "data",
        )
    ):
        failures.append("{} frame/record field mismatch".format(label))


def result_verify_prefix(
    role, records, vectors, expected_verdicts, failures
):
    """Verify the leading shared decode vector battery of one process."""
    if len(records) < len(vectors):
        failures.append("{} event file shorter than decode vectors".format(role))
        return
    prefix = records[: len(vectors)]
    if not all(record["operation"] == "decode" for record in prefix):
        failures.append("{} initial events are not decode vectors".format(role))
        return
    ok, verdicts = check_decode_vectors(
        role, prefix, vectors, expected_verdicts
    )
    if not ok:
        failures.append("{} decode vector checks failed".format(role))
    if verdicts != expected_verdicts:
        failures.append(
            "{} decode verdicts {} != expected {}".format(
                role, verdicts, expected_verdicts
            )
        )


def result_expected_ctrl_reply(action, first_start_done):
    """Return expected reply result, state and run for one action."""
    if action == RESULT_ACTION_START:
        run = RESULT_RUN_TWO if first_start_done else RESULT_RUN_ONE
        return RESULT_REPLY_OK, RESULT_STATE_RUNNING, run
    if action == RESULT_ACTION_STOP:
        return RESULT_REPLY_OK, RESULT_STATE_IDLE, 0
    return RESULT_REPLY_OK, RESULT_STATE_IDLE, 0


def result_expected_s05_targets(seq):
    """Return S05 batch-one targets for one sequence number."""
    index = seq - RESULT_S05_BATCH1_SEQ0
    count = RESULT_S05_COUNTS[index]
    base = RESULT_S05_TARGET_BASE + (index * RESULT_S05_TARGET_STEP)
    return [base + offset for offset in range(count)]


def write_result_profile(path, case_name, vectors):
    """Create the shared S02/S05/S07 profile with template and vectors."""
    template = struct.pack(
        ">BBBBQ", 1, RESULT_ACTION_START, 0, 0, 0
    )
    if case_name == "S02":
        count = RESULT_S02_CONTROL_REQUESTS
    elif case_name == "S07":
        count = S07_TOTAL_OBSERVATIONS
    else:
        count = 0
    lines = [
        "case={}".format(case_name),
        "source={}".format(RESULT_SOURCE),
        "count={}".format(count),
        "input_bytes={}".format(RESULT_CONTROL_REQUEST_BYTES),
        "output_bytes={}".format(RESULT_CONTROL_REPLY_BYTES),
        "interval_ms=0",
        "processing_ms=0",
        "pause_at=-1",
        "payload_hex={}".format(template.hex()),
    ]
    for vector in vectors:
        lines.append("vector_hex={}".format(vector.hex()))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def verify_s02_events(
    host_events, card_events, vectors, expected_verdicts, host_path, card_path
):
    """Validate all S02 generation, send, receive and adoption records."""
    failures = []
    for index, record in enumerate(host_events):
        record["_index"] = index
    for index, record in enumerate(card_events):
        record["_index"] = index

    def check(condition, message):
        if not condition:
            failures.append(message)
        return condition

    def find(records, operation):
        return [r for r in records if r["operation"] == operation]

    result_verify_prefix(
        "host", host_events, vectors, expected_verdicts, failures
    )
    result_verify_prefix(
        "card", card_events, vectors, expected_verdicts, failures
    )

    expected_obs = [
        (RESULT_EARLY_SEQ, RESULT_RUN_EARLY, 1, RESULT_STATUS_OK, [RESULT_EARLY_TARGET]),
        (100, RESULT_RUN_ONE, 1, RESULT_STATUS_OK, [11, 12]),
        (101, RESULT_RUN_ONE, 1, RESULT_STATUS_OK, []),
        (102, RESULT_RUN_ONE, 1, RESULT_STATUS_OK, []),
        (103, RESULT_RUN_ONE, 1, RESULT_STATUS_OK, [31, 32, 33]),
        (RESULT_FAILURE_SEQ, RESULT_RUN_ONE, 1, RESULT_STATUS_FAILED, []),
        (RESULT_SOURCE_SEQ, RESULT_RUN_ONE, RESULT_WRONG_SOURCE, RESULT_STATUS_OK, [RESULT_WRONG_SOURCE_TARGET]),
        (RESULT_STALE_ONE_SEQ, RESULT_RUN_ONE, 1, RESULT_STATUS_OK, [RESULT_STALE_ONE_TARGET]),
        (RESULT_STALE_TWO_SEQ, RESULT_RUN_ONE, 1, RESULT_STATUS_OK, [RESULT_STALE_TWO_TARGET]),
        (RESULT_BATCH2_SEQ0, RESULT_RUN_TWO, 1, RESULT_STATUS_OK, [41, 42]),
        (RESULT_BATCH2_SEQ0 + 1, RESULT_RUN_TWO, 1, RESULT_STATUS_OK, []),
    ]

    def check_obs_record(record, expected, label, with_frame):
        seq, run, source, status, targets = expected
        event = result_record_event(record)
        payload = decode_result_observation(event["data"])
        check(
            event["kind"] == RESULT_KIND_OBSERVATION
            and event["op"] == RESULT_OP_RESULT
            and event["instance"] == RESULT_INSTANCE
            and event["run"] == run
            and event["source"] == source
            and event["seq"] == seq
            and event["status"] == status,
            "{} header mismatch: {}".format(label, event),
        )
        check(
            payload is not None and payload["targets"] == targets,
            "{} payload mismatch: {}".format(label, payload),
        )
        if with_frame:
            result_check_frame(record, label, failures)

    # Card checks.
    card_open_ctrl = find(card_events, "open_ctrl")
    card_open_result = find(card_events, "open_result")
    card_close_ctrl = find(card_events, "close_ctrl")
    card_close_result = find(card_events, "close_result")
    card_ready = find(card_events, "ready")
    check(len(card_open_ctrl) == 1 and card_open_ctrl[0]["status"] == 0, "card open_ctrl")
    check(len(card_open_result) == 1 and card_open_result[0]["status"] == 0, "card open_result")
    check(len(card_close_ctrl) == 1 and card_close_ctrl[0]["status"] == 0, "card close_ctrl")
    check(len(card_close_result) == 1 and card_close_result[0]["status"] == 0, "card close_result")
    check(len(card_ready) == 1 and card_ready[0]["status"] == 0, "card ready")
    if card_ready and card_open_ctrl and card_open_result:
        check(
            card_ready[0]["_index"] > card_open_ctrl[0]["_index"]
            and card_ready[0]["_index"] > card_open_result[0]["_index"],
            "card ready not after opens",
        )
    card_generates = find(card_events, "generate")
    card_sends = find(card_events, "send")
    card_recvs = find(card_events, "recv")
    card_replies = find(card_events, "reply")
    check(len(card_generates) == len(expected_obs), "card generate count {} != {}".format(len(card_generates), len(expected_obs)))
    check(len(card_sends) == len(expected_obs), "card send count {} != {}".format(len(card_sends), len(expected_obs)))
    for index, expected in enumerate(expected_obs):
        if index < len(card_generates):
            gen = card_generates[index]
            check_obs_record(gen, expected, "card generate {}".format(index), False)
            check(gen["len"] == 8 + (8 * len(expected[4])), "card generate {} len".format(index))
        if index < len(card_sends):
            snd = card_sends[index]
            check_obs_record(snd, expected, "card send {}".format(index), True)
            check(snd["status"] == 0, "card send {} status".format(index))
            check(snd["len"] == len(bytes.fromhex(snd["frame_hex"])), "card send {} len".format(index))
        if index < len(card_generates) and index < len(card_sends):
            check(
                card_sends[index]["_index"] > card_generates[index]["_index"],
                "card send {} precedes generate".format(index),
            )
            check(
                card_sends[index]["frame_hex"]
                and result_record_event(card_sends[index])["data"]
                == result_record_event(card_generates[index])["data"],
                "card send {} data does not match generate".format(index),
            )
    check(len(card_recvs) == RESULT_S02_CONTROL_REQUESTS, "card CTRL recv count {} != {}".format(len(card_recvs), RESULT_S02_CONTROL_REQUESTS))
    check(len(card_replies) == RESULT_S02_CONTROL_REQUESTS, "card CTRL reply count {} != {}".format(len(card_replies), RESULT_S02_CONTROL_REQUESTS))
    expected_card_actions = [
        RESULT_ACTION_START,
        RESULT_ACTION_STOP,
        RESULT_ACTION_START,
        RESULT_ACTION_STOP,
    ]
    for index in range(min(len(card_recvs), len(card_replies), len(expected_card_actions))):
        recv = card_recvs[index]
        reply = card_replies[index]
        event = result_record_event(recv)
        req = decode_result_control_request(event["data"])
        check(
            event["kind"] == KIND_REQUEST
            and event["op"] == RESULT_ACTION_OPS[expected_card_actions[index]]
            and event["seq"] == index
            and event["instance"] == RESULT_INSTANCE
            and event["source"] == RESULT_SOURCE
            and event["status"] == 0
            and req is not None
            and req["action"] == expected_card_actions[index]
            and req["command_id"] == index,
            "card CTRL request {} mismatch".format(index),
        )
        result_check_frame(recv, "card CTRL recv {}".format(index), failures)
        reply_event = result_record_event(reply)
        reply_payload = decode_result_control_reply(reply_event["data"])
        first_start = index >= 2
        expected_result, expected_state, expected_run = result_expected_ctrl_reply(
            expected_card_actions[index], first_start
        )
        check(
            reply_event["kind"] == KIND_REPLY
            and reply_event["op"] == RESULT_ACTION_OPS[expected_card_actions[index]]
            and reply_event["seq"] == index
            and reply_event["instance"] == RESULT_INSTANCE
            and reply_event["source"] == RESULT_SOURCE
            and reply_event["status"] == expected_result
            and reply_payload is not None
            and reply_payload["result"] == expected_result
            and reply_payload["action"] == expected_card_actions[index]
            and reply_payload["state"] == expected_state
            and reply_payload["run"] == expected_run
            and reply_payload["command_id"] == index
            and reply_payload["instance"] == RESULT_INSTANCE,
            "card CTRL reply {} mismatch".format(index),
        )
        result_check_frame(reply, "card CTRL reply {}".format(index), failures)
        check(reply["status"] == 0, "card CTRL reply {} status".format(index))
    if card_sends and card_recvs:
        check(
            card_sends[0]["_index"] < card_recvs[0]["_index"],
            "card early result not sent before first CTRL request",
        )
    if len(card_generates) > 7 and len(card_replies) > 2:
        check(
            card_generates[7]["_index"] > card_replies[1]["_index"],
            "card stale 106 generated before STOP reply",
        )
        check(
            card_generates[8]["_index"] > card_replies[2]["_index"],
            "card stale 107 generated before second START reply",
        )

    # Host checks.
    host_open_result = find(host_events, "open_result")
    host_open_ctrl = find(host_events, "open_ctrl")
    host_close_ctrl = find(host_events, "close_ctrl")
    host_close_result = find(host_events, "close_result")
    check(len(host_open_result) == 1 and host_open_result[0]["status"] == 0, "host open_result")
    check(len(host_open_ctrl) == 1 and host_open_ctrl[0]["status"] == 0, "host open_ctrl")
    check(len(host_close_ctrl) == 1 and host_close_ctrl[0]["status"] == 0, "host close_ctrl")
    check(len(host_close_result) == 1 and host_close_result[0]["status"] == 0, "host close_result")
    host_sends = [r for r in find(host_events, "send") if r["kind"] == KIND_REQUEST]
    host_ctrl_recvs = [r for r in find(host_events, "recv") if r["kind"] == KIND_REPLY]
    host_obs_recvs = [r for r in find(host_events, "recv") if r["kind"] == RESULT_KIND_OBSERVATION]
    check(len(host_sends) == RESULT_S02_CONTROL_REQUESTS, "host CTRL send count {} != {}".format(len(host_sends), RESULT_S02_CONTROL_REQUESTS))
    check(len(host_ctrl_recvs) == RESULT_S02_CONTROL_REQUESTS, "host CTRL recv count {} != {}".format(len(host_ctrl_recvs), RESULT_S02_CONTROL_REQUESTS))
    if host_open_result and host_open_ctrl and host_sends:
        check(
            host_open_result[0]["_index"] < host_open_ctrl[0]["_index"]
            < host_sends[0]["_index"],
            "host open order must be RESULT then CTRL then START",
        )
    for index, send in enumerate(host_sends):
        event = result_record_event(send)
        req = decode_result_control_request(event["data"])
        check(
            event["op"] == RESULT_ACTION_OPS[expected_card_actions[index]]
            and event["seq"] == index
            and event["instance"] == RESULT_INSTANCE
            and event["source"] == RESULT_SOURCE
            and req is not None
            and req["action"] == expected_card_actions[index]
            and req["command_id"] == index
            and send["status"] == 0,
            "host CTRL send {} mismatch".format(index),
        )
        result_check_frame(send, "host CTRL send {}".format(index), failures)
        if index < len(card_recvs):
            check(
                send["frame_hex"] == card_recvs[index]["frame_hex"]
                and send["data_hex"] == card_recvs[index]["data_hex"],
                "host CTRL send {} differs from card recv".format(index),
            )
    for index, recv in enumerate(host_ctrl_recvs):
        event = result_record_event(recv)
        payload = decode_result_control_reply(event["data"])
        first_start = index >= 2
        expected_result, expected_state, expected_run = result_expected_ctrl_reply(
            expected_card_actions[index], first_start
        )
        check(
            event["op"] == RESULT_ACTION_OPS[expected_card_actions[index]]
            and event["seq"] == index
            and event["status"] == expected_result
            and payload is not None
            and payload["result"] == expected_result
            and payload["state"] == expected_state
            and payload["run"] == expected_run
            and payload["command_id"] == index
            and recv["status"] == 0,
            "host CTRL recv {} mismatch".format(index),
        )
        result_check_frame(recv, "host CTRL recv {}".format(index), failures)
        if index < len(card_replies):
            check(
                recv["frame_hex"] == card_replies[index]["frame_hex"]
                and recv["data_hex"] == card_replies[index]["data_hex"],
                "host CTRL recv {} differs from card reply".format(index),
            )

    check(len(host_obs_recvs) == len(expected_obs), "host observation recv count {} != {}".format(len(host_obs_recvs), len(expected_obs)))
    for index, expected in enumerate(expected_obs):
        if index < len(host_obs_recvs):
            recv = host_obs_recvs[index]
            event = result_record_event(recv)
            seq, run, source, status, targets = expected
            payload = decode_result_observation(event["data"])
            check(
                recv["status"] == 0
                and event["kind"] == RESULT_KIND_OBSERVATION
                and event["run"] == run
                and event["source"] == source
                and event["seq"] == seq
                and event["status"] == status
                and payload is not None
                and payload["targets"] == targets,
                "host observation recv {} mismatch".format(index),
            )
            result_check_frame(recv, "host observation recv {}".format(index), failures)
            if index < len(card_sends):
                check(
                    recv["frame_hex"] == card_sends[index]["frame_hex"]
                    and recv["data_hex"] == card_sends[index]["data_hex"],
                    "host observation recv {} differs from card send".format(index),
                )

    reject_pre_start = find(host_events, "reject_pre_start")
    reject_failure = find(host_events, "reject_failure")
    reject_source = find(host_events, "reject_source")
    reject_stale = find(host_events, "reject_stale")
    reject_seq = find(host_events, "reject_seq")
    reject_decode = find(host_events, "reject_decode")
    reject_instance = find(host_events, "reject_instance")
    activates = find(host_events, "activate")
    revokes = find(host_events, "revoke")
    timeout_events = find(host_events, "timeout")
    adopts = find(host_events, "adopt")
    observe_a = find(host_events, "observe_a")
    observe_b = find(host_events, "observe_b")

    check(len(reject_pre_start) == 1, "host pre-start reject count {} != 1".format(len(reject_pre_start)))
    if reject_pre_start:
        check_obs_record(reject_pre_start[0], expected_obs[0], "host reject_pre_start", True)
        check(
            reject_pre_start[0]["_index"] < host_sends[0]["_index"],
            "pre-start frame rejected after START send",
        )
    check(len(reject_failure) == 1, "host failure reject count {} != 1".format(len(reject_failure)))
    if reject_failure:
        check_obs_record(reject_failure[0], expected_obs[5], "host reject_failure", True)
    check(len(reject_source) == 1, "host source reject count {} != 1".format(len(reject_source)))
    if reject_source:
        check_obs_record(reject_source[0], expected_obs[6], "host reject_source", True)
    check(len(reject_stale) == 2, "host stale reject count {} != 2".format(len(reject_stale)))
    if len(reject_stale) == 2:
        check_obs_record(reject_stale[0], expected_obs[7], "host reject_stale 0", True)
        check_obs_record(reject_stale[1], expected_obs[8], "host reject_stale 1", True)
        check(
            reject_stale[0]["_index"] < host_sends[2]["_index"],
            "stale 106 rejected after second START send",
        )
        if activates:
            check(
                reject_stale[1]["_index"] > activates[-1]["_index"],
                "stale 107 rejected before second activate",
            )
    for label, records in (
        ("reject_seq", reject_seq),
        ("reject_decode", reject_decode),
        ("reject_instance", reject_instance),
    ):
        check(not records, "unexpected host {} count {}".format(label, len(records)))

    check(len(activates) == 2, "host activate count {} != 2".format(len(activates)))
    if len(activates) == 2:
        ev0 = result_record_event(activates[0])
        ev1 = result_record_event(activates[1])
        check(
            ev0["run"] == RESULT_RUN_ONE and ev0["seq"] == 0
            and ev1["run"] == RESULT_RUN_TWO and ev1["seq"] == 2,
            "host activate fields mismatch",
        )
        if host_ctrl_recvs:
            check(
                host_ctrl_recvs[0]["_index"] < activates[0]["_index"]
                and host_ctrl_recvs[2]["_index"] < activates[1]["_index"],
                "activate before START reply",
            )
    check(len(revokes) == 2, "host revoke count {} != 2".format(len(revokes)))
    if len(revokes) == 2 and len(host_sends) == 4:
        ev0 = result_record_event(revokes[0])
        ev1 = result_record_event(revokes[1])
        check(
            ev0["run"] == RESULT_RUN_ONE and ev0["seq"] == 1
            and ev1["run"] == RESULT_RUN_TWO and ev1["seq"] == 3,
            "host revoke fields mismatch",
        )
        check(
            revokes[0]["_index"] < host_sends[1]["_index"],
            "revoke run 5 not before STOP",
        )
        check(
            revokes[1]["_index"] < host_sends[3]["_index"],
            "revoke run 6 not before final STOP",
        )
    check(len(timeout_events) == 1, "host timeout count {} != 1".format(len(timeout_events)))
    if timeout_events:
        check(
            timeout_events[0]["status"] == -3,
            "host timeout status {} != -3".format(timeout_events[0]["status"]),
        )
        if host_sends and revokes:
            check(
                timeout_events[0]["_index"] > reject_source[0]["_index"]
                if reject_source
                else False,
                "timeout before wrong-source frame",
            )
            check(
                timeout_events[0]["_index"] < host_sends[1]["_index"],
                "timeout after STOP send",
            )
            check(
                timeout_events[0]["_index"] < revokes[0]["_index"],
                "timeout after revoke",
            )
        if card_generates and card_recvs and card_replies:
            check(
                card_generates[7]["_index"] > card_recvs[1]["_index"]
                and card_generates[7]["_index"] > card_replies[1]["_index"],
                "card emitted frame during timeout window",
            )

    check(len(adopts) == 6, "host adopt count {} != 6".format(len(adopts)))
    batch1_adopts = []
    batch2_adopts = []
    for index, record in enumerate(adopts):
        event = result_record_event(record)
        payload = decode_result_observation(event["data"])
        targets = [] if payload is None else payload["targets"]
        check(
            event["source"] == RESULT_SOURCE
            and event["instance"] == RESULT_INSTANCE
            and event["status"] == RESULT_STATUS_OK,
            "host adopt {} header mismatch".format(index),
        )
        result_check_frame(record, "host adopt {}".format(index), failures)
        if event["run"] == RESULT_RUN_ONE:
            batch1_adopts.append((event["seq"], targets, index))
        elif event["run"] == RESULT_RUN_TWO:
            batch2_adopts.append((event["seq"], targets, index))
        else:
            failures.append("host adopt {} unexpected run {}".format(index, event["run"]))
    batch1_counts = [len(targets) for _, targets, _ in batch1_adopts]
    batch1_seqs = [seq for seq, _, _ in batch1_adopts]
    check(
        batch1_seqs == [100, 101, 102, 103],
        "host batch1 adopted seqs {} != [100, 101, 102, 103]".format(batch1_seqs),
    )
    check(
        batch1_counts == [2, 0, 0, 3],
        "Result.Empty assertion counts == [2,0,0,3] failed: {}".format(batch1_counts),
    )
    check(
        len(batch1_seqs) == 4
        and batch1_seqs[1] != batch1_seqs[2]
        and batch1_seqs == sorted(set(batch1_seqs)),
        "Result.Empty assertion seq[1] != seq[2] failed: {}".format(batch1_seqs),
    )
    check(
        [(seq, targets) for seq, targets, _ in batch2_adopts]
        == [(RESULT_BATCH2_SEQ0, [41, 42]), (RESULT_BATCH2_SEQ0 + 1, [])],
        "host batch2 adopted observations mismatch: {}".format(
            [(seq, targets) for seq, targets, _ in batch2_adopts]
        ),
    )

    expected_adopt_pairs = {
        (RESULT_RUN_ONE, 100),
        (RESULT_RUN_ONE, 101),
        (RESULT_RUN_ONE, 102),
        (RESULT_RUN_ONE, 103),
        (RESULT_RUN_TWO, 200),
        (RESULT_RUN_TWO, 201),
    }
    stale_deliveries = 0
    for label, observe in (("observe_a", observe_a), ("observe_b", observe_b)):
        check(len(observe) == len(adopts), "{} count {} != adopt count {}".format(label, len(observe), len(adopts)))
        for index, record in enumerate(observe):
            event = result_record_event(record)
            pair = (event["run"], event["seq"])
            result_check_frame(record, "{} {}".format(label, index), failures)
            if pair not in expected_adopt_pairs:
                stale_deliveries += 1
            if index < len(adopts):
                check(
                    record["frame_hex"] == adopts[index]["frame_hex"]
                    and record["data_hex"] == adopts[index]["data_hex"],
                    "{} {} differs from adopt {}".format(label, index, index),
                )
    check(
        stale_deliveries == 0,
        "Result.Empty assertion stale_deliveries == 0 failed: {}".format(stale_deliveries),
    )
    if activates and revokes:
        for label, observe in (("observe_a", observe_a), ("observe_b", observe_b)):
            for record in observe:
                event = result_record_event(record)
                if event["run"] == RESULT_RUN_ONE:
                    check(
                        record["_index"] < revokes[0]["_index"],
                        "{} delivered run 5 after revoke".format(label),
                    )
                else:
                    check(
                        record["_index"] > activates[1]["_index"]
                        and record["_index"] < revokes[1]["_index"],
                        "{} delivered run 6 outside active window".format(label),
                    )

    summary_records = find(host_events, "summary")
    check(len(summary_records) == 1, "host summary count {} != 1".format(len(summary_records)))
    summary = None
    if summary_records:
        summary = decode_result_summary(
            bytes.fromhex(summary_records[0]["data_hex"])
        )
        check(summary is not None, "host summary decode failed")
    if summary is not None:
        expected_summary = {
            "adoptedTotal": 6,
            "batch1Adopted": 4,
            "batch1EmptyAdopted": 2,
            "failureRejected": 1,
            "staleRejected": 2,
            "preStartRejected": 1,
            "sourceRejected": 1,
            "seqRejected": 0,
            "staleDeliveries": 0,
            "observerADeliveries": 6,
            "observerBDeliveries": 6,
            "timeoutEvents": 1,
            "batch2Adopted": 2,
            "batch2StaleRejected": 1,
            "revokes": 2,
            "controlRequests": 4,
            "queriesTotal": 0,
            "queriesDuringClose": 0,
            "resultOpens": 1,
            "resultCloses": 1,
        }
        for key, value in expected_summary.items():
            check(
                summary[key] == value,
                "host summary {} {} != {}".format(key, summary[key], value),
            )

    if failures:
        for item in failures:
            print("FAIL: T021 S02 {}".format(item))
        return False
    print(
        "CASE T021.Result.Empty: counts={} seq={} seq[1]!=seq[2]={} "
        "stale_deliveries={} failure_rejected={} timeout_status=-3 "
        "empty_adopted={}".format(
            batch1_counts,
            batch1_seqs,
            str(batch1_seqs[1] != batch1_seqs[2]).lower(),
            stale_deliveries,
            len(reject_failure),
            batch1_counts.count(0),
        )
    )
    print(
        "CASE T021.S02.Observers: observers=2 adopt={} observe_a={} "
        "observe_b={} observer_deliveries={}/{}".format(
            len(adopts),
            len(observe_a),
            len(observe_b),
            summary["observerADeliveries"],
            summary["observerBDeliveries"],
        )
    )
    print(
        "CASE T021.S02.Injections: failure_seq={} wrong_source_seq={} "
        "stale_seqs={} timeout_seq=-3 pre_start_seq={} "
        "batch1_empty_seqs={}".format(
            RESULT_FAILURE_SEQ,
            RESULT_SOURCE_SEQ,
            [r["event_seq"] for r in reject_stale],
            RESULT_EARLY_SEQ,
            [s for s in batch1_seqs if s in (101, 102)],
        )
    )
    print(
        "CASE T021.S02.Ordering: open_result_before_ctrl=true "
        "pre_start_before_start=true revoke_before_stop=true "
        "timeout_before_stop=true card_stale_after_reply=true "
        "batch2_adopted={} stale_deliveries={}".format(
            summary["batch2Adopted"], stale_deliveries
        )
    )
    print("CASE T021.S02.Events: host={} card={}".format(host_path, card_path))
    return True


def verify_s05_events(
    host_events, card_events, vectors, expected_verdicts, host_path, card_path
):
    """Validate S05 concurrent CTRL queries and RESULT close/reopen."""
    failures = []
    for index, record in enumerate(host_events):
        record["_index"] = index
    for index, record in enumerate(card_events):
        record["_index"] = index

    def check(condition, message):
        if not condition:
            failures.append(message)
        return condition

    def find(records, operation):
        return [r for r in records if r["operation"] == operation]

    result_verify_prefix(
        "host", host_events, vectors, expected_verdicts, failures
    )
    result_verify_prefix(
        "card", card_events, vectors, expected_verdicts, failures
    )

    # Owner and open/close structure on both processes.
    host_open_ctrl = find(host_events, "open_ctrl")
    host_close_ctrl = find(host_events, "close_ctrl")
    host_open_result = find(host_events, "open_result")
    host_close_result = find(host_events, "close_result")
    card_open_ctrl = find(card_events, "open_ctrl")
    card_close_ctrl = find(card_events, "close_ctrl")
    card_open_result = find(card_events, "open_result")
    card_close_result = find(card_events, "close_result")
    card_ready = find(card_events, "ready")
    check(len(host_open_ctrl) == 1 and host_open_ctrl[0]["status"] == 0, "host open_ctrl")
    check(len(host_close_ctrl) == 1 and host_close_ctrl[0]["status"] == 0, "host close_ctrl")
    check(len(host_open_result) == 2 and all(r["status"] == 0 for r in host_open_result), "host open_result count/status")
    check(len(host_close_result) == 2 and all(r["status"] == 0 for r in host_close_result), "host close_result count/status")
    check(len(card_open_ctrl) == 1 and card_open_ctrl[0]["status"] == 0, "card open_ctrl")
    check(len(card_close_ctrl) == 1 and card_close_ctrl[0]["status"] == 0, "card close_ctrl")
    check(len(card_open_result) == 1 and card_open_result[0]["status"] == 0, "card open_result")
    check(len(card_close_result) == 1 and card_close_result[0]["status"] == 0, "card close_result")
    check(len(card_ready) == 1 and card_ready[0]["status"] == 0, "card ready")
    if card_ready and card_open_ctrl and card_open_result:
        check(
            card_ready[0]["_index"] > card_open_ctrl[0]["_index"]
            and card_ready[0]["_index"] > card_open_result[0]["_index"],
            "card ready not after opens",
        )
    host_ctrl_owner = None
    host_result_owner = None
    if host_open_ctrl and host_close_ctrl:
        open_owner = result_record_owner(host_open_ctrl[0])
        close_owner = result_record_owner(host_close_ctrl[0])
        host_ctrl_owner = open_owner
        check(
            open_owner is not None and open_owner == close_owner,
            "host CTRL owner mismatch {} / {}".format(open_owner, close_owner),
        )
    if len(host_open_result) == 2 and len(host_close_result) == 2:
        owners = [result_record_owner(r) for r in host_open_result] + [
            result_record_owner(r) for r in host_close_result
        ]
        host_result_owner = owners[0]
        check(
            all(owner is not None for owner in owners)
            and len(set(owners)) == 1,
            "host RESULT owner mismatch {}".format(owners),
        )
    check(
        host_ctrl_owner is not None
        and host_result_owner is not None
        and host_ctrl_owner != host_result_owner,
        "host CTRL/RESULT owners not distinct",
    )
    if len(host_open_result) == 2 and len(host_close_result) == 2:
        check(
            host_open_result[0]["_index"] < host_close_result[0]["_index"]
            < host_open_result[1]["_index"] < host_close_result[1]["_index"],
            "host RESULT open/close/reopen order mismatch",
        )
    card_ctrl_owner = None
    card_result_owner = None
    if card_open_ctrl and card_close_ctrl:
        open_owner = result_record_owner(card_open_ctrl[0])
        close_owner = result_record_owner(card_close_ctrl[0])
        card_ctrl_owner = open_owner
        check(
            open_owner is not None and open_owner == close_owner,
            "card CTRL owner mismatch",
        )
    if card_open_result and card_close_result:
        open_owner = result_record_owner(card_open_result[0])
        close_owner = result_record_owner(card_close_result[0])
        card_result_owner = open_owner
        check(
            open_owner is not None and open_owner == close_owner,
            "card RESULT owner mismatch",
        )
    check(
        card_ctrl_owner is not None
        and card_result_owner is not None
        and card_ctrl_owner != card_result_owner,
        "card CTRL/RESULT owners not distinct",
    )

    # CTRL request/reply association and state machine.
    host_sends = [r for r in find(host_events, "send") if r["kind"] == KIND_REQUEST]
    host_ctrl_recvs = [r for r in find(host_events, "recv") if r["kind"] == KIND_REPLY]
    card_recvs = find(card_events, "recv")
    card_replies = find(card_events, "reply")
    check(len(host_sends) >= 8, "host CTRL send count {} too small".format(len(host_sends)))
    check(len(host_sends) == len(host_ctrl_recvs), "host CTRL send/recv count mismatch")
    check(len(host_sends) == len(card_recvs), "host sends {} != card recvs {}".format(len(host_sends), len(card_recvs)))
    check(len(card_replies) == len(card_recvs), "card reply/recv count mismatch")
    host_actions = []
    for index, send in enumerate(host_sends):
        event = result_record_event(send)
        req = decode_result_control_request(event["data"])
        check(
            send["status"] == 0
            and event["kind"] == KIND_REQUEST
            and event["seq"] == index
            and event["instance"] == RESULT_INSTANCE
            and event["source"] == RESULT_SOURCE
            and req is not None
            and req["command_id"] == index
            and event["op"] == RESULT_ACTION_OPS.get(req["action"]),
            "host CTRL send {} mismatch".format(index),
        )
        result_check_frame(send, "host CTRL send {}".format(index), failures)
        if req is not None:
            host_actions.append(req["action"])
        if index < len(card_recvs):
            check(
                send["frame_hex"] == card_recvs[index]["frame_hex"]
                and send["data_hex"] == card_recvs[index]["data_hex"],
                "host send {} differs from card recv {}".format(index, index),
            )
    expected_state = RESULT_STATE_IDLE
    expected_run = 0
    starts_seen = 0
    for index, action in enumerate(host_actions):
        if action == RESULT_ACTION_START:
            expected_run = RESULT_RUN_ONE if starts_seen == 0 else RESULT_RUN_TWO
            starts_seen += 1
            expected_state = RESULT_STATE_RUNNING
        elif action == RESULT_ACTION_STOP:
            expected_state = RESULT_STATE_IDLE
            expected_run = 0
        if index < len(host_ctrl_recvs):
            recv = host_ctrl_recvs[index]
            event = result_record_event(recv)
            reply = decode_result_control_reply(event["data"])
            expect_result = RESULT_REPLY_OK
            check(
                recv["status"] == 0
                and event["kind"] == KIND_REPLY
                and event["seq"] == index
                and event["instance"] == RESULT_INSTANCE
                and event["source"] == RESULT_SOURCE
                and event["status"] == expect_result
                and reply is not None
                and reply["result"] == expect_result
                and reply["action"] == action
                and reply["command_id"] == index
                and reply["instance"] == RESULT_INSTANCE
                and reply["state"] == expected_state
                and reply["run"] == expected_run,
                "host CTRL recv {} mismatch event={} reply={}".format(index, event, reply),
            )
            result_check_frame(recv, "host CTRL recv {}".format(index), failures)
        if index < len(card_replies):
            reply_record = card_replies[index]
            check(
                reply_record["status"] == 0
                and result_record_event(reply_record)["status"] == RESULT_REPLY_OK,
                "card CTRL reply {} status".format(index),
            )
            result_check_frame(reply_record, "card CTRL reply {}".format(index), failures)
            if index < len(host_ctrl_recvs):
                check(
                    reply_record["frame_hex"] == host_ctrl_recvs[index]["frame_hex"]
                    and reply_record["data_hex"] == host_ctrl_recvs[index]["data_hex"],
                    "card reply {} differs from host recv".format(index),
                )
    check(starts_seen == 2, "host START count {} != 2".format(starts_seen))
    check(host_actions.count(RESULT_ACTION_STOP) == 2, "host STOP count != 2")
    stop_indices = [i for i, action in enumerate(host_actions) if action == RESULT_ACTION_STOP]
    start_indices = [i for i, action in enumerate(host_actions) if action == RESULT_ACTION_START]
    check(
        len(stop_indices) == 2
        and stop_indices[0] < start_indices[1] < stop_indices[1],
        "host ACTION sequence mismatch {}".format(host_actions),
    )
    check(
        host_actions[0] == RESULT_ACTION_QUERY
        and host_actions[-1] == RESULT_ACTION_STOP
        and host_actions[-2] == RESULT_ACTION_QUERY,
        "host initial/final QUERY/STOP placement mismatch",
    )

    # Query records and close-window association.
    queries = find(host_events, "query")
    query_actions = [i for i, action in enumerate(host_actions) if action == RESULT_ACTION_QUERY]
    check(len(queries) == len(query_actions), "query record count {} != QUERY sends {}".format(len(queries), len(query_actions)))
    closed_query_command_ids = []
    for index, record in enumerate(queries):
        event = result_record_event(record)
        decoded = decode_result_query_record(event["data"])
        check(
            record["status"] == 0
            and event["op"] == RESULT_OP_QUERY
            and event["seq"] == query_actions[index]
            and event["instance"] == RESULT_INSTANCE
            and event["source"] == RESULT_SOURCE
            and decoded is not None,
            "query {} record mismatch".format(index),
        )
        if decoded is not None:
            reply = decoded["reply"]
            check(
                decoded["query_index"] == index
                and decoded["owner"] == host_ctrl_owner
                and reply["command_id"] == query_actions[index]
                and reply["action"] == RESULT_ACTION_QUERY
                and reply["result"] == RESULT_REPLY_OK
                and reply["instance"] == RESULT_INSTANCE
                and event["run"] == reply["run"]
                and event["status"] == reply["result"],
                "query {} association mismatch: {}".format(index, decoded),
            )
            if query_actions[index] < len(host_ctrl_recvs):
                recv_event = result_record_event(
                    host_ctrl_recvs[query_actions[index]]
                )
                recv_reply = decode_result_control_reply(recv_event["data"])
                check(
                    recv_reply == reply,
                    "query {} record != host recv reply".format(index),
                )
            if decoded["closed_window"]:
                closed_query_command_ids.append(reply["command_id"])
                check(
                    reply["state"] == RESULT_STATE_RUNNING
                    and reply["run"] == RESULT_RUN_ONE,
                    "closed-window query {} not RUNNING/5: {}".format(index, reply),
                )
    check(
        len(closed_query_command_ids) >= RESULT_S05_CLOSE_QUERIES,
        "closed-window query count {} < {}".format(
            len(closed_query_command_ids), RESULT_S05_CLOSE_QUERIES
        ),
    )
    if len(host_close_result) == 2 and len(host_open_result) == 2:
        close_one = host_close_result[0]["_index"]
        open_two = host_open_result[1]["_index"]
        closed_before_open = [
            record for record in queries
            if record["_index"] > close_one and record["_index"] < open_two
        ]
        check(
            len(closed_before_open) >= RESULT_S05_CLOSE_QUERIES,
            "queries between RESULT close and reopen {} < {}".format(
                len(closed_before_open), RESULT_S05_CLOSE_QUERIES
            ),
        )
        for record in queries:
            if record["_index"] < close_one:
                continue
            if record["_index"] < open_two:
                continue
            event = result_record_event(record)
            decoded = decode_result_query_record(event["data"])
            if decoded is not None and decoded["closed_window"]:
                check(
                    record["_index"] < open_two,
                    "closed-window query logged after reopen: index {}".format(record["_index"]),
                )
    if stop_indices:
        switch_stop_command = stop_indices[0]
        check(
            all(
                command_id < switch_stop_command
                for command_id in closed_query_command_ids
            ),
            "closed-window query command ids {} not before switch STOP {}".format(
                closed_query_command_ids, switch_stop_command
            ),
        )

    # Host observation qualification.
    activates = find(host_events, "activate")
    revokes = find(host_events, "revoke")
    check(len(activates) == 2, "host activate count {} != 2".format(len(activates)))
    check(len(revokes) == 2, "host revoke count {} != 2".format(len(revokes)))
    if len(activates) == 2 and len(revokes) == 2 and len(stop_indices) == 2:
        ev0 = result_record_event(activates[0])
        ev1 = result_record_event(activates[1])
        rv0 = result_record_event(revokes[0])
        rv1 = result_record_event(revokes[1])
        check(
            ev0["run"] == RESULT_RUN_ONE and ev0["seq"] == start_indices[0]
            and ev1["run"] == RESULT_RUN_TWO and ev1["seq"] == start_indices[1]
            and rv0["run"] == RESULT_RUN_ONE and rv0["seq"] == stop_indices[0]
            and rv1["run"] == RESULT_RUN_TWO and rv1["seq"] == stop_indices[1],
            "host activate/revoke fields mismatch",
        )
        check(
            revokes[0]["_index"] < host_sends[stop_indices[0]]["_index"]
            and revokes[1]["_index"] < host_sends[stop_indices[1]]["_index"],
            "revoke not logged before STOP",
        )
        check(
            host_ctrl_recvs[start_indices[0]]["_index"] < activates[0]["_index"]
            and host_ctrl_recvs[start_indices[1]]["_index"] < activates[1]["_index"],
            "activate before START reply",
        )

    host_obs_recvs = [r for r in find(host_events, "recv") if r["kind"] == RESULT_KIND_OBSERVATION]
    card_generates = find(card_events, "generate")
    card_sends = find(card_events, "send")
    card_generated_frames = {}
    for record in card_sends:
        event = result_record_event(record)
        decode_result_observation(event["data"])
        card_generated_frames[
            (event["run"], event["seq"])
        ] = record["frame_hex"]
    for index, recv in enumerate(host_obs_recvs):
        event = result_record_event(recv)
        result_check_frame(recv, "host obs recv {}".format(index), failures)
        check(
            recv["status"] == 0
            and event["kind"] == RESULT_KIND_OBSERVATION
            and event["instance"] == RESULT_INSTANCE
            and event["source"] == RESULT_SOURCE
            and decode_result_observation(event["data"]) is not None,
            "host obs recv {} mismatch".format(index),
        )
        key = (event["run"], event["seq"])
        check(
            key in card_generated_frames
            and card_generated_frames[key] == recv["frame_hex"],
            "host obs recv {} not matching card send {}".format(index, key),
        )

    adopts = find(host_events, "adopt")
    observe_a = find(host_events, "observe_a")
    observe_b = find(host_events, "observe_b")
    reject_stale = find(host_events, "reject_stale")
    for label in (
        "reject_decode",
        "reject_pre_start",
        "reject_instance",
        "reject_source",
        "reject_seq",
        "reject_failure",
    ):
        check(not find(host_events, label), "unexpected host {} records".format(label))
    batch1_adopts = []
    batch2_adopts = []
    adopt_pairs = []
    for index, record in enumerate(adopts):
        event = result_record_event(record)
        payload = decode_result_observation(event["data"])
        targets = [] if payload is None else payload["targets"]
        check(
            event["kind"] == RESULT_KIND_OBSERVATION
            and event["instance"] == RESULT_INSTANCE
            and event["source"] == RESULT_SOURCE
            and event["status"] == RESULT_STATUS_OK
            and payload is not None,
            "host adopt {} header/payload mismatch".format(index),
        )
        result_check_frame(record, "host adopt {}".format(index), failures)
        pair = (event["run"], event["seq"])
        adopt_pairs.append(pair)
        if event["run"] == RESULT_RUN_ONE:
            check(
                RESULT_S05_BATCH1_SEQ0
                <= event["seq"]
                < RESULT_S05_BATCH1_SEQ0 + RESULT_S05_BATCH1_FRAMES,
                "host batch1 adopt seq {} out of range".format(event["seq"]),
            )
            check(
                targets == result_expected_s05_targets(event["seq"]),
                "host batch1 adopt seq {} targets {} mismatch".format(
                    event["seq"], targets
                ),
            )
            batch1_adopts.append(record)
        elif event["run"] == RESULT_RUN_TWO:
            batch2_adopts.append(record)
        else:
            failures.append("host adopt unexpected run {}".format(event["run"]))
    batch1_seqs = [r["event_seq"] for r in batch1_adopts]
    check(
        len(batch1_adopts) >= 4,
        "batch1 adopted count {} < 4".format(len(batch1_adopts)),
    )
    check(
        batch1_seqs == sorted(set(batch1_seqs)),
        "batch1 adopted seqs not strictly increasing: {}".format(batch1_seqs),
    )
    if len(host_close_result) == 2 and len(host_open_result) == 2:
        before_close = [
            r for r in batch1_adopts
            if r["_index"] < host_close_result[0]["_index"]
        ]
        after_open = [
            r for r in batch1_adopts
            if r["_index"] > host_open_result[1]["_index"]
        ]
        check(
            len(before_close) >= 2,
            "batch1 adopted before close {} < 2".format(len(before_close)),
        )
        check(
            len(after_open) >= 2,
            "batch1 adopted after reopen {} < 2".format(len(after_open)),
        )
        check(
            not [
                r for r in adopts
                if host_close_result[0]["_index"] < r["_index"] < host_open_result[1]["_index"]
            ],
            "adoption occurred while RESULT closed",
        )
    gap = [
        batch1_seqs[i] - batch1_seqs[i - 1]
        for i in range(1, len(batch1_seqs))
    ]
    check(
        len(batch2_adopts) == 2,
        "batch2 adopted count {} != 2".format(len(batch2_adopts)),
    )
    if len(batch2_adopts) == 2:
        pair0 = (RESULT_RUN_TWO, RESULT_S05_BATCH2_SEQ0)
        pair1 = (RESULT_RUN_TWO, RESULT_S05_BATCH2_SEQ0 + 1)
        check(
            (batch2_adopts[0]["run"], batch2_adopts[0]["event_seq"]) == pair0
            and (batch2_adopts[1]["run"], batch2_adopts[1]["event_seq"]) == pair1,
            "batch2 adopt seqs mismatch",
        )
        check(
            decode_result_observation(
                result_record_event(batch2_adopts[0])["data"]
            )["targets"] == [41, 42]
            and decode_result_observation(
                result_record_event(batch2_adopts[1])["data"]
            )["targets"] == [],
            "batch2 adopt targets mismatch",
        )
    if len(activates) == 2 and len(revokes) == 2:
        revoke_one_index = revokes[0]["_index"]
        activate_two_index = activates[1]["_index"]
        revoke_two_index = revokes[1]["_index"]
        for record in batch1_adopts:
            check(
                record["_index"] < revoke_one_index,
                "batch1 adopt {} after revoke".format(record["event_seq"]),
            )
        for record in batch2_adopts:
            check(
                activate_two_index < record["_index"] < revoke_two_index,
                "batch2 adopt {} outside active window".format(record["event_seq"]),
            )
        stale900 = [
            r for r in reject_stale
            if result_record_event(r)["run"] == RESULT_RUN_ONE
            and result_record_event(r)["seq"] == RESULT_S05_STALE_SEQ
        ]
        check(len(stale900) == 1, "stale seq 900 rejection count {} != 1".format(len(stale900)))
        if stale900:
            check(
                stale900[0]["_index"] > activate_two_index,
                "stale seq 900 rejected before batch two activated",
            )
            if batch2_adopts:
                check(
                    stale900[0]["_index"] < batch2_adopts[0]["_index"],
                    "stale seq 900 not rejected before batch two adoption",
                )
        for record in reject_stale:
            event = result_record_event(record)
            check(
                event["run"] == RESULT_RUN_ONE and event["seq"] != 0,
                "unexpected stale rejection {}".format(event),
            )

    allowed_observe_pairs = set()
    if len(revokes) == 2 and len(activates) == 2:
        for record in batch1_adopts:
            if record["_index"] < revokes[0]["_index"]:
                allowed_observe_pairs.add(
                    (record["run"], record["event_seq"], "batch1")
                )
        for record in batch2_adopts:
            if activates[1]["_index"] < record["_index"] < revokes[1]["_index"]:
                allowed_observe_pairs.add(
                    (record["run"], record["event_seq"], "batch2")
                )
    stale_deliveries = 0
    for label, observe in (("observe_a", observe_a), ("observe_b", observe_b)):
        check(
            len(observe) == len(adopts),
            "{} count {} != adopt count {}".format(label, len(observe), len(adopts)),
        )
        for index, record in enumerate(observe):
            event = result_record_event(record)
            result_check_frame(record, "{} {}".format(label, index), failures)
            pair = (event["run"], event["seq"])
            if len(activates) == 2 and len(revokes) == 2:
                if event["run"] == RESULT_RUN_ONE:
                    allowed = (
                        pair in expected_adopt_pairs_s05_batch1()
                        and record["_index"] < revokes[0]["_index"]
                    )
                else:
                    allowed = (
                        event["run"] == RESULT_RUN_TWO
                        and event["seq"] in (RESULT_S05_BATCH2_SEQ0, RESULT_S05_BATCH2_SEQ0 + 1)
                        and activates[1]["_index"] < record["_index"] < revokes[1]["_index"]
                    )
                if not allowed:
                    stale_deliveries += 1
            if index < len(adopts):
                check(
                    record["frame_hex"] == adopts[index]["frame_hex"]
                    and record["data_hex"] == adopts[index]["data_hex"],
                    "{} {} differs from adopt {}".format(label, index, index),
                )
    check(
        stale_deliveries == 0,
        "S05 stale_deliveries == 0 failed: {}".format(stale_deliveries),
    )

    # Card RESULT generation and no implicit STOP.
    expected_card_generates = []
    for index in range(RESULT_S05_BATCH1_FRAMES):
        seq = RESULT_S05_BATCH1_SEQ0 + index
        expected_card_generates.append(
            (seq, RESULT_RUN_ONE, RESULT_SOURCE, RESULT_STATUS_OK, result_expected_s05_targets(seq))
        )
    expected_card_generates.append(
        (RESULT_S05_STALE_SEQ, RESULT_RUN_ONE, RESULT_SOURCE, RESULT_STATUS_OK, [RESULT_S05_STALE_TARGET])
    )
    expected_card_generates.append(
        (RESULT_S05_BATCH2_SEQ0, RESULT_RUN_TWO, RESULT_SOURCE, RESULT_STATUS_OK, [41, 42])
    )
    expected_card_generates.append(
        (RESULT_S05_BATCH2_SEQ0 + 1, RESULT_RUN_TWO, RESULT_SOURCE, RESULT_STATUS_OK, [])
    )
    check(
        len(card_generates) == len(expected_card_generates),
        "card generate count {} != {}".format(len(card_generates), len(expected_card_generates)),
    )
    check(
        len(card_sends) == len(card_generates),
        "card send count {} != generate count {}".format(len(card_sends), len(card_generates)),
    )
    for index, expected in enumerate(expected_card_generates):
        seq, run, source, status, targets = expected
        if index < len(card_generates):
            gen = card_generates[index]
            event = result_record_event(gen)
            payload = decode_result_observation(event["data"])
            check(
                gen["event_seq"] == seq
                and event["kind"] == RESULT_KIND_OBSERVATION
                and event["op"] == RESULT_OP_RESULT
                and event["instance"] == RESULT_INSTANCE
                and event["run"] == run
                and event["source"] == source
                and event["status"] == status
                and payload is not None
                and payload["targets"] == targets,
                "card generate {} mismatch".format(index),
            )
        if index < len(card_sends):
            snd = card_sends[index]
            event = result_record_event(snd)
            payload = decode_result_observation(event["data"])
            check(
                snd["status"] == 0
                and snd["event_seq"] == seq
                and event["kind"] == RESULT_KIND_OBSERVATION
                and event["run"] == run
                and event["source"] == source
                and event["status"] == status
                and payload is not None
                and payload["targets"] == targets,
                "card send {} mismatch".format(index),
            )
            result_check_frame(snd, "card send {}".format(index), failures)
            if index < len(card_generates):
                check(
                    snd["_index"] > card_generates[index]["_index"],
                    "card send {} precedes generate".format(index),
                )
        if index == RESULT_S05_BATCH1_FRAMES and len(card_replies) > 1:
            check(
                card_generates[index]["_index"] > card_replies[1]["_index"],
                "card stale 900 generated before second START reply",
            )
    card_stop_indices = [
        i for i, action in enumerate(host_actions) if action == RESULT_ACTION_STOP
    ]
    card_requests = [
        decode_result_control_request(result_record_event(r)["data"])
        for r in card_recvs
    ]
    if card_requests and len(stop_indices) == 2:
        check(
            all(req is not None for req in card_requests)
            and sum(1 for req in card_requests if req["action"] == RESULT_ACTION_START) == 2
            and sum(1 for req in card_requests if req["action"] == RESULT_ACTION_STOP) == 2,
            "card request action counts mismatch",
        )
        first_stop = next(
            req["command_id"] for req in card_requests
            if req is not None and req["action"] == RESULT_ACTION_STOP
        )
        check(
            first_stop == stop_indices[0],
            "card first STOP command {} != {}".format(first_stop, stop_indices[0]),
        )
        check(
            all(command_id < first_stop for command_id in closed_query_command_ids),
            "closed-window query command ids not before card first STOP",
        )

    summary_records = find(host_events, "summary")
    check(len(summary_records) == 1, "host summary count {} != 1".format(len(summary_records)))
    summary = None
    if summary_records:
        summary = decode_result_summary(
            bytes.fromhex(summary_records[0]["data_hex"])
        )
        check(summary is not None, "host summary decode failed")
    if summary is not None:
        check(
            summary["adoptedTotal"] == len(batch1_adopts) + len(batch2_adopts),
            "summary adoptedTotal {} != {}".format(
                summary["adoptedTotal"], len(batch1_adopts) + len(batch2_adopts)
            ),
        )
        check(
            summary["batch1Adopted"] == len(batch1_adopts)
            and summary["batch2Adopted"] == 2
            and summary["failureRejected"] == 0
            and summary["preStartRejected"] == 0
            and summary["sourceRejected"] == 0
            and summary["seqRejected"] == 0
            and summary["staleDeliveries"] == 0
            and summary["observerADeliveries"] == summary["adoptedTotal"]
            and summary["observerBDeliveries"] == summary["adoptedTotal"]
            and summary["batch2StaleRejected"] >= 1
            and summary["staleRejected"] == len(reject_stale)
            and summary["revokes"] == 2
            and summary["queriesTotal"] == len(queries)
            and summary["queriesDuringClose"] == len(closed_query_command_ids)
            and summary["queriesDuringClose"] >= RESULT_S05_CLOSE_QUERIES
            and summary["controlRequests"] == len(host_sends)
            and summary["resultOpens"] == 2
            and summary["resultCloses"] == 2,
            "host summary mismatch: {}".format(summary),
        )
    timeout_recvs = [
        r for r in find(host_events, "recv")
        if r["status"] == -3
    ]
    if summary is not None:
        check(
            summary["timeoutEvents"] == len(timeout_recvs),
            "summary timeoutEvents {} != recv timeouts {}".format(
                summary["timeoutEvents"], len(timeout_recvs)
            ),
        )

    if failures:
        for item in failures:
            print("FAIL: T021 S05 {}".format(item))
        return False
    print(
        "CASE T021.S05.Reopen: ctrl_queries={} ctrl_queries_during_close={} "
        "ctrl_mismatch=0 result_opens=2 result_closes=2 "
        "owner_threads=control:{} result:{} batch1_adopted={} "
        "batch1_seq_gaps={} batch2_adopted={} stale_deliveries={}".format(
            len(queries),
            len(closed_query_command_ids),
            host_ctrl_owner,
            host_result_owner,
            len(batch1_adopts),
            gap,
            len(batch2_adopts),
            stale_deliveries,
        )
    )
    print(
        "CASE T021.S05.CardOwners: ctrl_owner={} result_owner={} "
        "starts=2 stops=2 queries={} card_generated={} card_sent={}".format(
            card_ctrl_owner,
            card_result_owner,
            sum(
                1 for req in card_requests
                if req is not None and req["action"] == RESULT_ACTION_QUERY
            ),
            len(card_generates),
            len(card_sends),
        )
    )
    print(
        "CASE T021.S05.Switch: revoke_before_stop=true "
        "stale_900_rejected=true batch2_counts=[2,0] "
        "stale_deliveries={}".format(stale_deliveries)
    )
    print("CASE T021.S05.Events: host={} card={}".format(host_path, card_path))
    return True


def expected_adopt_pairs_s05_batch1():
    """Return allowed S05 batch-one sequence/run pairs."""
    return {
        (RESULT_RUN_ONE, RESULT_S05_BATCH1_SEQ0 + index)
        for index in range(RESULT_S05_BATCH1_FRAMES)
    }


def s07_payload_bytes(seq):
    """Return expected S07 observation payload bytes for one sequence."""
    if seq <= S07_INITIAL_OBSERVATIONS:
        return 32
    if seq <= 8:
        return 256 * 1024
    if seq <= 12:
        return 512 * 1024
    if seq <= 16:
        return 1024 * 1024
    if seq <= 20:
        return 2 * 1024 * 1024
    return 3 * 1024 * 1024


def s07_meta_bytes(seq):
    """Return the 16-byte S07 observation meta blob for one sequence."""
    return struct.pack(
        ">BBHIQ", 2, 0, 0, 1, S07_TARGET_BASE + seq
    )


def s07_record_data(record):
    """Return raw data bytes carried by one event record."""
    if not record["data_hex"]:
        return b""
    try:
        return bytes.fromhex(record["data_hex"])
    except ValueError:
        return b""


def decode_s07_meta(data, seq=None):
    """Decode and validate the 16-byte S07 observation meta blob."""
    if len(data) != S07_META_BYTES:
        return None
    version, flags, reserved, count, target = struct.unpack(
        ">BBHIQ", data
    )
    if version != 2 or flags != 0 or reserved != 0 or count != 1:
        return None
    if seq is not None and target != S07_TARGET_BASE + seq:
        return None
    return {"target": target, "count": count}


def decode_s07_u64s(data, count):
    """Decode a fixed count of network-order unsigned 64-bit fields."""
    if len(data) != 8 * count:
        return None
    return list(struct.unpack(">{}Q".format(count), data))


def decode_s07_control_reply(data):
    """Decode and validate one S07 control reply payload."""
    if len(data) != S07_CONTROL_REPLY_BYTES:
        return None
    fields = struct.unpack(">BBBBI13Q", data)
    version, result, action, state, reserved = fields[:5]
    values = fields[5:]
    if (
        version != 1
        or reserved != 0
        or result not in (RESULT_REPLY_OK, RESULT_REPLY_REJECTED)
        or action not in RESULT_ACTION_OPS
        or state not in (RESULT_STATE_IDLE, RESULT_STATE_RUNNING)
    ):
        return None
    reply = {
        "result": result,
        "action": action,
        "state": state,
    }
    for name, value in zip(S07_REPLY_FIELDS, values):
        reply[name] = value
    return reply


def decode_s07_query_record(data):
    """Decode one S07 host query decision record."""
    if len(data) != S07_QUERY_RECORD_BYTES:
        return None
    reply = decode_s07_control_reply(data[:S07_CONTROL_REPLY_BYTES])
    if reply is None:
        return None
    query_index, owner, latency_us = struct.unpack(
        ">QQQ", data[S07_CONTROL_REPLY_BYTES:]
    )
    return {
        "reply": reply,
        "query_index": query_index,
        "owner": owner,
        "latency_us": latency_us,
    }


def expected_policy_for_bin_dir(bin_dir):
    """Read the configured IBCS_RESULT_PREFER_LATEST value from the build."""
    cache = Path(bin_dir) / "CMakeCache.txt"
    value = None
    if cache.is_file():
        for line in cache.read_text(
            encoding="utf-8", errors="replace"
        ).splitlines():
            if line.startswith("IBCS_RESULT_PREFER_LATEST:"):
                if "=" in line:
                    value = line.split("=", 1)[1].strip()
    if value == "0":
        return S07_POLICY_SEQUENTIAL
    if value in (None, "", "1"):
        return S07_POLICY_LATEST
    return None


def verify_s07_events(
    host_events,
    card_events,
    vectors,
    expected_verdicts,
    expected_policy,
    profile_path,
    host_path,
    card_path,
):
    """Validate S07 slow-consumer policy, backpressure, RPC and resources."""
    failures = []
    for index, record in enumerate(host_events):
        record["_index"] = index
    for index, record in enumerate(card_events):
        record["_index"] = index

    def check(condition, message):
        if not condition:
            failures.append(message)
        return condition

    def find(records, operation):
        return [r for r in records if r["operation"] == operation]

    expected_latest = expected_policy == S07_POLICY_LATEST
    result_verify_prefix(
        "host", host_events, vectors, expected_verdicts, failures
    )
    result_verify_prefix(
        "card", card_events, vectors, expected_verdicts, failures
    )

    profile_string = str(profile_path)
    pressure_marker = Path(profile_string + ".s07.pressure")
    failed_marker = Path(profile_string + ".s07.pressure_failed")
    done_marker = Path(profile_string + ".s07.done")
    control_done_marker = Path(profile_string + ".s07.control_done")
    check(
        pressure_marker.is_file(),
        "backpressure pressure marker file missing",
    )
    check(done_marker.is_file(), "done marker file missing")
    check(
        control_done_marker.is_file(),
        "control done marker file missing",
    )
    check(
        not failed_marker.is_file(),
        "pressure failed marker exists",
    )

    # Policy compiled into both scenario processes.
    host_policy_records = find(host_events, "policy")
    card_policy_records = find(card_events, "policy")
    check(
        len(host_policy_records) == 1,
        "host policy record count {} != 1".format(
            len(host_policy_records)
        ),
    )
    check(
        len(card_policy_records) == 1,
        "card policy record count {} != 1".format(
            len(card_policy_records)
        ),
    )
    host_policy = None
    card_policy = None
    if host_policy_records:
        values = decode_s07_u64s(
            s07_record_data(host_policy_records[0]), 1
        )
        if values is not None:
            host_policy = values[0]
    if card_policy_records:
        values = decode_s07_u64s(
            s07_record_data(card_policy_records[0]), 1
        )
        if values is not None:
            card_policy = values[0]
    check(
        host_policy is not None
        and card_policy is not None
        and host_policy == card_policy,
        "policy mismatch host={} card={}".format(host_policy, card_policy),
    )
    check(
        host_policy == expected_policy,
        "policy {} != configured build policy {}".format(
            host_policy, expected_policy
        ),
    )

    # Owner and open/close structure on both processes.
    host_open_ctrl = find(host_events, "open_ctrl")
    host_close_ctrl = find(host_events, "close_ctrl")
    host_open_result = find(host_events, "open_result")
    host_close_result = find(host_events, "close_result")
    card_open_ctrl = find(card_events, "open_ctrl")
    card_close_ctrl = find(card_events, "close_ctrl")
    card_open_result = find(card_events, "open_result")
    card_close_result = find(card_events, "close_result")
    card_ready = find(card_events, "ready")
    check(
        len(host_open_ctrl) == 1 and host_open_ctrl[0]["status"] == 0,
        "host open_ctrl count/status",
    )
    check(
        len(host_close_ctrl) == 1 and host_close_ctrl[0]["status"] == 0,
        "host close_ctrl count/status",
    )
    check(
        len(host_open_result) == 1
        and host_open_result[0]["status"] == 0,
        "host open_result count/status",
    )
    check(
        len(host_close_result) == 1
        and host_close_result[0]["status"] == 0,
        "host close_result count/status",
    )
    check(
        len(card_open_ctrl) == 1 and card_open_ctrl[0]["status"] == 0,
        "card open_ctrl count/status",
    )
    check(
        len(card_close_ctrl) == 1 and card_close_ctrl[0]["status"] == 0,
        "card close_ctrl count/status",
    )
    check(
        len(card_open_result) == 1
        and card_open_result[0]["status"] == 0,
        "card open_result count/status",
    )
    check(
        len(card_close_result) == 1
        and card_close_result[0]["status"] == 0,
        "card close_result count/status",
    )
    check(
        len(card_ready) == 1 and card_ready[0]["status"] == 0,
        "card ready count/status",
    )
    if card_ready and card_open_ctrl and card_open_result:
        check(
            card_ready[0]["_index"] > card_open_ctrl[0]["_index"]
            and card_ready[0]["_index"] > card_open_result[0]["_index"],
            "card ready not after opens",
        )
    host_ctrl_owner = None
    host_result_owner = None
    if host_open_ctrl and host_close_ctrl:
        open_owner = result_record_owner(host_open_ctrl[0])
        close_owner = result_record_owner(host_close_ctrl[0])
        host_ctrl_owner = open_owner
        check(
            open_owner is not None and open_owner == close_owner,
            "host CTRL owner mismatch",
        )
    if host_open_result and host_close_result:
        open_owner = result_record_owner(host_open_result[0])
        close_owner = result_record_owner(host_close_result[0])
        host_result_owner = open_owner
        check(
            open_owner is not None and open_owner == close_owner,
            "host RESULT owner mismatch",
        )
    check(
        host_ctrl_owner is not None
        and host_result_owner is not None
        and host_ctrl_owner != host_result_owner,
        "host CTRL/RESULT owners not distinct",
    )
    check(
        host_open_result
        and host_close_result
        and host_open_result[0]["_index"] < host_close_result[0]["_index"],
        "host RESULT open/close order mismatch",
    )
    card_ctrl_owner = None
    card_result_owner = None
    if card_open_ctrl and card_close_ctrl:
        open_owner = result_record_owner(card_open_ctrl[0])
        close_owner = result_record_owner(card_close_ctrl[0])
        card_ctrl_owner = open_owner
        check(
            open_owner is not None and open_owner == close_owner,
            "card CTRL owner mismatch",
        )
    if card_open_result and card_close_result:
        open_owner = result_record_owner(card_open_result[0])
        close_owner = result_record_owner(card_close_result[0])
        card_result_owner = open_owner
        check(
            open_owner is not None and open_owner == close_owner,
            "card RESULT owner mismatch",
        )
    check(
        card_ctrl_owner is not None
        and card_result_owner is not None
        and card_ctrl_owner != card_result_owner,
        "card CTRL/RESULT owners not distinct",
    )

    # Card producer generation, send attempts and pressure evidence.
    card_generates = find(card_events, "generate")
    card_sends = find(card_events, "send")
    card_overwrites = find(card_events, "overwrite")
    card_overloads = find(card_events, "overload")
    card_pauses = find(card_events, "pause_upstream")
    card_retries = find(card_events, "retry")
    card_done = find(card_events, "done")
    card_memory = find(card_events, "memory")
    gen_seqs = [r["event_seq"] for r in card_generates]
    check(
        gen_seqs == list(range(1, S07_TOTAL_OBSERVATIONS + 1)),
        "card generate seqs {} != 1..{}".format(
            gen_seqs, S07_TOTAL_OBSERVATIONS
        ),
    )
    for record in card_generates:
        seq = record["event_seq"]
        event = result_record_event(record)
        check(
            record["len"] == s07_payload_bytes(seq),
            "card generate seq {} len {} != {}".format(
                seq, record["len"], s07_payload_bytes(seq)
            ),
        )
        check(
            event["kind"] == RESULT_KIND_OBSERVATION
            and event["op"] == RESULT_OP_RESULT
            and event["instance"] == RESULT_INSTANCE
            and event["run"] == S07_RUN
            and event["source"] == RESULT_SOURCE
            and event["status"] == RESULT_STATUS_OK,
            "card generate seq {} header mismatch".format(seq),
        )
        check(
            decode_s07_meta(s07_record_data(record), seq) is not None,
            "card generate seq {} meta invalid".format(seq),
        )

    send_ok_seqs = []
    send_timeout_seqs = []
    for record in card_sends:
        seq = record["event_seq"]
        event = result_record_event(record)
        check(
            record["status"] in (0, -3),
            "card send seq {} unexpected status {}".format(
                seq, record["status"]
            ),
        )
        check(
            record["len"] == 46 + s07_payload_bytes(seq),
            "card send seq {} frame len {} mismatch".format(
                seq, record["len"]
            ),
        )
        check(
            event["kind"] == RESULT_KIND_OBSERVATION
            and event["op"] == RESULT_OP_RESULT
            and event["instance"] == RESULT_INSTANCE
            and event["run"] == S07_RUN
            and event["source"] == RESULT_SOURCE
            and event["status"] == RESULT_STATUS_OK,
            "card send seq {} header mismatch".format(seq),
        )
        check(
            decode_s07_meta(s07_record_data(record), seq) is not None,
            "card send seq {} meta invalid".format(seq),
        )
        if record["status"] == 0:
            send_ok_seqs.append(seq)
        else:
            send_timeout_seqs.append(seq)
    check(
        len(send_timeout_seqs) >= 1,
        "backpressure evidence missing: no card send status -3",
    )
    check(
        send_ok_seqs == sorted(set(send_ok_seqs)),
        "card successful sent seqs not strictly increasing: {}".format(
            send_ok_seqs
        ),
    )
    check(
        len(card_done) == 1,
        "card done record count {} != 1".format(len(card_done)),
    )
    if card_done:
        values = decode_s07_u64s(s07_record_data(card_done[0]), 1)
        check(
            values is not None and values[0] == len(send_ok_seqs),
            "card done sent count mismatch: {}".format(values),
        )
    check(
        len(card_memory) == 1,
        "card memory record count {} != 1".format(len(card_memory)),
    )
    card_peak_rss = 0
    if card_memory:
        values = decode_s07_u64s(s07_record_data(card_memory[0]), 1)
        check(values is not None, "card memory record decode failed")
        if values is not None:
            card_peak_rss = values[0]
            check(
                card_peak_rss > 0,
                "card memory peak rss {} not positive".format(
                    card_peak_rss
                ),
            )

    overwritten_old = []
    for record in card_overwrites:
        values = decode_s07_u64s(s07_record_data(record), 2)
        check(values is not None, "card overwrite record decode failed")
        if values is None:
            continue
        old_seq, new_seq = values
        overwritten_old.append(old_seq)
        check(
            new_seq == old_seq + 1,
            "card overwrite {} -> {} not adjacent".format(
                old_seq, new_seq
            ),
        )
        check(
            old_seq >= 1 and new_seq <= S07_TOTAL_OBSERVATIONS,
            "card overwrite {} -> {} out of range".format(
                old_seq, new_seq
            ),
        )
        check(
            old_seq not in send_ok_seqs,
            "card overwrite old seq {} was already sent".format(old_seq),
        )
        check(
            old_seq in send_timeout_seqs,
            "card overwrite old seq {} has no send timeout".format(
                old_seq
            ),
        )

    if expected_latest:
        check(
            len(card_overwrites) >= 1,
            "latest card overwrite evidence missing",
        )
        check(
            len(card_overloads) == 0 and len(card_pauses) == 0,
            "latest card unexpectedly logged overload/pause",
        )
        check(
            send_ok_seqs and send_ok_seqs[-1] == S07_TOTAL_OBSERVATIONS,
            "latest last sent seq {} != {}".format(
                send_ok_seqs[-1] if send_ok_seqs else None,
                S07_TOTAL_OBSERVATIONS,
            ),
        )
        check(
            set(send_ok_seqs) | set(overwritten_old)
            == set(range(1, S07_TOTAL_OBSERVATIONS + 1)),
            "latest generated seqs not partitioned into sent/overwritten: "
            "sent={} overwritten={}".format(send_ok_seqs, overwritten_old),
        )
    else:
        check(
            len(card_overwrites) == 0,
            "sequential card overwrote {} pending tasks".format(
                len(card_overwrites)
            ),
        )
        check(
            len(card_overloads) >= 1,
            "sequential explicit overload feedback missing",
        )
        check(
            len(card_pauses) >= 1,
            "sequential upstream pause evidence missing",
        )
        check(
            len(card_retries) >= 1,
            "sequential retry evidence missing",
        )
        check(
            send_ok_seqs == list(range(1, S07_TOTAL_OBSERVATIONS + 1)),
            "sequential sent seqs {} != 1..{}".format(
                send_ok_seqs, S07_TOTAL_OBSERVATIONS
            ),
        )
        timeout_counts = {}
        for seq in send_timeout_seqs:
            timeout_counts[seq] = timeout_counts.get(seq, 0) + 1
        retry_seqs = [r["event_seq"] for r in card_retries]
        retry_counts = {}
        for seq in retry_seqs:
            retry_counts[seq] = retry_counts.get(seq, 0) + 1
        check(
            timeout_counts == retry_counts,
            "sequential retry counts {} != timeout counts {}".format(
                retry_counts, timeout_counts
            ),
        )
        check(
            len(card_overloads) == len(send_timeout_seqs),
            "sequential overload count {} != timeouts {}".format(
                len(card_overloads), len(send_timeout_seqs)
            ),
        )
        pause_seqs = [r["event_seq"] for r in card_pauses]
        check(
            len(pause_seqs) == len(set(pause_seqs))
            and all(seq in timeout_counts for seq in pause_seqs),
            "sequential pause seqs {} mismatch timeouts {}".format(
                pause_seqs, sorted(timeout_counts)
            ),
        )

    # Host wait, resume and observation qualification.
    host_pause = find(host_events, "pause")
    host_resume = find(host_events, "resume")
    check(
        len(host_pause) == 1 and len(host_resume) == 1,
        "host pause/resume count {}/{} != 1/1".format(
            len(host_pause), len(host_resume)
        ),
    )
    waited_ms = None
    resume_values = None
    if host_pause and host_resume:
        check(
            host_pause[0]["_index"] < host_resume[0]["_index"],
            "host pause after resume",
        )
        between = [
            r
            for r in host_events
            if host_pause[0]["_index"] < r["_index"] < host_resume[0]["_index"]
            and r["operation"] == "recv"
            and r["kind"] == RESULT_KIND_OBSERVATION
        ]
        check(
            not between,
            "host consumed {} observations while paused".format(
                len(between)
            ),
        )
        resume_values = decode_s07_u64s(
            s07_record_data(host_resume[0]), 8
        )
        check(
            resume_values is not None,
            "host resume record decode failed",
        )
        if resume_values is not None:
            waited_ms = resume_values[0]
            check(
                waited_ms > 0,
                "host pause wait {} ms not positive".format(waited_ms),
            )
            feedback_values = resume_values[1:]
            check(
                feedback_values[0] > 0,
                "host resume backpressure feedback missing",
            )
            if expected_latest:
                check(
                    feedback_values[3] > 0 and feedback_values[2] == 0,
                    "latest resume feedback overwrite/pause mismatch: "
                    "{}".format(resume_values),
                )
            else:
                check(
                    feedback_values[1] > 0
                    and feedback_values[2] > 0
                    and feedback_values[3] == 0,
                    "sequential resume overload/pause/overwrite mismatch: "
                    "{}".format(resume_values),
                )

    host_obs_recvs = [
        r
        for r in find(host_events, "recv")
        if r["kind"] == RESULT_KIND_OBSERVATION
    ]
    valid_recvs = []
    invalid_recvs = 0
    for record in host_obs_recvs:
        if record["status"] != 0:
            invalid_recvs += 1
            continue
        seq = record["event_seq"]
        event = result_record_event(record)
        data = s07_record_data(record)
        meta = decode_s07_meta(data[:16], seq) if len(data) >= 16 else None
        round_id = None
        if len(data) >= 24:
            round_values = struct.unpack(">Q", data[16:24])
            round_id = round_values[0]
        valid = (
            meta is not None
            and round_id is not None
            and event["kind"] == RESULT_KIND_OBSERVATION
            and event["op"] == RESULT_OP_RESULT
            and event["instance"] == RESULT_INSTANCE
            and event["run"] == S07_RUN
            and event["source"] == RESULT_SOURCE
            and event["status"] == RESULT_STATUS_OK
            and record["len"] == 46 + s07_payload_bytes(seq)
        )
        if not valid:
            invalid_recvs += 1
            continue
        valid_recvs.append(
            {
                "record": record,
                "seq": seq,
                "round_id": round_id,
            }
        )
    check(
        invalid_recvs == 0,
        "host invalid observation recv count {} != 0".format(
            invalid_recvs
        ),
    )
    valid_recv_seqs = [item["seq"] for item in valid_recvs]
    check(
        set(valid_recv_seqs) == set(send_ok_seqs),
        "host received seqs {} != card sent seqs {}".format(
            sorted(valid_recv_seqs), send_ok_seqs
        ),
    )

    host_adopts = find(host_events, "adopt")
    host_supersedes = find(host_events, "supersede")
    accepted_seq = [r["event_seq"] for r in host_adopts]
    check(
        bool(accepted_seq)
        and accepted_seq == sorted(set(accepted_seq)),
        "SlowConsumer.Order assertion accepted_seq == "
        "sorted(set(accepted_seq)) failed: {}".format(accepted_seq),
    )
    adopt_records = []
    for index, record in enumerate(host_adopts):
        seq = record["event_seq"]
        event = result_record_event(record)
        values = decode_s07_u64s(s07_record_data(record), 5)
        check(
            values is not None,
            "host adopt {} record decode failed".format(index),
        )
        check(
            event["kind"] == RESULT_KIND_OBSERVATION
            and event["op"] == RESULT_OP_RESULT
            and event["instance"] == RESULT_INSTANCE
            and event["run"] == S07_RUN
            and event["source"] == RESULT_SOURCE
            and event["status"] == RESULT_STATUS_OK
            and record["len"] == 46 + s07_payload_bytes(seq),
            "host adopt {} header/len mismatch".format(index),
        )
        check(
            seq in valid_recv_seqs,
            "host adopt seq {} was not a valid recv".format(seq),
        )
        if values is not None:
            round_id, valid_count, round_max, gap_delta, payload_bytes = values
            check(
                payload_bytes == s07_payload_bytes(seq),
                "host adopt seq {} payload bytes mismatch".format(seq),
            )
            adopt_records.append(
                {
                    "record": record,
                    "seq": seq,
                    "round_id": round_id,
                    "valid_count": valid_count,
                    "round_max": round_max,
                    "gap_delta": gap_delta,
                }
            )
    check(
        len(adopt_records) == len(host_adopts),
        "host adopt record decode count mismatch",
    )
    check(
        accepted_seq == sorted(set(accepted_seq))
        and all(
            accepted_seq[i] > accepted_seq[i - 1]
            for i in range(1, len(accepted_seq))
        ),
        "host accepted seq not strictly increasing: {}".format(
            accepted_seq
        ),
    )

    rejection_ops = (
        "reject_decode",
        "reject_source",
        "reject_stale",
        "reject_seq",
        "reject_payload",
        "reject_old",
        "reject_failure",
    )
    rejection_counts = {
        op: len(find(host_events, op)) for op in rejection_ops
    }
    check(
        all(count == 0 for count in rejection_counts.values()),
        "host unexpected rejections {}".format(rejection_counts),
    )

    if expected_latest:
        valid_seqs_by_round = {}
        for item in valid_recvs:
            valid_seqs_by_round.setdefault(item["round_id"], []).append(
                item["seq"]
            )
        supersede_by_round = {}
        for record in host_supersedes:
            values = decode_s07_u64s(s07_record_data(record), 2)
            check(
                values is not None,
                "host supersede record decode failed",
            )
            if values is None:
                continue
            round_id, payload_bytes = values
            seq = record["event_seq"]
            check(
                payload_bytes == s07_payload_bytes(seq),
                "host supersede seq {} payload bytes mismatch".format(seq),
            )
            supersede_by_round.setdefault(round_id, []).append(seq)
        check(
            len(host_supersedes) >= 1,
            "latest host superseded count missing",
        )
        check(
            len(accepted_seq) < len(valid_recv_seqs),
            "latest host did not skip any visible observation",
        )
        check(
            accepted_seq
            and accepted_seq[-1] == S07_TOTAL_OBSERVATIONS
            and valid_recv_seqs
            and max(valid_recv_seqs) == S07_TOTAL_OBSERVATIONS,
            "latest final state {} is not newest received {}".format(
                accepted_seq[-1] if accepted_seq else None,
                max(valid_recv_seqs) if valid_recv_seqs else None,
            ),
        )
        previous_seq = 0
        gap_total = 0
        for adopt in adopt_records:
            seq = adopt["seq"]
            round_id = adopt["round_id"]
            round_seqs = valid_seqs_by_round.get(round_id, [])
            round_supers = supersede_by_round.get(round_id, [])
            check(
                round_id >= 1,
                "latest adopt seq {} round {} invalid".format(seq, round_id),
            )
            check(
                round_seqs
                and seq == max(round_seqs)
                and adopt["round_max"] == seq,
                "latest round {} adopted {} is not newest {}".format(
                    round_id, seq, round_seqs
                ),
            )
            check(
                adopt["valid_count"] == len(round_seqs),
                "latest round {} valid count {} != {}".format(
                    round_id, adopt["valid_count"], len(round_seqs)
                ),
            )
            check(
                len(round_supers) == len(round_seqs) - 1
                and all(old_seq < seq for old_seq in round_supers),
                "latest round {} superseded {} not older than {}".format(
                    round_id, round_supers, seq
                ),
            )
            expected_delta = max(seq - previous_seq - 1, 0)
            check(
                adopt["gap_delta"] == expected_delta,
                "latest adopt seq {} gap delta {} != {}".format(
                    seq, adopt["gap_delta"], expected_delta
                ),
            )
            gap_total += expected_delta
            previous_seq = seq
        check(
            gap_total > 0,
            "latest host gap total {} not positive".format(gap_total),
        )
    else:
        check(
            accepted_seq
            == list(range(1, S07_TOTAL_OBSERVATIONS + 1)),
            "SlowConsumer.Order sequential accepted seq {} != 1..{}".format(
                accepted_seq, S07_TOTAL_OBSERVATIONS
            ),
        )
        check(
            valid_recv_seqs == accepted_seq,
            "sequential host received {} not all accepted {}".format(
                valid_recv_seqs, accepted_seq
            ),
        )
        check(
            len(host_supersedes) == 0,
            "sequential host superseded {} observations".format(
                len(host_supersedes)
            ),
        )
        for adopt in adopt_records:
            check(
                adopt["round_id"] == 0
                and adopt["valid_count"] == 1
                and adopt["round_max"] == adopt["seq"]
                and adopt["gap_delta"] == 0,
                "sequential adopt {} metadata invalid".format(adopt),
            )

    # Control RPC completeness, association and CTRL query latency.
    host_ctrl_sends = [
        r for r in find(host_events, "send") if r["kind"] == KIND_REQUEST
    ]
    host_ctrl_recvs = [
        r for r in find(host_events, "recv") if r["kind"] == KIND_REPLY
    ]
    card_ctrl_recvs = [
        r for r in find(card_events, "recv") if r["kind"] == KIND_REQUEST
    ]
    card_ctrl_replies = find(card_events, "reply")
    queries = find(host_events, "query")
    matched_replies = 0
    check(
        len(host_ctrl_sends) == len(card_ctrl_recvs),
        "host CTRL sends {} != card recvs {}".format(
            len(host_ctrl_sends), len(card_ctrl_recvs)
        ),
    )
    check(
        len(card_ctrl_replies) == len(card_ctrl_recvs),
        "card CTRL replies {} != recvs {}".format(
            len(card_ctrl_replies), len(card_ctrl_recvs)
        ),
    )
    if host_open_result and host_ctrl_sends:
        check(
            host_open_result[0]["_index"] < host_ctrl_sends[0]["_index"],
            "host RESULT not opened before first CTRL request",
        )
    actions = []
    control_replies = []
    for index, send in enumerate(host_ctrl_sends):
        event = result_record_event(send)
        req = decode_result_control_request(event["data"])
        action = req["action"] if req is not None else None
        actions.append(action)
        check(
            send["status"] == 0
            and event["kind"] == KIND_REQUEST
            and event["seq"] == index
            and event["instance"] == RESULT_INSTANCE
            and event["source"] == RESULT_SOURCE
            and req is not None
            and req["command_id"] == index
            and event["op"] == RESULT_ACTION_OPS.get(action),
            "host CTRL send {} mismatch".format(index),
        )
        result_check_frame(send, "host CTRL send {}".format(index), failures)
        if index < len(card_ctrl_recvs):
            recv_record = card_ctrl_recvs[index]
            check(
                send["frame_hex"] == recv_record["frame_hex"]
                and send["data_hex"] == recv_record["data_hex"],
                "host CTRL send {} differs from card recv".format(index),
            )
        if index < len(host_ctrl_recvs):
            recv_record = host_ctrl_recvs[index]
            recv_event = result_record_event(recv_record)
            reply_payload = decode_s07_control_reply(
                recv_event["data"]
            )
            control_replies.append(reply_payload)
            check(
                recv_record["status"] == 0
                and recv_event["kind"] == KIND_REPLY
                and recv_event["seq"] == index
                and recv_event["instance"] == RESULT_INSTANCE
                and recv_event["source"] == RESULT_SOURCE
                and recv_event["op"] == RESULT_ACTION_OPS.get(action)
                and reply_payload is not None,
                "host CTRL recv {} mismatch".format(index),
            )
            result_check_frame(
                recv_record,
                "host CTRL recv {}".format(index),
                failures,
            )
            if index < len(card_ctrl_replies):
                reply_record = card_ctrl_replies[index]
                check(
                    reply_record["frame_hex"] == recv_record["frame_hex"]
                    and reply_record["data_hex"] == recv_record["data_hex"],
                    "card reply {} differs from host recv".format(index),
                )
            if reply_payload is not None:
                expected_state = RESULT_STATE_IDLE
                expected_run = 0
                if action == RESULT_ACTION_START:
                    expected_state = RESULT_STATE_RUNNING
                    expected_run = S07_RUN
                elif action == RESULT_ACTION_QUERY:
                    expected_state = RESULT_STATE_RUNNING
                    expected_run = S07_RUN
                reply_valid = (
                    recv_record["status"] == 0
                    and recv_event["kind"] == KIND_REPLY
                    and recv_event["seq"] == index
                    and recv_event["instance"] == RESULT_INSTANCE
                    and recv_event["source"] == RESULT_SOURCE
                    and recv_event["op"] == RESULT_ACTION_OPS.get(action)
                    and reply_payload["result"] == RESULT_REPLY_OK
                    and reply_payload["action"] == action
                    and reply_payload["command_id"] == index
                    and reply_payload["instance"] == RESULT_INSTANCE
                    and reply_payload["state"] == expected_state
                    and reply_payload["run"] == expected_run
                )
                check(
                    reply_valid,
                    "host CTRL reply {} association mismatch: {}".format(
                        index, reply_payload
                    ),
                )
                if reply_valid:
                    matched_replies += 1
    rpc_missing = len(host_ctrl_sends) - matched_replies
    check(
        rpc_missing == 0,
        "SlowConsumer.Order assertion rpc_missing == 0 failed: "
        "{} sends, {} matched replies".format(
            len(host_ctrl_sends), matched_replies
        ),
    )
    check(
        bool(actions)
        and actions[0] == RESULT_ACTION_START
        and actions[-1] == RESULT_ACTION_STOP
        and actions.count(RESULT_ACTION_QUERY) >= 2,
        "host CTRL action sequence mismatch {}".format(actions),
    )
    query_actions = [
        i for i, action in enumerate(actions) if action == RESULT_ACTION_QUERY
    ]
    check(
        len(queries) == len(query_actions),
        "query record count {} != QUERY sends {}".format(
            len(queries), len(query_actions)
        ),
    )
    ctrl_latencies = []
    queries_during_pause = 0
    paused_feedback_query = False
    pause_index = host_pause[0]["_index"] if host_pause else None
    resume_index = host_resume[0]["_index"] if host_resume else None
    for index, record in enumerate(queries):
        event = result_record_event(record)
        decoded = decode_s07_query_record(event["data"])
        check(
            record["status"] == 0
            and event["op"] == RESULT_OP_QUERY
            and event["instance"] == RESULT_INSTANCE
            and event["source"] == RESULT_SOURCE
            and decoded is not None,
            "query {} record mismatch".format(index),
        )
        if decoded is None:
            continue
        reply = decoded["reply"]
        ctrl_latencies.append(decoded["latency_us"])
        check(
            decoded["query_index"] == index
            and decoded["owner"] == host_ctrl_owner
            and reply["result"] == RESULT_REPLY_OK
            and reply["action"] == RESULT_ACTION_QUERY
            and reply["state"] == RESULT_STATE_RUNNING
            and reply["run"] == S07_RUN
            and reply["instance"] == RESULT_INSTANCE
            and reply["command_id"] == query_actions[index],
            "query {} association mismatch: {}".format(index, decoded),
        )
        if (
            pause_index is not None
            and resume_index is not None
            and pause_index < record["_index"] < resume_index
        ):
            queries_during_pause += 1
            if expected_latest:
                if (
                    reply["backpressure_hits"] > 0
                    and reply["overwrite_count"] > 0
                ):
                    paused_feedback_query = True
            else:
                if (
                    reply["backpressure_hits"] > 0
                    and reply["overload_count"] > 0
                    and reply["upstream_paused_count"] > 0
                    and reply["overwrite_count"] == 0
                ):
                    paused_feedback_query = True
        if index < len(query_actions) and query_actions[index] < len(
            host_ctrl_recvs
        ):
            recv_event = result_record_event(
                host_ctrl_recvs[query_actions[index]]
            )
            check(
                decode_s07_control_reply(recv_event["data"]) == reply,
                "query {} record != host recv reply".format(index),
            )
    check(
        queries_during_pause >= 1,
        "CTRL queries during pause {} < 1".format(queries_during_pause),
    )
    check(
        paused_feedback_query,
        "no CTRL query during pause carried backpressure/overload feedback",
    )
    if queries:
        last_record = queries[-1]
        last_event = result_record_event(last_record)
        last_decoded = decode_s07_query_record(last_event["data"])
        if last_decoded is not None:
            final_reply = last_decoded["reply"]
            expected_reply_counts = {
                "generated_count": len(card_generates),
                "sent_count": len(send_ok_seqs),
                "backpressure_hits": len(send_timeout_seqs),
                "overload_count": len(card_overloads),
                "upstream_paused_count": len(card_pauses),
                "overwrite_count": len(card_overwrites),
                "retry_count": len(card_retries),
                "last_sent_seq": send_ok_seqs[-1] if send_ok_seqs else 0,
            }
            for key, value in expected_reply_counts.items():
                check(
                    final_reply[key] == value,
                    "final query reply {} {} != {}".format(
                        key, final_reply[key], value
                    ),
                )
            check(
                final_reply["peak_rss_kib"] == card_peak_rss,
                "final query peak rss {} != card memory {}".format(
                    final_reply["peak_rss_kib"], card_peak_rss
                ),
            )

    host_memory = find(host_events, "memory")
    check(
        len(host_memory) == 1,
        "host memory record count {} != 1".format(len(host_memory)),
    )
    host_peak_rss = 0
    if host_memory:
        values = decode_s07_u64s(s07_record_data(host_memory[0]), 1)
        check(values is not None, "host memory record decode failed")
        if values is not None:
            host_peak_rss = values[0]
            check(
                host_peak_rss > 0,
                "host memory peak rss {} not positive".format(
                    host_peak_rss
                ),
            )
    host_done = find(host_events, "done")
    check(
        len(host_done) == 1,
        "host done record count {} != 1".format(len(host_done)),
    )
    if host_done:
        values = decode_s07_u64s(s07_record_data(host_done[0]), 2)
        check(
            values is not None
            and values[0] == len(accepted_seq)
            and values[1] == (accepted_seq[-1] if accepted_seq else 0),
            "host done summary mismatch: {}".format(values),
        )

    if failures:
        for item in failures:
            print("FAIL: T023 S07 {}".format(item))
        return False

    arrival_intervals_ms = []
    recv_times = [item["record"]["time_ns"] for item in valid_recvs]
    for i in range(1, len(recv_times)):
        arrival_intervals_ms.append(
            (recv_times[i] - recv_times[i - 1]) / 1000000.0
        )
    latency_max = max(ctrl_latencies) if ctrl_latencies else 0
    latency_avg = (
        sum(ctrl_latencies) / len(ctrl_latencies)
        if ctrl_latencies
        else 0.0
    )
    gap_total = sum(a["gap_delta"] for a in adopt_records)
    rejections = sum(rejection_counts.values())
    policy_name = "latest" if expected_latest else "sequential"
    print(
        "CASE T023.SlowConsumer.Order: policy={} accepted_seq={} "
        "accepted_seq_sorted_unique=true rpc_missing={} gaps={} "
        "rejections={} superseded={} backpressure_hits={} overload={} "
        "paused={} overwrites={} retries={} waited_ms={} "
        "ctrl_queries={} ctrl_queries_during_pause={} "
        "ctrl_latency_max_us={} ctrl_latency_avg_us={:.1f} "
        "peak_rss_kib=host:{}/card:{}".format(
            policy_name,
            accepted_seq,
            rpc_missing,
            gap_total,
            rejections,
            len(host_supersedes),
            len(send_timeout_seqs),
            len(card_overloads),
            len(card_pauses),
            len(card_overwrites),
            len(card_retries),
            waited_ms,
            len(queries),
            queries_during_pause,
            latency_max,
            latency_avg,
            host_peak_rss,
            card_peak_rss,
        )
    )
    print(
        "CASE T023.S07.Policy: build_policy={} host_policy={} "
        "card_policy={} observed_strategy={} latest_skips={} "
        "ordered_contiguous={}".format(
            expected_policy,
            host_policy,
            card_policy,
            policy_name,
            expected_latest,
            not expected_latest,
        )
    )
    if arrival_intervals_ms:
        print(
            "CASE T023.S07.Intervals: host_recv_count={} "
            "arrival_interval_ms_max={:.3f} arrival_interval_ms_avg={:.3f} "
            "pause_wait_ms={} no_cross_board_clock=true".format(
                len(valid_recvs),
                max(arrival_intervals_ms),
                sum(arrival_intervals_ms) / len(arrival_intervals_ms),
                waited_ms,
            )
        )
    else:
        print(
            "CASE T023.S07.Intervals: host_recv_count={} "
            "no_cross_board_clock=true".format(len(valid_recvs))
        )
    print(
        "CASE T023.S07.Resources: host_peak_rss_kib={} "
        "card_peak_rss_kib={} ctrl_latency_max_us={} "
        "gap_total={} rejections={}".format(
            host_peak_rss,
            card_peak_rss,
            latency_max,
            gap_total,
            rejections,
        )
    )
    print("CASE T023.S07.Events: host={} card={}".format(host_path, card_path))
    return True


def run_result_pair(work_dir, bin_dir, case_name):
    """Spawn card then host, run S02 or S05 fixture and verify records."""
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
    marker_paths = [
        Path(str(profile_path) + ".s05.started"),
        Path(str(profile_path) + ".s05.batch6.started"),
        Path(str(profile_path) + ".s07.started"),
        Path(str(profile_path) + ".s07.pressure"),
        Path(str(profile_path) + ".s07.pressure_failed"),
        Path(str(profile_path) + ".s07.done"),
        Path(str(profile_path) + ".s07.control_done"),
    ]
    card_stdout = work_dir / "card.stdout.log"
    card_stderr = work_dir / "card.stderr.log"
    host_stdout = work_dir / "host.stdout.log"
    host_stderr = work_dir / "host.stderr.log"
    for stale_path in (
        [profile_path, host_events_path, card_events_path, ready_path]
        + marker_paths
        + [card_stdout, card_stderr, host_stdout, host_stderr]
    ):
        try:
            stale_path.unlink()
        except FileNotFoundError:
            pass
    valid_request, vectors, expected_verdicts = build_functional_vectors(
        FUNCTIONAL_PAYLOAD
    )
    del valid_request
    expected_policy = expected_policy_for_bin_dir(bin_dir)
    if expected_policy is None:
        print(
            "FAIL: unsupported IBCS_RESULT_PREFER_LATEST value in {}".format(
                bin_dir
            )
        )
        return False
    task_label = S07_TASK if case_name == "S07" else "T021"
    write_result_profile(profile_path, case_name, vectors)
    ports, port_attempts = allocate_distinct_ports()
    endpoints = ["tcp://127.0.0.1:{}".format(port) for port in ports]
    if len(set(endpoints)) != PORT_COUNT:
        print("FAIL: scenario endpoints are not distinct")
        return False
    ctrl_endpoint, job_endpoint, result_endpoint = endpoints
    print(
        "CASE {}.Ports: case={} ctrl={} job={} result={} attempts={}".format(
            task_label,
            case_name,
            ctrl_endpoint,
            job_endpoint,
            result_endpoint,
            port_attempts,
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
        if not wait_for_ready(card_proc, ready_path, card_stdout, card_stderr):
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
            "CASE {}.Processes: case={} card_pid={} card_exit={} "
            "host_pid={} host_exit={} ready_before_host=true".format(
                task_label,
                case_name,
                card_proc.pid,
                card_code,
                host_proc.pid,
                host_code,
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
        if case_name == "S02":
            return verify_s02_events(
                host_events,
                card_events,
                vectors,
                expected_verdicts,
                host_events_path,
                card_events_path,
            )
        if case_name == "S07":
            return verify_s07_events(
                host_events,
                card_events,
                vectors,
                expected_verdicts,
                expected_policy,
                profile_path,
                host_events_path,
                card_events_path,
            )
        return verify_s05_events(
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


def s04_step(
    seq,
    op,
    mode,
    expect,
    compute,
    input_bytes=b"",
    malformed=None,
    reject_reason=0,
    recv_short=False,
    reply_extra=0,
    rows=0,
    cols=0,
    element_bytes=0,
):
    """Build one S04 expected script step descriptor."""
    return {
        "seq": seq,
        "op": op,
        "mode": mode,
        "expect": expect,
        "compute": compute,
        "input": input_bytes,
        "malformed": malformed,
        "reject_reason": reject_reason,
        "recv_short": recv_short,
        "reply_extra": reply_extra,
        "rows": rows,
        "cols": cols,
        "element_bytes": element_bytes,
    }


def s04_steps():
    """Return ordered S04 fixture steps shared with C++ binary.cpp."""
    canonical = BINARY_CANONICAL_INPUT
    return [
        s04_step(1, BINARY_OP_REVERSE, "reverse", "OK", True, canonical),
        s04_step(
            2, BINARY_OP_REVERSE, "reverse", "OK", True, bytes.fromhex("aa00")
        ),
        s04_step(3, BINARY_OP_REVERSE, "reverse", "TOO_SMALL", True, canonical),
        s04_step(
            4,
            BINARY_OP_REVERSE,
            "reverse",
            "OK",
            True,
            bytes.fromhex("102030"),
        ),
        s04_step(
            5,
            BINARY_OP_REVERSE,
            "reverse",
            "REJECTED",
            False,
            b"",
            reject_reason=BINARY_REJECT_EMPTY_INPUT,
        ),
        s04_step(
            6,
            BINARY_OP_REVERSE,
            "malformed",
            "GENERIC",
            False,
            canonical,
            malformed="short_header",
            reject_reason=BINARY_REJECT_HEADER_TOO_SHORT,
        ),
        s04_step(
            7,
            BINARY_OP_REVERSE,
            "malformed",
            "REJECTED",
            False,
            canonical,
            malformed="length_mismatch",
            reject_reason=BINARY_REJECT_LENGTH_INVALID,
        ),
        s04_step(
            8,
            BINARY_OP_REVERSE,
            "malformed",
            "REJECTED",
            False,
            canonical,
            malformed="length_overflow",
            reject_reason=BINARY_REJECT_LENGTH_INVALID,
        ),
        s04_step(
            9,
            BINARY_OP_REVERSE,
            "malformed",
            "REJECTED",
            False,
            canonical,
            malformed="length_wrap",
            reject_reason=BINARY_REJECT_LENGTH_INVALID,
        ),
        s04_step(
            10,
            BINARY_OP_UNKNOWN,
            "malformed",
            "REJECTED",
            False,
            canonical,
            malformed="unknown_op",
            reject_reason=BINARY_REJECT_UNKNOWN_OP,
        ),
        s04_step(
            11,
            BINARY_OP_REVERSE,
            "reverse",
            "GENERIC",
            False,
            canonical,
            reject_reason=BINARY_REJECT_RECV_TOO_SMALL,
            recv_short=True,
        ),
        s04_step(
            12,
            BINARY_OP_REVERSE,
            "reverse",
            "OK",
            True,
            bytes.fromhex("7e007f"),
        ),
        s04_step(
            13,
            BINARY_OP_CYCLIC,
            "cyclic",
            "OK",
            True,
            canonical,
            reply_extra=8,
            rows=2,
            cols=5,
            element_bytes=1,
        ),
        s04_step(
            14,
            BINARY_OP_CYCLIC,
            "cyclic",
            "OK",
            True,
            bytes.fromhex("0102030405"),
            rows=3,
            cols=1,
            element_bytes=1,
        ),
        s04_step(
            15,
            BINARY_OP_CYCLIC,
            "cyclic",
            "REJECTED",
            False,
            b"",
            reject_reason=BINARY_REJECT_EMPTY_INPUT,
            rows=4,
            cols=1,
            element_bytes=1,
        ),
        s04_step(
            16,
            BINARY_OP_CYCLIC,
            "cyclic",
            "REJECTED",
            False,
            bytes.fromhex("aabb"),
            reject_reason=BINARY_REJECT_ZERO_DIM,
            rows=0,
            cols=4,
            element_bytes=1,
        ),
        s04_step(
            17,
            BINARY_OP_CYCLIC,
            "cyclic",
            "REJECTED",
            False,
            bytes.fromhex("aabb"),
            reject_reason=BINARY_REJECT_DIM_OVERFLOW,
            rows=0xFFFFFFFF,
            cols=0xFFFFFFFF,
            element_bytes=0xFFFFFFFF,
        ),
        s04_step(
            18,
            BINARY_OP_CYCLIC,
            "cyclic",
            "REJECTED",
            False,
            bytes.fromhex("aabb"),
            reject_reason=BINARY_REJECT_DIM_TOO_LARGE,
            rows=4096,
            cols=4096,
            element_bytes=1024,
        ),
        s04_step(19, BINARY_OP_REVERSE, "local_limit", "LIMIT", False, b""),
        s04_step(
            20,
            BINARY_OP_REVERSE,
            "reverse",
            "OK",
            True,
            bytes.fromhex("5566"),
        ),
    ]


def s04_request_payload(step):
    """Return Event.data bytes for one S04 request step."""
    if step["mode"] == "local_limit":
        return b""
    if step["mode"] == "cyclic":
        meta = struct.pack(
            ">BBBBIII",
            BINARY_META_VERSION,
            0,
            0,
            0,
            step["rows"],
            step["cols"],
            step["element_bytes"],
        )
        return meta + step["input"]
    return step["input"]


def s04_request_frame(step):
    """Return expected wire request frame bytes or None for local limit."""
    if step["mode"] == "local_limit":
        return None
    payload = s04_request_payload(step)
    frame = encode_event(
        BINARY_KIND_REQUEST,
        0,
        step["op"],
        LOOP_INSTANCE,
        BINARY_RUN,
        LOOP_SOURCE,
        step["seq"],
        payload,
    )
    malformed = step["malformed"]
    if malformed == "short_header":
        frame = frame[: HEADER_BYTES - 1]
    elif malformed == "length_mismatch":
        frame = frame[:42] + struct.pack(">I", len(payload) + 1) + frame[46:]
    elif malformed == "length_overflow":
        frame = frame[:42] + struct.pack(">I", 0xFFFFFFFF) + frame[46:]
    elif malformed == "length_wrap":
        frame = frame[:42] + struct.pack(">I", 0xFFFFFFD6) + frame[46:]
    return frame


def s04_computed_output(step):
    """Independently compute expected card output for a compute step."""
    if not step["compute"]:
        return b""
    if step["mode"] == "reverse":
        return step["input"][::-1]
    if step["mode"] == "cyclic":
        data = step["input"]
        target = step["rows"] * step["cols"] * step["element_bytes"]
        if not data or target > BINARY_MAX_SCRIPT_OUTPUT_BYTES:
            return None
        size = len(data)
        return bytes(data[(size - 1) - (j % size)] for j in range(target))
    return None


def s04_needed_reply(step):
    """Return required reply frame bytes for one S04 step."""
    if step["expect"] == "LIMIT":
        return 0
    if step["expect"] in ("REJECTED", "GENERIC"):
        return HEADER_BYTES
    if step["mode"] == "cyclic":
        target = step["rows"] * step["cols"] * step["element_bytes"]
        return HEADER_BYTES + target
    return HEADER_BYTES + len(step["input"])


def s04_reply_cap(step):
    """Return host reply buffer capacity for one S04 step."""
    if step["expect"] == "LIMIT":
        return HEADER_BYTES + len(BINARY_CANONICAL_INPUT)
    if step["expect"] == "TOO_SMALL":
        return s04_needed_reply(step) - 1
    return s04_needed_reply(step) + step["reply_extra"]


def s04_call_status(step):
    """Return expected ibcsCall status for one S04 step."""
    if step["expect"] == "TOO_SMALL":
        return -4
    if step["expect"] == "LIMIT":
        return -5
    return 0


def s04_decision_code(step):
    """Return expected host decision status for one S04 step."""
    return {
        "OK": BINARY_DECISION_OK,
        "REJECTED": BINARY_DECISION_REJECTED,
        "GENERIC": BINARY_DECISION_GENERIC_REJECT,
        "TOO_SMALL": BINARY_DECISION_REPLY_TOO_SMALL,
        "LIMIT": BINARY_DECISION_LOCAL_LIMIT,
    }[step["expect"]]


def s04_reply_frame(step, output):
    """Return expected card reply frame for one wire step."""
    if step["expect"] in ("OK", "TOO_SMALL"):
        return encode_event(
            BINARY_KIND_REPLY,
            BINARY_STATUS_OK,
            step["op"],
            LOOP_INSTANCE,
            BINARY_RUN,
            LOOP_SOURCE,
            step["seq"],
            output,
        )
    if step["expect"] == "REJECTED":
        return encode_event(
            BINARY_KIND_REPLY,
            BINARY_STATUS_REJECTED,
            step["op"],
            LOOP_INSTANCE,
            BINARY_RUN,
            LOOP_SOURCE,
            step["seq"],
            b"",
        )
    if step["expect"] == "GENERIC":
        return encode_event(
            BINARY_KIND_REPLY,
            BINARY_STATUS_GENERIC_REJECT,
            0,
            LOOP_INSTANCE,
            0,
            LOOP_SOURCE,
            0,
            b"",
        )
    return None


def commit_s04_check(condition, message, failures):
    """Assert one T022 condition and collect failures for reporting."""
    try:
        assert condition, message
    except AssertionError as exc:
        failures.append(str(exc))


def verify_s04_events(
    host_events,
    card_events,
    vectors,
    expected_verdicts,
    host_events_path,
    card_events_path,
):
    """Validate S04 host/card events and Binary.Reverse assertions."""
    failures = []
    steps = s04_steps()
    wire_steps = [step for step in steps if step["mode"] != "local_limit"]

    expected_host_ops = ["decode"] * len(vectors) + ["open"]
    for step in steps:
        expected_host_ops.extend(["send", "recv", "decision"])
    expected_host_ops.append("close")
    expected_card_ops = ["decode"] * len(vectors) + ["open", "ready"]
    for step in wire_steps:
        expected_card_ops.extend(
            ["recv", "execute" if step["compute"] else "reject", "reply"]
        )
    expected_card_ops.append("close")

    host_ops_ok = check_operations("host", host_events, expected_host_ops)
    card_ops_ok = check_operations("card", card_events, expected_card_ops)
    commit_s04_check(
        host_ops_ok and card_ops_ok,
        "operation sequences do not match script",
        failures,
    )
    if not host_ops_ok or not card_ops_ok:
        for item in failures:
            print("FAIL: T022 S04 {}".format(item))
        return False

    host_decode = host_events[: len(vectors)]
    card_decode = card_events[: len(vectors)]
    host_decode_ok, host_verdicts = check_decode_vectors(
        "host", host_decode, vectors, expected_verdicts
    )
    card_decode_ok, card_verdicts = check_decode_vectors(
        "card", card_decode, vectors, expected_verdicts
    )
    commit_s04_check(
        host_decode_ok
        and card_decode_ok
        and host_verdicts == expected_verdicts
        and card_verdicts == expected_verdicts
        and host_verdicts == card_verdicts,
        "shared decode verdicts mismatch host={} card={} expected={}".format(
            host_verdicts, card_verdicts, expected_verdicts
        ),
        failures,
    )

    host_open = host_events[len(vectors)]
    host_close = host_events[-1]
    card_open = card_events[len(vectors)]
    card_ready = card_events[len(vectors) + 1]
    card_close = card_events[-1]
    for label, record in (
        ("host open", host_open),
        ("host close", host_close),
        ("card open", card_open),
        ("card ready", card_ready),
        ("card close", card_close),
    ):
        commit_s04_check(
            record["status"] == 0,
            "{} status {} != 0".format(label, record["status"]),
            failures,
        )

    host_offset = len(vectors) + 1
    card_offset = len(vectors) + 2
    host_step_records = []
    card_step_records = []
    for index, step in enumerate(steps):
        base = host_offset + (3 * index)
        host_step_records.append(host_events[base : base + 3])
    for index, step in enumerate(wire_steps):
        base = card_offset + (3 * index)
        card_step_records.append(card_events[base : base + 3])

    request_frames = {}
    expected_outputs = {}
    for index, step in enumerate(steps):
        send, recv, decision = host_step_records[index]
        payload = s04_request_payload(step)
        frame = s04_request_frame(step)
        output = s04_computed_output(step)
        expected_outputs[step["seq"]] = output
        call_status = s04_call_status(step)
        decision_code = s04_decision_code(step)
        needed = s04_needed_reply(step)
        if frame is not None:
            request_frames[step["seq"]] = frame
            expected_frame_hex = frame.hex()
            expected_frame_len = len(frame)
        else:
            expected_frame_hex = ""
            expected_frame_len = BINARY_DEFAULT_MAX_MESSAGE_BYTES + 1
        label = "host step {}".format(step["seq"])
        commit_s04_check(
            send["seq"] == step["seq"]
            and send["event_seq"] == step["seq"]
            and send["kind"] == BINARY_KIND_REQUEST
            and send["event_status"] == 0
            and send["op"] == step["op"]
            and send["instance"] == LOOP_INSTANCE
            and send["run"] == BINARY_RUN
            and send["source"] == LOOP_SOURCE
            and send["len"] == expected_frame_len
            and send["frame_hex"] == expected_frame_hex
            and send["data_hex"] == payload.hex()
            and send["data_len"] == len(payload)
            and send["status"] == call_status,
            "{} send mismatch".format(label),
            failures,
        )

        if step["expect"] in ("OK", "REJECTED", "GENERIC"):
            reply_frame = s04_reply_frame(step, output)
            reply_status = {
                "OK": BINARY_STATUS_OK,
                "REJECTED": BINARY_STATUS_REJECTED,
                "GENERIC": BINARY_STATUS_GENERIC_REJECT,
            }[step["expect"]]
            reply_op = 0 if step["expect"] == "GENERIC" else step["op"]
            reply_seq = 0 if step["expect"] == "GENERIC" else step["seq"]
            reply_run = 0 if step["expect"] == "GENERIC" else BINARY_RUN
            reply_data = (
                output if step["expect"] == "OK" else b""
            )
            commit_s04_check(
                recv["status"] == call_status
                and recv["len"] == len(reply_frame)
                and recv["seq"] == reply_seq
                and recv["event_seq"] == reply_seq
                and recv["kind"] == BINARY_KIND_REPLY
                and recv["event_status"] == reply_status
                and recv["op"] == reply_op
                and recv["instance"] == LOOP_INSTANCE
                and recv["run"] == reply_run
                and recv["source"] == LOOP_SOURCE
                and recv["frame_hex"] == reply_frame.hex()
                and recv["data_hex"] == reply_data.hex()
                and recv["data_len"] == len(reply_data),
                "{} recv mismatch".format(label),
                failures,
            )
            decision_frame_hex = reply_frame.hex()
            decision_len = len(reply_frame)
        else:
            commit_s04_check(
                recv["status"] == call_status
                and recv["len"] == needed
                and recv["seq"] == 0
                and recv["event_seq"] == 0
                and recv["kind"] == 0
                and recv["op"] == 0
                and recv["frame_hex"] == ""
                and recv["data_hex"] == ""
                and recv["data_len"] == 0,
                "{} recv capacity mismatch".format(label),
                failures,
            )
            decision_frame_hex = ""
            decision_len = needed

        decision_data = output if step["expect"] == "OK" else b""
        commit_s04_check(
            decision["seq"] == step["seq"]
            and decision["event_seq"] == step["seq"]
            and decision["kind"] == BINARY_KIND_DECISION
            and decision["event_status"] == decision_code
            and decision["op"] == step["op"]
            and decision["instance"] == LOOP_INSTANCE
            and decision["run"] == BINARY_RUN
            and decision["source"] == LOOP_SOURCE
            and decision["len"] == decision_len
            and decision["status"] == call_status
            and decision["frame_hex"] == decision_frame_hex
            and decision["data_hex"] == decision_data.hex(),
            "{} decision {} != {}".format(
                label, decision["event_status"], decision_code
            ),
            failures,
        )

    execute_seqs = []
    reject_records = []
    for index, step in enumerate(wire_steps):
        recv, action, reply = card_step_records[index]
        frame = request_frames[step["seq"]]
        payload = s04_request_payload(step)
        label = "card step {}".format(step["seq"])
        # The callback received a full frame. This limit belongs to the
        # card's scripted business buffer, not the server transport.
        if step["recv_short"]:
            commit_s04_check(
                recv["status"] == -4
                and recv["len"] == len(frame)
                and recv["frame_hex"] == ""
                and recv["kind"] == 0
                and recv["event_seq"] == 0
                and recv["data_hex"] == "",
                "{} recv too small mismatch".format(label),
                failures,
            )
        elif step["malformed"] == "short_header":
            commit_s04_check(
                recv["status"] == 0
                and recv["len"] == len(frame)
                and recv["frame_hex"] == frame.hex()
                and recv["kind"] == 0
                and recv["event_seq"] == 0
                and recv["data_hex"] == "",
                "{} short header recv mismatch".format(label),
                failures,
            )
        elif step["malformed"] in (
            "length_mismatch",
            "length_overflow",
            "length_wrap",
        ):
            commit_s04_check(
                recv["status"] == 0
                and recv["len"] == len(frame)
                and recv["frame_hex"] == frame.hex()
                and recv["kind"] == BINARY_KIND_REQUEST
                and recv["event_status"] == 0
                and recv["op"] == step["op"]
                and recv["instance"] == LOOP_INSTANCE
                and recv["run"] == BINARY_RUN
                and recv["source"] == LOOP_SOURCE
                and recv["event_seq"] == step["seq"]
                and recv["data_hex"] == ""
                and recv["data_len"] == 0,
                "{} malformed length recv mismatch".format(label),
                failures,
            )
        else:
            commit_s04_check(
                recv["status"] == 0
                and recv["len"] == len(frame)
                and recv["frame_hex"] == frame.hex()
                and recv["kind"] == BINARY_KIND_REQUEST
                and recv["event_status"] == 0
                and recv["op"] == step["op"]
                and recv["instance"] == LOOP_INSTANCE
                and recv["run"] == BINARY_RUN
                and recv["source"] == LOOP_SOURCE
                and recv["event_seq"] == step["seq"]
                and recv["data_hex"] == payload.hex()
                and recv["data_len"] == len(payload),
                "{} recv mismatch".format(label),
                failures,
            )

        if step["compute"]:
            output = expected_outputs[step["seq"]]
            execute_seqs.append(action["event_seq"])
            commit_s04_check(
                action["operation"] == "execute"
                and action["seq"] == step["seq"]
                and action["event_seq"] == step["seq"]
                and action["kind"] == BINARY_KIND_EXECUTE
                and action["event_status"] == 0
                and action["op"] == step["op"]
                and action["instance"] == LOOP_INSTANCE
                and action["run"] == BINARY_RUN
                and action["source"] == LOOP_SOURCE
                and action["len"] == len(output)
                and action["frame_hex"] == ""
                and action["data_hex"] == output.hex()
                and action["data_len"] == len(output)
                and action["status"] == 0,
                "{} execute mismatch".format(label),
                failures,
            )
        else:
            reject_records.append((step["seq"], action))
            header_available = not (
                step["malformed"] == "short_header" or step["recv_short"]
            )
            want_op = step["op"] if header_available else 0
            want_seq = step["seq"] if header_available else 0
            commit_s04_check(
                action["operation"] == "reject"
                and action["seq"] == want_seq
                and action["event_seq"] == want_seq
                and action["kind"] == BINARY_KIND_REJECT
                and action["event_status"] == step["reject_reason"]
                and action["op"] == want_op
                and action["instance"] == LOOP_INSTANCE
                and action["run"] == BINARY_RUN
                and action["source"] == LOOP_SOURCE
                and action["len"] == 0
                and action["data_hex"] == ""
                and action["data_len"] == 0
                and action["status"] == 0,
                "{} reject reason {} != {}".format(
                    label, action["event_status"], step["reject_reason"]
                ),
                failures,
            )

        reply_frame = s04_reply_frame(
            step, expected_outputs[step["seq"]]
        )
        reply_status = BINARY_STATUS_OK
        reply_op = step["op"]
        reply_seq = step["seq"]
        reply_run = BINARY_RUN
        reply_data = expected_outputs[step["seq"]]
        if step["expect"] == "REJECTED":
            reply_status = BINARY_STATUS_REJECTED
            reply_data = b""
        elif step["expect"] == "GENERIC":
            reply_status = BINARY_STATUS_GENERIC_REJECT
            reply_op = 0
            reply_seq = 0
            reply_run = 0
            reply_data = b""
        commit_s04_check(
            reply["status"] == 0
            and reply["len"] == len(reply_frame)
            and reply["frame_hex"] == reply_frame.hex()
            and reply["seq"] == reply_seq
            and reply["event_seq"] == reply_seq
            and reply["kind"] == BINARY_KIND_REPLY
            and reply["event_status"] == reply_status
            and reply["op"] == reply_op
            and reply["instance"] == LOOP_INSTANCE
            and reply["run"] == reply_run
            and reply["source"] == LOOP_SOURCE
            and reply["data_hex"] == reply_data.hex()
            and reply["data_len"] == len(reply_data),
            "{} reply mismatch".format(label),
            failures,
        )

    expected_execute_seqs = [
        step["seq"] for step in wire_steps if step["compute"]
    ]
    commit_s04_check(
        execute_seqs == expected_execute_seqs,
        "execute seqs {} != {}".format(execute_seqs, expected_execute_seqs),
        failures,
    )
    expected_rejects = [
        (step["seq"], step["reject_reason"])
        for step in wire_steps
        if not step["compute"]
    ]
    actual_rejects = [
        (seq, record["event_status"]) for seq, record in reject_records
    ]
    commit_s04_check(
        actual_rejects == expected_rejects,
        "reject reasons {} != {}".format(actual_rejects, expected_rejects),
        failures,
    )
    commit_s04_check(
        not any(
            record["event_seq"] == 19
            or record["len"] == BINARY_DEFAULT_MAX_MESSAGE_BYTES + 1
            for record in card_events
        ),
        "card observed local M+1 request",
        failures,
    )

    first_send, first_recv, first_decision = host_step_records[0]
    reply_data = bytes.fromhex(first_recv["data_hex"])
    request_op = first_send["op"]
    reply_op = first_recv["op"]
    try:
        assert first_send["kind"] == BINARY_KIND_REQUEST
        assert first_send["event_seq"] == 1
        assert first_send["len"] == 50
        assert first_send["data_len"] == 4
        assert (
            reply_data == bytes.fromhex("42 FF 00 41")
            and reply_op == request_op
        )
        assert first_decision["event_status"] == BINARY_DECISION_OK
    except AssertionError as exc:
        failures.append(
            "Binary.Reverse assertion reply.data == bytes.fromhex("
            '"42 FF 00 41") and reply.op == request.op failed: '
            "data={} reply_op={:#x} request_op={:#x}".format(
                reply_data.hex(), reply_op, request_op
            )
        )

    second_send, second_recv, _ = host_step_records[1]
    second_data = bytes.fromhex(second_recv["data_hex"])
    commit_s04_check(
        second_recv["len"] == 48
        and second_data == bytes.fromhex("00aa")
        and second_data != reply_data
        and second_send["event_seq"] == 2,
        "different length vector reused old response",
        failures,
    )

    empty_rejects = [
        record["event_status"]
        for seq, record in reject_records
        if seq in (5, 15)
    ]
    commit_s04_check(
        empty_rejects
        == [BINARY_REJECT_EMPTY_INPUT, BINARY_REJECT_EMPTY_INPUT],
        "empty segment reject convention mismatch: {}".format(empty_rejects),
        failures,
    )
    dim_rejects = {
        seq: record["event_status"]
        for seq, record in reject_records
        if seq in (16, 17, 18)
    }
    commit_s04_check(
        dim_rejects
        == {
            16: BINARY_REJECT_ZERO_DIM,
            17: BINARY_REJECT_DIM_OVERFLOW,
            18: BINARY_REJECT_DIM_TOO_LARGE,
        },
        "dimension boundary rejects mismatch: {}".format(dim_rejects),
        failures,
    )

    limit_send, limit_recv, limit_decision = host_step_records[18]
    commit_s04_check(
        limit_send["len"] == BINARY_DEFAULT_MAX_MESSAGE_BYTES + 1
        and limit_send["status"] == -5
        and limit_send["frame_hex"] == ""
        and limit_recv["status"] == -5
        and limit_recv["len"] == 0
        and limit_decision["event_status"] == BINARY_DECISION_LOCAL_LIMIT,
        "local M+1 limit handling mismatch",
        failures,
    )
    small_send, small_recv, small_decision = host_step_records[2]
    commit_s04_check(
        small_send["status"] == -4
        and small_recv["status"] == -4
        and small_recv["len"] == 50
        and small_recv["frame_hex"] == ""
        and small_decision["event_status"] == BINARY_DECISION_REPLY_TOO_SMALL,
        "host reply capacity one less mismatch",
        failures,
    )
    recv_short_records = card_step_records[10]
    commit_s04_check(
        recv_short_records[0]["status"] == -4
        and recv_short_records[0]["len"] == 50
        and recv_short_records[1]["event_status"]
        == BINARY_REJECT_RECV_TOO_SMALL,
        "card business buffer one byte short mismatch",
        failures,
    )
    cyclic_expand = host_step_records[12]
    cyclic_shrink = host_step_records[13]
    commit_s04_check(
        cyclic_expand[0]["len"] == 66
        and cyclic_expand[1]["len"] == 56
        and cyclic_expand[2]["event_status"] == BINARY_DECISION_OK
        and cyclic_expand[2]["data_hex"] == "42ff004142ff004142ff",
        "cyclic expand mismatch",
        failures,
    )
    commit_s04_check(
        cyclic_shrink[1]["len"] == 49
        and cyclic_shrink[2]["event_status"] == BINARY_DECISION_OK
        and cyclic_shrink[2]["data_hex"] == "050403",
        "cyclic shrink mismatch",
        failures,
    )
    commit_s04_check(
        host_step_records[19][2]["event_status"] == BINARY_DECISION_OK
        and host_step_records[19][1]["data_hex"] == "6655",
        "post-limit request did not recover new response",
        failures,
    )

    if failures:
        for item in failures:
            print("FAIL: T022 S04 {}".format(item))
        return False

    print(
        "CASE T022.Binary.Reverse: reply_data={} reply_op={:#x} "
        "request_op={:#x} request_frame_len=50 request_data_len=4".format(
            reply_data.hex(), reply_op, request_op
        )
    )
    print(
        "CASE T022.Script: steps={} wire={} execute={} rejected={} "
        "generic={} too_small={} local_limit=1".format(
            len(steps),
            len(wire_steps),
            len(execute_seqs),
            len(
                [
                    item
                    for item in actual_rejects
                    if item[1] != BINARY_REJECT_RECV_TOO_SMALL
                    and item[1] != BINARY_REJECT_HEADER_TOO_SHORT
                ]
            ),
            2,
            1,
        )
    )
    print(
        "CASE T022.EmptyAndDims: empty_convention=REJECTED "
        "empty_reasons={} dim_reasons={} execute_seqs={}".format(
            empty_rejects, sorted(dim_rejects.items()), execute_seqs
        )
    )
    print(
        "CASE T022.Capacity: reply_cap_equal={} reply_cap_one_less={} "
        "reply_cap_extra={} recv_cap_one_less={} recv_buffer=business "
        "local_m_plus_1={} "
        "sentinels_unchanged=true".format(
            s04_reply_cap(steps[0]) == s04_needed_reply(steps[0]),
            s04_reply_cap(steps[2]) + 1 == s04_needed_reply(steps[2]),
            s04_reply_cap(steps[12]) > s04_needed_reply(steps[12]),
            recv_short_records[0]["status"] == -4,
            limit_send["len"],
        )
    )
    print(
        "CASE T022.Cyclic: expand_hex={} shrink_hex={} index_recompute=true".format(
            cyclic_expand[2]["data_hex"], cyclic_shrink[2]["data_hex"]
        )
    )
    print(
        "CASE T022.Events: host={} card={}".format(
            host_events_path, card_events_path
        )
    )
    return True


def write_binary_profile(path, vectors):
    """Create the shared S04 profile with canonical payload and vectors."""
    lines = [
        "case=S04",
        "source={}".format(LOOP_SOURCE),
        "count={}".format(BINARY_WIRE_COUNT),
        "input_bytes={}".format(len(BINARY_CANONICAL_INPUT)),
        "output_bytes={}".format(BINARY_MAX_SCRIPT_OUTPUT_BYTES),
        "interval_ms=0",
        "processing_ms=0",
        "pause_at=-1",
        "payload_hex={}".format(BINARY_CANONICAL_INPUT.hex()),
    ]
    for vector in vectors:
        lines.append("vector_hex={}".format(vector.hex()))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def run_s04_pair(work_dir, bin_dir, case_name):
    """Spawn card then host, run S04 binary fixture and verify records."""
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
    write_binary_profile(profile_path, vectors)

    ports, port_attempts = allocate_distinct_ports()
    endpoints = ["tcp://127.0.0.1:{}".format(port) for port in ports]
    if len(set(endpoints)) != PORT_COUNT:
        print("FAIL: scenario endpoints are not distinct")
        return False
    ctrl_endpoint, job_endpoint, result_endpoint = endpoints
    print(
        "CASE T022.Ports: ctrl={} job={} result={} attempts={}".format(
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
        if not wait_for_ready(card_proc, ready_path, card_stdout, card_stderr):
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
            "CASE T022.Processes: card_pid={} card_exit={} host_pid={} "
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
        return verify_s04_events(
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


def encode_s08_request(action, mode, command_id):
    """Serialize one S08 control request business payload."""
    return struct.pack(">BBBBQ", 1, action, mode, 0, command_id)


def decode_s08_request(data):
    """Decode and validate one S08 control request payload."""
    if len(data) != S08_REQUEST_BYTES:
        return None
    version, action, mode, reserved, command_id = struct.unpack(
        ">BBBBQ", data
    )
    if (
        version != 1
        or reserved != 0
        or action not in S08_ACTION_OPS
        or mode not in (0, S08_MODE_EXEC_EXIT, S08_MODE_SILENT)
    ):
        return None
    return {"action": action, "mode": mode, "command_id": command_id}


def decode_s08_reply(data):
    """Decode and validate one S08 control reply payload."""
    if len(data) != S08_REPLY_BYTES:
        return None
    fields = struct.unpack(">BBBBB3s5Q", data)
    (
        version,
        result,
        action,
        state,
        ready,
        reserved,
        command_id,
        instance,
        run,
        owner,
        tail,
    ) = fields
    if (
        version != 1
        or reserved != b"\x00\x00\x00"
        or tail != 0
        or result not in (0, 1, 2)
        or action not in S08_ACTION_OPS
        or state not in S08_STATE_NAMES
        or ready not in (0, 1)
    ):
        return None
    return {
        "result": result,
        "action": action,
        "state": state,
        "ready": ready,
        "command_id": command_id,
        "instance": instance,
        "run": run,
        "owner": owner,
    }


def decode_s08_record(data):
    """Decode one 72-byte S08 host or card record payload."""
    if len(data) != S08_RECORD_BYTES:
        return None
    fields = struct.unpack(">BBBBBBH8Q", data)
    (
        version,
        outcome,
        window,
        state,
        ready,
        flags,
        reserved,
        command_id,
        instance,
        run,
        owner,
        source,
        seq,
        target,
        extra,
    ) = fields
    if version != 1 or reserved != 0:
        return None
    return {
        "outcome": outcome,
        "window": window,
        "state": state,
        "ready": ready,
        "flags": flags,
        "command_id": command_id,
        "instance": instance,
        "run": run,
        "owner": owner,
        "source": source,
        "seq": seq,
        "target": target,
        "extra": extra,
    }


def decode_s08_summary(data):
    """Decode one S08 host summary payload."""
    if len(data) != S08_SUMMARY_BYTES:
        return None
    header = data[:8]
    if header[0] != 1 or any(value != 0 for value in header[1:]):
        return None
    values = struct.unpack(
        ">{}Q".format(S08_SUMMARY_FIELDS), data[8:]
    )
    return {
        name: values[index]
        for index, name in enumerate(S08_SUMMARY_NAMES)
    }


def write_s08_profile(path, phase, instance, vectors):
    """Create one S08 phase profile with instance and START template."""
    if phase == "execute":
        mode = S08_MODE_EXEC_EXIT
        count = S08_EXEC_COUNT
    else:
        mode = S08_MODE_SILENT
        count = S08_SILENT_COUNT
    template = encode_s08_request(S08_ACTION_START, mode, S08_COMMAND_ID)
    lines = [
        "case=S08",
        "source={}".format(LOOP_SOURCE),
        "count={}".format(count),
        "input_bytes={}".format(S08_REQUEST_BYTES),
        "output_bytes={}".format(S08_REPLY_BYTES),
        "interval_ms=0",
        "processing_ms=0",
        "pause_at=-1",
        "instance={}".format(instance),
        "payload_hex={}".format(template.hex()),
    ]
    for vector in vectors:
        lines.append("vector_hex={}".format(vector.hex()))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def s08_observation_plan(phase):
    """Return expected host observation order, windows and reasons."""
    if phase == "execute":
        return [
            {
                "instance": S08_INSTANCE_X,
                "seq": 7,
                "target": 7007,
                "window": S08_WINDOW_POST_DISCOVERY,
                "accept": False,
                "reason": S08_OBS_REJECT_OLD_INSTANCE,
                "origin": "card_x",
            },
            {
                "instance": S08_INSTANCE_Y,
                "seq": 7,
                "target": 8007,
                "window": S08_WINDOW_POST_DISCOVERY,
                "accept": False,
                "reason": S08_OBS_REJECT_NOT_READY,
                "origin": "card_y",
            },
            {
                "instance": S08_INSTANCE_X,
                "seq": 7,
                "target": 7007,
                "window": S08_WINDOW_POST_DISCOVERY,
                "accept": False,
                "reason": S08_OBS_REJECT_OLD_INSTANCE,
                "origin": "card_y",
            },
            {
                "instance": S08_INSTANCE_Y,
                "seq": 7,
                "target": 8007,
                "window": S08_WINDOW_POST_RECOVERY,
                "accept": True,
                "reason": S08_OBS_ACCEPTED,
                "origin": "card_y",
            },
            {
                "instance": S08_INSTANCE_X,
                "seq": 7,
                "target": 7007,
                "window": S08_WINDOW_POST_RECOVERY,
                "accept": False,
                "reason": S08_OBS_REJECT_OLD_INSTANCE,
                "origin": "card_y",
            },
            {
                "instance": S08_INSTANCE_Y,
                "seq": 8,
                "target": 8008,
                "window": S08_WINDOW_POST_RECOVERY,
                "accept": True,
                "reason": S08_OBS_ACCEPTED,
                "origin": "card_y",
            },
            {
                "instance": S08_INSTANCE_X,
                "seq": 7,
                "target": 7007,
                "window": S08_WINDOW_POST_RECOVERY,
                "accept": False,
                "reason": S08_OBS_REJECT_OLD_INSTANCE,
                "origin": "card_y",
            },
        ]
    return [
        {
            "instance": S08_INSTANCE_X,
            "seq": 5,
            "target": 7005,
            "window": S08_WINDOW_PRE_DISCOVERY,
            "accept": True,
            "reason": S08_OBS_ACCEPTED,
            "origin": "card_x",
        },
        {
            "instance": S08_INSTANCE_X,
            "seq": 6,
            "target": 7006,
            "window": S08_WINDOW_PRE_DISCOVERY,
            "accept": True,
            "reason": S08_OBS_ACCEPTED,
            "origin": "card_x",
        },
        {
            "instance": S08_INSTANCE_X,
            "seq": 7,
            "target": 7007,
            "window": S08_WINDOW_PRE_DISCOVERY,
            "accept": True,
            "reason": S08_OBS_ACCEPTED,
            "origin": "card_y",
        },
        {
            "instance": S08_INSTANCE_Y,
            "seq": 7,
            "target": 8007,
            "window": S08_WINDOW_POST_DISCOVERY,
            "accept": False,
            "reason": S08_OBS_REJECT_UNVERIFIED_INSTANCE,
            "origin": "card_y",
        },
        {
            "instance": S08_INSTANCE_Y,
            "seq": 7,
            "target": 8007,
            "window": S08_WINDOW_POST_DISCOVERY,
            "accept": False,
            "reason": S08_OBS_REJECT_NOT_READY,
            "origin": "card_y",
        },
        {
            "instance": S08_INSTANCE_Y,
            "seq": 7,
            "target": 8007,
            "window": S08_WINDOW_POST_RECOVERY,
            "accept": True,
            "reason": S08_OBS_ACCEPTED,
            "origin": "card_y",
        },
        {
            "instance": S08_INSTANCE_X,
            "seq": 7,
            "target": 7007,
            "window": S08_WINDOW_POST_RECOVERY,
            "accept": False,
            "reason": S08_OBS_REJECT_OLD_INSTANCE,
            "origin": "card_y",
        },
        {
            "instance": S08_INSTANCE_Y,
            "seq": 8,
            "target": 8008,
            "window": S08_WINDOW_POST_RECOVERY,
            "accept": True,
            "reason": S08_OBS_ACCEPTED,
            "origin": "card_y",
        },
    ]


def s08_card_x_send_plan(phase):
    """Return expected observation frames sent by the old card instance."""
    if phase == "execute":
        return [{"instance": S08_INSTANCE_X, "seq": 7, "target": 7007}]
    return [
        {"instance": S08_INSTANCE_X, "seq": 5, "target": 7005},
        {"instance": S08_INSTANCE_X, "seq": 6, "target": 7006},
    ]


def s08_card_y_send_plan(phase):
    """Return expected observation frames sent by the new instance."""
    if phase == "execute":
        return [
            {
                "instance": S08_INSTANCE_Y,
                "seq": 7,
                "target": 8007,
                "inject": False,
            },
            {
                "instance": S08_INSTANCE_X,
                "seq": 7,
                "target": 7007,
                "inject": True,
            },
            {
                "instance": S08_INSTANCE_Y,
                "seq": 7,
                "target": 8007,
                "inject": False,
            },
            {
                "instance": S08_INSTANCE_X,
                "seq": 7,
                "target": 7007,
                "inject": True,
            },
            {
                "instance": S08_INSTANCE_Y,
                "seq": 8,
                "target": 8008,
                "inject": False,
            },
            {
                "instance": S08_INSTANCE_X,
                "seq": 7,
                "target": 7007,
                "inject": True,
            },
        ]
    return [
        {
            "instance": S08_INSTANCE_X,
            "seq": 7,
            "target": 7007,
            "inject": True,
        },
        {
            "instance": S08_INSTANCE_Y,
            "seq": 7,
            "target": 8007,
            "inject": False,
        },
        {
            "instance": S08_INSTANCE_Y,
            "seq": 7,
            "target": 8007,
            "inject": False,
        },
        {
            "instance": S08_INSTANCE_Y,
            "seq": 7,
            "target": 8007,
            "inject": False,
        },
        {
            "instance": S08_INSTANCE_X,
            "seq": 7,
            "target": 7007,
            "inject": True,
        },
        {
            "instance": S08_INSTANCE_Y,
            "seq": 8,
            "target": 8008,
            "inject": False,
        },
    ]


def s08_query_plan(phase):
    """Return expected query replies, outcomes and host decisions."""
    if phase == "execute":
        return [
            {
                "command_id": 71,
                "outcome": S08_QUERY_NOT_READY,
                "state": S08_STATE_NOT_READY,
                "ready": 0,
                "run": 0,
                "owner": 0,
            },
            {
                "command_id": 72,
                "outcome": S08_QUERY_IDLE_UNKNOWN,
                "state": S08_STATE_IDLE,
                "ready": 1,
                "run": 0,
                "owner": 0,
            },
            {
                "command_id": 73,
                "outcome": S08_QUERY_BATCH_MISMATCH,
                "state": S08_STATE_RUNNING,
                "ready": 1,
                "run": 8,
                "owner": 70,
            },
            {
                "command_id": 74,
                "outcome": S08_QUERY_OWNER_MISMATCH,
                "state": S08_STATE_RUNNING,
                "ready": 1,
                "run": 7,
                "owner": 99,
            },
            {
                "command_id": 75,
                "outcome": S08_QUERY_VERIFIED,
                "state": S08_STATE_RUNNING,
                "ready": 1,
                "run": 7,
                "owner": 70,
            },
        ]
    return [
        {
            "command_id": 71,
            "outcome": S08_QUERY_NOT_READY,
            "state": S08_STATE_NOT_READY,
            "ready": 0,
            "run": 0,
            "owner": 0,
        },
        {
            "command_id": 72,
            "outcome": S08_QUERY_VERIFIED,
            "state": S08_STATE_RUNNING,
            "ready": 1,
            "run": 7,
            "owner": 70,
        },
    ]


def verify_s08_events(
    phase,
    host_events,
    card_x_events,
    card_y_events,
    vectors,
    expected_verdicts,
    times,
    host_path,
    card_x_path,
    card_y_path,
):
    """Validate S08 restart records, time ordering and Restart.Instance."""
    failures = []

    def check(condition, message):
        if not condition:
            failures.append(message)
        return condition

    def commit_assert(condition, message):
        try:
            assert condition, message
        except AssertionError as exc:
            failures.append(str(exc))

    for events in (host_events, card_x_events, card_y_events):
        for index, record in enumerate(events):
            record["_index"] = index

    result_verify_prefix("host", host_events, vectors, expected_verdicts, failures)
    result_verify_prefix(
        "card_x", card_x_events, vectors, expected_verdicts, failures
    )
    result_verify_prefix(
        "card_y", card_y_events, vectors, expected_verdicts, failures
    )

    def records_of(events, operation):
        return [record for record in events if record["operation"] == operation]

    def decoded_records(events, operation, role):
        items = []
        for record in records_of(events, operation):
            data = bytes.fromhex(record["data_hex"]) if record["data_hex"] else b""
            decoded = decode_s08_record(data)
            if decoded is None:
                failures.append(
                    "{} {} record seq={} decode failed".format(
                        role, operation, record["seq"]
                    )
                )
                continue
            items.append((record, decoded))
        return items

    def observation_frames(events, operation, role):
        frames = []
        for record in records_of(events, operation):
            if not record["frame_hex"]:
                failures.append(
                    "{} {} record missing frame".format(role, operation)
                )
                continue
            event = result_record_event(record)
            decoded = decode_event_frame(bytes.fromhex(record["frame_hex"]))
            check(
                decoded is not None
                and all(
                    decoded[key] == event[key]
                    for key in (
                        "kind",
                        "status",
                        "op",
                        "instance",
                        "run",
                        "source",
                        "seq",
                        "data",
                    )
                ),
                "{} {} seq={} frame/record mismatch".format(
                    role, operation, record["seq"]
                ),
            )
            payload = decode_result_observation(event["data"])
            if payload is None or payload["count"] != 1:
                failures.append(
                    "{} {} seq={} observation payload invalid".format(
                        role, operation, record["seq"]
                    )
                )
                continue
            check(
                event["kind"] == RESULT_KIND_OBSERVATION
                and event["status"] == RESULT_STATUS_OK
                and event["source"] == RESULT_SOURCE
                and event["run"] == S08_RUN,
                "{} {} seq={} observation header mismatch".format(
                    role, operation, record["seq"]
                ),
            )
            frames.append(
                {
                    "record": record,
                    "event": event,
                    "instance": event["instance"],
                    "run": event["run"],
                    "seq": event["seq"],
                    "target": payload["targets"][0],
                    "frame_hex": record["frame_hex"],
                }
            )
        return frames

    # Host channel opens, closes and control frame exchange.
    for operation in ("open_result", "open_ctrl", "close_result", "close_ctrl"):
        items = records_of(host_events, operation)
        check(len(items) == 1, "host {} count {} != 1".format(operation, len(items)))
        if items:
            check(items[0]["status"] == 0, "host {} status".format(operation))
    host_open_result = records_of(host_events, "open_result")
    host_open_ctrl = records_of(host_events, "open_ctrl")
    if host_open_result and host_open_ctrl:
        check(
            host_open_result[0]["_index"] < host_open_ctrl[0]["_index"],
            "host RESULT not opened before CTRL",
        )

    host_send_records = records_of(host_events, "send")
    host_sends = []
    for record in host_send_records:
        event = result_record_event(record)
        request = decode_s08_request(event["data"])
        result_check_frame(record, "host send seq={}".format(record["seq"]), failures)
        check(
            event["kind"] == KIND_REQUEST
            and event["source"] == RESULT_SOURCE
            and event["run"] == 0
            and request is not None
            and event["seq"] == request["command_id"]
            and record["seq"] == request["command_id"]
            and event["op"] == S08_ACTION_OPS.get(request["action"])
            and record["status"] in (0, -3),
            "host send seq={} header mismatch".format(record["seq"]),
        )
        if request is None:
            continue
        host_sends.append(
            {"record": record, "event": event, "request": request}
        )
    check(len(host_sends) > 0, "host sent no control requests")
    if host_sends:
        first = host_sends[0]
        check(
            first["request"]["action"] == S08_ACTION_START
            and first["request"]["command_id"] == S08_COMMAND_ID
            and first["request"]["mode"]
            == (
                S08_MODE_EXEC_EXIT
                if phase == "execute"
                else S08_MODE_SILENT
            ),
            "host first request is not scripted START",
        )
    disallowed_sends = []
    for index, item in enumerate(host_sends):
        request = item["request"]
        if index == 0:
            if request["action"] != S08_ACTION_START:
                disallowed_sends.append(item)
            continue
        if request["action"] != S08_ACTION_QUERY or request["mode"] != 0:
            disallowed_sends.append(item)
    check(
        not disallowed_sends,
        "host sent non-query commands after START: {}".format(
            [
                (item["request"]["action"], item["request"]["command_id"])
                for item in disallowed_sends
            ]
        ),
    )
    query_sends = [
        item for item in host_sends if item["request"]["action"] == S08_ACTION_QUERY
    ]

    host_recvs = records_of(host_events, "recv")
    host_ctrl_recvs = [
        record
        for record in host_recvs
        if record["status"] == 0
        and record["frame_hex"]
        and record["kind"] == KIND_REPLY
    ]
    host_timeout_recvs = [
        record for record in host_recvs if record["status"] == -3
    ]
    if phase == "execute":
        check(
            host_sends
            and host_sends[0]["record"]["status"] == -3,
            "execute START call did not time out",
        )
        started_timeout = any(
            record["len"] == 0 and record["frame_hex"] == ""
            for record in host_timeout_recvs
        )
        check(started_timeout, "execute START timeout recv missing")
    else:
        check(
            host_sends and host_sends[0]["record"]["status"] == 0,
            "silent START call did not complete",
        )
        if host_ctrl_recvs:
            start_recv = host_ctrl_recvs[0]
            event = result_record_event(start_recv)
            reply = decode_s08_reply(event["data"])
            check(
                event["kind"] == KIND_REPLY
                and event["op"] == S08_ACTION_OPS[S08_ACTION_START]
                and event["seq"] == S08_COMMAND_ID
                and event["instance"] == S08_INSTANCE_X
                and reply is not None
                and reply["result"] == S08_RESULT_OK
                and reply["action"] == S08_ACTION_START
                and reply["state"] == S08_STATE_RUNNING
                and reply["ready"] == 1
                and reply["command_id"] == S08_COMMAND_ID
                and reply["instance"] == S08_INSTANCE_X
                and reply["run"] == S08_RUN
                and reply["owner"] == S08_OWNER,
                "silent START reply mismatch",
            )
    query_plan = s08_query_plan(phase)
    expected_query_ids = [item["command_id"] for item in query_plan]
    host_query_success = []
    for item in query_sends:
        command_id = item["request"]["command_id"]
        matched = [
            record
            for record in host_ctrl_recvs
            if record["event_seq"] == command_id
            and record["op"] == S08_ACTION_OPS[S08_ACTION_QUERY]
        ]
        check(
            len(matched) <= 1,
            "host query {} multiple replies".format(command_id),
        )
        if matched:
            host_query_success.append((item, matched[0]))
        elif item["record"]["status"] == 0:
            failures.append(
                "host query {} reported success without reply".format(command_id)
            )
    check(
        [item["request"]["command_id"] for item, _ in host_query_success]
        == expected_query_ids,
        "host successful query ids {} != {}".format(
            [item["request"]["command_id"] for item, _ in host_query_success],
            expected_query_ids,
        ),
    )

    # Host discovery, revoke, recovery, guards and decisions.
    discovers = decoded_records(host_events, "discover", "host")
    check(len(discovers) == 1, "host discover count {} != 1".format(len(discovers)))
    expected_discover = (
        S08_DISCOVER_START_TIMEOUT
        if phase == "execute"
        else S08_DISCOVER_NEW_INSTANCE
    )
    discover_ns = None
    if discovers:
        record, decoded = discovers[0]
        discover_ns = record["time_ns"]
        check(
            decoded["outcome"] == expected_discover,
            "host discover reason {} != {}".format(
                S08_DISCOVER_NAMES.get(decoded["outcome"], decoded["outcome"]),
                S08_DISCOVER_NAMES[expected_discover],
            ),
        )
        if phase == "execute":
            check(decoded["instance"] == 0, "execute discovery instance must be 0")
        else:
            check(
                decoded["instance"] == S08_INSTANCE_Y,
                "silent discovery instance {} != Y".format(decoded["instance"]),
            )
    revokes = decoded_records(host_events, "revoke", "host")
    check(len(revokes) == 1, "host revoke count {} != 1".format(len(revokes)))
    if revokes:
        _, decoded = revokes[0]
        check(
            decoded["instance"] == S08_INSTANCE_X
            and decoded["run"] == S08_RUN,
            "revoke record must retire X/7",
        )
        if discover_ns is not None:
            check(
                discovers[0][0]["_index"] < revokes[0][0]["_index"],
                "discover must precede revoke",
            )
    recovers = decoded_records(host_events, "recover", "host")
    check(len(recovers) == 1, "host recover count {} != 1".format(len(recovers)))
    recover_ns = None
    if recovers:
        record, decoded = recovers[0]
        recover_ns = record["time_ns"]
        expected_flags = S08_FLAG_NEW_INSTANCE
        if phase == "execute":
            expected_flags |= S08_FLAG_OLD_UNKNOWN
        check(
            decoded["outcome"] == 0
            and decoded["instance"] == S08_INSTANCE_Y
            and decoded["run"] == S08_RUN
            and decoded["owner"] == S08_OWNER
            and decoded["state"] == S08_STATE_RUNNING
            and decoded["ready"] == 1
            and (decoded["flags"] & expected_flags) == expected_flags,
            "recover record mismatch: {}".format(decoded),
        )

    activates = decoded_records(host_events, "activate", "host")
    if phase == "execute":
        check(len(activates) == 0, "execute phase must not activate old batch")
    else:
        check(len(activates) == 1, "silent activate count {} != 1".format(len(activates)))
        if activates:
            _, decoded = activates[0]
            check(
                decoded["instance"] == S08_INSTANCE_X
                and decoded["run"] == S08_RUN
                and decoded["owner"] == S08_OWNER,
                "silent activate record mismatch",
            )

    decisions = decoded_records(host_events, "decision", "host")
    timeout_decisions = [
        item
        for item in decisions
        if item[1]["outcome"] == S08_QUERY_TIMEOUT
    ]
    success_decisions = [
        item
        for item in decisions
        if item[1]["outcome"] != S08_QUERY_TIMEOUT
    ]
    check(
        len(success_decisions) == len(query_plan),
        "host success decision count {} != {}".format(
            len(success_decisions), len(query_plan)
        ),
    )
    for index, plan_item in enumerate(query_plan):
        if index >= len(success_decisions):
            break
        record, decoded = success_decisions[index]
        check(
            decoded["command_id"] == plan_item["command_id"]
            and decoded["outcome"] == plan_item["outcome"]
            and decoded["state"] == plan_item["state"]
            and decoded["ready"] == plan_item["ready"]
            and decoded["instance"] == S08_INSTANCE_Y
            and decoded["run"] == plan_item["run"]
            and decoded["owner"] == plan_item["owner"]
            and (decoded["flags"] & S08_FLAG_NEW_INSTANCE) != 0,
            "host decision query {} mismatch: {}".format(
                plan_item["command_id"], decoded
            ),
        )
        expected_window = (
            S08_WINDOW_POST_RECOVERY
            if plan_item["outcome"] == S08_QUERY_VERIFIED
            else S08_WINDOW_POST_DISCOVERY
        )
        check(
            decoded["window"] == expected_window,
            "host decision query {} window {} != {}".format(
                plan_item["command_id"],
                S08_WINDOW_NAMES.get(decoded["window"], decoded["window"]),
                S08_WINDOW_NAMES[expected_window],
            ),
        )
        if phase == "execute":
            check(
                (decoded["flags"] & S08_FLAG_OLD_UNKNOWN) != 0,
                "host decision query {} dropped old unknown flag".format(
                    plan_item["command_id"]
                ),
            )
        if recovers:
            if plan_item["outcome"] == S08_QUERY_VERIFIED:
                check(
                    record["_index"] < recovers[0][0]["_index"],
                    "verified decision did not precede recover record",
                )
            else:
                check(
                    record["_index"] < recovers[0][0]["_index"],
                    "decision query {} preceded recovery".format(
                        plan_item["command_id"]
                    ),
                )

    guards = decoded_records(host_events, "guard", "host")
    check(
        all(item[1]["outcome"] == S08_GUARD_AUTO_START_BLOCKED for item in guards),
        "host guard outcome mismatch",
    )
    if phase == "execute":
        check(len(guards) >= 1, "idle branch did not record auto-start guard")
        idle_decisions = [
            item
            for item in success_decisions
            if item[1]["outcome"] == S08_QUERY_IDLE_UNKNOWN
        ]
        if idle_decisions and guards:
            check(
                any(
                    guard[0]["_index"] > idle_decisions[0][0]["_index"]
                    for guard in guards
                ),
                "idle decision did not record blocked auto-start guard",
            )

    # Host observation receives, accept/reject decisions and windows.
    obs_plan = s08_observation_plan(phase)
    host_obs_recvs = [
        record
        for record in host_recvs
        if record["kind"] == RESULT_KIND_OBSERVATION
        and record["status"] == 0
        and record["frame_hex"]
    ]
    check(
        len(host_obs_recvs) == len(obs_plan),
        "host observation recv count {} != {}".format(
            len(host_obs_recvs), len(obs_plan)
        ),
    )
    for index, plan_item in enumerate(obs_plan):
        if index >= len(host_obs_recvs):
            break
        record = host_obs_recvs[index]
        event = result_record_event(record)
        payload = decode_result_observation(event["data"])
        result_check_frame(
            record, "host observation recv {}".format(index), failures
        )
        check(
            event["kind"] == RESULT_KIND_OBSERVATION
            and event["status"] == RESULT_STATUS_OK
            and event["source"] == RESULT_SOURCE
            and event["run"] == S08_RUN
            and event["instance"] == plan_item["instance"]
            and event["seq"] == plan_item["seq"]
            and payload is not None
            and payload["count"] == 1
            and payload["targets"][0] == plan_item["target"],
            "host observation {} mismatch: {}".format(index, event),
        )

    obs_decisions = [
        record
        for record in host_events
        if record["operation"] in ("accept", "reject")
    ]
    obs_decisions_decoded = []
    for record in obs_decisions:
        data = bytes.fromhex(record["data_hex"]) if record["data_hex"] else b""
        decoded = decode_s08_record(data)
        if decoded is None:
            failures.append(
                "host {} record decode failed".format(record["operation"])
            )
            continue
        obs_decisions_decoded.append((record, decoded))
    check(
        len(obs_decisions_decoded) == len(obs_plan),
        "host observation decision count {} != {}".format(
            len(obs_decisions_decoded), len(obs_plan)
        ),
    )
    accepted_after_recovery = []
    pre_discovery_accepts = []
    reject_records = []
    for index, plan_item in enumerate(obs_plan):
        if index >= len(obs_decisions_decoded):
            break
        record, decoded = obs_decisions_decoded[index]
        expected_accept = plan_item["accept"]
        check(
            record["operation"] == ("accept" if expected_accept else "reject"),
            "host observation {} operation {} != {}".format(
                index,
                record["operation"],
                "accept" if expected_accept else "reject",
            ),
        )
        expected_outcome = (
            S08_OBS_ACCEPTED if expected_accept else plan_item["reason"]
        )
        check(
            decoded["outcome"] == expected_outcome
            and decoded["window"] == plan_item["window"]
            and decoded["instance"] == plan_item["instance"]
            and decoded["run"] == S08_RUN
            and decoded["source"] == RESULT_SOURCE
            and decoded["seq"] == plan_item["seq"]
            and decoded["target"] == plan_item["target"]
            and ((decoded["flags"] & S08_FLAG_ACCEPTED) != 0)
            == expected_accept
            and ((decoded["flags"] & S08_FLAG_REUSED_SEQ) != 0)
            == (plan_item["seq"] == S08_REUSED_SEQ)
            and ((decoded["flags"] & S08_FLAG_NEW_INSTANCE) != 0)
            == (plan_item["instance"] == S08_INSTANCE_Y),
            "host observation {} decision mismatch: {}".format(index, decoded),
        )
        if record["operation"] == "accept":
            label = S08_INSTANCE_LABELS.get(decoded["instance"], "?")
            entry = S08AcceptedEntry(
                record, decoded, label, decoded["window"]
            )
            if decoded["window"] == S08_WINDOW_POST_RECOVERY:
                accepted_after_recovery.append(entry)
            elif decoded["window"] == S08_WINDOW_PRE_DISCOVERY:
                pre_discovery_accepts.append(entry)
            else:
                failures.append(
                    "host accepted observation {} in forbidden window {}".format(
                        index,
                        S08_WINDOW_NAMES.get(
                            decoded["window"], decoded["window"]
                        ),
                    )
                )
        else:
            reject_records.append({"record": record, "decoded": decoded})

    # DQ-2: pre-discovery window is listed separately and never recovery.
    check(
        not any(
            record["operation"] == "accept"
            and decoded["window"] == S08_WINDOW_POST_DISCOVERY
            for record, decoded in obs_decisions_decoded
        ),
        "pre-recovery accepted observation recorded",
    )
    for entry in pre_discovery_accepts:
        if discover_ns is not None:
            check(
                entry.time_ns < discover_ns,
                "pre-discovery accept after discovery",
            )
    for entry in accepted_after_recovery:
        if recover_ns is not None:
            check(
                entry.time_ns > recover_ns,
                "post-recovery accept before recover record",
            )
    check(
        not any(
            entry.instance == "X" for entry in accepted_after_recovery
        ),
        "accepted_after_recovery contains old instance X",
    )
    old_after_discovery = [
        item
        for item in reject_records
        if item["decoded"]["outcome"] == S08_OBS_REJECT_OLD_INSTANCE
        and item["decoded"]["window"] != S08_WINDOW_PRE_DISCOVERY
        and item["decoded"]["instance"] == S08_INSTANCE_X
    ]
    check(
        len(old_after_discovery) >= 1,
        "old X/7 injection was not rejected after discovery",
    )
    post_recovery_x = [
        item
        for item in old_after_discovery
        if item["decoded"]["window"] == S08_WINDOW_POST_RECOVERY
    ]
    check(
        len(post_recovery_x) >= 1,
        "old X/7 injection was not rejected after recovery",
    )
    if phase == "silent":
        injected_pre = [
            entry
            for entry in pre_discovery_accepts
            if entry.instance == "X"
            and entry.run == S08_RUN
            and entry.seq == S08_REUSED_SEQ
            and entry.target == 7007
        ]
        check(
            len(injected_pre) == 1,
            "silent pre-discovery injected old X/7 window missing",
        )
        if injected_pre and discover_ns is not None:
            restart_ns = int(round(times["restart_time"] * 1000000000.0))
            check(
                restart_ns <= injected_pre[0].time_ns < discover_ns,
                "pre-discovery X/7 window not between restart and discovery",
            )
    else:
        check(
            len(pre_discovery_accepts) == 0,
            "execute phase accepted observations before discovery",
        )
    not_ready_rejects = [
        item
        for item in reject_records
        if item["decoded"]["outcome"] == S08_OBS_REJECT_NOT_READY
        and item["decoded"]["window"] == S08_WINDOW_POST_DISCOVERY
    ]
    check(len(not_ready_rejects) >= 1, "not-ready Y observation was not rejected")

    # Host summary counters and replay checks.
    summaries = records_of(host_events, "done")
    check(len(summaries) == 1, "host done count {} != 1".format(len(summaries)))
    summary = None
    if summaries:
        data = bytes.fromhex(summaries[0]["data_hex"]) if summaries[0]["data_hex"] else b""
        summary = decode_s08_summary(data)
        check(summary is not None, "host summary decode failed")
    if summary is None:
        summary = {name: 0 for name in S08_SUMMARY_NAMES}

    replay_count = (
        summary["replay_count"]
        + summary["auto_start_count"]
        + len(disallowed_sends)
        + len(records_of(card_y_events, "unexpected"))
    )
    card_y_recvs = records_of(card_y_events, "recv")
    card_y_start_requests = []
    for record in card_y_recvs:
        event = result_record_event(record)
        request = decode_s08_request(event["data"])
        if request is not None and request["action"] == S08_ACTION_START:
            card_y_start_requests.append(record)
    replay_count += len(card_y_start_requests)
    commit_assert(
        replay_count == 0,
        "Restart.Instance assertion replay_count == 0 failed: {}".format(
            replay_count
        ),
    )

    # Recovery must first show a valid Y sample, then exclude old X.
    valid_y = [
        entry
        for entry in accepted_after_recovery
        if entry.instance == "Y"
        and entry.run == S08_RUN
        and entry.target in (8007, 8008)
    ]
    try:
        assert len(valid_y) > 0, "no valid Y sample accepted after recovery"
    except AssertionError as exc:
        failures.append("Restart.Instance: {}".format(exc))
    try:
        assert all(
            entry.instance == "Y" for entry in accepted_after_recovery
        ), "accepted_after_recovery has non-Y entries: {}".format(
            [
                (entry.instance, entry.run, entry.seq, entry.target)
                for entry in accepted_after_recovery
            ]
        )
    except AssertionError as exc:
        failures.append("Restart.Instance: {}".format(exc))
    try:
        assert all(
            entry.run == S08_RUN and entry.target in (8007, 8008)
            for entry in accepted_after_recovery
        ), "accepted_after_recovery has foreign run or target"
    except AssertionError as exc:
        failures.append("Restart.Instance: {}".format(exc))

    # Card old instance X verification.
    for operation in ("open_result", "open_ctrl", "close_result", "close_ctrl"):
        items = records_of(card_x_events, operation)
        check(len(items) == 1, "card_x {} count {} != 1".format(operation, len(items)))
        if items:
            expected_status = (
                S08_CLOSE_PROTOCOL
                if phase == "execute" and operation == "close_ctrl"
                else 0
            )
            check(
                items[0]["status"] == expected_status,
                "card_x {} status {} != {}".format(
                    operation, items[0]["status"], expected_status
                ),
            )
    card_x_recvs = records_of(card_x_events, "recv")
    check(
        len(card_x_recvs) == 1,
        "card_x recv count {} != 1".format(len(card_x_recvs)),
    )
    if card_x_recvs:
        event = result_record_event(card_x_recvs[0])
        request = decode_s08_request(event["data"])
        check(
            event["kind"] == KIND_REQUEST
            and event["source"] == RESULT_SOURCE
            and request is not None
            and request["action"] == S08_ACTION_START
            and request["command_id"] == S08_COMMAND_ID
            and request["mode"]
            == (
                S08_MODE_EXEC_EXIT
                if phase == "execute"
                else S08_MODE_SILENT
            )
            and card_x_recvs[0]["status"] == 0,
            "card_x START request mismatch",
        )
    card_x_replies = records_of(card_x_events, "reply")
    card_x_reply_payload = None
    if phase == "execute":
        check(not card_x_replies, "execute card X must exit before reply")
        executes = decoded_records(card_x_events, "execute", "card_x")
        check(len(executes) == 1, "card_x execute count {} != 1".format(len(executes)))
        if executes:
            _, decoded = executes[0]
            check(
                decoded["instance"] == S08_INSTANCE_X
                and decoded["state"] == S08_STATE_RUNNING
                and decoded["ready"] == 1
                and decoded["run"] == S08_RUN
                and decoded["owner"] == S08_OWNER
                and decoded["command_id"] == S08_COMMAND_ID,
                "card_x execute record mismatch",
            )
    else:
        check(
            len(card_x_replies) == 1,
            "card_x reply count {} != 1".format(len(card_x_replies)),
        )
        if card_x_replies:
            event = result_record_event(card_x_replies[0])
            card_x_reply_payload = decode_s08_reply(event["data"])
            check(
                event["kind"] == KIND_REPLY
                and event["status"] == S08_RESULT_OK
                and event["op"] == S08_ACTION_OPS[S08_ACTION_START]
                and event["seq"] == S08_COMMAND_ID
                and event["instance"] == S08_INSTANCE_X
                and card_x_reply_payload is not None
                and card_x_reply_payload["result"] == S08_RESULT_OK
                and card_x_reply_payload["action"] == S08_ACTION_START
                and card_x_reply_payload["state"] == S08_STATE_RUNNING
                and card_x_reply_payload["ready"] == 1
                and card_x_reply_payload["command_id"] == S08_COMMAND_ID
                and card_x_reply_payload["instance"] == S08_INSTANCE_X
                and card_x_reply_payload["run"] == S08_RUN
                and card_x_reply_payload["owner"] == S08_OWNER,
                "card_x START reply mismatch",
            )
        silent_exits = records_of(card_x_events, "silent_exit")
        check(len(silent_exits) == 1, "card_x silent_exit missing")
    card_x_sends = observation_frames(card_x_events, "send", "card_x")
    expected_x_sends = s08_card_x_send_plan(phase)
    check(
        len(card_x_sends) == len(expected_x_sends),
        "card_x send count {} != {}".format(
            len(card_x_sends), len(expected_x_sends)
        ),
    )
    for index, expected in enumerate(expected_x_sends):
        if index >= len(card_x_sends):
            break
        actual = card_x_sends[index]
        check(
            actual["instance"] == expected["instance"]
            and actual["seq"] == expected["seq"]
            and actual["target"] == expected["target"],
            "card_x send {} mismatch".format(index),
        )

    # Card new instance Y control script and observation injection.
    for operation in ("open_result", "open_ctrl", "ready", "close_result", "close_ctrl"):
        items = records_of(card_y_events, operation)
        check(len(items) == 1, "card_y {} count {} != 1".format(operation, len(items)))
        if items:
            check(items[0]["status"] == 0, "card_y {} status".format(operation))
    check(
        not records_of(card_y_events, "unexpected"),
        "card_y received unexpected control requests",
    )
    card_y_reply_records = records_of(card_y_events, "reply")
    check(
        len(card_y_recvs) == len(query_plan),
        "card_y recv count {} != {}".format(len(card_y_recvs), len(query_plan)),
    )
    check(
        len(card_y_reply_records) == len(query_plan),
        "card_y reply count {} != {}".format(
            len(card_y_reply_records), len(query_plan)
        ),
    )
    card_y_reply_frames = {}
    for index, plan_item in enumerate(query_plan):
        if index >= len(card_y_recvs):
            break
        recv_record = card_y_recvs[index]
        event = result_record_event(recv_record)
        request = decode_s08_request(event["data"])
        result_check_frame(
            recv_record, "card_y recv {}".format(index), failures
        )
        check(
            recv_record["status"] == 0
            and event["kind"] == KIND_REQUEST
            and event["source"] == RESULT_SOURCE
            and request is not None
            and request["action"] == S08_ACTION_QUERY
            and request["mode"] == 0
            and request["command_id"] == plan_item["command_id"]
            and event["seq"] == plan_item["command_id"]
            and event["op"] == S08_ACTION_OPS[S08_ACTION_QUERY],
            "card_y query {} request mismatch".format(plan_item["command_id"]),
        )
        if index >= len(card_y_reply_records):
            continue
        reply_record = card_y_reply_records[index]
        reply_event = result_record_event(reply_record)
        reply = decode_s08_reply(reply_event["data"])
        result_check_frame(
            reply_record, "card_y reply {}".format(index), failures
        )
        check(
            reply_record["status"] == 0
            and reply_event["kind"] == KIND_REPLY
            and reply_event["status"] == S08_RESULT_OK
            and reply_event["op"] == S08_ACTION_OPS[S08_ACTION_QUERY]
            and reply_event["seq"] == plan_item["command_id"]
            and reply_event["instance"] == S08_INSTANCE_Y
            and reply is not None
            and reply["result"] == S08_RESULT_OK
            and reply["action"] == S08_ACTION_QUERY
            and reply["state"] == plan_item["state"]
            and reply["ready"] == plan_item["ready"]
            and reply["command_id"] == plan_item["command_id"]
            and reply["instance"] == S08_INSTANCE_Y
            and reply["run"] == plan_item["run"]
            and reply["owner"] == plan_item["owner"],
            "card_y query {} reply mismatch".format(plan_item["command_id"]),
        )
        card_y_reply_frames[plan_item["command_id"]] = reply_record["frame_hex"]
    for index, (send_item, recv_record) in enumerate(host_query_success):
        if index >= len(query_plan):
            break
        event = result_record_event(recv_record)
        reply = decode_s08_reply(event["data"])
        result_check_frame(
            recv_record, "host query recv {}".format(index), failures
        )
        check(
            recv_record["frame_hex"]
            == card_y_reply_frames.get(query_plan[index]["command_id"])
            and reply is not None
            and reply["command_id"] == query_plan[index]["command_id"]
            and reply["instance"] == S08_INSTANCE_Y,
            "host query recv {} frame mismatch".format(index),
        )
        check(
            send_item["record"]["status"] == 0
            and send_item["record"]["frame_hex"] in [
                rec["frame_hex"] for rec in card_y_recvs
            ],
            "host query send {} frame not received by card".format(index),
        )

    card_y_sends = observation_frames(card_y_events, "send", "card_y")
    expected_y_sends = s08_card_y_send_plan(phase)
    check(
        len(card_y_sends) == len(expected_y_sends),
        "card_y send count {} != {}".format(
            len(card_y_sends), len(expected_y_sends)
        ),
    )
    for index, expected in enumerate(expected_y_sends):
        if index >= len(card_y_sends):
            break
        actual = card_y_sends[index]
        check(
            actual["instance"] == expected["instance"]
            and actual["seq"] == expected["seq"]
            and actual["target"] == expected["target"],
            "card_y send {} mismatch".format(index),
        )
    card_y_injects = decoded_records(card_y_events, "inject", "card_y")
    expected_injects = [item for item in expected_y_sends if item["inject"]]
    check(
        len(card_y_injects) == len(expected_injects),
        "card_y inject count {} != {}".format(
            len(card_y_injects), len(expected_injects)
        ),
    )
    for index, record_item in enumerate(card_y_injects):
        _, decoded = record_item
        check(
            decoded["instance"] == S08_INSTANCE_X
            and decoded["run"] == S08_RUN
            and decoded["seq"] == S08_REUSED_SEQ
            and decoded["target"] == 7007,
            "card_y inject {} record mismatch".format(index),
        )

    # Host observation frames equal card sends in the scripted order.
    for index, plan_item in enumerate(obs_plan):
        if index >= len(host_obs_recvs):
            break
        origin_sends = (
            card_x_sends if plan_item["origin"] == "card_x" else card_y_sends
        )
        matching = [
            frame
            for frame in origin_sends
            if frame["instance"] == plan_item["instance"]
            and frame["seq"] == plan_item["seq"]
            and frame["target"] == plan_item["target"]
        ]
        check(
            any(
                frame["frame_hex"] == host_obs_recvs[index]["frame_hex"]
                for frame in matching
            ),
            "host observation {} frame not from expected card sender".format(
                index
            ),
        )

    # Summary counters must match observed records.
    expected_times = {
        "accepted_pre_discovery": len(pre_discovery_accepts),
        "accepted_post_discovery_pre_recovery": 0,
        "accepted_post_recovery": len(accepted_after_recovery),
        "rejected_total": len(reject_records),
        "rejected_old_instance": len(
            [
                item
                for item in reject_records
                if item["decoded"]["outcome"] == S08_OBS_REJECT_OLD_INSTANCE
            ]
        ),
        "rejected_pre_recovery": len(
            [
                item
                for item in reject_records
                if item["decoded"]["window"] == S08_WINDOW_POST_DISCOVERY
            ]
        ),
        "rejected_post_recovery": len(
            [
                item
                for item in reject_records
                if item["decoded"]["window"] == S08_WINDOW_POST_RECOVERY
            ]
        ),
        "query_attempts": len(query_sends),
        "query_timeouts": len(timeout_decisions),
        "replay_count": 0,
        "auto_start_count": 0,
        "conflict_attempts": 0,
        "old_operation_unknown": 1 if phase == "execute" else 0,
        "recovered": 1,
        "discovery_count": 1,
        "recovered_instance": S08_INSTANCE_Y,
        "recovered_run": S08_RUN,
        "recovered_owner": S08_OWNER,
    }
    for name, expected_value in expected_times.items():
        check(
            summary.get(name) == expected_value,
            "host summary {} {} != expected {}".format(
                name, summary.get(name), expected_value
            ),
        )
    if phase == "execute":
        check(
            summary.get("old_operation_unknown") == 1,
            "old operation unknown flag was not retained",
        )
    check(
        len(host_timeout_recvs)
        >= (1 if phase == "execute" else 0)
        + summary.get("query_timeouts", 0),
        "host timeout recv count {} inconsistent".format(len(host_timeout_recvs)),
    )

    # Restart, discovery and recovery timeline ordering.
    restart_ns = int(round(times["restart_time"] * 1000000000.0))
    x_exit_ns = int(round(times["x_exit_time"] * 1000000000.0))
    y_ready_ns = int(round(times["y_ready_time"] * 1000000000.0))
    check(
        x_exit_ns <= restart_ns <= y_ready_ns,
        "restart time order x_exit<=restart<=y_ready violated",
    )
    if discover_ns is not None and recover_ns is not None:
        check(
            restart_ns < discover_ns,
            "discovery {} not after restart {}".format(discover_ns, restart_ns),
        )
        check(
            discover_ns < recover_ns,
            "recovery {} not after discovery {}".format(recover_ns, discover_ns),
        )
        if accepted_after_recovery:
            check(
                recover_ns < accepted_after_recovery[0].time_ns,
                "first recovery acceptance not after recovery event",
            )
    if failures:
        for item in failures:
            print("FAIL: T024 S08 {} {}".format(phase, item))
        return False

    accepted_desc = [
        "{}:{}:{}:{}".format(
            entry.instance, entry.run, entry.seq, entry.target
        )
        for entry in accepted_after_recovery
    ]
    pre_desc = [
        "{}:{}:{}:{}".format(
            entry.instance, entry.run, entry.seq, entry.target
        )
        for entry in pre_discovery_accepts
    ]
    first_accept_ns = (
        accepted_after_recovery[0].time_ns
        if accepted_after_recovery
        else 0
    )
    print(
        "CASE T024.Restart.Timeline: phase={} x_exit_ns={} restart_ns={} "
        "y_ready_ns={} discover_ns={} recover_ns={} first_accept_ns={} "
        "order=restart<discover<recover<first_accept "
        "same_host_monotonic=true no_cross_board_frame_age=true".format(
            phase,
            x_exit_ns,
            restart_ns,
            y_ready_ns,
            discover_ns,
            recover_ns,
            first_accept_ns,
        )
    )
    print(
        "CASE T024.Restart.Instance: phase={} "
        "accepted_after_recovery={} pre_discovery_window={} "
        "replay_count={} old_operation_unknown={} "
        "assertions=all(instance==Y),replay_count==0 pass=true".format(
            phase,
            accepted_desc,
            pre_desc,
            replay_count,
            summary.get("old_operation_unknown"),
        )
    )
    print(
        "CASE T024.S08: phase={} queries={} accepted_pre={} "
        "accepted_pre_recovery={} accepted_post={} rejected={} "
        "old_rejected={} events=host:{}/card_x:{}/card_y:{}".format(
            phase,
            len(query_plan),
            len(pre_discovery_accepts),
            summary.get("accepted_post_discovery_pre_recovery"),
            len(accepted_after_recovery),
            len(reject_records),
            len(old_after_discovery),
            host_path,
            card_x_path,
            card_y_path,
        )
    )
    return True


def run_s08_phase(work_dir, bin_dir, phase):
    """Run one S08 restart phase with card X exit and card Y restart."""
    card_bin = bin_dir / "ibcs_scenario_card"
    host_bin = bin_dir / "ibcs_scenario_host"
    for path in (card_bin, host_bin):
        if not (path.is_file() and os.access(str(path), os.X_OK)):
            print(
                "FAIL: scenario executable missing or not executable: {}".format(
                    path
                )
            )
            return False
    phase_dir = work_dir / phase
    phase_dir.mkdir(parents=True, exist_ok=True)
    profile_path = (phase_dir / "profile.txt").resolve()
    host_events_path = Path(str(profile_path) + ".host.events")
    card_x_events_path = Path(str(profile_path) + ".card.x.events")
    card_y_events_path = Path(str(profile_path) + ".card.y.events")
    ready_path = Path(str(profile_path) + ".card.ready")
    marker_paths = [
        Path(str(profile_path) + ".s08.x.exit_ok"),
        Path(str(profile_path) + ".s08.host.done"),
    ]
    stdout_paths = {
        "card_x": phase_dir / "card_x.stdout.log",
        "card_y": phase_dir / "card_y.stdout.log",
        "host": phase_dir / "host.stdout.log",
    }
    stderr_paths = {
        "card_x": phase_dir / "card_x.stderr.log",
        "card_y": phase_dir / "card_y.stderr.log",
        "host": phase_dir / "host.stderr.log",
    }
    for stale_path in (
        [
            profile_path,
            host_events_path,
            card_x_events_path,
            card_y_events_path,
            ready_path,
        ]
        + marker_paths
        + list(stdout_paths.values())
        + list(stderr_paths.values())
    ):
        try:
            stale_path.unlink()
        except FileNotFoundError:
            pass
    valid_request, vectors, expected_verdicts = build_functional_vectors(
        FUNCTIONAL_PAYLOAD
    )
    del valid_request
    write_s08_profile(profile_path, phase, S08_INSTANCE_X, vectors)
    ports, port_attempts = allocate_distinct_ports()
    endpoints = ["tcp://127.0.0.1:{}".format(port) for port in ports]
    if len(set(endpoints)) != PORT_COUNT:
        print("FAIL: scenario endpoints are not distinct")
        return False
    ctrl_endpoint, job_endpoint, result_endpoint = endpoints
    print(
        "CASE T024.Ports: phase={} ctrl={} job={} result={} attempts={}".format(
            phase,
            ctrl_endpoint,
            job_endpoint,
            result_endpoint,
            port_attempts,
        )
    )
    handles = []
    card_x_proc = None
    card_y_proc = None
    host_proc = None
    try:
        def spawn(binary, stdout_path, stderr_path):
            out = open(str(stdout_path), "wb")
            err = open(str(stderr_path), "wb")
            handles.extend([out, err])
            proc = subprocess.Popen(
                [
                    str(binary),
                    "S08",
                    ctrl_endpoint,
                    job_endpoint,
                    result_endpoint,
                    str(profile_path),
                ],
                stdout=out,
                stderr=err,
                start_new_session=True,
            )
            return proc

        card_x_proc = spawn(
            card_bin,
            stdout_paths["card_x"],
            stderr_paths["card_x"],
        )
        if not wait_for_ready(
            card_x_proc,
            ready_path,
            stdout_paths["card_x"],
            stderr_paths["card_x"],
        ):
            return False
        x_ready_seen = time.monotonic()
        host_proc = spawn(
            host_bin,
            stdout_paths["host"],
            stderr_paths["host"],
        )
        host_start = time.monotonic()
        if host_proc.pid == card_x_proc.pid or host_proc.pid == os.getpid():
            print("FAIL: scenario processes are not isolated")
            return False
        if host_start < x_ready_seen:
            print("FAIL: host started before card readiness")
            return False

        try:
            card_x_code = card_x_proc.wait(timeout=HOST_TIMEOUT_S)
        except subprocess.TimeoutExpired:
            print(
                "FAIL: phase={} card X did not exit after trigger".format(phase)
            )
            return False
        x_exit_time = time.monotonic()
        if card_x_code != 0:
            print(
                "FAIL: phase={} card X exit={} stdout={} stderr={}".format(
                    phase,
                    card_x_code,
                    read_text(stdout_paths["card_x"]),
                    read_text(stderr_paths["card_x"]),
                )
            )
            return False

        restart_time = time.monotonic()
        write_s08_profile(profile_path, phase, S08_INSTANCE_Y, vectors)
        try:
            ready_path.unlink()
        except FileNotFoundError:
            pass
        card_y_proc = spawn(
            card_bin,
            stdout_paths["card_y"],
            stderr_paths["card_y"],
        )
        if not wait_for_ready(
            card_y_proc,
            ready_path,
            stdout_paths["card_y"],
            stderr_paths["card_y"],
        ):
            return False
        y_ready_time = time.monotonic()

        try:
            host_code = host_proc.wait(timeout=HOST_TIMEOUT_S)
        except subprocess.TimeoutExpired:
            print(
                "FAIL: phase={} host timed out after {} s".format(
                    phase, HOST_TIMEOUT_S
                )
            )
            return False
        try:
            card_y_code = card_y_proc.wait(timeout=CARD_TIMEOUT_S)
        except subprocess.TimeoutExpired:
            print(
                "FAIL: phase={} card Y timed out after {} s".format(
                    phase, CARD_TIMEOUT_S
                )
            )
            return False
        print(
            "CASE T024.Processes: phase={} card_x_pid={} card_x_exit={} "
            "card_y_pid={} card_y_exit={} host_pid={} host_exit={} "
            "ready_before_host=true".format(
                phase,
                card_x_proc.pid,
                card_x_code,
                card_y_proc.pid,
                card_y_code,
                host_proc.pid,
                host_code,
            )
        )
        if host_code != 0 or card_y_code != 0:
            print(
                "FAIL: phase={} scenario exit codes host={} card_y={} "
                "card_x_stdout={} card_x_stderr={} card_y_stdout={} "
                "card_y_stderr={} host_stdout={} host_stderr={}".format(
                    phase,
                    host_code,
                    card_y_code,
                    read_text(stdout_paths["card_x"]),
                    read_text(stderr_paths["card_x"]),
                    read_text(stdout_paths["card_y"]),
                    read_text(stderr_paths["card_y"]),
                    read_text(stdout_paths["host"]),
                    read_text(stderr_paths["host"]),
                )
            )
            return False

        host_events = parse_events(
            host_events_path, "host", host_proc.pid, "S08"
        )
        card_x_events = parse_events(
            card_x_events_path, "card", card_x_proc.pid, "S08"
        )
        card_y_events = parse_events(
            card_y_events_path, "card", card_y_proc.pid, "S08"
        )
        if (
            host_events is None
            or card_x_events is None
            or card_y_events is None
        ):
            return False
        times = {
            "x_exit_time": x_exit_time,
            "restart_time": restart_time,
            "y_ready_time": y_ready_time,
        }
        return verify_s08_events(
            phase,
            host_events,
            card_x_events,
            card_y_events,
            vectors,
            expected_verdicts,
            times,
            host_events_path,
            card_x_events_path,
            card_y_events_path,
        )
    finally:
        terminate_process(host_proc)
        terminate_process(card_y_proc)
        terminate_process(card_x_proc)
        for handle in handles:
            try:
                handle.close()
            except OSError:
                pass


def run_s08_pair(work_dir, bin_dir, case_name):
    """Run both S08 restart sub-cases and verify Restart.Instance."""
    if case_name != "S08":
        print("FAIL: unsupported case for T024 driver: {}".format(case_name))
        return False
    execute_ok = run_s08_phase(work_dir, bin_dir, "execute")
    silent_ok = run_s08_phase(work_dir, bin_dir, "silent")
    return execute_ok and silent_ok


def run_pair(work_dir, bin_dir, case_name):
    """Dispatch one scenario case to its two-process driver."""
    if case_name == "S01":
        return run_s01_pair(work_dir, bin_dir, case_name)
    if case_name in ("S03", "S06"):
        return run_control_pair(work_dir, bin_dir, case_name)
    if case_name in ("S02", "S05", "S07"):
        return run_result_pair(work_dir, bin_dir, case_name)
    if case_name == "S04":
        return run_s04_pair(work_dir, bin_dir, case_name)
    if case_name == "S08":
        return run_s08_pair(work_dir, bin_dir, case_name)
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


CONSUMER_TASK = "T025"
CONSUMER_CASES = ("S01", "S02", "S03", "S04", "local")
CONSUMER_LOCAL_PROFILE = "case=local\nsource=1\n"
CONSUMER_EXPECTED_OPS = {
    "S01": {"open": 1, "call": 13, "recv": 0, "close": 1, "send": 0},
    "S02": {"open": 2, "call": 4, "recv": 12, "close": 2, "send": 0},
    "S03": {"open": 1, "call": 26, "recv": 0, "close": 1, "send": 0},
    "S04": {"open": 1, "call": 20, "recv": 0, "close": 1, "send": 0},
    "local": {"open": 2, "call": 0, "recv": 1, "close": 2, "send": 1},
}
CONSUMER_CARD_EXPECTED_OPS = {
    "S01": {
        "decode": 6,
        "open": 1,
        "ready": 1,
        "recv": 13,
        "reply": 13,
        "close": 1,
    },
    "S02": {
        "decode": 6,
        "open_ctrl": 1,
        "open_result": 1,
        "ready": 1,
        "recv": 4,
        "reply": 4,
        "generate": 11,
        "send": 11,
        "close_result": 1,
        "close_ctrl": 1,
    },
    "S03": {
        "decode": 6,
        "open": 1,
        "ready": 1,
        "recv": 26,
        "reply": 26,
        "close": 1,
    },
    "S04": {
        "decode": 6,
        "open": 1,
        "ready": 1,
        "recv": 19,
        "reply": 19,
        "close": 1,
    },
}
CONSUMER_OPS_KEYS = ("open", "call", "recv", "close", "send")


def parse_consumer_fields(line, prefix):
    """Parse one key=value consumer report line after its fixed prefix."""
    if not line.startswith(prefix):
        return None
    fields = {}
    for token in line[len(prefix) :].split():
        if "=" not in token:
            return None
        key, value = token.split("=", 1)
        if key in fields:
            return None
        fields[key] = value
    return fields


def consumer_report_lines(stdout_text):
    """Return CONSUMER_* report lines emitted by one consumer process."""
    return [
        line.strip()
        for line in stdout_text.splitlines()
        if line.strip().startswith("CONSUMER_")
    ]


def emit_consumer_path(lang, case_name, status):
    """Emit one collected T025 consumer path result line."""
    print(
        "CONSUMER_PATH lang={} path={} status={}".format(lang, case_name, status)
    )


def check_consumer_ops(lang, case_name, fields, failures):
    """Compare observed consumer API call counters with legal-role counts."""
    expected = CONSUMER_EXPECTED_OPS[case_name]
    if fields is None:
        failures.append("{} {} missing CONSUMER_OPS line".format(lang, case_name))
        return
    if fields.get("lang") != lang or fields.get("case") != case_name:
        failures.append(
            "{} {} ops lang/case mismatch: {}".format(lang, case_name, fields)
        )
    for key in CONSUMER_OPS_KEYS:
        raw = fields.get(key)
        if raw is None or not raw.isdigit():
            failures.append(
                "{} {} ops missing {}: {}".format(lang, case_name, key, fields)
            )
            continue
        if int(raw) != expected[key]:
            failures.append(
                "{} {} ops {}={} != expected {}".format(
                    lang, case_name, key, raw, expected[key]
                )
            )


def verify_consumer_card_events(case_name, records, failures):
    """Verify callback, stream, startup and close event counts."""
    if records is None:
        failures.append("{} card event log missing or invalid".format(case_name))
        return
    counts = {}
    for record in records:
        operation = record["operation"]
        counts[operation] = counts.get(operation, 0) + 1
        if operation == "decode":
            continue
        allowed = {0}
        if case_name == "S04" and operation == "recv":
            allowed = {0, -4}
        if record["status"] not in allowed:
            failures.append(
                "{} card event {} status {} not in {}".format(
                    case_name, operation, record["status"], sorted(allowed)
                )
            )
    expected = CONSUMER_CARD_EXPECTED_OPS[case_name]
    for operation, want in expected.items():
        actual = counts.get(operation, 0)
        if actual != want:
            failures.append(
                "{} card {} count {} != {}".format(
                    case_name, operation, actual, want
                )
            )
    if counts.get("unexpected", 0) != 0:
        failures.append("{} card logged unexpected requests".format(case_name))


def write_consumer_profile(profile_path, case_name, vectors):
    """Create the shared profile for one consumer scenario case."""
    if case_name == "S01":
        write_s01_profile(profile_path, vectors)
    elif case_name == "S02":
        write_result_profile(profile_path, "S02", vectors)
    elif case_name == "S03":
        write_control_profile(profile_path, "S03", vectors)
    elif case_name == "S04":
        write_binary_profile(profile_path, vectors)
    else:
        profile_path.write_text(CONSUMER_LOCAL_PROFILE, encoding="utf-8")


def check_consumer_config_lines(stdout_text, lang, case_name, failures):
    """Echo consumer config report lines and require a matching record."""
    matched = False
    for line in consumer_report_lines(stdout_text):
        fields = parse_consumer_fields(line, "CONSUMER_CONFIG ")
        if fields is None:
            continue
        print(line)
        if fields.get("lang") == lang and fields.get("case") == case_name:
            matched = True
    if not matched:
        failures.append(
            "{} {} missing CONSUMER_CONFIG report".format(lang, case_name)
        )


def run_consumer_pair(
    work_dir, bin_dir, case_name, consumer_bin, lang, card_ld_library_path=None
):
    """Drive one consumer against the same scenario card and verify both."""
    card_bin = bin_dir / "ibcs_scenario_card"
    for path in (card_bin, consumer_bin):
        if not (path.is_file() and os.access(str(path), os.X_OK)):
            print("FAIL: executable missing or not executable: {}".format(path))
            emit_consumer_path(lang, case_name, "FAIL")
            return False
    profile_path = (work_dir / "profile.txt").resolve()
    card_events_path = Path(str(profile_path) + ".card.events")
    ready_path = Path(str(profile_path) + ".card.ready")
    card_stdout = work_dir / "card.stdout.log"
    card_stderr = work_dir / "card.stderr.log"
    consumer_stdout = work_dir / "consumer.stdout.log"
    consumer_stderr = work_dir / "consumer.stderr.log"
    for stale_path in (
        profile_path,
        card_events_path,
        ready_path,
        card_stdout,
        card_stderr,
        consumer_stdout,
        consumer_stderr,
    ):
        try:
            stale_path.unlink()
        except FileNotFoundError:
            pass
    _, vectors, _ = build_functional_vectors(FUNCTIONAL_PAYLOAD)
    write_consumer_profile(profile_path, case_name, vectors)

    ports, port_attempts = allocate_distinct_ports()
    endpoints = ["tcp://127.0.0.1:{}".format(port) for port in ports]
    if len(set(endpoints)) != PORT_COUNT:
        print("FAIL: scenario endpoints are not distinct")
        emit_consumer_path(lang, case_name, "FAIL")
        return False
    ctrl_endpoint, job_endpoint, result_endpoint = endpoints
    print(
        "CASE T025.Ports: lang={} case={} ctrl={} job={} result={} "
        "attempts={}".format(
            lang,
            case_name,
            ctrl_endpoint,
            job_endpoint,
            result_endpoint,
            port_attempts,
        )
    )

    card_files = []
    consumer_files = []
    card_proc = None
    consumer_proc = None
    try:
        card_out = open(str(card_stdout), "wb")
        card_err = open(str(card_stderr), "wb")
        card_files.extend([card_out, card_err])
        card_env = None
        if card_ld_library_path:
            card_env = os.environ.copy()
            card_env["LD_LIBRARY_PATH"] = card_ld_library_path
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
            env=card_env,
        )
        if not wait_for_ready(card_proc, ready_path, card_stdout, card_stderr):
            emit_consumer_path(lang, case_name, "FAIL")
            return False
        ready_seen = time.monotonic()
        consumer_out = open(str(consumer_stdout), "wb")
        consumer_err = open(str(consumer_stderr), "wb")
        consumer_files.extend([consumer_out, consumer_err])
        consumer_start = time.monotonic()
        consumer_proc = subprocess.Popen(
            [
                str(consumer_bin),
                case_name,
                ctrl_endpoint,
                job_endpoint,
                result_endpoint,
                str(profile_path),
            ],
            stdout=consumer_out,
            stderr=consumer_err,
            start_new_session=True,
        )
        if (
            consumer_proc.pid == card_proc.pid
            or consumer_proc.pid == os.getpid()
        ):
            print("FAIL: scenario processes are not isolated")
            emit_consumer_path(lang, case_name, "FAIL")
            return False
        if consumer_start < ready_seen:
            print("FAIL: consumer started before card readiness")
            emit_consumer_path(lang, case_name, "FAIL")
            return False
        try:
            consumer_code = consumer_proc.wait(timeout=HOST_TIMEOUT_S)
        except subprocess.TimeoutExpired:
            print(
                "FAIL: consumer timed out after {} s".format(HOST_TIMEOUT_S)
            )
            emit_consumer_path(lang, case_name, "FAIL")
            return False
        consumer_out.close()
        consumer_err.close()
        consumer_text = read_text(consumer_stdout)
        failures = []
        check_consumer_config_lines(consumer_text, lang, case_name, failures)
        if consumer_code == 77 or "status=SKIPPED" in consumer_text:
            emit_consumer_path(lang, case_name, "SKIPPED")
            print(
                "CASE T025.Consumer: lang={} case={} status=SKIPPED".format(
                    lang, case_name
                )
            )
            return True
        if consumer_code != 0:
            print(
                "FAIL: consumer {} case={} exited {} stdout={} stderr={}".format(
                    lang,
                    case_name,
                    consumer_code,
                    consumer_text,
                    read_text(consumer_stderr),
                )
            )
            emit_consumer_path(lang, case_name, "FAIL")
            return False
        try:
            card_code = card_proc.wait(timeout=CARD_TIMEOUT_S)
        except subprocess.TimeoutExpired:
            print(
                "FAIL: card timed out after {} s: stdout={} stderr={}".format(
                    CARD_TIMEOUT_S,
                    read_text(card_stdout),
                    read_text(card_stderr),
                )
            )
            emit_consumer_path(lang, case_name, "FAIL")
            return False
        card_out.close()
        card_err.close()
        print(
            "CASE T025.Consumer: lang={} case={} card_pid={} card_exit={} "
            "consumer_pid={} consumer_exit={} ready_before_consumer=true".format(
                lang,
                case_name,
                card_proc.pid,
                card_code,
                consumer_proc.pid,
                consumer_code,
            )
        )
        if card_code != 0:
            print(
                "FAIL: card case={} exited {} stdout={} stderr={}".format(
                    case_name,
                    card_code,
                    read_text(card_stdout),
                    read_text(card_stderr),
                )
            )
            emit_consumer_path(lang, case_name, "FAIL")
            return False
        if card_proc.poll() != card_code or consumer_proc.poll() != consumer_code:
            failures.append("child processes not reaped cleanly")
        ops_fields = None
        path_fields = None
        for line in consumer_report_lines(consumer_text):
            parsed_ops = parse_consumer_fields(line, "CONSUMER_OPS ")
            if parsed_ops is not None:
                ops_fields = parsed_ops
            parsed_path = parse_consumer_fields(line, "CONSUMER_PATH ")
            if parsed_path is not None:
                path_fields = parsed_path
        check_consumer_ops(lang, case_name, ops_fields, failures)
        if (
            path_fields is None
            or path_fields.get("lang") != lang
            or path_fields.get("path") != case_name
            or path_fields.get("status") != "OK"
        ):
            failures.append(
                "{} {} path report mismatch: {}".format(
                    lang, case_name, path_fields
                )
            )
        card_events = parse_events(
            card_events_path, "card", card_proc.pid, case_name
        )
        verify_consumer_card_events(case_name, card_events, failures)
        if failures:
            for failure in failures:
                print("FAIL: {}".format(failure))
            emit_consumer_path(lang, case_name, "FAIL")
            return False
        print(
            "CASE T025.ConsumerCheck: lang={} case={} card_ops={}".format(
                lang,
                case_name,
                CONSUMER_CARD_EXPECTED_OPS[case_name],
            )
        )
        emit_consumer_path(lang, case_name, "OK")
        return True
    finally:
        terminate_process(consumer_proc)
        terminate_process(card_proc)
        for handle in card_files + consumer_files:
            try:
                handle.close()
            except OSError:
                pass


def run_consumer_local(work_dir, case_name, consumer_bin, lang):
    """Run one consumer local paired server send positive example."""
    if not (consumer_bin.is_file() and os.access(str(consumer_bin), os.X_OK)):
        print("FAIL: consumer executable missing: {}".format(consumer_bin))
        print("CONSUMER_LOCAL lang={} status=FAIL".format(lang))
        return False
    profile_path = (work_dir / "profile.txt").resolve()
    consumer_stdout = work_dir / "consumer.stdout.log"
    consumer_stderr = work_dir / "consumer.stderr.log"
    for stale_path in (profile_path, consumer_stdout, consumer_stderr):
        try:
            stale_path.unlink()
        except FileNotFoundError:
            pass
    profile_path.write_text(CONSUMER_LOCAL_PROFILE, encoding="utf-8")
    ports, port_attempts = allocate_distinct_ports()
    endpoints = ["tcp://127.0.0.1:{}".format(port) for port in ports]
    if len(set(endpoints)) != PORT_COUNT:
        print("FAIL: local pair endpoints are not distinct")
        print("CONSUMER_LOCAL lang={} status=FAIL".format(lang))
        return False
    ctrl_endpoint, job_endpoint, result_endpoint = endpoints
    print(
        "CASE T025.LocalPorts: lang={} pair={} attempts={}".format(
            lang, ctrl_endpoint, port_attempts
        )
    )
    consumer_out = open(str(consumer_stdout), "wb")
    consumer_err = open(str(consumer_stderr), "wb")
    consumer_proc = None
    try:
        consumer_proc = subprocess.Popen(
            [
                str(consumer_bin),
                case_name,
                ctrl_endpoint,
                job_endpoint,
                result_endpoint,
                str(profile_path),
            ],
            stdout=consumer_out,
            stderr=consumer_err,
            start_new_session=True,
        )
        try:
            consumer_code = consumer_proc.wait(timeout=HOST_TIMEOUT_S)
        except subprocess.TimeoutExpired:
            print(
                "FAIL: consumer local timed out after {} s".format(
                    HOST_TIMEOUT_S
                )
            )
            print("CONSUMER_LOCAL lang={} status=FAIL".format(lang))
            return False
        consumer_out.close()
        consumer_err.close()
        consumer_text = read_text(consumer_stdout)
        failures = []
        check_consumer_config_lines(consumer_text, lang, case_name, failures)
        if consumer_code == 77 or "status=SKIPPED" in consumer_text:
            print("CONSUMER_LOCAL lang={} status=SKIPPED".format(lang))
            return True
        if consumer_code != 0:
            print(
                "FAIL: consumer local exited {} stdout={} stderr={}".format(
                    consumer_code,
                    consumer_text,
                    read_text(consumer_stderr),
                )
            )
            print("CONSUMER_LOCAL lang={} status=FAIL".format(lang))
            return False
        ops_fields = None
        local_fields = None
        for line in consumer_report_lines(consumer_text):
            parsed_ops = parse_consumer_fields(line, "CONSUMER_OPS ")
            if parsed_ops is not None:
                ops_fields = parsed_ops
            parsed_local = parse_consumer_fields(line, "CONSUMER_LOCAL ")
            if parsed_local is not None:
                local_fields = parsed_local
        check_consumer_ops(lang, case_name, ops_fields, failures)
        if (
            local_fields is None
            or local_fields.get("lang") != lang
            or local_fields.get("status") != "OK"
            or local_fields.get("bytes") != "4"
        ):
            failures.append(
                "{} local report mismatch: {}".format(lang, local_fields)
            )
        if failures:
            for failure in failures:
                print("FAIL: {}".format(failure))
            print("CONSUMER_LOCAL lang={} status=FAIL".format(lang))
            return False
        print(
            "CASE T025.LocalSend: lang={} tx_role=STREAM_TX payload_hex="
            "4100ff42 bytes=4".format(lang)
        )
        print("CONSUMER_LOCAL lang={} status=OK bytes=4".format(lang))
        return True
    finally:
        terminate_process(consumer_proc)
        for handle in (consumer_out, consumer_err):
            try:
                handle.close()
            except OSError:
                pass


def run_consumer_case(
    work_dir,
    bin_dir,
    case_name,
    consumer_bin,
    lang,
    card_ld_library_path=None,
):
    """Dispatch one T025 independent consumer case."""
    work_dir.mkdir(parents=True, exist_ok=True)
    if case_name == "local":
        return run_consumer_local(work_dir, case_name, consumer_bin, lang)
    if case_name not in ("S01", "S02", "S03", "S04"):
        print("FAIL: unsupported consumer case {}".format(case_name))
        emit_consumer_path(lang, case_name, "FAIL")
        return False
    return run_consumer_pair(
        work_dir,
        bin_dir,
        case_name,
        consumer_bin,
        lang,
        card_ld_library_path,
    )


def run_consumer_main(args):
    """Run consumer-mode cases using one independent client binary."""
    consumer_bin = Path(args.consumer_bin)
    if not consumer_bin.is_absolute():
        consumer_bin = (Path.cwd() / consumer_bin).resolve()
    bin_dir = Path(args.bin_dir)
    if not bin_dir.is_absolute():
        bin_dir = (Path.cwd() / bin_dir).resolve()
    cases = args.case if args.case else list(CONSUMER_CASES)
    for case_name in cases:
        if case_name not in CONSUMER_CASES:
            print("FAIL: unsupported consumer case {}".format(case_name))
            return 1
    temp_dir = None
    if args.artifacts_dir is not None:
        base_dir = Path(args.artifacts_dir)
        if not base_dir.is_absolute():
            base_dir = (Path.cwd() / base_dir).resolve()
        base_dir.mkdir(parents=True, exist_ok=True)
    else:
        temp_dir = tempfile.mkdtemp(prefix="ibcs-consumer-")
        base_dir = Path(temp_dir)
    all_ok = True
    try:
        for case_name in cases:
            if len(cases) > 1:
                work_dir = base_dir / case_name
                work_dir.mkdir(parents=True, exist_ok=True)
            else:
                work_dir = base_dir
            ok = run_consumer_case(
                work_dir,
                bin_dir,
                case_name,
                consumer_bin,
                args.consumer_lang,
                args.card_ld_library_path,
            )
            if args.artifacts_dir is not None:
                print(
                    "CASE T025.Artifacts: dir={}".format(work_dir)
                )
            if ok:
                print(
                    "PASS: {} case={} consumer lang={} completed and "
                    "verified".format(
                        CONSUMER_TASK, case_name, args.consumer_lang
                    )
                )
            else:
                print(
                    "FAIL: {} case={} consumer lang={} verification failed".format(
                        CONSUMER_TASK, case_name, args.consumer_lang
                    )
                )
                all_ok = False
    finally:
        if temp_dir is not None:
            shutil.rmtree(temp_dir, ignore_errors=True)
    return 0 if all_ok else 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin-dir", default="build/host")
    parser.add_argument("--case", action="append", default=None)
    parser.add_argument("--protocol-binary", default=None)
    parser.add_argument("--artifacts-dir", default=None)
    parser.add_argument("--consumer-bin", default=None)
    parser.add_argument("--consumer-lang", default="c11")
    parser.add_argument("--card-ld-library-path", default=None)
    args = parser.parse_args(argv)

    if args.consumer_bin is not None:
        return run_consumer_main(args)

    if args.protocol_binary is not None:
        if not run_protocol_test(args.protocol_binary):
            return 1

    cases = args.case if args.case else ["loop"]
    supported = (
        "loop",
        "S01",
        "S02",
        "S03",
        "S04",
        "S05",
        "S06",
        "S07",
        "S08",
    )
    for case_name in cases:
        if case_name not in supported:
            print("FAIL: unsupported case {}".format(case_name))
            return 1

    bin_dir = Path(args.bin_dir)
    if not bin_dir.is_absolute():
        bin_dir = (Path.cwd() / bin_dir).resolve()
    temp_dir = None
    if args.artifacts_dir is not None:
        base_dir = Path(args.artifacts_dir)
        if not base_dir.is_absolute():
            base_dir = (Path.cwd() / base_dir).resolve()
        base_dir.mkdir(parents=True, exist_ok=True)
    else:
        temp_dir = tempfile.mkdtemp(
            prefix="ibcs-pair-{}-".format("-".join(cases))
        )
        base_dir = Path(temp_dir)
    all_ok = True
    try:
        for case_name in cases:
            if len(cases) > 1:
                work_dir = base_dir / case_name
                work_dir.mkdir(parents=True, exist_ok=True)
            else:
                work_dir = base_dir
            ok = run_pair(work_dir, bin_dir, case_name)
            task_label = (
                "T018"
                if case_name == "loop"
                else (
                    "T019"
                    if case_name == "S01"
                    else (
                        "T023"
                        if case_name == "S07"
                        else (
                            "T024"
                            if case_name == "S08"
                            else (
                                "T021"
                                if case_name in ("S02", "S05")
                                else (
                                    "T022"
                                    if case_name == "S04"
                                    else "T020"
                                )
                            )
                        )
                    )
                )
            )
            if ok:
                if args.artifacts_dir is not None:
                    print(
                        "CASE {}.Artifacts: dir={}".format(
                            task_label, work_dir
                        )
                    )
                print(
                    "PASS: {} case={} pair completed and verified".format(
                        task_label, case_name
                    )
                )
            else:
                print(
                    "FAIL: {} case={} pair verification failed".format(
                        task_label, case_name
                    )
                )
                all_ok = False
    finally:
        if temp_dir is not None:
            shutil.rmtree(temp_dir, ignore_errors=True)
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())
