# OneClient 1.8.9 Ornithe su Xbox

Bandit Launcher include il profilo **OneClient 1.8.9 Ornithe**. Non è un launcher separato: usa lo stesso host UWP, lo stesso login Microsoft, lo stesso controllo del possesso di Minecraft Java e gli stessi download in `LocalState`.

## Profili OneClient sperimentali

Dopo un avvio interrotto o un aggiornamento dal vecchio Original, Bandit riparte in **Base**. Apri **OneClient [+] → Client / Render**, scegli la modalità, chiudi completamente Bandit e riaprilo.

- **Original** carica 14 JAR del [pacchetto ufficiale](https://data-v2.polyfrost.org/oneclient/bundles/generated/oneclient-1.8.9-ornithe-multimc.zip). Include PolyPlus, OneConfig, PolyCompose, Pylon, Argentum, Argentum Extras, Cera, Polydium, EvergreenHUD, PolyZoom, PolySprint, PolyCrosshair, OSL e Kotlin.
- **Pack** carica 78 degli 80 JAR. Sono esclusi Windows Priority Boost e SoundFix perché il launcher disattiva JNA desktop e OpenAL desktop. Il caricamento dei JAR non garantisce la disponibilità delle funzioni native su Xbox.

Il launcher verifica i file di `runtime/oneclient-original.tsv` prima di passare i percorsi a Fabric. Il lockfile specifica la selezione ridotta in originalCore e le esclusioni in originalExclusions. In gioco premi **freccia su** sul controller o **Maiusc destro** sulla tastiera per aprire OneConfig. Il pannello Bandit resta nascosto.

Original e Pack aprono prima il titolo di Minecraft senza la schermata di caricamento di PolyPlus. Puoi entrare direttamente da **Multiplayer** con le mod del profilo attive. Il pulsante **OC** in alto a destra apre la lobby di PolyPlus. La scelta iniziale del titolo vale per la sessione e non riscrive le preferenze salvate.

### Recupero

Se il caricamento si blocca prima del menu, dopo 20 secondi il launcher prova a registrare ogni 20 secondi fino a sei campioni del thread di avvio in `config/bandit-original-startup.txt`. Il file rimane nel profilo al ritorno in Base. Contiene i nomi delle classi e dei metodi, senza argomenti o contenuti dei campi. Un blocco prima della fase Prelaunch può impedire la registrazione. Se vedi **Opening OC** al recupero, il titolo è stato superato e l’apertura della lobby è iniziata.

Dopo un blocco chiudi Bandit con Menu → Esci e premi Play al riavvio. La riga **Last step** sotto il pannello chiuso indica l’ultima fase raggiunta durante il tentativo precedente. La dicitura Menu indica che il codice ha disegnato il menu, senza garantire che fosse visibile sulla TV.

Bandit scrive il file di recupero `config/bandit-original-pending` nel profilo e lo cancella dopo 30 fotogrammi dell’HUD in gioco. Se chiudi Bandit prima di entrare in un mondo o server, anche se il menu era visibile, al prossimo Play riparte in **Base**. Se il problema si presenta più tardi, scrivi `BASE` nei file `config/bandit-original-mode` e `config/bandit-render-mode` tramite Remote Files. In Original il launcher usa i framebuffer se supportati dalla GPU senza modificare il valore salvato in `options.txt`.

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

Original e Pack usano il Display LWJGL3 di Pylon, il driver SDL3 di Bandit e la finestra CoreWindow tramite GLFW e Mesa. Le DLL x64 di LWJGL, OpenGL e STB vengono estratte dai JAR verificati in una directory separata. Il driver SDL è quello incluso nell’APPX. Le modalità Base, Direct e HUD mantengono LWJGL2 con `lwjgl-windows-amd64.dll`. Entrambi i percorsi elaborano skin, texture a strati e stendardi senza enumerare i monitor Win32.

## Controlli Xbox (1.8.9)

Original e Pack usano SDL e le modalità di compatibilità usano LWJGL2. Entrambi applicano la stessa curva degli stick, con zona morta radiale e movimento calcolato sul tempo trascorso. Nei menu puoi usare il cursore CoreWindow con un mouse USB o con il pad. Il posizionamento del cursore di sistema dipende dal supporto della console. La freccia su apre OneConfig in Original e Pack.

| Input | In gioco (mouse grabbed) | Nei menu |
| --- | --- | --- |
| Stick sinistro | WASD | Cursore |
| Stick destro | Sguardo | Cursore |
| RT / LT | Attacco / usa | Clic sinistro / destro |
| A | Salto | Click sinistro |
| Click analogico destro / sinistro | Sneak / sprint | — |
| Y | Inventario | Spostamento rapido (Maiusc + clic) |
| B | Drop | Esc |
| LB / RB | Slot precedente / successivo | Scorrimento |
| Start | Pausa | Esc |
| View/Back | Chat | — |
| Croce direzionale | Su apre OneConfig in Original e Pack | Movimento preciso del cursore |
| X (menu) | — | Click destro |

Le impostazioni `config/bandit-controller.properties` del layer Fabric 1.16.5–1.21.11 non si applicano a questo profilo.

## Prestazioni e pannello delle modalità di compatibilità

Bandit salva le impostazioni esistenti in options.txt.before-oneclient-video-v2 e imposta 8 chunk una sola volta. Se il profilo video precedente è presente, conserva le altre preferenze. I nuovi profili usano grafica veloce, particelle minime, VBO, FPS illimitati e VSync disattivato.

Nel menu principale seleziona **OneClient [+]** in alto a sinistra con A. Il contatore include le due librerie e mostra le mod effettivamente rilevate da Fabric. Le ultime cinque righe sono modificabili. L’asterisco segnala modifiche che richiedono il riavvio di Bandit. Per confrontare le prestazioni su un server affollato, disattiva 3D Skin Layers, Wavey Capes e ItemPhysic Lite e misura nello stesso punto. Per ripristinarle seleziona di nuovo le stesse righe e riavvia.

Il pulsante **Hardware HUD** attiva o nasconde CPU, renderer OpenGL e tempi medi sullo schermo. Se OSHI non identifica la CPU, F3 usa il nome CPUID esposto dalla macchina virtuale o, in mancanza, il produttore o l’architettura. Il numero di processori logici è quello visibile alla JVM. La riga GL riporta il renderer del contesto di gioco. Host DXGI identifica separatamente l’adattatore hardware del launcher quando disponibile. La dicitura Software evidenzia i renderer software riconosciuti. Un nome generico non conferma l’accelerazione hardware. Frame indica l’intervallo medio tra due aggiornamenti. Display misura il tempo in Display.update, inclusi presentazione ed eventi, e non equivale al tempo GPU.

### Argentum e Polydium su Xbox

Nel pannello OneClient, **Client / Render** cambia modalità al riavvio. Il contatore delle 11 mod Fabric resta invariato perché Bandit carica singoli mixin dai JAR ufficiali locali. Verifica SHA-256 di Argentum 1.2.0, Polydium 1.4.30 e della libreria JOML inclusa prima di registrarli in Knot.

- **Direct** è la scelta iniziale. Riutilizza il volume di visibilità, riduce le letture di matrici OpenGL, raggruppa i poligoni delle parti dei modelli e gli sfondi dei tooltip. Usa le cache di collisione e le ottimizzazioni per chunk, ologrammi e bordi del mondo. Conserva le opzioni video esistenti, con rendering diretto predefinito.
- **HUD** abilita anche i framebuffer se supportati per permettere a Polydium di riutilizzare i fotogrammi dell’interfaccia. La cache si attiva in base al carico e alla configurazione di Polydium. Il passaggio aggiuntivo può costare FPS.
- **Base** esclude i nuovi mixin. Se Bandit si chiude prima di raggiungere il menu, al tentativo successivo passa a Base. Per forzarlo da Remote Files scrivi `BASE` in `config/bandit-render-mode` nel profilo.

Il controllo di visibilità usa un vertice estremo per piano per escludere chunk ed entità fuori dall’inquadratura. Le query di occlusione attraverso muri, il renderer del terreno Celeritas e l’instancing completo di Argentum richiedono altre API. I test su Java 25 applicano le trasformazioni con le 11 mod, verificano 10.000 casi di visibilità per modalità ottimizzata e simulano il ripristino senza avviare il gioco.

## Download automatico

Il manifesto `runtime/manifests/1.8.9-fabric-0.20.1.tsv` elenca client, asset, librerie, le 80 mod, il resource pack e Legacy LWJGL3. Dopo il login, `EnsureRuntimeDownloads` li scrive in `LocalState/game/...`. Nelle modalità di compatibilità Bandit usa il sottoinsieme seguente.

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
| Pylon 0.3.3 | Original | Il driver SDL3 di Bandit sostituisce quello desktop. |
| Legacy LWJGL3 come mod Fabric | Non caricata | Pylon fornisce già le classi LWJGL3. |
| SDL3 desktop nel JAR Pylon | Non caricato | Bandit imposta `org.lwjgl.sdl.libname` sul driver UWP. |
| WindowsPriorityBoost 1.0.0 | Esclusa | Priorità processo desktop / JNA 5.19. Il compat mod la `breaks`. |
| PolyPlus 2.6.8 | Original | Il menu è incluso. I servizi nativi EOS, audio e voce restano da verificare su UWP. |
| Spark | Pack | Il profiler nativo Windows non è verificato su Xbox. |
| PolyBlur / LegacyGuiBlur | Pack | Post-shader che su Mesa/D3D12 hanno già ucciso Soar. |
| Screencapper | Pack | Cattura schermo desktop / AWT. |
| OpenAL desktop | Disattivato | Stesso fail-fast di Soar. L'audio resta muto su UWP. Se Paulscode ha eliminato la mappa delle sorgenti, il controllo di riproduzione restituisce falso. |
| JNA 5 `jnidispatch` | Non usato | 1.8.9 / oshi è JNA 3.4. Il JNA 5 del package abortisce il processo. |
| OneConfig / PolyCompose | Original | STB proviene dal JAR PolyCompose. |
| Argentum e Polydium | Completi in Original | In compatibilità si usano sei mixin di Argentum e nove di Polydium, più altri sette in modalità HUD. |
| SoundFix | Esclusa | Richiede OpenAL. |
| Slipstream | Pack | Il presenter OpenGL della versione 0.2.0 è implementato solo per macOS. |
| Mixin Yarn del controller Bandit | Non usati | 1.8.9 Ornithe usa Calamus `net/minecraft/unmapped/C_*`, non Yarn. |

## Verifiche

| Ambiente | Verifica |
| --- | --- |
| Cloud Linux | Lockfile e catalogo. Download e remapping Java 25 / Calamus quando il JDK 25 è presente. I manifest Soar e Fabric moderni non vengono toccati. |
| GitHub Actions Windows | Il workflow [OneClient x64](../.github/workflows/oneclient-x64.yml) ripete lockfile, download, remapping, test crash, compilazione APPX x64 e presenza di GLFW, SDL3, loader 0.20.1 e compat mod. Non avvia Minecraft. |
| Xbox Series S/X fisica | Login Microsoft reale, contesto Mesa sul CoreWindow, mapping GameInput, transizioni menu/gioco. Verificare il menu PolyPlus, OneConfig, la stabilità e gli FPS sul server. |

[Bandit Launcher e licenza](../LICENSE) © veroxsity / BanditVault. Le dipendenze restano sotto le proprie licenze. [Fabric Loader](https://github.com/FabricMC/fabric-loader/tree/0.20.1) | [Pylon](https://github.com/notdevcody/pylon/tree/v0.3.3) | [Legacy LWJGL3](https://modrinth.com/mod/moehreag-legacy-lwjgl3/version/1.2.11%2B1.8.9) | [OneClient / Polyfrost](https://polyfrost.org/projects/oneclient)
