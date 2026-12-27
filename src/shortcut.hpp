#pragma once
#include <windows.h>
#include <string>

namespace lens {
enum class Indicator { Off, Left, Right };

// Persist virtual keys and user modifiers only. MOD_NOREPEAT belongs to the
// registration, and key names depend on the language of the current panel.
struct Shortcut {
    unsigned key='E', mods=MOD_CONTROL|MOD_ALT;
    bool operator==(const Shortcut&) const = default;

    constexpr bool valid() const {
        constexpr unsigned allowed=MOD_CONTROL|MOD_ALT|MOD_SHIFT;
        if (mods & ~allowed) return false;
        // F12 is reserved for the debugger. Do not mask shell shortcuts or
        // the emergency stop, lock, fullscreen, freeze and pass controls.
        if (key==VK_F12) return false;
        if ((mods&MOD_ALT) && (key==VK_F4 || key==VK_TAB || key==VK_SPACE || key==VK_RETURN))
            return false;
        if ((mods&(MOD_CONTROL|MOD_ALT))==(MOD_CONTROL|MOD_ALT) && key==VK_DELETE) return false;
        if (mods==(MOD_CONTROL|MOD_ALT) && (key=='X' || key=='L' || key=='F' || key=='C' ||
                                            key==VK_PRIOR || key==VK_NEXT)) return false;
        return alphanumeric() || function() || numpad() || namedKey(true)!=nullptr;
    }

    std::string label(bool english=true) const {
        if (!valid()) return "-";
        std::string text;
        if (mods&MOD_CONTROL) text+="Ctrl + ";
        if (mods&MOD_ALT) text+="Alt + ";
        if (mods&MOD_SHIFT) text+=english ? "Shift + " : "Maj + ";
        if (alphanumeric()) return text+char(key);
        if (function()) return text+"F"+std::to_string(key-VK_F1+1);
        if (numpad()) return text+"Num "+std::to_string(key-VK_NUMPAD0);
        return text+namedKey(english);
    }

private:
    constexpr bool alphanumeric() const { return (key>='A' && key<='Z') || (key>='0' && key<='9'); }
    constexpr bool function() const { return key>=VK_F1 && key<=VK_F24; }
    constexpr bool numpad() const { return key>=VK_NUMPAD0 && key<=VK_NUMPAD9; }
    constexpr const char* namedKey(bool english) const {
        switch (key) {
        case VK_INSERT:   return "Ins";
        case VK_DELETE:   return english ? "Del" : "Suppr";
        case VK_HOME:     return english ? "Home" : "Début";
        case VK_END:      return english ? "End" : "Fin";
        case VK_PRIOR:    return "PgUp";
        case VK_NEXT:     return "PgDn";
        case VK_LEFT:     return english ? "Left" : "Gauche";
        case VK_RIGHT:    return english ? "Right" : "Droite";
        case VK_UP:       return english ? "Up" : "Haut";
        case VK_DOWN:     return english ? "Down" : "Bas";
        case VK_BACK:     return english ? "Backspace" : "Retour";
        case VK_SPACE:    return english ? "Space" : "Espace";
        case VK_RETURN:   return english ? "Enter" : "Entrée";
        case VK_TAB:      return "Tab";
        case VK_PAUSE:    return "Pause";
        case VK_MULTIPLY: return "Num *";
        case VK_DIVIDE:   return "Num /";
        case VK_ADD:      return "Num +";
        case VK_SUBTRACT: return "Num -";
        case VK_DECIMAL:  return english ? "Num ." : "Num ,";
        default:          return nullptr;
        }
    }
};
} // namespace lens
