# OneClient 1.8.9 Ornithe su Xbox

Il catalogo Bandit include il profilo **OneClient 1.8.9 Ornithe**. Il profilo riporta il blocco all'avvio finché il backend grafico e di input del pack non può usare il CoreWindow di Bandit. Il percorso Microsoft/Xbox e il controllo del possesso di Minecraft sono quelli già usati dal launcher.

## Versioni e download

Il [lockfile](../config/oneclient-1.8.9-ornithe.json) descrive il [bundle ufficiale MultiMC](https://data-v2.polyfrost.org/oneclient/bundles/generated/oneclient-1.8.9-ornithe-multimc.zip) del 13 dicembre 2026. Contiene le 80 mod, un resource pack, le librerie, gli artefatti annidati dichiarati dalle mod e i checksum. Gli URL delle mod provengono dai metadati Packwiz di [DataStorageV2](https://github.com/Polyfrost/DataStorageV2/tree/afacbb733021d9441946ea9de4a0d2e5ff7a5d09).

| Componente | Versione |
| --- | --- |
| Minecraft e indice asset | 1.8.9, indice 1.8 |
| Java | 25 |
| Fabric Loader | 0.20.1 |
| Mappings | Calamus Intermediary Gen 2 per 1.8.9 |
| TinyRemapper e Mapping IO nel loader | 0.15.0 e 0.9.1 |
| Mixin e MixinExtras | 0.17.5+mixin.0.8.7 e 0.5.5 |
| ASM | 9.10.1 |
| Ornithe Standard Libraries e Kotlin | 0.22.2 e 1.14.4+kotlin.2.5.0 |
| LWJGL 2 dichiarato nel bundle | 2.9.4+legacyfabric.15 |
| Pylon nel bundle | 0.3.3, con SDL3 |
| Legacy LWJGL3 da Modrinth | 1.2.11+1.8.9, con LWJGL 3.4.1 |
| OneConfig, PolyCompose e PolyPlus | 1.11.2, 3.1.6 e 2.6.8 |

I file sono scaricati dai CDN di origine e verificati per dimensione e SHA-1. Con `-BundlePath` lo script verifica anche SHA-256 del bundle e legge le mod e il resource pack direttamente da quell'archivio. I binari e il bundle rimangono in una cache locale. Nessuna mod OneClient o copia del client Mojang viene inserita nel pacchetto di Bandit.

```powershell
.\scripts\get-oneclient-dependencies.ps1 -Destination staging/cache/oneclient
.\scripts\tests\test-oneclient-remap.ps1 -DependencyDir staging/cache/oneclient -JavaHome $env:JAVA_HOME
```

Per l'APPX, Bandit riutilizza il suo Java corrente quando è Java 25. Quando il Java corrente ha una major diversa, Bandit può includere un JDK 25 separato con le proprie patch `java.base`, ZipFS e AWT. Fabric Loader 0.20.1 usa gli overload ZipFS con `AccessMode`. La build conserva l'implementazione upstream di `FileSystemUtil` per quella versione, così le mod mantengono la condivisione degli archivi in sola lettura. Su UWP le aperture ZipFS usano la patch del modulo Java 25 di Bandit. Le patch dei loader precedenti seguono il percorso preesistente. Minecraft 1.8.9 usa l'etichetta di sessione `mojang` per il token emesso dopo il login Microsoft.

## Blocchi osservati

- Pylon e Legacy LWJGL3 forniscono entrambi `org.lwjgl.opengl.Display`, `org.lwjgl.input.Keyboard` e `org.lwjgl.input.Mouse`. Pylon crea finestra e contesto con SDL3. Legacy LWJGL3 esegue quelle operazioni via GLFW. Il GLFW shim di Bandit può servire il percorso GLFW sul CoreWindow.
- OneConfig e PolyCompose dichiarano Pylon come dipendenza. I loro binari invocano anche API SDL per input e clipboard. PolyPlus richiede entrambi. Aggiungere Legacy LWJGL3 accanto a Pylon duplica le classi, mentre rimuovere Pylon rende il pack irrisolvibile. Serve un port che conservi il contratto Pylon richiesto dalle mod sul backend UWP.
- PolyPlus contiene `EOSSDK-Win64-Shipping.dll` e `xaudio2_9redist.dll`. La compatibilità di quelle librerie con la sandbox, incluse le funzioni che le usano, richiede una verifica su Xbox. Il pack include anche WindowsPriorityBoost, una mod di priorità del processo per Windows desktop.

## Verifiche

| Ambiente | Verifica |
| --- | --- |
| Cloud Linux | Verifica del bundle e download diretto in una cache vuota. Generazione del manifesto con 849 download. Compilazione del loader patchato e remapping del client Mojang con Java 25 e Calamus, con 2.455 classi rimappate. Compilazione delle patch Java 25 contro i moduli Windows x64. Test del controller core già presente nel repository. I manifest Soar 1.8.9 e Fabric 1.21.11 coincidono byte per byte con quelli della revisione di partenza. |
| GitHub Actions Windows | Il workflow [OneClient x64 build verification](../.github/workflows/oneclient-x64.yml) ripete il download e il remapping, esegue i test del parser dei crash, compila l'APPX e controlla architettura e contenuto. La preparazione rimappa i JAR tramite TinyRemapper senza avviare Minecraft. L'APPX rimane sul runner. |
| Xbox Series S/X fisica | Avvio dopo il login reale, creazione del contesto Mesa sul CoreWindow, audio, input GameInput e transizioni menu/gioco, overlay OneConfig e PolyCompose e funzionalità PolyPlus. |

[Bandit Launcher e licenza](../LICENSE) © veroxsity / BanditVault. Le dipendenze mantengono le proprie licenze. [Fabric Loader](https://github.com/FabricMC/fabric-loader/tree/0.20.1) | [Pylon](https://github.com/notdevcody/pylon/tree/v0.3.3) | [Legacy LWJGL3](https://modrinth.com/mod/moehreag-legacy-lwjgl3/version/1.2.11%2B1.8.9)
