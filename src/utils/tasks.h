#pragma once

#include <Arduino.h>
#include <vector>

namespace Tasks
{
    // тип задания
    enum class TaskType
    {
        Choice,
        Number,
        Text,
        Logic,
        Code
    };

    // сложность задания
    enum class Difficulty
    {
        Easy,
        Medium,
        Hard
    };

    // структура задания
    struct Task
    {
        String id;

        TaskType type;
        Difficulty difficulty;

        String topic;

        String question;
        String imageUrl;

        std::vector<String> options;
        std::vector<String> answers;
        std::vector<String> answerPatterns;

        float tolerance = 0.0f;
        String explanation;
    };

    // подписка на подключение Wi-Fi и однократная загрузка банка
    void Init();
    void Update();

    // состояние банка заданий
    bool IsLoaded();

    // количество заданий
    uint32_t GetTaskCount();

    // получение задания по ID
    bool GetTaskById(const String& id, Task& result);

    // получение случайного задания
    bool GetRandomTask(Task& result);

    // фильтрация заданий
    void GetTasksByTopic(
        const String& topic,
        std::vector<Task>& result
    );

    void GetTasksByDifficulty(
        Difficulty difficulty,
        std::vector<Task>& result
    );

    void GetTasksByType(
        TaskType type,
        std::vector<Task>& result
    );

    // проверка ответа
    bool CheckAnswer(
        const Task& task,
        const String& answer
    );
}
