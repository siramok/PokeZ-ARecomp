// The rows of F1 > Display and Graphics that stand for several settings (part of menu.mm): Resolution, Upscaling with
// its Quality, Render scale, View distance and the graphics preset. They write the settings that were there before - larecomp.ini keeps
// its keys and their meaning -, so a value from it that no row has is shown as Custom, or as the nearest.

// The picture's shape and its size on this display: the largest box of that shape in the window
static double video_native(double *w, double *h) {
    double iw = 0, ih = 0;
    output_scale_size(&iw, &ih);
    const double shape = iw > 0 && ih > 0 ? iw / ih : 16.0 / 9;
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    *w = fmin((double)d.x, d.y * shape), *h = *w / shape;
    return shape;
}

#ifndef __APPLE__
// The 3D world is drawn smaller and rebuilt: Resolution is the size it is rebuilt at (out_mode). In game by what runs, as
// output_scale.c picks between the two settings: an upscaler that didn't start leaves res_mode in charge.
static bool upscaling_on(bool in_game) {
    if (in_game) return vk_taa_upscaling();
    return g_settings.upscaler == UPSCALE_DLSS ||
           (g_settings.taa != TAA_GAME && g_settings.taa != TAA_DLAA && g_settings.up_dynamic) ||
           (g_settings.taa != TAA_GAME && g_settings.taa != TAA_DLAA && (g_settings.taa == TAA_XESS ? g_settings.xess_render : g_settings.taa_render) < 100);
}
#else
static bool upscaling_on(bool) { return false; }
#endif

// Render scale's percent as shown: an older file's N x the Switch's picture against Native
static int render_pct_now(int mode) {
    if (!(mode >= 1 && mode <= 8) && mode != RES_X15) return settings_render_pct(mode);
    int w = 0, h = 0;
    const double nh = settings_native(&w, &h) ? h : 1080;
    // (output_scale.c: N times 720 lines in handheld mode, else 1080; 1x is 720 on a GPU in the processor; 3x, 4x: 200% at most)
    const double k = mode == RES_X15 ? 1.5 : mode, lines = output_scale_handheld() || (mode == 1 && g_gpu_integrated) ? 720 : 1080;
    return (int)lround((mode >= 3 && mode != RES_X15 ? fmin(k * lines, 2 * nh) : k * lines) * 100 / nh);
}

// The least Dynamic may go down to (output_scale.c output_scale_lowest): under Resolution, or under Upscaling quality (up).
// dlss: that runs, and takes no less than its own least
static void row_lowest(bool in_game, bool up, bool dlss) {
    static const int pct[] = {0, 33, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95, 100};
    enum { N = sizeof pct / sizeof *pct };
    char lb[N][32];
    const char *names[N];
    double w = 0, h = 0;
    output_scale_size(&w, &h);
    int cur = 0;
    for (int i = 0; i < N; i++) {
        if (i) snprintf(lb[i], sizeof lb[i], "%d%%", pct[i]);
        else if (in_game && h > 0) snprintf(lb[i], sizeof lb[i], "Auto (%.0f%%)", output_scale_lowest(h, up, 0) * 100);
        else snprintf(lb[i], sizeof lb[i], "Auto");
        names[i] = lb[i];
        if (i && abs(pct[i] - g_settings.dyn_lowest) < abs(pct[cur] - g_settings.dyn_lowest)) cur = i;
    }
    if (opt_choice(TR("Lowest resolution", "Resolução mínima"), &cur, names, N, 0,
                   up ? TR("How small Dynamic may draw the 3D world when your graphics card can't keep up, in percent of the "
                           "Resolution's width and height. Higher stays sharper, lower holds the frame rate in heavier places. "
                           "50% is what Performance draws. Auto chooses for your display.\nCPU: none. GPU: high.",
                           "O quão pequeno o Dinâmico pode desenhar o mundo 3D quando a sua placa de vídeo não dá conta, em "
                           "porcentagem da largura e da altura da Resolução. Mais alto fica mais nítido, mais baixo segura a "
                           "taxa de quadros em lugares mais pesados. 50% é o que o Desempenho desenha. Auto escolhe para a sua "
                           "tela.\nCPU: nenhum. GPU: alto.")
                      : TR("How far Dynamic may lower the resolution when your graphics card can't keep up, in percent of the "
                           "Resolution's width and height. Higher stays sharper, lower holds the frame rate in heavier places. "
                           "Auto chooses for your display.\nCPU: none. GPU: high.",
                           "Até onde a Dinâmica pode baixar a resolução quando a sua placa de vídeo não dá conta, em porcentagem "
                           "da largura e da altura da Resolução. Mais alto fica mais nítido, mais baixo segura a taxa de quadros "
                           "em lugares mais pesados. Auto escolhe para a sua tela.\nCPU: nenhum. GPU: alto."), false))
        g_settings.dyn_lowest = pct[cur];
    if (up && dlss && in_game && g_settings.dyn_lowest && g_settings.dyn_lowest / 100.0 < vk_dlaa_least_share() - 0.005) {
        static char note[200];
        snprintf(note, sizeof note, TR("DLSS takes no less than %.0f%% while the resolution changes, so it stops there.",
                                       "O DLSS não aceita menos de %.0f%% enquanto a resolução muda, então ele para aí."), vk_dlaa_least_share() * 100);
        opt_note(note);
    }
}

