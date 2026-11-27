# Mateo DAW  (etap 1)

Prosty DAW pod Windows 64-bit do nagrywania i miksowania wokali na gotowym podkładzie WAV.

## Co potrafi (etap 1)
- Ślady **AUDIO**, **BUS** (grupy, np. chórki) i **FX** (powroty efektów zasilane wysyłkami), szyna **MASTER**
- Nagrywanie (ASIO / WASAPI), wybór wejścia mono lub stereo na śladzie, odsłuch wejścia (I), kompensacja opóźnienia nagrania
- Import WAV / AIFF / FLAC / MP3 (przeciągnij plik na oś czasu albo IMPORT)
- Klipy: przesuwanie (także na inny ślad), przycinanie krawędzi, fade in/out (kwadraciki u góry klipu), podział (S), duplikat (D), usuwanie (Del), gain klipu (prawy klik)
- Siatka taktów i tempo, SNAP, metronom (CLICK), pętla (przeciągnij w górnej połowie linijki), LOOP
- Mikser: 6 insertów VST3 na kanał (klik = dodaj / otwórz, prawy klik = bypass / usuń), 4 wysyłki (pre/post) do śladów FX, wyjście na Master lub bus, pan, fader, mierniki
- Zapis / otwieranie projektu (.mdaw), eksport miksu do WAV 24-bit (cały utwór albo zakres pętli)

## Skróty
Spacja play/stop · R nagrywanie · Home początek · L pętla · C metronom · S podział · D duplikat · Del usuń klip ·
Tab mikser · + / - zoom · Ctrl+S zapis · Ctrl+O otwórz · Ctrl+N nowy · Ctrl+kółko zoom · Shift+kółko przewijanie

## Budowanie na GitHubie (repozytorium PRYWATNE)
1. Nowe repozytorium **Private**, np. `MateoDAW`.
2. Wgraj pliki (luzem): `CMakeLists.txt`, `installer.iss`, `icon.png`, `Main.cpp`, `Engine.h`, `Engine.cpp`, `Theme.h`,
   `ArrangeView.h`, `ArrangeView.cpp`, `MixerView.h`, `MixerView.cpp`, `MainComponent.h`, `MainComponent.cpp`.
3. **ASIO (dla RME):** pobierz ASIO SDK ze strony Steinberga, rozpakuj, wejdź do folderu `common` i wgraj do repozytorium
   3 pliki: `asio.h`, `asiosys.h`, `iasiodrv.h` (luzem, obok pozostałych). Bez nich program zbuduje się bez ASIO.
4. **Add file → Create new file** → `.github/workflows/build.yml` → wklej zawartość `build.yml`.
5. **Actions** → po zielonym ptaszku pobierz **Mateo-DAW-Setup** → rozpakuj → uruchom `MateoDAW_Setup_0.1.0.exe`.
   Windows może pokazać „System Windows ochronił ten komputer” → **Więcej informacji** → **Uruchom mimo to**.

## Pierwsze uruchomienie
1. **AUDIO** → typ urządzenia **ASIO** → **ASIO MADIface / RayDAT** → bufor 64–256.
2. **PLUGINS** → skanowanie wtyczek VST3 (C:\Program Files\Common Files\VST3).
3. Przeciągnij podkład WAV na oś czasu, dodaj ślad wokalu, wybierz wejście, uzbrój **R**, naciśnij **REC**.
   Odsłuch: przez TotalMix (wtedy **I** wyłączone) albo w DAW (włącz **I**, by słyszeć się z wtyczkami).
