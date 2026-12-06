#include "telegram_bot.h"

#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <AsyncTelegram2.h>
#include <LittleFS.h>
#include <inttypes.h>
#include <string>
#include <vector>
#include <cstdlib>

#include "../../core/config.h"
#include "../../core/app_state.h"
#include "../../utils/log.h"

namespace TelegramBot
{
    namespace
    {
        const char LOG_MODULE[] = "TelegramBot";

        // Раз в сколько миллисекунд можно снова пробовать подключиться к Telegram
        const unsigned long START_RETRY_MS = 5000;

        const unsigned long UPDATE_INTERVAL_MS = 500;
        const unsigned long POLL_TICK_MS = 50;

        // Если столько миллисекунд новых сообщений нет, очередь старых считается разобранной
        const unsigned long DRAIN_QUIET_MS = 1000;

        WiFiClientSecure client;
        AsyncTelegram2 bot(client);

        bool botStarted = false;
        unsigned long lastStartAttemptAtMs = 0;
        unsigned long lastPollAtMs = 0;

        // Пока draining == true, все входящие сообщения читаем и выбрасываем.
        // Так разбирается очередь команд, накопившаяся до перезагрузки.
        bool draining = false;
        unsigned long lastMessageSeenAtMs = 0;

        // --- Добавлено: хранилище задач и функция чтения из LittleFS ---
        std::vector<std::string> easyTasks;
        std::vector<std::string> mediumTasks;
        std::vector<std::string> hardTasks;
        std::string currentAnswer = "";

        std::vector<std::string> LoadTasks(const char *path)
        {
            std::vector<std::string> tasks;
            File file = LittleFS.open(path, "r");
            if (!file)
            {
                Log::Warning(LOG_MODULE, "Не удалось открыть файл %s", path);
                return tasks;
            }

            while (file.available())
            {
                String line = file.readStringUntil('\n');
                line.trim(); // Убирает пробелы и символ '\r' по краям
                if (line.length() > 0)
                {
                    tasks.push_back(line.c_str());
                }
            }

            file.close();
            Log::Info(LOG_MODULE, "Загружено задач из %s: %u", path, static_cast<unsigned int>(tasks.size()));
            return tasks;
        }
        // ---------------------------------------------------------------

        void StartBot()
        {
            if (botStarted)
            {
                return;
            }

            if (millis() - lastStartAttemptAtMs < START_RETRY_MS)
            {
                return;
            }

            lastStartAttemptAtMs = millis();

            // begin() может задержать loop() при открытии TLS и запросе getMe.
            // Вызывается только при (пере)подключении.
            botStarted = bot.begin();

            if (botStarted)
            {
                draining = true;
                lastMessageSeenAtMs = millis();
                Log::Info(LOG_MODULE, "Подключились к Telegram, разбираю старую очередь");
            }
            else
            {
                Log::Warning(LOG_MODULE, "Не удалось подключиться к Telegram, повторю позже");
            }
        }

        void DrainTick(MessageType type)
        {
            if (type != MessageNoData)
            {
                lastMessageSeenAtMs = millis();
                Log::Debug(LOG_MODULE, "Пропускаю сообщение, пришедшее до старта");
                return;
            }

            if (millis() - lastMessageSeenAtMs >= DRAIN_QUIET_MS)
            {
                draining = false;
                Log::Info(LOG_MODULE, "Очередь старых сообщений разобрана");
            }
        }

        void SendReply(const TBMessage &msg, const char *text)
        {
            if (!bot.sendMessage(msg, text))
            {
                Log::Warning(LOG_MODULE, "Не удалось отправить запрос sendMessage для чата %" PRId64, msg.chatId);
            }
        }

        // --- Добавлено: отправка случайного примера ---
        void SendRandomTask(const TBMessage &msg, const char *difficulty)
        {
            std::vector<std::string> *list = nullptr;

            if (strcmp(difficulty, "easy") == 0) list = &easyTasks;
            if (strcmp(difficulty, "medium") == 0) list = &mediumTasks;
            if (strcmp(difficulty, "hard") == 0) list = &hardTasks;

            if (!list || list->empty())
            {
                SendReply(msg, "Список задач пуст или не загружен.");
                return;
            }

            srand(millis());
            int index = rand() % list->size();
            std::string fullLine = (*list)[index];

            size_t pos = fullLine.find('@');
            if (pos == std::string::npos)
            {
                return;
            }

            std::string question = fullLine.substr(0, pos);
            currentAnswer = fullLine.substr(pos + 1);

            SendReply(msg, question.c_str());
        }
        // ----------------------------------------------