// Resolution: Native and the smaller sizes of this shape that the display reports (settings.c). While upscaling, Output
// resolution too: what it rebuilds the picture at, above the display's size as well
static void row_resolution(bool in_game, bool la) {
    (void)la;
    int nw = 0, nh = 0, sizes[62][2], n = 0;
    const bool known = settings_native(&nw, &nh);
    if (known) n = settings_res_sizes(nw, nh, sizes, 62);
    double ww, wh;
    const double shape = video_native(&ww, &wh);
    char lb[63][64];
    const char *names[63];
    int cur = 0;
    // (the start screen's window isn't the game's)
    if (in_game) snprintf(lb[0], sizeof lb[0], "%s (%.0f x %.0f)", TR("Native", "Nativa"), ww, wh);
    else if (known) snprintf(lb[0], sizeof lb[0], "%s (%d x %d)", TR("Native", "Nativa"), nw, nh);
    else snprintf(lb[0], sizeof lb[0], "%s", TR("Native", "Nativa"));
    names[0] = lb[0];
    for (int i = 0; i < n; i++) {
        snprintf(lb[i + 1], sizeof lb[0], "%d x %d", sizes[i][0], sizes[i][1]);
        names[i + 1] = lb[i + 1];
        if (sizes[i][0] == g_settings.res_w && sizes[i][1] == g_settings.res_h) cur = i + 1;
    }
    if (opt_choice(TR("Resolution", "Resolução"), &cur, names, n + 1, 0,
                   TR("The size the game is drawn at. Native is your display's own, and the sharpest. The others are smaller "
                      "sizes your display reports, enlarged by the Scaling filter: faster and blurrier. Your display's mode "
                      "isn't changed.\nCPU: none. GPU: high.",
                      "O tamanho em que o jogo é desenhado. Nativa é a da sua tela, e a mais nítida. Os outros são tamanhos "
                      "menores que a sua tela informa, ampliados pelo Filtro de ampliação: mais rápidos e mais borrados. O "
                      "modo da sua tela não muda.\nCPU: nenhum. GPU: alto."), false)) {
        if (g_settings.res_mode != RES_DYNAMIC) settings_render_set(render_pct_now(g_settings.res_mode));
        g_settings.res_auto = false;
        g_settings.res_w = cur ? sizes[cur - 1][0] : 0, g_settings.res_h = cur ? sizes[cur - 1][1] : 0;
        if (upscaling_on(in_game)) g_settings.out_mode = RES_MATCH;  // (else Output resolution would go on over it)
    }
    if (g_settings.res_w && !cur) {
        static char note[200];
        snprintf(note, sizeof note, TR("This display or shape has no %d x %d: Native for now, your choice is kept.",
                                       "Esta tela ou formato não tem %d x %d: Nativa por enquanto, sua escolha fica guardada."),
                 g_settings.res_w, g_settings.res_h);
        opt_note(note);
    }
    if (!upscaling_on(in_game)) return;
    static const int out[] = {RES_MATCH, 1, RES_X15, 2, 3, 4};  // (settings.h out_mode)
    static const char *const fixed[] = {"", "1x", "1.5x", "2x", "3x", "4x"};
    const bool hand = output_scale_handheld();
    char ob[6][64];
    const char *os[6];
    int o = 0;
    for (int i = 0; i < 6; i++) {
        const int m = out[i];
        if (m == g_settings.out_mode) o = i;
        const double k = m == RES_X15 ? 1.5 : m, lines = hand ? 720 : 1080;
        if (!i) snprintf(ob[i], sizeof ob[i], "%s", TR("As Resolution", "Como a Resolução"));
        else if (!in_game) snprintf(ob[i], sizeof ob[i], "%s", fixed[i]);  // (handheld or not and the shape: only known in the game)
        else snprintf(ob[i], sizeof ob[i], "%.0f x %.0f", lines * k * shape, lines * k);
        os[i] = ob[i];
    }
    if (opt_choice(TR("Output resolution", "Resolução de saída"), &o, os, 6, 0,
                   TR("The size Upscaling rebuilds the picture at. Usually as Resolution. Sizes above your display's give "
                      "smoother edges but cost much more.",
                      "O tamanho em que o Upscaling reconstrói a imagem. Normalmente como a Resolução. Tamanhos acima do da "
                      "sua tela deixam as bordas mais lisas, mas custam bem mais."), false))
        g_settings.out_mode = out[o];
}

