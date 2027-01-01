#include "MQTTClient.h"
#include "BuildTarget.h"
#include "BufferedWriter.h"
#include "ConnectionBudget.h"
#include "NetworkReturn.h"
#include <esp_heap_caps.h>
#include "NetState.h"
#include "NetAddress.h"
#include "Logger.h"
#include <ArduinoJson.h>
#include <WiFi.h>
#include <cstring>
#include <time.h>

namespace SQM
{

    MQTTClient::MQTTClient(const MQTTConfig &config)
        : enabledNow(config.enabled),
          config(config),
          mqttClient(std::make_unique<PubSubClient>(wifiClient)),
          lastReconnectAttempt(0),
          lastPublish(0)
    {
        mqttClient->setCallback([this](char *topic, uint8_t *payload, unsigned int length) { dispatch(topic, payload, length); });
    }

    void MQTTClient::dispatch(const char *topic, const uint8_t *payload, unsigned int length)
    {
        const std::string text(reinterpret_cast<const char *>(payload), length);
        for (const auto &command : commands)
        {
            if (config.topic + "/" + command.first != topic)
                continue;
            // PubSubClient doesn't pass the retained flag: read it from where
            // `topic` and `payload` sit in its buffer (spec 008 research R2).
            const RoofIo::Mqtt::Delivery delivery =
                RoofIo::Mqtt::deliveryOf(reinterpret_cast<const uint8_t *>(topic), std::strlen(topic), payload, length);
            command.second(text, delivery);
            return;
        }
        if (watchHandler)
            watchHandler(topic, text);
    }

    // The command topic and every watched topic, after a connect.
    void MQTTClient::subscribeAll()
    {
        for (const auto &command : commands)
        {
            const std::string topic = config.topic + "/" + command.first;
            mqttClient->subscribe(topic.c_str(), 1);
        }
        for (const std::string &topic : watchedTopics)
            mqttClient->subscribe(topic.c_str(), 1);
    }

    void MQTTClient::watch(const std::vector<std::string> &topics, TopicHandler handler)
    {
        const bool connected = config.enabled && mqttClient->connected();
        if (connected)
            for (const std::string &topic : watchedTopics)
                mqttClient->unsubscribe(topic.c_str());
        watchedTopics = topics;
        watchHandler = std::move(handler);
        if (connected)
            for (const std::string &topic : watchedTopics)
                mqttClient->subscribe(topic.c_str(), 1);
    }

    void MQTTClient::resolveBroker()
    {
        Net::Host host;
        if (Net::parseHost(config.broker, host) == Net::HostError::None)
        {
            brokerHost = host.name;
            brokerPort = host.port != 0 ? host.port : config.port;
            return;
        }
        brokerHost = config.broker;
        brokerPort = config.port;
    }

    void MQTTClient::begin()
    {
        if (!config.enabled)
        {
            Logger::info(TAG, "MQTT disabled");
            return;
        }

        Logger::info(TAG, "Initializing MQTT client");
        configureClient();
        connect();
    }

    // The broker and the client's limits. Also when MQTT is switched on by a
    // settings save: without the 3 s socket timeout a dead broker would hold
    // the main loop for PubSubClient's default 15 s.
    void MQTTClient::configureClient()
    {
        resolveBroker();
        mqttClient->setServer(brokerHost.c_str(), brokerPort);
        mqttClient->setBufferSize(RoofIo::Mqtt::CLIENT_BUFFER_BYTES); // Fits the largest MQTT document (diagnostics, discovery)
        mqttClient->setKeepAlive(60);
        mqttClient->setSocketTimeout(SOCKET_TIMEOUT_S);
        // Spec 008: a write to a half-open broker link gives up and drops the
        // connection, so a publish never holds the main loop for seconds (the
        // roof's checks need it every 5 s): 250 ms while the roof is busy (the
        // reconnect hold applies), 1 s at rest so the burst after a connect
        // (discovery, the state document) gets through a slow link.
        wifiClient.setWriteBudget([this]() { return passBudget.writeBudgetMs(millis(), busy()); });
    }

