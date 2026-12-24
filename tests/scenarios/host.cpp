/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        host.cpp
 * Author:      IBCS Team
 * Description: Host-side scenario executable for WSL and board runs.
 * History:     2026-12-23  T018  initial loop scenario and CLI.
 *              2026-12-23  T019  S01 single localization host fixture.
 *              2026-12-23  T020  S03/S06 control host fixture.
 *              2026-12-23  T021  S02/S05 result host fixture.
 *              2026-12-23  T022  S04 binary input host fixture.
 *              2026-12-23  T023  S07 slow-consumer host fixture.
 *              2026-12-23  T024  S08 restart isolation host fixture.
 **********************************************************************/
/*
 * Usage: ibcs_scenario_host CASE CTRL JOB RESULT PROFILE
 * The host opens card-side endpoints as needed, runs the shared decode
 * vector battery and performs one RPC request/reply exchange for loop.
 * It uses only the public IBCS header and shared library.
 */
#include <cstdint>
#include <iostream>
#include <string>

#include "binary.hpp"
#include "control.hpp"
#include "ibcs.h"
#include "locate.hpp"
#include "result.hpp"
#include "wire.hpp"

namespace
{
/* Process exit codes for scenario host results and usage errors. */
constexpr int IBCS_HOST_EXIT_OK = 0;
constexpr int IBCS_HOST_EXIT_FAIL = 1;
constexpr int IBCS_HOST_EXIT_USAGE = 2;
/* Number of command-line arguments after the executable name. */
constexpr int IBCS_HOST_ARG_COUNT = 5;

/*
 * Function Name:    printUsage
 * Input:            none
 * Output:           stderr usage text.
 * Returns:          none
 * Description:      Print the host scenario command line signature.
 */
void printUsage()
{
    std::cerr << "usage: ibcs_scenario_host CASE CTRL JOB RESULT PROFILE\n";
    std::cerr << "  CASE: loop, S01, S02, S03, S04, S05, S06, S07 or S08\n";
}

/*
 * Function Name:    runLoop
 * Input:            caseName - scenario case label;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated loop profile.
 * Output:           event file and diagnostic text.
 * Returns:          Zero on a verified loop exchange, nonzero otherwise.
 * Description:      Open JOB, send one encoded event, decode and verify
 *                   the reply event, then close and record every step.
 */
int runLoop(const std::string &caseName, const std::string &jobEndpoint,
            const std::string &profilePath,
            const ibcstest::IBCS_SCENARIO_PROFILE_T &profile)
{
    using namespace ibcstest;
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    const std::string eventPath = profilePath + ".host.events";
    if (!log.open(eventPath, "host", caseName, error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_HOST_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);

    Event contextEvent = makeScenarioEvent(profile, 0U, 0U);
    contextEvent.data.clear();
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, jobEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), Bytes());
    if ((openStatus != IBCS_OK) || (channel == nullptr))
    {
        std::cerr << "[scenario_host] open failed status=" << openStatus
                  << "\n";
        return IBCS_HOST_EXIT_FAIL;
    }

    bool ok = true;
    const Event requestEvent =
        makeScenarioEvent(profile, IBCS_SCENARIO_KIND_REQUEST, 0U);
    const Bytes requestFrame = encode(requestEvent);
    const std::uint64_t expectedRequestLen =
        static_cast<std::uint64_t>(IBCS_SCENARIO_HEADER_BYTES) +
        profile.inputBytes;
    const std::uint64_t expectedReplyLen =
        static_cast<std::uint64_t>(IBCS_SCENARIO_HEADER_BYTES) +
        profile.outputBytes;
    const std::uint32_t replyCap = static_cast<std::uint32_t>(expectedReplyLen);
    Bytes replyBuffer(replyCap, 0U);
    IBCS_OUTPUT_T replyView = {replyBuffer.data(), replyCap, 0U};
    IBCS_STATUS_E callStatus = IBCS_INVALID;
    Bytes replyFrame;
    Event replyEvent{};
    bool replyDecoded = false;

    if (requestFrame.size() != expectedRequestLen)
    {
        ok = false;
        std::cerr << "[scenario_host] encoded request length mismatch\n";
    }
    else
    {
        const IBCS_INPUT_T requestView = {
            requestFrame.data(),
            static_cast<std::uint32_t>(requestFrame.size())};
        callStatus = ibcsCall(channel, &requestView, &replyView,
                              IBCS_SCENARIO_IO_TIMEOUT_MS);
        if ((callStatus == IBCS_OK) && (replyView.len <= replyCap))
        {
            replyFrame.assign(replyBuffer.begin(),
                              replyBuffer.begin() + replyView.len);
            replyDecoded = decode(replyFrame, replyEvent);
        }
    }
    log.write("send", requestEvent.seq, requestEvent, requestFrame.size(),
              static_cast<std::int64_t>(callStatus), requestFrame,
              requestEvent.data);
    if (replyDecoded)
    {
        log.write("recv", replyEvent.seq, replyEvent, replyFrame.size(),
                  static_cast<std::int64_t>(callStatus), replyFrame,
                  replyEvent.data);
    }
    else
    {
        log.write("recv", 0U, Event{}, replyFrame.size(),
                  static_cast<std::int64_t>(callStatus), replyFrame, Bytes());
    }

