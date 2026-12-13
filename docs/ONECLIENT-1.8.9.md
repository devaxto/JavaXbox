# OneClient 1.8.9 Ornithe su Xbox

Bandit Launcher include il profilo **OneClient 1.8.9 Ornithe**. Non è un launcher separato: usa lo stesso host UWP, lo stesso login Microsoft, lo stesso controllo del possesso di Minecraft Java e gli stessi download in `LocalState`.

Il pack ufficiale [oneclient-1.8.9-ornithe-multimc.zip](https://data-v2.polyfrost.org/oneclient/bundles/generated/oneclient-1.8.9-ornithe-multimc.zip) usa **Pylon 0.3.3** (SDL3) al posto di LWJGL2. **Legacy LWJGL3 1.2.11+1.8.9 non è nel pack**: fornisce le stesse classi `org.lwjgl.*` di Pylon. Bandit scarica Legacy LWJGL3 solo per estrarre i nativi LWJGL 3.4.1 (GLFW, OpenGL, jemalloc). Pylon resta il replacement Java richiesto da OneConfig e PolyCompose. SDL3.dll è il driver CoreWindow di Bandit, che chiama lo GLFW shim già usato dagli altri profili.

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

1. Pylon crea `Display` / `Keyboard` / `Mouse` con SDL3.
2. `natives/oneclient/SDL3.dll` è SDL3-UWP con il driver `bandit`, che crea la finestra tramite `glfwCreateWindow` dello shim Bandit.
3. Lo shim pubblica il CoreWindow, GameInput e EGL/Mesa.
4. I nativi LWJGL 3.4.1 di Legacy LWJGL3 forniscono `lwjgl.dll` e `jemalloc.dll`. `glfw.dll` dello shim sovrascrive quello desktop.
5. OpenAL desktop viene rimosso, come su Soar: su UWP `alcOpenDevice` può bloccare il thread audio.

## Controlli Xbox (1.8.9)

Il driver SDL mappa il gamepad GameInput dello shim sulle tastiera/mouse LWJGL2 di 1.8.9. Non usa i mixin Yarn del controller Fabric 1.20+.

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

## Download automatico

Il manifesto `runtime/manifests/1.8.9-fabric-0.20.1.tsv` elenca client, asset, librerie, le 80 mod, il resource pack e Legacy LWJGL3. Dopo il login, `EnsureRuntimeDownloads` li scrive in `LocalState/game/...`. All'avvio Bandit:

- mette le mod OneClient in `LocalState/runtime/oneclient-mods` (senza toccare le mods dell'utente)
- le passa a Fabric con `-Dfabric.addMods`
- copia il resource pack nella cartella del profilo
- esclude `WindowsPriorityBoost`

Gli altri profili restano invariati.

## Incompatibilità reali

| Componente | Stato | Note |
| --- | --- | --- |
| Legacy LWJGL3 come mod Fabric | Non caricata | Duplica `org.lwjgl.opengl.Display` con Pylon. I nativi LWJGL 3.4.1 vengono usati. |
| WindowsPriorityBoost 1.0.0 | Esclusa | Priorità processo desktop / JNA 5.19. Il compat mod la `breaks`. |
| PolyPlus 2.6.8 | Inclusa, da verificare su Xbox | Contiene `EOSSDK-Win64-Shipping.dll` e `xaudio2_9redist.dll`. |
| OpenAL desktop | Rimosso dai nativi | Stesso fail-fast di Soar. L'audio di 1.8.9 può silenziarsi su UWP. |
| Mixin Yarn del controller Bandit | Non usati | 1.8.9 Ornithe usa Calamus `net/minecraft/unmapped/C_*`, non Yarn. |

## Verifiche

| Ambiente | Verifica |
| --- | --- |
| Cloud Linux | Lockfile e catalogo. Download e remapping Java 25 / Calamus quando il JDK 25 è presente. I manifest Soar e Fabric moderni non vengono toccati. |
| GitHub Actions Windows | Il workflow [OneClient x64](../.github/workflows/oneclient-x64.yml) ripete lockfile, download, remapping, test crash, compilazione APPX x64 e presenza di GLFW, SDL3, loader 0.20.1 e compat mod. Non avvia Minecraft. |
| Xbox Series S/X fisica | Login Microsoft reale, contesto Mesa sul CoreWindow, audio, mapping GameInput, overlay OneConfig/PolyCompose, EOS/XAudio di PolyPlus, transizioni menu/gioco. |

[Bandit Launcher e licenza](../LICENSE) © veroxsity / BanditVault. Le dipendenze restano sotto le proprie licenze. [Fabric Loader](https://github.com/FabricMC/fabric-loader/tree/0.20.1) | [Pylon](https://github.com/notdevcody/pylon/tree/v0.3.3) | [Legacy LWJGL3](https://modrinth.com/mod/moehreag-legacy-lwjgl3/version/1.2.11%2B1.8.9) | [OneClient / Polyfrost](https://polyfrost.org/projects/oneclient)
