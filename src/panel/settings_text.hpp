// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The Gyro4All settings window's texts in GyroLib's panel languages (gl_set_language / gl_get_language: en, fr, de,
// es, it, pt). The window follows the language the player picked in GyroLib's panel; settings_ui.cpp reads it once per
// frame. One row per text, the six languages side by side, so a missing translation shows in review (and the
// static_assert below refuses an empty one). Terms follow GyroLib's own localization/*.json (gyro / giroscopio /
// giroscópio, flick stick, hold / toggle, "Adapt to Zoom"). INI keys, INI values and button names (LT, Cross,
// Triangle...) stay untranslated, as GyroLib keeps its button names. Only Latin-1 characters: the panel's default
// vector font is the one GyroLib's translated panel uses, and its curly quotes would not render.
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

inline constexpr int kLanguageCount = 6;
// GyroLib's codes, in the column order of kRows.
inline constexpr const char* kLanguageCodes[kLanguageCount] = {"en", "fr", "de", "es", "it", "pt"};

struct Row {
    Text id;
    const char* text[kLanguageCount];  // en, fr, de, es, it, pt
};

// Help texts that document one INI key are shown as "<key>: <text>" (settings_ui.cpp): the key isn't part of them.
inline constexpr Row kRows[] = {
    {Text::Title,
     {"Gyro4All settings", "Réglages de Gyro4All", "Gyro4All-Einstellungen", "Ajustes de Gyro4All",
      "Impostazioni di Gyro4All", "Configurações do Gyro4All"}},
    {Text::ResetTo,
     {"Reset to default (%s)", "Rétablir la valeur par défaut (%s)", "Auf Standard zurücksetzen (%s)",
      "Restablecer el valor predeterminado (%s)", "Ripristina il valore predefinito (%s)",
      "Redefinir para o padrão (%s)"}},
    {Text::Empty, {"empty", "vide", "leer", "vacío", "vuoto", "vazio"}},
    {Text::ActivationButton,
     {"(activation button)", "(bouton d'activation)", "(Aktivierungstaste)", "(botón de activación)",
      "(pulsante di attivazione)", "(botão de ativação)"}},
    {Text::NeedsButton,
     {"(needs a button)", "(nécessite un bouton)", "(braucht eine Taste)", "(necesita un botón)",
      "(serve un pulsante)", "(precisa de um botão)"}},
    {Text::Hold, {"Hold", "Maintenir", "Halten", "Mantener", "Tieni premuto", "Segurar"}},
    {Text::Toggle, {"Toggle", "Basculer", "Umschalten", "Alternar", "Alterna", "Alternar"}},
    {Text::RestartToApply,
     {"Restart the game to apply.", "Redémarrez le jeu pour l'appliquer.", "Zum Übernehmen das Spiel neu starten.",
      "Reinicia el juego para aplicarlo.", "Riavvia il gioco per applicarlo.", "Reinicie o jogo para aplicar."}},

    {Text::SecGyroOff,
     {"Gyro off while held", "Gyro coupé pendant l'appui", "Gyro aus, solange gehalten",
      "Giroscopio desactivado al mantener", "Giroscopio disattivato tenendo premuto",
      "Giroscópio desligado ao segurar"}},
    {Text::Buttons, {"Buttons", "Boutons", "Tasten", "Botones", "Pulsanti", "Botões"}},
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
      "Up Down Left Right Touchpad. Aplicado ao salvar."}},
    {Text::GyroOffHint,
     {"Comma-separated (e.g. Triangle)", "Séparés par des virgules (ex. Triangle)", "Kommagetrennt (z. B. Triangle)",
      "Separados por comas (p. ej., Triangle)", "Separati da virgole (es. Triangle)",
      "Separados por vírgula (ex.: Triangle)"}},
    {Text::GyroOffHold,
     {"Hold time (ms)", "Durée d'appui (ms)", "Haltezeit (ms)", "Tiempo de pulsación (ms)", "Tempo di pressione (ms)",
      "Tempo de pressão (ms)"}},
    {Text::GyroOffHoldHelp,
     {"how long a button must be held before the gyro stops.\n0 = at once. Applies on save.",
      "durée pendant laquelle un bouton doit être maintenu avant que le gyro s'arrête.\n0 = aussitôt. Appliqué à "
      "l'enregistrement.",
      "wie lange eine Taste gehalten werden muss, bevor das Gyro stoppt.\n0 = sofort. Wird beim Speichern übernommen.",
      "cuánto hay que mantener un botón antes de que el giroscopio se detenga.\n0 = al instante. Se aplica al guardar.",
      "per quanto tempo tenere premuto un pulsante prima che il giroscopio si fermi.\n0 = subito. Si applica al "
      "salvataggio.",
      "por quanto tempo um botão deve ser segurado antes de o giroscópio parar.\n0 = na hora. Aplicado ao salvar."}},

    {Text::SecControllerEmulation,
     {"Controller emulation", "Émulation de manette", "Controller-Emulation", "Emulación de mando",
      "Emulazione del controller", "Emulação de controle"}},
    {Text::XInputLabel,
     {"XInput controller emulation", "Émulation de manette XInput", "XInput-Controller-Emulation",
      "Emulación de mando XInput", "Emulazione controller XInput", "Emulação de controle XInput"}},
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
      "Reinicie o jogo para aplicar."}},
    {Text::Off, {"Off", "Désactivé", "Aus", "Desactivado", "Disattivato", "Desligado"}},
    {Text::Auto, {"Auto", "Auto", "Auto", "Auto", "Auto", "Auto"}},
    {Text::Always, {"Always", "Toujours", "Immer", "Siempre", "Sempre", "Sempre"}},
    {Text::NintendoLabels,
     {"Swap A/B and X/Y (Nintendo layout)", "Inverser A/B et X/Y (disposition Nintendo)",
      "A/B und X/Y tauschen (Nintendo-Layout)", "Intercambiar A/B y X/Y (distribución Nintendo)",
      "Scambia A/B e X/Y (layout Nintendo)", "Trocar A/B e X/Y (layout Nintendo)"}},
    {Text::NintendoHelp,
     {"face buttons by label, not position (Nintendo A = Xbox A).",
      "boutons de façade selon leur nom, pas leur position (A Nintendo = A Xbox).",
      "Aktionstasten nach Beschriftung, nicht nach Position (Nintendo A = Xbox A).",
      "botones frontales por su letra, no por su posición (A de Nintendo = A de Xbox).",
      "pulsanti frontali per etichetta, non per posizione (A Nintendo = A Xbox).",
      "botões frontais pela letra, não pela posição (A da Nintendo = A do Xbox)."}},
    {Text::TouchpadBack,
     {"Touchpad click also presses View (Back)", "Le clic du pavé tactile appuie aussi sur View (Back)",
      "Touchpad-Klick drückt auch View (Back)", "El clic del panel táctil también pulsa View (Back)",
      "Il clic del touchpad preme anche View (Back)", "O clique do touchpad também aperta View (Back)"}},
    {Text::TouchpadBackHelp,
     {"the DualSense touchpad click acts as the Create/View button.",
      "le clic du pavé tactile de la DualSense agit comme le bouton Create/View.",
      "der Touchpad-Klick des DualSense wirkt als Create/View-Taste.",
      "el clic del panel táctil del DualSense actúa como el botón Create/View.",
      "il clic del touchpad del DualSense funziona come il pulsante Create/View.",
      "o clique do touchpad do DualSense funciona como o botão Create/View."}},
    {Text::DualSenseAsDs4,
     {"Show the DualSense to the game as a DualShock 4", "Présenter la DualSense au jeu comme une DualShock 4",
      "DualSense dem Spiel als DualShock 4 zeigen", "Mostrar el DualSense al juego como un DualShock 4",
      "Mostra il DualSense al gioco come un DualShock 4", "Mostrar o DualSense ao jogo como um DualShock 4"}},
    {Text::DualSenseAsDs4Help,
     {"for games that support the DualShock 4 but not the DualSense. The game's profile may set it.",
      "pour les jeux qui gèrent la DualShock 4 mais pas la DualSense. Le profil du jeu peut le définir.",
      "für Spiele, die den DualShock 4 unterstützen, aber nicht den DualSense. Das Spielprofil kann es setzen.",
      "para juegos que admiten el DualShock 4 pero no el DualSense. El perfil del juego puede fijarlo.",
      "per i giochi che supportano il DualShock 4 ma non il DualSense. Il profilo del gioco può impostarlo.",
      "para jogos que suportam o DualShock 4 mas não o DualSense. O perfil do jogo pode defini-lo."}},

    {Text::SecFlickStick, {"Flick stick", "Flick stick", "Flick Stick", "Flick stick", "Flick stick", "Flick stick"}},
    {Text::NativeFlick,
     {"Flick stick with the game's own PlayStation support", "Flick stick avec la prise en charge PlayStation du jeu",
      "Flick Stick mit der eigenen PlayStation-Unterstützung des Spiels",
      "Flick stick con el soporte de PlayStation propio del juego", "Flick stick con il supporto PlayStation del gioco",
      "Flick stick com o suporte a PlayStation do próprio jogo"}},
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
      "mantendo os ícones de PlayStation. Aplicado ao salvar."}},

    {Text::SecStickCamera,
     {"Stick camera", "Caméra au stick", "Stick-Kamera", "Cámara con stick", "Visuale con lo stick",
      "Câmera pelo stick"}},
    {Text::StickCamera,
     {"Stick camera (right stick turns the camera itself)", "Caméra au stick (le stick droit tourne lui-même la caméra)",
      "Stick-Kamera (der rechte Stick dreht die Kamera selbst)",
      "Cámara con stick (el stick derecho gira la cámara directamente)",
      "Visuale con lo stick (lo stick destro gira direttamente la visuale)",
      "Câmera pelo stick (o stick direito gira a câmera diretamente)"}},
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
      "Ligar ou desligar exige reiniciar; os valores abaixo são aplicados ao salvar."}},
    {Text::SpeedYaw,
     {"Speed (yaw, deg/s)", "Vitesse (horizontale, °/s)", "Geschwindigkeit (horizontal, °/s)",
      "Velocidad (horizontal, °/s)", "Velocità (orizzontale, °/s)", "Velocidade (horizontal, °/s)"}},
    {Text::SpeedPitch,
     {"Speed (pitch, deg/s)", "Vitesse (verticale, °/s)", "Geschwindigkeit (vertikal, °/s)",
      "Velocidad (vertical, °/s)", "Velocità (verticale, °/s)", "Velocidade (vertical, °/s)"}},
    {Text::Deadzone,
     {"Deadzone (%)", "Zone morte (%)", "Totzone (%)", "Zona muerta (%)", "Zona morta (%)", "Zona morta (%)"}},
    {Text::ResponseCurve,
     {"Response curve", "Courbe de réponse", "Reaktionskurve", "Curva de respuesta", "Curva di risposta",
      "Curva de resposta"}},
    {Text::Edge, {"Edge (%)", "Bord (%)", "Rand (%)", "Borde (%)", "Bordo (%)", "Borda (%)"}},
    {Text::EdgeSpeed,
     {"Edge speed (deg/s)", "Vitesse au bord (°/s)", "Randgeschwindigkeit (°/s)", "Velocidad en el borde (°/s)",
      "Velocità al bordo (°/s)", "Velocidade na borda (°/s)"}},
    {Text::EdgeRamp,
     {"Edge ramp (ms)", "Montée au bord (ms)", "Rand-Anstieg (ms)", "Rampa en el borde (ms)", "Rampa al bordo (ms)",
      "Rampa na borda (ms)"}},
    {Text::InvertY, {"Invert Y", "Inverser Y", "Y invertieren", "Invertir Y", "Inverti Y", "Inverter Y"}},
    {Text::PassHint,
     {"Pass buttons, comma-separated (e.g. RB,LB)", "Boutons qui rendent le stick, séparés par des virgules (ex. RB,LB)",
      "Tasten, die den Stick freigeben, kommagetrennt (z. B. RB,LB)",
      "Botones que devuelven el stick, separados por comas (p. ej., RB,LB)",
      "Pulsanti che restituiscono lo stick, separati da virgole (es. RB,LB)",
      "Botões que devolvem o stick, separados por vírgula (ex.: RB,LB)"}},
    {Text::PassHelp,
     {"held +200 ms, they give the right stick back to the game\n(weapon wheels). Applies on save.",
      "maintenus plus de 200 ms, ils rendent le stick droit au jeu\n(roues d'armes). Appliqué à l'enregistrement.",
      "länger als 200 ms gehalten, geben sie den rechten Stick an das Spiel zurück\n"
      "(Waffenräder). Wird beim Speichern übernommen.",
      "mantenidos más de 200 ms, devuelven el stick derecho al juego\n(ruedas de armas). Se aplica al guardar.",
      "tenuti premuti oltre 200 ms, restituiscono lo stick destro al gioco\n(ruote delle armi). Si applica al "
      "salvataggio.",
      "segurados por mais de 200 ms, devolvem o stick direito ao jogo\n(rodas de armas). Aplicado ao salvar."}},

    {Text::SecStickFallback,
     {"Stick fallback", "Repli sur le stick", "Stick-Ersatz", "Respaldo por stick", "Ripiego sullo stick",
      "Alternativa pelo stick"}},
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
      "nesses jogos. Reinicie o jogo para aplicar."}},

    {Text::SecZoom,
     {"Zoom compensation", "Compensation du zoom", "Zoom-Ausgleich", "Compensación del zoom",
      "Compensazione dello zoom", "Compensação de zoom"}},
    {Text::ZoomAdaptNote,
     {"Switch \"Adapt to Zoom\" on in the F10 panel's main tab (the ADS tabs inherit it).",
      "Activez « Adapter au zoom » dans l'onglet principal du panneau F10 (les onglets ADS en héritent).",
      "\"An Zoom anpassen\" im Haupttab des F10-Panels einschalten (die ADS-Tabs übernehmen es).",
      "Activa \"Adaptar al zoom\" en la pestaña principal del panel F10 (las pestañas ADS lo heredan).",
      "Attiva \"Adatta allo zoom\" nella scheda principale del pannello F10 (le schede ADS lo ereditano).",
      "Ative \"Adaptar ao zoom\" na aba principal do painel F10 (as abas ADS herdam a opção)."}},
    {Text::UnzoomedFov,
     {"Unzoomed FOV (horizontal degrees)", "FOV sans zoom (degrés horizontaux)", "FOV ohne Zoom (horizontale Grad)",
      "FOV sin zoom (grados horizontales)", "FOV senza zoom (gradi orizzontali)", "FOV sem zoom (graus horizontais)"}},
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
      "Aplicado ao salvar."}},
    {Text::ZeroAuto, {"0 = auto", "0 = auto", "0 = automatisch", "0 = auto", "0 = auto", "0 = auto"}},
    {Text::Strength,
     {"Strength (%)", "Intensité (%)", "Stärke (%)", "Intensidad (%)", "Intensità (%)", "Intensidade (%)"}},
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
      "Aplicado ao salvar."}},
    {Text::FovSource,
     {"FOV source", "Source du FOV", "FOV-Quelle", "Origen del FOV", "Origine del FOV", "Origem do FOV"}},
    {Text::SourceAuto,
     {"Auto (the game's FOV where Gyro4All reads it)", "Auto (le FOV du jeu là où Gyro4All le lit)",
      "Auto (das FOV des Spiels, wo Gyro4All es liest)", "Auto (el FOV del juego donde Gyro4All lo lee)",
      "Auto (il FOV del gioco dove Gyro4All lo legge)", "Auto (o FOV do jogo onde o Gyro4All o lê)"}},
    {Text::SourceManual,
     {"Manual (the levels below)", "Manuel (les niveaux ci-dessous)", "Manuell (die Stufen unten)",
      "Manual (los niveles de abajo)", "Manuale (i livelli qui sotto)", "Manual (os níveis abaixo)"}},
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
      "suas miras). Aplicado ao salvar."}},
    {Text::AimButton,
     {"Aim button", "Bouton de visée", "Ziel-Taste", "Botón de apuntar", "Pulsante di mira", "Botão de mirar"}},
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
      "Segurado (ou alternado), seleciona o primeiro nível de zoom abaixo. Aplicado ao salvar."}},
    {Text::NextZoom,
     {"Next zoom level", "Niveau de zoom suivant", "Nächste Zoomstufe", "Siguiente nivel de zoom",
      "Livello di zoom successivo", "Próximo nível de zoom"}},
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
      "soltar o botão de mirar ou apertar um botão de redefinição. Aplicado ao salvar."}},
    {Text::ZoomLevels,
     {"Zoom levels (horizontal degrees, comma-separated)",
      "Niveaux de zoom (degrés horizontaux, séparés par des virgules)", "Zoomstufen (horizontale Grad, kommagetrennt)",
      "Niveles de zoom (grados horizontales, separados por comas)",
      "Livelli di zoom (gradi orizzontali, separati da virgole)",
      "Níveis de zoom (graus horizontais, separados por vírgula)"}},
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
      "Comparado com o FOV sem zoom acima. Aplicado ao salvar."}},
    {Text::EgLevels,
     {"e.g. 55,30,15", "ex. 55,30,15", "z. B. 55,30,15", "p. ej., 55,30,15", "es. 55,30,15", "ex.: 55,30,15"}},
    {Text::RememberLevel,
     {"Remember the last zoom level", "Mémoriser le dernier niveau de zoom", "Letzte Zoomstufe merken",
      "Recordar el último nivel de zoom", "Ricorda l'ultimo livello di zoom", "Lembrar o último nível de zoom"}},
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
      "de cada arma) em vez do primeiro. Aplicado ao salvar."}},
    {Text::ResetButtons,
     {"Reset buttons (usually the weapon switch)", "Boutons de réinitialisation (souvent le changement d'arme)",
      "Zurücksetzen-Tasten (meist der Waffenwechsel)", "Botones de reinicio (normalmente el cambio de arma)",
      "Pulsanti di ripristino (di solito il cambio arma)", "Botões de redefinição (geralmente a troca de arma)"}},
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
      "ou Y,Left,Right). Aplicado ao salvar."}},
    {Text::EgY, {"e.g. Y", "ex. Y", "z. B. Y", "p. ej., Y", "es. Y", "ex.: Y"}},
    {Text::Ramp,
     {"Ramp (ms)", "Transition (ms)", "Übergang (ms)", "Transición (ms)", "Transizione (ms)", "Transição (ms)"}},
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
      "de zoom do jogo. Aplicado ao salvar."}},

    {Text::SecProfiles,
     {"Sensitivity profiles (optional: other gyro settings while aiming)",
      "Profils de sensibilité (facultatif : d'autres réglages gyro en visant)",
      "Empfindlichkeitsprofile (optional: andere Gyro-Einstellungen beim Zielen)",
      "Perfiles de sensibilidad (opcional: otros ajustes del giroscopio al apuntar)",
      "Profili di sensibilità (facoltativo: altre impostazioni del giroscopio mirando)",
      "Perfis de sensibilidade (opcional: outras configurações do giroscópio ao mirar)"}},
    {Text::ProfileAds,
     {"ADS (aiming down sights)", "ADS (visée à la mire)", "ADS (Zielen über Kimme und Korn)",
      "ADS (apuntar con la mira)", "ADS (mira di precisione)", "ADS (mirar pela mira)"}},
    {Text::ProfileAltAds,
     {"ALT_ADS (second aim)", "ALT_ADS (seconde visée)", "ALT_ADS (zweites Zielen)", "ALT_ADS (segundo apuntado)",
      "ALT_ADS (seconda mira)", "ALT_ADS (segunda mira)"}},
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
      "Um perfil precisa do botão e do modo. Aplicado ao salvar."}},
    {Text::TriggerThreshold,
     {"Trigger threshold (%)", "Seuil de la gâchette (%)", "Trigger-Schwelle (%)", "Umbral del gatillo (%)",
      "Soglia del grilletto (%)", "Limiar do gatilho (%)"}},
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
      "100 = somente até o fim. Aplicado ao salvar."}},
    // The profile's own tab in GyroLib's panel (host.cpp, localize_sensitivity_profiles); %s = its label or its button.
    {Text::ProfileTabLabelDisabled,
     {"%s - disabled", "%s - désactivé", "%s - deaktiviert", "%s - desactivado", "%s - disattivato",
      "%s - desativado"}},
    {Text::ProfileTabDisabled,
     {"Disabled. To use it configure 'Sensitivity profiles' in Gyro4All settings.",
      "Désactivé. Pour l'utiliser, configurez 'Profils de sensibilité' dans les Réglages de Gyro4All.",
      "Deaktiviert. Zum Verwenden 'Empfindlichkeitsprofile' in den Gyro4All-Einstellungen konfigurieren.",
      "Desactivado. Para usarlo, configura 'Perfiles de sensibilidad' en Ajustes de Gyro4All.",
      "Disattivato. Per usarlo, configura 'Profili di sensibilità' nelle Impostazioni di Gyro4All.",
      "Desativado. Para usá-lo, configure 'Perfis de sensibilidade' nas Configurações do Gyro4All."}},
    {Text::ProfileTabToggle,
     {"Pressing %s turns these settings on, pressing it again turns them off.",
      "Appuyer sur %s active ces réglages, appuyer à nouveau les désactive.",
      "%s drücken schaltet diese Einstellungen ein, erneutes Drücken schaltet sie aus.",
      "Pulsar %s activa estos ajustes; pulsarlo de nuevo los desactiva.",
      "Premere %s attiva queste impostazioni, premerlo di nuovo le disattiva.",
      "Pressionar %s ativa estas configurações; pressioná-lo de novo as desativa."}},
    {Text::ProfileTabHold,
     {"These settings are used while %s is held.", "Ces réglages sont utilisés tant que %s est maintenu.",
      "Diese Einstellungen gelten, solange %s gehalten wird.",
      "Estos ajustes se usan mientras se mantiene pulsado %s.",
      "Queste impostazioni sono usate mentre %s è tenuto premuto.",
      "Estas configurações são usadas enquanto %s estiver pressionado."}},

    {Text::SecPacing,
     {"Sensor pacing", "Cadencement du capteur", "Sensor-Taktung", "Ritmo del sensor", "Cadenza del sensore",
      "Ritmo do sensor"}},
    {Text::Pacing,
     {"Play each frame's own sensor time (sensor pacing)",
      "Rejouer le temps capteur propre à chaque image (cadencement du capteur)",
      "Die eigene Sensorzeit jedes Frames abspielen (Sensor-Taktung)",
      "Reproducir el tiempo de sensor de cada fotograma (ritmo del sensor)",
      "Riproduci il tempo del sensore di ogni fotogramma (cadenza del sensore)",
      "Reproduzir o tempo de sensor de cada quadro (ritmo do sensor)"}},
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
      "que chegaram nele (um giro uniforme com a mão firme). Aplicado ao salvar."}},
    {Text::PacingDelay,
     {"Pacing delay (us, -1 = auto)", "Délai de cadencement (µs, -1 = auto)", "Taktungsverzögerung (µs, -1 = auto)",
      "Retardo del ritmo (µs, -1 = auto)", "Ritardo della cadenza (µs, -1 = auto)", "Atraso do ritmo (µs, -1 = auto)"}},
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
      "quanto atrás do quadro o movimento é reproduzido.\n-1 = automático, 0 = nenhum. Aplicado ao salvar."}},

    {Text::SecNotices, {"Notices", "Notifications", "Hinweise", "Avisos", "Avvisi", "Avisos"}},
    {Text::OnScreenNotices,
     {"On-screen notices", "Notifications à l'écran", "Hinweise auf dem Bildschirm", "Avisos en pantalla",
      "Avvisi a schermo", "Avisos na tela"}},
    {Text::NoticesHelp,
     {"Gyro4All's notices go to the log only.", "les notifications de Gyro4All vont seulement dans le journal.",
      "Hinweise von Gyro4All nur im Log.", "los avisos de Gyro4All solo van al registro.",
      "gli avvisi di Gyro4All vanno solo nel log.", "os avisos do Gyro4All vão só para o log."}},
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
