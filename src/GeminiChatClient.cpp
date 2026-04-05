#include "GeminiChatClient.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <winhttp.h>

#include <boost/json.hpp>

#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr wchar_t kHost[] = L"generativelanguage.googleapis.com";
constexpr wchar_t kPathPrefix[] = L"/v1beta/models/";
constexpr wchar_t kPathSuffix[] = L":generateContent";

constexpr size_t kMaxInputJsonBytes = 2U * 1024U * 1024U;
constexpr size_t kMaxOutboundBodyBytes = 4U * 1024U * 1024U;

void TrimAsciiInPlace(std::string& s) {
    while (!s.empty() && (static_cast<unsigned char>(s.front()) <= ' ')) {
        s.erase(s.begin());
    }
    while (!s.empty() && (static_cast<unsigned char>(s.back()) <= ' ')) {
        s.pop_back();
    }
}

std::wstring Utf8ToWide(std::string_view u8) {
    if (u8.empty()) {
        return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), nullptr, 0);
    if (n <= 0) {
        return {};
    }
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), w.data(), n);
    return w;
}

bool IsValidGeminiModelId(std::string_view s) {
    if (s.empty() || s.size() > 160) {
        return false;
    }
    for (unsigned char uc : s) {
        const char c = static_cast<char>(uc);
        if (std::isalnum(uc) != 0 || c == '-' || c == '.' || c == '_') {
            continue;
        }
        return false;
    }
    return true;
}

bool HttpPostGemini(const std::string& api_key_utf8,
                    const std::string& model_id_utf8,
                    const std::string& body_utf8,
                    unsigned long& status_out,
                    std::string& response_body_out,
                    std::string& error_out) {
    const std::wstring path =
        std::wstring(kPathPrefix) + Utf8ToWide(model_id_utf8) + kPathSuffix;
    const std::wstring wkey = Utf8ToWide(api_key_utf8);

    HINTERNET session =
        WinHttpOpen(L"AIChatAddIn/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        error_out = "Gemini API network error (WinHttpOpen)";
        return false;
    }

    HINTERNET connect = WinHttpConnect(session, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connect) {
        error_out = "Gemini API network error (WinHttpConnect)";
        WinHttpCloseHandle(session);
        return false;
    }

    HINTERNET request =
        WinHttpOpenRequest(connect, L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                           WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request) {
        error_out = "Gemini API network error (WinHttpOpenRequest)";
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }

    const std::wstring hdr_key = L"x-goog-api-key: " + wkey;
    const std::wstring headers = hdr_key + L"\r\nContent-Type: application/json\r\n";

    const BOOL sent =
        WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1),
                           const_cast<char*>(body_utf8.data()), static_cast<DWORD>(body_utf8.size()),
                           static_cast<DWORD>(body_utf8.size()), 0);

    if (!sent) {
        error_out = "Gemini API network error (WinHttpSendRequest)";
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }

    if (!WinHttpReceiveResponse(request, nullptr)) {
        error_out = "Gemini API network error (WinHttpReceiveResponse)";
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }

    DWORD status = 0;
    DWORD sz = sizeof(status);
    if (WinHttpQueryHeaders(request,
                            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX)) {
        status_out = status;
    } else {
        status_out = 0;
    }

    response_body_out.clear();
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request, &avail)) {
            error_out = "Gemini API network error (WinHttpQueryDataAvailable)";
            WinHttpCloseHandle(request);
            WinHttpCloseHandle(connect);
            WinHttpCloseHandle(session);
            return false;
        }
        if (avail == 0) {
            break;
        }
        std::vector<char> chunk(static_cast<size_t>(avail));
        DWORD read = 0;
        if (!WinHttpReadData(request, chunk.data(), avail, &read)) {
            error_out = "Gemini API network error (WinHttpReadData)";
            WinHttpCloseHandle(request);
            WinHttpCloseHandle(connect);
            WinHttpCloseHandle(session);
            return false;
        }
        response_body_out.append(chunk.data(), read);
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return true;
}

