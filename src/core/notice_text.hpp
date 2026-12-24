// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// The on-screen notices' texts (notify::show) in GyroLib's panel languages, in the column order of the settings window's
// texts (settings_text.hpp: en, fr, de, es, it, pt, ru, zh-CN). The notices follow the language of GyroLib's panel (host.cpp sets it
// every frame; Windows' display language before GyroLib has started). One row per notice, the eight languages side by side,
// like settings_text.hpp. Arguments are std::format fields ("{}", "{:.0f}"): every language has the same fields in the
// same order (static_assert below), and text<>() checks the number of arguments at compile time, so a translation can't
// throw at run time. INI keys and values, file names and key names stay untranslated. Terms follow GyroLib's own
// localization/*.json (gyro / giroscopio / giroscópio, "Recalibrate gyro").
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace gyro4all::notice {

enum class Id : uint16_t {
    // core
    VcRuntimeSystem,
    VcRuntimeGame,
    DriftMarkSaved,
    DualSenseAsXboxForNow,
    DualSenseNotDs4,
    ReconnectedUncalibrated,
    SteamInputOfficialLayout,
    NoCameraNoFallback,
    FallbackTestStick,
    FallbackTestDirect,
    XInputShown,
    XInputStopped,
    XInputStoppedXbox,
    XInputStoppedSteam,
    XInputStoppedRealPad,
    XInputStoppedNoSlot,
    // probes of every engine
    ProbeCancelled,
    ProbeStopped,
    ProbeWriteFailed,
    ProbeCameraAdded,
    // Unity
    UnityCameraUnreachable,
    UnityRuntimeUnreadable,
    UnityRuntimeMissing,
    UnityProfileNotFollowed,
    UnityCameraRebuilt,
    UnityFixedCamera,
    UnityCameraBack,
    UnityNoMouseCapture,
    UnityProfileNoCamera,
    UnityNoMainCamera,
    UnityProbeSuggested,
    UnityProbeNoValue,
    UnityProbeNoCamera,
    UnityProbeNotAimable,
    UnityProbeCantRun,
    UnityProbeCamerasDumped,
    UnityProbeDontTouch,
    UnityProbeLetGo,
    UnityProbePaused,
    UnityAxisPitch,
    UnityAxisYaw,
    UnityProbeScan,
    UnityProbeNudging,
    UnityProbePickQuiet,
    UnityProbePick,
    UnityProbeHeadQuiet,
    UnityProbeHead,
    UnityProbeTurnDone,
    UnityProbeUpDown,
    UnityProbeTurnMore,
    UnityProbeTurn,
    UnityProbeTestingValue,
    UnityProbeTestingCamera,
    UnityProbeTestingBody,
    UnityProbeTestingTransform,
    UnityProbeCancelKey,
    // Unreal
    UeProbeOnNotMoving,
    UeCameraIgnoresGyro,
    UeProfileNotFollowed,
    UeUnsupported,
    UeDiffNeedTwo,
    UeDiffGuess,
    UeDiffNoRotation,
    UeProbeTesting,
    UeProbeTestingSecond,
    UeProbeSecondRound,
    UeProbePaused,
    UeProbeCapturesDone,
    UeProbeYawFound,
    UeCameraAdded,
    UeCameraInProfile,
    UePitchAdded,
    UePitchWriteFailed,
    UeProfileCreated,
    UeProfileSuggested,
    UeProbeTurnedOff,
    UeProbeSetOff,
    UeNoRotationMoved,
    UeUnverifiedGuess,
    UeNoneMoved,
    UeCaptureNotCompared,
    UeCaptureDone,
    UeCaptureNoNew,
    UeProbeReady,
    UeAutoProbe,
    UeCancelKey,
    // Godot
    GodotSearching,
    GodotPitchMissing,
    Count
};

inline constexpr int kLanguageCount = 8;  // settings_text::kLanguageCount (host.cpp checks they match)
inline constexpr int kChinese = 7;        // the zh-CN column

struct Row {
    Id id;
    const wchar_t* text[kLanguageCount];  // en, fr, de, es, it, pt, ru, zh-CN
};

// One idea per line: notify wraps long lines to the game window's width.
inline constexpr Row kRows[] = {
    // --- core
    {Id::VcRuntimeSystem,
     {L"Gyro4All: gyro disabled for this session.\nWindows' Visual C++ runtime is too old for GyroLib (it would crash the "
      L"game).\nFix: install the latest Microsoft Visual C++ Redistributable ({}), then restart the game.",
      L"Gyro4All : gyroscope désactivé pour cette session.\nLe runtime Visual C++ de Windows est trop ancien pour GyroLib (il "
      L"ferait planter le jeu).\nSolution : installez le dernier Microsoft Visual C++ Redistributable ({}), puis relancez le jeu.",
      L"Gyro4All: Gyro für diese Sitzung deaktiviert.\nDie Visual-C++-Laufzeit von Windows ist zu alt für GyroLib (das Spiel "
      L"würde abstürzen).\nLösung: das neueste Microsoft Visual C++ Redistributable ({}) installieren und das Spiel neu starten.",
      L"Gyro4All: giroscopio desactivado en esta sesión.\nEl runtime de Visual C++ de Windows es demasiado antiguo para GyroLib "
      L"(el juego se cerraría).\nSolución: instala el último Microsoft Visual C++ Redistributable ({}) y reinicia el juego.",
      L"Gyro4All: giroscopio disattivato per questa sessione.\nIl runtime Visual C++ di Windows è troppo vecchio per GyroLib "
      L"(il gioco andrebbe in crash).\nSoluzione: installa l'ultimo Microsoft Visual C++ Redistributable ({}), poi riavvia il gioco.",
      L"Gyro4All: giroscópio desativado nesta sessão.\nO runtime Visual C++ do Windows é antigo demais para o GyroLib (o jogo "
      L"travaria).\nSolução: instale o Microsoft Visual C++ Redistributable mais recente ({}) e reinicie o jogo.",
      L"Gyro4All: гироскоп отключён на этот сеанс.\nСреда выполнения Visual C++ в Windows слишком старая для GyroLib "
      L"(игра бы вылетела).\nРешение: установите последнюю версию Microsoft Visual C++ Redistributable ({}) и "
      L"перезапустите игру.",
      L"Gyro4All：本次运行已停用陀螺仪。\nWindows 的 Visual C++ 运行库版本太旧，无法运行 GyroLib（会导致游戏崩溃）。"
      L"\n解决方法：安装最新的 Microsoft Visual C++ Redistributable（{}），然后重启游戏。"}},
    {Id::VcRuntimeGame,
     {L"Gyro4All: gyro disabled for this session.\nThis game ships an old Visual C++ runtime that would crash GyroLib.\nFix: in "
      L"the game's Binaries\\Win64 folder, rename {} (e.g. add .bak), then restart the game. Details in Gyro4All.log.",
      L"Gyro4All : gyroscope désactivé pour cette session.\nCe jeu fournit un ancien runtime Visual C++ qui ferait planter "
      L"GyroLib.\nSolution : dans le dossier Binaries\\Win64 du jeu, renommez {} (par ex. ajoutez .bak), puis relancez le jeu. "
      L"Détails dans Gyro4All.log.",
      L"Gyro4All: Gyro für diese Sitzung deaktiviert.\nDieses Spiel bringt eine alte Visual-C++-Laufzeit mit, die GyroLib "
      L"abstürzen ließe.\nLösung: im Ordner Binaries\\Win64 des Spiels {} umbenennen (z. B. .bak anhängen) und das Spiel neu "
      L"starten. Details in Gyro4All.log.",
      L"Gyro4All: giroscopio desactivado en esta sesión.\nEste juego trae un runtime de Visual C++ antiguo que haría fallar a "
      L"GyroLib.\nSolución: en la carpeta Binaries\\Win64 del juego, renombra {} (p. ej. añade .bak) y reinicia el juego. "
      L"Detalles en Gyro4All.log.",
      L"Gyro4All: giroscopio disattivato per questa sessione.\nQuesto gioco include un vecchio runtime Visual C++ che farebbe "
      L"andare in crash GyroLib.\nSoluzione: nella cartella Binaries\\Win64 del gioco, rinomina {} (ad es. aggiungi .bak), poi "
      L"riavvia il gioco. Dettagli in Gyro4All.log.",
      L"Gyro4All: giroscópio desativado nesta sessão.\nEste jogo traz um runtime Visual C++ antigo que travaria o GyroLib.\n"
      L"Solução: na pasta Binaries\\Win64 do jogo, renomeie {} (ex.: adicione .bak) e reinicie o jogo. Detalhes em Gyro4All.log.",
      L"Gyro4All: гироскоп отключён на этот сеанс.\nВместе с игрой поставляется старая среда выполнения Visual C++, "
      L"из-за которой GyroLib вылетит.\nРешение: в папке игры Binaries\\Win64 переименуйте {} (например, добавьте "
      L".bak) и перезапустите игру. Подробности в Gyro4All.log.",
      L"Gyro4All：本次运行已停用陀螺仪。\n此游戏自带旧版 Visual C++ 运行库，会导致 GyroLib 崩溃。\n解决方法：在游戏的 "
      L"Binaries\\Win64 文件夹中重命名 {}（例如加上 .bak），然后重启游戏。详情见 Gyro4All.log。"}},
    {Id::DriftMarkSaved,
     {L"Gyro4All: drift mark saved", L"Gyro4All : repère de dérive enregistré", L"Gyro4All: Drift-Markierung gespeichert",
      L"Gyro4All: marca de deriva guardada", L"Gyro4All: segno di deriva salvato", L"Gyro4All: marca de desvio salva",
      L"Gyro4All: отметка о дрейфе сохранена",
      L"Gyro4All：已保存漂移标记"}},
    {Id::DualSenseAsXboxForNow,
     {L"This game's PlayStation support doesn't know the DualSense: it works as an Xbox controller for now.\nRestart the game "
      L"to use it as a PlayStation controller (DualShock 4).",
      L"La prise en charge PlayStation de ce jeu ne connaît pas la DualSense : elle fonctionne comme une manette Xbox pour "
      L"l'instant.\nRelancez le jeu pour l'utiliser comme manette PlayStation (DualShock 4).",
      L"Die PlayStation-Unterstützung dieses Spiels kennt den DualSense nicht: Er funktioniert vorerst als Xbox-Controller.\n"
      L"Starte das Spiel neu, um ihn als PlayStation-Controller (DualShock 4) zu nutzen.",
      L"El soporte de PlayStation de este juego no conoce el DualSense: por ahora funciona como un mando de Xbox.\nReinicia el "
      L"juego para usarlo como mando de PlayStation (DualShock 4).",
      L"Il supporto PlayStation di questo gioco non conosce il DualSense: per ora funziona come un controller Xbox.\nRiavvia il "
      L"gioco per usarlo come controller PlayStation (DualShock 4).",
      L"O suporte a PlayStation deste jogo não conhece o DualSense: por enquanto ele funciona como um controle Xbox.\nReinicie o "
      L"jogo para usá-lo como controle PlayStation (DualShock 4).",
      L"Поддержка PlayStation в этой игре не знает DualSense: пока он работает как контроллер Xbox.\nПерезапустите "
      L"игру, чтобы использовать его как контроллер PlayStation (DualShock 4).",
      L"此游戏的 PlayStation 手柄支持不识别 DualSense：目前它作为 Xbox 手柄工作。\n重启游戏后即可作为 PlayStation "
      L"手柄（DualShock 4）使用。"}},
    {Id::DualSenseNotDs4,
     {L"This game doesn't take the DualSense as a DualShock 4 either: it works as an Xbox controller.",
      L"Ce jeu n'accepte pas non plus la DualSense comme DualShock 4 : elle fonctionne comme une manette Xbox.",
      L"Dieses Spiel nimmt den DualSense auch nicht als DualShock 4 an: Er funktioniert als Xbox-Controller.",
      L"Este juego tampoco acepta el DualSense como DualShock 4: funciona como un mando de Xbox.",
      L"Questo gioco non accetta il DualSense nemmeno come DualShock 4: funziona come un controller Xbox.",
      L"Este jogo também não aceita o DualSense como DualShock 4: ele funciona como um controle Xbox.",
      L"Эта игра не принимает DualSense и как DualShock 4: он работает как контроллер Xbox.",
      L"此游戏也不接受把 DualSense 当作 DualShock 4：它作为 Xbox 手柄工作。"}},
    {Id::ReconnectedUncalibrated,
     {L"Gyro4All: the controller reconnected without its gyro calibration, so the camera may drift. Put the controller down "
      L"and use \"Recalibrate gyro\" in the settings panel.",
      L"Gyro4All : la manette s'est reconnectée sans sa calibration du gyroscope, la caméra peut donc dériver. Posez la "
      L"manette et utilisez \"Recalibrer le gyroscope\" dans le panneau des réglages.",
      L"Gyro4All: Der Controller wurde ohne seine Gyro-Kalibrierung neu verbunden, die Kamera kann also driften. Leg den "
      L"Controller ab und nutze \"Gyro neu kalibrieren\" im Einstellungsmenü.",
      L"Gyro4All: el mando se reconectó sin su calibración del giroscopio, así que la cámara puede derivar. Deja el mando "
      L"quieto y usa \"Recalibrar giroscopio\" en el panel de ajustes.",
      L"Gyro4All: il controller si è riconnesso senza la calibrazione del giroscopio, quindi la visuale può derivare. Appoggia "
      L"il controller e usa \"Ricalibra giroscopio\" nel pannello delle impostazioni.",
      L"Gyro4All: o controle se reconectou sem a calibração do giroscópio, então a câmera pode desviar. Apoie o controle e use "
      L"\"Recalibrar giroscópio\" no painel de configurações.",
      L"Gyro4All: контроллер подключился снова без калибровки гироскопа, поэтому камера может дрейфовать. Положите "
      L"контроллер и нажмите \"Перекалибровать гироскоп\" на панели настроек.",
      L"Gyro4All：手柄重新连接后没有陀螺仪校准数据，视角可能会漂移。请放下手柄，并在设置面板中使用\"重新校准陀螺仪\"。"}},
    {Id::SteamInputOfficialLayout,
     {L"Gyro4All: Steam Input hides the controller with this game's official layout: the gyro panel can't be used with the "
      L"controller and its controller settings are missing. In Steam, choose a gamepad template for this game, or turn Steam "
      L"Input off.",
      L"Gyro4All : Steam Input masque la manette avec la configuration officielle de ce jeu : le panneau du gyroscope ne "
      L"s'utilise pas à la manette et ses réglages de manette manquent. Dans Steam, choisissez un modèle de manette pour ce "
      L"jeu, ou désactivez Steam Input.",
      L"Gyro4All: Steam Input verbirgt den Controller mit der offiziellen Belegung dieses Spiels: Das Gyro-Menü lässt sich "
      L"nicht mit dem Controller bedienen und seine Controller-Einstellungen fehlen. Wähle in Steam eine Gamepad-Vorlage für "
      L"dieses Spiel oder schalte Steam Input aus.",
      L"Gyro4All: Steam Input oculta el mando con la configuración oficial de este juego: el panel del giroscopio no se puede "
      L"usar con el mando y faltan sus ajustes de mando. En Steam, elige una plantilla de mando para este juego o desactiva "
      L"Steam Input.",
      L"Gyro4All: Steam Input nasconde il controller con la configurazione ufficiale di questo gioco: il pannello del "
      L"giroscopio non si può usare col controller e mancano le sue impostazioni del controller. In Steam, scegli un modello "
      L"di controller per questo gioco o disattiva Steam Input.",
      L"Gyro4All: o Steam Input esconde o controle com a configuração oficial deste jogo: o painel do giroscópio não pode ser "
      L"usado com o controle e faltam as configurações de controle. Na Steam, escolha um modelo de controle para este jogo ou "
      L"desative o Steam Input.",
      L"Gyro4All: Steam Input скрывает контроллер из-за официальной раскладки этой игры: панелью гироскопа нельзя "
      L"управлять с контроллера, и в ней нет его настроек. Выберите в Steam шаблон геймпада для этой игры или "
      L"отключите Steam Input.",
      L"Gyro4All：Steam Input 使用此游戏的官方布局时会隐藏手柄：无法用手柄操作陀螺仪面板，面板中也没有手柄设置。请在 "
      L"Steam 中为此游戏选择游戏手柄模板，或关闭 Steam Input。"}},
    {Id::NoCameraNoFallback,
     {L"Gyro4All: this game's camera wasn't found, and StickFallback=0 keeps the gyro off the right stick: the gyro turns "
      L"nothing (see Gyro4All.log)",
      L"Gyro4All : la caméra de ce jeu est introuvable et StickFallback=0 tient le gyroscope à l'écart du stick droit : le "
      L"gyroscope ne tourne rien (voir Gyro4All.log)",
      L"Gyro4All: Die Kamera dieses Spiels wurde nicht gefunden, und StickFallback=0 hält das Gyro vom rechten Stick fern: "
      L"Das Gyro dreht nichts (siehe Gyro4All.log)",
      L"Gyro4All: no se encontró la cámara de este juego y StickFallback=0 deja el giroscopio fuera del stick derecho: el "
      L"giroscopio no gira nada (ver Gyro4All.log)",
      L"Gyro4All: la visuale di questo gioco non è stata trovata e StickFallback=0 tiene il giroscopio fuori dallo stick "
      L"destro: il giroscopio non ruota nulla (vedi Gyro4All.log)",
      L"Gyro4All: a câmera deste jogo não foi encontrada e StickFallback=0 mantém o giroscópio fora do analógico direito: o "
      L"giroscópio não gira nada (veja Gyro4All.log)",
      L"Gyro4All: камера этой игры не найдена, а StickFallback=0 не даёт передавать гироскоп на правый стик: гироскоп "
      L"ничего не поворачивает (см. Gyro4All.log)",
      L"Gyro4All：未找到此游戏的摄像机，且 StickFallback=0 禁止陀螺仪使用右摇杆：陀螺仪不起作用（见 Gyro4All.log）"}},
    {Id::FallbackTestStick,
     {L"Stick fallback test: the gyro turns the game's right stick for a minute",
      L"Test du repli sur le stick : le gyroscope tourne le stick droit du jeu pendant une minute",
      L"Test des Stick-Ersatzes: Das Gyro dreht eine Minute lang den rechten Stick des Spiels",
      L"Prueba del stick de reserva: el giroscopio mueve el stick derecho del juego durante un minuto",
      L"Test dello stick di riserva: il giroscopio muove lo stick destro del gioco per un minuto",
      L"Teste do analógico reserva: o giroscópio move o analógico direito do jogo por um minuto",
      L"Проверка резервного режима: минуту гироскоп управляет правым стиком игры",
      L"摇杆备用方案测试：一分钟内陀螺仪控制游戏的右摇杆"}},
    {Id::FallbackTestDirect,
     {L"Stick fallback test: direct gyro writes for a minute",
      L"Test du repli sur le stick : écriture directe du gyroscope pendant une minute",
      L"Test des Stick-Ersatzes: eine Minute lang direkte Gyro-Schreibzugriffe",
      L"Prueba del stick de reserva: escritura directa del giroscopio durante un minuto",
      L"Test dello stick di riserva: scrittura diretta del giroscopio per un minuto",
      L"Teste do analógico reserva: escrita direta do giroscópio por um minuto",
      L"Проверка резервного режима: минуту гироскоп записывается напрямую",
      L"摇杆备用方案测试：一分钟内直接写入陀螺仪数据"}},
    {Id::XInputShown,
     {L"Controller shown to the game as an Xbox controller (XInput).",
      L"Manette présentée au jeu comme une manette Xbox (XInput).",
      L"Controller wird dem Spiel als Xbox-Controller (XInput) gezeigt.",
      L"Mando presentado al juego como un mando de Xbox (XInput).",
      L"Controller mostrato al gioco come un controller Xbox (XInput).",
      L"Controle apresentado ao jogo como um controle Xbox (XInput).",
      L"Игра видит контроллер как контроллер Xbox (XInput).",
      L"游戏现在把手柄识别为 Xbox 手柄（XInput）。"}},
    {Id::XInputStopped,
     {L"Xbox controller translation stopped: {}.", L"Traduction en manette Xbox arrêtée : {}.",
      L"Übersetzung als Xbox-Controller beendet: {}.", L"Traducción a mando de Xbox detenida: {}.",
      L"Traduzione in controller Xbox interrotta: {}.", L"Tradução para controle Xbox interrompida: {}.",
      L"Преобразование в контроллер Xbox остановлено: {}.",
      L"已停止 Xbox 手柄转换：{}。"}},
    {Id::XInputStoppedXbox,
     {L"Xbox controller translation stopped: the controller is already an Xbox (XInput) controller.",
      L"Traduction en manette Xbox arrêtée : la manette est déjà une manette Xbox (XInput).",
      L"Übersetzung als Xbox-Controller beendet: Der Controller ist bereits ein Xbox-Controller (XInput).",
      L"Traducción a mando de Xbox detenida: el mando ya es un mando de Xbox (XInput).",
      L"Traduzione in controller Xbox interrotta: il controller è già un controller Xbox (XInput).",
      L"Tradução para controle Xbox interrompida: o controle já é um controle Xbox (XInput).",
      L"Преобразование в контроллер Xbox остановлено: это уже контроллер Xbox (XInput).",
      L"已停止 Xbox 手柄转换：该手柄本身就是 Xbox（XInput）手柄。"}},
    {Id::XInputStoppedSteam,
     {L"Xbox controller translation stopped: Steam Input handles the controller.",
      L"Traduction en manette Xbox arrêtée : Steam Input gère la manette.",
      L"Übersetzung als Xbox-Controller beendet: Steam Input verwaltet den Controller.",
      L"Traducción a mando de Xbox detenida: Steam Input gestiona el mando.",
      L"Traduzione in controller Xbox interrotta: Steam Input gestisce il controller.",
      L"Tradução para controle Xbox interrompida: o Steam Input gerencia o controle.",
      L"Преобразование в контроллер Xbox остановлено: контроллером управляет Steam Input.",
      L"已停止 Xbox 手柄转换：手柄由 Steam Input 管理。"}},
    {Id::XInputStoppedRealPad,
     {L"Xbox controller translation stopped: a real XInput controller is connected (Xbox pad, Steam Input or a remapper such "
      L"as DS4Windows/DSX).",
      L"Traduction en manette Xbox arrêtée : une vraie manette XInput est connectée (manette Xbox, Steam Input ou un "
      L"remappeur comme DS4Windows/DSX).",
      L"Übersetzung als Xbox-Controller beendet: Ein echter XInput-Controller ist verbunden (Xbox-Pad, Steam Input oder ein "
      L"Remapper wie DS4Windows/DSX).",
      L"Traducción a mando de Xbox detenida: hay un mando XInput real conectado (mando de Xbox, Steam Input o un remapeador "
      L"como DS4Windows/DSX).",
      L"Traduzione in controller Xbox interrotta: è collegato un vero controller XInput (pad Xbox, Steam Input o un remapper "
      L"come DS4Windows/DSX).",
      L"Tradução para controle Xbox interrompida: há um controle XInput real conectado (controle Xbox, Steam Input ou um "
      L"remapeador como DS4Windows/DSX).",
      L"Преобразование в контроллер Xbox остановлено: подключён настоящий контроллер XInput (геймпад Xbox, Steam "
      L"Input или программа вроде DS4Windows/DSX).",
      L"已停止 Xbox 手柄转换：已连接真正的 XInput 手柄（Xbox 手柄、Steam Input 或 DS4Windows/DSX 等映射软件）。"}},
    {Id::XInputStoppedNoSlot,
     {L"Xbox controller translation stopped: no free XInput slot.",
      L"Traduction en manette Xbox arrêtée : aucun emplacement XInput libre.",
      L"Übersetzung als Xbox-Controller beendet: kein freier XInput-Platz.",
      L"Traducción a mando de Xbox detenida: no hay ningún hueco XInput libre.",
      L"Traduzione in controller Xbox interrotta: nessuno slot XInput libero.",
      L"Tradução para controle Xbox interrompida: nenhum slot XInput livre.",
      L"Преобразование в контроллер Xbox остановлено: нет свободного слота XInput.",
      L"已停止 Xbox 手柄转换：没有空闲的 XInput 插槽。"}},

    // --- probes of every engine
    {Id::ProbeCancelled,
     {L"Gyro4All probe cancelled.", L"Sonde Gyro4All annulée.", L"Gyro4All-Sonde abgebrochen.",
      L"Sonda de Gyro4All cancelada.", L"Sonda di Gyro4All annullata.", L"Sonda do Gyro4All cancelada.",
      L"Проба Gyro4All отменена.",
      L"已取消 Gyro4All 探测。"}},
    {Id::ProbeStopped,
     {L"Gyro4All: stopped looking for the camera (no turn with the stick or mouse).",
      L"Gyro4All : recherche de la caméra arrêtée (aucune rotation au stick ou à la souris).",
      L"Gyro4All: Kamerasuche beendet (keine Drehung mit Stick oder Maus).",
      L"Gyro4All: se dejó de buscar la cámara (ningún giro con el stick o el ratón).",
      L"Gyro4All: ricerca della visuale interrotta (nessuna rotazione con lo stick o il mouse).",
      L"Gyro4All: a busca pela câmera parou (nenhum giro com o analógico ou o mouse).",
      L"Gyro4All: поиск камеры остановлен (не было поворота стиком или мышью).",
      L"Gyro4All：已停止寻找摄像机（没有用摇杆或鼠标转动视角）。"}},
    {Id::ProbeWriteFailed,
     {L"Gyro4All: camera found, but the game's profile couldn't be written.\nSee Gyro4All\\Gyro4All.log.",
      L"Gyro4All : caméra trouvée, mais le profil du jeu n'a pas pu être écrit.\nVoir Gyro4All\\Gyro4All.log.",
      L"Gyro4All: Kamera gefunden, aber das Profil des Spiels konnte nicht geschrieben werden.\nSiehe Gyro4All\\Gyro4All.log.",
      L"Gyro4All: cámara encontrada, pero no se pudo escribir el perfil del juego.\nVer Gyro4All\\Gyro4All.log.",
      L"Gyro4All: visuale trovata, ma non è stato possibile scrivere il profilo del gioco.\nVedi Gyro4All\\Gyro4All.log.",
      L"Gyro4All: câmera encontrada, mas não foi possível gravar o perfil do jogo.\nVeja Gyro4All\\Gyro4All.log.",
      L"Gyro4All: камера найдена, но записать профиль игры не удалось.\nСм. Gyro4All\\Gyro4All.log.",
      L"Gyro4All：已找到摄像机，但无法写入游戏的配置文件。\n请查看 Gyro4All\\Gyro4All.log。"}},
    {Id::ProbeCameraAdded,
     {L"Gyro4All: camera found and VERIFIED, added to this game's profile.\nThe gyro turns it from now on.",
      L"Gyro4All : caméra trouvée et VÉRIFIÉE, ajoutée au profil de ce jeu.\nLe gyroscope la tourne désormais.",
      L"Gyro4All: Kamera gefunden und GEPRÜFT, zum Profil dieses Spiels hinzugefügt.\nDas Gyro dreht sie ab jetzt.",
      L"Gyro4All: cámara encontrada y VERIFICADA, añadida al perfil de este juego.\nEl giroscopio la gira a partir de ahora.",
      L"Gyro4All: visuale trovata e VERIFICATA, aggiunta al profilo di questo gioco.\nD'ora in poi il giroscopio la ruota.",
      L"Gyro4All: câmera encontrada e VERIFICADA, adicionada ao perfil deste jogo.\nO giroscópio a gira a partir de agora.",
      L"Gyro4All: камера найдена и ПРОВЕРЕНА, добавлена в профиль этой игры.\nТеперь гироскоп её поворачивает.",
      L"Gyro4All：已找到并验证摄像机，并添加到此游戏的配置文件。\n从现在起陀螺仪可以转动视角。"}},

    // --- Unity
    {Id::UnityCameraUnreachable,
     {L"Gyro4All: this game's Unity camera can't be reached, so the gyro goes to the right stick.\nPlease report it with "
      L"Gyro4All\\Gyro4All.log.",
      L"Gyro4All : la caméra Unity de ce jeu est inaccessible, le gyroscope passe donc par le stick droit.\nMerci de le "
      L"signaler avec Gyro4All\\Gyro4All.log.",
      L"Gyro4All: Die Unity-Kamera dieses Spiels ist nicht erreichbar, das Gyro geht daher auf den rechten Stick.\nBitte mit "
      L"Gyro4All\\Gyro4All.log melden.",
      L"Gyro4All: no se puede acceder a la cámara Unity de este juego, así que el giroscopio va al stick derecho.\nPor favor, "
      L"infórmalo con Gyro4All\\Gyro4All.log.",
      L"Gyro4All: la visuale Unity di questo gioco non è raggiungibile, quindi il giroscopio va allo stick destro.\nSegnalalo "
      L"con Gyro4All\\Gyro4All.log.",
      L"Gyro4All: a câmera Unity deste jogo não pode ser acessada, então o giroscópio vai para o analógico direito.\nPor favor, "
      L"relate com Gyro4All\\Gyro4All.log.",
      L"Gyro4All: камера Unity этой игры недоступна, поэтому гироскоп управляет правым стиком.\nСообщите об этом, "
      L"приложив Gyro4All\\Gyro4All.log.",
      L"Gyro4All：无法访问此游戏的 Unity 摄像机，因此陀螺仪改为控制右摇杆。\n请附上 Gyro4All\\Gyro4All.log "
      L"反馈此问题。"}},
    {Id::UnityRuntimeUnreadable,
     {L"Gyro4All: this game's Unity runtime can't be read, so the gyro goes to the right stick.\nPlease report it with "
      L"Gyro4All\\Gyro4All.log.",
      L"Gyro4All : le runtime Unity de ce jeu est illisible, le gyroscope passe donc par le stick droit.\nMerci de le "
      L"signaler avec Gyro4All\\Gyro4All.log.",
      L"Gyro4All: Die Unity-Laufzeit dieses Spiels ist nicht lesbar, das Gyro geht daher auf den rechten Stick.\nBitte mit "
      L"Gyro4All\\Gyro4All.log melden.",
      L"Gyro4All: no se puede leer el runtime de Unity de este juego, así que el giroscopio va al stick derecho.\nPor favor, "
      L"infórmalo con Gyro4All\\Gyro4All.log.",
      L"Gyro4All: il runtime Unity di questo gioco non è leggibile, quindi il giroscopio va allo stick destro.\nSegnalalo con "
      L"Gyro4All\\Gyro4All.log.",
      L"Gyro4All: o runtime Unity deste jogo não pode ser lido, então o giroscópio vai para o analógico direito.\nPor favor, "
      L"relate com Gyro4All\\Gyro4All.log.",
      L"Gyro4All: среду Unity этой игры не удаётся прочитать, поэтому гироскоп управляет правым стиком.\nСообщите об "
      L"этом, приложив Gyro4All\\Gyro4All.log.",
      L"Gyro4All：无法读取此游戏的 Unity 运行时，因此陀螺仪改为控制右摇杆。\n请附上 Gyro4All\\Gyro4All.log "
      L"反馈此问题。"}},
    {Id::UnityRuntimeMissing,
     {L"Gyro4All: this game's Unity runtime wasn't found, so the gyro can't turn the camera.\nPlease report it with "
      L"Gyro4All\\Gyro4All.log.",
      L"Gyro4All : le runtime Unity de ce jeu est introuvable, le gyroscope ne peut donc pas tourner la caméra.\nMerci de le "
      L"signaler avec Gyro4All\\Gyro4All.log.",
      L"Gyro4All: Die Unity-Laufzeit dieses Spiels wurde nicht gefunden, das Gyro kann die Kamera daher nicht drehen.\nBitte "
      L"mit Gyro4All\\Gyro4All.log melden.",
      L"Gyro4All: no se encontró el runtime de Unity de este juego, así que el giroscopio no puede girar la cámara.\nPor "
      L"favor, infórmalo con Gyro4All\\Gyro4All.log.",
      L"Gyro4All: il runtime Unity di questo gioco non è stato trovato, quindi il giroscopio non può ruotare la visuale.\n"
      L"Segnalalo con Gyro4All\\Gyro4All.log.",
      L"Gyro4All: o runtime Unity deste jogo não foi encontrado, então o giroscópio não pode girar a câmera.\nPor favor, "
      L"relate com Gyro4All\\Gyro4All.log.",
      L"Gyro4All: среда Unity этой игры не найдена, поэтому гироскоп не может поворачивать камеру.\nСообщите об этом, "
      L"приложив Gyro4All\\Gyro4All.log.",
      L"Gyro4All：未找到此游戏的 Unity 运行时，因此陀螺仪无法转动视角。\n请附上 Gyro4All\\Gyro4All.log 反馈此问题。"}},
    {Id::UnityProfileNotFollowed,
     {L"Gyro4All: the camera doesn't follow this game's profile, which may be outdated.\nTo find the camera again, press the "
      L"probe key (Ctrl+F7) or set Probe=1 in Gyro4All\\Gyro4All.ini.",
      L"Gyro4All : la caméra ne suit pas le profil de ce jeu, qui est peut-être obsolète.\nPour retrouver la caméra, appuyez "
      L"sur la touche de la sonde (Ctrl+F7) ou mettez Probe=1 dans Gyro4All\\Gyro4All.ini.",
      L"Gyro4All: Die Kamera folgt dem Profil dieses Spiels nicht, es ist eventuell veraltet.\nUm die Kamera wiederzufinden, "
      L"die Sondentaste (Strg+F7) drücken oder Probe=1 in Gyro4All\\Gyro4All.ini setzen.",
      L"Gyro4All: la cámara no sigue el perfil de este juego, que puede estar desactualizado.\nPara volver a encontrar la "
      L"cámara, pulsa la tecla de la sonda (Ctrl+F7) o pon Probe=1 en Gyro4All\\Gyro4All.ini.",
      L"Gyro4All: la visuale non segue il profilo di questo gioco, che potrebbe essere superato.\nPer ritrovare la visuale, "
      L"premi il tasto della sonda (Ctrl+F7) o imposta Probe=1 in Gyro4All\\Gyro4All.ini.",
      L"Gyro4All: a câmera não segue o perfil deste jogo, que pode estar desatualizado.\nPara encontrar a câmera de novo, "
      L"pressione a tecla da sonda (Ctrl+F7) ou defina Probe=1 em Gyro4All\\Gyro4All.ini.",
      L"Gyro4All: камера не следует профилю этой игры, возможно, он устарел.\nЧтобы найти камеру снова, нажмите "
      L"клавишу пробы (Ctrl+F7) или задайте Probe=1 в Gyro4All\\Gyro4All.ini.",
      L"Gyro4All：视角没有跟随此游戏的配置文件，该文件可能已过时。\n要重新寻找摄像机，请按探测键（Ctrl+F7），或在 "
      L"Gyro4All\\Gyro4All.ini 中设置 Probe=1。"}},
    {Id::UnityCameraRebuilt,
     {L"Gyro4All: the game keeps rebuilding this camera, so the gyro goes to the right stick.\nTo find the real camera, press "
      L"the probe key (Ctrl+F7) or set Probe=1 in Gyro4All\\Gyro4All.ini.",
      L"Gyro4All : le jeu reconstruit sans cesse cette caméra, le gyroscope passe donc par le stick droit.\nPour trouver la "
      L"vraie caméra, appuyez sur la touche de la sonde (Ctrl+F7) ou mettez Probe=1 dans Gyro4All\\Gyro4All.ini.",
      L"Gyro4All: Das Spiel baut diese Kamera ständig neu auf, das Gyro geht daher auf den rechten Stick.\nUm die echte Kamera "
      L"zu finden, die Sondentaste (Strg+F7) drücken oder Probe=1 in Gyro4All\\Gyro4All.ini setzen.",
      L"Gyro4All: el juego reconstruye esta cámara una y otra vez, así que el giroscopio va al stick derecho.\nPara encontrar "
      L"la cámara real, pulsa la tecla de la sonda (Ctrl+F7) o pon Probe=1 en Gyro4All\\Gyro4All.ini.",
      L"Gyro4All: il gioco ricostruisce di continuo questa visuale, quindi il giroscopio va allo stick destro.\nPer trovare la "
      L"visuale vera, premi il tasto della sonda (Ctrl+F7) o imposta Probe=1 in Gyro4All\\Gyro4All.ini.",
      L"Gyro4All: o jogo reconstrói esta câmera o tempo todo, então o giroscópio vai para o analógico direito.\nPara encontrar "
      L"a câmera real, pressione a tecla da sonda (Ctrl+F7) ou defina Probe=1 em Gyro4All\\Gyro4All.ini.",
      L"Gyro4All: игра постоянно пересоздаёт эту камеру, поэтому гироскоп управляет правым стиком.\nЧтобы найти "
      L"настоящую камеру, нажмите клавишу пробы (Ctrl+F7) или задайте Probe=1 в Gyro4All\\Gyro4All.ini.",
      L"Gyro4All：游戏不断重建此摄像机，因此陀螺仪改为控制右摇杆。\n要寻找真正的摄像机，请按探测键（Ctrl+F7），或在 "
      L"Gyro4All\\Gyro4All.ini 中设置 Probe=1。"}},
    {Id::UnityFixedCamera,
     {L"Gyro4All: this camera doesn't turn with the stick or mouse (a fixed scene camera), so the gyro stays off it.\nTurning "
      L"the camera with the stick or mouse brings the gyro back.",
      L"Gyro4All : cette caméra ne tourne pas avec le stick ou la souris (caméra fixe de scène), le gyroscope la laisse donc.\n"
      L"Tourner la caméra au stick ou à la souris réactive le gyroscope.",
      L"Gyro4All: Diese Kamera dreht sich nicht mit Stick oder Maus (eine feste Szenenkamera), das Gyro bleibt daher aus.\n"
      L"Die Kamera mit Stick oder Maus zu drehen bringt das Gyro zurück.",
      L"Gyro4All: esta cámara no gira con el stick ni el ratón (una cámara fija de escena), así que el giroscopio no la "
      L"mueve.\nGirar la cámara con el stick o el ratón reactiva el giroscopio.",
      L"Gyro4All: questa visuale non ruota con lo stick o il mouse (una visuale fissa di scena), quindi il giroscopio non la "
      L"muove.\nRuotare la visuale con lo stick o il mouse riattiva il giroscopio.",
      L"Gyro4All: esta câmera não gira com o analógico ou o mouse (uma câmera fixa de cena), então o giroscópio não a move.\n"
      L"Girar a câmera com o analógico ou o mouse reativa o giroscópio.",
      L"Gyro4All: эта камера не поворачивается стиком или мышью (неподвижная камера сцены), поэтому гироскоп её не "
      L"трогает.\nПоверните камеру стиком или мышью, и гироскоп включится снова.",
      L"Gyro4All：此视角不随摇杆或鼠标转动（固定的场景视角），因此陀螺仪不作用于它。\n用摇杆或鼠标转动视角后，"
      L"陀螺仪会恢复。"}},
    {Id::UnityCameraBack,
     {L"Gyro4All: the camera answers the stick or mouse again: the gyro turns it.",
      L"Gyro4All : la caméra répond de nouveau au stick ou à la souris : le gyroscope la tourne.",
      L"Gyro4All: Die Kamera reagiert wieder auf Stick oder Maus: Das Gyro dreht sie.",
      L"Gyro4All: la cámara vuelve a responder al stick o al ratón: el giroscopio la gira.",
      L"Gyro4All: la visuale risponde di nuovo allo stick o al mouse: il giroscopio la ruota.",
      L"Gyro4All: a câmera volta a responder ao analógico ou ao mouse: o giroscópio a gira.",
      L"Gyro4All: камера снова отвечает на стик или мышь: гироскоп её поворачивает.",
      L"Gyro4All：视角重新响应摇杆或鼠标：陀螺仪已恢复。"}},
    {Id::UnityNoMouseCapture,
     {L"Gyro4All: this game doesn't capture the mouse here, so the gyro stays off this camera.\nIf the camera should turn, "
      L"press the probe key (Ctrl+F7) to find it.",
      L"Gyro4All : ce jeu ne capture pas la souris ici, le gyroscope laisse donc cette caméra.\nSi la caméra devrait tourner, "
      L"appuyez sur la touche de la sonde (Ctrl+F7) pour la trouver.",
      L"Gyro4All: Dieses Spiel fängt die Maus hier nicht ein, das Gyro bleibt daher von dieser Kamera fern.\nWenn sich die "
      L"Kamera drehen sollte, die Sondentaste (Strg+F7) drücken, um sie zu finden.",
      L"Gyro4All: este juego no captura el ratón aquí, así que el giroscopio no mueve esta cámara.\nSi la cámara debería "
      L"girar, pulsa la tecla de la sonda (Ctrl+F7) para encontrarla.",
      L"Gyro4All: questo gioco qui non cattura il mouse, quindi il giroscopio non muove questa visuale.\nSe la visuale "
      L"dovrebbe ruotare, premi il tasto della sonda (Ctrl+F7) per trovarla.",
      L"Gyro4All: este jogo não captura o mouse aqui, então o giroscópio não move esta câmera.\nSe a câmera deveria girar, "
      L"pressione a tecla da sonda (Ctrl+F7) para encontrá-la.",
      L"Gyro4All: здесь игра не захватывает мышь, поэтому гироскоп не трогает эту камеру.\nЕсли камера должна "
      L"поворачиваться, нажмите клавишу пробы (Ctrl+F7), чтобы найти её.",
      L"Gyro4All：游戏在此处没有锁定鼠标，因此陀螺仪不作用于此视角。\n如果视角本应能转动，"
      L"请按探测键（Ctrl+F7）来寻找摄像机。"}},
    {Id::UnityProfileNoCamera,
     {L"Gyro4All: this game's profile hasn't found its camera yet (ignore this in menus).\nIf you are playing, it may be "
      L"outdated: press the probe key (Ctrl+F7) to find the camera again.",
      L"Gyro4All : le profil de ce jeu n'a pas encore trouvé sa caméra (ignorez ceci dans les menus).\nSi vous êtes en jeu, "
      L"il est peut-être obsolète : appuyez sur la touche de la sonde (Ctrl+F7) pour retrouver la caméra.",
      L"Gyro4All: Das Profil dieses Spiels hat seine Kamera noch nicht gefunden (in Menüs ignorieren).\nWenn du spielst, ist "
      L"es eventuell veraltet: die Sondentaste (Strg+F7) drücken, um die Kamera wiederzufinden.",
      L"Gyro4All: el perfil de este juego aún no ha encontrado su cámara (ignóralo en los menús).\nSi estás jugando, puede "
      L"estar desactualizado: pulsa la tecla de la sonda (Ctrl+F7) para volver a encontrar la cámara.",
      L"Gyro4All: il profilo di questo gioco non ha ancora trovato la sua visuale (ignoralo nei menu).\nSe stai giocando, "
      L"potrebbe essere superato: premi il tasto della sonda (Ctrl+F7) per ritrovare la visuale.",
      L"Gyro4All: o perfil deste jogo ainda não encontrou a câmera (ignore isto nos menus).\nSe você está jogando, ele pode "
      L"estar desatualizado: pressione a tecla da sonda (Ctrl+F7) para encontrar a câmera de novo.",
      L"Gyro4All: профиль этой игры пока не нашёл её камеру (в меню не обращайте внимания).\nЕсли вы уже играете, он "
      L"мог устареть: нажмите клавишу пробы (Ctrl+F7), чтобы найти камеру снова.",
      L"Gyro4All：此游戏的配置文件尚未找到摄像机（在菜单中请忽略）。\n如果你正在游戏中，它可能已过时："
      L"请按探测键（Ctrl+F7）重新寻找摄像机。"}},
    {Id::UnityNoMainCamera,
     {L"Gyro4All: no main camera found yet (ignore this in menus).\nIf you are playing, press the probe key (Ctrl+F7) to look "
      L"for the camera.",
      L"Gyro4All : aucune caméra principale trouvée pour l'instant (ignorez ceci dans les menus).\nSi vous êtes en jeu, "
      L"appuyez sur la touche de la sonde (Ctrl+F7) pour chercher la caméra.",
      L"Gyro4All: Noch keine Hauptkamera gefunden (in Menüs ignorieren).\nWenn du spielst, die Sondentaste (Strg+F7) drücken, "
      L"um die Kamera zu suchen.",
      L"Gyro4All: aún no se ha encontrado ninguna cámara principal (ignóralo en los menús).\nSi estás jugando, pulsa la tecla "
      L"de la sonda (Ctrl+F7) para buscar la cámara.",
      L"Gyro4All: nessuna visuale principale trovata finora (ignoralo nei menu).\nSe stai giocando, premi il tasto della "
      L"sonda (Ctrl+F7) per cercare la visuale.",
      L"Gyro4All: nenhuma câmera principal encontrada ainda (ignore isto nos menus).\nSe você está jogando, pressione a tecla "
      L"da sonda (Ctrl+F7) para procurar a câmera.",
      L"Gyro4All: основная камера пока не найдена (в меню не обращайте внимания).\nЕсли вы уже играете, нажмите "
      L"клавишу пробы (Ctrl+F7), чтобы найти камеру.",
      L"Gyro4All：尚未找到主摄像机（在菜单中请忽略）。\n如果你正在游戏中，请按探测键（Ctrl+F7）来寻找摄像机。"}},
    {Id::UnityProbeSuggested,
     {L"Gyro4All probe: camera found and VERIFIED.\nThis game already has a Unity profile, so it went to "
      L"Gyro4All\\profiles\\{}.suggested.ini.",
      L"Sonde Gyro4All : caméra trouvée et VÉRIFIÉE.\nCe jeu a déjà un profil Unity, elle a donc été écrite dans "
      L"Gyro4All\\profiles\\{}.suggested.ini.",
      L"Gyro4All-Sonde: Kamera gefunden und GEPRÜFT.\nDieses Spiel hat schon ein Unity-Profil, sie steht daher in "
      L"Gyro4All\\profiles\\{}.suggested.ini.",
      L"Sonda de Gyro4All: cámara encontrada y VERIFICADA.\nEste juego ya tiene un perfil de Unity, así que se guardó en "
      L"Gyro4All\\profiles\\{}.suggested.ini.",
      L"Sonda di Gyro4All: visuale trovata e VERIFICATA.\nQuesto gioco ha già un profilo Unity, quindi è stata scritta in "
      L"Gyro4All\\profiles\\{}.suggested.ini.",
      L"Sonda do Gyro4All: câmera encontrada e VERIFICADA.\nEste jogo já tem um perfil Unity, então ela foi gravada em "
      L"Gyro4All\\profiles\\{}.suggested.ini.",
      L"Проба Gyro4All: камера найдена и ПРОВЕРЕНА.\nУ этой игры уже есть профиль Unity, поэтому она записана в "
      L"Gyro4All\\profiles\\{}.suggested.ini.",
      L"Gyro4All 探测：已找到并验证摄像机。\n此游戏已有 Unity 配置文件，因此结果写入 "
      L"Gyro4All\\profiles\\{}.suggested.ini。"}},
    {Id::UnityProbeNoValue,
     {L"Gyro4All probe: no value in this game's scripts turns its camera, so no profile was written.\nSee "
      L"Gyro4All\\Gyro4All-probe.log.",
      L"Sonde Gyro4All : aucune valeur des scripts de ce jeu ne tourne sa caméra, aucun profil n'a donc été écrit.\nVoir "
      L"Gyro4All\\Gyro4All-probe.log.",
      L"Gyro4All-Sonde: Kein Wert in den Skripten dieses Spiels dreht seine Kamera, daher wurde kein Profil geschrieben.\n"
      L"Siehe Gyro4All\\Gyro4All-probe.log.",
      L"Sonda de Gyro4All: ningún valor de los scripts de este juego gira su cámara, así que no se escribió ningún perfil.\n"
      L"Ver Gyro4All\\Gyro4All-probe.log.",
      L"Sonda di Gyro4All: nessun valore negli script di questo gioco ruota la sua visuale, quindi non è stato scritto alcun "
      L"profilo.\nVedi Gyro4All\\Gyro4All-probe.log.",
      L"Sonda do Gyro4All: nenhum valor dos scripts deste jogo gira a câmera, então nenhum perfil foi gravado.\nVeja "
      L"Gyro4All\\Gyro4All-probe.log.",
      L"Проба Gyro4All: ни одно значение в скриптах игры не поворачивает её камеру, поэтому профиль не записан.\nСм. "
      L"Gyro4All\\Gyro4All-probe.log.",
      L"Gyro4All 探测：此游戏的脚本中没有能转动视角的数值，因此未写入配置文件。\n请查看 Gyro4All\\Gyro4All-probe.log。"}},
    {Id::UnityProbeNoCamera,
     {L"Gyro4All probe: no camera found in this scene.\nTry again in gameplay. See Gyro4All\\Gyro4All.log.",
      L"Sonde Gyro4All : aucune caméra trouvée dans cette scène.\nRéessayez en jeu. Voir Gyro4All\\Gyro4All.log.",
      L"Gyro4All-Sonde: Keine Kamera in dieser Szene gefunden.\nIm Spiel erneut versuchen. Siehe Gyro4All\\Gyro4All.log.",
      L"Sonda de Gyro4All: no se encontró ninguna cámara en esta escena.\nVuelve a intentarlo jugando. Ver "
      L"Gyro4All\\Gyro4All.log.",
      L"Sonda di Gyro4All: nessuna visuale trovata in questa scena.\nRiprova durante il gioco. Vedi Gyro4All\\Gyro4All.log.",
      L"Sonda do Gyro4All: nenhuma câmera encontrada nesta cena.\nTente de novo jogando. Veja Gyro4All\\Gyro4All.log.",
      L"Проба Gyro4All: в этой сцене камера не найдена.\nПопробуйте ещё раз во время игры. См. Gyro4All\\Gyro4All.log.",
      L"Gyro4All 探测：在此场景中未找到摄像机。\n请在实际游戏中重试。请查看 Gyro4All\\Gyro4All.log。"}},
    {Id::UnityProbeNotAimable,
     {L"Gyro4All probe: no camera of this scene turns with the stick or mouse, so it can't be aimed.\nTry again where the "
      L"camera moves.",
      L"Sonde Gyro4All : aucune caméra de cette scène ne tourne avec le stick ou la souris, on ne peut donc pas viser.\n"
      L"Réessayez là où la caméra bouge.",
      L"Gyro4All-Sonde: Keine Kamera dieser Szene dreht sich mit Stick oder Maus, Zielen ist daher nicht möglich.\nDort erneut "
      L"versuchen, wo sich die Kamera bewegt.",
      L"Sonda de Gyro4All: ninguna cámara de esta escena gira con el stick o el ratón, así que no se puede apuntar.\nVuelve a "
      L"intentarlo donde la cámara se mueva.",
      L"Sonda di Gyro4All: nessuna visuale di questa scena ruota con lo stick o il mouse, quindi non si può mirare.\nRiprova "
      L"dove la visuale si muove.",
      L"Sonda do Gyro4All: nenhuma câmera desta cena gira com o analógico ou o mouse, então não dá para mirar.\nTente de novo "
      L"onde a câmera se move.",
      L"Проба Gyro4All: ни одна камера этой сцены не поворачивается стиком или мышью, поэтому ею нельзя "
      L"целиться.\nПопробуйте ещё раз там, где камера двигается.",
      L"Gyro4All 探测：此场景中没有能用摇杆或鼠标转动的摄像机，因此无法用于瞄准。\n请在视角可以转动的地方重试。"}},
    {Id::UnityProbeCantRun,
     {L"Gyro4All probe can't run here: see Gyro4All\\Gyro4All.log.",
      L"La sonde Gyro4All ne peut pas fonctionner ici : voir Gyro4All\\Gyro4All.log.",
      L"Die Gyro4All-Sonde kann hier nicht laufen: siehe Gyro4All\\Gyro4All.log.",
      L"La sonda de Gyro4All no puede funcionar aquí: ver Gyro4All\\Gyro4All.log.",
      L"La sonda di Gyro4All non può funzionare qui: vedi Gyro4All\\Gyro4All.log.",
      L"A sonda do Gyro4All não pode rodar aqui: veja Gyro4All\\Gyro4All.log.",
      L"Проба Gyro4All не может здесь работать: см. Gyro4All\\Gyro4All.log.",
      L"Gyro4All 探测无法在此处运行：请查看 Gyro4All\\Gyro4All.log。"}},
    {Id::UnityProbeCamerasDumped,
     {L"Gyro4All: the scene's cameras written to Gyro4All\\Gyro4All-probe.log.",
      L"Gyro4All : caméras de la scène écrites dans Gyro4All\\Gyro4All-probe.log.",
      L"Gyro4All: Kameras der Szene in Gyro4All\\Gyro4All-probe.log geschrieben.",
      L"Gyro4All: cámaras de la escena escritas en Gyro4All\\Gyro4All-probe.log.",
      L"Gyro4All: visuali della scena scritte in Gyro4All\\Gyro4All-probe.log.",
      L"Gyro4All: câmeras da cena gravadas em Gyro4All\\Gyro4All-probe.log.",
      L"Gyro4All: камеры сцены записаны в Gyro4All\\Gyro4All-probe.log.",
      L"Gyro4All：场景中的摄像机已写入 Gyro4All\\Gyro4All-probe.log。"}},
    {Id::UnityProbeDontTouch,
     {L"DON'T TOUCH THE CONTROLLER OR THE MOUSE.", L"NE TOUCHEZ NI LA MANETTE NI LA SOURIS.",
      L"CONTROLLER UND MAUS NICHT BERÜHREN.", L"NO TOQUES EL MANDO NI EL RATÓN.", L"NON TOCCARE IL CONTROLLER NÉ IL MOUSE.",
      L"NÃO TOQUE NO CONTROLE NEM NO MOUSE.",
      L"НЕ ТРОГАЙТЕ КОНТРОЛЛЕР И МЫШЬ.",
      L"请勿触碰手柄和鼠标。"}},
    {Id::UnityProbeLetGo,
     {L"LET GO of the controller: the test waits until it is still.\n",
      L"LÂCHEZ la manette : le test attend qu'elle soit immobile.\n",
      L"Controller LOSLASSEN: Der Test wartet, bis er stillliegt.\n",
      L"SUELTA el mando: la prueba espera a que esté quieto.\n",
      L"LASCIA il controller: il test aspetta che sia fermo.\n",
      L"SOLTE o controle: o teste espera até que ele fique parado.\n",
      L"ОТПУСТИТЕ контроллер: проверка ждёт, пока он не станет неподвижным.\n",
      L"请松开手柄：测试会等到它静止后再继续。\n"}},
    {Id::UnityProbePaused,
     {L"Gyro4All probe: paused (menu, pause, loading or mouse cursor).\nIt goes on by itself back in gameplay.",
      L"Sonde Gyro4All : en pause (menu, pause, chargement ou curseur de souris).\nElle reprend toute seule en jeu.",
      L"Gyro4All-Sonde: pausiert (Menü, Pause, Laden oder Mauszeiger).\nSie läuft im Spiel von selbst weiter.",
      L"Sonda de Gyro4All: en pausa (menú, pausa, carga o cursor del ratón).\nSigue sola al volver a jugar.",
      L"Sonda di Gyro4All: in pausa (menu, pausa, caricamento o cursore del mouse).\nRiprende da sola tornando in gioco.",
      L"Sonda do Gyro4All: pausada (menu, pausa, carregamento ou cursor do mouse).\nEla continua sozinha de volta ao jogo.",
      L"Проба Gyro4All: пауза (меню, пауза, загрузка или курсор мыши).\nПродолжится сама, когда вы вернётесь в игру.",
      L"Gyro4All 探测：已暂停（菜单、暂停、加载或显示鼠标光标）。\n回到游戏后会自动继续。"}},
    {Id::UnityAxisPitch,
     {L"pitch (up/down)", L"tangage (haut/bas)", L"Nicken (oben/unten)", L"eje vertical (arriba/abajo)",
      L"beccheggio (su/giù)", L"eixo vertical (cima/baixo)",
      L"наклон (вверх/вниз)",
      L"俯仰（上/下）"}},
    {Id::UnityAxisYaw,
     {L"yaw (left/right)", L"lacet (gauche/droite)", L"Gieren (links/rechts)", L"eje horizontal (izquierda/derecha)",
      L"imbardata (sinistra/destra)", L"eixo horizontal (esquerda/direita)",
      L"поворот (влево/вправо)",
      L"偏航（左/右）"}},
    {Id::UnityProbeScan,
     {L"Gyro4All probe: reading the scene's cameras and scripts...",
      L"Sonde Gyro4All : lecture des caméras et des scripts de la scène...",
      L"Gyro4All-Sonde: Kameras und Skripte der Szene werden gelesen...",
      L"Sonda de Gyro4All: leyendo las cámaras y los scripts de la escena...",
      L"Sonda di Gyro4All: lettura delle visuali e degli script della scena...",
      L"Sonda do Gyro4All: lendo as câmeras e os scripts da cena...",
      L"Проба Gyro4All: чтение камер и скриптов сцены...",
      L"Gyro4All 探测：正在读取场景的摄像机和脚本..."}},
    {Id::UnityProbeNudging,
     {L"Gyro4All probe: trying the game's values by itself ({} group(s) left).\n{}",
      L"Sonde Gyro4All : essai des valeurs du jeu toute seule ({} groupe(s) restant(s)).\n{}",
      L"Gyro4All-Sonde: probiert die Werte des Spiels selbst aus (noch {} Gruppe(n)).\n{}",
      L"Sonda de Gyro4All: probando sola los valores del juego (quedan {} grupo(s)).\n{}",
      L"Sonda di Gyro4All: prova da sola i valori del gioco (restano {} gruppo/i).\n{}",
      L"Sonda do Gyro4All: testando sozinha os valores do jogo (resta(m) {} grupo(s)).\n{}",
      L"Проба Gyro4All: сама перебирает значения игры (осталось групп: {}).\n{}",
      L"Gyro4All 探测：正在自动尝试游戏的数值（剩余 {} 组）。\n{}"}},
    {Id::UnityProbePickQuiet,
     {L"Gyro4All probe: learning this camera from your own turns.\nTurn it with the RIGHT STICK or MOUSE (more than 30°, also "
      L"up and down), then stop.",
      L"Sonde Gyro4All : apprentissage de cette caméra à partir de vos propres rotations.\nTournez-la avec le STICK DROIT ou la "
      L"SOURIS (plus de 30°, aussi vers le haut et le bas), puis arrêtez.",
      L"Gyro4All-Sonde: lernt diese Kamera aus deinen eigenen Drehungen.\nDreh sie mit dem RECHTEN STICK oder der MAUS (mehr "
      L"als 30°, auch nach oben und unten), dann anhalten.",
      L"Sonda de Gyro4All: aprendiendo esta cámara a partir de tus propios giros.\nGírala con el STICK DERECHO o el RATÓN "
      L"(más de 30°, también arriba y abajo) y luego para.",
      L"Sonda di Gyro4All: apprende questa visuale dalle tue rotazioni.\nRuotala con lo STICK DESTRO o il MOUSE (più di 30°, "
      L"anche su e giù), poi fermati.",
      L"Sonda do Gyro4All: aprendendo esta câmera com os seus próprios giros.\nGire-a com o ANALÓGICO DIREITO ou o MOUSE (mais "
      L"de 30°, também para cima e para baixo) e depois pare.",
      L"Проба Gyro4All: изучает эту камеру по вашим поворотам.\nПоверните её ПРАВЫМ СТИКОМ или МЫШЬЮ (больше чем на "
      L"30°, а также вверх и вниз), затем остановитесь.",
      L"Gyro4All 探测：正在从你的转动中学习此视角。\n请用右摇杆或鼠标转动视角（超过 30°，也要上下转动），然后停下。"}},
    {Id::UnityProbePick,
     {L"Gyro4All probe: turn the camera with the RIGHT STICK or MOUSE (more than 30°, also up and down), then stop. Turn 1 of "
      L"3.\nThe gyro is paused meanwhile.",
      L"Sonde Gyro4All : tournez la caméra avec le STICK DROIT ou la SOURIS (plus de 30°, aussi vers le haut et le bas), puis "
      L"arrêtez. Rotation 1 sur 3.\nLe gyroscope est en pause pendant ce temps.",
      L"Gyro4All-Sonde: Dreh die Kamera mit dem RECHTEN STICK oder der MAUS (mehr als 30°, auch nach oben und unten), dann "
      L"anhalten. Drehung 1 von 3.\nDas Gyro ist so lange pausiert.",
      L"Sonda de Gyro4All: gira la cámara con el STICK DERECHO o el RATÓN (más de 30°, también arriba y abajo) y luego para. "
      L"Giro 1 de 3.\nEl giroscopio queda en pausa mientras tanto.",
      L"Sonda di Gyro4All: ruota la visuale con lo STICK DESTRO o il MOUSE (più di 30°, anche su e giù), poi fermati. "
      L"Rotazione 1 di 3.\nNel frattempo il giroscopio è in pausa.",
      L"Sonda do Gyro4All: gire a câmera com o ANALÓGICO DIREITO ou o MOUSE (mais de 30°, também para cima e para baixo) e "
      L"depois pare. Giro 1 de 3.\nO giroscópio fica pausado enquanto isso.",
      L"Проба Gyro4All: поверните камеру ПРАВЫМ СТИКОМ или МЫШЬЮ (больше чем на 30°, а также вверх и вниз), затем "
      L"остановитесь. Поворот 1 из 3.\nГироскоп пока приостановлен.",
      L"Gyro4All 探测：请用右摇杆或鼠标转动视角（超过 30°，也要上下转动），然后停下。第 1 次，共 3 次。"
      L"\n期间陀螺仪暂停。"}},
    {Id::UnityProbeHeadQuiet,
     {L"Gyro4All probe: learning this camera from your turns. ",
      L"Sonde Gyro4All : apprentissage de cette caméra à partir de vos rotations. ",
      L"Gyro4All-Sonde: lernt diese Kamera aus deinen Drehungen. ",
      L"Sonda de Gyro4All: aprendiendo esta cámara a partir de tus giros. ",
      L"Sonda di Gyro4All: apprende questa visuale dalle tue rotazioni. ",
      L"Sonda do Gyro4All: aprendendo esta câmera com os seus giros. ",
      L"Проба Gyro4All: изучает эту камеру по вашим поворотам. ",
      L"Gyro4All 探测：正在从你的转动中学习此视角。"}},
    {Id::UnityProbeHead,
     {L"Gyro4All probe: ", L"Sonde Gyro4All : ", L"Gyro4All-Sonde: ", L"Sonda de Gyro4All: ", L"Sonda di Gyro4All: ",
      L"Sonda do Gyro4All: ",
      L"Проба Gyro4All: ",
      L"Gyro4All 探测："}},
    {Id::UnityProbeTurnDone,
     {L"turn {} done: STOP and keep the camera still.",
      L"rotation {} terminée : ARRÊTEZ et gardez la caméra immobile.",
      L"Drehung {} fertig: ANHALTEN und die Kamera stillhalten.",
      L"giro {} hecho: PARA y deja la cámara quieta.",
      L"rotazione {} fatta: FERMATI e tieni ferma la visuale.",
      L"giro {} feito: PARE e mantenha a câmera parada.",
      L"поворот {} готов: ОСТАНОВИТЕСЬ и не двигайте камеру.",
      L"第 {} 次转动完成：请停下并保持视角不动。"}},
    {Id::UnityProbeUpDown,
     {L"now turn the camera UP AND DOWN ({:.0f} of {:.0f}°), then stop.",
      L"tournez maintenant la caméra VERS LE HAUT ET LE BAS ({:.0f} sur {:.0f}°), puis arrêtez.",
      L"dreh die Kamera jetzt NACH OBEN UND UNTEN ({:.0f} von {:.0f}°), dann anhalten.",
      L"ahora gira la cámara ARRIBA Y ABAJO ({:.0f} de {:.0f}°) y luego para.",
      L"ora ruota la visuale SU E GIÙ ({:.0f} di {:.0f}°), poi fermati.",
      L"agora gire a câmera PARA CIMA E PARA BAIXO ({:.0f} de {:.0f}°) e depois pare.",
      L"теперь поверните камеру ВВЕРХ И ВНИЗ ({:.0f} из {:.0f}°), затем остановитесь.",
      L"现在请上下转动视角（{:.0f} / {:.0f}°），然后停下。"}},
    {Id::UnityProbeTurnMore,
     {L"turn {} (up to {}): nothing to test yet.\nTurn again with the RIGHT STICK or MOUSE, also up and down ({:.0f} of 30°), "
      L"then stop.",
      L"rotation {} (jusqu'à {}) : rien à tester pour l'instant.\nTournez de nouveau avec le STICK DROIT ou la SOURIS, aussi "
      L"vers le haut et le bas ({:.0f} sur 30°), puis arrêtez.",
      L"Drehung {} (bis zu {}): noch nichts zu testen.\nErneut mit dem RECHTEN STICK oder der MAUS drehen, auch nach oben und "
      L"unten ({:.0f} von 30°), dann anhalten.",
      L"giro {} (hasta {}): aún no hay nada que probar.\nVuelve a girar con el STICK DERECHO o el RATÓN, también arriba y "
      L"abajo ({:.0f} de 30°), y luego para.",
      L"rotazione {} (fino a {}): ancora niente da testare.\nRuota di nuovo con lo STICK DESTRO o il MOUSE, anche su e giù "
      L"({:.0f} di 30°), poi fermati.",
      L"giro {} (até {}): nada para testar ainda.\nGire de novo com o ANALÓGICO DIREITO ou o MOUSE, também para cima e para "
      L"baixo ({:.0f} de 30°), e depois pare.",
      L"поворот {} (не больше {}): проверять пока нечего.\nПоверните ещё раз ПРАВЫМ СТИКОМ или МЫШЬЮ, а также вверх и "
      L"вниз ({:.0f} из 30°), затем остановитесь.",
      L"第 {} 次转动（最多 {} 次）：暂时没有可测试的内容。\n请再次用右摇杆或鼠标转动，也要上下转动（{:.0f} / 30°），"
      L"然后停下。"}},
    {Id::UnityProbeTurn,
     {L"turn {} of {}: {:.0f} of 30°.\nTurn with the RIGHT STICK or MOUSE, also up and down (so far {:.0f}° up/down), then "
      L"stop.",
      L"rotation {} sur {} : {:.0f} sur 30°.\nTournez avec le STICK DROIT ou la SOURIS, aussi vers le haut et le bas (jusqu'ici "
      L"{:.0f}° haut/bas), puis arrêtez.",
      L"Drehung {} von {}: {:.0f} von 30°.\nMit dem RECHTEN STICK oder der MAUS drehen, auch nach oben und unten (bisher "
      L"{:.0f}° oben/unten), dann anhalten.",
      L"giro {} de {}: {:.0f} de 30°.\nGira con el STICK DERECHO o el RATÓN, también arriba y abajo (de momento {:.0f}° "
      L"arriba/abajo), y luego para.",
      L"rotazione {} di {}: {:.0f} di 30°.\nRuota con lo STICK DESTRO o il MOUSE, anche su e giù (finora {:.0f}° su/giù), poi "
      L"fermati.",
      L"giro {} de {}: {:.0f} de 30°.\nGire com o ANALÓGICO DIREITO ou o MOUSE, também para cima e para baixo (até agora "
      L"{:.0f}° cima/baixo), e depois pare.",
      L"поворот {} из {}: {:.0f} из 30°.\nПоворачивайте ПРАВЫМ СТИКОМ или МЫШЬЮ, а также вверх и вниз (пока {:.0f}° "
      L"вверх/вниз), затем остановитесь.",
      L"第 {} 次转动，共 {} 次：{:.0f} / 30°。\n请用右摇杆或鼠标转动，也要上下转动（目前上下 {:.0f}°），然后停下。"}},
    {Id::UnityProbeTestingValue,
     {L"Gyro4All probe: testing {} value {} of {}.\n{}",
      L"Sonde Gyro4All : test du {}, valeur {} sur {}.\n{}",
      L"Gyro4All-Sonde: teste {}, Wert {} von {}.\n{}",
      L"Sonda de Gyro4All: probando el {}, valor {} de {}.\n{}",
      L"Sonda di Gyro4All: test di {}, valore {} di {}.\n{}",
      L"Sonda do Gyro4All: testando o {}, valor {} de {}.\n{}",
      L"Проба Gyro4All: проверка, {}: значение {} из {}.\n{}",
      L"Gyro4All 探测：正在测试{}，第 {} 个数值，共 {} 个。\n{}"}},
    {Id::UnityProbeTestingCamera,
     {L"Gyro4All probe: testing the {} on the camera.\n{}",
      L"Sonde Gyro4All : test du {} sur la caméra.\n{}",
      L"Gyro4All-Sonde: teste {} an der Kamera.\n{}",
      L"Sonda de Gyro4All: probando el {} en la cámara.\n{}",
      L"Sonda di Gyro4All: test di {} sulla visuale.\n{}",
      L"Sonda do Gyro4All: testando o {} na câmera.\n{}",
      L"Проба Gyro4All: проверка на камере, {}.\n{}",
      L"Gyro4All 探测：正在摄像机上测试{}。\n{}"}},
    {Id::UnityProbeTestingBody,
     {L"Gyro4All probe: testing the {} on the body (parent {}).\n{}",
      L"Sonde Gyro4All : test du {} sur le corps (parent {}).\n{}",
      L"Gyro4All-Sonde: teste {} am Körper (Eltern {}).\n{}",
      L"Sonda de Gyro4All: probando el {} en el cuerpo (padre {}).\n{}",
      L"Sonda di Gyro4All: test di {} sul corpo (genitore {}).\n{}",
      L"Sonda do Gyro4All: testando o {} no corpo (pai {}).\n{}",
      L"Проба Gyro4All: проверка на теле, {} (родитель {}).\n{}",
      L"Gyro4All 探测：正在角色身体上测试{}（父级 {}）。\n{}"}},
    {Id::UnityProbeTestingTransform,
     {L"Gyro4All probe: testing the {} on Transform {} of {}.\n{}",
      L"Sonde Gyro4All : test du {} sur le Transform {} sur {}.\n{}",
      L"Gyro4All-Sonde: teste {} an Transform {} von {}.\n{}",
      L"Sonda de Gyro4All: probando el {} en el Transform {} de {}.\n{}",
      L"Sonda di Gyro4All: test di {} sul Transform {} di {}.\n{}",
      L"Sonda do Gyro4All: testando o {} no Transform {} de {}.\n{}",
      L"Проба Gyro4All: проверка, {}: Transform {} из {}.\n{}",
      L"Gyro4All 探测：正在测试{}，第 {} 个 Transform，共 {} 个。\n{}"}},
    {Id::UnityProbeCancelKey,
     {L"\n{}: cancel the probe.", L"\n{} : annuler la sonde.", L"\n{}: Sonde abbrechen.", L"\n{}: cancelar la sonda.",
      L"\n{}: annulla la sonda.", L"\n{}: cancelar a sonda.",
      L"\n{}: отменить пробу.",
      L"\n{}：取消探测。"}},

    // --- Unreal
    {Id::UeProbeOnNotMoving,
     {L"Gyro4All: the gyro doesn't move this camera yet.\nThe probe is on: turn the camera with the right stick or mouse to "
      L"find the right rotation.",
      L"Gyro4All : le gyroscope ne bouge pas encore cette caméra.\nLa sonde est active : tournez la caméra avec le stick droit "
      L"ou la souris pour trouver la bonne rotation.",
      L"Gyro4All: Das Gyro bewegt diese Kamera noch nicht.\nDie Sonde ist an: Dreh die Kamera mit dem rechten Stick oder der "
      L"Maus, um die richtige Rotation zu finden.",
      L"Gyro4All: el giroscopio aún no mueve esta cámara.\nLa sonda está activa: gira la cámara con el stick derecho o el "
      L"ratón para encontrar la rotación correcta.",
      L"Gyro4All: il giroscopio non muove ancora questa visuale.\nLa sonda è attiva: ruota la visuale con lo stick destro o "
      L"il mouse per trovare la rotazione giusta.",
      L"Gyro4All: o giroscópio ainda não move esta câmera.\nA sonda está ativa: gire a câmera com o analógico direito ou o "
      L"mouse para encontrar a rotação certa.",
      L"Gyro4All: гироскоп пока не двигает эту камеру.\nПроба включена: поворачивайте камеру правым стиком или мышью, "
      L"чтобы найти нужный поворот.",
      L"Gyro4All：陀螺仪目前无法转动此视角。\n探测已开启：请用右摇杆或鼠标转动视角，以找到正确的旋转数据。"}},
    {Id::UeCameraIgnoresGyro,
     {L"Gyro4All: this game's camera seems to ignore the gyro.\nTo find it, set Probe=1 in Gyro4All\\Gyro4All.ini, restart "
      L"the game. Ignore this if it's actually working.",
      L"Gyro4All : la caméra de ce jeu semble ignorer le gyroscope.\nPour la trouver, mettez Probe=1 dans "
      L"Gyro4All\\Gyro4All.ini et relancez le jeu. Ignorez ceci si cela fonctionne.",
      L"Gyro4All: Die Kamera dieses Spiels scheint das Gyro zu ignorieren.\nUm sie zu finden, Probe=1 in "
      L"Gyro4All\\Gyro4All.ini setzen und das Spiel neu starten. Ignorieren, falls es doch funktioniert.",
      L"Gyro4All: la cámara de este juego parece ignorar el giroscopio.\nPara encontrarla, pon Probe=1 en "
      L"Gyro4All\\Gyro4All.ini y reinicia el juego. Ignóralo si en realidad funciona.",
      L"Gyro4All: la visuale di questo gioco sembra ignorare il giroscopio.\nPer trovarla, imposta Probe=1 in "
      L"Gyro4All\\Gyro4All.ini e riavvia il gioco. Ignoralo se in realtà funziona.",
      L"Gyro4All: a câmera deste jogo parece ignorar o giroscópio.\nPara encontrá-la, defina Probe=1 em "
      L"Gyro4All\\Gyro4All.ini e reinicie o jogo. Ignore isto se na verdade estiver funcionando.",
      L"Gyro4All: похоже, камера этой игры не реагирует на гироскоп.\nЧтобы найти её, задайте Probe=1 в "
      L"Gyro4All\\Gyro4All.ini и перезапустите игру. Если всё работает, не обращайте внимания.",
      L"Gyro4All：此游戏的视角似乎不响应陀螺仪。\n要寻找摄像机，请在 Gyro4All\\Gyro4All.ini 中设置 Probe=1 "
      L"并重启游戏。如果实际上工作正常，请忽略。"}},
    {Id::UeProfileNotFollowed,
     {L"Gyro4All: the camera doesn't follow the profile's rotation.\nThe profile may be outdated: set Probe=1 in "
      L"Gyro4All\\Gyro4All.ini to find the camera again.",
      L"Gyro4All : la caméra ne suit pas la rotation du profil.\nLe profil est peut-être obsolète : mettez Probe=1 dans "
      L"Gyro4All\\Gyro4All.ini pour retrouver la caméra.",
      L"Gyro4All: Die Kamera folgt der Rotation des Profils nicht.\nDas Profil ist eventuell veraltet: Probe=1 in "
      L"Gyro4All\\Gyro4All.ini setzen, um die Kamera wiederzufinden.",
      L"Gyro4All: la cámara no sigue la rotación del perfil.\nEl perfil puede estar desactualizado: pon Probe=1 en "
      L"Gyro4All\\Gyro4All.ini para volver a encontrar la cámara.",
      L"Gyro4All: la visuale non segue la rotazione del profilo.\nIl profilo potrebbe essere superato: imposta Probe=1 in "
      L"Gyro4All\\Gyro4All.ini per ritrovare la visuale.",
      L"Gyro4All: a câmera não segue a rotação do perfil.\nO perfil pode estar desatualizado: defina Probe=1 em "
      L"Gyro4All\\Gyro4All.ini para encontrar a câmera de novo.",
      L"Gyro4All: камера не следует повороту из профиля.\nВозможно, профиль устарел: задайте Probe=1 в "
      L"Gyro4All\\Gyro4All.ini, чтобы найти камеру снова.",
      L"Gyro4All：视角没有跟随配置文件中的旋转数据。\n配置文件可能已过时：请在 Gyro4All\\Gyro4All.ini 中设置 Probe=1 "
      L"来重新寻找摄像机。"}},
    {Id::UeUnsupported,
     {L"Gyro4All: this game isn't supported yet (its engine data can't be read),\nso the gyro can't turn the camera. Please "
      L"report it with Gyro4All\\Gyro4All.log.",
      L"Gyro4All : ce jeu n'est pas encore pris en charge (les données de son moteur sont illisibles),\nle gyroscope ne peut "
      L"donc pas tourner la caméra. Merci de le signaler avec Gyro4All\\Gyro4All.log.",
      L"Gyro4All: Dieses Spiel wird noch nicht unterstützt (seine Engine-Daten sind nicht lesbar),\ndas Gyro kann die Kamera "
      L"daher nicht drehen. Bitte mit Gyro4All\\Gyro4All.log melden.",
      L"Gyro4All: este juego aún no es compatible (no se pueden leer los datos de su motor),\nasí que el giroscopio no puede "
      L"girar la cámara. Por favor, infórmalo con Gyro4All\\Gyro4All.log.",
      L"Gyro4All: questo gioco non è ancora supportato (i dati del suo motore non sono leggibili),\nquindi il giroscopio non "
      L"può ruotare la visuale. Segnalalo con Gyro4All\\Gyro4All.log.",
      L"Gyro4All: este jogo ainda não é compatível (os dados do motor não podem ser lidos),\nentão o giroscópio não pode girar "
      L"a câmera. Por favor, relate com Gyro4All\\Gyro4All.log.",
      L"Gyro4All: эта игра пока не поддерживается (данные её движка не читаются),\nпоэтому гироскоп не может "
      L"поворачивать камеру. Сообщите об этом, приложив Gyro4All\\Gyro4All.log.",
      L"Gyro4All：尚不支持此游戏（无法读取其引擎数据），\n因此陀螺仪无法转动视角。请附上 Gyro4All\\Gyro4All.log "
      L"反馈此问题。"}},
    {Id::UeDiffNeedTwo,
     {L"Gyro4All probe: diff done.\nTurn the camera with the right stick, then F7/F8 again (two diffs are needed).",
      L"Sonde Gyro4All : comparaison faite.\nTournez la caméra avec le stick droit, puis F7/F8 de nouveau (il faut deux "
      L"comparaisons).",
      L"Gyro4All-Sonde: Vergleich fertig.\nDreh die Kamera mit dem rechten Stick, dann erneut F7/F8 (zwei Vergleiche sind "
      L"nötig).",
      L"Sonda de Gyro4All: comparación hecha.\nGira la cámara con el stick derecho y vuelve a pulsar F7/F8 (hacen falta dos "
      L"comparaciones).",
      L"Sonda di Gyro4All: confronto fatto.\nRuota la visuale con lo stick destro, poi di nuovo F7/F8 (servono due confronti).",
      L"Sonda do Gyro4All: comparação feita.\nGire a câmera com o analógico direito e depois F7/F8 de novo (são necessárias "
      L"duas comparações).",
      L"Проба Gyro4All: сравнение готово.\nПоверните камеру правым стиком и снова нажмите F7/F8 (нужны два сравнения).",
      L"Gyro4All 探测：对比完成。\n请用右摇杆转动视角，然后再次按 F7/F8（需要两次对比）。"}},
    {Id::UeDiffGuess,
     {L"Gyro4All probe: diff done.\nUnverified guess written to Gyro4All\\profiles\\{}.suggested.ini\nFor a verified profile, "
      L"use the automatic probe (Probe=1 without F7/F8).",
      L"Sonde Gyro4All : comparaison faite.\nHypothèse non vérifiée écrite dans Gyro4All\\profiles\\{}.suggested.ini\nPour un "
      L"profil vérifié, utilisez la sonde automatique (Probe=1 sans F7/F8).",
      L"Gyro4All-Sonde: Vergleich fertig.\nUngeprüfte Vermutung in Gyro4All\\profiles\\{}.suggested.ini geschrieben\nFür ein "
      L"geprüftes Profil die automatische Sonde nutzen (Probe=1 ohne F7/F8).",
      L"Sonda de Gyro4All: comparación hecha.\nSuposición sin verificar escrita en Gyro4All\\profiles\\{}.suggested.ini\nPara "
      L"un perfil verificado, usa la sonda automática (Probe=1 sin F7/F8).",
      L"Sonda di Gyro4All: confronto fatto.\nIpotesi non verificata scritta in Gyro4All\\profiles\\{}.suggested.ini\nPer un "
      L"profilo verificato, usa la sonda automatica (Probe=1 senza F7/F8).",
      L"Sonda do Gyro4All: comparação feita.\nPalpite não verificado gravado em Gyro4All\\profiles\\{}.suggested.ini\nPara um "
      L"perfil verificado, use a sonda automática (Probe=1 sem F7/F8).",
      L"Проба Gyro4All: сравнение готово.\nНепроверенный вариант записан в Gyro4All\\profiles\\{}.suggested.ini\nДля "
      L"проверенного профиля используйте автоматическую пробу (Probe=1 без F7/F8).",
      L"Gyro4All 探测：对比完成。\n未经验证的猜测已写入 "
      L"Gyro4All\\profiles\\{}.suggested.ini\n要获得经过验证的配置文件，请使用自动探测（Probe=1，不按 F7/F8）。"}},
    {Id::UeDiffNoRotation,
     {L"Gyro4All probe: diff done.\nNo camera rotation found yet (see Gyro4All-probe.log).",
      L"Sonde Gyro4All : comparaison faite.\nAucune rotation de caméra trouvée pour l'instant (voir Gyro4All-probe.log).",
      L"Gyro4All-Sonde: Vergleich fertig.\nNoch keine Kamerarotation gefunden (siehe Gyro4All-probe.log).",
      L"Sonda de Gyro4All: comparación hecha.\nAún no se ha encontrado ninguna rotación de cámara (ver Gyro4All-probe.log).",
      L"Sonda di Gyro4All: confronto fatto.\nNessuna rotazione della visuale trovata finora (vedi Gyro4All-probe.log).",
      L"Sonda do Gyro4All: comparação feita.\nNenhuma rotação de câmera encontrada ainda (veja Gyro4All-probe.log).",
      L"Проба Gyro4All: сравнение готово.\nПоворот камеры пока не найден (см. Gyro4All-probe.log).",
      L"Gyro4All 探测：对比完成。\n尚未找到视角的旋转数据（见 Gyro4All-probe.log）。"}},
    {Id::UeProbeTesting,
     {L"Gyro4All probe: testing rotation {} of {}.\nDON'T TOUCH THE CONTROLLER (the camera twitches a little).",
      L"Sonde Gyro4All : test de la rotation {} sur {}.\nNE TOUCHEZ PAS LA MANETTE (la caméra tressaute un peu).",
      L"Gyro4All-Sonde: teste Rotation {} von {}.\nCONTROLLER NICHT BERÜHREN (die Kamera zuckt ein wenig).",
      L"Sonda de Gyro4All: probando la rotación {} de {}.\nNO TOQUES EL MANDO (la cámara se sacude un poco).",
      L"Sonda di Gyro4All: test della rotazione {} di {}.\nNON TOCCARE IL CONTROLLER (la visuale sobbalza un po').",
      L"Sonda do Gyro4All: testando a rotação {} de {}.\nNÃO TOQUE NO CONTROLE (a câmera treme um pouco).",
      L"Проба Gyro4All: проверка поворота {} из {}.\nНЕ ТРОГАЙТЕ КОНТРОЛЛЕР (камера будет слегка подёргиваться).",
      L"Gyro4All 探测：正在测试第 {} 个旋转数据，共 {} 个。\n请勿触碰手柄（视角会轻微抖动）。"}},
    {Id::UeProbeTestingSecond,
     {L"Gyro4All probe: testing rotation {} of {} (second round).\nDON'T TOUCH THE CONTROLLER (the camera twitches a little).",
      L"Sonde Gyro4All : test de la rotation {} sur {} (deuxième tour).\nNE TOUCHEZ PAS LA MANETTE (la caméra tressaute un "
      L"peu).",
      L"Gyro4All-Sonde: teste Rotation {} von {} (zweite Runde).\nCONTROLLER NICHT BERÜHREN (die Kamera zuckt ein wenig).",
      L"Sonda de Gyro4All: probando la rotación {} de {} (segunda ronda).\nNO TOQUES EL MANDO (la cámara se sacude un poco).",
      L"Sonda di Gyro4All: test della rotazione {} di {} (secondo giro).\nNON TOCCARE IL CONTROLLER (la visuale sobbalza un "
      L"po').",
      L"Sonda do Gyro4All: testando a rotação {} de {} (segunda rodada).\nNÃO TOQUE NO CONTROLE (a câmera treme um pouco).",
      L"Проба Gyro4All: проверка поворота {} из {} (второй круг).\nНЕ ТРОГАЙТЕ КОНТРОЛЛЕР (камера будет слегка "
      L"подёргиваться).",
      L"Gyro4All 探测：正在测试第 {} 个旋转数据，共 {} 个（第二轮）。\n请勿触碰手柄（视角会轻微抖动）。"}},
    {Id::UeProbeSecondRound,
     {L"Gyro4All probe: second round, rotation 1 of {}.\nDON'T TOUCH THE CONTROLLER.",
      L"Sonde Gyro4All : deuxième tour, rotation 1 sur {}.\nNE TOUCHEZ PAS LA MANETTE.",
      L"Gyro4All-Sonde: zweite Runde, Rotation 1 von {}.\nCONTROLLER NICHT BERÜHREN.",
      L"Sonda de Gyro4All: segunda ronda, rotación 1 de {}.\nNO TOQUES EL MANDO.",
      L"Sonda di Gyro4All: secondo giro, rotazione 1 di {}.\nNON TOCCARE IL CONTROLLER.",
      L"Sonda do Gyro4All: segunda rodada, rotação 1 de {}.\nNÃO TOQUE NO CONTROLE.",
      L"Проба Gyro4All: второй круг, поворот 1 из {}.\nНЕ ТРОГАЙТЕ КОНТРОЛЛЕР.",
      L"Gyro4All 探测：第二轮，第 1 个旋转数据，共 {} 个。\n请勿触碰手柄。"}},
    {Id::UeProbePaused,
     {L"Gyro4All probe: test paused. Stay in game and DON'T TOUCH THE CONTROLLER.",
      L"Sonde Gyro4All : test en pause. Restez en jeu et NE TOUCHEZ PAS LA MANETTE.",
      L"Gyro4All-Sonde: Test pausiert. Im Spiel bleiben und CONTROLLER NICHT BERÜHREN.",
      L"Sonda de Gyro4All: prueba en pausa. Quédate en el juego y NO TOQUES EL MANDO.",
      L"Sonda di Gyro4All: test in pausa. Resta in gioco e NON TOCCARE IL CONTROLLER.",
      L"Sonda do Gyro4All: teste pausado. Fique no jogo e NÃO TOQUE NO CONTROLE.",
      L"Проба Gyro4All: проверка приостановлена. Оставайтесь в игре и НЕ ТРОГАЙТЕ КОНТРОЛЛЕР.",
      L"Gyro4All 探测：测试已暂停。请留在游戏中，请勿触碰手柄。"}},
    {Id::UeProbeCapturesDone,
     {L"Gyro4All probe: {} captures done. Now testing {} rotation(s) live.\nStay in game and DON'T TOUCH THE CONTROLLER: the "
      L"camera will twitch a little.",
      L"Sonde Gyro4All : {} captures faites. Test en direct de {} rotation(s).\nRestez en jeu et NE TOUCHEZ PAS LA MANETTE : la "
      L"caméra va tressauter un peu.",
      L"Gyro4All-Sonde: {} Aufnahmen fertig. Jetzt werden {} Rotation(en) live getestet.\nIm Spiel bleiben und CONTROLLER "
      L"NICHT BERÜHREN: Die Kamera wird ein wenig zucken.",
      L"Sonda de Gyro4All: {} capturas hechas. Ahora probando {} rotación(es) en vivo.\nQuédate en el juego y NO TOQUES EL "
      L"MANDO: la cámara se sacudirá un poco.",
      L"Sonda di Gyro4All: {} catture fatte. Ora test dal vivo di {} rotazione/i.\nResta in gioco e NON TOCCARE IL "
      L"CONTROLLER: la visuale sobbalzerà un po'.",
      L"Sonda do Gyro4All: {} capturas feitas. Agora testando {} rotação(ões) ao vivo.\nFique no jogo e NÃO TOQUE NO "
      L"CONTROLE: a câmera vai tremer um pouco.",
      L"Проба Gyro4All: снимков сделано: {}. Теперь проверка поворотов в игре: {}.\nОставайтесь в игре и НЕ ТРОГАЙТЕ "
      L"КОНТРОЛЛЕР: камера будет слегка подёргиваться.",
      L"Gyro4All 探测：已完成 {} 次采集。现在实时测试 {} 个旋转数据。\n请留在游戏中，请勿触碰手柄：视角会轻微抖动。"}},
    {Id::UeProbeYawFound,
     {L"Gyro4All probe: found the yaw, now testing {} rotation(s) for the pitch.\nDON'T TOUCH THE CONTROLLER (the camera "
      L"twitches up and down a little).",
      L"Sonde Gyro4All : lacet trouvé, test de {} rotation(s) pour le tangage.\nNE TOUCHEZ PAS LA MANETTE (la caméra tressaute "
      L"un peu vers le haut et le bas).",
      L"Gyro4All-Sonde: Gieren gefunden, jetzt werden {} Rotation(en) für das Nicken getestet.\nCONTROLLER NICHT BERÜHREN "
      L"(die Kamera zuckt ein wenig nach oben und unten).",
      L"Sonda de Gyro4All: eje horizontal encontrado, ahora probando {} rotación(es) para el eje vertical.\nNO TOQUES EL "
      L"MANDO (la cámara se sacude un poco arriba y abajo).",
      L"Sonda di Gyro4All: imbardata trovata, ora test di {} rotazione/i per il beccheggio.\nNON TOCCARE IL CONTROLLER (la "
      L"visuale sobbalza un po' su e giù).",
      L"Sonda do Gyro4All: eixo horizontal encontrado, agora testando {} rotação(ões) para o eixo vertical.\nNÃO TOQUE NO "
      L"CONTROLE (a câmera treme um pouco para cima e para baixo).",
      L"Проба Gyro4All: горизонтальный поворот найден, для вертикального осталось проверить вариантов: {}.\nНЕ "
      L"ТРОГАЙТЕ КОНТРОЛЛЕР (камера будет слегка подёргиваться вверх и вниз).",
      L"Gyro4All 探测：已找到偏航，正在为俯仰测试 {} 个旋转数据。\n请勿触碰手柄（视角会上下轻微抖动）。"}},
    {Id::UeCameraAdded,
     {L"Gyro4All: camera found and VERIFIED, added to this game's profile.\nThe gyro turns it from now on (no restart needed); "
      L"the other cameras keep working.",
      L"Gyro4All : caméra trouvée et VÉRIFIÉE, ajoutée au profil de ce jeu.\nLe gyroscope la tourne désormais (sans "
      L"redémarrage) ; les autres caméras fonctionnent toujours.",
      L"Gyro4All: Kamera gefunden und GEPRÜFT, zum Profil dieses Spiels hinzugefügt.\nDas Gyro dreht sie ab jetzt (kein "
      L"Neustart nötig); die anderen Kameras funktionieren weiter.",
      L"Gyro4All: cámara encontrada y VERIFICADA, añadida al perfil de este juego.\nEl giroscopio la gira a partir de ahora "
      L"(sin reiniciar); las demás cámaras siguen funcionando.",
      L"Gyro4All: visuale trovata e VERIFICATA, aggiunta al profilo di questo gioco.\nD'ora in poi il giroscopio la ruota "
      L"(senza riavviare); le altre visuali continuano a funzionare.",
      L"Gyro4All: câmera encontrada e VERIFICADA, adicionada ao perfil deste jogo.\nO giroscópio a gira a partir de agora (sem "
      L"reiniciar); as outras câmeras continuam funcionando.",
      L"Gyro4All: камера найдена и ПРОВЕРЕНА, добавлена в профиль этой игры.\nТеперь гироскоп её поворачивает "
      L"(перезапуск не нужен), остальные камеры продолжают работать.",
      L"Gyro4All：已找到并验证摄像机，并添加到此游戏的配置文件。\n从现在起陀螺仪可以转动视角（无需重启）；"
      L"其他视角仍可正常使用。"}},
    {Id::UeCameraInProfile,
     {L"Gyro4All: camera found and VERIFIED; the profile already has it.\nThe gyro switches to it when the camera follows it.",
      L"Gyro4All : caméra trouvée et VÉRIFIÉE ; le profil l'a déjà.\nLe gyroscope passe dessus quand la caméra la suit.",
      L"Gyro4All: Kamera gefunden und GEPRÜFT; das Profil hat sie schon.\nDas Gyro wechselt zu ihr, wenn die Kamera ihr folgt.",
      L"Gyro4All: cámara encontrada y VERIFICADA; el perfil ya la tiene.\nEl giroscopio cambia a ella cuando la cámara la "
      L"sigue.",
      L"Gyro4All: visuale trovata e VERIFICATA; il profilo ce l'ha già.\nIl giroscopio passa a essa quando la visuale la segue.",
      L"Gyro4All: câmera encontrada e VERIFICADA; o perfil já a tem.\nO giroscópio passa para ela quando a câmera a segue.",
      L"Gyro4All: камера найдена и ПРОВЕРЕНА. Она уже есть в профиле.\nГироскоп переключится на неё, когда камера "
      L"начнёт ей следовать.",
      L"Gyro4All：已找到并验证摄像机；配置文件中已包含它。\n当视角跟随它时，陀螺仪会切换到它。"}},
    {Id::UePitchAdded,
     {L"Gyro4All: the camera's pitch found and VERIFIED, added to this game's profile.\nThe gyro turns yaw and pitch from now "
      L"on (no restart needed).",
      L"Gyro4All : tangage de la caméra trouvé et VÉRIFIÉ, ajouté au profil de ce jeu.\nLe gyroscope tourne désormais le lacet "
      L"et le tangage (sans redémarrage).",
      L"Gyro4All: Nicken der Kamera gefunden und GEPRÜFT, zum Profil dieses Spiels hinzugefügt.\nDas Gyro dreht ab jetzt "
      L"Gieren und Nicken (kein Neustart nötig).",
      L"Gyro4All: eje vertical de la cámara encontrado y VERIFICADO, añadido al perfil de este juego.\nEl giroscopio gira "
      L"ambos ejes a partir de ahora (sin reiniciar).",
      L"Gyro4All: beccheggio della visuale trovato e VERIFICATO, aggiunto al profilo di questo gioco.\nD'ora in poi il "
      L"giroscopio ruota imbardata e beccheggio (senza riavviare).",
      L"Gyro4All: eixo vertical da câmera encontrado e VERIFICADO, adicionado ao perfil deste jogo.\nO giroscópio gira os dois "
      L"eixos a partir de agora (sem reiniciar).",
      L"Gyro4All: вертикальный поворот камеры найден и ПРОВЕРЕН, добавлен в профиль этой игры.\nТеперь гироскоп "
      L"поворачивает по горизонтали и вертикали (перезапуск не нужен).",
      L"Gyro4All：已找到并验证视角的俯仰，并添加到此游戏的配置文件。\n从现在起陀螺仪可以控制偏航和俯仰（无需重启）。"}},
    {Id::UePitchWriteFailed,
     {L"Gyro4All: the camera's pitch found, but the game's profile couldn't be written.\nSee Gyro4All\\Gyro4All.log.",
      L"Gyro4All : tangage de la caméra trouvé, mais le profil du jeu n'a pas pu être écrit.\nVoir Gyro4All\\Gyro4All.log.",
      L"Gyro4All: Nicken der Kamera gefunden, aber das Profil des Spiels konnte nicht geschrieben werden.\nSiehe "
      L"Gyro4All\\Gyro4All.log.",
      L"Gyro4All: eje vertical de la cámara encontrado, pero no se pudo escribir el perfil del juego.\nVer "
      L"Gyro4All\\Gyro4All.log.",
      L"Gyro4All: beccheggio della visuale trovato, ma non è stato possibile scrivere il profilo del gioco.\nVedi "
      L"Gyro4All\\Gyro4All.log.",
      L"Gyro4All: eixo vertical da câmera encontrado, mas não foi possível gravar o perfil do jogo.\nVeja "
      L"Gyro4All\\Gyro4All.log.",
      L"Gyro4All: вертикальный поворот камеры найден, но записать профиль игры не удалось.\nСм. "
      L"Gyro4All\\Gyro4All.log.",
      L"Gyro4All：已找到视角的俯仰，但无法写入游戏的配置文件。\n请查看 Gyro4All\\Gyro4All.log。"}},
    {Id::UeProfileCreated,
     {L"Gyro4All: camera found and VERIFIED, profile created.\nRESTART THE GAME: the gyro will then turn the camera.\n{}",
      L"Gyro4All : caméra trouvée et VÉRIFIÉE, profil créé.\nRELANCEZ LE JEU : le gyroscope tournera alors la caméra.\n{}",
      L"Gyro4All: Kamera gefunden und GEPRÜFT, Profil erstellt.\nSTARTE DAS SPIEL NEU: Dann dreht das Gyro die Kamera.\n{}",
      L"Gyro4All: cámara encontrada y VERIFICADA, perfil creado.\nREINICIA EL JUEGO: entonces el giroscopio girará la "
      L"cámara.\n{}",
      L"Gyro4All: visuale trovata e VERIFICATA, profilo creato.\nRIAVVIA IL GIOCO: poi il giroscopio ruoterà la visuale.\n{}",
      L"Gyro4All: câmera encontrada e VERIFICADA, perfil criado.\nREINICIE O JOGO: então o giroscópio vai girar a câmera.\n{}",
      L"Gyro4All: камера найдена и ПРОВЕРЕНА, профиль создан.\nПЕРЕЗАПУСТИТЕ ИГРУ: после этого гироскоп будет "
      L"поворачивать камеру.\n{}",
      L"Gyro4All：已找到并验证摄像机，配置文件已创建。\n请重启游戏：之后陀螺仪就能转动视角。\n{}"}},
    {Id::UeProfileSuggested,
     {L"Gyro4All: camera found and VERIFIED.\nThis game already has a profile, so it went to {}\nRename it to {}.ini "
      L"(replacing the old one), then RESTART THE GAME: the gyro will then turn the camera.\n{}",
      L"Gyro4All : caméra trouvée et VÉRIFIÉE.\nCe jeu a déjà un profil, elle a donc été écrite dans {}\nRenommez-le en {}.ini "
      L"(en remplaçant l'ancien), puis RELANCEZ LE JEU : le gyroscope tournera alors la caméra.\n{}",
      L"Gyro4All: Kamera gefunden und GEPRÜFT.\nDieses Spiel hat schon ein Profil, sie steht daher in {}\nIn {}.ini "
      L"umbenennen (das alte ersetzen) und DAS SPIEL NEU STARTEN: Dann dreht das Gyro die Kamera.\n{}",
      L"Gyro4All: cámara encontrada y VERIFICADA.\nEste juego ya tiene un perfil, así que se guardó en {}\nRenómbralo a "
      L"{}.ini (sustituyendo el anterior) y REINICIA EL JUEGO: entonces el giroscopio girará la cámara.\n{}",
      L"Gyro4All: visuale trovata e VERIFICATA.\nQuesto gioco ha già un profilo, quindi è stata scritta in {}\nRinominalo in "
      L"{}.ini (sostituendo il vecchio), poi RIAVVIA IL GIOCO: il giroscopio ruoterà la visuale.\n{}",
      L"Gyro4All: câmera encontrada e VERIFICADA.\nEste jogo já tem um perfil, então ela foi gravada em {}\nRenomeie-o para "
      L"{}.ini (substituindo o antigo) e REINICIE O JOGO: então o giroscópio vai girar a câmera.\n{}",
      L"Gyro4All: камера найдена и ПРОВЕРЕНА.\nУ этой игры уже есть профиль, поэтому она записана в {}\nПереименуйте "
      L"файл в {}.ini (заменив старый) и ПЕРЕЗАПУСТИТЕ ИГРУ: после этого гироскоп будет поворачивать камеру.\n{}",
      L"Gyro4All：已找到并验证摄像机。\n此游戏已有配置文件，因此结果写入 {}\n请将其重命名为 {}.ini（替换旧文件），"
      L"然后重启游戏：之后陀螺仪就能转动视角。\n{}"}},
    {Id::UeProbeTurnedOff,
     {L"The probe is now off (Probe=0).", L"La sonde est maintenant désactivée (Probe=0).",
      L"Die Sonde ist jetzt aus (Probe=0).", L"La sonda ya está desactivada (Probe=0).",
      L"La sonda ora è disattivata (Probe=0).", L"A sonda agora está desativada (Probe=0).",
      L"Проба теперь выключена (Probe=0).",
      L"探测现已关闭（Probe=0）。"}},
    {Id::UeProbeSetOff,
     {L"Then set Probe=0 in Gyro4All\\Gyro4All.ini.", L"Mettez ensuite Probe=0 dans Gyro4All\\Gyro4All.ini.",
      L"Danach Probe=0 in Gyro4All\\Gyro4All.ini setzen.", L"Después pon Probe=0 en Gyro4All\\Gyro4All.ini.",
      L"Poi imposta Probe=0 in Gyro4All\\Gyro4All.ini.", L"Depois defina Probe=0 em Gyro4All\\Gyro4All.ini.",
      L"Затем задайте Probe=0 в Gyro4All\\Gyro4All.ini.",
      L"然后在 Gyro4All\\Gyro4All.ini 中设置 Probe=0。"}},
    {Id::UeNoRotationMoved,
     {L"Gyro4All probe: no rotation moved the camera, so no profile was created.\n{}See Gyro4All\\Gyro4All-probe.log. The "
      L"gyro works again (default camera).",
      L"Sonde Gyro4All : aucune rotation n'a bougé la caméra, aucun profil n'a donc été créé.\n{}Voir "
      L"Gyro4All\\Gyro4All-probe.log. Le gyroscope refonctionne (caméra par défaut).",
      L"Gyro4All-Sonde: Keine Rotation hat die Kamera bewegt, daher wurde kein Profil erstellt.\n{}Siehe "
      L"Gyro4All\\Gyro4All-probe.log. Das Gyro funktioniert wieder (Standardkamera).",
      L"Sonda de Gyro4All: ninguna rotación movió la cámara, así que no se creó ningún perfil.\n{}Ver "
      L"Gyro4All\\Gyro4All-probe.log. El giroscopio vuelve a funcionar (cámara predeterminada).",
      L"Sonda di Gyro4All: nessuna rotazione ha mosso la visuale, quindi non è stato creato alcun profilo.\n{}Vedi "
      L"Gyro4All\\Gyro4All-probe.log. Il giroscopio funziona di nuovo (visuale predefinita).",
      L"Sonda do Gyro4All: nenhuma rotação moveu a câmera, então nenhum perfil foi criado.\n{}Veja "
      L"Gyro4All\\Gyro4All-probe.log. O giroscópio volta a funcionar (câmera padrão).",
      L"Проба Gyro4All: ни один поворот не сдвинул камеру, поэтому профиль не создан.\n{}См. "
      L"Gyro4All\\Gyro4All-probe.log. Гироскоп снова работает (камера по умолчанию).",
      L"Gyro4All 探测：没有任何旋转数据能转动视角，因此未创建配置文件。\n{}请查看 Gyro4All\\Gyro4All-probe.log。"
      L"陀螺仪已恢复工作（默认视角）。"}},
    {Id::UeUnverifiedGuess,
     {L"An unverified guess is in {} (it will probably not work).\n",
      L"Une hypothèse non vérifiée est dans {} (elle ne fonctionnera probablement pas).\n",
      L"Eine ungeprüfte Vermutung steht in {} (sie wird wahrscheinlich nicht funktionieren).\n",
      L"Hay una suposición sin verificar en {} (probablemente no funcione).\n",
      L"C'è un'ipotesi non verificata in {} (probabilmente non funzionerà).\n",
      L"Há um palpite não verificado em {} (provavelmente não vai funcionar).\n",
      L"Непроверенный вариант записан в {} (скорее всего, он не сработает).\n",
      L"未经验证的猜测已写入 {}（很可能无效）。\n"}},
    {Id::UeNoneMoved,
     {L"Gyro4All probe: none of these rotations moved the camera.\nTurn the camera again with the RIGHT STICK or the MOUSE "
      L"(more than 30°), then stop, to find more.",
      L"Sonde Gyro4All : aucune de ces rotations n'a bougé la caméra.\nTournez de nouveau la caméra avec le STICK DROIT ou la "
      L"SOURIS (plus de 30°), puis arrêtez, pour en trouver d'autres.",
      L"Gyro4All-Sonde: Keine dieser Rotationen hat die Kamera bewegt.\nDreh die Kamera erneut mit dem RECHTEN STICK oder der "
      L"MAUS (mehr als 30°) und halte an, um weitere zu finden.",
      L"Sonda de Gyro4All: ninguna de estas rotaciones movió la cámara.\nVuelve a girar la cámara con el STICK DERECHO o el "
      L"RATÓN (más de 30°) y luego para, para encontrar más.",
      L"Sonda di Gyro4All: nessuna di queste rotazioni ha mosso la visuale.\nRuota di nuovo la visuale con lo STICK DESTRO o "
      L"il MOUSE (più di 30°), poi fermati, per trovarne altre.",
      L"Sonda do Gyro4All: nenhuma dessas rotações moveu a câmera.\nGire a câmera de novo com o ANALÓGICO DIREITO ou o MOUSE "
      L"(mais de 30°) e depois pare, para encontrar mais.",
      L"Проба Gyro4All: ни один из этих поворотов не сдвинул камеру.\nПоверните камеру ещё раз ПРАВЫМ СТИКОМ или "
      L"МЫШЬЮ (больше чем на 30°), затем остановитесь, чтобы найти другие.",
      L"Gyro4All 探测：这些旋转数据都不能转动视角。\n请再次用右摇杆或鼠标转动视角（超过 30°），然后停下，"
      L"以寻找更多数据。"}},
    {Id::UeCaptureNotCompared,
     {L"Gyro4All probe: capture {} could not be compared (see Gyro4All-probe.log).\nKeep turning with the right stick.",
      L"Sonde Gyro4All : la capture {} n'a pas pu être comparée (voir Gyro4All-probe.log).\nContinuez à tourner avec le stick "
      L"droit.",
      L"Gyro4All-Sonde: Aufnahme {} konnte nicht verglichen werden (siehe Gyro4All-probe.log).\nWeiter mit dem rechten Stick "
      L"drehen.",
      L"Sonda de Gyro4All: no se pudo comparar la captura {} (ver Gyro4All-probe.log).\nSigue girando con el stick derecho.",
      L"Sonda di Gyro4All: non è stato possibile confrontare la cattura {} (vedi Gyro4All-probe.log).\nContinua a ruotare con "
      L"lo stick destro.",
      L"Sonda do Gyro4All: não foi possível comparar a captura {} (veja Gyro4All-probe.log).\nContinue girando com o "
      L"analógico direito.",
      L"Проба Gyro4All: снимок {} не удалось сравнить (см. Gyro4All-probe.log).\nПродолжайте поворачивать правым "
      L"стиком.",
      L"Gyro4All 探测：第 {} 次采集无法对比（见 Gyro4All-probe.log）。\n请继续用右摇杆转动视角。"}},
    {Id::UeCaptureDone,
     {L"Gyro4All probe: capture {} of {} done.\nTurn the camera again with the RIGHT STICK or MOUSE (more than 30°, also up or "
      L"down), then stop.",
      L"Sonde Gyro4All : capture {} sur {} faite.\nTournez de nouveau la caméra avec le STICK DROIT ou la SOURIS (plus de 30°, "
      L"aussi vers le haut ou le bas), puis arrêtez.",
      L"Gyro4All-Sonde: Aufnahme {} von {} fertig.\nDreh die Kamera erneut mit dem RECHTEN STICK oder der MAUS (mehr als 30°, "
      L"auch nach oben oder unten), dann anhalten.",
      L"Sonda de Gyro4All: captura {} de {} hecha.\nVuelve a girar la cámara con el STICK DERECHO o el RATÓN (más de 30°, "
      L"también arriba o abajo) y luego para.",
      L"Sonda di Gyro4All: cattura {} di {} fatta.\nRuota di nuovo la visuale con lo STICK DESTRO o il MOUSE (più di 30°, "
      L"anche su o giù), poi fermati.",
      L"Sonda do Gyro4All: captura {} de {} feita.\nGire a câmera de novo com o ANALÓGICO DIREITO ou o MOUSE (mais de 30°, "
      L"também para cima ou para baixo) e depois pare.",
      L"Проба Gyro4All: снимок {} из {} готов.\nПоверните камеру ещё раз ПРАВЫМ СТИКОМ или МЫШЬЮ (больше чем на 30°, "
      L"а также вверх или вниз), затем остановитесь.",
      L"Gyro4All 探测：第 {} 次采集完成，共 {} 次。\n请再次用右摇杆或鼠标转动视角（超过 30°，也要向上或向下），"
      L"然后停下。"}},
    {Id::UeCaptureNoNew,
     {L"Gyro4All probe: capture {} done, no new rotation to test yet.\nTurn the camera again with the RIGHT STICK or MOUSE "
      L"(more than 30°), then stop.",
      L"Sonde Gyro4All : capture {} faite, aucune nouvelle rotation à tester pour l'instant.\nTournez de nouveau la caméra "
      L"avec le STICK DROIT ou la SOURIS (plus de 30°), puis arrêtez.",
      L"Gyro4All-Sonde: Aufnahme {} fertig, noch keine neue Rotation zum Testen.\nDreh die Kamera erneut mit dem RECHTEN "
      L"STICK oder der MAUS (mehr als 30°), dann anhalten.",
      L"Sonda de Gyro4All: captura {} hecha, aún no hay ninguna rotación nueva que probar.\nVuelve a girar la cámara con el "
      L"STICK DERECHO o el RATÓN (más de 30°) y luego para.",
      L"Sonda di Gyro4All: cattura {} fatta, ancora nessuna nuova rotazione da testare.\nRuota di nuovo la visuale con lo "
      L"STICK DESTRO o il MOUSE (più di 30°), poi fermati.",
      L"Sonda do Gyro4All: captura {} feita, nenhuma rotação nova para testar ainda.\nGire a câmera de novo com o ANALÓGICO "
      L"DIREITO ou o MOUSE (mais de 30°) e depois pare.",
      L"Проба Gyro4All: снимок {} готов, новых поворотов для проверки пока нет.\nПоверните камеру ещё раз ПРАВЫМ "
      L"СТИКОМ или МЫШЬЮ (больше чем на 30°), затем остановитесь.",
      L"Gyro4All 探测：第 {} 次采集完成，暂时没有新的旋转数据可测试。\n请再次用右摇杆或鼠标转动视角（超过 30°），"
      L"然后停下。"}},
    {Id::UeProbeReady,
     {L"Gyro4All probe ready to find the camera. In game, turn the camera with the RIGHT STICK or MOUSE (more than 30°), then "
      L"stop. Repeat 3 times.\nThen don't touch the controller while the probe tests what it found.",
      L"Sonde Gyro4All prête à trouver la caméra. En jeu, tournez la caméra avec le STICK DROIT ou la SOURIS (plus de 30°), "
      L"puis arrêtez. Répétez 3 fois.\nEnsuite, ne touchez pas la manette pendant que la sonde teste ce qu'elle a trouvé.",
      L"Gyro4All-Sonde bereit, die Kamera zu finden. Im Spiel die Kamera mit dem RECHTEN STICK oder der MAUS drehen (mehr als "
      L"30°), dann anhalten. 3-mal wiederholen.\nDanach den Controller nicht berühren, während die Sonde testet, was sie "
      L"gefunden hat.",
      L"Sonda de Gyro4All lista para encontrar la cámara. En el juego, gira la cámara con el STICK DERECHO o el RATÓN (más de "
      L"30°) y luego para. Repítelo 3 veces.\nDespués no toques el mando mientras la sonda prueba lo que encontró.",
      L"Sonda di Gyro4All pronta a trovare la visuale. In gioco, ruota la visuale con lo STICK DESTRO o il MOUSE (più di 30°), "
      L"poi fermati. Ripeti 3 volte.\nPoi non toccare il controller mentre la sonda testa ciò che ha trovato.",
      L"Sonda do Gyro4All pronta para encontrar a câmera. No jogo, gire a câmera com o ANALÓGICO DIREITO ou o MOUSE (mais de "
      L"30°) e depois pare. Repita 3 vezes.\nDepois não toque no controle enquanto a sonda testa o que encontrou.",
      L"Проба Gyro4All готова искать камеру. В игре поверните камеру ПРАВЫМ СТИКОМ или МЫШЬЮ (больше чем на 30°), "
      L"затем остановитесь. Повторите 3 раза.\nПосле этого не трогайте контроллер, пока проба проверяет найденное.",
      L"Gyro4All 探测已准备好寻找摄像机。请在游戏中用右摇杆或鼠标转动视角（超过 30°），然后停下。重复 3 次。"
      L"\n之后在探测测试结果期间，请勿触碰手柄。"}},
    {Id::UeAutoProbe,
     {L"Gyro4All: this camera ignores the gyro. To teach it to Gyro4All, turn the camera with the RIGHT STICK or MOUSE (more "
      L"than 30°), then stop. Repeat 3 times.\nThen don't touch the controller for a few seconds.{}",
      L"Gyro4All : cette caméra ignore le gyroscope. Pour l'apprendre à Gyro4All, tournez la caméra avec le STICK DROIT ou la "
      L"SOURIS (plus de 30°), puis arrêtez. Répétez 3 fois.\nEnsuite, ne touchez pas la manette pendant quelques secondes.{}",
      L"Gyro4All: Diese Kamera ignoriert das Gyro. Um sie Gyro4All beizubringen, die Kamera mit dem RECHTEN STICK oder der "
      L"MAUS drehen (mehr als 30°), dann anhalten. 3-mal wiederholen.\nDanach den Controller ein paar Sekunden nicht "
      L"berühren.{}",
      L"Gyro4All: esta cámara ignora el giroscopio. Para enseñársela a Gyro4All, gira la cámara con el STICK DERECHO o el "
      L"RATÓN (más de 30°) y luego para. Repítelo 3 veces.\nDespués no toques el mando durante unos segundos.{}",
      L"Gyro4All: questa visuale ignora il giroscopio. Per insegnarla a Gyro4All, ruota la visuale con lo STICK DESTRO o il "
      L"MOUSE (più di 30°), poi fermati. Ripeti 3 volte.\nPoi non toccare il controller per qualche secondo.{}",
      L"Gyro4All: esta câmera ignora o giroscópio. Para ensiná-la ao Gyro4All, gire a câmera com o ANALÓGICO DIREITO ou o "
      L"MOUSE (mais de 30°) e depois pare. Repita 3 vezes.\nDepois não toque no controle por alguns segundos.{}",
      L"Gyro4All: эта камера не реагирует на гироскоп. Чтобы Gyro4All её изучил, поверните камеру ПРАВЫМ СТИКОМ или "
      L"МЫШЬЮ (больше чем на 30°), затем остановитесь. Повторите 3 раза.\nПосле этого несколько секунд не трогайте "
      L"контроллер.{}",
      L"Gyro4All：此视角不响应陀螺仪。要让 Gyro4All 学习它，请用右摇杆或鼠标转动视角（超过 30°），然后停下。重复 3 "
      L"次。\n之后几秒内请勿触碰手柄。{}"}},
    {Id::UeCancelKey,
     {L" {} cancels.", L" {} annule.", L" {} bricht ab.", L" {} cancela.", L" {} annulla.", L" {} cancela.",
      L" {} - отмена.",
      L"按 {} 取消。"}},
    // --- Godot
    {Id::GodotSearching,
     {L"Gyro4All: looking for this game's camera.\nTurn it with the RIGHT STICK or the MOUSE, also up and down, and let it rest "
      L"now and then.\nUntil it is found the gyro works as the right stick.",
      L"Gyro4All : recherche de la caméra de ce jeu.\nTournez-la avec le STICK DROIT ou la SOURIS, aussi vers le haut et le bas, "
      L"et laissez-la immobile de temps en temps.\nEn attendant, le gyroscope agit comme le stick droit.",
      L"Gyro4All: Die Kamera dieses Spiels wird gesucht.\nDrehe sie mit dem RECHTEN STICK oder der MAUS, auch nach oben und "
      L"unten, und lass sie ab und zu ruhen.\nBis dahin wirkt das Gyro als rechter Stick.",
      L"Gyro4All: buscando la cámara de este juego.\nGírala con el STICK DERECHO o el RATÓN, también arriba y abajo, y déjala "
      L"quieta de vez en cuando.\nHasta encontrarla, el giroscopio funciona como stick derecho.",
      L"Gyro4All: ricerca della visuale di questo gioco.\nRuotala con lo STICK DESTRO o il MOUSE, anche su e giù, e lasciala "
      L"ferma ogni tanto.\nFinché non viene trovata, il giroscopio funziona come stick destro.",
      L"Gyro4All: procurando a câmera deste jogo.\nGire-a com o ANALÓGICO DIREITO ou o MOUSE, também para cima e para baixo, e "
      L"deixe-a parada de vez em quando.\nAté encontrá-la, o giroscópio funciona como analógico direito.",
      L"Gyro4All: поиск камеры этой игры.\nПоворачивайте её ПРАВЫМ СТИКОМ или МЫШЬЮ, а также вверх и вниз, и время от "
      L"времени давайте ей замереть.\nПока камера не найдена, гироскоп работает как правый стик.",
      L"Gyro4All：正在查找此游戏的摄像机。\n请用右摇杆或鼠标转动视角，也要上下转动，并不时让视角静止片刻。\n"
      L"找到之前，陀螺仪作为右摇杆工作。"}},
    {Id::GodotPitchMissing,
     {L"Gyro4All: the camera's left/right turn was found.\nNow look UP and DOWN with the RIGHT STICK or the MOUSE, and let it rest.",
      L"Gyro4All : la rotation gauche/droite de la caméra est trouvée.\nRegardez maintenant vers le HAUT et le BAS avec le STICK "
      L"DROIT ou la SOURIS, puis laissez-la immobile.",
      L"Gyro4All: Die Links-/Rechtsdrehung der Kamera wurde gefunden.\nSchau jetzt mit dem RECHTEN STICK oder der MAUS nach OBEN "
      L"und UNTEN und lass sie dann ruhen.",
      L"Gyro4All: encontrado el giro a izquierda y derecha de la cámara.\nAhora mira ARRIBA y ABAJO con el STICK DERECHO o el "
      L"RATÓN, y déjala quieta.",
      L"Gyro4All: trovata la rotazione sinistra/destra della visuale.\nOra guarda SU e GIÙ con lo STICK DESTRO o il MOUSE, poi "
      L"lasciala ferma.",
      L"Gyro4All: o giro para a esquerda e a direita da câmera foi encontrado.\nAgora olhe para CIMA e para BAIXO com o ANALÓGICO "
      L"DIREITO ou o MOUSE, e deixe-a parada.",
      L"Gyro4All: поворот камеры влево и вправо найден.\nТеперь посмотрите ВВЕРХ и ВНИЗ ПРАВЫМ СТИКОМ или МЫШЬЮ и дайте "
      L"камере замереть.",
      L"Gyro4All：已找到视角的左右转动。\n现在请用右摇杆或鼠标向上和向下看，然后让视角静止。"}},
};

// The format fields of a text ("{}", "{:.0f}"), one after the other.
constexpr bool same_fields(const wchar_t* a, const wchar_t* b) {
    const auto next = [](const wchar_t*& p) {
        while (*p && *p != L'{') ++p;
    };
    for (;;) {
        next(a);
        next(b);
        if (!*a || !*b) return !*a && !*b;
        while (*a && *b && *a == *b && *a != L'}') ++a, ++b;
        if (*a != L'}' || *b != L'}') return false;
        ++a, ++b;
    }
}

constexpr int field_count(const wchar_t* p) {
    int n = 0;
    for (; *p; ++p) n += *p == L'{';
    return n;
}

// Every Id has its row, in enum order, no language is left empty, and every language has English's fields.
constexpr bool rows_complete() {
    if (sizeof(kRows) / sizeof(kRows[0]) != size_t(Id::Count)) return false;
    for (size_t i = 0; i < size_t(Id::Count); ++i) {
        if (kRows[i].id != Id(i)) return false;
        for (const wchar_t* t : kRows[i].text)
            if (!t || !*t || !same_fields(t, kRows[i].text[0])) return false;
    }
    return true;
}
static_assert(rows_complete(), "notice_text: one row per Id, in enum order, every language filled with English's fields");

// The language of the notices: a column of kRows (settings_text::language_index). Any thread.
inline std::atomic<int> g_language{0};
inline void set_language(int language) { g_language.store(language >= 0 && language < kLanguageCount ? language : 0); }

// The font of the notices. Chinese names its own: Segoe UI has no Chinese glyphs, and Windows' substitute may be a Japanese
// font on a system in another language.
inline const wchar_t* font_face() { return g_language.load() == kChinese ? L"Microsoft YaHei UI" : L"Segoe UI"; }

// The notice's text in the current language, its fields filled with `args` (as many as the text has, checked here).
template <Id id, class... Args>
std::wstring text(const Args&... args) {
    static_assert(field_count(kRows[size_t(id)].text[0]) == sizeof...(Args), "notice_text: wrong number of arguments");
    const wchar_t* format = kRows[size_t(id)].text[g_language.load()];
    if constexpr (sizeof...(Args) == 0) return format;
    else return std::vformat(std::wstring_view(format), std::make_wformat_args(args...));
}

}  // namespace gyro4all::notice
