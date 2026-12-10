#include "tasks.h"
#include "log.h"
#include "../core/app_state.h"
#include "../core/event_bus.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <vector>
#include <algorithm>
#include <cmath>

#include <WiFiClientSecure.h>

#include <esp_system.h>
#include <stdlib.h>
#include <re.h>

namespace Tasks
{
    namespace
    {
        std::vector<Task> taskList;
        bool isLoaded = false;
        bool loadPending = false;
        bool loadAttempted = false;
        constexpr unsigned long LOAD_TIMEOUT_MS = 30000;

        const char* TASKS_HOST =
            "raw.githubusercontent.com";
        const char* TASKS_BASE_PATH =
            "/ultrajoker2000/feeder-tasks/main/";

        // скачивает содержимое файла
        bool HttpGet(const String& path, String& response)
        {
            WiFiClientSecure client;
            client.setInsecure();
            client.setTimeout(5000);

            if (!client.connect(TASKS_HOST, 443))
                return false;

            client.print("GET ");
            client.print(TASKS_BASE_PATH);
            client.print(path);
            client.print(" HTTP/1.1\r\n");

            client.print("Host: ");
            client.print(TASKS_HOST);
            client.print("\r\n");

            client.print("User-Agent: ESP32-TaskLoader\r\n");
            client.print("Accept-Encoding: identity\r\n");
            client.print("Connection: close\r\n\r\n");

            String status = client.readStringUntil('\n');
            status.trim();

            if (!status.startsWith("HTTP/1.1 200 ") &&
                !status.startsWith("HTTP/1.0 200 "))
            {
                client.stop();
                return false;
            }

            int contentLength = -1;
            bool chunked = false;
            
            bool headersComplete = false;

            while (true)
            {
                String header = client.readStringUntil('\n');
                header.trim();

                if (header.isEmpty())
                {
                    headersComplete = true;
                    break;
                }    
                    
                String lowerHeader = header;
                lowerHeader.toLowerCase();

                if (lowerHeader.startsWith("content-length:"))
                {
                    String value = header.substring(15);
                    value.trim();

                    contentLength = value.toInt();

                    if (contentLength < 0)
                    {
                        client.stop();
                        return false;
                    }
                }

                if (lowerHeader.startsWith("transfer-encoding:") &&
                    lowerHeader.indexOf("chunked") >= 0)
                {
                    chunked = true;
                }
            }

            response = "";

            if (chunked)
            {
                while (true)
                {
                    String sizeLine = client.readStringUntil('\n');
                    sizeLine.trim();

                    int separator = sizeLine.indexOf(';');

                    if (separator >= 0)
                        sizeLine = sizeLine.substring(0, separator);

                    unsigned long chunkSize =
                        strtoul(sizeLine.c_str(), nullptr, 16);

                    if (chunkSize == 0)
                    {
                        while (client.connected())
                        {
                            String trailer = client.readStringUntil('\n');
                            if (trailer == "\r" || trailer.isEmpty())
                                break;
                        }

                        break;
                    }

                    char buffer[128];

                    while (chunkSize > 0)
                    {
                        size_t amount = (chunkSize < sizeof(buffer))
                            ? static_cast<size_t>(chunkSize)
                            : sizeof(buffer);

                        size_t received = client.readBytes(buffer, amount);

                        if (received == 0)
                        {
                            client.stop();
                            return false;
                        }

                        response.concat(buffer, received);
                        
                        if (response.length() > 65536)
                        {
                            client.stop();
                            return false;
                        }

                        chunkSize -= received;
                    }

                    client.readStringUntil('\n');
                }
            }
            else if (contentLength >= 0)
            {
                if (contentLength > 65536)
                {
                    client.stop();
                    return false;
                }

                response.reserve(contentLength);

                while (response.length() < contentLength)
                {
                    char buffer[128];

                    size_t remaining = contentLength - response.length();
                    size_t amount = (remaining < sizeof(buffer))
                        ? remaining
                        : sizeof(buffer);

                    size_t received = client.readBytes(buffer, amount);

                    if (received == 0)
                    {
                        client.stop();
                        return false;
                    }

                    response.concat(buffer, received);
                }
            }
            else
            {
                while (client.connected() || client.available())
                {
                    char buffer[128];

                    size_t received = client.readBytes(buffer, sizeof(buffer));

                    if (received == 0)
                        break;

                    response.concat(buffer, received);

                    if (response.length() > 65536)
                    {
                        client.stop();
                        return false;
                    }
                }
            }

            client.stop();

            return !response.isEmpty();
        }