// Render scale: the game drawn smaller or larger than Resolution. Upscaling has its own quality in its place
static void row_render_scale(bool in_game, bool la) {
    (void)la;
    if (upscaling_on(in_game)) return;
    static const int steps[] = {50, 60, 67, 75, 90, 100, 125, 150, 175, 200};
    enum { NS = sizeof steps / sizeof *steps, N = NS + 2 };
    const bool dynamic = g_settings.res_mode == RES_DYNAMIC;
    const int now = dynamic ? 100 : render_pct_now(g_settings.res_mode);
    const bool own = g_default_res_mode != RES_MATCH;  // (a Deck on a bigger screen: its preset's)
    const int dpct = render_pct_now(g_default_res_mode);
    // (a percentage no step has - 25 from before, an older file's N x - is listed while it is the one set)
    int pct[N], n = 0;
    bool had = false;
    for (int i = 0; i < NS; i++) {
        if (!had && now <= steps[i]) { had = true; if (now < steps[i]) pct[n++] = now; }
        pct[n++] = steps[i];
    }
    if (!had) pct[n++] = now;
    // the size each comes to, against Resolution as it is drawn
    int bw = 0, bh = 0;
    double w = 0, h = 0;
    if (in_game) video_native(&w, &h);
    else if (settings_native(&bw, &bh)) w = bw, h = bh;
    if (w > 0 && settings_res_box(w, h, &bw, &bh) && bh < h) w = bw, h = bh;
    char lb[N][64];
    const char *names[N + 1];
    int cur = 0, def = 0;
    for (int i = 0; i < n; i++) {
        if (pct[i] == now) cur = i;
        if (pct[i] == (own ? dpct : 100)) def = i;
        if (w > 0) snprintf(lb[i], sizeof lb[i], "%d%% (%.0f x %.0f)", pct[i], w * pct[i] / 100, h * pct[i] / 100);
        else snprintf(lb[i], sizeof lb[i], "%d%%", pct[i]);
        names[i] = lb[i];
    }
    names[n] = TR("Dynamic", "Dinâmica");
    if (dynamic) cur = n;
    char d[900];
    int k = snprintf(d, sizeof d, "%s",
                     TR("How large the game is drawn against Resolution, which it is then fitted to. Lower is faster and "
                        "blurrier. Above 100% gives smoother edges but costs much more. Dynamic lowers it only when the game "
                        "can't keep up.",
                        "Em que tamanho o jogo é desenhado em relação à Resolução, à qual ele é depois ajustado. Menor é mais "
                        "rápido e mais borrado. Acima de 100% deixa as bordas mais lisas, mas custa bem mais. Dinâmica só "
                        "reduz quando o jogo não dá conta."));
    if (in_game) {
        float sx, sy;
        renderer_get_scale(&sx, &sy);
        const bool hand = output_scale_handheld();
        k += snprintf(d + k, sizeof d - k, TR("\n\nThe 3D world is drawn at %.0f x %.0f now.", "\n\nO mundo 3D está sendo desenhado em %.0f x %.0f."),
                      (hand ? 1280 : 1920) * sx, (hand ? 720 : 1080) * sy);
    }
    snprintf(d + k, sizeof d - k, "\nCPU: %s. GPU: %s.", TR("none", "nenhum"), TR("high", "alto"));
    if (opt_choice(TR("Render scale", "Escala de renderização"), &cur, names, n + 1, def, d, false)) {
        if (cur == n) g_settings.res_mode = RES_DYNAMIC, g_settings.res_auto = false;
        else if (own && pct[cur] == dpct) g_settings.res_mode = g_default_res_mode, g_settings.res_auto = false;
        else settings_render_set(pct[cur]);
    }
    if (g_settings.res_mode == RES_DYNAMIC) row_lowest(in_game, false, false);
}

