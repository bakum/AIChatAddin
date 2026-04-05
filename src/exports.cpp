/*
 *  Modern Native AddIn
 *  Copyright (C) 2018  Infactum
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU Affero General Public License as
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 */

#include <string>

#include <ComponentBase.h>
#include <types.h>

#include "ChatAddIn.h"

#ifdef _WINDOWS
#pragma warning(disable : 4311 4302)
#endif

#if defined(__GNUC__) && !defined(_WIN32)
#define AI_CHAT_ADDIN_C_EXPORT __attribute__((visibility("default")))
#else
#define AI_CHAT_ADDIN_C_EXPORT
#endif

extern "C" {

AI_CHAT_ADDIN_C_EXPORT const WCHAR_T* GetClassNames() {
    static char16_t cls_names[] = u"AIChat";
    return reinterpret_cast<WCHAR_T*>(cls_names);
}

AI_CHAT_ADDIN_C_EXPORT long GetClassObject(const WCHAR_T* clsName, IComponentBase** pInterface) {
    if (!*pInterface) {
        const auto cls_name = std::u16string(reinterpret_cast<const char16_t*>(clsName));
        if (cls_name == u"AIChat") {
            *pInterface = new ChatAddIn();
        }
        return (long)*pInterface;
    }
    return 0;
}

AI_CHAT_ADDIN_C_EXPORT long DestroyObject(IComponentBase** pInterface) {
    if (!*pInterface) {
        return -1;
    }
    delete *pInterface;
    *pInterface = nullptr;
    return 0;
}

AI_CHAT_ADDIN_C_EXPORT AppCapabilities SetPlatformCapabilities(const AppCapabilities capabilities) {
    (void)capabilities;
    return eAppCapabilitiesLast;
}

} // extern "C"