std::optional<std::string> ExtractGeminiApiErrorMessage(const std::string& json) {
    try {
        const boost::json::value v = boost::json::parse(json);
        if (!v.is_object()) {
            return std::nullopt;
        }
        const boost::json::object& o = v.as_object();
        const auto it = o.find("error");
        if (it == o.end() || !it->value().is_object()) {
            return std::nullopt;
        }
        const boost::json::object& err = it->value().as_object();
        const auto im = err.find("message");
        if (im == err.end() || !im->value().is_string()) {
            return std::string("Gemini API error");
        }
        return std::string(im->value().as_string());
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::string> ExtractPromptBlockMessage(const std::string& json) {
    try {
        const boost::json::value v = boost::json::parse(json);
        if (!v.is_object()) {
            return std::nullopt;
        }
        const boost::json::object& root = v.as_object();
        const auto pc = root.find("promptFeedback");
        if (pc == root.end() || !pc->value().is_object()) {
            return std::nullopt;
        }
        const boost::json::object& pf = pc->value().as_object();
        const auto pb = pf.find("blockReason");
        if (pb == pf.end()) {
            return std::nullopt;
        }
        if (pb->value().is_string()) {
            return std::string(pb->value().as_string());
        }
        return std::string("blocked");
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::string> ExtractCandidateTextAllTextParts(const std::string& json) {
    try {
        const boost::json::value v = boost::json::parse(json);
        if (!v.is_object()) {
            return std::nullopt;
        }
        const boost::json::object& root = v.as_object();
        const auto it = root.find("candidates");
        if (it == root.end() || !it->value().is_array()) {
            return std::nullopt;
        }
        const boost::json::array& cand = it->value().as_array();
        if (cand.empty()) {
            return std::nullopt;
        }
        const boost::json::value& c0 = cand[0];
        if (!c0.is_object()) {
            return std::nullopt;
        }
        const boost::json::object& cobj = c0.as_object();
        const auto cit = cobj.find("content");
        if (cit == cobj.end() || !cit->value().is_object()) {
            return std::nullopt;
        }
        const boost::json::object& content = cit->value().as_object();
        const auto pit = content.find("parts");
        if (pit == content.end() || !pit->value().is_array()) {
            return std::nullopt;
        }
        const boost::json::array& parts = pit->value().as_array();
        std::string merged;
        for (const boost::json::value& pv : parts) {
            if (!pv.is_object()) {
                continue;
            }
            const boost::json::object& po = pv.as_object();
            const auto tit = po.find("text");
            if (tit == po.end() || !tit->value().is_string()) {
                continue;
            }
            merged.append(std::string(tit->value().as_string()));
        }
        if (merged.empty()) {
            return std::nullopt;
        }
        return merged;
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::string> BuildGeminiRequestBody(const boost::json::object& root_in,
                                                  std::string& error_out) {
    error_out.clear();
    const auto itm = root_in.find("messages");
    if (itm == root_in.end() || !itm->value().is_array()) {
        error_out = "Chat JSON must contain a \"messages\" array";
        return std::nullopt;
    }
    const boost::json::array& msgs = itm->value().as_array();
    if (msgs.empty()) {
        error_out = "Chat messages array is empty";
        return std::nullopt;
    }

    boost::json::array contents;
    for (const boost::json::value& mv : msgs) {
        if (!mv.is_object()) {
            error_out = "Each message must be a JSON object with \"role\" and \"text\"";
            return std::nullopt;
        }
        const boost::json::object& mo = mv.as_object();
        const auto ir = mo.find("role");
        const auto it = mo.find("text");
        if (ir == mo.end() || !ir->value().is_string() || it == mo.end() || !it->value().is_string()) {
            error_out = "Each message needs string fields \"role\" and \"text\"";
            return std::nullopt;
        }
        const std::string role = std::string(ir->value().as_string());
        if (role != "user" && role != "model") {
            error_out = R"(Message "role" must be "user" or "model")";
            return std::nullopt;
        }
        const std::string text = std::string(it->value().as_string());
        if (text.empty()) {
            error_out = "Message \"text\" must not be empty";
            return std::nullopt;
        }

        boost::json::object part;
        part["text"] = text;
        boost::json::array parts;
        parts.push_back(part);
        boost::json::object content;
        content["role"] = role;
        content["parts"] = parts;
        contents.push_back(content);
    }

    boost::json::object root;
    root["contents"] = contents;

    const auto isys = root_in.find("systemInstruction");
    if (isys != root_in.end() && isys->value().is_string()) {
        std::string sys = std::string(isys->value().as_string());
        TrimAsciiInPlace(sys);
        if (!sys.empty()) {
            boost::json::object sys_part;
            sys_part["text"] = sys;
            boost::json::array sys_parts;
            sys_parts.push_back(sys_part);
            boost::json::object system_instruction;
            system_instruction["parts"] = sys_parts;
            root["systemInstruction"] = system_instruction;
        }
    }

    std::string body = boost::json::serialize(root);
    if (body.size() > kMaxOutboundBodyBytes) {
        error_out = "Chat request body too large for API";
        return std::nullopt;
    }
    return body;
}

} // namespace

std::string GeminiChatFromRequestJson(const std::string& api_key_utf8,
                                      const std::string& model_id_utf8,
                                      const std::string& request_json_utf8,
                                      std::string& error_out) {
    error_out.clear();
    if (api_key_utf8.empty()) {
        error_out = "API key is empty";
        return {};
    }
    if (request_json_utf8.size() > kMaxInputJsonBytes) {
        error_out = "Chat request JSON too large";
        return {};
    }

    std::string trimmed = request_json_utf8;
    TrimAsciiInPlace(trimmed);
    if (trimmed.empty()) {
        error_out = "Empty chat request JSON";
        return {};
    }

    boost::json::value parsed;
    try {
        parsed = boost::json::parse(trimmed);
    } catch (const std::exception& e) {
        error_out = std::string("Invalid chat JSON: ") + e.what();
        return {};
    }
    if (!parsed.is_object()) {
        error_out = "Chat JSON root must be an object";
        return {};
    }

    std::string build_err;
    const std::optional<std::string> body =
        BuildGeminiRequestBody(parsed.as_object(), build_err);
    if (!body.has_value()) {
        error_out = build_err;
        return {};
    }

    std::string model = model_id_utf8;
    TrimAsciiInPlace(model);
    if (model.empty()) {
        model = kGeminiDefaultModelId;
    }
    if (!IsValidGeminiModelId(model)) {
        error_out = "Invalid Gemini model id";
        return {};
    }

    unsigned long http_status = 0;
    std::string raw_response;
    if (!HttpPostGemini(api_key_utf8, model, *body, http_status, raw_response, error_out)) {
        return {};
    }

    if (http_status != 200UL) {
        const auto api_err = ExtractGeminiApiErrorMessage(raw_response);
        if (api_err.has_value()) {
            error_out = *api_err;
        } else {
            error_out = "Gemini API HTTP " + std::to_string(http_status);
        }
        return {};
    }

    const auto text_opt = ExtractCandidateTextAllTextParts(raw_response);
    if (!text_opt.has_value()) {
        const auto block = ExtractPromptBlockMessage(raw_response);
        if (block.has_value()) {
            error_out = "Gemini blocked request: " + *block;
        } else {
            error_out = "Gemini response has no extractable text (empty candidates)";
        }
        return {};
    }

    return *text_opt;
}

std::string GeminiSupportedModelsCatalogJson() {
    boost::json::array models;
    auto add = [&models](const char* id, const char* name, const char* notes_utf8) {
        boost::json::object o;
        o["id"] = id;
        o["name"] = name;
        o["notes"] = std::string(notes_utf8);
        models.push_back(o);
    };
    add("gemini-2.5-flash", "Gemini 2.5 Flash",
        u8"Быстрая модель; хороший выбор для чата по умолчанию.");
    add("gemini-2.5-pro", "Gemini 2.5 Pro", u8"Выше качество, ниже скорость.");
    add("gemini-2.5-flash-lite", "Gemini 2.5 Flash-Lite", u8"Облегчённый вариант.");

    boost::json::object root;
    root["defaultModelId"] = std::string(kGeminiDefaultModelId);
    root["propertyHint"] = std::string(
        u8"В свойство МодельGemini подставляйте поле id из массива models.");
    root["models"] = models;
    return boost::json::serialize(root);
}