static void rows_upscaling(bool in_game, bool la) {
    (void)in_game;
#ifndef __APPLE__
    if (la) return;
    enum { U_OFF, U_FSR2, U_FSR3, U_FSR4, U_DLSS, U_XESS };
    // DLSS at its full size is DLAA: temporal_aa = dlaa with another upscaler (exec.c taa_kind), DLSS below that upscaler = dlss
    const int now = g_settings.upscaler == UPSCALE_DLSS || g_settings.taa == TAA_DLAA ? U_DLSS
                  : g_settings.taa == TAA_FSR2 ? U_FSR2 : g_settings.taa == TAA_FSR3 ? U_FSR3 : g_settings.taa == TAA_FSR4 ? U_FSR4
                  : g_settings.taa == TAA_XESS ? U_XESS : U_OFF;
    const char *names[6];
    int kind[6], n = 0, cur = 0;
    auto add = [&](int k, const char *name) { if (k == now) cur = n; names[n] = name, kind[n++] = k; };
    add(U_OFF, TR("Off", "Desligado"));
    add(U_FSR2, "AMD FSR 2");
#ifdef __linux__
    if (now == U_FSR3 || vk_fsr3_available())  // (only where it is built in)
#endif
    add(U_FSR3, "AMD FSR 3.1");
#ifdef __linux__
    if (now == U_FSR4 || vk_fsr4_provider()) add(U_FSR4, "AMD FSR 4.1.2");  // (the player's own library: fsr4.cpp)
#else
    if (now == U_FSR4) cur = 2;  // (an ini from Linux: FSR 3.1 runs for it here)
#endif
    if (now == U_DLSS || nvidia_offered()) add(U_DLSS, "NVIDIA DLSS");
#ifdef _WIN32
    add(U_XESS, "Intel XeSS");
#define XESS_HELP(t) t
#else
    if (now == U_XESS) add(U_XESS, "Intel XeSS");  // (an ini from Windows: Intel has no library for this system, FSR runs for it)
#define XESS_HELP(t)
#endif
    if (opt_choice("Upscaling", &cur, names, n, 0,
                   TR("Draws the 3D world smaller and rebuilds a sharp picture from several frames, for more FPS. It also "
                      "smooths edges, so fences, leaves and thin lines stop flickering. The HUD stays sharp. FSR works on "
                      "every graphics card, and 3.1 leaves fewer trails behind moving things than 2. DLSS needs an NVIDIA "
                      "RTX card. " XESS_HELP("XeSS works on many newer cards of any brand and needs Intel's libxess.dll next to "
                      "lasrecomp.exe. ") "Off: the game's own, simpler smoothing.\nChoose how small under Upscaling quality.",
                      "Desenha o mundo 3D menor e reconstrói uma imagem nítida a partir de vários quadros, para mais FPS. "
                      "Também suaviza as bordas, então grades, folhas e linhas finas param de tremular. O HUD fica nítido. "
                      "O FSR funciona em qualquer placa de vídeo, e o 3.1 deixa menos rastros atrás de coisas em movimento "
                      "do que o 2. O DLSS precisa de uma placa NVIDIA RTX. "
                      XESS_HELP("O XeSS funciona em muitas placas mais novas de qualquer marca e precisa do libxess.dll da Intel ao "
                      "lado do lasrecomp.exe. ") "Desligado: a suavização do próprio jogo, mais "
                      "simples.\nEscolha o quanto em Modo do upscaling."))) {
        const int k = kind[cur];
        if (k == U_DLSS) g_settings.upscaler = UPSCALE_DLSS, g_settings.upscaler_auto = false;
        else {
            if (g_settings.upscaler == UPSCALE_DLSS) g_settings.upscaler = UPSCALE_SHARP, g_settings.upscaler_auto = false;
            if (now != k && (now == U_OFF || (now == U_DLSS && g_settings.taa != TAA_DLAA)) && g_settings.taa_render == 100)
                g_settings.taa_render = 67;  // (turned on for FPS: Quality, not Native AA)
            if (k == U_XESS && now == U_OFF && g_settings.xess_render == 100) g_settings.xess_render = 59;
            g_settings.taa = k == U_FSR2 ? TAA_FSR2 : k == U_FSR3 ? TAA_FSR3 : k == U_FSR4 ? TAA_FSR4 : k == U_XESS ? TAA_XESS : TAA_GAME;
        }
    }
    const int k = kind[cur];
    const bool dlaa = g_settings.taa == TAA_DLAA && g_settings.upscaler != UPSCALE_DLSS;
    if (k != U_OFF && ((k == U_DLSS && vk_dlaa_stopped()) || vk_taa_up_stopped()))
        opt_note(TR("Stopped after an error (details in the log). Change its settings to start it again.",
                    "Parou após um erro (detalhes no log). Mude as configurações dele para iniciar de novo."));
    else if (k == U_DLSS && !vk_dlaa_available()) dlss_note(dlaa);
#ifdef _WIN32
    else if (k == U_FSR3) fsr3_note();
    else if (k == U_XESS) xess_note();
#else
    else if (k == U_XESS)
        opt_note(TR("XeSS isn't running (FSR is used). Intel has it for Windows only.",
                    "O XeSS não está ativo (o FSR é usado). A Intel só o oferece para Windows."));
    else if (k == U_FSR3 && !vk_fsr3_available())
        opt_note(TR("FSR 3.1 isn't running (FSR 2 is used). This card or driver didn't start it.",
                    "O FSR 3.1 não está ativo (o FSR 2 é usado). Esta placa ou driver não o iniciou."));
    else if (k == U_FSR4 && !vk_fsr4_available())
        opt_note(TR("FSR 4.1.2 isn't running, so an older FSR is used. It needs a game restart the first time. libamd_fidelityfx_upscaler_vk.so and the fsr4-assets "
                    "folder must be next to lasrecomp, and the GPU must support cooperative matrix and shader float8.",
                    "O FSR 4.1.2 não está ativo, então um FSR anterior é usado. Na primeira vez, precisa reiniciar o jogo. O libamd_fidelityfx_upscaler_vk.so e a pasta "
                    "fsr4-assets precisam estar ao lado do lasrecomp, e a GPU precisa ter suporte a cooperative matrix e "
                    "shader float8."));
#endif

    // The share of the Resolution it is drawn at (exec.c vk_taa_render_share), by AMD's, NVIDIA's and Intel's own names
    // (Intel's are one step off the others': what they call Quality, 1.5 times, is its Ultra Quality)
    static const int fsr_pct[] = {100, 67, 59, 50}, dlss_pct[] = {100, 67, 58, 50, 33};
    const char *mode[] = {TR("Native AA", "AA nativo"), TR("Quality", "Qualidade"), TR("Balanced", "Equilibrado"),
                          TR("Performance", "Desempenho"), TR("Ultra Performance", "Ultra desempenho")};
    const char *xess_mode_names[XESS_MODES] = {mode[0], TR("Ultra Quality Plus", "Ultra qualidade Plus"), TR("Ultra Quality", "Ultra qualidade"),
                                               mode[1], mode[2], mode[3], mode[4]};
    int xess_pct[XESS_MODES];
    for (int i = 0; i < XESS_MODES; i++) xess_pct[i] = xess_modes[i].pct;
    const bool xess = k == U_XESS;
    const char *const *name = xess ? xess_mode_names : mode;
    const int *pct = xess ? xess_pct : k == U_DLSS ? dlss_pct : fsr_pct, np = xess ? XESS_MODES : k == U_DLSS ? 5 : 4;
    int share = xess ? g_settings.xess_render : k == U_DLSS ? (dlaa ? 100 : g_settings.dlss_render) : g_settings.taa_render, q = k == U_DLSS && !dlaa ? 1 : 0;
    for (int i = q; i < np; i++) if (abs(share - pct[i]) < abs(share - pct[q])) q = i;
    char lb[XESS_MODES][64];
    const char *qs[XESS_MODES + 1];
    // (after them, Dynamic: the share follows the load. With DLAA alone it means nothing)
    const bool dynamic = g_settings.up_dynamic && !dlaa;
    for (int i = 0; i < np; i++) {
        double w = 0, h = 0;
        output_scale_size(&w, &h);
        // (the sizes are of the Resolution chosen for upscaling: only right while it runs)
        const double part = xess ? xess_share(pct[i], (uint32_t)lround(w), (uint32_t)lround(h), 0) : pct[i] / 100.0;
        if (i && w > 0 && vk_taa_upscaling()) snprintf(lb[i], sizeof lb[i], "%s (%.0f x %.0f)", name[i], w * part, h * part);
        else if (i) snprintf(lb[i], sizeof lb[i], "%s (%d%%)", name[i], pct[i]);
        else snprintf(lb[i], sizeof lb[i], "%s", name[i]);
        qs[i] = lb[i];
    }
    qs[np] = TR("Dynamic", "Dinâmico");
    if (dynamic) q = np;
    if (k == U_OFF) return;  // (Render scale is in its place)
    if (opt_choice(TR("Upscaling quality", "Modo do upscaling"), &q, qs, np + 1, xess ? 3 : 1,
                   xess ? TR("How small the 3D world is drawn before Upscaling rebuilds it. Ultra Quality Plus is the sharpest that "
                             "raises the FPS, Ultra Performance the fastest and blurriest. Intel's names are one step off: its "
                             "Quality draws as small as Balanced with FSR and DLSS. Native AA doesn't draw smaller: it only "
                             "smooths edges, and costs FPS. Dynamic changes the size while you play, as sharp as your "
                             "graphics card can draw at your FPS limit.",
                             "O quão pequeno o mundo 3D é desenhado antes de o Upscaling reconstruí-lo. Ultra qualidade Plus é a "
                             "mais nítida que aumenta o FPS, Ultra desempenho a mais rápida e borrada. Os nomes da Intel ficam um "
                             "passo adiante: a Qualidade dela desenha tão pequeno quanto o Equilibrado do FSR e do DLSS. AA nativo "
                             "não desenha menor: só suaviza as bordas, e custa FPS. Dinâmico muda o tamanho durante o jogo, "
                             "tão nítido quanto a sua placa de vídeo consegue no seu limite de FPS.") :
                   TR("How small the 3D world is drawn before Upscaling rebuilds it. Quality is the sharpest that raises the "
                      "FPS, Performance the fastest and blurriest. Native AA doesn't draw smaller: it only smooths edges, "
                      "and costs FPS (with DLSS this is DLAA). Dynamic changes the size while you play, as sharp as your "
                      "graphics card can draw at your FPS limit.",
                      "O quão pequeno o mundo 3D é desenhado antes de o Upscaling reconstruí-lo. Qualidade é a mais nítida "
                      "que aumenta o FPS, Desempenho a mais rápida e borrada. AA nativo não desenha menor: só suaviza as "
                      "bordas, e custa FPS (no DLSS, é o DLAA). Dinâmico muda o tamanho durante o jogo, tão nítido quanto a "
                      "sua placa de vídeo consegue no seu limite de FPS."), false)) {
        g_settings.up_dynamic = q == np;
        if (q == np) {
            if (k == U_DLSS) {  // (from DLAA too)
                g_settings.upscaler_auto = false, g_settings.upscaler = UPSCALE_DLSS;
                if (g_settings.taa == TAA_DLAA) g_settings.taa = TAA_GAME;
            }
        } else if (xess) g_settings.xess_render = pct[q];
        else if (k != U_DLSS) g_settings.taa_render = pct[q];
        else {
            g_settings.upscaler_auto = false;
            if (q == 0) g_settings.upscaler = UPSCALE_SHARP, g_settings.taa = TAA_DLAA;
            else {
                if (g_settings.taa == TAA_DLAA) g_settings.taa = TAA_GAME;
                g_settings.upscaler = UPSCALE_DLSS, g_settings.dlss_render = pct[q];
            }
        }
    }
    if (g_settings.up_dynamic && (k != U_DLSS || g_settings.upscaler == UPSCALE_DLSS)) row_lowest(in_game, true, k == U_DLSS);
#else
    (void)la;
#endif
}

