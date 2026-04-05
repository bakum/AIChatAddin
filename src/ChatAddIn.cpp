/*
 *  AIChatAddIn — оболочка ВК 1С для Gemini Chat.
 *  Шаблон Component: Modern Native AddIn, Copyright (C) 2018 Infactum (AGPL-3.0).
 */

#include "ChatAddIn.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <boost/json.hpp>

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "GeminiChatClient.h"

namespace {

constexpr int32_t kErrOk = 0;
constexpr int32_t kErrWrongTypeString = 6;
constexpr int32_t kErrMissingApiKey = 7;
constexpr int32_t kErrAiFailure = 8;
constexpr int32_t kErrInvalidChatJson = 11;
constexpr int32_t kErrChatJsonTooLarge = 12;
constexpr int32_t kErrUnknown = 99;

void SetLastErrorPair(const std::shared_ptr<variant_t>& code_storage,
                      const std::shared_ptr<variant_t>& text_storage,
                      const int32_t code,
                      std::string text_utf8) {
    if (code_storage) {
        *code_storage = code;
    }
    if (text_storage) {
        *text_storage = std::move(text_utf8);
    }
}

void ClearLastErrorPair(const std::shared_ptr<variant_t>& code_storage,
                        const std::shared_ptr<variant_t>& text_storage) {
    SetLastErrorPair(code_storage, text_storage, kErrOk, std::string());
}

std::optional<std::string> ExtractErrorFromResultJson(const std::string& json_utf8) {
    try {
        const boost::json::value v = boost::json::parse(json_utf8);
        if (!v.is_object()) {
            return std::nullopt;
        }
        const boost::json::object& o = v.as_object();
        const auto it = o.find("error");
        if (it == o.end() || !it->value().is_string()) {
            return std::nullopt;
        }
        return std::string(it->value().as_string());
    } catch (...) {
        return std::nullopt;
    }
}

std::pair<int32_t, std::string> MapPipelineErrorToCodeAndText(const std::string& error_field_utf8) {
    if (error_field_utf8 == "API key is empty") {
        return {kErrMissingApiKey,
                std::string(u8"Не задан ключ API (КлючAPIAIStudio / AIStudioApiKey).")};
    }
    if (error_field_utf8 == "Invalid Gemini model id") {
        return {kErrAiFailure,
                std::string(u8"Некорректный идентификатор модели (МодельGemini / GeminiModel).")};
    }
    if (error_field_utf8 == "Empty chat request JSON") {
        return {kErrInvalidChatJson, std::string(u8"Пустой JSON запроса чата.")};
    }
    if (error_field_utf8 == "Chat request JSON too large") {
        return {kErrChatJsonTooLarge, std::string(u8"JSON запроса чата слишком большой (лимит 2 МиБ UTF-8).")};
    }
    if (error_field_utf8 == "Chat request body too large for API") {
        return {kErrChatJsonTooLarge,
                std::string(u8"Тело запроса к API слишком большое после сборки сообщений.")};
    }
    if (error_field_utf8.rfind("Invalid chat JSON", 0) == 0
        || error_field_utf8.rfind("Chat JSON", 0) == 0 || error_field_utf8.rfind("Each message", 0) == 0
        || error_field_utf8.rfind("Message ", 0) == 0 || error_field_utf8 == "Chat messages array is empty") {
        return {kErrInvalidChatJson, error_field_utf8};
    }
    return {kErrUnknown, error_field_utf8};
}

void SyncLastErrorFromParseResult(const std::shared_ptr<variant_t>& code_storage,
                                  const std::shared_ptr<variant_t>& text_storage,
                                  const variant_t& r) {
    if (!code_storage || !text_storage) {
        return;
    }
    if (!std::holds_alternative<std::string>(r)) {
        return;
    }
    const auto& s = std::get<std::string>(r);
    const std::optional<std::string> err = ExtractErrorFromResultJson(s);
    if (!err.has_value()) {
        return;
    }
    const auto mapped = MapPipelineErrorToCodeAndText(*err);
    SetLastErrorPair(code_storage, text_storage, mapped.first, std::string(mapped.second));
}

std::string GetTrimmedUtf8Property(const std::shared_ptr<variant_t>& storage) {
    if (!storage || !std::holds_alternative<std::string>(*storage)) {
        return {};
    }
    std::string k = std::get<std::string>(*storage);
    while (!k.empty() && (static_cast<unsigned char>(k.front()) <= ' ')) {
        k.erase(k.begin());
    }
    while (!k.empty() && (static_cast<unsigned char>(k.back()) <= ' ')) {
        k.pop_back();
    }
    return k;
}

variant_t JsonErrorObjectUtf8(const std::string& error_utf8) {
    boost::json::object o;
    o["error"] = error_utf8;
    return std::string(boost::json::serialize(o));
}

} // namespace

