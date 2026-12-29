// Included by launcher.mm. (test) LARECOMP_LAUNCHER_SCRIPT drives the start screen the way a player does, with keys, and
// takes pictures on the way; steps separated by ';', one after the other:
//   page <n>|play     Settings on tab n (0 Video)        focus <text>   the cursor on the row whose label starts so
//   key <name>        down up left right enter esc       wait <ms>
//   pad <button> <ms> a controller's button (dpdown, a, rightshoulder...: SDL's names) held that long, as a real one's
//                     goes: ImGui moves differently for a controller than for "key". Each move of the cursor is logged
//                     as "[nav]" then
//   top <n>           the start screen's own page (0 Play)  stick <x>/<y>  the right stick there, 0/0 lets go; "click" presses it
//   aim <x>/<y>       the pointer there
//   hold <name> <ms>  the key held down                  where          logs the row with the cursor
//   shot <file.png>   the window                         play           what PLAY does            exit
//   until <what>      the HD texture pack (launcher_hdpack.h): make, idle, or a percent reached while it is made
// e.g. "page 0;wait 500;focus Make the HD;key enter;wait 300;shot build/ask.png;exit"
#include <sstream>
static std::string g_script_shot;  // (this frame's picture)
static bool g_script_exit, g_script_play;
static SDL_Joystick *g_script_pad;  // (a virtual controller of SDL's: only for scripts with a "pad" step)
static void script_pad_init(void) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD, d.name = "Script controller";
    d.vendor_id = 1, d.product_id = 1;  // (SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0x0001/0x0001 leaves the real ones out)
    d.naxes = SDL_GAMEPAD_AXIS_COUNT, d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
    g_script_pad = id ? SDL_OpenJoystick(id) : NULL;
    if (!g_script_pad) rt_launcher_log("[script] no virtual controller: %s\n", SDL_GetError());
}
static void script_nav_log(void) {
    static ImGuiID last;
    static int last_row = -2;
    const ImGuiContext &g = *ImGui::GetCurrentContext();
    const int row = opt_focused_row();
    if (g.NavId == last && row == last_row) return;
    last = g.NavId, last_row = row;
    rt_launcher_log("[nav] row %d of %d \"%s\" id %08x in %s\n", row, opt_row_count(), opt_row_label(row), g.NavId,
                    g.NavWindow ? g.NavWindow->Name : "-");
}
static void script_frame(void) {
    static std::vector<std::string> steps;
    static size_t at;
    static uint64_t since;
    static ImGuiKey down = ImGuiKey_None;
    static bool init;
    if (!init) {
        init = true;
        std::stringstream in(getenv("LARECOMP_LAUNCHER_SCRIPT") ? getenv("LARECOMP_LAUNCHER_SCRIPT") : "");
        for (std::string s; std::getline(in, s, ';');) steps.push_back(s);
        for (const std::string &s : steps) if (!s.compare(0, 4, "pad ")) { script_pad_init(); break; }
        since = plat_now_ns();
    }
    static uint64_t held;  // (ms: hold)
    if (down != ImGuiKey_None && plat_now_ns() - since < held * 1000000) return;
    if (g_script_pad) script_nav_log();
    static int pad_button = -1;  // (held down, until then)
    static uint64_t pad_until;
    if (pad_button >= 0) {
        if (plat_now_ns() < pad_until) return;
        SDL_SetJoystickVirtualButton(g_script_pad, pad_button, false);
        pad_button = -1, since = plat_now_ns();
        return;
    }
    if (down != ImGuiKey_None) { ImGui::GetIO().AddKeyEvent(down, false), down = ImGuiKey_None; held = 0; return; }
    if (at >= steps.size()) return;
    const std::string &s = steps[at];
    const size_t sp = s.find(' ');
    const std::string cmd = s.substr(0, sp), arg = sp == std::string::npos ? "" : s.substr(sp + 1);
    if (cmd == "wait") { if (plat_now_ns() - since < strtoull(arg.c_str(), NULL, 10) * 1000000ull) return; }
    else if (cmd == "until") {
        const int now = g_hdp_now;
        if (arg == "make" ? now != HDP_MAKE : arg == "idle" ? now != HDP_IDLE : now != HDP_IDLE && !(now == HDP_MAKE && hdp_status().pct >= atoi(arg.c_str()))) return;
    } else if (s == "page play") g_tab = TAB_PLAY;
    else if (cmd == "top") g_tab = atoi(arg.c_str());
    else if (cmd == "aim") {
        int x = 0, y = 0;
        if (sscanf(arg.c_str(), "%d/%d", &x, &y) == 2) SDL_WarpMouseInWindow(SDL_GetKeyboardFocus(), (float)x, (float)y);
    } else if (cmd == "stick" || cmd == "click") {  // (real events, pointer and all)
        SDL_Event e = {};
        int v[2] = {0, 0};
        if (cmd == "click") {
            for (int down = 1; down >= 0; down--)
                e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP, e.gbutton.button = SDL_GAMEPAD_BUTTON_RIGHT_STICK, e.gbutton.down = down, SDL_PushEvent(&e);
        } else if (sscanf(arg.c_str(), "%d/%d", &v[0], &v[1]) == 2)
            for (int i = 0; i < 2; i++)
                e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION, e.gaxis.axis = i ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_RIGHTX, e.gaxis.value = v[i], SDL_PushEvent(&e);
    } else if (cmd == "page") g_tab = TAB_SETTINGS, menu_tabs_focus(true), g_tab_request_ext = atoi(arg.c_str());
    else if (cmd == "focus") {
        int row = -1;
        for (int i = 0; i < opt_row_count() && row < 0; i++)
            if (!strncasecmp(opt_row_label(i), arg.c_str(), arg.size())) row = i;
        rt_launcher_log("[script] %s: row %d\n", s.c_str(), row);
        if (row >= 0) opt_focus_row(row);
    } else if (cmd == "where") {
        const ImGuiContext &g = *ImGui::GetCurrentContext();
        rt_launcher_log("[script] mouse %.0f %.0f; page %d, row %d of %d \"%s\", cursor %s in %s\n", ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y, g_tab, opt_focused_row(), opt_row_count(), opt_row_label(opt_focused_row()),
                        g.NavCursorVisible ? "shown" : "hidden", g.NavWindow ? g.NavWindow->Name : "-");
    } else if (cmd == "key" || cmd == "hold") {
        const size_t sp2 = arg.find(' ');
        if (sp2 != std::string::npos) held = strtoull(arg.c_str() + sp2, NULL, 10);
        const std::string name = arg.substr(0, sp2);
        static const struct { const char *name; ImGuiKey key; } keys[] = {
            {"down", ImGuiKey_DownArrow}, {"up", ImGuiKey_UpArrow}, {"left", ImGuiKey_LeftArrow}, {"right", ImGuiKey_RightArrow},
            {"enter", ImGuiKey_Enter}, {"esc", ImGuiKey_Escape}};
        for (auto &k : keys) if (name == k.name) ImGui::GetIO().AddKeyEvent(down = k.key, true);
    } else if (cmd == "pad") {
        char button[32] = "";
        int ms = 50;
        sscanf(arg.c_str(), "%31s %d", button, &ms);
        const int b = SDL_GetGamepadButtonFromString(button);
        rt_launcher_log("[script] %s%s\n", s.c_str(), b < 0 ? ": no such button" : "");
        if (g_script_pad && b >= 0) {
            SDL_SetJoystickVirtualButton(g_script_pad, pad_button = b, true);
            pad_until = plat_now_ns() + (uint64_t)ms * 1000000;
        }
    } else if (cmd == "shot") g_script_shot = arg;
    else if (cmd == "play") g_script_play = true;
    else if (cmd == "exit") g_script_exit = true;
    at++;
    since = plat_now_ns();
}
