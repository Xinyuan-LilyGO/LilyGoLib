/**
 * @file      LilyGoKeyboardConfig.h
 * @brief     Defines keyboard layout, modifier, and repeat timing structures.
 * @author    Lewis He (lewishe@outlook.com)
 * @license   MIT
 * @copyright Copyright (c) 2026  ShenZhen XinYuan Electronic Technology Co., Ltd
 * @date      2026-06-15
 *
 */
#pragma once
#include <stdint.h>

/**
 * Keyboard character layout selected by the host application.
 */
enum class KeyboardLayoutType : uint8_t {
    QWERTY = 0,
    AZERTY = 1,
};

/**
 * @brief Device-independent modifier key identifiers.
 */
enum class ModifierKey : uint8_t {
    NONE = 0,       /**< No modifier key. */
    SYMBOL,         /**< Symbol layer key. */
    ALT,            /**< Alt modifier key. */
    CAPS,           /**< Caps lock key. */
    CAPS_B,         /**< Caps lock + B combo key. */
    FN,             /**< Function layer key. */
    CTRL,           /**< Control modifier key. */
    SHIFT,          /**< Shift modifier key. */
    MAX_MODIFIERS   /**< Number of modifier identifiers. */
};

/**
 * @brief Optional physical-key value with an unconfigured default.
 *
 * This wrapper keeps ModifierKeyConfig aggregate initialization compatible
 * with the original nine-field form on C++11 toolchains.  Omitted extension
 * fields construct as 0xFF, while an explicitly supplied value (including
 * zero) is preserved.
 */
struct ModifierKeyValue {
    uint8_t value;

    constexpr ModifierKeyValue() : value(0xFF) {}
    constexpr ModifierKeyValue(uint8_t key) : value(key) {}

    constexpr operator uint8_t() const { return value; }

    ModifierKeyValue &operator=(uint8_t key)
    {
        value = key;
        return *this;
    }
};

/**
 * @brief Physical keyboard matrix and keymap configuration.
 */
struct KeyboardLayoutConfig {
    uint8_t kb_rows;                /**< Number of keyboard matrix rows. */
    uint8_t kb_cols;                /**< Number of keyboard matrix columns. */
    const char *current_keymap;     /**< Base keymap table. */
    const char *current_symbol_map; /**< Symbol-layer keymap table. */
    bool has_symbol_key;            /**< true when the layout has a dedicated symbol key. */
    bool space_as_symbol_key;       /**< true when Space acts as a temporary symbol-layer prefix. */
    const char *azerty_keymap;      /**< Optional AZERTY base keymap table. */
    const char *azerty_symbol_map;  /**< Optional AZERTY symbol-layer keymap table. */
};

/**
 * @brief Maps modifier identifiers to physical or logical key values.
 */
struct ModifierKeyConfig {
    uint8_t symbol_key_value;    /**< Key value for ModifierKey::SYMBOL. */
    uint8_t alt_key_value;       /**< Key value for ModifierKey::ALT. */
    uint8_t caps_key_value;      /**< Key value for ModifierKey::CAPS. */
    uint8_t caps_b_key_value;    /**< Key value for ModifierKey::CAPS_B. */
    uint8_t fn_key_value;        /**< Key value for ModifierKey::FN. */
    uint8_t ctrl_key_value;      /**< Key value for ModifierKey::CTRL. */
    uint8_t shift_key_value;     /**< Key value for ModifierKey::SHIFT. */
    uint8_t backspace_value;     /**< Key value used for Backspace. */
    uint8_t speaker_key_value;   /**< Key value used for the speaker key, or 0xFF when absent. */
    ModifierKeyValue azerty_backspace_value; /**< Alternate Backspace key used by AZERTY, or 0xFF. */
    ModifierKeyValue azerty_speaker_key_value; /**< Alternate Speaker key used by AZERTY, or 0xFF. */
    ModifierKeyValue microphone_key_value; /**< Key value used for the microphone key, or 0xFF. */

    /** Resolve AZERTY Backspace, falling back to the original mapping. */
    constexpr bool isBackspaceKey(KeyboardLayoutType layout, uint8_t key) const
    {
        return layout == KeyboardLayoutType::AZERTY && azerty_backspace_value != 0xFF ?
               key == azerty_backspace_value : key == backspace_value;
    }

    /** Resolve the speaker key for the active layout without shadowing Backspace. */
    constexpr bool isSpeakerKey(KeyboardLayoutType layout, uint8_t key) const
    {
        return layout == KeyboardLayoutType::AZERTY ?
               (isBackspaceKey(layout, key) ? false :
                (azerty_speaker_key_value != 0xFF ?
                 key == azerty_speaker_key_value :
                 speaker_key_value != 0xFF && key == speaker_key_value)) :
               speaker_key_value != 0xFF && key == speaker_key_value;
    }

    /** Return true when the configured microphone key matches. */
    constexpr bool isMicrophoneKey(uint8_t key) const
    {
        return microphone_key_value != 0xFF && key == microphone_key_value;
    }
};

/**
 * @brief Complete keyboard configuration passed to LilyGoKeyboard.
 */
struct LilyGoKeyboardConfig {
    KeyboardLayoutConfig layout;  /**< Physical layout and keymaps. */
    ModifierKeyConfig modifiers;  /**< Modifier key mapping. */
};

/**
 * @brief Key repeat timing configuration.
 */
struct KeyRepeatConfig {
    uint32_t initialDelay;   /**< Delay before repeat starts, in milliseconds. */
    uint32_t repeatInterval; /**< Interval between repeat events, in milliseconds. */
};
