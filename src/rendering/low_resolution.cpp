// Far Cry 4 can draw its 3D scene at a lower resolution and enlarge it before the
// interface is drawn. The game calls this "SubResolution". It was made for consoles; the
// PC version still contains the code but offers no way to switch it on. We switch it on by
// writing three numbers into the game's own settings in memory.
#include "low_resolution.h"
#include "log.h"

#include <stddef.h>
#include "game/addresses.hpp"

// The part of the game's video settings that we know.
struct GameVideoSettings
{
    BYTE unknown_1[0x20];
    int window_width;
    int window_height;
    BYTE unknown_2[0x38];
    int sub_resolution_enabled;
    int sub_resolution_width;
    int sub_resolution_height;
};
static_assert(offsetof(GameVideoSettings, window_width) == 0x20, "must match the game");
static_assert(offsetof(GameVideoSettings, sub_resolution_enabled) == 0x60, "must match the game");

static GameVideoSettings** game_settings;  // where the game keeps the address of its settings
static bool searched;

static void find_game_settings()
{
    if (searched) return;
    searched = true;
    game_settings = reinterpret_cast<GameVideoSettings**>(game::addresses().videoSettings);
    if (game_settings) log_line("lower resolution: found the game's setting");
    else log_line("lower resolution: not found in this version of the game");
}

bool low_resolution_is_possible()
{
    find_game_settings();
    return game_settings != nullptr;
}

void low_resolution_set(Size render_size, Size window_size)
{
    static bool switched_on_by_us = false;

    find_game_settings();
    if (!game_settings || !*game_settings) return;
    GameVideoSettings& game = **game_settings;

    if (render_size.is_empty())
    {
        if (switched_on_by_us) game.sub_resolution_enabled = 0;
        switched_on_by_us = false;
        return;
    }

    // A safety check: if we look at the right memory, it contains the size of the window.
    if (game.window_width != (int)window_size.width || game.window_height != (int)window_size.height)
    {
        static int times_logged = 0;
        if (times_logged++ < 3)
            log_line("lower resolution: the game's setting says %dx%d, the picture is %ux%u",
                     game.window_width, game.window_height, window_size.width, window_size.height);

        // The game is changing its resolution. Our old numbers would leave a small picture in the corner.
        if (switched_on_by_us) game.sub_resolution_enabled = 0;
        switched_on_by_us = false;
        return;
    }

    game.sub_resolution_width = render_size.width;
    game.sub_resolution_height = render_size.height;
    game.sub_resolution_enabled = 1;
    switched_on_by_us = true;
}

