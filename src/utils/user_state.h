#pragma once

#include <Arduino.h>

namespace UserState
{
    enum class Status
    {
        NONE,        // Ячейка свободна
        SOLVING,     // Студент решает задачу
        SOLVED,      // Задача решена, PIN-код активен и ждет ввода
        DISPENSING,  // PIN-код зарезервирован, идет выдача вкусняшки
        EXPIRED      // Время на решение вышло
    };

    struct UserRecord
    {
        int64_t telegramId = 0;
        Status status = Status::NONE;
        String taskId = "";             // Сделали String, так как задачи грузятся из JSON-файлов
        unsigned long expiresAtMs = 0;
        String pinCode = "";
    };

    void Init();
    void Update();

    // 1. Начать решение задачи (создает или перезаписывает состояние, статус -> SOLVING)
    bool StartSolving(int64_t telegramId, const String& taskId, unsigned long durationMs);

    // 2. Задача решена верно: переводит в SOLVED и генерирует уникальный PIN-код
    String MarkAsSolved(int64_t telegramId);

    // 3. Проверка и мгновенное бронирование PIN-кода (переводит SOLVED -> DISPENSING)
    // Возвращает telegramId пользователя, если код верный, или 0, если код неверный/занят
    int64_t ReserveByPin(const String& pin);

    // 4. Откат при подтвержденной неудачной выдаче (возвращает DISPENSING -> SOLVED)
    bool RollbackDispensing(int64_t telegramId);

    // 5. Полное удаление состояния (после успешной выдачи или при сбросе просроченной задачи)
    void Remove(int64_t telegramId);

    // Получить текущую запись пользователя (для проверки статуса в TelegramBot)
    UserRecord* GetByTelegramId(int64_t telegramId);
}