ChatAddIn::ChatAddIn()
    : last_error_code_storage_(std::make_shared<variant_t>(int32_t{0})),
      last_error_text_storage_(std::make_shared<variant_t>(std::string())),
      ai_studio_api_key_storage_(std::make_shared<variant_t>(std::string())),
      gemini_model_storage_(std::make_shared<variant_t>(std::string(kGeminiDefaultModelId))) {
    AddProperty(u"Version", u"Версия", []() {
        static const auto storage = std::make_shared<variant_t>(std::string(AI_CHAT_ADDIN_VERSION));
        return storage;
    },
                nullptr);

    AddProperty(u"LastErrorCode", u"ПоследняяОшибка", [this]() { return last_error_code_storage_; },
                nullptr);
    AddProperty(u"LastErrorText", u"ТекстПоследнейОшибки", [this]() { return last_error_text_storage_; },
                nullptr);

    AddProperty(u"AIStudioApiKey", u"КлючAPIAIStudio", ai_studio_api_key_storage_);
    AddProperty(u"GeminiModel", u"МодельGemini", gemini_model_storage_);

    AddMethod(u"SendChatJson", u"ОтправитьЧатJson", this, &ChatAddIn::SendChatJson, {});
    AddMethod(u"GetSupportedGeminiModels", u"ПолучитьПоддерживаемыеМоделиGemini", this,
              &ChatAddIn::GetSupportedGeminiModels, {});
}

variant_t ChatAddIn::GetSupportedGeminiModels() {
    ClearLastErrorPair(last_error_code_storage_, last_error_text_storage_);
    return GeminiSupportedModelsCatalogJson();
}

variant_t ChatAddIn::SendChatJson(variant_t& request_json_utf8) {
    ClearLastErrorPair(last_error_code_storage_, last_error_text_storage_);
    if (!std::holds_alternative<std::string>(request_json_utf8)) {
        SetLastErrorPair(last_error_code_storage_, last_error_text_storage_, kErrWrongTypeString,
                         std::string(u8"Ожидалась строка UTF-8 (JSON запроса чата)."));
        throw std::runtime_error("Expected chat request as UTF-8 string (VTYPE_PWSTR)");
    }
    const std::string api_key = GetTrimmedUtf8Property(ai_studio_api_key_storage_);
    if (api_key.empty()) {
        SetLastErrorPair(last_error_code_storage_, last_error_text_storage_, kErrMissingApiKey,
                         std::string(u8"Не задан ключ API (КлючAPIAIStudio / AIStudioApiKey)."));
        variant_t err = JsonErrorObjectUtf8("API key is empty");
        SyncLastErrorFromParseResult(last_error_code_storage_, last_error_text_storage_, err);
        return err;
    }
    const std::string model_id = GetTrimmedUtf8Property(gemini_model_storage_);
    std::string gemini_err;
    const std::string text_out = GeminiChatFromRequestJson(
        api_key, model_id, std::get<std::string>(request_json_utf8), gemini_err);
    if (!gemini_err.empty()) {
        const auto mapped = MapPipelineErrorToCodeAndText(gemini_err);
        if (mapped.first == kErrUnknown || mapped.first == kErrAiFailure) {
            if (gemini_err != "Invalid Gemini model id") {
                SetLastErrorPair(last_error_code_storage_, last_error_text_storage_, kErrAiFailure,
                                 std::string(u8"Ошибка Gemini API: ") + gemini_err);
            } else {
                SetLastErrorPair(last_error_code_storage_, last_error_text_storage_, mapped.first,
                                 mapped.second);
            }
        } else {
            SetLastErrorPair(last_error_code_storage_, last_error_text_storage_, mapped.first, mapped.second);
        }
        return JsonErrorObjectUtf8(gemini_err);
    }
    return text_out;
}

std::string ChatAddIn::extensionName() {
    return "AIChat";
}
