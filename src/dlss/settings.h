#pragma once

enum class Mode { Off, DLAA, DLSS };

struct DlssSettings {
    int method = 0;
    int frame_method = 0;
    Mode mode = Mode::Off;
    int quality = 0;
    int generated_frames = 0;
    int sharpness = 5;
    int model = 11;
    bool sharper_textures = true;
};

extern DlssSettings settings;
const wchar_t* settings_folder();