        void HandleMessage(const TBMessage &msg)
        {
            // У групп и каналов chat_id отрицательный - такие сообщения не обрабатываем.
            if (msg.chatId < 0)
            {
                Log::Debug(LOG_MODULE, "Сообщение не из личного чата, пропускаю");
                return;
            }

            Log::Debug(LOG_MODULE, "Команда от пользователя %" PRId64 ": %s", msg.sender.id, msg.text.c_str());

            if (msg.text == "/start")
            {
                SendReply(msg, "Привет!");
                return;
            }

            if (msg.text == "/help")
            {
                SendReply(msg, "Я бот проекта Feeder for Students.");
                return;
            }

            if (msg.text == "/easy")
            {
                SendRandomTask(msg, "easy");
                return;
            }

            if (msg.text == "/medium")
            {
                SendRandomTask(msg, "medium");
                return;
            }

            if (msg.text == "/hard")
            {
                SendRandomTask(msg, "hard");
                return;
            }

            // --- Добавлено: проверка ответа, если пример уже выдан ---
            if (currentAnswer != "")
            {
                if (msg.text == currentAnswer.c_str())
                {
                    SendReply(msg, "Верно!");
                    currentAnswer = "";
                }
                else
                {
                    SendReply(msg, "Неверно, попробуй ещё раз.");
                }
                return;
            }
            // ---------------------------------------------------------

            String reply;
            reply += "Данные входящего сообщения";
            reply += "\nID сообщения: ";
            reply += msg.messageID;
            reply += "\nID чата: ";
            reply += msg.chatId;
            reply += "\nID отправителя: ";
            reply += msg.sender.id;
            reply += "\nИмя: ";
            reply += msg.sender.firstName;
            reply += "\nФамилия: ";
            reply += msg.sender.lastName;
            reply += "\nИмя пользователя: ";
            reply += msg.sender.username;
            reply += "\nТип сообщения: ";
            reply += static_cast<int>(msg.messageType);
            reply += "\nВремя отправки (Unix): ";
            reply += msg.date;
            reply += "\nВремя микроконтроллера: ";
            reply += millis();
            reply += "\nТекст:\n";
            reply += msg.text;

            SendReply(msg, reply.c_str());
        }
    }

    void Init()
    {
        client.setInsecure();

        // Вариант 1: поменять хост на свой релей
        #ifdef TELEGRAM_RELAY_HOST
        bot.setTelegramHost(TELEGRAM_RELAY_HOST);
        #endif

        // Вариант 2: CORS-прокси, адрес Telegram добавляется префиксом к пути
        #ifdef TELEGRAM_CORS_PROXY_HOST
        bot.setTelegramHost(TELEGRAM_CORS_PROXY_HOST);
        bot.setCorsProxyPrefix(TELEGRAM_CORS_PROXY_PREFIX);
        #endif

        bot.setTelegramToken(TELEGRAM_BOT_TOKEN);
        bot.setUpdateTime(UPDATE_INTERVAL_MS);
        bot.setFormattingStyle(AsyncTelegram2::NONE);
        bot.setSerialDiagnostics(false);

        // --- Добавлено: запуск LittleFS и загрузка задач ---
        if (LittleFS.begin(true))
        {
            easyTasks = LoadTasks("/easy_tasks.txt");
            mediumTasks = LoadTasks("/medium_tasks.txt");
            hardTasks = LoadTasks("/hard_tasks.txt");
        }
        else
        {
            Log::Warning(LOG_MODULE, "Не удалось смонтировать LittleFS");
        }
        // ---------------------------------------------------

        Log::Info(LOG_MODULE, "Модуль инициализирован");
    }

    void Update()
    {
        if (!State.wifiConnected)
        {
            botStarted = false;
            return;
        }

        StartBot();
        if (!botStarted)
        {
            return;
        }

        const unsigned long now = millis();
        if (now - lastPollAtMs < POLL_TICK_MS)
        {
            return;
        }
        lastPollAtMs = now;

        TBMessage msg;
        MessageType type = bot.getNewMessage(msg);

        if (draining)
        {
            DrainTick(type);
            return;
        }

        if (type == MessageText)
        {
            HandleMessage(msg);
        }
    }
}