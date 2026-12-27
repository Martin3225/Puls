# Puls: podrobný návod

Co přesně Puls dělá, klávesy a pokyny pro vývoj. Stručné představení s obrázky je v [README](../README.md). [In English](manual.md)

Puls mluví česky i anglicky podle jazyka systému. Napevno ho nastavíš v Nastavení v části Vzhled.

## Instalace

Na Arch Linuxu z AUR, třeba příkazem `paru -S puls-player-bin`; balíček `puls` tentýž program přeloží až u tebe. Pro ostatní distribuce jsou připravené balíčky a AppImage, viz [README](../README.md#install). Ze zdrojového kódu:

```bash
scripts/install.sh
```

Sestaví přehrávač a nainstaluje ho jen pro tebe do `~/.local`. Odebrat jde příkazem `scripts/install.sh --remove`, statistiky a nastavení přitom zůstanou.

Ke stahování a videu je potřeba `yt-dlp` a `deno` nebo Node 22, k synchronizaci `rsync` a KDE Connect. Na Arch Linuxu:

```bash
sudo pacman -S --needed yt-dlp deno rsync kdeconnect
```

Jinde správný příkaz ukáže stránka Stahování, když `yt-dlp` chybí. Debian a Ubuntu mají obojí na YouTube příliš staré, takže se tam stahuje přímo od autorů do `~/.local/bin`. Aktualizuje se to příkazy `yt-dlp -U` a `deno upgrade`.

AppImage má všechno potřebné v sobě, kromě PipeWire a ovladačů grafiky. Oproti balíčkům kreslí dál, i když ho zakrývá jiné okno, a video dekóduje procesorem.

## Co umí

- **Přehrávání:** prolínání 0 až 12 s, bez mezer mezi skladbami, stejná hlasitost všech skladeb, fronta přesně v pořadí, v jakém bude hrát.
- **Soubory odjinud:** hudbu jde otevřít ze správce souborů (Otevřít v…), přetáhnout do okna nebo předat příkazem `puls soubor`, i celou složku. Zahraje se hned a fronta pokračuje po ní. Co není ve složce s hudbou, to se nikam nezapisuje: ani do knihovny, ani do statistik.
- **Ekvalizér a efekty:** po instalaci vypnuté, zapíná se klávesou E, ikonou naproti hlasitosti nebo v nastavení. Prostřední tlačítko myši na ikoně ekvalizér zapne a vypne; když je zapnutý, kolečko nad ikonou přepíná profily. Posuvníky, které jsi posunul a neuložil, zůstanou, jak jsou. Hotové profily i vlastní, ke každému křivka toho, co se zvukem opravdu dělá. K tomu šířka sterea, dozvuk místnosti, sluchátka jako reproduktory a noční poslech. Předzesílení se nastavuje samo: ztlumí hudbu o tolik decibelů, kolik má křivka v nejvyšším bodě, a při přehrávání se nemění. Když ekvalizér vypneš, Puls stáhne hlasitost, aby hudba bez předzesílení nevyskočila, a po zapnutí ji zase zvedne. O kolik, to odhaduje podle běžné hudby, takže se jednotlivé skladby můžou trochu lišit.
- **Vzhled:** okno bere barvy z obalu skladby. Skladby bez obalu mají barvu zvýraznění ze systému, nebo každá svou vlastní, když si v Nastavení v části Vzhled zapneš náhodné barvy. Obal pulzuje do basů; pozadí stojí, dokud to na stejném místě nevypneš.
- **Knihovna:** složky fungují jako playlisty. Výchozí řazení je podle času změny souboru, nejnovější nahoře. Hledání se ukáže po Ctrl+F a zavře klávesou Esc. Řazení a přepnutí na seznam nebo obaly je v nabídce vpravo od záložek.
- **Video:** u skladeb, které mají v metadatech odkaz na YouTube nebo aspoň adresu náhledu, přehraje obraz přímo na místě obalu: klávesou V nebo z nabídky pod pravým tlačítkem na obalu, kde se i vypne. Kliknutím na něj se zvětší na celé okno. Zvuk je vždycky ze souboru na disku. Po 20 sekundách Puls uloží video i to k další skladbě, takže příště hrají z disku, bez internetu a i když už na YouTube nejsou. Můžou zabrat 10 GB; když místo dojde, smažou se ta, která nikdo neviděl nejdéle. Limit je v Nastavení a dá se tam i vypnout celé ukládání. Ve vyšší kvalitě se video uloží znovu, až ho příště pustíš, nižší kvalita na uložených videích nic nemění.
- **Stahování:** vlož odkaz na video nebo playlist (Ctrl+V kdekoliv v okně). Uloží se m4a s celým náhledem, názvem, interpretem, popisem a odkazem. Co už v knihovně je, to se přeskočí: pozná se to podle odkazu, a když chybí, podle názvu a délky.
- **Synchronizované playlisty:** na stránce Stahování přidej odkaz na playlist a vyber, kam jeho skladby patří. Co do něj na YouTube přibude, to se pak stáhne jedním kliknutím, nebo při každém spuštění, když si to zapneš. Funguje to jen jedním směrem: když skladba z playlistu zmizí, Puls nic nemaže, a co jsi smazal ty, to se nevrátí. Playlist musí být veřejný nebo neveřejný, ne soukromý, protože Puls se nikam nepřihlašuje. Živá vysílání se vynechávají.
- **Statistiky:** počítají se od prvního spuštění. Jako přehrání platí aspoň polovina skladby nebo čtyři minuty.
- **Mixy:** čistá náhoda, podle nálady, podle poslechu a vlastní pravidla. Nálady potřebují, aby byly skladby změřené; měření spustíš sám, nebo ho v Nastavení v části Knihovna necháš na Pulsu, ať změří každou novou skladbu.
- **Telefon:** obousměrná synchronizace přes KDE Connect a rsync. Nejdřív ukáže, co se bude dít, a nic nemaže, dokud si to nevybereš a nepotvrdíš. Když se skladba změnila na obou stranách, zeptá se, která verze platí. Když má každá strana skladby v jiných složkách, vybereš, čí uspořádání je správné, a druhá strana se srovná podle něj. Co je jen na jedné straně, jde místo zkopírování smazat. Každou volbu jde udělat pro všechny skladby naráz, nebo kliknutím jen pro jednu. Hudba může být ve vnitřním úložišti i na paměťové kartě. Složka se jmenuje podle té v počítači (`Music/Hudba`), dokud nezadáš jinou, a když v telefonu chybí, Puls ji na požádání vytvoří.

## Zásady, které hlídají testy

- Úprava metadat, stahování ani synchronizace nemění čas změny existujících souborů.
- Přehrávač soubory sám nepřejmenovává ani nepřesouvá. Jen synchronizace zopakuje na druhé straně přesun, který uděláš ty.
- Metadata se zapisují do kopie. Ta nahradí původní soubor, až když se ověří, že je v ní zvuk do posledního bajtu stejný.
- Co synchronizace v počítači nahradí nebo na tvoje přání smaže, to jde do koše. Telefon koš nemá, proto se před mazáním v něm vždycky ptá.
- S vypnutým ekvalizérem a efekty se na zvuku nemění ani bit. Se zapnutými nic nelupne a výstup nikdy nepřekročí plný rozsah.
- Když okno není vidět nebo hudba nehraje, nic se nekreslí a nepočítá. V KDE to platí i pro okno schované pod jiným, třeba pod hrou přes celou obrazovku; přehrávač k tomu ale musí být nainstalovaný.

## Klávesy

| Klávesa | Co udělá |
| --- | --- |
| Mezerník | přehrát, pozastavit |
| Ctrl+→, Ctrl+← | další, předchozí skladba |
| →, ← | posun o 5 s |
| Ctrl+Shift+C | zkopírovat odkaz na YouTube |
| Ctrl+V | stáhnout odkaz ze schránky |
| Ctrl+E | upravit metadata |
| Ctrl+F | hledat |
| Ctrl+Tab, Ctrl+Shift+Tab | další, předchozí záložka |
| Ctrl+1 až Ctrl+9 | přímo na záložku |
| šipky, Tab, Page Up, Page Down, Home, End | vybrat skladbu, složku, interpreta nebo mix, i v hledání |
| Enter | přehrát nebo otevřít vybrané |
| Ctrl+Enter | zařadit vybranou skladbu jako další |
| Menu, Shift+F10 | nabídka vybrané skladby |
| Ctrl+D | přidat do oblíbených nebo odebrat; vybraná skladba, jinak ta, která hraje |
| Delete, Alt+↑, Alt+↓ | ve frontě: odebrat, posunout vybranou skladbu |
| Ctrl+L | na skladbu, která hraje |
| S, R | náhodné pořadí, opakování |
| Ctrl+↑, Ctrl+↓, kolečko nad ikonou zvuku | hlasitost |
| E | ekvalizér a efekty |
| prostřední tlačítko, kolečko nad ikonou ekvalizéru | zapnout a vypnout ekvalizér, předchozí a další profil |
| pravé tlačítko na skladbě nebo na obalu | nabídka skladby |
| F, V, F11 | vizualizace, video, celá obrazovka |
| Esc | zpět |
| Ctrl+, | nastavení |
| F1, ? | všechny zkratky |
| Ctrl+Q | ukončit |

## Kde co je

| Místo | Obsah |
| --- | --- |
| `~/.config/puls/puls.conf` | nastavení |
| `~/.local/share/puls/puls.db` | statistiky, hodnocení, nálady, mixy, synchronizované playlisty (SQLite) |
| `~/.local/share/puls/videos` | uložená videa, dají se kdykoliv smazat |
| `~/.cache/puls` | zmenšené obaly, dá se kdykoliv smazat |

## Pro vývoj

C++20 a Qt 6/QML. Zvuk jde vlastní cestou: FFmpeg → mixér → PipeWire. Video kreslí libmpv, metadata čte a zapisuje TagLib.

| Složka | Obsah |
| --- | --- |
| `src/audio` | dekódování, prolínání, výstup |
| `src/dsp` | ekvalizér, efekty, hlasitost, tempo, spektrum |
| `src/core` | databáze, knihovna, metadata, fronta, mixy, statistiky, porovnání s telefonem |
| `src/app` | propojení s oknem a s ostatními programy |
| `qml`, `shaders` | vzhled |
| `i18n` | překlady; texty v kódu jsou anglicky, po jejich změně `cmake --build build -t update_translations` |
| `tests` | testy; `scripts/ui-test.sh <složka s hudbou>` ovládá skutečné okno na skryté obrazovce, s knihovnou `libei` i skutečnou myší |

```bash
cmake -B build -G Ninja
cmake --build build
ctest --test-dir build
```

Balíčky pro ostatní distribuce se sestavují, testují a zkoušejí v kontejnerech, k čemuž je potřeba `podman`, a ke zkoušce i KWin, Spectacle a FFmpeg:

```bash
packaging/build.sh ubuntu26.04    # nebo fedora45, tumbleweed, arch, appimage; výsledek je v build/packages
packaging/try.sh build/packages/puls_1.1.0-1~ubuntu26.04_amd64.deb ubuntu:26.04
```

Druhý skript balíček nainstaluje do čistého systému, spustí v něm Puls na skryté obrazovce, přehraje skladbu v každém formátu a obrázky okna nechá v `build/tries`.

Jestli balíčky v AUR pořád fungují se současným Arch Linuxem, se každý den kontroluje na GitHubu, a jednou týdně se tam `puls` přeloží i ze zdrojového kódu (`.github/workflows/aur.yml`).

Proměnná `PULS_HOME=/nějaká/složka` spustí přehrávač s odděleným profilem a `PULS_AUDIO_OUTPUT=null` bez zvuku.