    void MQTTClient::onCommand(const std::string &subtopic, CommandHandler handler)
    {
        bool replaced = false;
        for (auto &command : commands)
            if (command.first == subtopic)
            {
                command.second = std::move(handler);
                replaced = true;
            }
        if (!replaced)
            commands.emplace_back(subtopic, std::move(handler));
        if (config.enabled && mqttClient->connected())
        {
            const std::string topic = config.topic + "/" + subtopic;
            mqttClient->subscribe(topic.c_str(), 1);
        }
    }

    void MQTTClient::handle()
    {
        applyPendingConfig();
        if (config.enabled)
        {
            if (!mqttClient->connected())
                reconnect();
            else
                runLoop();
        }
        publishState();
    }

    bool MQTTClient::busy() const
    {
        return connectHold && connectHold();
    }

    // PubSubClient's loop (reads, keepalive, PUBACKs). While the roof is busy
    // it runs only with pass time left and with nothing or a whole packet
    // buffered, reads held to that, so it never waits for the rest of a
    // packet (spec 008: the whole MQTT pass stays within its budget).
    void MQTTClient::runLoop()
    {
        if (!busy())
        {
            mqttClient->loop();
            return;
        }
        if (!passBudget.mayRead(millis(), true) || !wifiClient.readReady())
            return;
        wifiClient.holdReads(true);
        mqttClient->loop();
        wifiClient.holdReads(false);
    }

    void MQTTClient::publishState()
    {
        connectedNow = config.enabled && mqttClient->connected();
        stateNow = mqttClient->state();
    }

    bool MQTTClient::isConnected() const
    {
        return enabledNow.load() && connectedNow.load();
    }

    MQTTStatus MQTTClient::getStatus() const
    {
        std::lock_guard<std::mutex> guard(configLock);
        MQTTStatus status;
        status.enabled = config.enabled;
        status.connected = connectedNow.load();
        status.state = stateNow.load();
        status.lastPublishMs = lastPublish;
        status.lastReconnectAttemptMs = lastReconnectAttempt;
        status.broker = config.broker;
        status.port = config.port;
        status.topic = config.topic;
        status.availabilityTopic = getAvailabilityTopic();
        status.clientId = buildClientId();
        return status;
    }

    void MQTTClient::updateConfig(const MQTTConfig &newConfig)
    {
        std::lock_guard<std::mutex> guard(pendingLock);
        pendingConfig = newConfig;
    }

    void MQTTClient::applyPendingConfig()
    {
        std::optional<MQTTConfig> next;
        {
            std::lock_guard<std::mutex> guard(pendingLock);
            next.swap(pendingConfig);
        }
        if (next)
            applyConfig(*next);
    }

    // Main loop: disconnect from the old broker, then connect to the new one
    // (the roof's connect hold applies; if held, the 5 s retry takes over).
    void MQTTClient::applyConfig(const MQTTConfig &newConfig)
    {
        if (mqttClient->connected())
            publishAvailability(false); // still to the old broker, under the old topic
        {
            std::lock_guard<std::mutex> guard(configLock);
            config = newConfig;
            enabledNow = config.enabled;
        }
        Logger::info(TAG, "MQTT settings applied");

        if (config.enabled)
        {
            if (mqttClient->connected())
                mqttClient->disconnect();
            configureClient();
            lastReconnectAttempt = millis();
            connect();
        }
        else
        {
            mqttClient->disconnect();
        }
    }

    bool MQTTClient::connect()
    {
        if (!config.enabled)
            return false;
        // Marked in flight before the hold is asked, so a close accepted in
        // between sees the connect and waits for it; cleared if held.
        connectInFlight = true;
        if (connectHold && connectHold())
        {
            connectInFlight = false;
            return false;
        }

        Logger::info(TAG, "Connecting to MQTT broker: %s port %d", config.broker.c_str(), brokerPort);

        const std::string clientId = buildClientId();
        const std::string availabilityTopic = getAvailabilityTopic();

        bool connected = false;
        if (!config.username.empty())
        {
            connected = mqttClient->connect(
                clientId.c_str(), config.username.c_str(), config.password.c_str(), availabilityTopic.c_str(), 1, true, "offline");
        }
        else
        {
            connected = mqttClient->connect(clientId.c_str(), availabilityTopic.c_str(), 1, true, "offline");
        }
        connectInFlight = false;

        if (connected)
        {
            Logger::info(TAG, "Connected to MQTT broker as %s", clientId.c_str());
            publishAvailability(true);
            subscribeAll();
            ++connections;
            NetState::noteMqttConnected(); // spec 048: in the return's record
        }
        else
        {
            Logger::error(TAG, "Failed to connect to MQTT broker, state: %d", mqttClient->state());
        }
        return true;
    }