// How a picture smaller than the window is enlarged (UPSCALE_*; DLSS and FSR 2 and newer rebuild it themselves)
static void row_scaling_filter(bool in_game, bool la) {
    (void)in_game;
#ifdef __APPLE__
    const char *names[] = {TR("Bilinear", "Bilinear"), "MetalFX"};
#else
    const char *names[] = {TR("Bilinear", "Bilinear"), "AMD FSR 1"};
#endif
    int f = g_settings.upscaler == UPSCALE_BILINEAR ? 0 : 1;
    if (g_settings.upscaler == UPSCALE_DLSS && !la) opt_disable_next();  // (Link's Awakening has no Upscaling row to leave it by)
    if (opt_choice(TR("Scaling filter", "Filtro de ampliação"), &f, names, 2, g_default_upscaler == UPSCALE_BILINEAR ? 0 : 1,
                   TR("How a picture smaller than your display is enlarged at the end. Bilinear: simple and softer. The other "
                      "one is sharper. Does nothing at native resolution.",
                      "Como uma imagem menor que a sua tela é ampliada no final. Bilinear: simples e mais suave. O outro é "
                      "mais nítido. Não faz nada na resolução nativa.")))
        g_settings.upscaler = f ? UPSCALE_SHARP : UPSCALE_BILINEAR, g_settings.upscaler_auto = false;
}

