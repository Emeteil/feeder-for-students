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
        };

        enum class Phase { Idle, Scanning, Connecting };

        Phase phase = Phase::Idle;
        Timer timer; // таймаут текущей фазы
        int currentIndex = -1; // сеть к которой подключаемся
        int failedIndex = -1; // сеть которая только что не подключилась
        bool wasConnected = false;

        bool UpdateConnectionStatus()
        {
            bool isConnected = WiFi.status() == WL_CONNECTED;
            State.wifiConnected = isConnected;
            return isConnected;
        }

        void Fail() 
        {
            WiFi.scanDelete();
            WiFi.disconnect();
            phase = Phase::Idle;
            timer.Start(WIFI_RETRY_INTERVAL_MS);
        }

        // выбор сети с наилучшим сигналом
        int PickBestNetwork(int found)
        {
            int best = -1;
            int bestSignal = -1000;
            
            for (int i = 0; i < found; i++)
            {
                for (size_t k = 0; k < WIFI_NETWORKS_COUNT; k++)
                {
                    if ((int)k == failedIndex || WiFi.SSID(i) != WIFI_NETWORKS[k].ssid)
                        continue;
                    if (WiFi.RSSI(i) > bestSignal)
                    {
                        bestSignal = WiFi.RSSI(i);
                        best = (int)k;
                    }
                }
            }
            return best;
        }
        
        void Step()
        {
            if (UpdateConnectionStatus())
            {
                if (phase == Phase::Connecting)
                {
                    Log::Info(LOG_MODULE, "Connected to '%s'", WIFI_NETWORKS[currentIndex].ssid);
                    failedIndex = -1;
                    phase = Phase::Idle;
                    timer.Start(0);
                    return;
                }
            }

            switch (phase)
            {
                case Phase::Idle:
                    if (timer.Expired())
                    {
                        WiFi.scanDelete();
                        WiFi.scanNetworks(true);
                        phase = Phase::Scanning;
                        timer.Start(WIFI_SCAN_TIMEOUT_MS);
                    }
                    break;
                
                case Phase::Scanning:
                {
                    int found = WiFi.scanComplete();
                    if (found == WIFI_SCAN_RUNNING)
                    {
                        if (timer.Expired())
                            Fail();
                        break;
                    }

                    int best = found >= 0 ? PickBestNetwork(found) : -1;
                    WiFi.scanDelete();

                    if (best < 0)
                    {
                        Log::Warning(LOG_MODULE, "No suitable known network");
                        failedIndex = -1;
                        Fail();
                        break;
                    }

                    currentIndex = best;
                    Log::Debug(LOG_MODULE, "Connecting to '%s'", WIFI_NETWORKS[best].ssid);
                    WiFi.begin(WIFI_NETWORKS[best].ssid, WIFI_NETWORKS[best].password);
                    phase = Phase::Connecting;
                    timer.Start(WIFI_CONNECT_TIMEOUT_MS);
                    break;
                }

                case Phase::Connecting:
                    if (timer.Expired())
                    {
                        Log::Warning(LOG_MODULE, "Failed to connect to '%s'", WIFI_NETWORKS[currentIndex].ssid);
                        failedIndex = currentIndex;
                        Fail();
                    }
                    break;
            }
        }
    }

    void Init()
    {
        WiFi.persistent(false);
        WiFi.setAutoReconnect(false);
        WiFi.mode(WIFI_STA);
        
        while (!UpdateConnectionStatus())
        {
            Step();
            yield();
        }
    }

    void Update()
    {
        Step();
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
    }
}
