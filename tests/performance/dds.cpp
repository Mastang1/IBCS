/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * Subsystem: IBCS host performance tests
 * Author: IBCS Team
 * History: 2026-12-25 T501 WSL loopback benchmark
 **********************************************************************/
#include <fastdds/rtps/transport/UDPv4TransportDescriptor.h>

#include <cstring>
#include <fastdds/dds/domain/DomainParticipant.hpp>
#include <fastdds/dds/domain/DomainParticipantFactory.hpp>
#include <fastdds/dds/publisher/DataWriter.hpp>
#include <fastdds/dds/publisher/Publisher.hpp>
#include <fastdds/dds/subscriber/DataReader.hpp>
#include <fastdds/dds/subscriber/Subscriber.hpp>
#include <fastdds/dds/topic/TypeSupport.hpp>
#include <thread>

#include "link.hpp"
namespace perf
{
namespace
{
using namespace eprosima::fastdds::dds;
using namespace eprosima::fastrtps::rtps;
using Code = eprosima::fastrtps::types::ReturnCode_t;
/* Fixed octet array with a four-byte CDR encapsulation. */
class Frame final : public TopicDataType
{
public:
    explicit Frame(std::uint32_t size)
    {
        m_typeSize = size + 4;
        setName("LoopOctets");
        m_isGetKeyDefined = false;
    }
    bool serialize(void *data, SerializedPayload_t *p) override
    {
        auto &bytes = *static_cast<Bytes *>(data);
        if (p->max_size < bytes.size() + 4)
        {
            return false;
        }
        std::memcpy(p->data, "\0\1\0\0", 4);
        std::memcpy(p->data + 4, bytes.data(), bytes.size());
        p->length = bytes.size() + 4;
        return true;
    }
    bool deserialize(SerializedPayload_t *p, void *data) override
    {
        auto &bytes = *static_cast<Bytes *>(data);
        if (p->length != bytes.size() + 4)
        {
            return false;
        }
        std::memcpy(bytes.data(), p->data + 4, bytes.size());
        return true;
    }
    std::function<std::uint32_t()> getSerializedSizeProvider(
        void *data) override
    {
        return [data] { return static_cast<Bytes *>(data)->size() + 4; };
    }
    void *createData() override
    {
        return new Bytes(m_typeSize - 4);
    }
    void deleteData(void *data) override
    {
        delete static_cast<Bytes *>(data);
    }
    bool getKey(void *, InstanceHandle_t *, bool) override
    {
        return false;
    }
};
template <class Q>
void configure(Q &q)
{
    q.data_sharing().off();
    q.reliability().kind = RELIABLE_RELIABILITY_QOS;
    q.reliability().max_blocking_time = {3, 0};
    q.history().kind = KEEP_ALL_HISTORY_QOS;
    q.resource_limits().max_instances = 1;
    q.resource_limits().max_samples = 64;
    q.resource_limits().max_samples_per_instance = 64;
    q.resource_limits().allocated_samples = 4;
}
class Dds final : public PERF_LINK_T
{
    DomainParticipant *participant = nullptr;
    DataWriter *writer = nullptr;
    DataReader *reader = nullptr;
    TypeSupport type;

public:
    Dds(const PERF_CASE_T &test, bool sender)
        : type(new Frame(std::max(test.size, test.reply)))
    {
        DomainParticipantQos qos;
        auto udp = std::make_shared<
            eprosima::fastdds::rtps::UDPv4TransportDescriptor>();
        udp->interfaceWhiteList.push_back("127.0.0.1");
        qos.transport().use_builtin_transports = false;
        qos.transport().user_transports.push_back(udp);
        participant =
            DomainParticipantFactory::get_instance()->create_participant(
                70 + test.port % 30, qos);
        check(
            participant && type.register_type(participant) == Code::RETCODE_OK,
            "dds participant");
        std::string name = "ibcs_loop_" + std::to_string(test.port);
        auto topic = [&](bool request) {
            return participant->create_topic(name + (request ? "Req" : "Rep"),
                                             type.get_type_name(),
                                             TOPIC_QOS_DEFAULT);
        };
        if (sender || test.reply)
        {
            auto pub = participant->create_publisher(PUBLISHER_QOS_DEFAULT);
            DataWriterQos w;
            configure(w);
            writer = pub->create_datawriter(topic(sender), w);
            check(writer, "dds writer");
        }
        if (!sender || test.reply)
        {
            auto sub = participant->create_subscriber(SUBSCRIBER_QOS_DEFAULT);
            DataReaderQos r;
            configure(r);
            reader = sub->create_datareader(topic(!sender), r);
            check(reader, "dds reader");
        }
        for (std::int32_t i = 0; i < 500; ++i)
        {
            PublicationMatchedStatus ws;
            SubscriptionMatchedStatus rs;
            if (writer)
            {
                writer->get_publication_matched_status(ws);
            }
            if (reader)
            {
                reader->get_subscription_matched_status(rs);
            }
            if ((!writer || ws.current_count == 1) &&
                (!reader || rs.current_count == 1))
            {
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        check(false, "DDS discovery timeout");
    }
    void send(Bytes &data) override
    {
        check(writer->write(&data), "dds write");
    }
    void receive(Bytes &data) override
    {
        SampleInfo info{};
        while (true)
        {
            auto rc = reader->take_next_sample(&data, &info);
            if (Code::RETCODE_OK == rc)
            {
                check(info.valid_data, "invalid DDS");
                return;
            }
            check(Code::RETCODE_NO_DATA == rc &&
                      reader->wait_for_unread_message({5, 0}),
                  "dds read");
        }
    }
    void closeLink() override
    {
        check(Code::RETCODE_OK == participant->delete_contained_entities(),
              "dds close");
        check(Code::RETCODE_OK ==
                  DomainParticipantFactory::get_instance()->delete_participant(
                      participant),
              "dds participant close");
    }
};
}  // namespace
std::unique_ptr<PERF_LINK_T> connectDds(const PERF_CASE_T &test, bool sender)
{
    return std::make_unique<Dds>(test, sender);
}
}  // namespace perf