        // получение списка путей
        bool ParseIndex(
            const String& content,
            std::vector<String>& paths
        )
        {
            paths.clear();

            int start = 0;

            while (start < content.length())
            {
                int end = content.indexOf('\n', start);

                if (end == -1)
                    end = content.length();

                String path = content.substring(start, end);
                path.trim();

                if (!path.isEmpty())
                {
                    if (!path.startsWith("tasks/") ||
                        !path.endsWith(".json") ||
                        path.indexOf("..") != -1 ||
                        path.indexOf('\\') != -1 ||
                        path.indexOf('?') != -1 ||
                        path.indexOf('#') != -1)
                    {
                        return false;
                    }

                    // проверка пустоты имени файла
                    if (path.length() <= 11)
                        return false;

                    paths.push_back(path);
                }

                start = end + 1;
            }

            return !paths.empty();
        }

        bool ParseTaskJson(
            JsonObjectConst json,
            const String& id,
            Task& result
        );

        // загружает и разбирает отдельное задание
        bool LoadTaskFromPath(const String& path, Task& result)
        {
            String response;

            if (!HttpGet(path, response))
                return false;

            if (response.length() > 4096)
            {
                return false;
            }

            DynamicJsonDocument doc(4096);

            DeserializationError error = deserializeJson(doc, response);

            if (error)
                return false;

            if (doc.overflowed())
                return false;

            if (!doc.is<JsonObject>())
                return false;

            JsonObjectConst json = doc.as<JsonObjectConst>();

            int slashPosition = path.lastIndexOf('/');
            int dotPosition = path.lastIndexOf('.');

            if (dotPosition <= slashPosition + 1)
                return false;

            String id = path.substring(slashPosition + 1, dotPosition);

            return ParseTaskJson(json, id, result);
        }

        // сгружает весь банк в временный вектор
        bool LoadTasksFromServer()
        {
            const unsigned long startedAt = millis();
            String indexContent;

            Log::Debug("Tasks", "Скачиваю index.txt");
            if (!HttpGet("index.txt", indexContent))
                return false;

            std::vector<String> paths;

            if (!ParseIndex(indexContent, paths))
                return false;

            std::vector<Task> loadedTasks;

            for (const String& path : paths)
            {
                if (millis() - startedAt >= LOAD_TIMEOUT_MS)
                    return false;

                Task task;

                if (!LoadTaskFromPath(path, task))
                    return false;

                auto duplicate = std::find_if(
                    loadedTasks.begin(),
                    loadedTasks.end(),
                    [&task](const Task& existing)
                    {
                        return existing.id == task.id;
                    }
                );

                if (duplicate != loadedTasks.end())
                    return false;

                loadedTasks.push_back(task);
            }

            if (loadedTasks.empty() || millis() - startedAt >= LOAD_TIMEOUT_MS)
                return false;

            taskList.swap(loadedTasks);
            isLoaded = true;
            return true;
        }

        const char* TaskTypeName(TaskType type)
        {
            switch (type)
            {
                case TaskType::Choice: return "choice";
                case TaskType::Number: return "number";
                case TaskType::Text: return "text";
                case TaskType::Logic: return "logic";
                case TaskType::Code: return "code";
            }
            return "unknown";
        }

        const char* DifficultyName(Difficulty difficulty)
        {
            switch (difficulty)
            {
                case Difficulty::Easy: return "easy";
                case Difficulty::Medium: return "medium";
                case Difficulty::Hard: return "hard";
            }
            return "unknown";
        }

        void DebugTaskList(const char* label, const std::vector<String>& items)
        {
            Log::Debug("Tasks", "  %s (%zu)", label, items.size());
            for (size_t i = 0; i < items.size(); ++i)
                Log::Debug("Tasks", "    [%zu] %s", i + 1, items[i].c_str());
        }

