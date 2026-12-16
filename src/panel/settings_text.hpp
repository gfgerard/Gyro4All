// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The Gyro4All settings window's texts in GyroLib's panel languages (gl_set_language / gl_get_language: en, fr, de,
// es, it, pt, ru, zh-CN). The window follows the language the player picked in GyroLib's panel; settings_ui.cpp
// reads it once per frame. One row per text, the eight languages side by side, so a missing translation shows in
// review (and the static_assert below refuses an empty one). Terms follow GyroLib's own localization/*.json (gyro /
// giroscopio / giroscópio, flick stick, hold / toggle, "Adapt to Zoom"). INI keys, INI values and button names (LT,
// Cross, Triangle...) stay untranslated, as GyroLib keeps its button names. The panel's font (GyroLib's
// gl_panel_add_fonts) has Latin-1 only, plus Cyrillic and Chinese from Windows' fonts: straight quotes, no curly
// ones.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace g4a::settings_text {

enum class Text : uint16_t {
    Title,
    ResetTo,
    Empty,
    ActivationButton,
    NeedsButton,
    Hold,
    Toggle,
    RestartToApply,
    SecGyroOff,
    Buttons,
    GyroOffHelp,
    GyroOffHint,
    GyroOffHold,
    GyroOffHoldHelp,
    SecControllerEmulation,
    XInputLabel,
    XInputHelp,
    Off,
    Auto,
    Always,
    NintendoLabels,
    NintendoHelp,
    TouchpadBack,
    TouchpadBackHelp,
    DualSenseAsDs4,
    DualSenseAsDs4Help,
    SecFlickStick,
    NativeFlick,
    NativeFlickHelp,
    SecStickCamera,
    StickCamera,
    StickCameraHelp,
    SpeedYaw,
    SpeedPitch,
    Deadzone,
    ResponseCurve,
    Edge,
    EdgeSpeed,
    EdgeRamp,
    InvertY,
    PassHint,
    PassHelp,
    SecStickFallback,
    StickFallbackHelp,
    SecZoom,
    ZoomAdaptNote,
    UnzoomedFov,
    UnzoomedFovHelp,
    ZeroAuto,
    Strength,
    StrengthHelp,
    FovSource,
    SourceAuto,
    SourceManual,
    SourceHelp,
    AimButton,
    AimHelp,
    NextZoom,
    NextZoomHelp,
    ZoomLevels,
    ZoomLevelsHelp,
    EgLevels,
    RememberLevel,
    RememberHelp,
    ResetButtons,
    ResetButtonsHelp,
    EgY,
    Ramp,
    RampHelp,
    SecProfiles,
    ProfileAds,
    ProfileAltAds,
    ProfileHelp,
    TriggerThreshold,
    TriggerThresholdHelp,
    ProfileTabLabelDisabled,
    ProfileTabDisabled,
    ProfileTabToggle,
    ProfileTabHold,
    SecPacing,
    Pacing,
    PacingHelp,
    PacingDelay,
    PacingDelayHelp,
    SecNotices,
    OnScreenNotices,
    NoticesHelp,
    Count
};

inline constexpr int kLanguageCount = 8;
// GyroLib's codes, in the column order of kRows.
inline constexpr const char* kLanguageCodes[kLanguageCount] = {"en", "fr", "de", "es", "it", "pt", "ru", "zh-CN"};

struct Row {
    Text id;
    const char* text[kLanguageCount];  // en, fr, de, es, it, pt, ru, zh-CN
};

