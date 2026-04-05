#ifndef CHAT_ADDIN_H
#define CHAT_ADDIN_H

#include <memory>
#include <string>

#include "Component.h"

/// Внешняя компонента 1С: многоходовый чат с Gemini.
/// Класс: AIChat. Ключ: КлючAPIAIStudio; модель: МодельGemini.
class ChatAddIn : public Component {
public:
    ChatAddIn();

    /// JSON UTF-8: messages[{role,text}], опционально systemInstruction.
    variant_t SendChatJson(variant_t& request_json_utf8);

    variant_t GetSupportedGeminiModels();

protected:
    std::string extensionName() override;

private:
    std::shared_ptr<variant_t> last_error_code_storage_;
    std::shared_ptr<variant_t> last_error_text_storage_;
    std::shared_ptr<variant_t> ai_studio_api_key_storage_;
    std::shared_ptr<variant_t> gemini_model_storage_;
};

#endif
