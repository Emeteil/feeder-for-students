#include "user_state.h"

namespace UserState
{
    namespace
    {
        const int MAX_USERS = 20;
        UserRecord users[MAX_USERS];

        String GenerateUniquePin()
        {
            while (true)
            {
                String candidate = String(random(1000, 10000));
                bool isDuplicate = false;

                for (int i = 0; i < MAX_USERS; i++)
                {
                    // Проверяем уникальность среди всех активных кодов (и ожидающих, и в процессе выдачи)
                    if ((users[i].status == Status::SOLVED || users[i].status == Status::DISPENSING) &&
                        users[i].pinCode == candidate)
                    {
                        isDuplicate = true;
                        break;
                    }
                }

                if (!isDuplicate)
                {
                    return candidate;
                }
            }
        }
    }

    void Init()
    {
        randomSeed(analogRead(0) + millis());
        for (int i = 0; i < MAX_USERS; i++)
        {
            users[i] = UserRecord(); // Сбрасываем в значения по умолчанию
        }
        Serial.println("UserState: Инициализировано.");
    }

    void Update()
    {
        unsigned long now = millis();
        for (int i = 0; i < MAX_USERS; i++)
        {
            if (users[i].status == Status::SOLVING && now >= users[i].expiresAtMs)
            {
                users[i].status = Status::EXPIRED;
                Serial.print("UserState | Истекло время для ID: ");
                Serial.println((long)users[i].telegramId);
            }
        }
    }

    bool StartSolving(int64_t telegramId, const String& taskId, unsigned long durationMs)
    {
        UserRecord* record = GetByTelegramId(telegramId);
        
        // Если записи еще нет — ищем свободный слот
        if (record == nullptr)
        {
            for (int i = 0; i < MAX_USERS; i++)
            {
                if (users[i].status == Status::NONE)
                {
                    record = &users[i];
                    break;
                }
            }
        }

        if (record == nullptr)
        {
            Serial.println("UserState | Ошибка: память пользователей переполнена!");
            return false;
        }

        record->telegramId = telegramId;
        record->status = Status::SOLVING;
        record->taskId = taskId;
        record->expiresAtMs = millis() + durationMs;
        record->pinCode = ""; // PIN пока не нужен, выдадим только после решения
        return true;
    }

    String MarkAsSolved(int64_t telegramId)
    {
        UserRecord* record = GetByTelegramId(telegramId);
        if (record == nullptr || record->status != Status::SOLVING)
        {
            return "";
        }

        record->status = Status::SOLVED;
        record->pinCode = GenerateUniquePin();
        return record->pinCode;
    }

    int64_t ReserveByPin(const String& pin)
    {
        if (pin.length() == 0) return 0;

        for (int i = 0; i < MAX_USERS; i++)
        {
            // Пускаем только если статус строго SOLVED (если уже DISPENSING — будет отказ!)
            if (users[i].status == Status::SOLVED && users[i].pinCode == pin)
            {
                users[i].status = Status::DISPENSING; // Бронируем PIN на время выдачи
                return users[i].telegramId;
            }
        }
        return 0;
    }

    bool RollbackDispensing(int64_t telegramId)
    {
        UserRecord* record = GetByTelegramId(telegramId);
        if (record != nullptr && record->status == Status::DISPENSING)
        {
            record->status = Status::SOLVED; // Разблокируем PIN обратно
            return true;
        }
        return false;
    }

    void Remove(int64_t telegramId)
    {
        UserRecord* record = GetByTelegramId(telegramId);
        if (record != nullptr)
        {
            *record = UserRecord(); // Полная очистка ячейки (status станет NONE)
        }
    }

    UserRecord* GetByTelegramId(int64_t telegramId)
    {
        for (int i = 0; i < MAX_USERS; i++)
        {
            if (users[i].status != Status::NONE && users[i].telegramId == telegramId)
            {
                return &users[i];
            }
        }
        return nullptr;
    }
}