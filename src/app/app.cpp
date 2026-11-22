#include "app.h"

#include "../core/event_bus.h"
#include "../core/app_state.h"

#include "../utils/log.h"

#include "../modules/connectivity/connectivity.h"
#include "../modules/display/display.h"
#include "../modules/dispenser/dispenser.h"
#include "../modules/sensors/sensors.h"
#include "../modules/telegram_bot/telegram_bot.h"
#include "../modules/tasks/tasks.h"

AppState State;

namespace App
{
    void Init()
    {
        // EventBus должен быть готов до Init() остальных модулей,
        // т.к. они подписываются на события внутри своего Init().
        EventBus::Init();
        Log::Init();

        Connectivity::Init();
        Display::Init();
        Dispenser::Init();
        Sensors::Init();
        TelegramBot::Init();
        Tasks::Init();
    }

    void Update()
    {
        // Порядок Update() модулей обычно не важен, т.к. они общаются
        // через события и AppState, а не напрямую друг с другом.
        Connectivity::Update();
        Display::Update();
        Dispenser::Update();
        Sensors::Update();
        TelegramBot::Update();
        Tasks::Update();
    }
}