// Draw, Appear and Loading distance as one (each on its own under Advanced)
static void view_distance_set(int pct) {
    g_settings.draw_dist = g_settings.appear_dist = g_settings.load_dist = pct;
    launcher_drawdist_kick(), launcher_popin_kick();
}
static int view_distance(void) {  // (0: they differ)
    const int d = g_settings.draw_dist;
    return g_settings.appear_dist == d && g_settings.load_dist == d ? d : 0;
}
static void row_view_distance(bool in_game, bool la) {
    extern bool g_za_frame_hook;
    if (la || (in_game && !g_za_frame_hook)) return;
    static const int pct[] = {100, 150, 200, 300};
    const char *names[] = {TR("Game's", "Do jogo"), "1.5x", "2x", "3x", TR("Custom", "Personalizada")};
    int cur = 4;
    for (int i = 0; i < 4; i++) if (view_distance() == pct[i]) cur = i;
    if (opt_choice(TR("View distance", "Distância de visão"), &cur, names, cur == 4 ? 5 : 4, 0,
                   TR("How far away buildings, people and Pokémon are drawn, appear and keep their detail. Farther means less "
                      "popping up in front of you. The three distances it sets can be changed one by one under Advanced. Before game version 2.0.2 it needs a game restart.\n"
                      "CPU: medium at 2x, high at 3x. GPU: low.",
                      "Até que distância prédios, pessoas e Pokémon são desenhados, surgem e mantêm os detalhes. Mais longe "
                      "significa menos coisas surgindo na sua frente. As três distâncias que ela muda podem ser ajustadas "
                      "uma a uma em Avançado. Antes da versão 2.0.2 do jogo, precisa reiniciar o jogo.\nCPU: médio em 2x, alto em 3x. GPU: baixo.")) && cur < 4)
        view_distance_set(pct[cur]);
}