// Help texts that document one INI key are shown as "<key>: <text>" (settings_ui.cpp): the key isn't part of them.
inline constexpr Row kRows[] = {
    {Text::Title,
     {"Gyro4All settings", "Réglages de Gyro4All", "Gyro4All-Einstellungen", "Ajustes de Gyro4All",
      "Impostazioni di Gyro4All", "Configurações do Gyro4All",
      "Настройки Gyro4All",
      "Gyro4All 设置"}},
    {Text::ResetTo,
     {"Reset to default (%s)", "Rétablir la valeur par défaut (%s)", "Auf Standard zurücksetzen (%s)",
      "Restablecer el valor predeterminado (%s)", "Ripristina il valore predefinito (%s)",
      "Redefinir para o padrão (%s)",
      "Сбросить по умолчанию (%s)",
      "恢复默认值（%s）"}},
    {Text::Empty, {"empty", "vide", "leer", "vacío", "vuoto", "vazio", "пусто", "空"}},
    {Text::ActivationButton,
     {"(activation button)", "(bouton d'activation)", "(Aktivierungstaste)", "(botón de activación)",
      "(pulsante di attivazione)", "(botão de ativação)",
      "(кнопка активации)",
      "（启用按键）"}},
    {Text::NeedsButton,
     {"(needs a button)", "(nécessite un bouton)", "(braucht eine Taste)", "(necesita un botón)",
      "(serve un pulsante)", "(precisa de um botão)",
      "(нужна кнопка)",
      "（需要指定按键）"}},
    {Text::Hold, {"Hold", "Maintenir", "Halten", "Mantener", "Tieni premuto", "Segurar", "Удерживать", "按住"}},
    {Text::Toggle, {"Toggle", "Basculer", "Umschalten", "Alternar", "Alterna", "Alternar", "Переключать", "切换"}},
    {Text::RestartToApply,
     {"Restart the game to apply.", "Redémarrez le jeu pour l'appliquer.", "Zum Übernehmen das Spiel neu starten.",
      "Reinicia el juego para aplicarlo.", "Riavvia il gioco per applicarlo.", "Reinicie o jogo para aplicar.",
      "Перезапустите игру, чтобы применить.",
      "重启游戏后生效。"}},

    {Text::SecGyroOff,
     {"Gyro off while held", "Gyro coupé pendant l'appui", "Gyro aus, solange gehalten",
      "Giroscopio desactivado al mantener", "Giroscopio disattivato tenendo premuto",
      "Giroscópio desligado ao segurar",
      "Гироскоп выключен при удержании",
      "按住时关闭陀螺仪"}},
    {Text::Buttons, {"Buttons", "Boutons", "Tasten", "Botones", "Pulsanti", "Botões", "Кнопки", "按键"}},
    {Text::GyroOffHelp,
     {"held for the hold time below, the gyro stops turning the camera until they are released\n"
      "(a weapon wheel the game opens on a held button). A short press (switching weapons) doesn't stop it.\n"
      "Names: LT RT LB RB LS RS A B X Y (or L2 R2 L1 R1 L3 R3 Cross Circle Square Triangle), Back Start\n"
      "Up Down Left Right Touchpad. Applies on save.",
      "maintenus pendant la durée d'appui ci-dessous, le gyro cesse de tourner la caméra jusqu'à leur relâchement\n"
      "(une roue d'armes que le jeu ouvre sur un bouton maintenu). Un appui bref (changer d'arme) ne l'arrête pas.\n"
      "Noms : LT RT LB RB LS RS A B X Y (ou L2 R2 L1 R1 L3 R3 Cross Circle Square Triangle), Back Start\n"
      "Up Down Left Right Touchpad. Appliqué à l'enregistrement.",
      "für die Haltezeit unten gehalten, dreht das Gyro die Kamera nicht mehr, bis sie losgelassen werden\n"
      "(ein Waffenrad, das das Spiel bei gehaltener Taste öffnet). Kurzes Drücken (Waffenwechsel) stoppt es nicht.\n"
      "Namen: LT RT LB RB LS RS A B X Y (oder L2 R2 L1 R1 L3 R3 Cross Circle Square Triangle), Back Start\n"
      "Up Down Left Right Touchpad. Wird beim Speichern übernommen.",
      "mantenidos durante el tiempo indicado abajo, el giroscopio deja de girar la cámara hasta que los sueltes\n"
      "(una rueda de armas que el juego abre al mantener un botón). Una pulsación corta (cambiar de arma) no lo "
      "detiene.\n"
      "Nombres: LT RT LB RB LS RS A B X Y (o L2 R2 L1 R1 L3 R3 Cross Circle Square Triangle), Back Start\n"
      "Up Down Left Right Touchpad. Se aplica al guardar.",
      "tenuti premuti per il tempo indicato sotto, il giroscopio smette di girare la visuale finché non vengono rilasciati\n"
      "(una ruota delle armi che il gioco apre tenendo premuto un pulsante). Una pressione breve (cambio arma) non "
      "lo ferma.\n"
      "Nomi: LT RT LB RB LS RS A B X Y (o L2 R2 L1 R1 L3 R3 Cross Circle Square Triangle), Back Start\n"
      "Up Down Left Right Touchpad. Si applica al salvataggio.",
      "segurados pelo tempo indicado abaixo, o giroscópio para de girar a câmera até serem soltos\n"
      "(uma roda de armas que o jogo abre ao segurar um botão). Um toque curto (trocar de arma) não o interrompe.\n"
      "Nomes: LT RT LB RB LS RS A B X Y (ou L2 R2 L1 R1 L3 R3 Cross Circle Square Triangle), Back Start\n"
      "Up Down Left Right Touchpad. Aplicado ao salvar.",
      "если удерживать их дольше времени ниже, гироскоп не поворачивает камеру, пока их не отпустят\n(колесо оружия, "
      "которое игра открывает при удержании). Короткое нажатие (смена оружия) его не останавливает.\nИмена: LT RT LB "
      "RB LS RS A B X Y (или L2 R2 L1 R1 L3 R3 Cross Circle Square Triangle), Back Start\nUp Down Left Right "
      "Touchpad. Применяется при сохранении.",
      "按住时间达到下方设定后，陀螺仪停止转动视角，直到松开按键\n（例如按住按键打开的武器轮盘）。"
      "短按（切换武器）不会停止陀螺仪。\n名称：LT RT LB RB LS RS A B X Y（或 L2 R2 L1 R1 L3 R3 Cross Circle Square "
      "Triangle）、Back Start\nUp Down Left Right Touchpad。保存后生效。"}},
    {Text::GyroOffHint,
     {"Comma-separated (e.g. Triangle)", "Séparés par des virgules (ex. Triangle)", "Kommagetrennt (z. B. Triangle)",
      "Separados por comas (p. ej., Triangle)", "Separati da virgole (es. Triangle)",
      "Separados por vírgula (ex.: Triangle)",
      "Через запятую (напр. Triangle)",
      "用逗号分隔（例如 Triangle）"}},
    {Text::GyroOffHold,
     {"Hold time (ms)", "Durée d'appui (ms)", "Haltezeit (ms)", "Tiempo de pulsación (ms)", "Tempo di pressione (ms)",
      "Tempo de pressão (ms)",
      "Время удержания (мс)",
      "按住时间（毫秒）"}},
    {Text::GyroOffHoldHelp,
     {"how long a button must be held before the gyro stops.\n0 = at once. Applies on save.",
      "durée pendant laquelle un bouton doit être maintenu avant que le gyro s'arrête.\n0 = aussitôt. Appliqué à "
      "l'enregistrement.",
      "wie lange eine Taste gehalten werden muss, bevor das Gyro stoppt.\n0 = sofort. Wird beim Speichern übernommen.",
      "cuánto hay que mantener un botón antes de que el giroscopio se detenga.\n0 = al instante. Se aplica al guardar.",
      "per quanto tempo tenere premuto un pulsante prima che il giroscopio si fermi.\n0 = subito. Si applica al "
      "salvataggio.",
      "por quanto tempo um botão deve ser segurado antes de o giroscópio parar.\n0 = na hora. Aplicado ao salvar.",
      "сколько нужно удерживать кнопку, чтобы гироскоп остановился.\n0 = сразу. Применяется при сохранении.",
      "按键需要按住多久，陀螺仪才会停止。\n0 = 立即。保存后生效。"}},

    {Text::SecControllerEmulation,
     {"Controller emulation", "Émulation de manette", "Controller-Emulation", "Emulación de mando",
      "Emulazione del controller", "Emulação de controle",
      "Эмуляция контроллера",
      "手柄模拟"}},
    {Text::XInputLabel,
     {"XInput controller emulation", "Émulation de manette XInput", "XInput-Controller-Emulation",
      "Emulación de mando XInput", "Emulazione controller XInput", "Emulação de controle XInput",
      "Эмуляция контроллера XInput",
      "XInput 手柄模拟"}},
    {Text::XInputHelp,
     {"Show a non-Xbox pad to the game as an Xbox controller.\n"
      "Off / Auto (only when the game doesn't read the pad itself) / Always.\nRestart the game to apply.",
      "Présente au jeu une manette non Xbox comme une manette Xbox.\n"
      "Désactivé / Auto (seulement si le jeu ne lit pas la manette lui-même) / Toujours.\n"
      "Redémarrez le jeu pour l'appliquer.",
      "Zeigt dem Spiel einen Nicht-Xbox-Controller als Xbox-Controller.\n"
      "Aus / Auto (nur wenn das Spiel den Controller nicht selbst liest) / Immer.\n"
      "Zum Übernehmen das Spiel neu starten.",
      "Muestra al juego un mando que no es de Xbox como un mando de Xbox.\n"
      "Desactivado / Auto (solo si el juego no lee el mando por sí mismo) / Siempre.\n"
      "Reinicia el juego para aplicarlo.",
      "Mostra al gioco un controller non Xbox come controller Xbox.\n"
      "Disattivato / Auto (solo se il gioco non legge il controller da sé) / Sempre.\n"
      "Riavvia il gioco per applicarlo.",
      "Mostra ao jogo um controle que não é Xbox como um controle Xbox.\n"
      "Desligado / Auto (só quando o jogo não lê o controle sozinho) / Sempre.\n"
      "Reinicie o jogo para aplicar.",
      "Показывает игре контроллер не от Xbox как контроллер Xbox.\nВыкл. / Авто (только если игра не читает "
      "контроллер сама) / Всегда.\nПерезапустите игру, чтобы применить.",
      "让游戏把非 Xbox 手柄识别为 Xbox 手柄。\n关 / 自动（仅当游戏自身不读取手柄时）/ 始终。\n重启游戏后生效。"}},
    {Text::Off, {"Off", "Désactivé", "Aus", "Desactivado", "Disattivato", "Desligado", "Выкл.", "关"}},
    {Text::Auto, {"Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Авто", "自动"}},
    {Text::Always, {"Always", "Toujours", "Immer", "Siempre", "Sempre", "Sempre", "Всегда", "始终"}},
    {Text::NintendoLabels,
     {"Swap A/B and X/Y (Nintendo layout)", "Inverser A/B et X/Y (disposition Nintendo)",
      "A/B und X/Y tauschen (Nintendo-Layout)", "Intercambiar A/B y X/Y (distribución Nintendo)",
      "Scambia A/B e X/Y (layout Nintendo)", "Trocar A/B e X/Y (layout Nintendo)",
      "Поменять A/B и X/Y (раскладка Nintendo)",
      "交换 A/B 和 X/Y（任天堂布局）"}},
    {Text::NintendoHelp,
     {"face buttons by label, not position (Nintendo A = Xbox A).",
      "boutons de façade selon leur nom, pas leur position (A Nintendo = A Xbox).",
      "Aktionstasten nach Beschriftung, nicht nach Position (Nintendo A = Xbox A).",
      "botones frontales por su letra, no por su posición (A de Nintendo = A de Xbox).",
      "pulsanti frontali per etichetta, non per posizione (A Nintendo = A Xbox).",
      "botões frontais pela letra, não pela posição (A da Nintendo = A do Xbox).",
      "основные кнопки по надписи, а не по расположению (A Nintendo = A Xbox).",
      "按字母而不是按位置对应按键（任天堂 A = Xbox A）。"}},
    {Text::TouchpadBack,
     {"Touchpad click also presses View (Back)", "Le clic du pavé tactile appuie aussi sur View (Back)",
      "Touchpad-Klick drückt auch View (Back)", "El clic del panel táctil también pulsa View (Back)",
      "Il clic del touchpad preme anche View (Back)", "O clique do touchpad também aperta View (Back)",
      "Нажатие тачпада также нажимает View (Back)",
      "按下触摸板时同时按下 View (Back)"}},
    {Text::TouchpadBackHelp,
     {"the DualSense touchpad click acts as the Create/View button.",
      "le clic du pavé tactile de la DualSense agit comme le bouton Create/View.",
      "der Touchpad-Klick des DualSense wirkt als Create/View-Taste.",
      "el clic del panel táctil del DualSense actúa como el botón Create/View.",
      "il clic del touchpad del DualSense funziona come il pulsante Create/View.",
      "o clique do touchpad do DualSense funciona como o botão Create/View.",
      "нажатие тачпада DualSense работает как кнопка Create/View.",
      "按下 DualSense 的触摸板相当于按下 Create/View 键。"}},
    {Text::DualSenseAsDs4,
     {"Show the DualSense to the game as a DualShock 4", "Présenter la DualSense au jeu comme une DualShock 4",
      "DualSense dem Spiel als DualShock 4 zeigen", "Mostrar el DualSense al juego como un DualShock 4",
      "Mostra il DualSense al gioco come un DualShock 4", "Mostrar o DualSense ao jogo como um DualShock 4",
      "Показывать игре DualSense как DualShock 4",
      "让游戏把 DualSense 识别为 DualShock 4"}},
    {Text::DualSenseAsDs4Help,
     {"for games that support the DualShock 4 but not the DualSense. The game's profile may set it.",
      "pour les jeux qui gèrent la DualShock 4 mais pas la DualSense. Le profil du jeu peut le définir.",
      "für Spiele, die den DualShock 4 unterstützen, aber nicht den DualSense. Das Spielprofil kann es setzen.",
      "para juegos que admiten el DualShock 4 pero no el DualSense. El perfil del juego puede fijarlo.",
      "per i giochi che supportano il DualShock 4 ma non il DualSense. Il profilo del gioco può impostarlo.",
      "para jogos que suportam o DualShock 4 mas não o DualSense. O perfil do jogo pode defini-lo.",
      "для игр, которые поддерживают DualShock 4, но не DualSense. Может задаваться профилем игры.",
      "用于支持 DualShock 4 但不支持 DualSense 的游戏。游戏配置文件可能会设置此项。"}},

    {Text::SecFlickStick, {"Flick stick", "Flick stick", "Flick Stick", "Flick stick", "Flick stick", "Flick stick",
      "Flick Stick",
      "Flick Stick"}},
    {Text::NativeFlick,
     {"Flick stick with the game's own PlayStation support", "Flick stick avec la prise en charge PlayStation du jeu",
      "Flick Stick mit der eigenen PlayStation-Unterstützung des Spiels",
      "Flick stick con el soporte de PlayStation propio del juego", "Flick stick con il supporto PlayStation del gioco",
      "Flick stick com o suporte a PlayStation do próprio jogo",
      "Flick Stick с собственной поддержкой PlayStation в игре",
      "在游戏自带的 PlayStation 手柄支持下使用 Flick Stick"}},
    {Text::NativeFlickHelp,
     {"flick stick (F10 panel) also in games with their own DualSense/DualShock\n"
      "support, keeping PlayStation prompts. Applies on save.",
      "flick stick (panneau F10) aussi dans les jeux qui gèrent eux-mêmes la DualSense/DualShock,\n"
      "en gardant les icônes PlayStation. Appliqué à l'enregistrement.",
      "Flick Stick (F10-Panel) auch in Spielen mit eigener DualSense/DualShock-Unterstützung,\n"
      "mit PlayStation-Symbolen. Wird beim Speichern übernommen.",
      "flick stick (panel F10) también en juegos con soporte propio de DualSense/DualShock,\n"
      "manteniendo los iconos de PlayStation. Se aplica al guardar.",
      "flick stick (pannello F10) anche nei giochi con supporto DualSense/DualShock proprio,\n"
      "mantenendo le icone PlayStation. Si applica al salvataggio.",
      "flick stick (painel F10) também em jogos com suporte próprio a DualSense/DualShock,\n"
      "mantendo os ícones de PlayStation. Aplicado ao salvar.",
      "Flick Stick (панель F10) также в играх с собственной поддержкой DualSense/DualShock,\nс сохранением значков "
      "PlayStation. Применяется при сохранении.",
      "在自带 DualSense/DualShock 支持的游戏中也能使用 Flick Stick（F10 面板），\n并保留 PlayStation 按键图标。"
      "保存后生效。"}},

    {Text::SecStickCamera,
     {"Stick camera", "Caméra au stick", "Stick-Kamera", "Cámara con stick", "Visuale con lo stick",
      "Câmera pelo stick",
      "Камера на стике",
      "摇杆视角"}},
    {Text::StickCamera,
     {"Stick camera (right stick turns the camera itself)", "Caméra au stick (le stick droit tourne lui-même la caméra)",
      "Stick-Kamera (der rechte Stick dreht die Kamera selbst)",
      "Cámara con stick (el stick derecho gira la cámara directamente)",
      "Visuale con lo stick (lo stick destro gira direttamente la visuale)",
      "Câmera pelo stick (o stick direito gira a câmera diretamente)",
      "Камера на стике (правый стик сам поворачивает камеру)",
      "摇杆视角（右摇杆直接转动视角）"}},
    {Text::StickCameraHelp,
     {"for games whose right-stick turn is too slow even at full deflection.\n"
      "Turning it on or off needs a restart; the values below apply on save.",
      "pour les jeux où le stick droit tourne trop lentement même à fond.\n"
      "L'activer ou le désactiver demande un redémarrage ; les valeurs ci-dessous s'appliquent à l'enregistrement.",
      "für Spiele, in denen der rechte Stick selbst voll ausgelenkt zu langsam dreht.\n"
      "Ein- oder Ausschalten erfordert einen Neustart; die Werte unten werden beim Speichern übernommen.",
      "para juegos en los que el stick derecho gira demasiado lento incluso a fondo.\n"
      "Activarlo o desactivarlo requiere reiniciar; los valores de abajo se aplican al guardar.",
      "per i giochi in cui lo stick destro gira troppo lentamente anche a fondo corsa.\n"
      "Attivarlo o disattivarlo richiede un riavvio; i valori qui sotto si applicano al salvataggio.",
      "para jogos em que o stick direito gira devagar demais mesmo no máximo.\n"
      "Ligar ou desligar exige reiniciar; os valores abaixo são aplicados ao salvar.",
      "для игр, где правый стик поворачивает слишком медленно даже при полном отклонении.\nВключение и выключение "
      "требует перезапуска. Значения ниже применяются при сохранении.",
      "用于右摇杆推到底仍然转得太慢的游戏。\n开启或关闭需要重启游戏；下方的数值保存后生效。"}},
    {Text::SpeedYaw,
     {"Speed (yaw, deg/s)", "Vitesse (horizontale, °/s)", "Geschwindigkeit (horizontal, °/s)",
      "Velocidad (horizontal, °/s)", "Velocità (orizzontale, °/s)", "Velocidade (horizontal, °/s)",
      "Скорость (по горизонтали, °/с)",
      "速度（水平，°/秒）"}},
    {Text::SpeedPitch,
     {"Speed (pitch, deg/s)", "Vitesse (verticale, °/s)", "Geschwindigkeit (vertikal, °/s)",
      "Velocidad (vertical, °/s)", "Velocità (verticale, °/s)", "Velocidade (vertical, °/s)",
      "Скорость (по вертикали, °/с)",
      "速度（垂直，°/秒）"}},
    {Text::Deadzone,
     {"Deadzone (%)", "Zone morte (%)", "Totzone (%)", "Zona muerta (%)", "Zona morta (%)", "Zona morta (%)",
      "Мёртвая зона (%)",
      "死区（%）"}},
    {Text::ResponseCurve,
     {"Response curve", "Courbe de réponse", "Reaktionskurve", "Curva de respuesta", "Curva di risposta",
      "Curva de resposta",
      "Кривая отклика",
      "响应曲线"}},
    {Text::Edge, {"Edge (%)", "Bord (%)", "Rand (%)", "Borde (%)", "Bordo (%)", "Borda (%)", "Край (%)", "边缘（%）"}},
    {Text::EdgeSpeed,
     {"Edge speed (deg/s)", "Vitesse au bord (°/s)", "Randgeschwindigkeit (°/s)", "Velocidad en el borde (°/s)",
      "Velocità al bordo (°/s)", "Velocidade na borda (°/s)",
      "Скорость на краю (°/с)",
      "边缘速度（°/秒）"}},
    {Text::EdgeRamp,
     {"Edge ramp (ms)", "Montée au bord (ms)", "Rand-Anstieg (ms)", "Rampa en el borde (ms)", "Rampa al bordo (ms)",
      "Rampa na borda (ms)",
      "Разгон на краю (мс)",
      "边缘加速时间（毫秒）"}},
    {Text::InvertY, {"Invert Y", "Inverser Y", "Y invertieren", "Invertir Y", "Inverti Y", "Inverter Y",
      "Инверсия Y",
      "反转 Y 轴"}},
    {Text::PassHint,
     {"Pass buttons, comma-separated (e.g. RB,LB)", "Boutons qui rendent le stick, séparés par des virgules (ex. RB,LB)",
      "Tasten, die den Stick freigeben, kommagetrennt (z. B. RB,LB)",
      "Botones que devuelven el stick, separados por comas (p. ej., RB,LB)",
      "Pulsanti che restituiscono lo stick, separati da virgole (es. RB,LB)",
      "Botões que devolvem o stick, separados por vírgula (ex.: RB,LB)",
      "Кнопки, возвращающие стик игре, через запятую (напр. RB,LB)",
      "交还摇杆的按键，用逗号分隔（例如 RB,LB）"}},
    {Text::PassHelp,
     {"held +200 ms, they give the right stick back to the game\n(weapon wheels). Applies on save.",
      "maintenus plus de 200 ms, ils rendent le stick droit au jeu\n(roues d'armes). Appliqué à l'enregistrement.",
      "länger als 200 ms gehalten, geben sie den rechten Stick an das Spiel zurück\n"
      "(Waffenräder). Wird beim Speichern übernommen.",
      "mantenidos más de 200 ms, devuelven el stick derecho al juego\n(ruedas de armas). Se aplica al guardar.",
      "tenuti premuti oltre 200 ms, restituiscono lo stick destro al gioco\n(ruote delle armi). Si applica al "
      "salvataggio.",
      "segurados por mais de 200 ms, devolvem o stick direito ao jogo\n(rodas de armas). Aplicado ao salvar.",
      "при удержании дольше 200 мс возвращают правый стик игре\n(колёса оружия). Применяется при сохранении.",
      "按住超过 200 毫秒后，把右摇杆交还给游戏\n（武器轮盘）。保存后生效。"}},

    {Text::SecStickFallback,
     {"Stick fallback", "Repli sur le stick", "Stick-Ersatz", "Respaldo por stick", "Ripiego sullo stick",
      "Alternativa pelo stick",
      "Резервный режим через стик",
      "摇杆备用方案"}},
    {Text::StickFallbackHelp,
     {"when the game undoes Gyro4All's camera writes (or its camera wasn't found),\n"
      "the gyro goes to the game as right-stick input. Off: the gyro may not turn the camera\n"
      "in those games. Restart the game to apply.",
      "quand le jeu annule les écritures de caméra de Gyro4All (ou que sa caméra n'a pas été trouvée),\n"
      "le gyro est envoyé au jeu comme entrée du stick droit. Désactivé : le gyro peut ne pas tourner la caméra\n"
      "dans ces jeux. Redémarrez le jeu pour l'appliquer.",
      "wenn das Spiel die Kamera-Schreibzugriffe von Gyro4All rückgängig macht (oder seine Kamera nicht gefunden "
      "wurde),\n"
      "geht das Gyro als Eingabe des rechten Sticks an das Spiel. Aus: Das Gyro dreht die Kamera in diesen Spielen\n"
      "möglicherweise nicht. Zum Übernehmen das Spiel neu starten.",
      "cuando el juego deshace las escrituras de cámara de Gyro4All (o no se encontró su cámara),\n"
      "el giroscopio llega al juego como entrada del stick derecho. Desactivado: puede que el giroscopio no gire la "
      "cámara\n"
      "en esos juegos. Reinicia el juego para aplicarlo.",
      "quando il gioco annulla le scritture della visuale di Gyro4All (o la sua visuale non è stata trovata),\n"
      "il giroscopio arriva al gioco come input dello stick destro. Disattivato: il giroscopio potrebbe non girare "
      "la visuale\n"
      "in quei giochi. Riavvia il gioco per applicarlo.",
      "quando o jogo desfaz as escritas de câmera do Gyro4All (ou a câmera dele não foi encontrada),\n"
      "o giroscópio vai para o jogo como entrada do stick direito. Desligado: o giroscópio pode não girar a câmera\n"
      "nesses jogos. Reinicie o jogo para aplicar.",
      "если игра отменяет записи камеры от Gyro4All (или её камера не найдена),\nгироскоп передаётся игре как "
      "движение правого стика. Выкл.: в таких играх гироскоп может\nне поворачивать камеру. Перезапустите игру, чтобы "
      "применить.",
      "当游戏撤销 Gyro4All 写入的视角（或未找到其摄像机）时，\n陀螺仪会作为右摇杆输入传给游戏。关闭后，"
      "在这些游戏中\n陀螺仪可能无法转动视角。重启游戏后生效。"}},

    {Text::SecZoom,
     {"Zoom compensation", "Compensation du zoom", "Zoom-Ausgleich", "Compensación del zoom",
      "Compensazione dello zoom", "Compensação de zoom",
      "Компенсация зума",
      "缩放补偿"}},
    {Text::ZoomAdaptNote,
     {"Switch \"Adapt to Zoom\" on in the F10 panel's main tab (the ADS tabs inherit it).",
      "Activez « Adapter au zoom » dans l'onglet principal du panneau F10 (les onglets ADS en héritent).",
      "\"An Zoom anpassen\" im Haupttab des F10-Panels einschalten (die ADS-Tabs übernehmen es).",
      "Activa \"Adaptar al zoom\" en la pestaña principal del panel F10 (las pestañas ADS lo heredan).",
      "Attiva \"Adatta allo zoom\" nella scheda principale del pannello F10 (le schede ADS lo ereditano).",
      "Ative \"Adaptar ao zoom\" na aba principal do painel F10 (as abas ADS herdam a opção).",
      "Включите \"Адаптация к зуму\" на главной вкладке панели F10 (вкладки ADS наследуют её).",
      "请在 F10 面板的主标签页中开启\"适应缩放\"（ADS 标签页会继承此设置）。"}},
    {Text::UnzoomedFov,
     {"Unzoomed FOV (horizontal degrees)", "FOV sans zoom (degrés horizontaux)", "FOV ohne Zoom (horizontale Grad)",
      "FOV sin zoom (grados horizontales)", "FOV senza zoom (gradi orizzontali)", "FOV sem zoom (graus horizontais)",
      "FOV без зума (градусы по горизонтали)",
      "未缩放时的 FOV（水平角度）"}},
    {Text::UnzoomedFovHelp,
     {"the game's field of view when not aiming, in horizontal degrees (as most games'\n"
      "FOV setting). 0 = the game's own value where Gyro4All reads it; manual zoom then counts from 90.\n"
      "Applies on save.",
      "le champ de vision du jeu hors visée, en degrés horizontaux (comme le réglage FOV\n"
      "de la plupart des jeux). 0 = la valeur du jeu là où Gyro4All la lit ; le zoom manuel compte alors à partir "
      "de 90.\n"
      "Appliqué à l'enregistrement.",
      "das Sichtfeld des Spiels ohne Zielen, in horizontalen Grad (wie die FOV-Einstellung\n"
      "der meisten Spiele). 0 = der Wert des Spiels, wo Gyro4All ihn liest; manueller Zoom rechnet dann ab 90.\n"
      "Wird beim Speichern übernommen.",
      "el campo de visión del juego sin apuntar, en grados horizontales (como el ajuste de FOV\n"
      "de la mayoría de juegos). 0 = el valor del propio juego donde Gyro4All lo lee; el zoom manual cuenta "
      "entonces desde 90.\n"
      "Se aplica al guardar.",
      "il campo visivo del gioco senza mirare, in gradi orizzontali (come l'impostazione FOV\n"
      "della maggior parte dei giochi). 0 = il valore del gioco dove Gyro4All lo legge; lo zoom manuale parte "
      "allora da 90.\n"
      "Si applica al salvataggio.",
      "o campo de visão do jogo sem mirar, em graus horizontais (como a opção de FOV\n"
      "da maioria dos jogos). 0 = o valor do próprio jogo onde o Gyro4All o lê; o zoom manual então conta a partir "
      "de 90.\n"
      "Aplicado ao salvar.",
      "поле зрения игры без прицеливания, в градусах по горизонтали (как настройка FOV\nв большинстве игр). 0 = "
      "значение самой игры там, где Gyro4All его читает. Ручной зум тогда считается от 90.\nПрименяется при "
      "сохранении.",
      "游戏在不瞄准时的视野，以水平角度表示（与大多数游戏的 FOV 设置相同）。\n0 = 在 Gyro4All "
      "能读取时使用游戏自身的数值；手动缩放则从 90 开始计算。\n保存后生效。"}},
    {Text::ZeroAuto, {"0 = auto", "0 = auto", "0 = automatisch", "0 = auto", "0 = auto", "0 = auto",
      "0 = авто",
      "0 = 自动"}},
    {Text::Strength,
     {"Strength (%)", "Intensité (%)", "Stärke (%)", "Intensidad (%)", "Intensità (%)", "Intensidade (%)",
      "Сила (%)",
      "强度（%）"}},
    {Text::StrengthHelp,
     {"100 = a zoom moves the view on screen as fast as unzoomed play; lower keeps\n"
      "zoomed views faster (75: a 4x scope turns 1.4x faster than at 100); 0 = no effect.\n"
      "Applies on save.",
      "100 = un zoom déplace la vue à l'écran aussi vite que sans zoom ; plus bas garde\n"
      "les vues zoomées plus rapides (75 : une lunette x4 tourne 1,4 fois plus vite qu'à 100) ; 0 = aucun effet.\n"
      "Appliqué à l'enregistrement.",
      "100 = ein Zoom bewegt das Bild auf dem Bildschirm so schnell wie ohne Zoom; weniger hält\n"
      "gezoomte Ansichten schneller (75: ein 4x-Visier dreht 1,4x schneller als bei 100); 0 = keine Wirkung.\n"
      "Wird beim Speichern übernommen.",
      "100 = con zoom la vista se mueve en pantalla tan rápido como sin zoom; menos mantiene\n"
      "las vistas con zoom más rápidas (75: una mira x4 gira 1,4 veces más rápido que a 100); 0 = sin efecto.\n"
      "Se aplica al guardar.",
      "100 = con lo zoom la visuale si muove sullo schermo veloce come senza zoom; valori più bassi mantengono\n"
      "le visuali zoomate più veloci (75: un mirino 4x gira 1,4 volte più veloce che a 100); 0 = nessun effetto.\n"
      "Si applica al salvataggio.",
      "100 = com zoom a visão se move na tela tão rápido quanto sem zoom; menos mantém\n"
      "as visões com zoom mais rápidas (75: uma mira 4x gira 1,4x mais rápido do que em 100); 0 = sem efeito.\n"
      "Aplicado ao salvar.",
      "100 = с зумом картинка на экране движется так же быстро, как без него. Меньше - виды с зумом\nостаются быстрее "
      "(75: прицел 4x поворачивается в 1,4 раза быстрее, чем при 100). 0 = без эффекта.\nПрименяется при сохранении.",
      "100 = 缩放时画面在屏幕上的移动速度与未缩放时相同；数值越低，\n缩放时转得越快（75：4 倍镜的转动速度是 100 时的 "
      "1.4 倍）；0 = 无效果。\n保存后生效。"}},
    {Text::FovSource,
     {"FOV source", "Source du FOV", "FOV-Quelle", "Origen del FOV", "Origine del FOV", "Origem do FOV",
      "Источник FOV",
      "FOV 来源"}},
    {Text::SourceAuto,
     {"Auto (the game's FOV where Gyro4All reads it)", "Auto (le FOV du jeu là où Gyro4All le lit)",
      "Auto (das FOV des Spiels, wo Gyro4All es liest)", "Auto (el FOV del juego donde Gyro4All lo lee)",
      "Auto (il FOV del gioco dove Gyro4All lo legge)", "Auto (o FOV do jogo onde o Gyro4All o lê)",
      "Авто (FOV игры там, где Gyro4All его читает)",
      "自动（在 Gyro4All 能读取时使用游戏的 FOV）"}},
    {Text::SourceManual,
     {"Manual (the levels below)", "Manuel (les niveaux ci-dessous)", "Manuell (die Stufen unten)",
      "Manual (los niveles de abajo)", "Manuale (i livelli qui sotto)", "Manual (os níveis abaixo)",
      "Вручную (уровни ниже)",
      "手动（使用下方的级别）"}},
    {Text::SourceHelp,
     {"Auto uses the game's own field of view where the engine reports it, and the\n"
      "manual levels elsewhere. Manual: always the levels (a game whose reported FOV doesn't\n"
      "follow its scopes). Applies on save.",
      "Auto utilise le champ de vision du jeu là où le moteur le fournit, et les\n"
      "niveaux manuels ailleurs. Manuel : toujours les niveaux (un jeu dont le FOV fourni ne suit pas\n"
      "ses lunettes). Appliqué à l'enregistrement.",
      "Auto nutzt das Sichtfeld des Spiels, wo die Engine es meldet, und sonst die\n"
      "manuellen Stufen. Manuell: immer die Stufen (ein Spiel, dessen gemeldetes FOV seinen Visieren\n"
      "nicht folgt). Wird beim Speichern übernommen.",
      "Auto usa el campo de visión del propio juego donde el motor lo informa, y los\n"
      "niveles manuales en el resto. Manual: siempre los niveles (un juego cuyo FOV informado no sigue\n"
      "sus miras). Se aplica al guardar.",
      "Auto usa il campo visivo del gioco dove il motore lo fornisce, e i\n"
      "livelli manuali altrove. Manuale: sempre i livelli (un gioco il cui FOV fornito non segue\n"
      "i suoi mirini). Si applica al salvataggio.",
      "Auto usa o campo de visão do próprio jogo onde o motor o informa, e os\n"
      "níveis manuais nos demais. Manual: sempre os níveis (um jogo cujo FOV informado não acompanha\n"
      "suas miras). Aplicado ao salvar.",
      "Авто берёт поле зрения самой игры там, где его сообщает движок, а в остальных\nслучаях - ручные уровни. "
      "Вручную: всегда уровни (если FOV, который сообщает игра,\nне меняется с её прицелами). Применяется при "
      "сохранении.",
      "自动：在引擎提供视野时使用游戏自身的视野，\n否则使用手动级别。手动：始终使用级别（适合所报告的 "
      "FOV\n不随瞄准镜变化的游戏）。保存后生效。"}},
    {Text::AimButton,
     {"Aim button", "Bouton de visée", "Ziel-Taste", "Botón de apuntar", "Pulsante di mira", "Botão de mirar",
      "Кнопка прицеливания",
      "瞄准按键"}},
    {Text::AimHelp,
     {"manual zoom, for games whose field of view Gyro4All can't read.\n"
      "Held (or toggled) it selects the first zoom level below. Applies on save.",
      "zoom manuel, pour les jeux dont Gyro4All ne peut pas lire le champ de vision.\n"
      "Maintenu (ou basculé), il choisit le premier niveau de zoom ci-dessous. Appliqué à l'enregistrement.",
      "manueller Zoom, für Spiele, deren Sichtfeld Gyro4All nicht lesen kann.\n"
      "Gehalten (oder umgeschaltet) wählt sie die erste Zoomstufe unten. Wird beim Speichern übernommen.",
      "zoom manual, para juegos cuyo campo de visión Gyro4All no puede leer.\n"
      "Mantenido (o alternado) selecciona el primer nivel de zoom de abajo. Se aplica al guardar.",
      "zoom manuale, per i giochi di cui Gyro4All non può leggere il campo visivo.\n"
      "Tenuto premuto (o alternato) seleziona il primo livello di zoom qui sotto. Si applica al salvataggio.",
      "zoom manual, para jogos cujo campo de visão o Gyro4All não consegue ler.\n"
      "Segurado (ou alternado), seleciona o primeiro nível de zoom abaixo. Aplicado ao salvar.",
      "ручной зум для игр, поле зрения которых Gyro4All не может прочитать.\nПри удержании (или переключении) "
      "выбирает первый уровень зума ниже. Применяется при сохранении.",
      "手动缩放，用于 Gyro4All 无法读取视野的游戏。\n按住（或切换）时选择下方的第一个缩放级别。保存后生效。"}},
    {Text::NextZoom,
     {"Next zoom level", "Niveau de zoom suivant", "Nächste Zoomstufe", "Siguiente nivel de zoom",
      "Livello di zoom successivo", "Próximo nível de zoom",
      "Следующий уровень зума",
      "下一个缩放级别"}},
    {Text::NextZoomHelp,
     {"while aiming, each press goes to the next zoom level, back to the first after the\n"
      "last. Gyro4All can't see the weapon: one with fewer levels than the list gets out of step until\n"
      "the aim button is released or a reset button is pressed. Applies on save.",
      "en visant, chaque appui passe au niveau de zoom suivant, et revient au premier après le\n"
      "dernier. Gyro4All ne voit pas l'arme : une arme avec moins de niveaux que la liste se décale jusqu'à ce que\n"
      "le bouton de visée soit relâché ou qu'un bouton de réinitialisation soit pressé. Appliqué à l'enregistrement.",
      "beim Zielen wechselt jedes Drücken zur nächsten Zoomstufe, nach der letzten zurück zur\n"
      "ersten. Gyro4All sieht die Waffe nicht: Eine mit weniger Stufen als die Liste gerät aus dem Takt, bis\n"
      "die Ziel-Taste losgelassen oder eine Zurücksetzen-Taste gedrückt wird. Wird beim Speichern übernommen.",
      "al apuntar, cada pulsación pasa al siguiente nivel de zoom y vuelve al primero tras el\n"
      "último. Gyro4All no ve el arma: una con menos niveles que la lista se desfasa hasta que\n"
      "se suelta el botón de apuntar o se pulsa un botón de reinicio. Se aplica al guardar.",
      "mirando, ogni pressione passa al livello di zoom successivo e torna al primo dopo\n"
      "l'ultimo. Gyro4All non vede l'arma: una con meno livelli della lista va fuori passo finché\n"
      "non si rilascia il pulsante di mira o si preme un pulsante di ripristino. Si applica al salvataggio.",
      "ao mirar, cada toque vai para o próximo nível de zoom e volta ao primeiro depois do\n"
      "último. O Gyro4All não vê a arma: uma com menos níveis que a lista fica fora de sincronia até\n"
      "soltar o botão de mirar ou apertar um botão de redefinição. Aplicado ao salvar.",
      "при прицеливании каждое нажатие включает следующий уровень зума, а после последнего -\nснова первый. Gyro4All "
      "не видит оружие: если у него меньше уровней, чем в списке, они разойдутся, пока\nне отпустить кнопку "
      "прицеливания или не нажать кнопку сброса. Применяется при сохранении.",
      "瞄准时，每按一次切换到下一个缩放级别，最后一级之后回到第一级。\nGyro4All 无法得知当前武器："
      "如果武器的级别比列表少，两者会不同步，\n直到松开瞄准按键或按下重置按键。保存后生效。"}},
    {Text::ZoomLevels,
     {"Zoom levels (horizontal degrees, comma-separated)",
      "Niveaux de zoom (degrés horizontaux, séparés par des virgules)", "Zoomstufen (horizontale Grad, kommagetrennt)",
      "Niveles de zoom (grados horizontales, separados por comas)",
      "Livelli di zoom (gradi orizzontali, separati da virgole)",
      "Níveis de zoom (graus horizontais, separados por vírgula)",
      "Уровни зума (градусы по горизонтали, через запятую)",
      "缩放级别（水平角度，用逗号分隔）"}},
    {Text::ZoomLevelsHelp,
     {"the field of view of each zoom level, the aim first (e.g. 55,30,15).\n"
      "Compared with the unzoomed FOV above. Applies on save.",
      "le champ de vision de chaque niveau de zoom, la visée d'abord (ex. 55,30,15).\n"
      "Comparé au FOV sans zoom ci-dessus. Appliqué à l'enregistrement.",
      "das Sichtfeld jeder Zoomstufe, das Zielen zuerst (z. B. 55,30,15).\n"
      "Verglichen mit dem FOV ohne Zoom oben. Wird beim Speichern übernommen.",
      "el campo de visión de cada nivel de zoom, el de apuntar primero (p. ej., 55,30,15).\n"
      "Se compara con el FOV sin zoom de arriba. Se aplica al guardar.",
      "il campo visivo di ogni livello di zoom, prima quello di mira (es. 55,30,15).\n"
      "Confrontato con il FOV senza zoom qui sopra. Si applica al salvataggio.",
      "o campo de visão de cada nível de zoom, o de mirar primeiro (ex.: 55,30,15).\n"
      "Comparado com o FOV sem zoom acima. Aplicado ao salvar.",
      "поле зрения каждого уровня зума, сначала обычное прицеливание (напр. 55,30,15).\nСравнивается с FOV без зума "
      "выше. Применяется при сохранении.",
      "每个缩放级别的视野，第一个为普通瞄准（例如 55,30,15）。\n会与上方未缩放时的 FOV 比较。保存后生效。"}},
    {Text::EgLevels,
     {"e.g. 55,30,15", "ex. 55,30,15", "z. B. 55,30,15", "p. ej., 55,30,15", "es. 55,30,15", "ex.: 55,30,15",
      "напр. 55,30,15",
      "例如 55,30,15"}},
    {Text::RememberLevel,
     {"Remember the last zoom level", "Mémoriser le dernier niveau de zoom", "Letzte Zoomstufe merken",
      "Recordar el último nivel de zoom", "Ricorda l'ultimo livello di zoom", "Lembrar o último nível de zoom",
      "Запоминать последний уровень зума",
      "记住上次的缩放级别"}},
    {Text::RememberHelp,
     {"the next aim starts at the level used last (games that keep each\n"
      "weapon's zoom) instead of the first. Applies on save.",
      "la visée suivante reprend au dernier niveau utilisé (jeux qui gardent le zoom\n"
      "de chaque arme) au lieu du premier. Appliqué à l'enregistrement.",
      "das nächste Zielen beginnt mit der zuletzt genutzten Stufe (Spiele, die den Zoom jeder\n"
      "Waffe behalten) statt mit der ersten. Wird beim Speichern übernommen.",
      "el siguiente apuntado empieza en el último nivel usado (juegos que guardan el zoom\n"
      "de cada arma) en vez del primero. Se aplica al guardar.",
      "la mira successiva parte dall'ultimo livello usato (giochi che mantengono lo zoom\n"
      "di ogni arma) invece che dal primo. Si applica al salvataggio.",
      "a próxima mira começa no último nível usado (jogos que guardam o zoom\n"
      "de cada arma) em vez do primeiro. Aplicado ao salvar.",
      "следующее прицеливание начинается с последнего использованного уровня (игры, которые\nсохраняют зум каждого "
      "оружия), а не с первого. Применяется при сохранении.",
      "下次瞄准从上次使用的级别开始（适合会保留\n每把武器缩放的游戏），而不是从第一级开始。保存后生效。"}},
    {Text::ResetButtons,
     {"Reset buttons (usually the weapon switch)", "Boutons de réinitialisation (souvent le changement d'arme)",
      "Zurücksetzen-Tasten (meist der Waffenwechsel)", "Botones de reinicio (normalmente el cambio de arma)",
      "Pulsanti di ripristino (di solito il cambio arma)", "Botões de redefinição (geralmente a troca de arma)",
      "Кнопки сброса (обычно смена оружия)",
      "重置按键（通常是切换武器）"}},
    {Text::ResetButtonsHelp,
     {"pressing one brings the zoom back to the first level (comma-separated, e.g. Y\n"
      "or Y,Left,Right). Applies on save.",
      "en appuyer un ramène le zoom au premier niveau (séparés par des virgules, ex. Y\n"
      "ou Y,Left,Right). Appliqué à l'enregistrement.",
      "das Drücken einer davon setzt den Zoom auf die erste Stufe zurück (kommagetrennt, z. B. Y\n"
      "oder Y,Left,Right). Wird beim Speichern übernommen.",
      "pulsar uno devuelve el zoom al primer nivel (separados por comas, p. ej., Y\n"
      "o Y,Left,Right). Se aplica al guardar.",
      "premerne uno riporta lo zoom al primo livello (separati da virgole, es. Y\n"
      "o Y,Left,Right). Si applica al salvataggio.",
      "apertar um deles volta o zoom ao primeiro nível (separados por vírgula, ex.: Y\n"
      "ou Y,Left,Right). Aplicado ao salvar.",
      "нажатие любой из них возвращает зум к первому уровню (через запятую, напр. Y\nили Y,Left,Right). Применяется "
      "при сохранении.",
      "按下其中任意一个，缩放回到第一级（用逗号分隔，例如 Y\n或 Y,Left,Right）。保存后生效。"}},
    {Text::EgY, {"e.g. Y", "ex. Y", "z. B. Y", "p. ej., Y", "es. Y", "ex.: Y", "напр. Y", "例如 Y"}},
    {Text::Ramp,
     {"Ramp (ms)", "Transition (ms)", "Übergang (ms)", "Transición (ms)", "Transizione (ms)", "Transição (ms)",
      "Переход (мс)",
      "过渡时间（毫秒）"}},
    {Text::RampHelp,
     {"the gyro eases to each level's speed over this time, like the game's zoom\n"
      "animation. Applies on save.",
      "le gyro passe en douceur à la vitesse de chaque niveau sur cette durée, comme l'animation\n"
      "de zoom du jeu. Appliqué à l'enregistrement.",
      "das Gyro geht über diese Zeit sanft zur Geschwindigkeit jeder Stufe über, wie die Zoom-Animation\n"
      "des Spiels. Wird beim Speichern übernommen.",
      "el giroscopio pasa suavemente a la velocidad de cada nivel durante este tiempo, como la animación\n"
      "de zoom del juego. Se aplica al guardar.",
      "il giroscopio passa gradualmente alla velocità di ogni livello in questo tempo, come l'animazione\n"
      "di zoom del gioco. Si applica al salvataggio.",
      "o giroscópio passa suavemente à velocidade de cada nível nesse tempo, como a animação\n"
      "de zoom do jogo. Aplicado ao salvar.",
      "за это время гироскоп плавно переходит к скорости каждого уровня, как анимация\nзума в игре. Применяется при "
      "сохранении.",
      "陀螺仪会在这段时间内平滑过渡到每个级别的速度，\n与游戏的缩放动画一致。保存后生效。"}},

    {Text::SecProfiles,
     {"Sensitivity profiles (optional: other gyro settings while aiming)",
      "Profils de sensibilité (facultatif : d'autres réglages gyro en visant)",
      "Empfindlichkeitsprofile (optional: andere Gyro-Einstellungen beim Zielen)",
      "Perfiles de sensibilidad (opcional: otros ajustes del giroscopio al apuntar)",
      "Profili di sensibilità (facoltativo: altre impostazioni del giroscopio mirando)",
      "Perfis de sensibilidade (opcional: outras configurações do giroscópio ao mirar)",
      "Профили чувствительности (необязательно: другие настройки гироскопа при прицеливании)",
      "灵敏度配置（可选：瞄准时使用另一套陀螺仪设置）"}},
    {Text::ProfileAds,
     {"ADS (aiming down sights)", "ADS (visée à la mire)", "ADS (Zielen über Kimme und Korn)",
      "ADS (apuntar con la mira)", "ADS (mira di precisione)", "ADS (mirar pela mira)",
      "ADS (прицеливание через прицел)",
      "ADS（开镜瞄准）"}},
    {Text::ProfileAltAds,
     {"ALT_ADS (second aim)", "ALT_ADS (seconde visée)", "ALT_ADS (zweites Zielen)", "ALT_ADS (segundo apuntado)",
      "ALT_ADS (seconda mira)", "ALT_ADS (segunda mira)",
      "ALT_ADS (второе прицеливание)",
      "ALT_ADS（第二种瞄准）"}},
    {Text::ProfileHelp,
     {"Extra sensitivity tab in the F10 panel (starts with the Exploration/ADS settings).\n"
      "A profile needs both its button and its mode. Applies on save.",
      "Onglet de sensibilité supplémentaire dans le panneau F10 (part des réglages Exploration/ADS).\n"
      "Un profil a besoin de son bouton et de son mode. Appliqué à l'enregistrement.",
      "Zusätzlicher Empfindlichkeits-Tab im F10-Panel (startet mit den Exploration/ADS-Einstellungen).\n"
      "Ein Profil braucht Taste und Modus. Wird beim Speichern übernommen.",
      "Pestaña de sensibilidad adicional en el panel F10 (parte de los ajustes de Exploration/ADS).\n"
      "Un perfil necesita su botón y su modo. Se aplica al guardar.",
      "Scheda di sensibilità aggiuntiva nel pannello F10 (parte dalle impostazioni Exploration/ADS).\n"
      "Un profilo richiede sia il pulsante sia la modalità. Si applica al salvataggio.",
      "Aba de sensibilidade extra no painel F10 (começa com as configurações de Exploration/ADS).\n"
      "Um perfil precisa do botão e do modo. Aplicado ao salvar.",
      "Дополнительная вкладка чувствительности на панели F10 (начинает с настроек Exploration/ADS).\nПрофилю нужны и "
      "кнопка, и режим. Применяется при сохранении.",
      "F10 面板中的额外灵敏度标签页（初始使用 Exploration/ADS 的设置）。\n配置需要同时指定按键和方式。保存后生效。"}},
    {Text::TriggerThreshold,
     {"Trigger threshold (%)", "Seuil de la gâchette (%)", "Trigger-Schwelle (%)", "Umbral del gatillo (%)",
      "Soglia del grilletto (%)", "Limiar do gatilho (%)",
      "Порог триггера (%)",
      "扳机阈值（%）"}},
    {Text::TriggerThresholdHelp,
     {"how far the trigger must be pulled to activate the profile.\n"
      "100 = only a full pull. Applies on save.",
      "course de la gâchette à partir de laquelle le profil s'active.\n"
      "100 = seulement enfoncée à fond. Appliqué à l'enregistrement.",
      "wie weit der Trigger gedrückt sein muss, um das Profil zu aktivieren.\n"
      "100 = nur ganz durchgedrückt. Wird beim Speichern übernommen.",
      "cuánto hay que apretar el gatillo para activar el perfil.\n"
      "100 = solo a fondo. Se aplica al guardar.",
      "quanto va premuto il grilletto per attivare il profilo.\n"
      "100 = solo a fondo corsa. Si applica al salvataggio.",
      "quanto é preciso apertar o gatilho para ativar o perfil.\n"
      "100 = somente até o fim. Aplicado ao salvar.",
      "насколько нужно нажать триггер, чтобы включить профиль.\n100 = только до упора. Применяется при сохранении.",
      "扳机需要按下多深才会启用此配置。\n100 = 必须按到底。保存后生效。"}},
    // The profile's own tab in GyroLib's panel (host.cpp, localize_sensitivity_profiles); %s = its label or its button.
    {Text::ProfileTabLabelDisabled,
     {"%s - disabled", "%s - désactivé", "%s - deaktiviert", "%s - desactivado", "%s - disattivato",
      "%s - desativado",
      "%s - выключен",
      "%s - 已停用"}},
    {Text::ProfileTabDisabled,
     {"Disabled. To use it configure 'Sensitivity profiles' in Gyro4All settings.",
      "Désactivé. Pour l'utiliser, configurez 'Profils de sensibilité' dans les Réglages de Gyro4All.",
      "Deaktiviert. Zum Verwenden 'Empfindlichkeitsprofile' in den Gyro4All-Einstellungen konfigurieren.",
      "Desactivado. Para usarlo, configura 'Perfiles de sensibilidad' en Ajustes de Gyro4All.",
      "Disattivato. Per usarlo, configura 'Profili di sensibilità' nelle Impostazioni di Gyro4All.",
      "Desativado. Para usá-lo, configure 'Perfis de sensibilidade' nas Configurações do Gyro4All.",
      "Выключен. Чтобы использовать, настройте 'Профили чувствительности' в настройках Gyro4All.",
      "已停用。如需使用，请在 Gyro4All 设置中配置'灵敏度配置'。"}},
    {Text::ProfileTabToggle,
     {"Pressing %s turns these settings on, pressing it again turns them off.",
      "Appuyer sur %s active ces réglages, appuyer à nouveau les désactive.",
      "%s drücken schaltet diese Einstellungen ein, erneutes Drücken schaltet sie aus.",
      "Pulsar %s activa estos ajustes; pulsarlo de nuevo los desactiva.",
      "Premere %s attiva queste impostazioni, premerlo di nuovo le disattiva.",
      "Pressionar %s ativa estas configurações; pressioná-lo de novo as desativa.",
      "Нажатие %s включает эти настройки, повторное нажатие выключает их.",
      "按 %s 启用这些设置，再按一次停用。"}},
    {Text::ProfileTabHold,
     {"These settings are used while %s is held.", "Ces réglages sont utilisés tant que %s est maintenu.",
      "Diese Einstellungen gelten, solange %s gehalten wird.",
      "Estos ajustes se usan mientras se mantiene pulsado %s.",
      "Queste impostazioni sono usate mentre %s è tenuto premuto.",
      "Estas configurações são usadas enquanto %s estiver pressionado.",
      "Эти настройки действуют, пока удерживается %s.",
      "按住 %s 时使用这些设置。"}},

    {Text::SecPacing,
     {"Sensor pacing", "Cadencement du capteur", "Sensor-Taktung", "Ritmo del sensor", "Cadenza del sensore",
      "Ritmo do sensor",
      "Синхронизация датчика",
      "传感器节奏"}},
    {Text::Pacing,
     {"Play each frame's own sensor time (sensor pacing)",
      "Rejouer le temps capteur propre à chaque image (cadencement du capteur)",
      "Die eigene Sensorzeit jedes Frames abspielen (Sensor-Taktung)",
      "Reproducir el tiempo de sensor de cada fotograma (ritmo del sensor)",
      "Riproduci il tempo del sensore di ogni fotogramma (cadenza del sensore)",
      "Reproduzir o tempo de sensor de cada quadro (ritmo do sensor)",
      "Воспроизводить время датчика каждого кадра (синхронизация датчика)",
      "按每帧自身的传感器时间播放（传感器节奏）"}},
    {Text::PacingHelp,
     {"turn by the motion over each frame's own length instead of the reports\n"
      "that happened to arrive in it (an even turn at a steady hand). Applies on save.",
      "tourne selon le mouvement sur la durée propre de chaque image plutôt que selon les rapports\n"
      "arrivés pendant celle-ci (une rotation régulière pour une main régulière). Appliqué à l'enregistrement.",
      "dreht um die Bewegung über die eigene Dauer jedes Frames statt um die Berichte,\n"
      "die zufällig darin ankamen (gleichmäßiges Drehen bei ruhiger Hand). Wird beim Speichern übernommen.",
      "gira según el movimiento durante la duración de cada fotograma en lugar de los informes\n"
      "que llegaron en él (un giro uniforme con un pulso estable). Se aplica al guardar.",
      "gira secondo il movimento lungo la durata di ogni fotogramma invece dei rapporti\n"
      "arrivati durante esso (una rotazione regolare con una mano ferma). Si applica al salvataggio.",
      "gira conforme o movimento ao longo da duração de cada quadro em vez dos relatórios\n"
      "que chegaram nele (um giro uniforme com a mão firme). Aplicado ao salvar.",
      "поворачивает по движению за собственную длительность каждого кадра, а не по отчётам,\nкоторые успели в него "
      "попасть (ровный поворот при ровном движении руки). Применяется при сохранении.",
      "按每帧自身时长内的动作来转动，而不是按恰好在该帧\n到达的数据（手部动作稳定时转动更均匀）。保存后生效。"}},
    {Text::PacingDelay,
     {"Pacing delay (us, -1 = auto)", "Délai de cadencement (µs, -1 = auto)", "Taktungsverzögerung (µs, -1 = auto)",
      "Retardo del ritmo (µs, -1 = auto)", "Ritardo della cadenza (µs, -1 = auto)", "Atraso do ritmo (µs, -1 = auto)",
      "Задержка (мкс, -1 = авто)",
      "节奏延迟（微秒，-1 = 自动）"}},
    {Text::PacingDelayHelp,
     {"how far behind the frame the motion is played.\n-1 = automatic, 0 = none. Applies on save.",
      "de combien le mouvement est joué en retard sur l'image.\n-1 = automatique, 0 = aucun. Appliqué à "
      "l'enregistrement.",
      "wie weit hinter dem Frame die Bewegung abgespielt wird.\n-1 = automatisch, 0 = keine. Wird beim Speichern "
      "übernommen.",
      "cuánto por detrás del fotograma se reproduce el movimiento.\n-1 = automático, 0 = ninguno. Se aplica al "
      "guardar.",
      "quanto in ritardo rispetto al fotogramma viene riprodotto il movimento.\n-1 = automatico, 0 = nessuno. Si "
      "applica al salvataggio.",
      "quanto atrás do quadro o movimento é reproduzido.\n-1 = automático, 0 = nenhum. Aplicado ao salvar.",
      "насколько движение воспроизводится позже кадра.\n-1 = автоматически, 0 = без задержки. Применяется при "
      "сохранении.",
      "动作比画面帧晚多少播放。\n-1 = 自动，0 = 无延迟。保存后生效。"}},

    {Text::SecNotices, {"Notices", "Notifications", "Hinweise", "Avisos", "Avvisi", "Avisos", "Уведомления", "通知"}},
    {Text::OnScreenNotices,
     {"On-screen notices", "Notifications à l'écran", "Hinweise auf dem Bildschirm", "Avisos en pantalla",
      "Avvisi a schermo", "Avisos na tela",
      "Уведомления на экране",
      "屏幕通知"}},
    {Text::NoticesHelp,
     {"Gyro4All's notices go to the log only.", "les notifications de Gyro4All vont seulement dans le journal.",
      "Hinweise von Gyro4All nur im Log.", "los avisos de Gyro4All solo van al registro.",
      "gli avvisi di Gyro4All vanno solo nel log.", "os avisos do Gyro4All vão só para o log.",
      "уведомления Gyro4All попадают только в журнал.",
      "Gyro4All 的通知只写入日志。"}},
};

// Every Text has its row, in enum order, and no language is left empty.
constexpr bool rows_complete() {
    if (sizeof(kRows) / sizeof(kRows[0]) != size_t(Text::Count)) return false;
    for (size_t i = 0; i < size_t(Text::Count); ++i) {
        if (kRows[i].id != Text(i)) return false;
        for (const char* t : kRows[i].text)
            if (!t || !*t) return false;
    }
    return true;
}
static_assert(rows_complete(), "settings_text: one row per Text, in enum order, with every language filled");

// GyroLib's language code -> column; unknown or null -> English.
inline int language_index(const char* code) {
    if (code)
        for (int i = 0; i < kLanguageCount; ++i)
            if (std::strcmp(code, kLanguageCodes[i]) == 0) return i;
    return 0;
}

inline const char* text(Text id, int language) {
    return kRows[size_t(id)].text[language >= 0 && language < kLanguageCount ? language : 0];
}

}  // namespace g4a::settings_text