    const Event expectedReply =
        makeScenarioEvent(profile, IBCS_SCENARIO_KIND_REPLY, 0U);
    if (callStatus != IBCS_OK)
    {
        ok = false;
        std::cerr << "[scenario_host] call failed status=" << callStatus
                  << "\n";
    }
    if (replyView.len != expectedReplyLen)
    {
        ok = false;
        std::cerr << "[scenario_host] reply length mismatch got="
                  << replyView.len << " expected=" << expectedReplyLen << "\n";
    }
    if (!replyDecoded)
    {
        ok = false;
        std::cerr << "[scenario_host] reply decode failed\n";
    }
    else if (!sameScenarioEvent(expectedReply, replyEvent))
    {
        ok = false;
        std::cerr << "[scenario_host] reply event fields mismatch\n";
    }

    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
    if (closeStatus != IBCS_OK)
    {
        ok = false;
        std::cerr << "[scenario_host] close failed status=" << closeStatus
                  << "\n";
    }
    if (ok)
    {
        std::cout << "[scenario_host] loop ok request_len="
                  << requestFrame.size() << " reply_len=" << replyView.len
                  << " payload_hex=" << bytesToHex(profile.payload) << "\n";
    }
    log.close();
    return ok ? IBCS_HOST_EXIT_OK : IBCS_HOST_EXIT_FAIL;
}
}  // namespace

/*
 * Function Name:    main
 * Input:            argc - argument count; argv - argument vector.
 * Output:           event file and diagnostic text.
 * Returns:          Zero when the loop scenario succeeds.
 * Description:      Parse CASE CTRL JOB RESULT PROFILE and run loop mode.
 */
int main(int argc, char **argv)
{
    if (argc != (IBCS_HOST_ARG_COUNT + 1))
    {
        printUsage();
        return IBCS_HOST_EXIT_USAGE;
    }
    const std::string caseName = argv[1];
    const std::string ctrlEndpoint = argv[2];
    const std::string jobEndpoint = argv[3];
    const std::string resultEndpoint = argv[4];
    const std::string profilePath = argv[5];
    if (((caseName != "loop") && (caseName != "S01") && (caseName != "S02") &&
         (caseName != "S03") && (caseName != "S04") && (caseName != "S05") &&
         (caseName != "S06") && (caseName != "S07") && (caseName != "S08")) ||
        ctrlEndpoint.empty() || jobEndpoint.empty() || resultEndpoint.empty() ||
        profilePath.empty())
    {
        printUsage();
        return IBCS_HOST_EXIT_USAGE;
    }
    if ((ctrlEndpoint == jobEndpoint) || (jobEndpoint == resultEndpoint) ||
        (ctrlEndpoint == resultEndpoint))
    {
        std::cerr << "[scenario_host] CTRL, JOB and RESULT must differ\n";
        return IBCS_HOST_EXIT_USAGE;
    }

    ibcstest::IBCS_SCENARIO_PROFILE_T profile{};
    std::string error;
    if (!ibcstest::loadScenarioProfile(profilePath, profile, error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_HOST_EXIT_FAIL;
    }
    if (caseName == "S01")
    {
        if (!ibcstest::validateLocateProfile(profile, error))
        {
            std::cerr << "[scenario_host] " << error << "\n";
            return IBCS_HOST_EXIT_FAIL;
        }
        return ibcstest::runLocateHost(caseName, jobEndpoint, profilePath,
                                       profile);
    }
    if ((caseName == "S03") || (caseName == "S06"))
    {
        if (!ibcstest::validateControlProfile(profile, error))
        {
            std::cerr << "[scenario_host] " << error << "\n";
            return IBCS_HOST_EXIT_FAIL;
        }
        return ibcstest::runControlHost(caseName, jobEndpoint, resultEndpoint,
                                        profilePath, profile);
    }
    if ((caseName == "S02") || (caseName == "S05") || (caseName == "S07") ||
        (caseName == "S08"))
    {
        if (!ibcstest::validateResultProfile(profile, error))
        {
            std::cerr << "[scenario_host] " << error << "\n";
            return IBCS_HOST_EXIT_FAIL;
        }
        return ibcstest::runResultHost(caseName, ctrlEndpoint, resultEndpoint,
                                       profilePath, profile);
    }
    if (caseName == "S04")
    {
        if (!ibcstest::validateBinaryProfile(profile, error))
        {
            std::cerr << "[scenario_host] " << error << "\n";
            return IBCS_HOST_EXIT_FAIL;
        }
        return ibcstest::runBinaryHost(caseName, jobEndpoint, profilePath,
                                       profile);
    }
    if (!ibcstest::validateLoopProfile(profile, error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_HOST_EXIT_FAIL;
    }
    return runLoop(caseName, jobEndpoint, profilePath, profile);
}
