# OneClient 1.8.9 Ornithe su Xbox

Bandit Launcher include il profilo **OneClient 1.8.9 Ornithe**. Non è un launcher separato: usa lo stesso host UWP, lo stesso login Microsoft, lo stesso controllo del possesso di Minecraft Java e gli stessi download in `LocalState`.

Il pack ufficiale [oneclient-1.8.9-ornithe-multimc.zip](https://data-v2.polyfrost.org/oneclient/bundles/generated/oneclient-1.8.9-ornithe-multimc.zip) usa **Pylon 0.3.3** (LWJGL3 + SDL3) sul desktop. Su Xbox i JNI Win32 di Pylon chiudono Bandit. Questo profilo avvia 1.8.9 Ornithe con lo **stesso shim LWJGL2 UWP di Soar** (`lwjgl-windows-amd64.dll`), senza caricare Pylon. Il profilo Xbox seleziona 11 mod del pacchetto ufficiale. CrashPatch 2.3.1 richiede OneConfig e PolyCompose, escluse su Xbox. Overlay OneConfig e le altre mod native restano fuori.

## Versioni bloccate

Il [lockfile](../config/oneclient-1.8.9-ornithe.json) descrive il bundle MultiMC del 13 dicembre 2026 e i metadati Packwiz di [DataStorageV2](https://github.com/Polyfrost/DataStorageV2/tree/afacbb733021d9441946ea9de4a0d2e5ff7a5d09).

| Componente | Versione |
| --- | --- |
| Minecraft e indice asset | 1.8.9, indice 1.8 |
| Java | 25 (`java-runtime-epsilon`) |
| Fabric Loader | 0.20.1 |
| Launch version | `fabric-loader-0.20.1-1.8.9-ornithe-gen2` |
| Mappings | Calamus Intermediary Gen 2 per 1.8.9 |
| TinyRemapper e Mapping IO nel loader | 0.15.0 e 0.9.1 |
| Mixin e MixinExtras | 0.17.5+mixin.0.8.7 e 0.5.5 |
| ASM | 9.10.1 |
| Ornithe Standard Libraries e Kotlin | 0.22.2 e 1.14.4+kotlin.2.5.0 |
| LWJGL 2 dichiarato nel bundle | 2.9.4+legacyfabric.15 |
| Pylon nel bundle | 0.3.3, con SDL3 |
| Legacy LWJGL3 da Modrinth | 1.2.11+1.8.9, con LWJGL 3.4.1 (solo nativi) |
| OneConfig, PolyCompose e PolyPlus | 1.11.2, 3.1.6 e 2.6.8 |

I file sono scaricati dai CDN di origine e verificati per dimensione e SHA-1. Con `-BundlePath` lo script verifica anche SHA-256 del bundle. Nessuna mod OneClient o copia del client Mojang viene inserita nell'APPX.

```powershell
.\scripts\tests\test-oneclient-lockfile.ps1
.\scripts\get-oneclient-dependencies.ps1 -Destination staging/cache/oneclient
.\scripts\tests\test-oneclient-remap.ps1 -DependencyDir staging/cache/oneclient -JavaHome $env:JAVA_HOME
```

Per l'APPX, Bandit riutilizza il Java corrente se è già 25. Altrimenti include un JDK 25 separato con le patch `java.base`, ZipFS e AWT. Fabric Loader 0.20.1 usa gli overload ZipFS con `AccessMode`; la build conserva `FileSystemUtil` upstream per quella versione. Minecraft 1.8.9 usa l'etichetta di sessione `mojang` per il token emesso dopo il login Microsoft.

## Percorso grafico e input

1. Minecraft 1.8.9 chiama `org.lwjgl.opengl.Display` (LWJGL 2.9.4).
2. Bandit mette `lwjgl-windows-amd64.dll` (shim CoreWindow, stesso di Soar) in `java.library.path`.
3. Lo shim pubblica CoreWindow, GameInput e Mesa D3D12 in profilo compatibilità.
4. Pylon non è caricato. OpenAL desktop non è caricato.
5. Le skin 64×32 e 64×64 vengono convertite in memoria senza chiamare `BufferedImage.getGraphics()`, che su Xbox tenta di enumerare i monitor Win32. Anche le texture a strati e gli stendardi vengono composti in memoria con trasparenza, mantenendo la colorazione originale di Minecraft.

## Controlli Xbox (1.8.9)

Il mapping GameInput è nello shim LWJGL2 UWP (come Soar), non nel driver SDL. Non usa i mixin Yarn del controller Fabric 1.20+.

| Input | In gioco (mouse grabbed) | Nei menu |
| --- | --- | --- |
| Stick sinistro | WASD | Cursore |
| Stick destro | Sguardo | Cursore |
| RT / LT | Attacco / usa | — |
| A | Salto | Click sinistro |
| Click analogico destro / sinistro | Sneak / sprint | — |
| Y | Inventario | — |
| B | Drop | Esc |
| LB / RB | Hotbar | — |
| Start | Pausa | Esc |
| View/Back | Chat | Chat |
| X (menu) | — | Click destro |

Le impostazioni `config/bandit-controller.properties` del layer Fabric 1.16.5–1.21.11 non si applicano a questo profilo.

## Prestazioni e pannello mod

Al primo avvio del nuovo profilo video, Bandit salva le impostazioni esistenti in `options.txt.before-oneclient-video-v1` e imposta 3 chunk, grafica veloce, particelle minime, VBO attivi, rendering diretto, FPS illimitati e VSync disattivato. Disattiva nuvole, ombre delle entità, illuminazione uniforme e mipmap. Le modifiche successive nelle opzioni video vengono conservate.

Nel menu principale seleziona **OneClient [+]** in alto a sinistra con A. Il contatore include le due librerie e mostra le mod effettivamente rilevate da Fabric. Le ultime cinque righe sono modificabili. L’asterisco segnala modifiche che richiedono il riavvio di Bandit. Per confrontare le prestazioni su un server affollato, disattiva 3D Skin Layers, Wavey Capes e ItemPhysic Lite e misura nello stesso punto. Per ripristinarle seleziona di nuovo le stesse righe e riavvia.

Il pulsante **Hardware HUD** attiva o nasconde CPU, renderer OpenGL e tempi medi sullo schermo. Se OSHI non identifica la CPU, F3 usa il nome CPUID esposto dalla macchina virtuale o, in mancanza, il produttore o l’architettura. Il numero di processori logici è quello visibile alla JVM. La riga GL riporta il renderer del contesto di gioco. Host DXGI identifica separatamente l’adattatore hardware del launcher quando disponibile. La dicitura Software evidenzia i renderer software riconosciuti. Un nome generico non conferma l’accelerazione hardware. Frame indica l’intervallo medio tra due aggiornamenti. Display misura il tempo in Display.update, inclusi presentazione ed eventi, e non equivale al tempo GPU.

### Argentum e Polydium su Xbox

Nel pannello OneClient, **Argentum+Polydium** cambia modalità al riavvio. Il contatore delle 11 mod Fabric resta invariato perché Bandit carica singoli mixin dai JAR ufficiali locali. Verifica SHA-256 di Argentum 1.2.0, Polydium 1.4.30 e della libreria JOML inclusa prima di registrarli in Knot.

- **Direct** è la scelta iniziale. Riutilizza il volume di visibilità, riduce le letture di matrici OpenGL, raggruppa i poligoni delle parti dei modelli e gli sfondi dei tooltip. Usa le cache di collisione e le ottimizzazioni per chunk, ologrammi e bordi del mondo. Conserva le opzioni video esistenti, con rendering diretto predefinito.
- **HUD** abilita anche i framebuffer se supportati per permettere a Polydium di riutilizzare i fotogrammi dell’interfaccia. La cache si attiva in base al carico e alla configurazione di Polydium. Il passaggio aggiuntivo può costare FPS.
- **Base** esclude i nuovi mixin. Se Bandit si chiude prima di raggiungere il menu, al tentativo successivo passa a Base. Per forzarlo da Remote Files scrivi `BASE` in `config/bandit-render-mode` nel profilo.

Il controllo di visibilità usa un vertice estremo per piano per escludere chunk ed entità fuori dall’inquadratura. Le query di occlusione attraverso muri, il renderer del terreno Celeritas e l’instancing completo di Argentum richiedono altre API. I test su Java 25 applicano le trasformazioni con le 11 mod, verificano 10.000 casi di visibilità per modalità ottimizzata e simulano il ripristino senza avviare il gioco.

## Download automatico

Il manifesto `runtime/manifests/1.8.9-fabric-0.20.1.tsv` elenca client, asset, librerie, le 80 mod, il resource pack e Legacy LWJGL3. Dopo il login, `EnsureRuntimeDownloads` li scrive in `LocalState/game/...`. All'avvio Bandit:

- passa a Fabric i JAR indicati in `xboxMods` tramite `-Dfabric.addMods`
- carica OSL e Fabric Language Kotlin, più Sarcio, Starlight, Async Logger ed Exploint per memoria, illuminazione, log e particelle
- aggiunge Legacy Skin Layers, Legacy Wavey Capes, ItemPhysicLite, Tooltip Scroll e Keyyyyyyyy
- mostra nel menu le ottimizzazioni rilevate da Fabric e in gioco il valore FPS di Minecraft
- ignora la vecchia cartella `LocalState/runtime/oneclient-mods`
- disabilita `crashpatch` per ID anche se è presente nel profilo, senza cancellare file
- copia il resource pack nella cartella del profilo

Gli altri profili restano invariati.

## Incompatibilità reali

| Componente | Stato | Note |
| --- | --- | --- |
| Pylon 0.3.3 | Esclusa | JNI LWJGL3/SDL3 Win32: su Xbox chiude Bandit. Display usa lo shim LWJGL2. |
| Legacy LWJGL3 come mod Fabric | Non caricata | Non serve: lo shim è `lwjgl-windows-amd64.dll`. |
| SDL3 desktop nel JAR Pylon | Non caricato | Pylon non è in `fabric.addMods`. |
| WindowsPriorityBoost 1.0.0 | Esclusa | Priorità processo desktop / JNA 5.19. Il compat mod la `breaks`. |
| PolyPlus 2.6.8 | Esclusa | `EOSSDK-Win64-Shipping.dll`, `xaudio2_9redist.dll`, rnnoise. Native crash su UWP. |
| Spark | Esclusa | Profiler nativo Windows. |
| PolyBlur / LegacyGuiBlur | Escluse | Post-shader che su Mesa/D3D12 hanno già ucciso Soar. |
| Screencapper | Esclusa | Cattura schermo desktop / AWT. |
| OpenAL desktop | Rimosso dal JAR e dai nativi | Stesso fail-fast di Soar. L'audio resta muto su UWP. Se Paulscode ha eliminato la mappa delle sorgenti, il controllo di riproduzione restituisce falso. |
| JNA 5 `jnidispatch` | Non usato | 1.8.9 / oshi è JNA 3.4. Il JNA 5 del package abortisce il processo. |
| OneConfig / PolyCompose | Esclusi | Overlay e `lwjgl-stb` nativi. Si possono riabilitare dopo un boot stabile. |
| Argentum e Polydium | Integrazione parziale | Sei mixin di Argentum e nove di Polydium, più altri sette in modalità HUD. Le mod desktop complete, Argentum Extras e Cera restano escluse. |
| Slipstream | Esclusa | Il presenter OpenGL della versione 0.2.0 è implementato solo per macOS. |
| Mixin Yarn del controller Bandit | Non usati | 1.8.9 Ornithe usa Calamus `net/minecraft/unmapped/C_*`, non Yarn. |

## Verifiche

| Ambiente | Verifica |
| --- | --- |
| Cloud Linux | Lockfile e catalogo. Download e remapping Java 25 / Calamus quando il JDK 25 è presente. I manifest Soar e Fabric moderni non vengono toccati. |
| GitHub Actions Windows | Il workflow [OneClient x64](../.github/workflows/oneclient-x64.yml) ripete lockfile, download, remapping, test crash, compilazione APPX x64 e presenza di GLFW, SDL3, loader 0.20.1 e compat mod. Non avvia Minecraft. |
| Xbox Series S/X fisica | Login Microsoft reale, contesto Mesa sul CoreWindow, mapping GameInput, transizioni menu/gioco. Overlay OneConfig, audio e PolyPlus restano fuori da questo taglio. |

[Bandit Launcher e licenza](../LICENSE) © veroxsity / BanditVault. Le dipendenze restano sotto le proprie licenze. [Fabric Loader](https://github.com/FabricMC/fabric-loader/tree/0.20.1) | [Pylon](https://github.com/notdevcody/pylon/tree/v0.3.3) | [Legacy LWJGL3](https://modrinth.com/mod/moehreag-legacy-lwjgl3/version/1.2.11%2B1.8.9) | [OneClient / Polyfrost](https://polyfrost.org/projects/oneclient)
