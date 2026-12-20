#include "connectivity.h"

#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#endif

#include "../../core/config.h"
#include "../../core/app_state.h"
#include "../../core/event_bus.h"
#include "../../utils/log.h"

namespace Connectivity
{
    namespace
    {
        const char LOG_MODULE[] = "Connectivity";

        struct Timer 
        {
            unsigned long startedAtMs = 0;
            unsigned long durationMs = 0;

            void Start(unsigned long ms)
            {
                startedAtMs = millis();
                durationMs = ms;
            }

            bool Expired() const
            {
                return millis() - startedAtMs >= durationMs;
            }
        }

        const unsigned long RECONNECT_INTERVAL_MS = 5000;
        unsigned long lastAttemptAtMs = 0;
        bool wasConnected = false;

        bool UpdateConnectionStatus()
        {
            bool isConnected = WiFi.status() == WL_CONNECTED;
            State.wifiConnected = isConnected;
            return isConnected;
        }

        void TryConnect()
        {
            Log::Debug(LOG_MODULE, "Connecting to Wi-Fi SSID '%s'...", WIFI_SSID);
            WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
            lastAttemptAtMs = millis();
            UpdateConnectionStatus();
        }
    }

    void Init()
    {
        WiFi.mode(WIFI_STA);
        TryConnect();
    }

    void Update()
    {
        bool isConnected = UpdateConnectionStatus();

        if (isConnected && !wasConnected)
        {
            EventBus::Publish({EventBus::EventType::NetworkConnected});
            Log::Info(LOG_MODULE, "Network connected");
        }
        else if (!isConnected && wasConnected)
        {
            EventBus::Publish({EventBus::EventType::NetworkDisconnected});
            Log::Warning(LOG_MODULE, "Network disconnected");
        }
        wasConnected = isConnected;

        if (!isConnected && millis() - lastAttemptAtMs >= RECONNECT_INTERVAL_MS)
        {
            TryConnect();
        }
    }
}
