#ifndef GEMINI_CHAT_CLIENT_H
#define GEMINI_CHAT_CLIENT_H

#include <string>

/// Если в свойстве МодельGemini пусто (после trim) — подставляется это значение.
inline constexpr char kGeminiDefaultModelId[] = "gemini-2.5-flash";

/// request_json_utf8 — UTF-8 JSON: { "messages": [ { "role": "user"|"model", "text": "..." }, ... ], "systemInstruction"?: "..." }
/// Успех: текст ответа модели. Ошибка: error_out заполнен, возврат пустой.
std::string GeminiChatFromRequestJson(const std::string& api_key_utf8,
                                      const std::string& model_id_utf8,
                                      const std::string& request_json_utf8,
                                      std::string& error_out);

/// Краткий каталог моделей (UTF-8 JSON), без вызова сети.
std::string GeminiSupportedModelsCatalogJson();

#endif
