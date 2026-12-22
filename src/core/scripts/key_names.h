// [core] Key names as PC mod scripts write them (DirectInput's: "LCONTROL", "NUMPAD1", "F5", also the older "VK_..." ones) to the
// platform's key codes (platform/key_codes.h). 0: not a key we know.
#pragma once

#include "platform/key_codes.h"

#include <cctype>
#include <cstdlib>
#include <string>

namespace core::scripts
{
    inline int dinputKey(std::string name)
    {
        using namespace platform;
        for (char &c : name)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (name.compare(0, 4, "DIK_") == 0)
            name = name.substr(4);
        else if (name.compare(0, 3, "VK_") == 0)
        {
            name = name.substr(3);
            if (name == "CONTROL" || name == "LCONTROL")
                return KEY_LEFT_CONTROL;
            if (name == "SHIFT" || name == "LSHIFT")
                return KEY_LEFT_SHIFT;
            if (name == "MENU" || name == "LMENU")
                return KEY_LEFT_ALT;
            if (name == "PRIOR")
                return KEY_PAGE_UP;
            if (name == "NEXT")
                return KEY_PAGE_DOWN;
        }
        if (name.size() == 1 && name[0] >= 'A' && name[0] <= 'Z')
            return KEY_A + (name[0] - 'A');
        if (name.size() == 1 && name[0] >= '0' && name[0] <= '9')
            return KEY_ZERO + (name[0] - '0');
        if (name.size() >= 2 && name[0] == 'F' && std::isdigit(static_cast<unsigned char>(name[1])))
        {
            const int n = std::atoi(name.c_str() + 1);
            return n >= 1 && n <= 12 ? KEY_F1 + n - 1 : 0;
        }
        if (name.size() == 7 && name.compare(0, 6, "NUMPAD") == 0 && std::isdigit(static_cast<unsigned char>(name[6])))
            return KEY_KP_0 + (name[6] - '0');
        struct Named
        {
            const char *name;
            int key;
        };
        static const Named kNames[] = {
            {"ESCAPE", KEY_ESCAPE}, {"MINUS", KEY_MINUS}, {"EQUALS", KEY_EQUAL}, {"BACK", KEY_BACKSPACE}, {"BACKSPACE", KEY_BACKSPACE},
            {"TAB", KEY_TAB}, {"LBRACKET", KEY_LEFT_BRACKET}, {"RBRACKET", KEY_RIGHT_BRACKET}, {"RETURN", KEY_ENTER}, {"ENTER", KEY_ENTER},
            {"LCONTROL", KEY_LEFT_CONTROL}, {"RCONTROL", KEY_RIGHT_CONTROL}, {"SEMICOLON", KEY_SEMICOLON}, {"APOSTROPHE", KEY_APOSTROPHE},
            {"GRAVE", KEY_GRAVE}, {"LSHIFT", KEY_LEFT_SHIFT}, {"RSHIFT", KEY_RIGHT_SHIFT}, {"BACKSLASH", KEY_BACKSLASH}, {"COMMA", KEY_COMMA},
            {"PERIOD", KEY_PERIOD}, {"SLASH", KEY_SLASH}, {"MULTIPLY", KEY_KP_MULTIPLY}, {"LMENU", KEY_LEFT_ALT}, {"RMENU", KEY_RIGHT_ALT},
            {"LALT", KEY_LEFT_ALT}, {"RALT", KEY_RIGHT_ALT}, {"SPACE", KEY_SPACE}, {"CAPITAL", KEY_CAPS_LOCK}, {"SUBTRACT", KEY_KP_SUBTRACT},
            {"ADD", KEY_KP_ADD}, {"DECIMAL", KEY_KP_DECIMAL}, {"DIVIDE", KEY_KP_DIVIDE}, {"NUMPADENTER", KEY_KP_ENTER}, {"HOME", KEY_HOME},
            {"UP", KEY_UP}, {"UPARROW", KEY_UP}, {"PRIOR", KEY_PAGE_UP}, {"PGUP", KEY_PAGE_UP}, {"LEFT", KEY_LEFT}, {"LEFTARROW", KEY_LEFT},
            {"RIGHT", KEY_RIGHT}, {"RIGHTARROW", KEY_RIGHT}, {"END", KEY_END}, {"DOWN", KEY_DOWN}, {"DOWNARROW", KEY_DOWN},
            {"NEXT", KEY_PAGE_DOWN}, {"PGDN", KEY_PAGE_DOWN}, {"INSERT", KEY_INSERT}, {"DELETE", KEY_DELETE}, {"CONTROL", KEY_LEFT_CONTROL},
            {"SHIFT", KEY_LEFT_SHIFT}, {"MENU", KEY_LEFT_ALT}, {"LBUTTON", KEY_MOUSE_LEFT}, {"RBUTTON", KEY_MOUSE_RIGHT},
            {"MBUTTON", KEY_MOUSE_MIDDLE}};
        for (const Named &n : kNames)
            if (name == n.name)
                return n.key;
        return 0;
    }
}
