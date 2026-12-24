/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        card.cpp
 * Author:      IBCS Team
 * Description: Card-side scenario executable for WSL and board runs.
 * History:     2026-12-23  T018  initial loop scenario and CLI.
 *              2026-12-23  T019  S01 single localization card fixture.
 *              2026-12-23  T020  S03/S06 control card fixture.
 *              2026-12-23  T021  S02/S05 result card fixture.
 *              2026-12-23  T022  S04 binary input card fixture.
 *              2026-12-23  T023  S07 slow-consumer card fixture.
 *              2026-12-23  T024  S08 restart isolation card fixture.
 **********************************************************************/
/*
 * Usage: ibcs_scenario_card CASE CTRL JOB RESULT PROFILE
 * The card binds needed endpoints, announces readiness, runs the shared
 * decode vector battery and answers one RPC request/reply exchange for
 * loop. It uses only the public IBCS header and shared library.
 */
#include <cstdint>
#include <fstream>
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
/* Process exit codes for scenario card results and usage errors. */
constexpr int IBCS_CARD_EXIT_OK = 0;
constexpr int IBCS_CARD_EXIT_FAIL = 1;
constexpr int IBCS_CARD_EXIT_USAGE = 2;
/* Number of command-line arguments after the executable name. */
constexpr int IBCS_CARD_ARG_COUNT = 5;

/*
 * Function Name:    printUsage
 * Input:            none
 * Output:           stderr usage text.
 * Returns:          none
 * Description:      Print the card scenario command line signature.
 */
void printUsage()
{
    std::cerr << "usage: ibcs_scenario_card CASE CTRL JOB RESULT PROFILE\n";
    std::cerr << "  CASE: loop, S01, S02, S03, S04, S05, S06, S07 or S08\n";
}

/*
 * Function Name:    writeReadyMarker
 * Input:            path - ready marker path to create.
 * Output:           none
 * Returns:          True when the marker was written and closed.
 * Description:      Publish card readiness for the host driver.
 */
bool writeReadyMarker(const std::string &path)
{
    std::ofstream marker(path.c_str(), std::ios::out | std::ios::trunc);
    if (!marker.is_open())
    {
        return false;
    }
    marker << "ready\n";
    marker.flush();
    const bool ok = marker.good();
    marker.close();
    return ok;
}

/*
 * Function Name:    runLoop
 * Input:            caseName - scenario case label;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated loop profile.
 * Output:           event file, ready marker and diagnostic text.
 * Returns:          Zero on a verified loop exchange, nonzero otherwise.
 * Description:      Open JOB as RPC server, announce readiness, receive
 *                   one encoded event, reply with a matching event and
 *                   close while recording every step.
 */
int runLoop(const std::string &caseName, const std::string &jobEndpoint,
            const std::string &profilePath,
            const ibcstest::IBCS_SCENARIO_PROFILE_T &profile)
{
    using namespace ibcstest;
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    const std::string eventPath = profilePath + ".card.events";
    if (!log.open(eventPath, "card", caseName, error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_CARD_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);

    Event contextEvent = makeScenarioEvent(profile, 0U, 0U);
    contextEvent.data.clear();
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, jobEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), Bytes());
    if ((openStatus != IBCS_OK) || (channel == nullptr))
    {
        std::cerr << "[scenario_card] open failed status=" << openStatus
                  << "\n";
        return IBCS_CARD_EXIT_FAIL;
    }

    const std::string readyPath = profilePath + ".card.ready";
    const bool readyWritten = writeReadyMarker(readyPath);
    log.write("ready", 0U, contextEvent, 0U, readyWritten ? 0 : -1, Bytes(),
              Bytes());
    if (!readyWritten)
    {
        const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
        log.write("close", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
        std::cerr << "[scenario_card] cannot write ready marker\n";
        return IBCS_CARD_EXIT_FAIL;
    }
    std::cout << "[scenario_card] ready case=" << caseName
              << " job=" << jobEndpoint << std::endl;

    bool ok = true;
    const std::uint64_t expectedRequestLen =
        static_cast<std::uint64_t>(IBCS_SCENARIO_HEADER_BYTES) +
        profile.inputBytes;
    const std::uint64_t expectedReplyLen =
        static_cast<std::uint64_t>(IBCS_SCENARIO_HEADER_BYTES) +
        profile.outputBytes;
    const std::uint32_t recvCap =
        static_cast<std::uint32_t>(expectedRequestLen);
    Bytes recvBuffer(recvCap, 0U);
    IBCS_OUTPUT_T outputView = {recvBuffer.data(), recvCap, 0U};
    const IBCS_STATUS_E recvStatus =
        ibcsRecv(channel, &outputView, IBCS_SCENARIO_IO_TIMEOUT_MS);
    Bytes requestFrame;
    Event requestEvent{};
    bool requestDecoded = false;
    if ((recvStatus == IBCS_OK) && (outputView.len <= recvCap))
    {
        requestFrame.assign(recvBuffer.begin(),
                            recvBuffer.begin() + outputView.len);
        requestDecoded = decode(requestFrame, requestEvent);
    }
    if (requestDecoded)
    {
        log.write("recv", requestEvent.seq, requestEvent, requestFrame.size(),
                  static_cast<std::int64_t>(recvStatus), requestFrame,
                  requestEvent.data);
    }
    else
    {
        log.write("recv", 0U, Event{}, requestFrame.size(),
                  static_cast<std::int64_t>(recvStatus), requestFrame, Bytes());
    }

    const Event expectedRequest =
        makeScenarioEvent(profile, IBCS_SCENARIO_KIND_REQUEST, 0U);
    if (recvStatus != IBCS_OK)
    {
        ok = false;
        std::cerr << "[scenario_card] recv failed status=" << recvStatus
                  << "\n";
    }
    if (outputView.len != expectedRequestLen)
    {
        ok = false;
        std::cerr << "[scenario_card] request length mismatch got="
                  << outputView.len << " expected=" << expectedRequestLen
                  << "\n";
    }
    if (!requestDecoded)
    {
        ok = false;
        std::cerr << "[scenario_card] request decode failed\n";
    }
    else if (!sameScenarioEvent(expectedRequest, requestEvent))
    {
        ok = false;
        std::cerr << "[scenario_card] request event fields mismatch\n";
    }

    Event replyEvent{};
    if (requestDecoded)
    {
        replyEvent = makeScenarioEvent(profile, IBCS_SCENARIO_KIND_REPLY,
                                       requestEvent.seq);
        replyEvent.op = requestEvent.op;
        replyEvent.instance = requestEvent.instance;
        replyEvent.run = requestEvent.run;
        replyEvent.source = requestEvent.source;
        replyEvent.data = requestEvent.data;
    }
    else
    {
        replyEvent.kind = IBCS_SCENARIO_KIND_REPLY;
        replyEvent.status = 1U;
    }
    const Bytes replyFrame = encode(replyEvent);
    IBCS_STATUS_E replyStatus = IBCS_INVALID;
    if (recvStatus == IBCS_OK)
    {
        const IBCS_INPUT_T inputView = {
            replyFrame.data(), static_cast<std::uint32_t>(replyFrame.size())};
        replyStatus =
            ibcsSend(channel, &inputView, IBCS_SCENARIO_IO_TIMEOUT_MS);
    }
    log.write("reply", replyEvent.seq, replyEvent, replyFrame.size(),
              static_cast<std::int64_t>(replyStatus), replyFrame,
              replyEvent.data);
    if (replyStatus != IBCS_OK)
    {
        ok = false;
        std::cerr << "[scenario_card] reply failed status=" << replyStatus
                  << "\n";
    }
    if (replyFrame.size() != expectedReplyLen)
    {
        ok = false;
        std::cerr << "[scenario_card] reply length mismatch\n";
    }

    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
    if (closeStatus != IBCS_OK)
    {
        ok = false;
        std::cerr << "[scenario_card] close failed status=" << closeStatus
                  << "\n";
    }
    if (ok)
    {
        std::cout << "[scenario_card] loop ok recv_len=" << requestFrame.size()
                  << " reply_len=" << replyFrame.size()
                  << " payload_hex=" << bytesToHex(profile.payload) << "\n";
    }
    log.close();
    return ok ? IBCS_CARD_EXIT_OK : IBCS_CARD_EXIT_FAIL;
}
}  // namespace