        void DebugLoadedTasks()
        {
            Log::Debug("Tasks", "Загружено заданий: %zu", taskList.size());
            for (size_t i = 0; i < taskList.size(); ++i)
            {
                const Task& task = taskList[i];
                Log::Debug("Tasks", "--- Задание %zu/%zu | ID: %s ---",
                           i + 1, taskList.size(), task.id.c_str());
                Log::Debug("Tasks", "  Тип: %s | Сложность: %s | Тема: %s",
                           TaskTypeName(task.type), DifficultyName(task.difficulty), task.topic.c_str());
                Log::Debug("Tasks", "  Вопрос:\n%s", task.question.c_str());
                Log::Debug("Tasks", "  Изображение: %s",
                           task.imageUrl.isEmpty() ? "-" : task.imageUrl.c_str());
                DebugTaskList("Варианты", task.options);
                DebugTaskList("Ответы", task.answers);
                DebugTaskList("Шаблоны ответов", task.answerPatterns);
                Log::Debug("Tasks", "  Допуск: %.9g", static_cast<double>(task.tolerance));
                Log::Debug("Tasks", "  Пояснение:\n%s",
                           task.explanation.isEmpty() ? "-" : task.explanation.c_str());
            }
        }

        bool ParseTaskType(const String& value, TaskType& result)
        {
            if (value == "choice")
                result = TaskType::Choice;
            else if (value == "number")
                result = TaskType::Number;
            else if (value == "text")
                result = TaskType::Text;
            else if (value == "logic")
                result = TaskType::Logic;
            else if (value == "code")
                result = TaskType::Code;
            else
                return false;

            return true;
        }

        bool ParseDifficulty(const String& value, Difficulty& result)
        {
            if (value == "easy")
                result = Difficulty::Easy;
            else if (value == "medium")
                result = Difficulty::Medium;
            else if (value == "hard")
                result = Difficulty::Hard;
            else
                return false;

            return true;
        }
    
        bool ReadStringArray(
            JsonObjectConst json,
            const char* key,
            std::vector<String>& result
        )
        {
            if (!json[key].is<JsonArrayConst>())
                return false;

            JsonArrayConst array = json[key].as<JsonArrayConst>();

            result.clear();

            for (JsonVariantConst value : array)
            {
                if (!value.is<const char*>())
                    return false;

                result.push_back(value.as<const char*>());
            }

            return true;
        }

        bool ReadString(
            JsonObjectConst json,
            const char* key,
            String& result,
            bool required = true
        )
        {
            if (!json.containsKey(key))
            return !required;

            if (!json[key].is<const char*>())
                return false;

            result = json[key].as<const char*>();
            return true;
        }

        bool ParseTaskJson(
            JsonObjectConst json,
            const String& id,
            Task& result
        )
        {
            Task task;

            String type;
            String difficulty;

            if (!ReadString(json, "type", type))
                return false;

            if (!ReadString(json, "difficulty", difficulty))
                return false;

            if (!ReadString(json, "topic", task.topic))
                return false;

            if (!ReadString(json, "question", task.question))
                return false;

            if (!ReadString(json, "imageUrl", task.imageUrl, false))
                return false;

            if (!ReadString(json, "explanation", task.explanation, false))
                return false;

            if (!ParseTaskType(type, task.type))
                return false;

            if (!ParseDifficulty(difficulty, task.difficulty))
                return false;

            // options — необязательный массив
            if (json.containsKey("options"))
            {
                if (!ReadStringArray(json, "options", task.options))
                    return false;
            }

            // answers и answerPatterns — обязательные массивы
            if (!ReadStringArray(json, "answers", task.answers))
                return false;

            if (!ReadStringArray(json, "answerPatterns", task.answerPatterns))
                return false;

            // tolerance — необязательное число
            task.tolerance = 0.0f;

            if (json.containsKey("tolerance"))
            {
                if (!json["tolerance"].is<int>() &&
                    !json["tolerance"].is<float>())
                    return false;

                task.tolerance = json["tolerance"].as<float>();

                if (task.tolerance < 0.0f)
                    return false;
            }

            // должен быть хотя бы один способ проверки ответа
            if (task.answers.empty() && task.answerPatterns.empty())
                return false;

            task.id = id;
            result = task;

            return true;
        }
    }