    // Spec 048: one attempt at a time (connect() runs to its end on this
    // loop), MQTT_RETURN_DELAY_MS after the network comes back, backing off
    // while the broker doesn't answer, and not into a heap the return has
    // already cut up.
    void MQTTClient::reconnect()
    {
        const uint32_t returnsNow = NetState::returns();
        if (returnsNow != returnsSeen)
        {
            returnsSeen = returnsNow;
            retry.networkReturned();
        }
        if (!retry.due(millis(), NetState::online(), NetState::sinceReturn()))
            return;
        const uint32_t largest = static_cast<uint32_t>(heap_caps_get_largest_free_block(SQM::HEAP_CAPS));
        if (!ConnectionBudget::backgroundFits(largest, NetState::phase() != ConnectionBudget::ReturnPhase::Settled))
            return;

        lastReconnectAttempt = millis();
        Logger::info(TAG, "Attempting MQTT reconnection...");
        if (connect())
            retry.finished(millis(), mqttClient->connected());
    }

    void MQTTClient::publishAvailability(bool online)
    {
        if (!config.enabled || !mqttClient->connected())
        {
            return;
        }

        const std::string availabilityTopic = getAvailabilityTopic();
        const char *payload = online ? "online" : "offline";
        if (!mqttClient->publish(availabilityTopic.c_str(), payload, true))
        {
            Logger::warn(TAG, "Failed to publish MQTT availability: %s", payload);
        }
    }

    std::string MQTTClient::buildClientId() const
    {
        const uint32_t macSuffix = static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFFFULL);
        char id[24];
        snprintf(id, sizeof(id), "RoofRoof-%06lX", static_cast<unsigned long>(macSuffix));
        return std::string(id);
    }

    bool MQTTClient::publishSubtopic(const std::string &subtopic, const std::string &payload, bool retained)
    {
        if (!config.enabled || !mqttClient || !mqttClient->connected())
            return false;
        return publishTopic(config.topic + "/" + subtopic, payload, retained);
    }

    bool MQTTClient::publishTopic(const std::string &topic, const std::string &payload, bool retained)
    {
        if (!config.enabled || !mqttClient || !mqttClient->connected())
            return false;
        const bool ok = mqttClient->publish(topic.c_str(), reinterpret_cast<const uint8_t *>(payload.data()), payload.size(), retained);
        if (ok)
            lastPublish = millis();
        return ok;
    }

    bool MQTTClient::publishJson(const std::string &topic, const JsonDocument &doc, bool retained)
    {
        if (!config.enabled || !mqttClient || !mqttClient->connected() || doc.capacity() == 0)
            return false;
        if (!mqttClient->beginPublish(topic.c_str(), static_cast<unsigned int>(measureJson(doc)), retained))
            return false;
        HeapSafe::BufferedWriter<PubSubClient> writer(*mqttClient);
        serializeJson(doc, writer);
        const bool ok = writer.flush() && mqttClient->endPublish() == 1;
        if (ok)
            lastPublish = millis();
        return ok;
    }

    bool MQTTClient::publishSubtopicJson(const std::string &subtopic, const JsonDocument &doc, bool retained)
    {
        if (!config.enabled || !mqttClient || !mqttClient->connected())
            return false;
        return publishJson(config.topic + "/" + subtopic, doc, retained);
    }

    bool MQTTClient::publishSubtopicBytes(const char *subtopic, const char *payload, size_t length, bool retained)
    {
        if (!config.enabled || !mqttClient || !mqttClient->connected())
            return false;
        char topic[TOPIC_BYTES];
        const int n = snprintf(topic, sizeof(topic), "%s/%s", config.topic.c_str(), subtopic);
        if (n < 0 || static_cast<size_t>(n) >= sizeof(topic))
            return false;
        const bool ok = mqttClient->publish(topic, reinterpret_cast<const uint8_t *>(payload), static_cast<unsigned int>(length), retained);
        if (ok)
            lastPublish = millis();
        return ok;
    }

    std::string MQTTClient::getAvailabilityTopic() const
    {
        return config.topic + "/availability";
    }

} // namespace SQM