/*
 * Function Name:    main
 * Input:            argc - argument count; argv - argument vector.
 * Output:           event file, ready marker and diagnostic text.
 * Returns:          Zero when the loop scenario succeeds.
 * Description:      Parse CASE CTRL JOB RESULT PROFILE and run loop mode.
 */
int main(int argc, char **argv)
{
    if (argc != (IBCS_CARD_ARG_COUNT + 1))
    {
        printUsage();
        return IBCS_CARD_EXIT_USAGE;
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
        return IBCS_CARD_EXIT_USAGE;
    }
    if ((ctrlEndpoint == jobEndpoint) || (jobEndpoint == resultEndpoint) ||
        (ctrlEndpoint == resultEndpoint))
    {
        std::cerr << "[scenario_card] CTRL, JOB and RESULT must differ\n";
        return IBCS_CARD_EXIT_USAGE;
    }

    ibcstest::IBCS_SCENARIO_PROFILE_T profile{};
    std::string error;
    if (!ibcstest::loadScenarioProfile(profilePath, profile, error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_CARD_EXIT_FAIL;
    }
    if (caseName == "S01")
    {
        if (!ibcstest::validateLocateProfile(profile, error))
        {
            std::cerr << "[scenario_card] " << error << "\n";
            return IBCS_CARD_EXIT_FAIL;
        }
        return ibcstest::runLocateCard(caseName, jobEndpoint, profilePath,
                                       profile);
    }
    if ((caseName == "S03") || (caseName == "S06"))
    {
        if (!ibcstest::validateControlProfile(profile, error))
        {
            std::cerr << "[scenario_card] " << error << "\n";
            return IBCS_CARD_EXIT_FAIL;
        }
        return ibcstest::runControlCard(caseName, jobEndpoint, resultEndpoint,
                                        profilePath, profile);
    }
    if ((caseName == "S02") || (caseName == "S05") || (caseName == "S07") ||
        (caseName == "S08"))
    {
        if (!ibcstest::validateResultProfile(profile, error))
        {
            std::cerr << "[scenario_card] " << error << "\n";
            return IBCS_CARD_EXIT_FAIL;
        }
        return ibcstest::runResultCard(caseName, ctrlEndpoint, resultEndpoint,
                                       profilePath, profile);
    }
    if (caseName == "S04")
    {
        if (!ibcstest::validateBinaryProfile(profile, error))
        {
            std::cerr << "[scenario_card] " << error << "\n";
            return IBCS_CARD_EXIT_FAIL;
        }
        return ibcstest::runBinaryCard(caseName, jobEndpoint, profilePath,
                                       profile);
    }
    if (!ibcstest::validateLoopProfile(profile, error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_CARD_EXIT_FAIL;
    }
    return runLoop(caseName, jobEndpoint, profilePath, profile);
}