// What the preset sets, in this order. Resolution, upscaling, the frame rate, the textures, Depth of field, Bloom and the
// looks of taste (Vivid water, Sharpening) are the player's own: it leaves them alone.
struct VideoPreset { int shadows, soft, contact, ao, gi, reflections, depth, caustics, view, detail; };
static const VideoPreset k_presets[] = {
    {1, 0, 0, 0, 0, 0, 0, 0, 100, 0},  // Original: as on the Switch
    {2, 0, 0, 1, 0, 1, 0, 0, 100, 0},  // Medium
    {2, 1, 1, 2, 1, 1, 1, 0, 150, 0},  // High
    {4, 1, 1, 3, 3, 1, 1, 1, 200, 1},  // Ultra
};
static VideoPreset preset_now(void) {
    return {g_settings.shadow_res < 1 ? 1 : g_settings.shadow_res, g_settings.soft_shadows, g_settings.contact_shadows,
            g_settings.gtao, g_settings.ssgi, g_settings.water_ssr, g_settings.water_depth, g_settings.water_caustics, view_distance(),
            g_settings.full_detail};
}
static void preset_set(const VideoPreset *p) {
    const bool detail = g_settings.full_detail;
    g_settings.shadow_res = p->shadows, g_settings.soft_shadows = p->soft;
    g_settings.contact_shadows = p->contact, g_settings.gtao = p->ao, g_settings.ssgi = p->gi, g_settings.water_ssr = p->reflections;
    g_settings.water_depth = p->depth, g_settings.water_caustics = p->caustics, g_settings.full_detail = p->detail;
    view_distance_set(p->view);
    if (g_settings.full_detail && !detail) launcher_maxlod_kick();
}
static void row_preset(bool in_game, bool la) {
    (void)in_game, (void)la;
    enum { NP = sizeof k_presets / sizeof *k_presets, DECK = 1, N = NP + 1 };  // (DECK: its place in the row)
    const char *all[] = {TR("Original (Switch)", "Original (Switch)"), TR("Medium", "Médio"), TR("High", "Alto"), "Ultra"};
    // One more, after Original: the Steam Deck's (settings.c deck_values), all of them, the resolution and the frame limit
    // too. On every PC, for other handhelds; only a Deck starts with it by itself.
    const char *names[N + 1];
    const VideoPreset now = preset_now();
    int cur = N;
    for (int i = 0, at = 0; i < N; i++) {
        if (i == DECK) { names[i] = "Steam Deck"; if (settings_deck_matches()) cur = i; continue; }
        names[i] = all[at];
        if (!memcmp(&now, &k_presets[at++], sizeof now)) cur = i;
    }
    names[N] = TR("Custom", "Personalizado");
    const char *help = TR("Sets the options of this page together. Original looks as on the Switch and is the fastest. From Medium to "
                          "Ultra each step looks better and costs FPS. Custom: your own mix.\n\n"
                          "Steam Deck: the best mix measured on one, and a good start for other handhelds. It also sets native "
                          "resolution without upscaling (720p for a Deck on a bigger screen), 45 FPS (30 on the Deck with an LCD screen), Smooth frame pacing, Anti-aliasing and "
                          "Texture filtering.\n\n"
                          "No preset changes Textures, Sharpening, Depth of field, Bloom or Vivid water.",
                          "Ajusta juntas as opções desta página. Original é como no Switch e é a mais rápida. De Médio a Ultra, cada "
                          "passo fica mais bonito e custa FPS. Personalizado: a sua própria mistura.\n\n"
                          "Steam Deck: a melhor mistura medida em um, e um bom começo para outros portáteis. Também ajusta "
                          "resolução nativa sem upscaling (720p para um Deck em uma tela maior), 45 FPS (30 no Deck com tela LCD), Ritmo dos quadros Suave, Anti-aliasing e "
                          "Filtragem de texturas.\n\n"
                          "Nenhuma muda Texturas, Nitidez, Profundidade de campo, Bloom ou Água vívida.");
    if (!opt_choice(TR("Graphics preset", "Predefinição gráfica"), &cur, names, cur == N ? N + 1 : N, settings_deck_model() ? DECK : 0, help) || cur == N) return;
    if (cur == DECK) {
        settings_deck_enter();
        launcher_drawdist_kick(), launcher_popin_kick();
    } else {
        settings_deck_leave();
        preset_set(&k_presets[cur - (cur > DECK)]);
    }
}