    void Init()
    {
        if (!EventBus::Subscribe(EventBus::EventType::NetworkConnected,
                [](const EventBus::Event&)
                {
                    if (!loadAttempted)
                        loadPending = true;
                }))
            Log::Warning("Tasks", "Не удалось подписаться на событие подключения Wi-Fi");
    }

    void Update()
    {
        if (!loadPending || !State.wifiConnected)
            return;

        loadPending = false;
        loadAttempted = true;

        if (LoadTasksFromServer())
        {
            DebugLoadedTasks();
            return;
        }

        Log::Warning("Tasks", "Не удалось загрузить банк заданий после подключения Wi-Fi");
    }

    bool IsLoaded()
    {
        return isLoaded;
    }

    uint32_t GetTaskCount()
    {
        return taskList.size();
    }

    bool GetTaskById(const String& id, Task& result)
    {
        auto it = std::find_if(
            taskList.begin(),
            taskList.end(),
            [&id](const Task& task)
            {
                return task.id == id;
            }
        );

        bool found = it != taskList.end();

        if (found)
            result = *it;


        return found;
    }

    // выбирает случанйое задание из загруженного вектора
    bool GetRandomTask(Task& result)
    {
        if (taskList.empty())
            return false;

        uint32_t index = esp_random() % taskList.size();

        result = taskList[index];


        return true;
    }

    // получает задачи по теме
    void GetTasksByTopic(
        const String& topic,
        std::vector<Task>& result
    )
    {
        result.clear();

        for (const Task& task : taskList)
        {
            if (task.topic == topic)
                result.push_back(task);
        }

    }

    // получение задач по сложности
    void GetTasksByDifficulty(
        Difficulty difficulty,
        std::vector<Task>& result
    )
    {
        result.clear();

        for (const Task& task : taskList)
        {
            if (task.difficulty == difficulty)
                result.push_back(task);
        }

    }

    // получение задач по типу
    void GetTasksByType(
        TaskType type,
        std::vector<Task>& result
    )
    {
        result.clear();

        for (const Task& task : taskList)
        {
            if (task.type == type)
                result.push_back(task);
        }

    }

    // компиляция шаблона и проверка
    bool MatchesPattern(const String& answer, const String& pattern)
    {
        re_t regex = re_compile(pattern.c_str());

        if (regex == nullptr)
            return false;

        int matchLength = 0;

        int matchPosition = re_matchp(
            regex,
            answer.c_str(),
            &matchLength
        );

        return matchPosition == 0 &&
                matchLength == answer.length();
    }

    // проверка ответов
    bool CheckAnswer(const Task& task, const String& answer)
    {
        String userAnswer = answer;
        userAnswer.trim();

        if (userAnswer.isEmpty())
            return false;

        // 1. проверка числового ответа
        if (task.type == TaskType::Number)
        {
            char* end = nullptr;
            float userValue = strtof(userAnswer.c_str(), &end);

            if (end != userAnswer.c_str() &&
                    *end == '\0' &&
                        std::isfinite(userValue))
            {
                for (const String& correctAnswer : task.answers)
                {
                    char* correctEnd = nullptr;

                    float correctValue = strtof(
                        correctAnswer.c_str(),
                        &correctEnd
                    );

                    if (correctEnd == correctAnswer.c_str() ||
                        *correctEnd != '\0' || 
                        !std::isfinite(correctValue))
                    {
                        continue;
                    }
                        

                    if (fabsf(userValue - correctValue) <= task.tolerance)
                        return true;
                }
            }
        }

        // 2. проверка точных ответов
        for (const String& correctAnswer : task.answers)
        {
            String normalizedCorrect = correctAnswer;
            normalizedCorrect.trim();

            if (userAnswer.equalsIgnoreCase(normalizedCorrect))
                return true;
        }

        // 3. проверка регулярных выражений
        for (const String& pattern : task.answerPatterns)
        {
            if (MatchesPattern(userAnswer, pattern))
                return true;
        }

        return false;
    }
}
